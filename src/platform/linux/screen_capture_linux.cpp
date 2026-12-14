#include "../../screen_capture_backend.h"
#include "../../screen_capturer.h"

#include "gtk_compat_linux.h"

#if NATIVEAPI_GTK4
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../window.h"
#endif

namespace nativeapi::detail {

#if NATIVEAPI_GTK4

namespace {

struct WidgetWeakHolder {
  GWeakRef ref;

  explicit WidgetWeakHolder(GtkWidget* widget) { g_weak_ref_init(&ref, widget); }
  ~WidgetWeakHolder() { g_weak_ref_clear(&ref); }

  WidgetWeakHolder(const WidgetWeakHolder&) = delete;
  WidgetWeakHolder& operator=(const WidgetWeakHolder&) = delete;

  // Returns an owned reference to the widget (caller must g_object_unref), or nullptr.
  GtkWidget* Lock() {
    gpointer obj = g_weak_ref_get(&ref);
    if (!obj) {
      return nullptr;
    }
    if (!GTK_IS_WIDGET(obj)) {
      g_object_unref(obj);
      return nullptr;
    }
    return GTK_WIDGET(obj);
  }
};

std::shared_ptr<CaptureFrame> CaptureWidgetOnMainThread(GtkWidget* widget, std::string& error) {
  if (!widget || !GTK_IS_WINDOW(widget) || gtk_widget_in_destruction(widget)) {
    error = "Target window is no longer available";
    return nullptr;
  }

  if (!gtk_widget_get_visible(widget)) {
    return nullptr;
  }

  const int w = gtk_widget_get_width(widget);
  const int h = gtk_widget_get_height(widget);
  if (w <= 0 || h <= 0) {
    return nullptr;
  }

  GdkPaintable* paintable = gtk_widget_paintable_new(widget);
  if (!paintable) {
    error = "gtk_widget_paintable_new failed";
    return nullptr;
  }

  GtkSnapshot* snapshot = gtk_snapshot_new();
  gdk_paintable_snapshot(paintable, snapshot, static_cast<double>(w), static_cast<double>(h));
  GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
  g_object_unref(paintable);
  if (!node) {
    // Window has not produced a render node yet; allow caller to retry.
    return nullptr;
  }

  GskRenderer* renderer = gsk_cairo_renderer_new();
  if (!renderer) {
    gsk_render_node_unref(node);
    error = "gsk_cairo_renderer_new failed";
    return nullptr;
  }

  GdkDisplay* display = gtk_widget_get_display(widget);
  GError* gerr = nullptr;
  if (!gsk_renderer_realize_for_display(renderer, display, &gerr)) {
    error = gerr && gerr->message ? gerr->message : "gsk_renderer_realize_for_display failed";
    g_clear_error(&gerr);
    g_object_unref(renderer);
    gsk_render_node_unref(node);
    return nullptr;
  }

  graphene_rect_t viewport =
      GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
  GdkTexture* texture = gsk_renderer_render_texture(renderer, node, &viewport);
  gsk_renderer_unrealize(renderer);
  g_object_unref(renderer);
  gsk_render_node_unref(node);

  if (!texture) {
    error = "gsk_renderer_render_texture failed";
    return nullptr;
  }

  const int tex_w = gdk_texture_get_width(texture);
  const int tex_h = gdk_texture_get_height(texture);
  if (tex_w <= 0 || tex_h <= 0) {
    g_object_unref(texture);
    error = "Rendered texture has empty dimensions";
    return nullptr;
  }

  auto frame = std::make_shared<CaptureFrame>();
  frame->width = tex_w;
  frame->height = tex_h;
  frame->time = CaptureClock::now();
  const gsize stride = static_cast<gsize>(tex_w) * 4;
  frame->pixels.resize(static_cast<size_t>(stride) * static_cast<size_t>(tex_h));
  gdk_texture_download(texture, frame->pixels.data(), stride);
  g_object_unref(texture);
  return frame;
}

class Gtk4WindowCaptureStream : public CaptureStream {
 public:
  explicit Gtk4WindowCaptureStream(std::shared_ptr<WidgetWeakHolder> holder)
      : holder_(std::move(holder)) {}

