// Linux tray icon implemented via the StatusNotifierItem D-Bus specification.
// https://www.freedesktop.org/wiki/Specifications/StatusNotifierItem/
//
// Uses GDBus (part of GLib/GIO, already a transitive dependency of GTK) so that
// no GPL-licensed libayatana-appindicator dependency is required.

#include <gio/gio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>
#include "gtk_compat_linux.h"
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../foundation/id_allocator.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../tray_icon.h"
#include "../../view.h"
#undef None

namespace nativeapi {

namespace detail {
void RegisterLinuxTrayIcon(TrayIconId id, std::shared_ptr<TrayIcon> tray);
void UnregisterLinuxTrayIcon(TrayIconId id);
}  // namespace detail

namespace {
std::string DefaultTrayIdentifier() {
  if (auto* app = g_application_get_default()) {
    const char* id = g_application_get_application_id(app);
    if (id && *id) return id;
  }
  gchar* executable = g_file_read_link("/proc/self/exe", nullptr);
  if (executable) {
    gchar* basename = g_path_get_basename(executable);
    gchar* utf8 = g_filename_to_utf8(basename, -1, nullptr, nullptr, nullptr);
    std::string result = utf8 ? utf8 : "";
    g_free(utf8);
    g_free(basename);
    g_free(executable);
    // Linux adds this marker when a running executable has been replaced.
    const std::string deleted = " (deleted)";
    if (result.size() >= deleted.size() &&
        result.compare(result.size() - deleted.size(), deleted.size(), deleted) == 0) {
      result.resize(result.size() - deleted.size());
    }
    if (!result.empty()) return result;
  }
  const char* name = g_get_prgname();
  return name && *name && g_utf8_validate(name, -1, nullptr) ? name : "nativeapi";
}

// Reserve live names rather than using the object ID or PID, which change
// between sessions. Explicit names also reserve their spelling for defaults.
struct TrayIdentifiers {
  std::mutex mutex;
  std::unordered_map<std::string, size_t> users;
};

TrayIdentifiers& Identifiers() {
  static TrayIdentifiers identifiers;
  return identifiers;
}

std::string AcquireIdentifier(const std::string& requested) {
  auto& identifiers = Identifiers();
  std::lock_guard<std::mutex> lock(identifiers.mutex);
  std::string result = requested;
  if (result.empty() || result.find('\0') != std::string::npos ||
      !g_utf8_validate(result.c_str(), -1, nullptr)) {
    const std::string base = DefaultTrayIdentifier();
    result = base;
    for (size_t suffix = 2; identifiers.users.count(result); ++suffix) {
      result = base + "-" + std::to_string(suffix);
    }
  }
  ++identifiers.users[result];
  return result;
}

void ReleaseIdentifier(const std::string& identifier) {
  auto& identifiers = Identifiers();
  std::lock_guard<std::mutex> lock(identifiers.mutex);
  auto found = identifiers.users.find(identifier);
  if (found != identifiers.users.end() && --found->second == 0) {
    identifiers.users.erase(found);
  }
}
}  // namespace

static constexpr char kKdeWatcher[] = "org.kde.StatusNotifierWatcher";

// ── D-Bus introspection XML for org.kde.StatusNotifierItem ───────────────────

static const char kSniIntrospectionXml[] =
    "<node>"
    "  <interface name='org.kde.StatusNotifierItem'>"
    "    <property name='Category'           type='s'        access='read'/>"
    "    <property name='Id'                 type='s'        access='read'/>"
    "    <property name='Title'              type='s'        access='read'/>"
    "    <property name='Status'             type='s'        access='read'/>"
    "    <property name='WindowId'           type='i'        access='read'/>"
    "    <property name='IconName'           type='s'        access='read'/>"
    "    <property name='IconPixmap'         type='a(iiay)'  access='read'/>"
    "    <property name='OverlayIconName'    type='s'        access='read'/>"
    "    <property name='OverlayIconPixmap'  type='a(iiay)'  access='read'/>"
    "    <property name='AttentionIconName'  type='s'        access='read'/>"
    "    <property name='AttentionIconPixmap' type='a(iiay)' access='read'/>"
    "    <property name='AttentionMovieName' type='s'        access='read'/>"
    "    <property name='ToolTip'            type='(sa(iiay)ss)' access='read'/>"
    "    <property name='ItemIsMenu'         type='b'        access='read'/>"
    "    <property name='Menu'               type='o'        access='read'/>"
    "    <property name='XAyatanaLabel'      type='s'        access='read'/>"
    "    <property name='XAyatanaLabelGuide' type='s'        access='read'/>"
    "    <method name='ContextMenu'>"
    "      <arg type='i' direction='in' name='x'/>"
    "      <arg type='i' direction='in' name='y'/>"
    "    </method>"
    "    <method name='Activate'>"
    "      <arg type='i' direction='in' name='x'/>"
    "      <arg type='i' direction='in' name='y'/>"
    "    </method>"
    "    <method name='SecondaryActivate'>"
    "      <arg type='i' direction='in' name='x'/>"
    "      <arg type='i' direction='in' name='y'/>"
    "    </method>"
    "    <method name='Scroll'>"
    "      <arg type='i' direction='in' name='delta'/>"
    "      <arg type='s' direction='in' name='orientation'/>"
    "    </method>"
    "    <signal name='NewTitle'/>"
    "    <signal name='NewIcon'/>"
    "    <signal name='NewAttentionIcon'/>"
    "    <signal name='NewOverlayIcon'/>"
    "    <signal name='NewToolTip'/>"
    "    <signal name='XAyatanaNewLabel'>"
    "      <arg type='s' name='label'/>"
    "      <arg type='s' name='guide'/>"
    "    </signal>"
    "    <signal name='NewStatus'>"
    "      <arg type='s' name='status'/>"
    "    </signal>"
    "  </interface>"
    "</node>";

static const char kDbusMenuIntrospectionXml[] =
    "<node>"
    "  <interface name='com.canonical.dbusmenu'>"
    "    <property name='Version' type='u' access='read'/>"
    "    <property name='TextDirection' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='IconThemePath' type='as' access='read'/>"
    "    <method name='GetLayout'>"
    "      <arg type='i' name='parentId' direction='in'/>"
    "      <arg type='i' name='recursionDepth' direction='in'/>"
    "      <arg type='as' name='propertyNames' direction='in'/>"
    "      <arg type='u' name='revision' direction='out'/>"
    "      <arg type='(ia{sv}av)' name='layout' direction='out'/>"
    "    </method>"
    "    <method name='GetGroupProperties'>"
    "      <arg type='ai' name='ids' direction='in'/>"
    "      <arg type='as' name='propertyNames' direction='in'/>"
    "      <arg type='a(ia{sv})' name='properties' direction='out'/>"
    "    </method>"
    "    <method name='GetProperty'>"
    "      <arg type='i' name='id' direction='in'/>"
    "      <arg type='s' name='name' direction='in'/>"
    "      <arg type='v' name='value' direction='out'/>"
    "    </method>"
    "    <method name='Event'>"
    "      <arg type='i' name='id' direction='in'/>"
    "      <arg type='s' name='eventId' direction='in'/>"
    "      <arg type='v' name='data' direction='in'/>"
    "      <arg type='u' name='timestamp' direction='in'/>"
    "    </method>"
    "    <method name='EventGroup'>"
    "      <arg type='a(isvu)' name='events' direction='in'/>"
    "      <arg type='ai' name='idErrors' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShow'>"
    "      <arg type='i' name='id' direction='in'/>"
    "      <arg type='b' name='needUpdate' direction='out'/>"
    "    </method>"
    "    <method name='AboutToShowGroup'>"
    "      <arg type='ai' name='ids' direction='in'/>"
    "      <arg type='ai' name='updatesNeeded' direction='out'/>"
    "      <arg type='ai' name='idErrors' direction='out'/>"
    "    </method>"
    "    <signal name='ItemsPropertiesUpdated'>"
    "      <arg type='a(ia{sv})' name='updatedProps'/>"
    "      <arg type='a(ias)' name='removedProps'/>"
    "    </signal>"
    "    <signal name='LayoutUpdated'>"
    "      <arg type='u' name='revision'/>"
    "      <arg type='i' name='parent'/>"
    "    </signal>"
    "    <signal name='ItemActivationRequested'>"
    "      <arg type='i' name='id'/>"
    "      <arg type='u' name='timestamp'/>"
    "    </signal>"
    "  </interface>"
    "</node>";

// ── Icon pixel-data conversion ───────────────────────────────────────────────

// Returns a GVariant of type a(iiay) containing one entry for the supplied
// pixbuf (or an empty array when pixbuf is nullptr).  Each pixel is encoded as
// four bytes in network byte order: Alpha, Red, Green, Blue (ARGB32).
static GVariant* PixbufToSniIconPixmaps(GdkPixbuf* pixbuf, const GdkRGBA* foreground = nullptr) {
  GVariantBuilder array_builder;
  g_variant_builder_init(&array_builder, G_VARIANT_TYPE("a(iiay)"));

  if (pixbuf) {
    const int width = gdk_pixbuf_get_width(pixbuf);
    const int height = gdk_pixbuf_get_height(pixbuf);
    const int rowstride = gdk_pixbuf_get_rowstride(pixbuf);
    const int n_channels = gdk_pixbuf_get_n_channels(pixbuf);
    const gboolean has_alpha = gdk_pixbuf_get_has_alpha(pixbuf);
    const guchar* pixels = gdk_pixbuf_get_pixels(pixbuf);

    std::vector<uint8_t> argb;
    argb.reserve(static_cast<size_t>(width * height * 4));

    for (int row = 0; row < height; ++row) {
      const guchar* p = pixels + row * rowstride;
      for (int col = 0; col < width; ++col) {
        const uint8_t r = foreground ? static_cast<uint8_t>(foreground->red * 255 + 0.5) : p[0];
        const uint8_t g = foreground ? static_cast<uint8_t>(foreground->green * 255 + 0.5) : p[1];
        const uint8_t b = foreground ? static_cast<uint8_t>(foreground->blue * 255 + 0.5) : p[2];
        const uint8_t a = has_alpha ? p[3] : 255u;
        argb.push_back(a);
        argb.push_back(r);
        argb.push_back(g);
        argb.push_back(b);
        p += n_channels;
      }
    }

    GVariantBuilder entry_builder;
    g_variant_builder_init(&entry_builder, G_VARIANT_TYPE("(iiay)"));
    g_variant_builder_add(&entry_builder, "i", width);
    g_variant_builder_add(&entry_builder, "i", height);
    g_variant_builder_add_value(
        &entry_builder,
        g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, argb.data(), argb.size(), sizeof(uint8_t)));
    g_variant_builder_add_value(&array_builder, g_variant_builder_end(&entry_builder));
  }

