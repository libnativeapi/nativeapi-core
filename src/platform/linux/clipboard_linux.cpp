#include "gtk_compat_linux.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "../../clipboard_impl.h"
#include "../../foundation/log.h"
#include "image_linux.h"

namespace nativeapi {
namespace {
constexpr unsigned Bit(ClipboardReadFormat format) {
  return 1u << static_cast<unsigned>(format);
}

#if NATIVEAPI_GTK4
GdkClipboard* Board() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display && linux_gtk::InitCheck())
    display = gdk_display_get_default();
  return display ? gdk_display_get_clipboard(display) : nullptr;
}

std::vector<unsigned char> ReadAllBytes(GInputStream* stream) {
  std::vector<unsigned char> out;
  if (!stream)
    return out;
  unsigned char chunk[4096];
  for (;;) {
    GError* err = nullptr;
    gssize n = g_input_stream_read(stream, chunk, sizeof(chunk), nullptr, &err);
    if (err) {
      NATIVEAPI_LOG_WARN("Clipboard", "g_input_stream_read failed: " << err->message);
      g_error_free(err);
      return {};
    }
    if (n <= 0)
      break;
    out.insert(out.end(), chunk, chunk + n);
  }
  return out;
}

struct ReadState : std::enable_shared_from_this<ReadState> {
  GdkClipboard* board;
  unsigned mask;
  std::function<void(bool, ClipboardData)> callback;
  ClipboardData data;
  std::vector<ClipboardReadFormat> formats;
  size_t next = 0;
  gulong changed_signal = 0;
  guint timeout = 0;
  bool changed = false;
  bool done = false;