  std::shared_ptr<CaptureFrame> NextFrame(int timeout_ms, std::string& error) override {
    if (stopped_.load()) {
      return nullptr;
    }

    if (g_main_context_is_owner(g_main_context_default())) {
      GtkWidget* widget = holder_->Lock();
      if (!widget) {
        error = "Target window is no longer available";
        return nullptr;
      }
      auto frame = CaptureWidgetOnMainThread(widget, error);
      g_object_unref(widget);
      return frame;
    }

    struct SyncState {
      std::shared_ptr<WidgetWeakHolder> holder;
      std::mutex mutex;
      std::condition_variable cv;
      bool done = false;
      std::shared_ptr<CaptureFrame> frame;
      std::string error;
    };

    auto state = std::make_shared<SyncState>();
    state->holder = holder_;

    auto* boxed = new std::shared_ptr<SyncState>(state);
    g_main_context_invoke_full(
        g_main_context_default(), G_PRIORITY_DEFAULT,
        [](gpointer data) -> gboolean {
          auto st = *static_cast<std::shared_ptr<SyncState>*>(data);
          std::string local_error;
          std::shared_ptr<CaptureFrame> local_frame;
          GtkWidget* widget = st->holder->Lock();
          if (!widget) {
            local_error = "Target window is no longer available";
          } else {
            local_frame = CaptureWidgetOnMainThread(widget, local_error);
            g_object_unref(widget);
          }
          {
            std::lock_guard<std::mutex> lock(st->mutex);
            st->frame = std::move(local_frame);
            st->error = std::move(local_error);
            st->done = true;
          }
          st->cv.notify_one();
          return G_SOURCE_REMOVE;
        },
        boxed, [](gpointer data) { delete static_cast<std::shared_ptr<SyncState>*>(data); });

    std::unique_lock<std::mutex> lock(state->mutex);
    const int wait_ms = std::max(1, timeout_ms);
    if (!state->cv.wait_for(lock, std::chrono::milliseconds(wait_ms),
                            [&] { return state->done; })) {
      return nullptr;
    }
    if (!state->error.empty()) {
      error = state->error;
      return nullptr;
    }
    return state->frame;
  }

  bool Stop(std::string&) override {
    stopped_.store(true);
    return true;
  }

 private:
  std::shared_ptr<WidgetWeakHolder> holder_;
  std::atomic<bool> stopped_{false};
};

class Gtk4WindowCaptureTarget : public CaptureTarget {
 public:
  Gtk4WindowCaptureTarget(GtkWidget* widget, std::string name)
      : holder_(std::make_shared<WidgetWeakHolder>(widget)), name_(std::move(name)) {}

  CaptureSourceType Type() const override { return CaptureSourceType::Window; }
  std::string Name() const override { return name_; }

  std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions&,
                                      double,
                                      const std::atomic<bool>& cancel,
                                      std::string& error) override {
    if (cancel.load()) {
      return nullptr;
    }
    GtkWidget* widget = holder_->Lock();
    if (!widget) {
      error = "Target window is no longer available";
      return nullptr;
    }
    g_object_unref(widget);
    return std::make_unique<Gtk4WindowCaptureStream>(holder_);
  }

 private:
  std::shared_ptr<WidgetWeakHolder> holder_;
  std::string name_;
};

}  // namespace

bool CaptureBackendSupported() {
  if (!gdk_display_get_default()) {
    linux_gtk::InitCheck();
  }
  return gdk_display_get_default() != nullptr;
}

bool CaptureDirectSupported(CaptureSourceType type) {
  return type == CaptureSourceType::Window && CaptureBackendSupported();
}

bool CapturePickerSupported() { return false; }
bool CaptureEncodingSupported() { return false; }

std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display>) { return nullptr; }

std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window> window) {
  if (!CaptureBackendSupported() || !window) {
    return nullptr;
  }
  void* native = window->GetNativeObject();
  if (!native || !GTK_IS_WINDOW(native) || gtk_widget_in_destruction(GTK_WIDGET(native))) {
    return nullptr;
  }
  std::string name = window->GetTitle();
  if (name.empty()) {
    name = "Window";
  }
  return std::make_shared<Gtk4WindowCaptureTarget>(GTK_WIDGET(native), std::move(name));
}

