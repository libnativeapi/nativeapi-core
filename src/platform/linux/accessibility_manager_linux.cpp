#include "../../accessibility_manager.h"

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <iostream>
#include <mutex>
#include <unistd.h>

// Import GTK/GIO headers for accessibility support
#include <gio/gio.h>
#include <glib.h>
#include "gtk_compat_linux.h"

namespace nativeapi {

namespace {

constexpr const char* kA11yInterfaceSchema = "org.gnome.desktop.a11y.interface";
constexpr const char* kDesktopInterfaceSchema = "org.gnome.desktop.interface";

bool PreferencesEqual(const AccessibilityDisplayPreferences& a,
                      const AccessibilityDisplayPreferences& b) {
  return a.increase_contrast == b.increase_contrast &&
         a.reduce_transparency == b.reduce_transparency &&
         a.reduce_motion == b.reduce_motion &&
         a.has_text_scale == b.has_text_scale &&
         std::fabs(a.text_scale - b.text_scale) < 1e-6;
}

GSettings* TryCreateSettings(const char* schema_id) {
  GSettingsSchemaSource* source = g_settings_schema_source_get_default();
  if (!source) {
    return nullptr;
  }
  GSettingsSchema* schema = g_settings_schema_source_lookup(source, schema_id, TRUE);
  if (!schema) {
    return nullptr;
  }
  GSettings* settings = g_settings_new_full(schema, nullptr, nullptr);
  g_settings_schema_unref(schema);
  return settings;
}

bool SchemaHasKey(GSettings* settings, const char* key) {
  if (!settings) {
    return false;
  }
  GSettingsSchema* schema = nullptr;
  g_object_get(settings, "settings-schema", &schema, nullptr);
  if (!schema) {
    return false;
  }
  bool has = g_settings_schema_has_key(schema, key) != FALSE;
  g_settings_schema_unref(schema);
  return has;
}

AccessibilityDisplayPreferences ReadLinuxDisplayPreferences() {
  AccessibilityDisplayPreferences prefs;

  if (GSettings* a11y = TryCreateSettings(kA11yInterfaceSchema)) {
    if (SchemaHasKey(a11y, "high-contrast")) {
      prefs.increase_contrast = g_settings_get_boolean(a11y, "high-contrast")
                                    ? AccessibilityPreferenceState::Enabled
                                    : AccessibilityPreferenceState::Disabled;
    }
    if (SchemaHasKey(a11y, "reduce-transparency")) {
      prefs.reduce_transparency = g_settings_get_boolean(a11y, "reduce-transparency")
                                      ? AccessibilityPreferenceState::Enabled
                                      : AccessibilityPreferenceState::Disabled;
    }
    g_object_unref(a11y);
  }

  if (GSettings* desktop = TryCreateSettings(kDesktopInterfaceSchema)) {
    if (SchemaHasKey(desktop, "enable-animations")) {
      prefs.reduce_motion = !g_settings_get_boolean(desktop, "enable-animations")
                                ? AccessibilityPreferenceState::Enabled
                                : AccessibilityPreferenceState::Disabled;
    }
    if (SchemaHasKey(desktop, "text-scaling-factor")) {
      double factor = g_settings_get_double(desktop, "text-scaling-factor");
      if (factor > 0.0) {
        prefs.has_text_scale = true;
        prefs.text_scale = factor;
      }
    }
    g_object_unref(desktop);
  }

  if (prefs.reduce_motion == AccessibilityPreferenceState::Unavailable &&
      gdk_display_get_default()) {
    if (GtkSettings* gtk_settings = gtk_settings_get_default()) {
      gboolean animations = TRUE;
      g_object_get(gtk_settings, "gtk-enable-animations", &animations, nullptr);
      prefs.reduce_motion = !animations ? AccessibilityPreferenceState::Enabled
                                        : AccessibilityPreferenceState::Disabled;
    }
  }

  return prefs;
}

#if NATIVEAPI_GTK4
using GtkAccessibleAnnounceFn = void (*)(GtkAccessible*, const char*, int);

GtkAccessibleAnnounceFn ResolveGtkAccessibleAnnounce() {
  static GtkAccessibleAnnounceFn fn = reinterpret_cast<GtkAccessibleAnnounceFn>(
      dlsym(RTLD_DEFAULT, "gtk_accessible_announce"));
  return fn;
}

GtkWindow* FindAnnouncementWindow() {
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) {
    return nullptr;
  }
  GtkWindow* fallback = nullptr;
  const guint count = g_list_model_get_n_items(toplevels);
  for (guint i = 0; i < count; ++i) {
    GObject* item = static_cast<GObject*>(g_list_model_get_item(toplevels, i));
    if (!item) {
      continue;
    }
    if (GTK_IS_WINDOW(item)) {
      GtkWindow* win = GTK_WINDOW(item);
      if (gtk_window_is_active(win)) {
        g_object_unref(item);
        return win;
      }
      if (!fallback) {
        fallback = win;
      }
    }
    g_object_unref(item);
  }
  return fallback;
}
#else
GtkWindow* FindAnnouncementWindow() {
  GList* toplevels = gtk_window_list_toplevels();
  GtkWindow* active = nullptr;
  GtkWindow* fallback = nullptr;
  for (GList* it = toplevels; it != nullptr; it = it->next) {
    if (!GTK_IS_WINDOW(it->data)) {
      continue;
    }
    GtkWindow* win = GTK_WINDOW(it->data);
    if (gtk_window_is_active(win)) {
      active = win;
      break;
    }
    if (!fallback) {
      fallback = win;
    }
  }
  g_list_free(toplevels);
  return active ? active : fallback;
}
#endif

bool QueryDbusA11yStatusProperty(GDBusConnection* conn, const char* property, bool& out_value) {
  GVariant* reply = g_dbus_connection_call_sync(
      conn, "org.a11y.Bus", "/org/a11y/bus", "org.freedesktop.DBus.Properties", "Get",
      g_variant_new("(ss)", "org.a11y.Status", property), G_VARIANT_TYPE("(v)"),
      G_DBUS_CALL_FLAGS_NONE, 100, nullptr, nullptr);
  if (!reply) {
    return false;
  }
  GVariant* wrapped = nullptr;
  g_variant_get(reply, "(v)", &wrapped);
  g_variant_unref(reply);
  if (!wrapped) {
    return false;
  }
  bool ok = false;
  if (g_variant_is_of_type(wrapped, G_VARIANT_TYPE_BOOLEAN)) {
    out_value = g_variant_get_boolean(wrapped) != FALSE;
    ok = true;
  }
  g_variant_unref(wrapped);
  return ok;
}

bool IsOrcaRunningViaProc() {
  DIR* proc_dir = opendir("/proc");
  if (!proc_dir) {
    return false;
  }
  bool found = false;
  struct dirent* entry = nullptr;
  while ((entry = readdir(proc_dir)) != nullptr) {
    if (!entry->d_name[0] || !std::isdigit(static_cast<unsigned char>(entry->d_name[0]))) {
      continue;
    }
    bool all_digits = true;
    for (const char* p = entry->d_name; *p; ++p) {
      if (!std::isdigit(static_cast<unsigned char>(*p))) {
        all_digits = false;
        break;
      }
    }
    if (!all_digits) {
      continue;
    }
    std::string comm_path = std::string("/proc/") + entry->d_name + "/comm";
    int fd = open(comm_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      continue;
    }
    char buf[32];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) {
      continue;
    }
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
      --n;
    }
    buf[n] = '\0';
    if (std::strcmp(buf, "orca") == 0) {
      found = true;
      break;
    }
  }
  closedir(proc_dir);
  return found;
}