  explicit ReadState(GdkClipboard* board, unsigned mask) : board(board), mask(mask) {
    g_object_ref(board);
  }
  ~ReadState() { g_object_unref(board); }
  using Ref = std::shared_ptr<ReadState>;
  gpointer Retain() { return new Ref(shared_from_this()); }
  static Ref Take(gpointer value) {
    std::unique_ptr<Ref> ref(static_cast<Ref*>(value));
    return *ref;
  }
  void Finish(bool ok) {
    if (done)
      return;
    done = true;
    if (changed_signal) {
      g_signal_handler_disconnect(board, changed_signal);
      changed_signal = 0;
    }
    if (timeout) {
      g_source_remove(timeout);
      timeout = 0;
    }
    ok = ok && !changed && clipboard_internal::ValidData(data);
    if (callback) {
      auto complete = std::move(callback);
      complete(ok, ok ? std::move(data) : ClipboardData{});
    }
  }
  void Watch() {
    changed_signal = g_signal_connect(
        board, "changed",
        G_CALLBACK(+[](GdkClipboard*, gpointer ptr) {
          static_cast<ReadState*>(ptr)->changed = true;
        }),
        this);
  }
  void Start() {
    timeout = g_timeout_add_full(
        G_PRIORITY_DEFAULT, 5000,
        +[](gpointer value) -> gboolean {
          auto self = *static_cast<Ref*>(value);
          self->timeout = 0;
          self->Finish(false);
          return G_SOURCE_REMOVE;
        },
        Retain(), +[](gpointer value) { delete static_cast<Ref*>(value); });

    GdkContentFormats* avail = gdk_clipboard_get_formats(board);
    if (avail) {
      if (gdk_content_formats_contain_gtype(avail, G_TYPE_STRING) ||
          gdk_content_formats_contain_mime_type(avail, "text/plain;charset=utf-8") ||
          gdk_content_formats_contain_mime_type(avail, "text/plain") ||
          gdk_content_formats_contain_mime_type(avail, "UTF8_STRING")) {
        formats.push_back(ClipboardReadFormat::Text);
      }
      if (gdk_content_formats_contain_mime_type(avail, "text/html") ||
          gdk_content_formats_contain_mime_type(avail, "text/html;charset=utf-8")) {
        formats.push_back(ClipboardReadFormat::Html);
      }
      if (gdk_content_formats_contain_mime_type(avail, "text/rtf")) {
        formats.push_back(ClipboardReadFormat::Rtf);
      }
      if (gdk_content_formats_contain_gtype(avail, GDK_TYPE_TEXTURE) ||
          gdk_content_formats_contain_mime_type(avail, "image/png")) {
        formats.push_back(ClipboardReadFormat::Image);
      }
      if (gdk_content_formats_contain_gtype(avail, GDK_TYPE_FILE_LIST) ||
          gdk_content_formats_contain_mime_type(avail, "text/uri-list")) {
        formats.push_back(ClipboardReadFormat::FilePaths);
      }
    }
    Next();
  }
  void Next() {
    if (done)
      return;
    if (changed) {
      Finish(false);
      return;
    }
    while (next < formats.size() && !(mask & Bit(formats[next])))
      ++next;
    if (next == formats.size()) {
      Finish(true);
      return;
    }
    const auto format = formats[next++];
    if (format == ClipboardReadFormat::Text) {
      gdk_clipboard_read_text_async(
          board, nullptr,
          +[](GObject* source, GAsyncResult* res, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            GError* err = nullptr;
            char* text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(source), res, &err);
            if (!text) {
              NATIVEAPI_LOG_WARN("Clipboard",
                                 "gdk_clipboard_read_text_finish failed: "
                                     << (err ? err->message : "null"));
              g_clear_error(&err);
              self->Finish(false);
              return;
            }
            g_clear_error(&err);
            self->data.text = text;
            g_free(text);
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Html) {
      const char* mimes[] = {"text/html", "text/html;charset=utf-8", nullptr};
      gdk_clipboard_read_async(
          board, mimes, G_PRIORITY_DEFAULT, nullptr,
          +[](GObject* source, GAsyncResult* res, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            GError* err = nullptr;
            const char* out_mime = nullptr;
            GInputStream* stream =
                gdk_clipboard_read_finish(GDK_CLIPBOARD(source), res, &out_mime, &err);
            if (!stream) {
              NATIVEAPI_LOG_WARN("Clipboard",
                                 "gdk_clipboard_read_finish failed: "
                                     << (err ? err->message : "null"));
              g_clear_error(&err);
              self->Finish(false);
              return;
            }
            g_clear_error(&err);
            auto bytes = ReadAllBytes(stream);
            g_object_unref(stream);
            if (!bytes.empty() && bytes.back() == 0)
              bytes.pop_back();
            self->data.html = std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Rtf) {
      const char* mimes[] = {"text/rtf", nullptr};
      gdk_clipboard_read_async(
          board, mimes, G_PRIORITY_DEFAULT, nullptr,
          +[](GObject* source, GAsyncResult* res, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            GError* err = nullptr;
            const char* out_mime = nullptr;
            GInputStream* stream =
                gdk_clipboard_read_finish(GDK_CLIPBOARD(source), res, &out_mime, &err);
            if (!stream) {
              NATIVEAPI_LOG_WARN("Clipboard",
                                 "gdk_clipboard_read_finish failed: "
                                     << (err ? err->message : "null"));
              g_clear_error(&err);
              self->Finish(false);
              return;
            }
            g_clear_error(&err);
            auto bytes = ReadAllBytes(stream);
            g_object_unref(stream);
            if (!bytes.empty() && bytes.back() == 0)
              bytes.pop_back();
            self->data.rtf = std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Image) {
      gdk_clipboard_read_texture_async(
          board, nullptr,
          +[](GObject* source, GAsyncResult* res, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            GError* err = nullptr;
            GdkTexture* texture = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(source), res, &err);
            if (!texture) {
              NATIVEAPI_LOG_WARN("Clipboard",
                                 "gdk_clipboard_read_texture_finish failed: "
                                     << (err ? err->message : "null"));
              g_clear_error(&err);
              self->Finish(false);
              return;
            }
            g_clear_error(&err);
            const int tex_w = gdk_texture_get_width(texture);
            const int tex_h = gdk_texture_get_height(texture);
            GdkPixbuf* pixbuf =
                (tex_w > 0 && tex_h > 0) ? gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, tex_w, tex_h)
                                         : nullptr;
            if (pixbuf) {
              const gsize src_stride = static_cast<gsize>(tex_w) * 4;
              std::vector<guchar> bgra(src_stride * static_cast<gsize>(tex_h));
              gdk_texture_download(texture, bgra.data(), src_stride);
              guchar* dst_pixels = gdk_pixbuf_get_pixels(pixbuf);
              const int dst_stride = gdk_pixbuf_get_rowstride(pixbuf);
              for (int y = 0; y < tex_h; ++y) {
                const uint32_t* src = reinterpret_cast<const uint32_t*>(
                    bgra.data() + static_cast<size_t>(y) * src_stride);
                guchar* dst = dst_pixels + static_cast<size_t>(y) * static_cast<size_t>(dst_stride);
                for (int x = 0; x < tex_w; ++x) {
                  const uint32_t px = src[x];
                  const uint8_t a = static_cast<uint8_t>((px >> 24) & 0xFFu);
                  const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
                  const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
                  const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
                  if (a == 0) {
                    dst[x * 4 + 0] = 0;
                    dst[x * 4 + 1] = 0;
                    dst[x * 4 + 2] = 0;
                    dst[x * 4 + 3] = 0;
                  } else if (a == 255) {
                    dst[x * 4 + 0] = r;
                    dst[x * 4 + 1] = g;
                    dst[x * 4 + 2] = b;
                    dst[x * 4 + 3] = 255;
                  } else {
                    dst[x * 4 + 0] =
                        static_cast<guchar>(std::min<unsigned>(255, (r * 255u + a / 2u) / a));
                    dst[x * 4 + 1] =
                        static_cast<guchar>(std::min<unsigned>(255, (g * 255u + a / 2u) / a));
                    dst[x * 4 + 2] =
                        static_cast<guchar>(std::min<unsigned>(255, (b * 255u + a / 2u) / a));
                    dst[x * 4 + 3] = a;
                  }
                }
              }
              self->data.image = CreateImageFromGdkPixbuf(pixbuf, /*adopt_ref=*/true, "PNG");
            }
            g_object_unref(texture);
            if (!self->data.image) {
              self->Finish(false);
              return;
            }
            self->Next();
          },
          Retain());
    } else {
      const char* mimes[] = {"text/uri-list", nullptr};
      gdk_clipboard_read_async(
          board, mimes, G_PRIORITY_DEFAULT, nullptr,
          +[](GObject* source, GAsyncResult* res, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            GError* err = nullptr;
            const char* out_mime = nullptr;
            GInputStream* stream =
                gdk_clipboard_read_finish(GDK_CLIPBOARD(source), res, &out_mime, &err);
            if (!stream) {
              NATIVEAPI_LOG_WARN("Clipboard",
                                 "gdk_clipboard_read_finish failed: "
                                     << (err ? err->message : "null"));
              g_clear_error(&err);
              self->Finish(false);
              return;
            }
            g_clear_error(&err);
            auto bytes = ReadAllBytes(stream);
            g_object_unref(stream);
            std::string raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            gchar** uris = g_uri_list_extract_uris(raw.c_str());
            if (uris) {
              for (gchar** uri = uris; *uri; ++uri) {
                gchar* host = nullptr;
                gchar* path = g_filename_from_uri(*uri, &host, nullptr);
                if (path && (!host || !*host || g_ascii_strcasecmp(host, "localhost") == 0))
                  self->data.file_paths.emplace_back(path);
                g_free(host);
                g_free(path);
              }
              g_strfreev(uris);
            }
            self->Next();
          },
          Retain());
    }
  }
};
#else
GtkClipboard* Board() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display && gtk_init_check(nullptr, nullptr))
    display = gdk_display_get_default();
  return display ? gtk_clipboard_get_for_display(display, GDK_SELECTION_CLIPBOARD) : nullptr;
}

struct ReadState : std::enable_shared_from_this<ReadState> {
  GtkClipboard* board;
  unsigned mask;
  std::function<void(bool, ClipboardData)> callback;
  ClipboardData data;
  std::vector<ClipboardReadFormat> formats;
  GdkAtom html = GDK_NONE;
  GdkAtom text = GDK_NONE;
  size_t next = 0;
  gulong owner_signal = 0;
  guint timeout = 0;
  bool changed = false;
  bool done = false;

