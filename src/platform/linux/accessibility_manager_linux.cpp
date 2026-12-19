#include "../../accessibility_manager.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>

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
  // Check if accessibility features are enabled on the Linux system

  // Method 1: Check if AT-SPI accessibility bus is running
  // This is the most reliable way to detect if accessibility is active
  const char* at_spi_bus = g_getenv("AT_SPI_BUS");
  if (at_spi_bus && strlen(at_spi_bus) > 0) {
    return true;
  }

  // Method 2: Check for common accessibility environment variables
  const char* accessibility_enabled = g_getenv("GNOME_ACCESSIBILITY");
  if (accessibility_enabled && g_ascii_strcasecmp(accessibility_enabled, "1") == 0) {
    return true;
  }

  // Method 3: Check if screen reader (Orca) is running
  // This is a fallback method for older systems
  if (system("pgrep -x orca > /dev/null 2>&1") == 0) {
    return true;
  }

  // Method 4: Check GTK accessibility settings if available
  // Some desktop environments set this when accessibility is enabled
  const char* gtk_modules = g_getenv("GTK_MODULES");
  if (gtk_modules && strstr(gtk_modules, "gail") != nullptr) {
    return true;
  }

  // If none of the above methods detect accessibility, assume it's disabled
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

}  // namespace nativeapi