  return g_variant_builder_end(&array_builder);
}

// ── Private implementation ───────────────────────────────────────────────────

class TrayIcon::Impl {
 public:
  struct State : std::enable_shared_from_this<State> {
    struct WrapperEntry {
      TrayIcon* ptr = nullptr;
      std::shared_ptr<std::atomic<bool>> alive;
    };

    TrayIcon* owner_ = nullptr;
    std::mutex wrappers_mutex_;
    std::vector<WrapperEntry> wrappers_;
    TrayIconId id_;
    const std::string identifier_;

  std::shared_ptr<Image> image_;
  bool icon_template_ = false;
  GdkRGBA foreground_{1, 1, 1, 1};
  guint appearance_timer_ = 0;
  guint appearance_subscription_ = 0;
  GFileMonitor* palette_monitor_ = nullptr;
  gulong palette_monitor_handler_ = 0;
  std::string monitored_palette_path_;
  mutable std::string cached_palette_path_;
  mutable bool palette_stat_valid_ = false;
  mutable bool palette_exists_ = false;
  mutable dev_t cached_palette_dev_ = 0;
  mutable ino_t cached_palette_ino_ = 0;
  mutable off_t cached_palette_size_ = 0;
  mutable struct timespec cached_palette_mtim_{0, 0};
  mutable struct timespec cached_palette_ctim_{0, 0};
  mutable std::optional<GdkRGBA> cached_palette_color_;
  const bool dark_shell_panel_ = UsesDarkShellPanel();
  guint32 color_scheme_ = 0;
  Size icon_size_ = Size{18, 18};
  TrayIconPosition icon_position_ = TrayIconPosition::Left;
  std::shared_ptr<View> content_view_;
  std::optional<std::string> title_;
  std::optional<std::string> tooltip_;
  std::shared_ptr<Menu> context_menu_;
  std::weak_ptr<Menu> local_popup_;
  std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
  bool visible_;
  ContextMenuTrigger context_menu_trigger_;

  // D-Bus state
  GDBusConnection* connection_;
  guint registration_id_;
  guint menu_registration_id_;
  guint name_owner_id_;
  guint watcher_watch_id_;
  bool name_acquired_ = false;
  std::string registered_watcher_owner_;
  std::string service_name_;
#if NATIVEAPI_GTK4
  std::unordered_map<int, std::weak_ptr<MenuItem>> dbusmenu_items_;
#else
  struct DbusMenuWidgetRef {
    GtkWidget* widget = nullptr;
    explicit DbusMenuWidgetRef(GtkWidget* w) : widget(w) {
      if (widget) {
        g_object_add_weak_pointer(G_OBJECT(widget), reinterpret_cast<gpointer*>(&widget));
      }
    }
    ~DbusMenuWidgetRef() {
      if (widget) {
        g_object_remove_weak_pointer(G_OBJECT(widget), reinterpret_cast<gpointer*>(&widget));
        widget = nullptr;
      }
    }
    DbusMenuWidgetRef(const DbusMenuWidgetRef&) = delete;
    DbusMenuWidgetRef& operator=(const DbusMenuWidgetRef&) = delete;
  };
  std::unordered_map<int, std::unique_ptr<DbusMenuWidgetRef>> dbusmenu_items_;
  std::unordered_map<GtkWidget*, int> dbusmenu_item_ids_;
  int next_dbusmenu_item_id_ = 0;
#endif
  // dbusmenu ids the host reported open (0 is the root menu), so that a repeated
  // "opened" or a missing "closed" still yields one event of each.
  std::unordered_set<int> open_dbusmenus_;
  unsigned int menu_revision_;
  gint64 last_activate_us_ = 0;
  std::unordered_map<std::string, bool> gnome_shell_callers_;

  explicit State(TrayIcon* owner, const std::string& identifier)
      : owner_(owner),
        identifier_(AcquireIdentifier(identifier)),
        image_(nullptr),
        title_(std::nullopt),
        tooltip_(std::nullopt),
        context_menu_(nullptr),
        visible_(false),
        context_menu_trigger_(ContextMenuTrigger::None),
        connection_(nullptr),
        registration_id_(0),
        menu_registration_id_(0),
        name_owner_id_(0),
        watcher_watch_id_(0),
        menu_revision_(1) {
    id_ = IdAllocator::Allocate<TrayIcon>();
  }

  ~State() {
    Cleanup();
    ReleaseIdentifier(identifier_);
  }

  std::shared_ptr<std::atomic<bool>> AttachWrapper(TrayIcon* wrapper) {
    auto alive = std::make_shared<std::atomic<bool>>(true);
    std::lock_guard<std::mutex> lock(wrappers_mutex_);
    wrappers_.push_back({wrapper, alive});
    return alive;
  }

  void DetachWrapper(TrayIcon* wrapper, const std::shared_ptr<std::atomic<bool>>& alive) {
    if (alive) {
      alive->store(false, std::memory_order_release);
    }
    std::lock_guard<std::mutex> lock(wrappers_mutex_);
    wrappers_.erase(
        std::remove_if(wrappers_.begin(), wrappers_.end(),
                       [wrapper](const WrapperEntry& entry) { return entry.ptr == wrapper; }),
        wrappers_.end());
    if (owner_ == wrapper) {
      owner_ = nullptr;
    }
  }

  template <typename EventType>
  void EmitTrayEvent() {
    auto keep_alive = shared_from_this();
    const TrayIconId id = id_;
    std::vector<WrapperEntry> snapshot;
    {
      std::lock_guard<std::mutex> lock(wrappers_mutex_);
      snapshot = wrappers_;
    }
    for (const auto& entry : snapshot) {
      if (entry.alive && entry.alive->load(std::memory_order_acquire) && entry.ptr) {
        entry.ptr->Emit<EventType>(id);
      }
    }
  }

  std::string PalettePath() const {
    const char* override_dir = g_getenv("OMARCHY_STATE_DIR");
    const char* state_dir = g_getenv("XDG_STATE_HOME");
    const std::string state =
        state_dir ? state_dir : std::string(g_get_home_dir()) + "/.local/state";
    return override_dir ? std::string(override_dir) + "/theme/colors.toml"
                        : state + "/omarchy/current/theme/colors.toml";
  }

  std::optional<GdkRGBA> ReadPaletteForeground() const {
    // Omarchy's bar uses this palette rather than GTK's application theme.
    // Stat before reading so idle timer ticks never re-open or parse colors.toml.
    const std::string palette = PalettePath();
    struct stat st{};
    const bool exists = (stat(palette.c_str(), &st) == 0);
    if (!exists) {
      cached_palette_path_ = palette;
      palette_stat_valid_ = true;
      palette_exists_ = false;
      cached_palette_color_.reset();
      return std::nullopt;
    }

    if (palette_stat_valid_ && palette_exists_ && cached_palette_path_ == palette &&
        st.st_dev == cached_palette_dev_ && st.st_ino == cached_palette_ino_ &&
        st.st_size == cached_palette_size_ &&
        st.st_mtim.tv_sec == cached_palette_mtim_.tv_sec &&
        st.st_mtim.tv_nsec == cached_palette_mtim_.tv_nsec &&
        st.st_ctim.tv_sec == cached_palette_ctim_.tv_sec &&
        st.st_ctim.tv_nsec == cached_palette_ctim_.tv_nsec) {
      return cached_palette_color_;
    }

    cached_palette_path_ = palette;
    palette_stat_valid_ = true;
    palette_exists_ = true;
    cached_palette_dev_ = st.st_dev;
    cached_palette_ino_ = st.st_ino;
    cached_palette_size_ = st.st_size;
    cached_palette_mtim_ = st.st_mtim;
    cached_palette_ctim_ = st.st_ctim;
    cached_palette_color_.reset();

    gchar* contents = nullptr;
    if (g_file_get_contents(palette.c_str(), &contents, nullptr, nullptr)) {
      std::istringstream lines(contents);
      g_free(contents);
      std::unordered_map<std::string, std::string> colors;
      std::string line;
      while (std::getline(lines, line)) {
        const auto equal = line.find('=');
        if (equal == std::string::npos)
          continue;
        std::string key = line.substr(0, equal);
        const auto first = key.find_first_not_of(" \t");
        if (first == std::string::npos)
          continue;
        key.erase(0, first);
        key.erase(key.find_last_not_of(" \t") + 1);
        const auto quote = line.find_first_of("\"'", equal + 1);
        if (quote == std::string::npos)
          continue;
        const auto end = line.find(line[quote], quote + 1);
        if (end != std::string::npos)
          colors[key] = line.substr(quote + 1, end - quote - 1);
      }
      for (const char* key : {"foreground", "fg", "color7"}) {
        auto it = colors.find(key);
        GdkRGBA color;
        if (it != colors.end() && gdk_rgba_parse(&color, it->second.c_str())) {
          cached_palette_color_ = color;
          break;
        }
      }
    }
    return cached_palette_color_;
  }