  explicit ReadState(GtkClipboard* board, unsigned mask) : board(board), mask(mask) {
    g_object_ref(board);
  }
  ~ReadState() { g_object_unref(board); }
  using Ref = std::shared_ptr<ReadState>;
  gpointer Retain() { return new Ref(shared_from_this()); }
  static Ref Take(gpointer value) {
    std::unique_ptr<Ref> ref(static_cast<Ref*>(value));
    return *ref;
  }
  void Finish(bool ok) {
    if (done)
      return;
    done = true;
    if (owner_signal) {
      g_signal_handler_disconnect(board, owner_signal);
      owner_signal = 0;
    }
    if (timeout) {
      g_source_remove(timeout);
      timeout = 0;
    }
    ok = ok && !changed && clipboard_internal::ValidData(data);
    if (callback) {
      auto complete = std::move(callback);
      complete(ok, ok ? std::move(data) : ClipboardData{});
    }
  }
  void Watch() {
    owner_signal = g_signal_connect(
        board, "owner-change", G_CALLBACK(+[](GtkClipboard*, GdkEventOwnerChange*, gpointer ptr) {
          static_cast<ReadState*>(ptr)->changed = true;
        }),
        this);
  }
  void Start() {
    timeout = g_timeout_add_full(
        G_PRIORITY_DEFAULT, 5000,
        +[](gpointer value) -> gboolean {
          auto self = *static_cast<Ref*>(value);
          self->timeout = 0;
          self->Finish(false);
          return G_SOURCE_REMOVE;
        },
        Retain(), +[](gpointer value) { delete static_cast<Ref*>(value); });
    gtk_clipboard_request_targets(
        board,
        +[](GtkClipboard*, GdkAtom* targets, gint count, gpointer ptr) {
          auto self = Take(ptr);
          if (self->done)
            return;
          // No owner is a successful empty clipboard. GTK reports it as no targets.
          if (count > 0 && targets) {
            if (gtk_targets_include_text(targets, count))
              self->formats.push_back(ClipboardReadFormat::Text);
            for (gint i = 0; i < count; ++i) {
              gchar* name = gdk_atom_name(targets[i]);
              if (name && (std::strcmp(name, "UTF8_STRING") == 0 ||
                           std::strcmp(name, "text/plain;charset=utf-8") == 0 ||
                           std::strcmp(name, "text/plain") == 0)) {
                if (self->text == GDK_NONE || std::strcmp(name, "UTF8_STRING") == 0)
                  self->text = targets[i];
              }
              if (name && (std::strcmp(name, "text/html") == 0 ||
                           std::strcmp(name, "text/html;charset=utf-8") == 0))
                self->html = targets[i];
              g_free(name);
            }
            if (self->html != GDK_NONE)
              self->formats.push_back(ClipboardReadFormat::Html);
            if (gtk_targets_include_image(targets, count, FALSE))
              self->formats.push_back(ClipboardReadFormat::Image);
            if (gtk_targets_include_uri(targets, count))
              self->formats.push_back(ClipboardReadFormat::FilePaths);
          }
          self->Next();
        },
        Retain());
  }
  void Next() {
    if (done)
      return;
    if (changed) {
      Finish(false);
      return;
    }
    while (next < formats.size() && !(mask & Bit(formats[next])))
      ++next;
    if (next == formats.size()) {
      Finish(true);
      return;
    }
    const auto format = formats[next++];
    if (format == ClipboardReadFormat::Text && text != GDK_NONE) {
      gtk_clipboard_request_contents(
          board, text,
          +[](GtkClipboard*, GtkSelectionData* selection, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            gint size = gtk_selection_data_get_length(selection);
            const auto* bytes = gtk_selection_data_get_data(selection);
            if (size < 0 || (size && !bytes)) {
              self->Finish(false);
              return;
            }
            if (size && bytes[size - 1] == 0)
              --size;
            self->data.text =
                size ? std::string(reinterpret_cast<const char*>(bytes), size) : std::string{};
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Text) {
      gtk_clipboard_request_text(
          board,
          +[](GtkClipboard*, const gchar* text, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            if (!text) {
              self->Finish(false);
              return;
            }
            self->data.text = text;
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Html) {
      gtk_clipboard_request_contents(
          board, html,
          +[](GtkClipboard*, GtkSelectionData* selection, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            gint size = gtk_selection_data_get_length(selection);
            if (size < 0) {
              self->Finish(false);
              return;
            }
            const auto* bytes = gtk_selection_data_get_data(selection);
            // Some providers include the trailing terminator in their selection.
            if (size && bytes[size - 1] == 0)
              --size;
            self->data.html =
                size ? std::string(reinterpret_cast<const char*>(bytes), size) : std::string{};
            self->Next();
          },
          Retain());
    } else if (format == ClipboardReadFormat::Image) {
      gtk_clipboard_request_image(
          board,
          +[](GtkClipboard*, GdkPixbuf* image, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            if (!image) {
              self->Finish(false);
              return;
            }
            self->data.image = CreateImageFromGdkPixbuf(image, /*adopt_ref=*/false, "PNG");
            if (!self->data.image) {
              self->Finish(false);
              return;
            }
            self->Next();
          },
          Retain());
    } else {
      gtk_clipboard_request_uris(
          board,
          +[](GtkClipboard*, gchar** uris, gpointer ptr) {
            auto self = Take(ptr);
            if (self->done)
              return;
            if (!uris) {
              self->Finish(false);
              return;
            }
            for (gchar** uri = uris; *uri; ++uri) {
              gchar* host = nullptr;
              gchar* path = g_filename_from_uri(*uri, &host, nullptr);
              if (path && (!host || !*host || g_ascii_strcasecmp(host, "localhost") == 0))
                self->data.file_paths.emplace_back(path);
              g_free(host);
              g_free(path);
            }
            self->Next();
          },
          Retain());
    }
  }
};

struct PublishedData {
  ClipboardData data;
  std::vector<unsigned char> png;
  std::vector<std::string> uris;
  std::vector<std::string> names;
  static void Get(GtkClipboard*, GtkSelectionData* selection, guint info, gpointer ptr) {
    const auto& self = *static_cast<PublishedData*>(ptr);
    if (info == 1)
      gtk_selection_data_set_text(selection, self.data.text->data(),
                                  static_cast<gint>(self.data.text->size()));
    else if (info == 2)
      gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
                             reinterpret_cast<const guchar*>(self.data.html->data()),
                             static_cast<gint>(self.data.html->size()));
    else if (info == 6)
      gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
                             reinterpret_cast<const guchar*>(self.data.rtf->data()),
                             static_cast<gint>(self.data.rtf->size()));
    else if (info == 3)
      gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
                             self.png.data(), static_cast<gint>(self.png.size()));
    else if (info == 4) {
      std::vector<gchar*> uris;
      for (const auto& uri : self.uris)
        uris.push_back(const_cast<gchar*>(uri.c_str()));
      uris.push_back(nullptr);
      gtk_selection_data_set_uris(selection, uris.data());
    } else if (info == 5) {
      std::string value = "copy";
      for (const auto& uri : self.uris)
        value += "\n" + uri;
      gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
                             reinterpret_cast<const guchar*>(value.data()),
                             static_cast<gint>(value.size()));
    } else
      gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8, nullptr, 0);
  }
};
#endif
}  // namespace