bool ProbeLinuxAccessibilityEnabled() {
  // Prefer D-Bus org.a11y.Status (no fork/exec, authoritative on GNOME/KDE/XFCE).
  if (GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
    bool enabled = false;
    bool got_status = QueryDbusA11yStatusProperty(conn, "IsEnabled", enabled);
    if (got_status && enabled) {
      g_object_unref(conn);
      return true;
    }
    bool reader = false;
    if (QueryDbusA11yStatusProperty(conn, "ScreenReaderEnabled", reader) && reader) {
      g_object_unref(conn);
      return true;
    }
    g_object_unref(conn);
    if (got_status) {
      return false;
    }
  }

  // Fallback for environments without org.a11y.Bus: inspect /proc directly (no shell fork).
  return IsOrcaRunningViaProc();
}

}  // namespace

class AccessibilityManager::Impl {
 public:
  explicit Impl(AccessibilityManager* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (listening_) {
      return;
    }
    listening_ = true;
    last_snapshot_ = ReadLinuxDisplayPreferences();

    a11y_settings_ = TryCreateSettings(kA11yInterfaceSchema);
    if (a11y_settings_) {
      a11y_handler_id_ =
          g_signal_connect(a11y_settings_, "changed", G_CALLBACK(OnSettingsChanged), this);
    }

    desktop_settings_ = TryCreateSettings(kDesktopInterfaceSchema);
    if (desktop_settings_) {
      desktop_handler_id_ = g_signal_connect(desktop_settings_, "changed",
                                             G_CALLBACK(OnSettingsChanged), this);
    }
  }