  static bool UsesDarkShellPanel() {
    // GNOME Shell (including Ubuntu's ubuntu:GNOME session) keeps its top
    // bar dark even when the portal requests light application windows.
    // Classic uses a separate, light panel theme.
    const char* desktop = g_getenv("XDG_CURRENT_DESKTOP");
    if (!desktop || g_strcmp0(g_getenv("XDG_SESSION_DESKTOP"), "gnome-classic") == 0)
      return false;
    gchar** names = g_strsplit(desktop, ":", -1);
    const bool dark = g_strv_contains(names, "GNOME") && !g_strv_contains(names, "GNOME-Classic");
    g_strfreev(names);
    return dark;
  }

  GdkRGBA ReadForeground() const {
    if (auto palette_color = ReadPaletteForeground()) {
      return *palette_color;
    }
    if (dark_shell_panel_ || color_scheme_ == 1)
      return GdkRGBA{1, 1, 1, 1};
    if (color_scheme_ == 2)
      return GdkRGBA{0, 0, 0, 1};
#if NATIVEAPI_GTK4
    if (GtkSettings* settings = gtk_settings_get_default()) {
      gboolean prefer_dark = FALSE;
      g_object_get(settings, "gtk-application-prefer-dark-theme", &prefer_dark, nullptr);
      return prefer_dark ? GdkRGBA{1, 1, 1, 1} : GdkRGBA{0, 0, 0, 1};
    }
#else
    // No portal preference: use a fresh context without application CSS.
    if (gdk_screen_get_default()) {
      GtkWidgetPath* path = gtk_widget_path_new();
      gtk_widget_path_append_type(path, GTK_TYPE_WINDOW);
      GtkStyleContext* context = gtk_style_context_new();
      gtk_style_context_set_path(context, path);
      GdkRGBA color{1, 1, 1, 1};
      gtk_style_context_get_color(context, GTK_STATE_FLAG_NORMAL, &color);
      g_object_unref(context);
      gtk_widget_path_unref(path);
      return color;
    }
#endif
    return GdkRGBA{1, 1, 1, 1};
  }

  void RefreshAppearance() {
    if (!icon_template_)
      return;
    const auto color = ReadForeground();
    if (gdk_rgba_equal(&color, &foreground_))
      return;
    foreground_ = color;
    EmitSignal("NewIcon");
  }

  void SetColorScheme(GVariant* value) {
    // Some older portals wrap the Read result in another variant.
    GVariant* unwrapped = g_variant_ref(value);
    while (g_variant_is_of_type(unwrapped, G_VARIANT_TYPE_VARIANT)) {
      GVariant* next = g_variant_get_variant(unwrapped);
      g_variant_unref(unwrapped);
      unwrapped = next;
    }
    if (g_variant_is_of_type(unwrapped, G_VARIANT_TYPE_UINT32)) {
      color_scheme_ = g_variant_get_uint32(unwrapped);
    }
    g_variant_unref(unwrapped);
    RefreshAppearance();
  }

  static void OnPaletteFileChanged(GFileMonitor*,
                                   GFile*,
                                   GFile*,
                                   GFileMonitorEvent,
                                   gpointer data) {
    if (auto* self = static_cast<State*>(data)) {
      self->palette_stat_valid_ = false;
      self->RefreshAppearance();
    }
  }

  void WatchAppearance() {
    if (appearance_timer_ || palette_monitor_)
      return;
    if (connection_) {
      appearance_subscription_ = g_dbus_connection_signal_subscribe(
          connection_, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Settings",
          "SettingChanged", "/org/freedesktop/portal/desktop", nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
          [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
             GVariant* parameters, gpointer data) {
            const gchar* ns;
            const gchar* key;
            GVariant* value;
            g_variant_get(parameters, "(&s&sv)", &ns, &key, &value);
            if (g_strcmp0(ns, "org.freedesktop.appearance") == 0 &&
                g_strcmp0(key, "color-scheme") == 0) {
              static_cast<State*>(data)->SetColorScheme(value);
            }
            g_variant_unref(value);
          },
          this, nullptr);
      GVariant* result = g_dbus_connection_call_sync(
          connection_, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
          "org.freedesktop.portal.Settings", "Read",
          g_variant_new("(ss)", "org.freedesktop.appearance", "color-scheme"),
          G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 250, nullptr, nullptr);
      if (result) {
        GVariant* value = g_variant_get_child_value(result, 0);
        SetColorScheme(value);
        g_variant_unref(value);
        g_variant_unref(result);
      }
    }

    monitored_palette_path_ = PalettePath();
    if (GFile* palette_file = g_file_new_for_path(monitored_palette_path_.c_str())) {
      palette_monitor_ = g_file_monitor_file(palette_file, G_FILE_MONITOR_NONE, nullptr, nullptr);
      g_object_unref(palette_file);
      if (palette_monitor_) {
        palette_monitor_handler_ = g_signal_connect(
            palette_monitor_, "changed", G_CALLBACK(&State::OnPaletteFileChanged), this);
      }
    }

    foreground_ = ReadForeground();
    // Lightweight fallback for ancestor symlink swaps (e.g. omarchy/current) and
    // desktops without a settings portal. ReadPaletteForeground() checks stat()
    // metadata and skips reading colors.toml unless it actually changed.
    appearance_timer_ = g_timeout_add_seconds(
        1,
        [](gpointer data) -> gboolean {
          static_cast<State*>(data)->RefreshAppearance();
          return G_SOURCE_CONTINUE;
        },
        this);
  }

  void StopWatchingAppearance() {
    if (appearance_timer_)
      g_source_remove(appearance_timer_);
    appearance_timer_ = 0;
    if (palette_monitor_) {
      if (palette_monitor_handler_) {
        g_signal_handler_disconnect(palette_monitor_, palette_monitor_handler_);
        palette_monitor_handler_ = 0;
      }
      g_file_monitor_cancel(palette_monitor_);
      g_object_unref(palette_monitor_);
      palette_monitor_ = nullptr;
    }
    monitored_palette_path_.clear();
    if (connection_ && appearance_subscription_) {
      g_dbus_connection_signal_unsubscribe(connection_, appearance_subscription_);
    }
    appearance_subscription_ = 0;
  }

  // Connect to the session bus, register the SNI object, and request a
  // well-known service name.  Returns false on error (icon will be invisible).
  bool Init() {
    GError* error = nullptr;
    // One private connection per icon, not the shared one from g_bus_get_sync().
    // A watcher that is given a bus name looks for the item at the fixed path
    // /StatusNotifierItem, and a connection can export only one object there: on
    // the shared connection every icon after the first failed to register. With
    // its own connection each icon also has its own unique name, which vanishes
    // when the icon is destroyed — that is what makes the shell drop the icon.
    gchar* address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (address) {
      connection_ = g_dbus_connection_new_for_address_sync(
          address,
          static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                            G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
          nullptr, nullptr, &error);
      g_free(address);
    }
    if (connection_) {
      g_dbus_connection_set_exit_on_close(connection_, FALSE);
    }
    if (!connection_) {
      if (error) {
        NATIVEAPI_LOG_WARN("TrayIcon", "SNI: D-Bus session connection failed: " << error->message);
        g_error_free(error);
      }
      return false;
    }

    static std::atomic<int> next_sni_index{1};
    service_name_ = "org.kde.StatusNotifierItem-" +
                    std::to_string(static_cast<long>(getpid())) + "-" +
                    std::to_string(next_sni_index++);

    GDBusNodeInfo* node_info = g_dbus_node_info_new_for_xml(kSniIntrospectionXml, &error);
    if (!node_info) {
      if (error) {
        NATIVEAPI_LOG_WARN("TrayIcon", "SNI: Bad introspection XML: " << error->message);
        g_error_free(error);
      }
      return false;
    }

    GDBusInterfaceInfo* iface_info =
        g_dbus_node_info_lookup_interface(node_info, "org.kde.StatusNotifierItem");

    static const GDBusInterfaceVTable vtable = {
        &State::OnMethodCall,
        &State::OnGetProperty,
        nullptr  // no writable properties
    };

    registration_id_ = g_dbus_connection_register_object(connection_, "/StatusNotifierItem",
                                                          iface_info, &vtable,
                                                          this,     // user_data
                                                          nullptr,  // user_data_free_func
                                                          &error);
    g_dbus_node_info_unref(node_info);

    if (registration_id_ == 0) {
      if (error) {
        NATIVEAPI_LOG_WARN("TrayIcon", "SNI: Object registration failed: " << error->message);
        g_error_free(error);
      }
      return false;
    }

    GDBusNodeInfo* menu_node_info =
        g_dbus_node_info_new_for_xml(kDbusMenuIntrospectionXml, &error);
    if (!menu_node_info) {
      if (error) {
        NATIVEAPI_LOG_WARN("TrayIcon", "SNI: Bad dbusmenu introspection XML: " << error->message);
        g_error_free(error);
      }
      return false;
    }

    GDBusInterfaceInfo* menu_iface_info =
        g_dbus_node_info_lookup_interface(menu_node_info, "com.canonical.dbusmenu");

    static const GDBusInterfaceVTable menu_vtable = {
        &State::OnMenuMethodCall,
        &State::OnMenuGetProperty,
        nullptr  // no writable properties
    };

    menu_registration_id_ = g_dbus_connection_register_object(
        connection_, "/StatusNotifierItem/Menu", menu_iface_info, &menu_vtable, this, nullptr,
        &error);
    g_dbus_node_info_unref(menu_node_info);

    if (menu_registration_id_ == 0) {
      if (error) {
        NATIVEAPI_LOG_WARN("TrayIcon", "SNI: dbusmenu object registration failed: " << error->message);
        g_error_free(error);
      }
      return false;
    }

    name_owner_id_ = g_bus_own_name_on_connection(connection_, service_name_.c_str(),
                                                   G_BUS_NAME_OWNER_FLAGS_NONE,
                                                   &State::OnNameAcquired,
                                                   &State::OnNameLost, this, nullptr);
    watcher_watch_id_ = g_bus_watch_name_on_connection(
        connection_, kKdeWatcher, G_BUS_NAME_WATCHER_FLAGS_NONE,
        &State::OnWatcherAppeared, &State::OnWatcherVanished, this, nullptr);
    return true;
  }