struct Clipboard::Impl::Platform {
#if NATIVEAPI_GTK4
  GdkClipboard* board = nullptr;
#else
  GtkClipboard* board = nullptr;
#endif
  gulong signal = 0;
};
Clipboard::Impl::Impl(Clipboard* owner) : owner(owner), platform(std::make_unique<Platform>()) {}
Clipboard::Impl::~Impl() {
  Stop();
}
bool Clipboard::IsSupported() {
  return Board() != nullptr;
}
bool Clipboard::IsChangeMonitoringSupported() {
  auto* board = Board();
#if NATIVEAPI_GTK4
  return board != nullptr;
#else
  return board && gdk_display_supports_selection_notification(gtk_clipboard_get_display(board));
#endif
}
void Clipboard::Impl::Read(unsigned mask, std::function<void(bool, ClipboardData)> callback) {
  auto* board = Board();
  if (!board) {
    RunOnMainThread([callback = std::move(callback)] { callback(false, {}); });
    return;
  }
  auto state = std::make_shared<ReadState>(board, mask);
  state->callback = std::move(callback);
  state->Watch();
  RunOnMainThread([state] { state->Start(); });
}

#if NATIVEAPI_GTK4
bool Clipboard::Impl::Write(const ClipboardData& data) {
  auto* board = Board();
  if (!board)
    return false;
  if ((data.text && data.text->size() > G_MAXINT) || (data.html && data.html->size() > G_MAXINT) ||
      (data.rtf && data.rtf->size() > G_MAXINT))
    return false;

  std::vector<GdkContentProvider*> providers;
  auto add_bytes = [&](const char* mime, const void* ptr, size_t len) {
    GBytes* bytes = g_bytes_new(ptr, len);
    providers.push_back(gdk_content_provider_new_for_bytes(mime, bytes));
    g_bytes_unref(bytes);
  };

  if (data.text) {
    providers.push_back(gdk_content_provider_new_typed(G_TYPE_STRING, data.text->c_str()));
    add_bytes("text/plain;charset=utf-8", data.text->data(), data.text->size());
    add_bytes("text/plain", data.text->data(), data.text->size());
  }
  if (data.html) {
    add_bytes("text/html", data.html->data(), data.html->size());
  }
  if (data.rtf) {
    add_bytes("text/rtf", data.rtf->data(), data.rtf->size());
  }
  if (data.image) {
    std::vector<unsigned char> png;
    if (!EncodeImageToPngBytes(*data.image, png) || png.empty() || png.size() > G_MAXINT) {
      for (auto* p : providers)
        g_object_unref(p);
      return false;
    }
    add_bytes("image/png", png.data(), png.size());
  }
  if (!data.file_paths.empty()) {
    std::string uri_list;
    std::string gnome_copied = "copy";
    for (const auto& path : data.file_paths) {
      gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
      if (!uri) {
        for (auto* p : providers)
          g_object_unref(p);
        return false;
      }
      uri_list += uri;
      uri_list += "\r\n";
      gnome_copied += "\n";
      gnome_copied += uri;
      g_free(uri);
    }
    add_bytes("text/uri-list", uri_list.data(), uri_list.size());
    add_bytes("x-special/gnome-copied-files", gnome_copied.data(), gnome_copied.size());
  }

  if (providers.empty()) {
    return gdk_clipboard_set_content(board, nullptr) != FALSE;
  }
  GdkContentProvider* content =
      providers.size() == 1 ? providers[0]
                            : gdk_content_provider_new_union(providers.data(), providers.size());
  const gboolean ok = gdk_clipboard_set_content(board, content);
  g_object_unref(content);
  if (!ok) {
    NATIVEAPI_LOG_WARN("Clipboard", "gdk_clipboard_set_content failed");
  }
  return ok != FALSE;
}