  void Stop() {
    GSettings* a11y = nullptr;
    gulong a11y_id = 0;
    GSettings* desktop = nullptr;
    gulong desktop_id = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!listening_) {
        return;
      }
      listening_ = false;
      a11y = a11y_settings_;
      a11y_settings_ = nullptr;
      a11y_id = a11y_handler_id_;
      a11y_handler_id_ = 0;
      desktop = desktop_settings_;
      desktop_settings_ = nullptr;
      desktop_id = desktop_handler_id_;
      desktop_handler_id_ = 0;
    }
    if (a11y) {
      if (a11y_id != 0) {
        g_signal_handler_disconnect(a11y, a11y_id);
      }
      g_object_unref(a11y);
    }
    if (desktop) {
      if (desktop_id != 0) {
        g_signal_handler_disconnect(desktop, desktop_id);
      }
      g_object_unref(desktop);
    }
  }

 private:
  static void OnSettingsChanged(GSettings* /*settings*/,
                                const gchar* /*key*/,
                                gpointer user_data) {
    auto* self = static_cast<Impl*>(user_data);
    AccessibilityDisplayPreferences current = ReadLinuxDisplayPreferences();
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(self->mutex_);
      if (!self->listening_) {
        return;
      }
      if (!PreferencesEqual(current, self->last_snapshot_)) {
        self->last_snapshot_ = current;
        changed = true;
      }
    }
    if (changed) {
      self->owner_->Emit<AccessibilityDisplayPreferencesChangedEvent>(current);
    }
  }

  AccessibilityManager* owner_;
  std::mutex mutex_;
  bool listening_ = false;
  AccessibilityDisplayPreferences last_snapshot_;
  GSettings* a11y_settings_ = nullptr;
  gulong a11y_handler_id_ = 0;
  GSettings* desktop_settings_ = nullptr;
  gulong desktop_handler_id_ = 0;
};

AccessibilityManager::AccessibilityManager()
    : pimpl_(std::make_unique<Impl>(this)), enabled_(false) {}

AccessibilityManager::~AccessibilityManager() {
  ShutdownEmitter();
}
void AccessibilityManager::Enable() {
  // On Linux, accessibility is primarily handled by AT-SPI (Assistive
  // Technology Service Provider Interface) Applications typically don't need to
  // explicitly "enable" accessibility - it's handled by the system However, we
  // can ensure GTK accessibility features are available

  // Initialize GTK if not already initialized (for accessibility bridge)
  if (!gdk_display_get_default()) {
    // Try to initialize GTK silently if not already done
    linux_gtk::InitCheck();
  }

  // The accessibility bridge in GTK is automatically enabled when accessibility
  // is needed No explicit action needed - this is a no-op on Linux as
  // accessibility is system-managed
}

bool AccessibilityManager::IsEnabled() {
  // Fast environment variable checks first (zero syscalls).
  const char* at_spi_bus = g_getenv("AT_SPI_BUS");
  if (at_spi_bus && strlen(at_spi_bus) > 0) {
    return true;
  }

  const char* accessibility_enabled = g_getenv("GNOME_ACCESSIBILITY");
  if (accessibility_enabled && g_ascii_strcasecmp(accessibility_enabled, "1") == 0) {
    return true;
  }

  const char* gtk_modules = g_getenv("GTK_MODULES");
  if (gtk_modules && strstr(gtk_modules, "gail") != nullptr) {
    return true;
  }

  // Cached D-Bus org.a11y.Status / /proc probe (avoid repeated synchronous IPC or proc scans).
  static std::mutex cache_mutex;
  static bool has_cached = false;
  static bool cached_enabled = false;
  static std::chrono::steady_clock::time_point cached_at{};
  constexpr auto kCacheTtl = std::chrono::seconds(2);

  const auto now = std::chrono::steady_clock::now();
  {
    std::lock_guard<std::mutex> lock(cache_mutex);
    if (has_cached && (now - cached_at) < kCacheTtl) {
      return cached_enabled;
    }
  }

  const bool result = ProbeLinuxAccessibilityEnabled();
  {
    std::lock_guard<std::mutex> lock(cache_mutex);
    cached_enabled = result;
    cached_at = std::chrono::steady_clock::now();
    has_cached = true;
  }
  return result;
}