  void ClearDbusMenuItems() {
    dbusmenu_items_.clear();
#if !NATIVEAPI_GTK4
    dbusmenu_item_ids_.clear();
#endif
  }

  void Cleanup() {
    lifetime_.reset();
    owner_ = nullptr;
    ClearDbusMenuItems();
    open_dbusmenus_.clear();
    auto popup = local_popup_.lock();
    local_popup_.reset();
    if (popup) {
#if NATIVEAPI_GTK4
      popup->Close();
#else
      gtk_menu_popdown(GTK_MENU(popup->GetNativeObject()));
#endif
    }
    StopWatchingAppearance();

    if (watcher_watch_id_ != 0) {
      g_bus_unwatch_name(watcher_watch_id_);
      watcher_watch_id_ = 0;
    }
    if (name_owner_id_ != 0) {
      g_bus_unown_name(name_owner_id_);
      name_owner_id_ = 0;
    }
    if (connection_ && registration_id_ != 0) {
      g_dbus_connection_unregister_object(connection_, registration_id_);
      registration_id_ = 0;
    }
    if (connection_ && menu_registration_id_ != 0) {
      g_dbus_connection_unregister_object(connection_, menu_registration_id_);
      menu_registration_id_ = 0;
    }
    if (connection_) {
      // The connection is ours alone: closing it releases the names right away
      // instead of whenever the last reference happens to go.
      g_dbus_connection_flush_sync(connection_, nullptr, nullptr);
      g_dbus_connection_close_sync(connection_, nullptr, nullptr);
      g_object_unref(connection_);
      connection_ = nullptr;
    }
  }

  void EmitSignal(const char* signal_name, GVariant* params = nullptr) {
    if (!connection_ || registration_id_ == 0) return;
    GError* error = nullptr;
    g_dbus_connection_emit_signal(connection_, nullptr, "/StatusNotifierItem",
                                   "org.kde.StatusNotifierItem", signal_name, params, &error);
    if (error) {
      NATIVEAPI_LOG_WARN("TrayIcon",
                         "SNI: failed to emit signal '" << signal_name << "': " << error->message);
      g_error_free(error);
    }
  }

  // The host shows an exported menu itself, on a secondary click (and on GNOME
  // also on a primary one). Without one, KDE calls ContextMenu instead.
  bool ShouldExposeMenu() const {
    return context_menu_ != nullptr && (context_menu_trigger_ == ContextMenuTrigger::Clicked ||
                                        context_menu_trigger_ == ContextMenuTrigger::RightClicked);
  }

  // "No menu" is /NO_DBUSMENU, which KStatusNotifierItem uses and both Plasma and
  // GNOME's extension check for. Plasma takes "/" for a menu, calls dbusmenu there
  // and never falls back to ContextMenu.
  const char* MenuObjectPath() const {
    return ShouldExposeMenu() ? "/StatusNotifierItem/Menu" : "/NO_DBUSMENU";
  }

  // ItemIsMenu asks the host to show the menu on a primary click too (KDE).
  bool ShouldActivateMenu() const {
    return ShouldExposeMenu() && context_menu_trigger_ == ContextMenuTrigger::Clicked;
  }

  void EmitMenuPropertiesChanged() {
    if (!connection_ || registration_id_ == 0) return;

    GVariantBuilder changed;
    GVariantBuilder invalidated;
    g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));
    g_variant_builder_add(&changed, "{sv}", "ItemIsMenu",
                          g_variant_new_boolean(ShouldActivateMenu()));
    g_variant_builder_add(&changed, "{sv}", "Menu",
                          g_variant_new_object_path(MenuObjectPath()));