void Clipboard::Impl::ReadCustomFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  auto* board = Board();
  if (!board) {
    RunOnMainThread([callback = std::move(callback)] { callback(false, std::nullopt); });
    return;
  }
  struct CustomRead {
    std::function<void(bool, std::optional<std::string>)> callback;
  };
  auto* ctx = new CustomRead{std::move(callback)};
  const char* mimes[] = {format.c_str(), nullptr};
  gdk_clipboard_read_async(
      board, mimes, G_PRIORITY_DEFAULT, nullptr,
      +[](GObject* source, GAsyncResult* res, gpointer ptr) {
        std::unique_ptr<CustomRead> holder(static_cast<CustomRead*>(ptr));
        GError* err = nullptr;
        const char* out_mime = nullptr;
        GInputStream* stream =
            gdk_clipboard_read_finish(GDK_CLIPBOARD(source), res, &out_mime, &err);
        g_clear_error(&err);
        if (!stream) {
          holder->callback(true, std::nullopt);
          return;
        }
        auto bytes = ReadAllBytes(stream);
        g_object_unref(stream);
        holder->callback(true, clipboard_internal::Base64(bytes.data(), bytes.size()));
      },
      ctx);
}

bool Clipboard::Impl::WriteCustomFormatBase64(const std::string& format,
                                              const std::string& base64_data) {
  auto* board = Board();
  if (!board)
    return false;
  auto bytes = clipboard_internal::DecodeBase64(base64_data);
  if ((bytes.empty() && !base64_data.empty()) || bytes.size() > G_MAXINT)
    return false;
  GBytes* gbytes = g_bytes_new(bytes.data(), bytes.size());
  GdkContentProvider* provider = gdk_content_provider_new_for_bytes(format.c_str(), gbytes);
  g_bytes_unref(gbytes);
  const gboolean ok = gdk_clipboard_set_content(board, provider);
  g_object_unref(provider);
  if (!ok) {
    NATIVEAPI_LOG_WARN("Clipboard",
                       "gdk_clipboard_set_content failed for format '" << format << "'");
  }
  return ok != FALSE;
}