bool AccessibilityManager::OpenPermissionSettings() {
  if (!gdk_display_get_default() && !g_getenv("DISPLAY") && !g_getenv("WAYLAND_DISPLAY")) {
    return false;
  }
  struct SettingsCmd {
    const char* program;
    const char* arg1;
  };
  static constexpr SettingsCmd kCandidates[] = {
      {"gnome-control-center", "universal-access"},
      {"systemsettings", "kcm_access"},
      {"xfce4-accessibility-settings", nullptr},
  };
  for (const auto& candidate : kCandidates) {
    gchar* path = g_find_program_in_path(candidate.program);
    if (!path) {
      continue;
    }
    const gchar* argv[3] = {path, candidate.arg1, nullptr};
    GError* error = nullptr;
    const gboolean launched =
        g_spawn_async(nullptr, const_cast<gchar**>(argv), nullptr, G_SPAWN_DEFAULT, nullptr,
                      nullptr, nullptr, &error);
    g_clear_error(&error);
    g_free(path);
    if (launched) {
      return true;
    }
  }
  return false;
}

bool AccessibilityManager::IsDisplayPreferencesSupported() {
  if (GSettings* a11y = TryCreateSettings(kA11yInterfaceSchema)) {
    g_object_unref(a11y);
    return true;
  }
  if (GSettings* desktop = TryCreateSettings(kDesktopInterfaceSchema)) {
    g_object_unref(desktop);
    return true;
  }
  return gdk_display_get_default() != nullptr && gtk_settings_get_default() != nullptr;
}

AccessibilityDisplayPreferences AccessibilityManager::GetDisplayPreferences() const {
  return ReadLinuxDisplayPreferences();
}

void AccessibilityManager::StartEventListening() {
  pimpl_->Start();
}

void AccessibilityManager::StopEventListening() {
  pimpl_->Stop();
}

bool AccessibilityManager::IsAnnouncementSupported() {
#if NATIVEAPI_GTK4
  return ResolveGtkAccessibleAnnounce() != nullptr;
#else
  return g_signal_lookup("notification", ATK_TYPE_OBJECT) != 0;
#endif
}

bool AccessibilityManager::Announce(const std::string& message,
                                    AccessibilityAnnouncementPriority priority) {
  if (message.empty()) {
    return false;
  }
  if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
    return false;
  }

#if NATIVEAPI_GTK4
  GtkAccessibleAnnounceFn announce_fn = ResolveGtkAccessibleAnnounce();
  if (!announce_fn) {
    return false;
  }
  GtkWindow* target = FindAnnouncementWindow();
  if (!target) {
    return false;
  }
  // GTK_ACCESSIBLE_ANNOUNCEMENT_PRIORITY_MEDIUM = 1, HIGH = 2.
  const int gtk_priority =
      priority == AccessibilityAnnouncementPriority::High ? 2 : 1;
  announce_fn(GTK_ACCESSIBLE(target), message.c_str(), gtk_priority);
  return true;
#else
  GtkWindow* target = FindAnnouncementWindow();
  if (!target) {
    return false;
  }
  AtkObject* accessible = gtk_widget_get_accessible(GTK_WIDGET(target));
  if (!accessible) {
    return false;
  }
  const guint signal_id = g_signal_lookup("notification", G_OBJECT_TYPE(accessible));
  if (signal_id == 0) {
    return false;
  }
  // ATK_LIVE_POLITE = 1, ATK_LIVE_ASSERTIVE = 2.
  const gint atk_politeness =
      priority == AccessibilityAnnouncementPriority::High ? 2 : 1;
  g_signal_emit(accessible, signal_id, 0, message.c_str(), atk_politeness);
  return true;
#endif
}

}  // namespace nativeapi