    GError* error = nullptr;
    g_dbus_connection_emit_signal(
        connection_, nullptr, "/StatusNotifierItem", "org.freedesktop.DBus.Properties",
        "PropertiesChanged",
        g_variant_new("(s@a{sv}@as)", "org.kde.StatusNotifierItem",
                      g_variant_builder_end(&changed), g_variant_builder_end(&invalidated)),
        &error);
    if (error) {
      NATIVEAPI_LOG_WARN("TrayIcon",
                         "SNI: failed to emit PropertiesChanged: " << error->message);
      g_error_free(error);
    }
  }

  // ── D-Bus name callbacks ──────────────────────────────────────────────────

  static void OnNameAcquired(GDBusConnection* conn, const gchar* name, gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (!self) return;
    self->name_acquired_ = true;
    self->RegisterWithWatcher(conn, name);
  }

  static void OnNameLost(GDBusConnection*, const gchar* name, gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (self) self->name_acquired_ = false;
    NATIVEAPI_LOG_WARN("TrayIcon", "SNI: lost D-Bus name " << (name ? name : "(null)"));
  }

  static void OnWatcherAppeared(GDBusConnection* conn, const gchar*, const gchar* name_owner,
                                gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (!self || !self->name_acquired_ || !name_owner) return;
    if (self->registered_watcher_owner_ == name_owner) return;
    self->RegisterWithWatcher(conn, self->service_name_.c_str());
  }

  static void OnWatcherVanished(GDBusConnection*, const gchar*, gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (self) self->registered_watcher_owner_.clear();
  }

  // Try both KDE and Canonical watcher service names.
  void RegisterWithWatcher(GDBusConnection* conn, const gchar* service_name) {
    static const char* const kWatchers[] = {
        kKdeWatcher,
        "com.canonical.StatusNotifierWatcher",
        nullptr,
    };
    for (int i = 0; kWatchers[i]; ++i) {
      GDBusMessage* call = g_dbus_message_new_method_call(
          kWatchers[i], "/StatusNotifierWatcher", kWatchers[i], "RegisterStatusNotifierItem");
      g_dbus_message_set_body(call, g_variant_new("(s)", service_name));
      GDBusMessage* reply = g_dbus_connection_send_message_with_reply_sync(
          conn, call, G_DBUS_SEND_MESSAGE_FLAGS_NONE, 2000, nullptr, nullptr, nullptr);
      g_object_unref(call);
      if (!reply) continue;
      const bool registered =
          g_dbus_message_get_message_type(reply) == G_DBUS_MESSAGE_TYPE_METHOD_RETURN;
      if (registered) {
        const gchar* sender = g_dbus_message_get_sender(reply);
        registered_watcher_owner_ = sender ? sender : "";
      }
      g_object_unref(reply);
      if (registered) return;
    }
    NATIVEAPI_LOG_WARN("TrayIcon", "SNI: no StatusNotifierWatcher found; tray icon may not appear");
  }

  // ── D-Bus method-call handler ─────────────────────────────────────────────

  static void OnMethodCall(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                           const gchar* method_name, GVariant*,
                           GDBusMethodInvocation* invocation, gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (!self) {
      g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                                             "Internal error");
      return;
    }

    // What the host calls, and when:
    // - Activate: a primary click on KDE; a double click on GNOME's AppIndicator
    //   extension, which counts the clicks itself and toggles the exported menu on
    //   a single one.
    // - ContextMenu: a secondary click, on hosts that do not show an exported menu
    //   themselves (KDE with Menu "/"). GNOME never calls it.
    // - SecondaryActivate (middle click) and Scroll have no event yet.
    // Reply first: a listener may run a nested loop, and the host is waiting.
    if (g_strcmp0(method_name, "Activate") == 0) {
      const gchar* sender_name = g_dbus_method_invocation_get_sender(invocation);
      const std::string sender = sender_name ? sender_name : "";
      g_dbus_method_invocation_return_value(invocation, nullptr);
      self->OnActivate(sender);
    } else if (g_strcmp0(method_name, "ContextMenu") == 0) {
      g_dbus_method_invocation_return_value(invocation, nullptr);
      self->EmitTrayEvent<TrayIconRightClickedEvent>();
    } else if (g_strcmp0(method_name, "SecondaryActivate") == 0 ||
               g_strcmp0(method_name, "Scroll") == 0) {
      g_dbus_method_invocation_return_value(invocation, nullptr);
    } else {
      g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR,
                                             G_DBUS_ERROR_UNKNOWN_METHOD,
                                             "Unknown method: %s", method_name);
    }
  }

  // SNI has no double click. GNOME's extension only calls Activate on the second
  // click of a double click, so from gnome-shell it is one. From any other host a
  // second Activate within the desktop's double-click time is one, reported instead
  // of a second click, as NSEvent.clickCount does.
  void OnDoubleClicked() {
    // Event listeners may destroy the tray or replace its menu/trigger.
    auto keep_alive = shared_from_this();
    std::weak_ptr<int> lifetime = lifetime_;
    EmitTrayEvent<TrayIconDoubleClickedEvent>();
    if (!lifetime.expired() && owner_ &&
        context_menu_trigger_ == ContextMenuTrigger::DoubleClicked) {
      owner_->OpenContextMenu();
    }
  }

  void OnActivate(const std::string& sender) {
    auto keep_alive = shared_from_this();
    if (!owner_) return;
    if (IsGnomeShell(sender)) {
      OnDoubleClicked();
      return;
    }
    gint double_click_ms = 400;
    if (GtkSettings* settings = gtk_settings_get_default()) {
      g_object_get(settings, "gtk-double-click-time", &double_click_ms, nullptr);
    }
    const gint64 now = g_get_monotonic_time();
    const bool is_double = last_activate_us_ != 0 &&
                           now - last_activate_us_ <= gint64{double_click_ms} * 1000;
    // A double click ends the pair: a third click starts a new one.
    last_activate_us_ = is_double ? 0 : now;
    if (is_double) {
      OnDoubleClicked();
    } else {
      EmitTrayEvent<TrayIconClickedEvent>();
    }
  }

  // Whether a D-Bus caller is gnome-shell, asked of the bus once per caller.
  bool IsGnomeShell(const std::string& sender) {
    if (sender.empty() || !connection_) return false;
    auto it = gnome_shell_callers_.find(sender);
    if (it != gnome_shell_callers_.end()) return it->second;

    bool is_gnome_shell = false;
    GVariant* reply = g_dbus_connection_call_sync(
        connection_, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "GetConnectionUnixProcessID", g_variant_new("(s)", sender.c_str()),
        G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, nullptr);
    if (reply) {
      guint32 pid = 0;
      g_variant_get(reply, "(u)", &pid);
      g_variant_unref(reply);
      gchar* comm = nullptr;
      const std::string path = "/proc/" + std::to_string(pid) + "/comm";
      if (pid != 0 && g_file_get_contents(path.c_str(), &comm, nullptr, nullptr)) {
        is_gnome_shell = g_strcmp0(g_strstrip(comm), "gnome-shell") == 0;
        g_free(comm);
      }
    }
    gnome_shell_callers_[sender] = is_gnome_shell;
    return is_gnome_shell;
  }

  // ── D-Bus property getter ─────────────────────────────────────────────────

  static GVariant* OnGetProperty(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                                  const gchar* property_name, GError** error,
                                  gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (!self) return nullptr;

    if (g_strcmp0(property_name, "Category") == 0)
      return g_variant_new_string("ApplicationStatus");

    if (g_strcmp0(property_name, "Id") == 0)
      return g_variant_new_string(self->identifier_.c_str());

    // The SNI Title names the application; hosts list the item by it and fall
    // back to it for an empty tooltip. SetTitle's text is the Ayatana label below.
    if (g_strcmp0(property_name, "Title") == 0) {
      const char* name = g_get_application_name();
      return g_variant_new_string(name ? name : self->identifier_.c_str());
    }

    // Drawn next to the icon by hosts that know it (GNOME's AppIndicator
    // extension), as macOS draws the title; KDE and most bars ignore it.
    if (g_strcmp0(property_name, "XAyatanaLabel") == 0)
      return g_variant_new_string(self->title_.value_or("").c_str());
    if (g_strcmp0(property_name, "XAyatanaLabelGuide") == 0)
      return g_variant_new_string("");

    if (g_strcmp0(property_name, "Status") == 0)
      return g_variant_new_string(self->visible_ ? "Active" : "Passive");

    if (g_strcmp0(property_name, "WindowId") == 0)
      return g_variant_new_int32(0);

    if (g_strcmp0(property_name, "IconName") == 0)
      return g_variant_new_string("");  // we use IconPixmap instead

    if (g_strcmp0(property_name, "IconPixmap") == 0) {
      // image_linux.cpp's GetNativeObjectInternal() returns GdkPixbuf* on Linux.
      GdkPixbuf* pb =
          self->image_ ? static_cast<GdkPixbuf*>(self->image_->GetNativeObject()) : nullptr;
      return PixbufToSniIconPixmaps(pb, self->icon_template_ ? &self->foreground_ : nullptr);
    }

    if (g_strcmp0(property_name, "OverlayIconName") == 0) return g_variant_new_string("");
    if (g_strcmp0(property_name, "OverlayIconPixmap") == 0) return PixbufToSniIconPixmaps(nullptr);
    if (g_strcmp0(property_name, "AttentionIconName") == 0) return g_variant_new_string("");
    if (g_strcmp0(property_name, "AttentionIconPixmap") == 0)
      return PixbufToSniIconPixmaps(nullptr);
    if (g_strcmp0(property_name, "AttentionMovieName") == 0) return g_variant_new_string("");

    if (g_strcmp0(property_name, "ToolTip") == 0) {
      // (sa(iiay)ss): iconName, iconPixmap[], title, description. The tooltip
      // is the heading; hosts show an empty one as the item's Title.
      return g_variant_new("(s@a(iiay)ss)", "", PixbufToSniIconPixmaps(nullptr),
                           self->tooltip_.value_or("").c_str(), "");
    }

    if (g_strcmp0(property_name, "ItemIsMenu") == 0)
      return g_variant_new_boolean(self->ShouldActivateMenu());
    if (g_strcmp0(property_name, "Menu") == 0) {
      return g_variant_new_object_path(self->MenuObjectPath());
    }

    if (error) {
      *error = g_error_new(G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
                           "Unknown property: %s", property_name);
    }
    return nullptr;
  }

#if NATIVEAPI_GTK4
  int RegisterDbusMenuItem(const std::shared_ptr<MenuItem>& item) {
    int id = static_cast<int>(item->GetId() & 0x7fffffff);
    if (id == 0) {
      id = 1;
    }
    dbusmenu_items_[id] = item;
    return id;
  }

  void AppendMenuItemProperties(GVariantBuilder* props, const std::shared_ptr<MenuItem>& item) {
    const bool is_separator = item && item->GetType() == MenuItemType::Separator;
    const bool enabled = item ? item->IsEnabled() : true;
    const bool visible = true;

    g_variant_builder_add(props, "{sv}", "enabled", g_variant_new_boolean(enabled));
    g_variant_builder_add(props, "{sv}", "visible", g_variant_new_boolean(visible));

    if (is_separator) {
      g_variant_builder_add(props, "{sv}", "type", g_variant_new_string("separator"));
      return;
    }

    if (item) {
      if (auto label = item->GetLabel(); label && !label->empty()) {
        g_variant_builder_add(props, "{sv}", "label", g_variant_new_string(label->c_str()));
      }
      if (item->GetType() == MenuItemType::Checkbox || item->GetType() == MenuItemType::Radio) {
        const bool is_radio = item->GetType() == MenuItemType::Radio;
        g_variant_builder_add(props, "{sv}", "toggle-type",
                              g_variant_new_string(is_radio ? "radio" : "checkmark"));
        g_variant_builder_add(
            props, "{sv}", "toggle-state",
            g_variant_new_int32(item->GetState() == MenuItemState::Checked ? 1 : 0));
      }
      if (item->GetSubmenu()) {
        g_variant_builder_add(props, "{sv}", "children-display", g_variant_new_string("submenu"));
      }
    }
  }

  GVariant* BuildDbusMenuLayoutItem(const std::shared_ptr<MenuItem>& item, int item_id) {
    GVariantBuilder props;
    GVariantBuilder children;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));

    if (item) {
      AppendMenuItemProperties(&props, item);
      if (auto sub = item->GetSubmenu()) {
        for (const auto& child : sub->GetAllItems()) {
          if (!child) continue;
          int child_id = RegisterDbusMenuItem(child);
          g_variant_builder_add(&children, "v", BuildDbusMenuLayoutItem(child, child_id));
        }
      }
    }
    return g_variant_new("(i@a{sv}@av)", item_id, g_variant_builder_end(&props),
                         g_variant_builder_end(&children));
  }

  GVariant* BuildDbusMenuLayoutRoot(const std::shared_ptr<Menu>& menu) {
    GVariantBuilder props;
    GVariantBuilder children;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));

    dbusmenu_items_.clear();
    if (menu) {
      for (const auto& child : menu->GetAllItems()) {
        if (!child) continue;
        int child_id = RegisterDbusMenuItem(child);
        g_variant_builder_add(&children, "v", BuildDbusMenuLayoutItem(child, child_id));
      }
    }
    return g_variant_new("(i@a{sv}@av)", 0, g_variant_builder_end(&props),
                         g_variant_builder_end(&children));
  }

  GVariant* BuildDbusMenuProperties(int id) {
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    auto it = dbusmenu_items_.find(id);
    if (it != dbusmenu_items_.end()) {
      if (auto item = it->second.lock()) {
        AppendMenuItemProperties(&props, item);
      }
    }
    return g_variant_new("(i@a{sv})", id, g_variant_builder_end(&props));
  }

  void ActivateDbusMenuItem(int id) {
    auto it = dbusmenu_items_.find(id);
    if (it == dbusmenu_items_.end()) {
      return;
    }
    auto item = it->second.lock();
    if (!item || !item->IsEnabled() || item->GetType() == MenuItemType::Separator) {
      return;
    }
    if (item->GetType() == MenuItemType::Checkbox) {
      item->SetState(item->GetState() == MenuItemState::Checked ? MenuItemState::Unchecked
                                                                : MenuItemState::Checked);
    } else if (item->GetType() == MenuItemType::Radio) {
      item->SetState(MenuItemState::Checked);
    }
    item->Emit(MenuItemClickedEvent(item->GetId()));
  }