bool Clipboard::Impl::HasFormat(ClipboardReadFormat format) const {
  auto* board = Board();
  if (!board)
    return false;
  GdkContentFormats* formats = gdk_clipboard_get_formats(board);
  if (!formats)
    return false;
  switch (format) {
    case ClipboardReadFormat::Text:
      return gdk_content_formats_contain_gtype(formats, G_TYPE_STRING) ||
             gdk_content_formats_contain_mime_type(formats, "text/plain;charset=utf-8") ||
             gdk_content_formats_contain_mime_type(formats, "text/plain");
    case ClipboardReadFormat::Html:
      return gdk_content_formats_contain_mime_type(formats, "text/html") ||
             gdk_content_formats_contain_mime_type(formats, "text/html;charset=utf-8");
    case ClipboardReadFormat::Rtf:
      return gdk_content_formats_contain_mime_type(formats, "text/rtf");
    case ClipboardReadFormat::Image:
      return gdk_content_formats_contain_gtype(formats, GDK_TYPE_TEXTURE) ||
             gdk_content_formats_contain_mime_type(formats, "image/png");
    case ClipboardReadFormat::FilePaths:
      return gdk_content_formats_contain_gtype(formats, GDK_TYPE_FILE_LIST) ||
             gdk_content_formats_contain_mime_type(formats, "text/uri-list");
    default:
      return false;
  }
}

bool Clipboard::Impl::HasCustomFormat(const std::string& format) const {
  auto* board = Board();
  if (!board)
    return false;
  GdkContentFormats* formats = gdk_clipboard_get_formats(board);
  return formats && gdk_content_formats_contain_mime_type(formats, format.c_str()) != FALSE;
}