void SelectCaptureTarget(const CaptureSourceSelectionOptions&,
                         std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) {
  callback(false, nullptr);
}

std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame& frame) {
  if (frame.width <= 0 || frame.height <= 0 ||
      frame.pixels.size() != static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height) * 4) {
    return nullptr;
  }

  GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, frame.width, frame.height);
  if (!pixbuf) {
    return nullptr;
  }

  guchar* dst_pixels = gdk_pixbuf_get_pixels(pixbuf);
  const int dst_stride = gdk_pixbuf_get_rowstride(pixbuf);
  const size_t src_stride = static_cast<size_t>(frame.width) * 4;

  // Convert top-down premultiplied BGRA (gdk_texture_download) to straight RGBA (GdkPixbuf).
  for (int y = 0; y < frame.height; ++y) {
    const uint8_t* src = frame.pixels.data() + static_cast<size_t>(y) * src_stride;
    guchar* dst = dst_pixels + static_cast<size_t>(y) * static_cast<size_t>(dst_stride);
    for (int x = 0; x < frame.width; ++x) {
      const uint8_t b = src[x * 4 + 0];
      const uint8_t g = src[x * 4 + 1];
      const uint8_t r = src[x * 4 + 2];
      const uint8_t a = src[x * 4 + 3];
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
        dst[x * 4 + 0] = static_cast<guchar>(std::min<unsigned>(255, (r * 255u + a / 2u) / a));
        dst[x * 4 + 1] = static_cast<guchar>(std::min<unsigned>(255, (g * 255u + a / 2u) / a));
        dst[x * 4 + 2] = static_cast<guchar>(std::min<unsigned>(255, (b * 255u + a / 2u) / a));
        dst[x * 4 + 3] = a;
      }
    }
  }

  gchar* png_buf = nullptr;
  gsize png_len = 0;
  GError* gerr = nullptr;
  const gboolean saved =
      gdk_pixbuf_save_to_buffer(pixbuf, &png_buf, &png_len, "png", &gerr, nullptr);
  g_object_unref(pixbuf);
  if (!saved || !png_buf || png_len == 0) {
    NATIVEAPI_LOG_ERROR("ScreenCapturer",
                        "gdk_pixbuf_save_to_buffer failed: "
                            << (gerr && gerr->message ? gerr->message : "unknown"));
    g_clear_error(&gerr);
    g_free(png_buf);
    return nullptr;
  }

  gchar* b64 = g_base64_encode(reinterpret_cast<const guchar*>(png_buf), png_len);
  g_free(png_buf);
  if (!b64) {
    return nullptr;
  }
  std::string base64_str(b64);
  g_free(b64);
  return Image::FromBase64(base64_str);
}

std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string&,
                                                     int,
                                                     int,
                                                     const ScreenRecordingOptions&,
                                                     std::string& error) {
  error = "Screen recording is not supported on this platform";
  return nullptr;
}

#else

bool CaptureBackendSupported() { return false; }
bool CaptureDirectSupported(CaptureSourceType) { return false; }
bool CapturePickerSupported() { return false; }
bool CaptureEncodingSupported() { return false; }
std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display>) { return nullptr; }
std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window>) { return nullptr; }
void SelectCaptureTarget(const CaptureSourceSelectionOptions&,
                         std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) {
  callback(false, nullptr);
}
std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame&) { return nullptr; }
std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string&,
                                                     int,
                                                     int,
                                                     const ScreenRecordingOptions&,
                                                     std::string& error) {
  error = "Screen recording is not supported on this platform";
  return nullptr;
}

#endif

}  // namespace nativeapi::detail

namespace nativeapi {
bool ScreenCapturer::HasPermission() { return false; }
bool ScreenCapturer::RequestPermission() { return false; }
bool ScreenCapturer::OpenPermissionSettings() { return false; }
}  // namespace nativeapi