#else
  static std::string GtkMenuItemLabel(GtkWidget* item) {
    if (!item || !GTK_IS_MENU_ITEM(item) || GTK_IS_SEPARATOR_MENU_ITEM(item)) {
      return "";
    }

    const char* label = gtk_menu_item_get_label(GTK_MENU_ITEM(item));
    if (label && label[0] != '\0') {
      return label;
    }

    GtkWidget* child = gtk_bin_get_child(GTK_BIN(item));
    if (!child) {
      return "";
    }

    if (GTK_IS_LABEL(child)) {
      label = gtk_label_get_text(GTK_LABEL(child));
      return label ? label : "";
    }

    if (GTK_IS_CONTAINER(child)) {
      GList* children = gtk_container_get_children(GTK_CONTAINER(child));
      for (GList* iter = children; iter; iter = iter->next) {
        GtkWidget* widget = GTK_WIDGET(iter->data);
        if (GTK_IS_LABEL(widget)) {
          label = gtk_label_get_text(GTK_LABEL(widget));
          std::string result = label ? label : "";
          g_list_free(children);
          return result;
        }
      }
      g_list_free(children);
    }

    return "";
  }

  int AllocateDbusMenuItemId(
      const std::unordered_map<int, std::unique_ptr<DbusMenuWidgetRef>>& extra_items) {
    do {
      if (next_dbusmenu_item_id_ == std::numeric_limits<int>::max() ||
          next_dbusmenu_item_id_ <= 0) {
        next_dbusmenu_item_id_ = 1;
      } else {
        ++next_dbusmenu_item_id_;
      }
    } while (dbusmenu_items_.count(next_dbusmenu_item_id_) != 0 ||
             extra_items.count(next_dbusmenu_item_id_) != 0);
    return next_dbusmenu_item_id_;
  }

  GtkWidget* LookupDbusMenuWidget(int id) {
    auto it = dbusmenu_items_.find(id);
    if (it == dbusmenu_items_.end()) {
      return nullptr;
    }
    GtkWidget* widget = it->second ? it->second->widget : nullptr;
    if (!widget || !GTK_IS_WIDGET(widget)) {
      dbusmenu_items_.erase(it);
      return nullptr;
    }
    return widget;
  }

  int RegisterDbusMenuItem(
      GtkWidget* item,
      std::unordered_map<int, std::unique_ptr<DbusMenuWidgetRef>>& target_items,
      std::unordered_map<GtkWidget*, int>& target_ids) {
    if (!item || !GTK_IS_WIDGET(item)) {
      return 0;
    }
    if (auto target_it = target_ids.find(item); target_it != target_ids.end()) {
      auto entry_it = target_items.find(target_it->second);
      if (entry_it != target_items.end() && entry_it->second &&
          entry_it->second->widget == item) {
        return target_it->second;
      }
      if (entry_it != target_items.end()) {
        target_items.erase(entry_it);
      }
      target_ids.erase(target_it);
    }
    if (&target_items != &dbusmenu_items_) {
      if (auto old_id_it = dbusmenu_item_ids_.find(item);
          old_id_it != dbusmenu_item_ids_.end()) {
        const int existing_id = old_id_it->second;
        auto old_entry_it = dbusmenu_items_.find(existing_id);
        if (old_entry_it != dbusmenu_items_.end() && old_entry_it->second &&
            old_entry_it->second->widget == item) {
          target_items[existing_id] = std::move(old_entry_it->second);
          dbusmenu_items_.erase(old_entry_it);
          dbusmenu_item_ids_.erase(old_id_it);
          target_ids[item] = existing_id;
          return existing_id;
        }
      }
    }
    const int id = AllocateDbusMenuItemId(target_items);
    target_items[id] = std::make_unique<DbusMenuWidgetRef>(item);
    target_ids[item] = id;
    return id;
  }

  void AppendMenuItemProperties(GVariantBuilder* props, GtkWidget* item) {
    if (!item || !GTK_IS_WIDGET(item)) {
      return;
    }
    const bool is_separator = GTK_IS_SEPARATOR_MENU_ITEM(item);
    const bool enabled = gtk_widget_get_sensitive(item) == TRUE;
    const bool visible = true;

    g_variant_builder_add(props, "{sv}", "enabled", g_variant_new_boolean(enabled));
    g_variant_builder_add(props, "{sv}", "visible", g_variant_new_boolean(visible));

    if (is_separator) {
      g_variant_builder_add(props, "{sv}", "type", g_variant_new_string("separator"));
      return;
    }

    std::string label = GtkMenuItemLabel(item);
    if (!label.empty()) {
      g_variant_builder_add(props, "{sv}", "label", g_variant_new_string(label.c_str()));
    }

    if (GTK_IS_CHECK_MENU_ITEM(item)) {
      const bool is_radio = GTK_IS_RADIO_MENU_ITEM(item);
      g_variant_builder_add(props, "{sv}", "toggle-type",
                            g_variant_new_string(is_radio ? "radio" : "checkmark"));
      g_variant_builder_add(
          props, "{sv}", "toggle-state",
          g_variant_new_int32(gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(item)) ? 1 : 0));
    }

    if (GTK_IS_MENU_ITEM(item) && gtk_menu_item_get_submenu(GTK_MENU_ITEM(item))) {
      g_variant_builder_add(props, "{sv}", "children-display", g_variant_new_string("submenu"));
    }
  }

  GVariant* BuildDbusMenuLayoutItem(
      GtkWidget* item,
      int item_id,
      std::unordered_map<int, std::unique_ptr<DbusMenuWidgetRef>>& target_items,
      std::unordered_map<GtkWidget*, int>& target_ids) {
    GVariantBuilder props;
    GVariantBuilder children;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));

    if (item && GTK_IS_MENU_ITEM(item)) {
      AppendMenuItemProperties(&props, item);
      GtkWidget* submenu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(item));
      if (submenu && GTK_IS_MENU_SHELL(submenu)) {
        GList* items = gtk_container_get_children(GTK_CONTAINER(submenu));
        for (GList* iter = items; iter; iter = iter->next) {
          GtkWidget* child = GTK_WIDGET(iter->data);
          int child_id = RegisterDbusMenuItem(child, target_items, target_ids);
          if (child_id == 0) {
            continue;
          }
          g_variant_builder_add(
              &children, "v", BuildDbusMenuLayoutItem(child, child_id, target_items, target_ids));
        }
        g_list_free(items);
      }
    }

    return g_variant_new("(i@a{sv}@av)", item_id, g_variant_builder_end(&props),
                         g_variant_builder_end(&children));
  }

  GVariant* BuildDbusMenuLayoutRoot(GtkWidget* menu) {
    GVariantBuilder props;
    GVariantBuilder children;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_init(&children, G_VARIANT_TYPE("av"));

    std::unordered_map<int, std::unique_ptr<DbusMenuWidgetRef>> next_items;
    std::unordered_map<GtkWidget*, int> next_ids;

    if (menu && GTK_IS_MENU_SHELL(menu)) {
      GList* items = gtk_container_get_children(GTK_CONTAINER(menu));
      for (GList* iter = items; iter; iter = iter->next) {
        GtkWidget* child = GTK_WIDGET(iter->data);
        int child_id = RegisterDbusMenuItem(child, next_items, next_ids);
        if (child_id == 0) {
          continue;
        }
        g_variant_builder_add(
            &children, "v", BuildDbusMenuLayoutItem(child, child_id, next_items, next_ids));
      }
      g_list_free(items);
    }

    dbusmenu_items_ = std::move(next_items);
    dbusmenu_item_ids_ = std::move(next_ids);

    return g_variant_new("(i@a{sv}@av)", 0, g_variant_builder_end(&props),
                         g_variant_builder_end(&children));
  }

  GVariant* BuildDbusMenuProperties(int id) {
    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
    if (GtkWidget* item = LookupDbusMenuWidget(id)) {
      AppendMenuItemProperties(&props, item);
    }
    return g_variant_new("(i@a{sv})", id, g_variant_builder_end(&props));
  }

  void ActivateDbusMenuItem(int id) {
    GtkWidget* item = LookupDbusMenuWidget(id);
    if (!item || !GTK_IS_MENU_ITEM(item) || GTK_IS_SEPARATOR_MENU_ITEM(item) ||
        !gtk_widget_get_sensitive(item)) {
      return;
    }
    g_object_ref(item);
    gtk_menu_item_activate(GTK_MENU_ITEM(item));
    g_object_unref(item);
  }

  // The MenuItem whose GtkMenuItem is widget, anywhere in menu's tree.
  static std::shared_ptr<MenuItem> FindMenuItem(const std::shared_ptr<Menu>& menu,
                                                void* widget) {
    if (!menu) return nullptr;
    for (const auto& item : menu->GetAllItems()) {
      if (item->GetNativeObject() == widget) return item;
      if (auto found = FindMenuItem(item->GetSubmenu(), widget)) return found;
    }
    return nullptr;
  }