bool Clipboard::Impl::Start() {
  if (!Clipboard::IsChangeMonitoringSupported())
    return false;
  platform->board = Board();
  if (!platform->board)
    return false;
  g_object_ref(platform->board);
  platform->signal = g_signal_connect(
      platform->board, "changed",
      G_CALLBACK(+[](GdkClipboard*, gpointer ptr) { static_cast<Impl*>(ptr)->Changed(); }), this);
  return platform->signal != 0;
}
#else
bool Clipboard::Impl::Write(const ClipboardData& data) {
  auto* board = Board();
  if (!board)
    return false;
  auto state = std::make_unique<PublishedData>();
  if ((data.text && data.text->size() > G_MAXINT) || (data.html && data.html->size() > G_MAXINT))
    return false;
  state->data = data;
  std::vector<guint> infos;
  auto add = [&](const char* name, guint info) {
    state->names.emplace_back(name);
    infos.push_back(info);
  };
  if (data.text) {
    add("UTF8_STRING", 1);
    add("text/plain;charset=utf-8", 1);
    add("text/plain", 1);
    add("TEXT", 1);
    add("STRING", 1);
  }
  if (data.html)
    add("text/html", 2);
  if (data.rtf) {
    if (data.rtf->size() > G_MAXINT)
      return false;
    add("text/rtf", 6);
  }
  if (data.image) {
    if (!EncodeImageToPngBytes(*data.image, state->png) || state->png.empty() ||
        state->png.size() > G_MAXINT)
      return false;
    state->data.image.reset();
    add("image/png", 3);
  }
  for (const auto& path : data.file_paths) {
    gchar* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr);
    if (!uri)
      return false;
    state->uris.emplace_back(uri);
    g_free(uri);
  }
  if (!state->uris.empty()) {
    add("text/uri-list", 4);
    add("x-special/gnome-copied-files", 5);
  }
  const bool empty = state->names.empty();
  // First take ownership, even when clearing another application's clipboard.
  if (empty)
    add("application/x-nativeapi-empty", 0);
  std::vector<GtkTargetEntry> targets;
  for (size_t i = 0; i < state->names.size(); ++i)
    targets.push_back({const_cast<gchar*>(state->names[i].c_str()), 0, infos[i]});
  if (!gtk_clipboard_set_with_data(
          board, targets.data(), targets.size(), PublishedData::Get,
          +[](GtkClipboard*, gpointer ptr) { delete static_cast<PublishedData*>(ptr); },
          state.get())) {
    NATIVEAPI_LOG_WARN("Clipboard", "gtk_clipboard_set_with_data failed");
    return false;
  }
  state.release();
  if (empty)
    gtk_clipboard_clear(board);
  else
    gtk_clipboard_set_can_store(board, nullptr, 0);
  return true;
}
void Clipboard::Impl::ReadCustomFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  auto* board = Board();
  if (!board) {
    RunOnMainThread([callback = std::move(callback)] { callback(false, std::nullopt); });
    return;
  }
  struct CustomRead {
    std::function<void(bool, std::optional<std::string>)> callback;
  };
  auto* ctx = new CustomRead{std::move(callback)};
  GdkAtom atom = gdk_atom_intern(format.c_str(), FALSE);
  gtk_clipboard_request_contents(
      board, atom,
      +[](GtkClipboard*, GtkSelectionData* selection, gpointer ptr) {
        std::unique_ptr<CustomRead> holder(static_cast<CustomRead*>(ptr));
        if (!selection || gtk_selection_data_get_length(selection) < 0) {
          holder->callback(true, std::nullopt);
          return;
        }
        gint len = 0;
        const guchar* raw = gtk_selection_data_get_data_with_length(selection, &len);
        if (!raw || len < 0) {
          holder->callback(true, std::nullopt);
          return;
        }
        holder->callback(true, clipboard_internal::Base64(raw, static_cast<size_t>(len)));
      },
      ctx);
}

bool Clipboard::Impl::WriteCustomFormatBase64(const std::string& format,
                                              const std::string& base64_data) {
  auto* board = Board();
  if (!board)
    return false;
  auto bytes = clipboard_internal::DecodeBase64(base64_data);
  if ((bytes.empty() && !base64_data.empty()) || bytes.size() > G_MAXINT)
    return false;
  struct CustomPublished {
    std::vector<unsigned char> bytes;
  };
  auto state = std::make_unique<CustomPublished>();
  state->bytes = std::move(bytes);
  GtkTargetEntry target = {const_cast<gchar*>(format.c_str()), 0, 1};
  if (!gtk_clipboard_set_with_data(
          board, &target, 1,
          +[](GtkClipboard*, GtkSelectionData* selection, guint, gpointer ptr) {
            const auto& pub = *static_cast<CustomPublished*>(ptr);
            gtk_selection_data_set(selection, gtk_selection_data_get_target(selection), 8,
                                   pub.bytes.data(), static_cast<gint>(pub.bytes.size()));
          },
          +[](GtkClipboard*, gpointer ptr) { delete static_cast<CustomPublished*>(ptr); },
          state.get())) {
    NATIVEAPI_LOG_WARN("Clipboard",
                       "gtk_clipboard_set_with_data failed for format '" << format << "'");
    return false;
  }
  state.release();
  gtk_clipboard_set_can_store(board, nullptr, 0);
  return true;
}

bool Clipboard::Impl::HasFormat(ClipboardReadFormat format) const {
  auto* board = Board();
  if (!board)
    return false;
  switch (format) {
    case ClipboardReadFormat::Text:
      return gtk_clipboard_wait_is_text_available(board) != FALSE;
    case ClipboardReadFormat::Html:
      return gtk_clipboard_wait_is_target_available(board, gdk_atom_intern("text/html", FALSE)) !=
             FALSE;
    case ClipboardReadFormat::Rtf:
      return gtk_clipboard_wait_is_target_available(board, gdk_atom_intern("text/rtf", FALSE)) !=
             FALSE;
    case ClipboardReadFormat::Image:
      return gtk_clipboard_wait_is_image_available(board) != FALSE;
    case ClipboardReadFormat::FilePaths:
      return gtk_clipboard_wait_is_uris_available(board) != FALSE;
    default:
      return false;
  }
}