#endif

  // The host shows the exported menu itself and reports it through dbusmenu
  // events: "clicked" on an item, "opened" / "closed" on the root (id 0) or on the
  // item that holds a submenu. They become the events the GTK menu would emit.
  void HandleDbusMenuEvent(int id, const char* event_id) {
    auto keep_alive = shared_from_this();
    if (g_strcmp0(event_id, "clicked") == 0 || g_strcmp0(event_id, "activated") == 0) {
      ActivateDbusMenuItem(id);
      return;
    }
    const bool opened = g_strcmp0(event_id, "opened") == 0;
    if (!opened && g_strcmp0(event_id, "closed") != 0) return;
    if (opened ? !open_dbusmenus_.insert(id).second : open_dbusmenus_.erase(id) == 0) return;

    if (id == 0) {
      std::shared_ptr<Menu> menu = context_menu_;
      if (!menu) return;
      if (opened) {
        menu->Emit(MenuOpenedEvent(menu->GetId()));
        return;
      }
      // Closing the menu closes whatever submenu the host did not report closed.
      std::vector<int> still_open(open_dbusmenus_.begin(), open_dbusmenus_.end());
      for (int submenu_id : still_open) HandleDbusMenuEvent(submenu_id, "closed");
      menu->Emit(MenuClosedEvent(menu->GetId()));
      return;
    }
#if NATIVEAPI_GTK4
    auto it = dbusmenu_items_.find(id);
    if (it == dbusmenu_items_.end()) return;
    std::shared_ptr<MenuItem> item = it->second.lock();
#else
    GtkWidget* widget = LookupDbusMenuWidget(id);
    if (!widget) return;
    std::shared_ptr<MenuItem> item = FindMenuItem(context_menu_, widget);
#endif
    if (!item) return;
    if (opened) {
      item->Emit(MenuItemSubmenuOpenedEvent(item->GetId()));
    } else {
      item->Emit(MenuItemSubmenuClosedEvent(item->GetId()));
    }
  }

  static void OnMenuMethodCall(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                               const gchar* method_name, GVariant* parameters,
                               GDBusMethodInvocation* invocation, gpointer user_data) {
    State* self = static_cast<State*>(user_data);
    if (!self) {
      g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_FAILED,
                                             "Internal error");
      return;
    }

    if (g_strcmp0(method_name, "GetLayout") == 0) {
      gint parent_id = 0;
      if (parameters) {
        gint recursion_depth = -1;
        GVariantIter* property_names = nullptr;
        g_variant_get(parameters, "(iias)", &parent_id, &recursion_depth, &property_names);
        if (property_names) {
          g_variant_iter_free(property_names);
        }
      }

#if NATIVEAPI_GTK4
      GVariant* layout = nullptr;
      if (parent_id == 0) {
        layout = self->BuildDbusMenuLayoutRoot(self->context_menu_);
      } else {
        auto it = self->dbusmenu_items_.find(parent_id);
        std::shared_ptr<MenuItem> item =
            it != self->dbusmenu_items_.end() ? it->second.lock() : nullptr;
        layout = self->BuildDbusMenuLayoutItem(item, parent_id);
      }
      g_dbus_method_invocation_return_value(
          invocation, g_variant_new("(u@(ia{sv}av))", self->menu_revision_, layout));
#else
      GVariant* layout = nullptr;
      if (parent_id == 0) {
        GtkWidget* menu = self->context_menu_
                              ? static_cast<GtkWidget*>(self->context_menu_->GetNativeObject())
                              : nullptr;
        layout = self->BuildDbusMenuLayoutRoot(menu);
      } else {
        GtkWidget* item = self->LookupDbusMenuWidget(parent_id);
        layout = self->BuildDbusMenuLayoutItem(
            item, parent_id, self->dbusmenu_items_, self->dbusmenu_item_ids_);
      }
      g_dbus_method_invocation_return_value(
          invocation, g_variant_new("(u@(ia{sv}av))", self->menu_revision_, layout));
#endif
      return;
    }

    if (g_strcmp0(method_name, "GetGroupProperties") == 0) {
      GVariantIter* ids = nullptr;
      GVariantIter* property_names = nullptr;
      if (parameters) {
        g_variant_get(parameters, "(aias)", &ids, &property_names);
      }

      GVariantBuilder result;
      g_variant_builder_init(&result, G_VARIANT_TYPE("a(ia{sv})"));
      if (ids) {
        gint item_id = 0;
        while (g_variant_iter_loop(ids, "i", &item_id)) {
          g_variant_builder_add_value(&result, self->BuildDbusMenuProperties(item_id));
        }
        g_variant_iter_free(ids);
      }
      if (property_names) {
        g_variant_iter_free(property_names);
      }
      g_dbus_method_invocation_return_value(invocation,
                                             g_variant_new("(@a(ia{sv}))",
                                                           g_variant_builder_end(&result)));
      return;
    }

    if (g_strcmp0(method_name, "GetProperty") == 0) {
      gint item_id = 0;
      const gchar* name = nullptr;
      if (parameters) {
        g_variant_get(parameters, "(i&s)", &item_id, &name);
      }

      GVariantBuilder props;
      g_variant_builder_init(&props, G_VARIANT_TYPE("a{sv}"));
#if NATIVEAPI_GTK4
      auto it = self->dbusmenu_items_.find(item_id);
      if (it != self->dbusmenu_items_.end()) {
        if (auto item = it->second.lock()) {
          self->AppendMenuItemProperties(&props, item);
        }
      }
#else
      if (GtkWidget* item = self->LookupDbusMenuWidget(item_id)) {
        self->AppendMenuItemProperties(&props, item);
      }
#endif
      GVariant* props_variant = g_variant_builder_end(&props);
      GVariant* value = g_variant_lookup_value(props_variant, name ? name : "", nullptr);
      g_variant_unref(props_variant);
      g_dbus_method_invocation_return_value(
          invocation,
          g_variant_new("(@v)", value ? g_variant_new_variant(value)
                                      : g_variant_new_variant(g_variant_new_string(""))));
      if (value) {
        g_variant_unref(value);
      }
      return;
    }

    if (g_strcmp0(method_name, "Event") == 0) {
      gint item_id = 0;
      const gchar* event_id = nullptr;
      GVariant* data = nullptr;
      guint timestamp = 0;
      if (parameters) {
        g_variant_get(parameters, "(i&svu)", &item_id, &event_id, &data, &timestamp);
        if (data) {
          g_variant_unref(data);
        }
      }
      const std::string event = event_id ? event_id : "";
      // Reply first: a listener may run a nested loop, and the host is waiting.
      g_dbus_method_invocation_return_value(invocation, nullptr);
      self->HandleDbusMenuEvent(item_id, event.c_str());
      return;
    }

    if (g_strcmp0(method_name, "EventGroup") == 0) {
      GVariantIter* events = nullptr;
      if (parameters) {
        g_variant_get(parameters, "(a(isvu))", &events);
      }
      std::vector<std::pair<int, std::string>> received;
      if (events) {
        gint item_id = 0;
        const gchar* event_id = nullptr;
        GVariant* data = nullptr;
        guint timestamp = 0;
        while (g_variant_iter_loop(events, "(i&svu)", &item_id, &event_id, &data, &timestamp)) {
          received.emplace_back(item_id, event_id ? event_id : "");
        }
        g_variant_iter_free(events);
      }

      GVariantBuilder errors;
      g_variant_builder_init(&errors, G_VARIANT_TYPE("ai"));
      g_dbus_method_invocation_return_value(invocation,
                                             g_variant_new("(@ai)",
                                                           g_variant_builder_end(&errors)));
      for (const auto& [item_id, event_id] : received) {
        self->HandleDbusMenuEvent(item_id, event_id.c_str());
      }
      return;
    }

    if (g_strcmp0(method_name, "AboutToShow") == 0) {
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(b)", FALSE));
      return;
    }

    if (g_strcmp0(method_name, "AboutToShowGroup") == 0) {
      GVariantBuilder updates;
      GVariantBuilder errors;
      g_variant_builder_init(&updates, G_VARIANT_TYPE("ai"));
      g_variant_builder_init(&errors, G_VARIANT_TYPE("ai"));
      g_dbus_method_invocation_return_value(
          invocation, g_variant_new("(@ai@ai)", g_variant_builder_end(&updates),
                                    g_variant_builder_end(&errors)));
      return;
    }

    g_dbus_method_invocation_return_error(invocation, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
                                           "Unknown dbusmenu method: %s", method_name);
  }

  static GVariant* OnMenuGetProperty(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                                     const gchar* property_name, GError** error,
                                     gpointer user_data) {
    if (g_strcmp0(property_name, "Version") == 0) return g_variant_new_uint32(3);
    if (g_strcmp0(property_name, "TextDirection") == 0) return g_variant_new_string("ltr");
    if (g_strcmp0(property_name, "Status") == 0) return g_variant_new_string("normal");
    if (g_strcmp0(property_name, "IconThemePath") == 0) {
      GVariantBuilder paths;
      g_variant_builder_init(&paths, G_VARIANT_TYPE("as"));
      return g_variant_builder_end(&paths);
    }

    if (error) {
      *error = g_error_new(G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_PROPERTY,
                           "Unknown dbusmenu property: %s", property_name);
    }
    return nullptr;
  }
  };

  inline static thread_local std::shared_ptr<State> pending_wrap_state_;

  std::shared_ptr<State> state;
  TrayIcon* owner = nullptr;
  std::shared_ptr<std::atomic<bool>> alive;
  bool is_owner = false;

  Impl(TrayIcon* owner_tray, std::shared_ptr<State> shared_state, bool owns_registration)
      : state(std::move(shared_state)), owner(owner_tray), is_owner(owns_registration) {
    if (state) {
      alive = state->AttachWrapper(owner);
    }
  }

  ~Impl() {
    if (state) {
      state->DetachWrapper(owner, alive);
      if (is_owner) {
        detail::UnregisterLinuxTrayIcon(state->id_);
        state->Cleanup();
      }
    }
  }
};

// ── TrayIcon public interface ─────────────────────────────────────────────────

TrayIcon::TrayIcon() : TrayIcon(std::string()) {}