bool Clipboard::Impl::HasCustomFormat(const std::string& format) const {
  auto* board = Board();
  if (!board)
    return false;
  return gtk_clipboard_wait_is_target_available(board, gdk_atom_intern(format.c_str(), FALSE)) !=
         FALSE;
}

bool Clipboard::Impl::Start() {
  if (!Clipboard::IsChangeMonitoringSupported())
    return false;
  platform->board = Board();
  if (!platform->board)
    return false;
  g_object_ref(platform->board);
  platform->signal =
      g_signal_connect(platform->board, "owner-change",
                       G_CALLBACK(+[](GtkClipboard*, GdkEventOwnerChange*, gpointer ptr) {
                         static_cast<Impl*>(ptr)->Changed();
                       }),
                       this);
  return platform->signal != 0;
}
#endif

int64_t Clipboard::Impl::GetChangeCount() const {
  return 0;
}

bool Clipboard::Impl::IsConcealed() const {
  return false;
}

void Clipboard::Impl::Stop() {
  if (platform->board) {
    if (platform->signal)
      g_signal_handler_disconnect(platform->board, platform->signal);
    g_object_unref(platform->board);
  }
  platform->signal = 0;
  platform->board = nullptr;
  monitoring = false;
}

// ---------------------------------------------------------------------------
// ClipboardScope (Linux in-process isolated store)
// ---------------------------------------------------------------------------

struct ClipboardScope::Impl::Platform {
  std::unique_ptr<clipboard_internal::MemoryScopeState> state;
};

ClipboardScope::Impl::Impl() : platform(std::make_unique<Platform>()) {}
ClipboardScope::Impl::~Impl() {
  Release();
}
bool ClipboardScope::IsSupported() {
  return true;
}
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::CreateUnique() {
  auto impl = std::make_unique<ClipboardScope::Impl>();
  impl->platform->state = clipboard_internal::CreateUniqueMemoryScope();
  return impl;
}
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::FromName(const std::string& name) {
  auto impl = std::make_unique<ClipboardScope::Impl>();
  impl->platform->state = clipboard_internal::OpenNamedMemoryScope(name);
  return impl;
}
std::string ClipboardScope::Impl::GetName() const {
  return (platform->state && !platform->state->released) ? platform->state->name : std::string{};
}
bool ClipboardScope::Impl::IsUnique() const {
  return platform->state && platform->state->is_unique;
}
bool ClipboardScope::Impl::IsReleased() const {
  return !platform->state || platform->state->released;
}
void ClipboardScope::Impl::Release() {
  clipboard_internal::ReleaseMemoryScope(platform->state.get(), this);
  monitoring = false;
}
void ClipboardScope::Impl::Read(unsigned mask, std::function<void(bool, ClipboardData)> callback) {
  clipboard_internal::ReadMemoryScope(platform->state.get(), mask, std::move(callback));
}
void ClipboardScope::Impl::ReadCustomFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  clipboard_internal::ReadMemoryScopeCustomFormatBase64(platform->state.get(), format,
                                                        std::move(callback));
}
bool ClipboardScope::Impl::Write(const ClipboardData& data) {
  return clipboard_internal::WriteMemoryScope(platform->state.get(), data);
}
bool ClipboardScope::Impl::WriteCustomFormatBase64(const std::string& format,
                                                   const std::string& base64_data) {
  return clipboard_internal::WriteMemoryScopeCustomFormatBase64(platform->state.get(), format,
                                                                base64_data);
}
int64_t ClipboardScope::Impl::GetChangeCount() const {
  return clipboard_internal::GetMemoryScopeChangeCount(platform->state.get());
}
bool ClipboardScope::Impl::IsConcealed() const {
  return false;
}
bool ClipboardScope::Impl::HasFormat(ClipboardReadFormat format) const {
  return clipboard_internal::HasMemoryScopeFormat(platform->state.get(), format);
}
bool ClipboardScope::Impl::HasCustomFormat(const std::string& format) const {
  return clipboard_internal::HasMemoryScopeCustomFormat(platform->state.get(), format);
}
bool ClipboardScope::Impl::Start() {
  return clipboard_internal::StartMemoryScopeMonitoring(platform->state.get(), this,
                                                        [this] { Changed(); });
}
void ClipboardScope::Impl::Stop() {
  clipboard_internal::StopMemoryScopeMonitoring(platform->state.get(), this);
  monitoring = false;
}
}  // namespace nativeapi