TrayIcon::TrayIcon(const std::string& identifier) {
  auto state = std::make_shared<Impl::State>(this, identifier);
  pimpl_ = std::make_unique<Impl>(this, state, /*owns_registration=*/true);
  if (state->Init()) {
    state->visible_ = true;
  } else {
    NATIVEAPI_LOG_WARN("TrayIcon", "D-Bus initialisation failed; icon will not appear");
  }
  Impl::pending_wrap_state_ = state;
  auto manager_wrapper = std::make_shared<TrayIcon>(static_cast<void*>(nullptr));
  Impl::pending_wrap_state_.reset();
  detail::RegisterLinuxTrayIcon(state->id_, std::move(manager_wrapper));
}

// Linux has no native pointer to wrap; create a fresh SNI item unless
// constructing an internal TrayManager wrapper for an existing state.
TrayIcon::TrayIcon(void* /*tray*/) {
  if (Impl::pending_wrap_state_) {
    auto state = std::move(Impl::pending_wrap_state_);
    pimpl_ = std::make_unique<Impl>(this, std::move(state), /*owns_registration=*/false);
    return;
  }
  auto state = std::make_shared<Impl::State>(this, std::string());
  pimpl_ = std::make_unique<Impl>(this, state, /*owns_registration=*/true);
  if (state->Init()) {
    state->visible_ = true;
  } else {
    NATIVEAPI_LOG_WARN("TrayIcon", "D-Bus initialisation failed; icon will not appear");
  }
  Impl::pending_wrap_state_ = state;
  auto manager_wrapper = std::make_shared<TrayIcon>(static_cast<void*>(nullptr));
  Impl::pending_wrap_state_.reset();
  detail::RegisterLinuxTrayIcon(state->id_, std::move(manager_wrapper));
}

TrayIcon::~TrayIcon() {
  ShutdownEmitter();
  // Impl::~Impl unregisters from TrayManager and cleans up D-Bus resources
  // for the owning TrayIcon before pimpl_ is destroyed.
}

TrayIconId TrayIcon::GetId() {
  return pimpl_->state->id_;
}

std::string TrayIcon::GetIdentifier() const {
  return pimpl_->state->identifier_;
}

void TrayIcon::SetIcon(std::shared_ptr<Image> image) {
  pimpl_->state->image_ = image;
  pimpl_->state->EmitSignal("NewIcon");
}

std::shared_ptr<Image> TrayIcon::GetIcon() const {
  return pimpl_->state->image_;
}

void TrayIcon::SetIconTemplate(bool is_icon_template) {
  pimpl_->state->icon_template_ = is_icon_template;
  if (is_icon_template) {
    pimpl_->state->WatchAppearance();
  } else {
    pimpl_->state->StopWatchingAppearance();
  }
  pimpl_->state->EmitSignal("NewIcon");
}

bool TrayIcon::IsIconTemplate() const {
  return pimpl_->state->icon_template_;
}

void TrayIcon::SetIconSize(Size size) {
  // Recorded only: the panel dictates the icon size.
  pimpl_->state->icon_size_ = size;
}

Size TrayIcon::GetIconSize() const {
  return pimpl_->state->icon_size_;
}

void TrayIcon::SetIconPosition(TrayIconPosition position) {
  // Recorded only: the panel decides the layout.
  pimpl_->state->icon_position_ = position;
}

TrayIconPosition TrayIcon::GetIconPosition() const {
  return pimpl_->state->icon_position_;
}

void TrayIcon::SetContentView(std::shared_ptr<View> view) {
  // Recorded only: a StatusNotifierItem shows only an icon.
  pimpl_->state->content_view_ = std::move(view);
}

std::shared_ptr<View> TrayIcon::GetContentView() const {
  return pimpl_->state->content_view_;
}

void TrayIcon::SetTitle(std::optional<std::string> title) {
  pimpl_->state->title_ = title;
  pimpl_->state->EmitSignal("XAyatanaNewLabel",
                            g_variant_new("(ss)", pimpl_->state->title_.value_or("").c_str(), ""));
}

std::optional<std::string> TrayIcon::GetTitle() {
  return pimpl_->state->title_;
}

void TrayIcon::SetTooltip(std::optional<std::string> tooltip) {
  pimpl_->state->tooltip_ = tooltip;
  pimpl_->state->EmitSignal("NewToolTip");
}

std::optional<std::string> TrayIcon::GetTooltip() {
  return pimpl_->state->tooltip_;
}

void TrayIcon::SetContextMenu(std::shared_ptr<Menu> menu) {
  auto& st = *pimpl_->state;
  auto popup = st.local_popup_.lock();
  st.local_popup_.reset();
  st.context_menu_ = menu;
  ++st.menu_revision_;
  st.ClearDbusMenuItems();
  st.open_dbusmenus_.clear();
  st.EmitSignal("NewStatus", g_variant_new("(s)", st.visible_ ? "Active" : "Passive"));
  st.EmitMenuPropertiesChanged();
  if (st.connection_ && st.menu_registration_id_ != 0) {
    g_dbus_connection_emit_signal(st.connection_, nullptr, "/StatusNotifierItem/Menu",
                                  "com.canonical.dbusmenu", "LayoutUpdated",
                                  g_variant_new("(ui)", st.menu_revision_, 0), nullptr);
  }
#if NATIVEAPI_GTK4
  if (popup) popup->Close();
#else
  if (popup) gtk_menu_popdown(GTK_MENU(popup->GetNativeObject()));
#endif
}

std::shared_ptr<Menu> TrayIcon::GetContextMenu() {
  return pimpl_->state->context_menu_;
}

Rectangle TrayIcon::GetBounds() {
  // The SNI specification does not expose icon geometry; return empty bounds.
  return {0, 0, 0, 0};
}

bool TrayIcon::SetVisible(bool visible) {
  pimpl_->state->visible_ = visible;
  const char* status = visible ? "Active" : "Passive";
  pimpl_->state->EmitSignal("NewStatus", g_variant_new("(s)", status));
  return true;
}

bool TrayIcon::IsVisible() {
  return pimpl_->state->visible_;
}

bool TrayIcon::OpenContextMenu() {
  // GTK operations, like the other tray setters, belong on the UI thread.
  auto& st = *pimpl_->state;
  auto menu = st.context_menu_;
  if (!menu) return false;
#if NATIVEAPI_GTK4
  GdkDisplay* display = gdk_display_get_default();
  if (!linux_gtk::IsX11Display(display)) {
    NATIVEAPI_LOG_DEBUG("TrayIcon", "OpenContextMenu requires X11; on Wayland use "
                                   "ContextMenuTrigger::Clicked or RightClicked so the tray host "
                                   "displays the menu");
    return false;
  }
  st.local_popup_ = menu;
  return menu->Open(PositioningStrategy::CursorPosition(), Placement::BottomStart);
#else
  GdkDisplay* display = gdk_display_get_default();
  if (!linux_gtk::IsX11Display(display)) {
    NATIVEAPI_LOG_DEBUG("TrayIcon", "OpenContextMenu requires X11; on Wayland use "
                                   "ContextMenuTrigger::Clicked or RightClicked so the tray host "
                                   "displays the menu");
    return false;
  }
  auto* widget = static_cast<GtkWidget*>(menu->GetNativeObject());
  if (!widget || !GTK_IS_MENU(widget)) return false;
  if (gtk_widget_get_mapped(widget)) return true;
  GdkSeat* seat = gdk_display_get_default_seat(display);
  GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
  if (!pointer) return false;
  st.local_popup_ = menu;
  gtk_widget_show_all(widget);
  // SNI activation is a D-Bus call, not a GdkEvent. The newer popup_at_*
  // functions require an event/parent; this X11 path supports neither being present.
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_menu_popup_for_device(GTK_MENU(widget), pointer, nullptr, nullptr, nullptr,
                            nullptr, nullptr, 0, gtk_get_current_event_time());
  G_GNUC_END_IGNORE_DEPRECATIONS
  // Menu's existing map/unmap handlers deliver opened/closed exactly once.
  return gtk_widget_get_mapped(widget);
#endif
}

bool TrayIcon::CloseContextMenu() {
  auto& st = *pimpl_->state;
  auto popup = st.local_popup_.lock();
  st.local_popup_.reset();
  if (popup) {
#if NATIVEAPI_GTK4
    return popup->Close();
#else
    auto* widget = static_cast<GtkWidget*>(popup->GetNativeObject());
    gtk_menu_popdown(GTK_MENU(widget));
    return !gtk_widget_get_mapped(widget);
#endif
  }
  // Host-rendered dbusmenus have no SNI close operation.
  return st.open_dbusmenus_.empty();
}

void TrayIcon::SetContextMenuTrigger(ContextMenuTrigger trigger) {
  auto& st = *pimpl_->state;
  st.context_menu_trigger_ = trigger;
  st.EmitSignal("NewStatus", g_variant_new("(s)", st.visible_ ? "Active" : "Passive"));
  st.EmitMenuPropertiesChanged();
}

ContextMenuTrigger TrayIcon::GetContextMenuTrigger() {
  return pimpl_->state->context_menu_trigger_;
}

void TrayIcon::ConfigurePlatformDefaults() {
  SetIconSize(Size{24, 24});
  SetContextMenuTrigger(ContextMenuTrigger::RightClicked);
}

void* TrayIcon::GetNativeObjectInternal() const {
  return static_cast<void*>(pimpl_->state->connection_);
}

void TrayIcon::StartEventListening() {
  // GDBus dispatches D-Bus method calls via the GLib main loop automatically.
}

void TrayIcon::StopEventListening() {
  // Nothing to tear down; GDBus uses the GLib main loop.
}

}  // namespace nativeapi
