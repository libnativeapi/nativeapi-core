#include <fcntl.h>
#include <gio/gio.h>
#include <glib.h>
#include "gtk_compat_linux.h"
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../application.h"
#include "../shared/application_environment_posix.inl"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../running_application_internal.h"
#include "../../window_manager.h"
#include "../shared/application_mobile_utils.h"
#include "../single_instance_posix.h"
#include "application_system_events_linux.h"
#include "gtk_x11_compat_linux.h"
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
#include "../../system_colors_impl.h"
#endif

namespace nativeapi {

namespace {
std::atomic<Brightness> g_linux_application_brightness{Brightness::System};
}  // namespace

namespace detail {
Brightness GetLinuxApplicationBrightnessOverride() {
  return g_linux_application_brightness.load(std::memory_order_acquire);
}
}  // namespace detail

class Application::Impl {
 public:
  Impl(Application* app)
      : app_(app),
        gtk_app_(nullptr),
        system_event_monitor_(
            [this](SystemShutdownReason reason) {
              app_->Emit<ApplicationSystemShutdownEvent>(reason);
            },
            [this](SystemSessionChangeReason reason, int session_id) {
              app_->Emit<ApplicationSystemSessionChangedEvent>(reason, session_id);
            }) {}
  ~Impl() = default;

  bool Initialize() {
    // Initialize GTK
    if (linux_gtk::InitCheck()) {
#if NATIVEAPI_GTK4
      linux_gtk::TryInitLibadwaita();
#endif
    }

    // Create GTK application. Honor NATIVEAPI_APPLICATION_ID when set by a host
    // (e.g. CrossSwiftUI reading Bundle.main.bundleIdentifier) and mirror it to
    // g_set_prgname() so Wayland xdg_toplevel.app_id matches the installed
    // .desktop file for Dock/taskbar icon binding. Mark NON_UNIQUE when using a
    // custom ID so side-by-side or helper launches do not collide on D-Bus.
#if GLIB_CHECK_VERSION(2, 74, 0)
    GApplicationFlags flags = G_APPLICATION_DEFAULT_FLAGS;
#else
    GApplicationFlags flags = G_APPLICATION_FLAGS_NONE;
#endif
    std::string app_id = "com.nativeapi.application";
    if (const char* env_id = std::getenv("NATIVEAPI_APPLICATION_ID")) {
      if (env_id[0] != '\0' && g_application_id_is_valid(env_id)) {
        app_id = env_id;
        g_set_prgname(app_id.c_str());
        flags = static_cast<GApplicationFlags>(flags | G_APPLICATION_NON_UNIQUE);
      }
    }
    gtk_app_ = gtk_application_new(app_id.c_str(), flags);

    if (!gtk_app_) {
      NATIVEAPI_LOG_ERROR("Application", "gtk_application_new failed");
      return false;
    }

    // Connect to GTK application signals
    g_signal_connect(gtk_app_, "startup", G_CALLBACK(OnStartup), this);
    g_signal_connect(gtk_app_, "activate", G_CALLBACK(OnActivate), this);

    return true;
  }

  int Run() {
    // A GApplication exits its main loop as soon as nothing keeps it alive, and
    // a windowless application has nothing. Hold it until Quit().
    if (!Register()) {
      return -1;
    }
    g_application_hold(G_APPLICATION(gtk_app_));

    // Run the GTK main loop
    int status = g_application_run(G_APPLICATION(gtk_app_), 0, nullptr);

    // g_application_quit() carries no status; Quit() recorded it.
    return status != 0 ? status : app_->exit_code_;
  }

  bool window_loop = false;
  bool resident = false;
  bool resident_hold = false;

  void UpdateResidentHold(bool hold) {
    if (hold == resident_hold) return;
    if (hold)
      g_application_hold(G_APPLICATION(gtk_app_));
    else
      g_application_release(G_APPLICATION(gtk_app_));
    resident_hold = hold;
  }

  int Run(std::shared_ptr<Window> window) {
    if (!window) {
      return -1;
    }

    // Set the window as primary window
    app_->SetPrimaryWindow(window);

    // Register the GApplication before attaching windows so GApplication::startup
    // has already been emitted (required by gtk_application_add_window).
    if (!Register()) {
      return -1;
    }
    GtkWidget* widget = static_cast<GtkWidget*>(window->GetNativeObject());
    if (widget && GTK_IS_WINDOW(widget) &&
        !g_application_get_is_remote(G_APPLICATION(gtk_app_))) {
      if (gtk_window_get_application(GTK_WINDOW(widget)) != gtk_app_) {
        gtk_application_add_window(GTK_APPLICATION(gtk_app_), GTK_WINDOW(widget));
      }
#if NATIVEAPI_GTK4
      if (menubar_ && GTK_IS_APPLICATION_WINDOW(widget)) {
        gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(widget), TRUE);
      }
#endif
    } else {
      // No window to keep it alive (or remote instance): fall back to an explicit hold.
      g_application_hold(G_APPLICATION(gtk_app_));
    }

    window_loop = true;
    UpdateResidentHold(resident);
    // Show the window
    window->Show();
    window->Focus();

    // Run the GTK main loop
    int status = g_application_run(G_APPLICATION(gtk_app_), 0, nullptr);
    window_loop = false;
    UpdateResidentHold(false);

    // g_application_quit() carries no status; Quit() recorded it.
    return status != 0 ? status : app_->exit_code_;
  }

  void Quit(int exit_code) {
    if (app_->running_) {
      // Our Run() owns the loop: stop it so Run() returns the exit code.
      g_application_quit(G_APPLICATION(gtk_app_));
      return;
    }

    // Someone else runs the loop (a Flutter runner, a host pumping it by
    // hand): there is nothing to return to, so end the process, as macOS
    // does through -terminate:.
    ApplicationExitingEvent event(exit_code);
    app_->Emit(event);
    std::exit(exit_code);
  }

  // gtk_application_add_window() and g_application_hold() only take effect on a
  // registered application, and g_application_run() registers too late for that.
  bool Register() {
    if (!gtk_app_) {
      return false;
    }
    if (g_application_get_is_registered(G_APPLICATION(gtk_app_))) {
      return true;
    }
    GError* error = nullptr;
    if (g_application_register(G_APPLICATION(gtk_app_), nullptr, &error)) {
      return true;
    }
    NATIVEAPI_LOG_WARN("Application",
                       "Failed to register application: "
                           << (error ? error->message : "unknown error"));
    g_clear_error(&error);
    return false;
  }

  bool SetIcon(const std::string& icon_path) {
    if (icon_path.empty()) {
      return false;
    }

    // Load icon from file
    GError* error = nullptr;
    GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(icon_path.c_str(), &error);
    if (!pixbuf) {
      NATIVEAPI_LOG_WARN("Application",
                         "gdk_pixbuf_new_from_file failed for '"
                             << icon_path << "': " << (error ? error->message : "unknown"));
      g_clear_error(&error);
      return false;
    }

#if !NATIVEAPI_GTK4
    // Set application icon (GTK 4 uses icon themes / .desktop icons instead).
    gtk_window_set_default_icon(pixbuf);
#endif

    g_object_unref(pixbuf);
    return true;
  }

  bool SetIconImage(std::shared_ptr<Image> image) {
    if (!image) {
      return ResetIcon();
    }
    auto* pixbuf = static_cast<GdkPixbuf*>(image->GetNativeObject());
    if (!pixbuf) {
      return false;
    }
#if !NATIVEAPI_GTK4
    gtk_window_set_default_icon(pixbuf);
#endif
    return true;
  }

  bool ResetIcon() {
#if !NATIVEAPI_GTK4
    gtk_window_set_default_icon(nullptr);
#endif
    return true;
  }

  bool SetDockIconVisible(bool visible) {
    // Linux doesn't have a dock in the same way as macOS
    // This is a no-op for now
    return true;
  }

  bool SetProgressBar(double progress) {
    launcher_progress_visible_ = progress >= 0;
    // LauncherEntry has no indeterminate state; show "busy" as full.
    launcher_progress_ = progress > 1 ? 1.0 : (progress < 0 ? 0.0 : progress);
    return EmitLauncherEntryUpdate();
  }

  bool SetBadgeLabel(const std::string& label) {
    if (label.empty()) {
      launcher_count_visible_ = false;
      launcher_count_ = 0;
      const bool ok = EmitLauncherEntryUpdate();
      if (ok) {
        badge_label_.clear();
      }
      return ok;
    }
    char* end = nullptr;
    long long count = std::strtoll(label.c_str(), &end, 10);
    if (end == label.c_str() || *end != '\0') {
      return false;  // LauncherEntry badges are numeric only.
    }
    launcher_count_visible_ = true;
    launcher_count_ = count;
    const bool ok = EmitLauncherEntryUpdate();
    if (ok) {
      badge_label_ = label;
    }
    return ok;
  }

  std::string GetBadgeLabel() const { return badge_label_; }

  std::string GetSystemLocale() const {
    const gchar* const* langs = g_get_language_names();
    if (langs) {
      for (int i = 0; langs[i] != nullptr; ++i) {
        std::string normalized = detail::NormalizeBcp47Locale(langs[i]);
        if (!normalized.empty()) {
          return normalized;
        }
      }
    }
    const char* env_vars[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    for (const char* name : env_vars) {
      const char* val = std::getenv(name);
      if (val && val[0] != '\0') {
        std::string normalized = detail::NormalizeBcp47Locale(val);
        if (!normalized.empty()) {
          return normalized;
        }
      }
    }
    return "";
  }

  std::vector<std::string> GetPreferredLanguages() const {
    std::vector<std::string> raw;
    const gchar* const* langs = g_get_language_names();
    if (langs) {
      for (int i = 0; langs[i] != nullptr; ++i) {
        raw.emplace_back(langs[i]);
      }
    }
    auto languages = detail::NormalizePreferredLanguages(raw);
    if (!languages.empty()) {
      return languages;
    }
    return detail::NormalizePreferredLanguages({}, GetSystemLocale());
  }

  bool SetBrightness(Brightness brightness) {
    brightness_override_ = brightness;
    g_linux_application_brightness.store(brightness, std::memory_order_release);
    auto notify = []() {
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
      detail::NotifySystemColorsApplicationAppearanceChanged();
#endif
    };
#if NATIVEAPI_GTK4
    linux_gtk::TryInitLibadwaita();
    if (linux_gtk::HasLibadwaita()) {
      // AdwColorScheme: 0 = DEFAULT, 1 = FORCE_LIGHT, 4 = FORCE_DARK
      int adw_scheme = 0;
      if (brightness == Brightness::Light) {
        adw_scheme = 1;
      } else if (brightness == Brightness::Dark) {
        adw_scheme = 4;
      }
      if (linux_gtk::SetLibadwaitaColorScheme(adw_scheme)) {
        // Libadwaita owns theme color-scheme; also setting
        // gtk-application-prefer-dark-theme triggers Adwaita-WARNING.
        notify();
        return true;
      }
    }

    GtkSettings* settings = gtk_settings_get_default();
    if (!settings) {
      notify();
      return false;
    }

    if (brightness == Brightness::System) {
#if GTK_CHECK_VERSION(4, 20, 0)
      gtk_settings_reset_property(settings, "gtk-interface-color-scheme");
#else
      gtk_settings_reset_property(settings, "gtk-application-prefer-dark-theme");
#endif
      if (!original_theme_name_.empty()) {
        g_object_set(settings, "gtk-theme-name", original_theme_name_.c_str(), nullptr);
        original_theme_name_.clear();
      }
      notify();
      return true;
    }

    const bool want_dark = brightness == Brightness::Dark;
    if (!want_dark) {
      // Setting color-scheme=LIGHT / prefer-dark-theme=FALSE is ignored when
      // gtk-theme-name itself is explicitly a dark variant (e.g. "Adwaita-dark"
      // or "Yaru-dark"). Switch to the base light theme and remember the
      // original so Brightness::Dark / Brightness::System can restore it.
      gchar* theme_name = nullptr;
      g_object_get(settings, "gtk-theme-name", &theme_name, nullptr);
      if (theme_name) {
        const size_t len = std::strlen(theme_name);
        if (len > 5 && g_ascii_strcasecmp(theme_name + len - 5, "-dark") == 0) {
          if (original_theme_name_.empty()) {
            original_theme_name_ = theme_name;
          }
          gchar* light_theme_name = g_strndup(theme_name, len - 5);
          g_object_set(settings, "gtk-theme-name", light_theme_name, nullptr);
          g_free(light_theme_name);
        }
      }
      g_free(theme_name);
    } else if (!original_theme_name_.empty()) {
      g_object_set(settings, "gtk-theme-name", original_theme_name_.c_str(), nullptr);
      original_theme_name_.clear();
    }

#if GTK_CHECK_VERSION(4, 20, 0)
    GtkInterfaceColorScheme scheme =
        want_dark ? GTK_INTERFACE_COLOR_SCHEME_DARK : GTK_INTERFACE_COLOR_SCHEME_LIGHT;
    g_object_set(settings, "gtk-interface-color-scheme", scheme, nullptr);
#else
    g_object_set(settings, "gtk-application-prefer-dark-theme",
                 static_cast<gboolean>(want_dark ? TRUE : FALSE), nullptr);
#endif
    notify();
    return true;
#else
    GtkSettings* settings = gtk_settings_get_default();
    if (!settings) {
      notify();
      return false;
    }

    if (brightness == Brightness::System) {
      gtk_settings_reset_property(settings, "gtk-application-prefer-dark-theme");
      if (!original_theme_name_.empty()) {
        g_object_set(settings, "gtk-theme-name", original_theme_name_.c_str(), nullptr);
        original_theme_name_.clear();
      }
      notify();
      return true;
    }

    const gboolean dark = brightness == Brightness::Dark;
    g_object_set(settings, "gtk-application-prefer-dark-theme", dark, nullptr);

    if (!dark) {
      // prefer-dark-theme=false is not enough when the active theme is itself a
      // dark variant such as "Yaru-dark"; switch to the light variant and
      // remember the original so Brightness::System can put it back.
      gchar* theme_name = nullptr;
      g_object_get(settings, "gtk-theme-name", &theme_name, nullptr);
      if (theme_name && g_str_has_suffix(theme_name, "-dark")) {
        if (original_theme_name_.empty()) {
          original_theme_name_ = theme_name;
        }
        gchar* light_theme_name = g_strndup(theme_name, strlen(theme_name) - 5);
        g_object_set(settings, "gtk-theme-name", light_theme_name, nullptr);
        g_free(light_theme_name);
      }
      g_free(theme_name);
    }
    notify();
    return true;
#endif
  }

  Brightness GetSystemBrightness() const {
    bool portal_answered_no_preference = false;
    if (GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)) {
      GVariant* reply = g_dbus_connection_call_sync(
          bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
          "org.freedesktop.portal.Settings", "Read",
          g_variant_new("(ss)", "org.freedesktop.appearance", "color-scheme"),
          G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 200, nullptr, nullptr);
      g_object_unref(bus);
      if (reply) {
        GVariant* outer = nullptr;
        g_variant_get(reply, "(v)", &outer);
        if (outer) {
          GVariant* inner = g_variant_is_of_type(outer, G_VARIANT_TYPE_VARIANT)
                                ? g_variant_get_variant(outer)
                                : g_variant_ref(outer);
          if (inner && g_variant_is_of_type(inner, G_VARIANT_TYPE_UINT32)) {
            guint32 scheme = g_variant_get_uint32(inner);
            g_variant_unref(inner);
            g_variant_unref(outer);
            g_variant_unref(reply);
            if (scheme == 1) {
              return Brightness::Dark;
            }
            if (scheme == 2) {
              return Brightness::Light;
            }
            // GNOME/Ubuntu reports 0 ("no preference") for its standard light
            // mode; only fall back to the desktop GTK theme name below and
            // never to app-applied gtk-application-prefer-dark-theme.
            portal_answered_no_preference = true;
          } else {
            if (inner) {
              g_variant_unref(inner);
            }
            g_variant_unref(outer);
            g_variant_unref(reply);
          }
        } else {
          g_variant_unref(reply);
        }
      }
    }

    GtkSettings* settings = gtk_settings_get_default();
    if (!settings) {
      return portal_answered_no_preference ? Brightness::Light : Brightness::System;
    }
    if (!portal_answered_no_preference && brightness_override_ == Brightness::System) {
      gboolean prefer_dark = FALSE;
      g_object_get(settings, "gtk-application-prefer-dark-theme", &prefer_dark, nullptr);
      if (prefer_dark) {
        return Brightness::Dark;
      }
    }
    const std::string& effective_theme = original_theme_name_;
    if (!effective_theme.empty()) {
      if (g_str_has_suffix(effective_theme.c_str(), "-dark") ||
          g_str_has_suffix(effective_theme.c_str(), "-Dark")) {
        return Brightness::Dark;
      }
      return Brightness::Light;
    }
    gchar* theme_name = nullptr;
    g_object_get(settings, "gtk-theme-name", &theme_name, nullptr);
    bool is_dark = theme_name && (g_str_has_suffix(theme_name, "-dark") ||
                                  g_str_has_suffix(theme_name, "-Dark"));
    g_free(theme_name);
    return is_dark ? Brightness::Dark : Brightness::Light;
  }

  void StartEventMonitoring() {
    if (event_monitoring_) {
      return;
    }
    event_monitoring_ = true;
    last_system_brightness_ = GetSystemBrightness();
    StartActivationMonitoring();
    GError* error = nullptr;
    portal_bus_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (!portal_bus_) {
      NATIVEAPI_LOG_WARN("Application",
                         "g_bus_get_sync failed for session bus monitoring: "
                             << (error ? error->message : "unknown"));
      g_clear_error(&error);
    } else {
      portal_signal_id_ = g_dbus_connection_signal_subscribe(
          portal_bus_, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Settings",
          "SettingChanged", "/org/freedesktop/portal/desktop", "org.freedesktop.appearance",
          G_DBUS_SIGNAL_FLAGS_NONE, OnPortalSettingChanged, this, nullptr);
    }
    GDBusConnection* system_bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
    if (!system_bus) {
      NATIVEAPI_LOG_WARN("Application",
                         "g_bus_get_sync failed for system bus monitoring: "
                             << (error ? error->message : "unknown"));
      g_clear_error(&error);
    }
    system_event_monitor_.Start(system_bus, portal_bus_);
    if (system_bus) {
      g_object_unref(system_bus);
    }
  }

  void StopEventMonitoring() {
    event_monitoring_ = false;
    StopActivationMonitoring();
    system_event_monitor_.Stop();
    if (portal_bus_) {
      if (portal_signal_id_ != 0) {
        g_dbus_connection_signal_unsubscribe(portal_bus_, portal_signal_id_);
        portal_signal_id_ = 0;
      }
      g_object_unref(portal_bus_);
      portal_bus_ = nullptr;
    }
  }

  bool SetMenuBar(std::shared_ptr<Menu> menu) {
    if (!menu) {
      return false;
    }

#if NATIVEAPI_GTK4
    if (!gtk_app_) {
      return false;
    }
    if (!g_application_get_is_registered(G_APPLICATION(gtk_app_)) && !Register()) {
      return false;
    }
    if (g_application_get_is_remote(G_APPLICATION(gtk_app_))) {
      return false;
    }

    linux_gtk::UnbindMenuBarFromApplication(gtk_app_, menubar_actions_);
    if (!linux_gtk::BindMenuBarToApplication(gtk_app_, menu, menubar_actions_)) {
      return false;
    }

    void* native = menu->GetNativeObject();
    if (!native || !G_IS_MENU_MODEL(native)) {
      linux_gtk::UnbindMenuBarFromApplication(gtk_app_, menubar_actions_);
      return false;
    }

    gtk_application_set_menubar(gtk_app_, G_MENU_MODEL(native));
    menubar_ = std::move(menu);

    for (GList* l = gtk_application_get_windows(gtk_app_); l != nullptr; l = l->next) {
      if (GTK_IS_APPLICATION_WINDOW(l->data)) {
        gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(l->data), TRUE);
      }
    }
    return true;
#else
    // Get the native menu handle
    GtkWidget* gtk_menu = static_cast<GtkWidget*>(menu->GetNativeObject());
    if (!gtk_menu) {
      return false;
    }

    // Note: gtk_application_set_app_menu expects GMenuModel, but our Menu
    // class uses legacy GtkMenu widgets. Setting application menu bar is not
    // supported with legacy menus in GTK3. Users should add menu bars directly
    // to their windows instead.
    // TODO: Consider implementing GMenuModel-based menus in the future.

    return false;  // Not supported with legacy GtkMenu
#endif
  }

  void CleanupEventMonitoring() {
    StopEventMonitoring();
    // Clean up Linux-specific event monitoring
    single_instance_.ReleaseLock();

    if (gtk_app_) {
#if NATIVEAPI_GTK4
      linux_gtk::UnbindMenuBarFromApplication(gtk_app_, menubar_actions_);
      if (menubar_ && g_application_get_is_registered(G_APPLICATION(gtk_app_)) &&
          !g_application_get_is_remote(G_APPLICATION(gtk_app_))) {
        gtk_application_set_menubar(gtk_app_, nullptr);
      }
      menubar_.reset();
#endif
      g_object_unref(gtk_app_);
      gtk_app_ = nullptr;
    }
  }

  bool RequestSingleInstanceLock(const std::string& identifier,
                                 const std::vector<std::string>& arguments) {
    return single_instance_.RequestLock(
        identifier, arguments,
        [this](std::vector<std::string> args, std::string cwd) {
          app_->NotifySecondInstance(std::move(args), std::move(cwd));
        });
  }

  bool HasSingleInstanceLock() const { return single_instance_.HasLock(); }

  void ReleaseSingleInstanceLock() { single_instance_.ReleaseLock(); }

 private:
  Application* app_;
  GtkApplication* gtk_app_;
  detail::SingleInstancePosix single_instance_;
  double launcher_progress_ = 0.0;
  bool launcher_progress_visible_ = false;
  long long launcher_count_ = 0;
  bool launcher_count_visible_ = false;
  std::string badge_label_;
  std::string original_theme_name_;
  Brightness brightness_override_ = Brightness::System;
  bool event_monitoring_ = false;
  GDBusConnection* portal_bus_ = nullptr;
  guint portal_signal_id_ = 0;
  Brightness last_system_brightness_ = Brightness::System;
  detail::LinuxSystemEventMonitor system_event_monitor_;
  bool last_active_ = false;
  guint deactivate_idle_id_ = 0;
  std::unordered_map<GtkWindow*, gulong> active_window_handlers_;
#if NATIVEAPI_GTK4
  GListModel* toplevels_model_ = nullptr;
  gulong toplevels_changed_id_ = 0;
  std::shared_ptr<Menu> menubar_;
  std::vector<std::string> menubar_actions_;
#else
  gulong show_emission_hook_id_ = 0;
#endif

  void WatchToplevel(GtkWindow* win) {
    if (!win || !GTK_IS_WINDOW(win) || active_window_handlers_.count(win)) {
      return;
    }
    gulong handler_id =
        g_signal_connect(win, "notify::is-active", G_CALLBACK(OnToplevelActiveChanged), this);
    active_window_handlers_[win] = handler_id;
    g_object_weak_ref(G_OBJECT(win), OnWatchedToplevelDestroyed, this);
  }

  void StartActivationMonitoring() {
    last_active_ = app_->IsActive();
    if (!gdk_display_get_default()) {
      return;
    }
#if NATIVEAPI_GTK4
    toplevels_model_ = gtk_window_get_toplevels();
    if (toplevels_model_) {
      const guint count = g_list_model_get_n_items(toplevels_model_);
      for (guint i = 0; i < count; ++i) {
        GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels_model_, i));
        if (win) {
          WatchToplevel(win);
          g_object_unref(win);
        }
      }
      toplevels_changed_id_ = g_signal_connect(toplevels_model_, "items-changed",
                                               G_CALLBACK(OnToplevelsItemsChanged), this);
    }
#else
    GList* toplevels = gtk_window_list_toplevels();
    for (GList* l = toplevels; l != nullptr; l = l->next) {
      WatchToplevel(GTK_WINDOW(l->data));
    }
    g_list_free(toplevels);
    g_type_class_unref(g_type_class_ref(GTK_TYPE_WIDGET));
    guint show_signal = g_signal_lookup("show", GTK_TYPE_WIDGET);
    if (show_signal && show_emission_hook_id_ == 0) {
      show_emission_hook_id_ =
          g_signal_add_emission_hook(show_signal, 0, OnWidgetShowHook, this, nullptr);
    }
#endif
  }

  void StopActivationMonitoring() {
    if (deactivate_idle_id_ != 0) {
      g_source_remove(deactivate_idle_id_);
      deactivate_idle_id_ = 0;
    }
#if NATIVEAPI_GTK4
    if (toplevels_model_ && toplevels_changed_id_ != 0) {
      if (g_signal_handler_is_connected(toplevels_model_, toplevels_changed_id_)) {
        g_signal_handler_disconnect(toplevels_model_, toplevels_changed_id_);
      }
      toplevels_changed_id_ = 0;
    }
    toplevels_model_ = nullptr;
#else
    if (show_emission_hook_id_ != 0) {
      guint show_signal = g_signal_lookup("show", GTK_TYPE_WIDGET);
      if (show_signal) {
        g_signal_remove_emission_hook(show_signal, show_emission_hook_id_);
      }
      show_emission_hook_id_ = 0;
    }
#endif
    for (const auto& [win, handler_id] : active_window_handlers_) {
      if (handler_id != 0 && g_signal_handler_is_connected(win, handler_id)) {
        g_signal_handler_disconnect(win, handler_id);
      }
      g_object_weak_unref(G_OBJECT(win), OnWatchedToplevelDestroyed, this);
    }
    active_window_handlers_.clear();
    last_active_ = false;
  }

  void ReconcileActiveState(bool hint_active) {
    if (!event_monitoring_) {
      return;
    }
    if (hint_active || app_->IsActive()) {
      if (deactivate_idle_id_ != 0) {
        g_source_remove(deactivate_idle_id_);
        deactivate_idle_id_ = 0;
      }
      if (!last_active_) {
        last_active_ = true;
        app_->Emit<ApplicationActivatedEvent>();
      }
      return;
    }
    if (last_active_ && deactivate_idle_id_ == 0) {
      // Coalesce deactivation across same-app A -> B window switches, where
      // GTK delivers A's is-active=FALSE before B's is-active=TRUE.
      deactivate_idle_id_ = g_idle_add_full(G_PRIORITY_LOW, OnCheckDeactivatedIdle, this, nullptr);
    }
  }

  static gboolean OnCheckDeactivatedIdle(gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl) {
      return G_SOURCE_REMOVE;
    }
    impl->deactivate_idle_id_ = 0;
    if (impl->event_monitoring_ && impl->last_active_ && !impl->app_->IsActive()) {
      impl->last_active_ = false;
      impl->app_->Emit<ApplicationDeactivatedEvent>();
    }
    return G_SOURCE_REMOVE;
  }

  static void OnToplevelActiveChanged(GtkWindow* win, GParamSpec*, gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl || !win) {
      return;
    }
    impl->ReconcileActiveState(gtk_window_is_active(win) != FALSE);
  }

  static void OnWatchedToplevelDestroyed(gpointer user_data, GObject* where_the_object_was) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl) {
      return;
    }
    impl->active_window_handlers_.erase(reinterpret_cast<GtkWindow*>(where_the_object_was));
    impl->ReconcileActiveState(false);
  }

#if NATIVEAPI_GTK4
  static void OnToplevelsItemsChanged(GListModel* model,
                                      guint position,
                                      guint,
                                      guint added,
                                      gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl || !model) {
      return;
    }
    for (guint i = 0; i < added; ++i) {
      GtkWindow* win = GTK_WINDOW(g_list_model_get_item(model, position + i));
      if (win) {
        impl->WatchToplevel(win);
        if (gtk_window_is_active(win)) {
          impl->ReconcileActiveState(true);
        }
        g_object_unref(win);
      }
    }
  }
#else
  static gboolean OnWidgetShowHook(GSignalInvocationHint*,
                                   guint,
                                   const GValue* param_values,
                                   gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl || !impl->event_monitoring_) {
      return TRUE;
    }
    GObject* obj = G_OBJECT(g_value_get_object(&param_values[0]));
    if (obj && GTK_IS_WINDOW(obj)) {
      impl->WatchToplevel(GTK_WINDOW(obj));
    }
    return TRUE;
  }
#endif

  static void OnPortalSettingChanged(GDBusConnection*,
                                     const gchar*,
                                     const gchar*,
                                     const gchar*,
                                     const gchar*,
                                     GVariant* parameters,
                                     gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    if (!impl || !parameters) {
      return;
    }
    const gchar* ns = nullptr;
    const gchar* key = nullptr;
    GVariant* value = nullptr;
    g_variant_get(parameters, "(&s&sv)", &ns, &key, &value);
    if (value) {
      if (ns && key && std::strcmp(ns, "org.freedesktop.appearance") == 0 &&
          std::strcmp(key, "color-scheme") == 0) {
        Brightness current = impl->GetSystemBrightness();
        if (current != impl->last_system_brightness_) {
          impl->last_system_brightness_ = current;
          impl->app_->Emit<ApplicationSystemBrightnessChangedEvent>(current);
        }
      }
      g_variant_unref(value);
    }
  }

  // Broadcasts the com.canonical.Unity.LauncherEntry "Update" signal that
  // Unity, Plasma, elementary and Dash to Dock listen for. The entry is keyed
  // on the desktop file, which is assumed to be named after the program.
  bool EmitLauncherEntryUpdate() {
    const gchar* program_name = g_get_prgname();
    if (!program_name) {
      return false;
    }
    GError* error = nullptr;
    GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (!bus) {
      NATIVEAPI_LOG_WARN("Application",
                         "g_bus_get_sync failed for launcher entry update: "
                             << (error ? error->message : "unknown"));
      g_clear_error(&error);
      return false;
    }

    gchar* app_uri = g_strdup_printf("application://%s.desktop", program_name);
    GVariantBuilder builder;
    g_variant_builder_init(&builder, G_VARIANT_TYPE("a{sv}"));
    g_variant_builder_add(&builder, "{sv}", "progress", g_variant_new_double(launcher_progress_));
    g_variant_builder_add(&builder, "{sv}", "progress-visible",
                          g_variant_new_boolean(launcher_progress_visible_));
    g_variant_builder_add(&builder, "{sv}", "count", g_variant_new_int64(launcher_count_));
    g_variant_builder_add(&builder, "{sv}", "count-visible",
                          g_variant_new_boolean(launcher_count_visible_));
    GVariant* parameters = g_variant_new("(sa{sv})", app_uri, &builder);

    gboolean ok = g_dbus_connection_emit_signal(bus, nullptr, "/", "com.canonical.Unity.LauncherEntry",
                                                "Update", parameters, &error);
    if (!ok) {
      NATIVEAPI_LOG_WARN("Application",
                         "Failed to emit LauncherEntry Update signal: "
                             << (error ? error->message : "unknown"));
      g_clear_error(&error);
    }
    g_free(app_uri);
    g_object_unref(bus);
    return ok;
  }

  static void OnStartup(GApplication* app, gpointer user_data) {
    Impl* impl = static_cast<Impl*>(user_data);

    // Emit application started event
    ApplicationStartedEvent event;
    impl->app_->Emit(event);
  }

  static void OnActivate(GApplication* app, gpointer user_data) {
    (void)app;
    Impl* impl = static_cast<Impl*>(user_data);
    if (!impl) {
      return;
    }
    if (impl->app_->IsActive()) {
      impl->ReconcileActiveState(true);
    }
  }
};

Application::Application()
    : initialized_(true), running_(false), exit_code_(0), pimpl_(std::make_unique<Impl>(this)) {
  // Perform platform-specific initialization automatically
  pimpl_->Initialize();

  // Emit application started event
  Emit<ApplicationStartedEvent>();
}

Application::~Application() {
  ReleaseSingleInstanceLock();
  ShutdownEmitter();
  InvalidateQuitRequest();
  // Clean up platform-specific event monitoring
  pimpl_->CleanupEventMonitoring();
}

int Application::Run() {
  running_ = true;
  exit_code_ = 0;

  // Start the platform-specific main event loop
  int result = pimpl_->Run();

  running_ = false;

  // Emit exit event
  Emit<ApplicationExitingEvent>(result);

  return result;
}

int Application::Run(std::shared_ptr<Window> window) {
  if (!window) {
    return -1;  // Invalid window
  }

  running_ = true;
  exit_code_ = 0;

  // Start the platform-specific main event loop with window
  int result = pimpl_->Run(window);

  running_ = false;

  // Emit exit event
  Emit<ApplicationExitingEvent>(result);

  return result;
}

void Application::Quit(int exit_code) {
  RequestQuit(exit_code);
}

void Application::PerformQuit(int exit_code) {
  pimpl_->Quit(exit_code);
}

bool Application::IsRunning() const {
  return running_;
}

bool Application::IsSingleInstance() const {
  return HasSingleInstanceLock();
}

bool Application::RequestSingleInstanceLock(const std::string& identifier,
                                            const std::vector<std::string>& arguments) {
  return pimpl_->RequestSingleInstanceLock(identifier, arguments);
}

bool Application::HasSingleInstanceLock() const {
  return pimpl_->HasSingleInstanceLock();
}

void Application::ReleaseSingleInstanceLock() {
  pimpl_->ReleaseSingleInstanceLock();
}

bool Application::SetIdentifier(const std::string&) {
  return false;
}

std::string Application::GetIdentifier() const {
  return "";
}

// No application-level hiding here; see Application::Hide().
bool Application::Show() {
  return false;
}

bool Application::Hide() {
  return false;
}

bool Application::IsVisible() const {
  return true;
}

bool Application::SetIcon(const std::string& icon_path) {
  return pimpl_->SetIcon(icon_path);
}

bool Application::SetIconImage(std::shared_ptr<Image> image) {
  return pimpl_->SetIconImage(std::move(image));
}

bool Application::ResetIcon() {
  return pimpl_->ResetIcon();
}

bool Application::SetTerminateAfterLastWindowClosed(bool is_enabled) {
  pimpl_->resident = !is_enabled;
  if (pimpl_->window_loop) pimpl_->UpdateResidentHold(pimpl_->resident);
  return true;
}

bool Application::ShouldTerminateAfterLastWindowClosed() const { return !pimpl_->resident; }

bool Application::IsActive() const {
  if (!gdk_display_get_default()) return false;
#if NATIVEAPI_GTK4
  GListModel* toplevels = gtk_window_get_toplevels();
  if (!toplevels) return false;
  const guint count = g_list_model_get_n_items(toplevels);
  bool active = false;
  for (guint i = 0; i < count; ++i) {
    GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
    if (!win) continue;
    if (gtk_window_is_active(win)) {
      active = true;
    }
    g_object_unref(win);
    if (active) break;
  }
  return active;
#else
  GList* windows = gtk_window_list_toplevels();
  bool active = false;
  for (GList* item = windows; item; item = item->next) {
    if (gtk_window_is_active(GTK_WINDOW(item->data))) {
      active = true;
      break;
    }
  }
  g_list_free(windows);
  return active;
#endif
}

ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  return IsActive() ? ApplicationLifecyclePhase::Active : ApplicationLifecyclePhase::Inactive;
}

bool Application::Deactivate() { return false; }

bool Application::SetDockIconVisible(bool visible) {
  return pimpl_->SetDockIconVisible(visible);
}

bool Application::SetProgressBar(double progress) {
  return pimpl_->SetProgressBar(progress);
}

bool Application::SetBadgeLabel(const std::string& label) {
  return pimpl_->SetBadgeLabel(label);
}

std::string Application::GetBadgeLabel() const {
  return pimpl_->GetBadgeLabel();
}

bool Application::SetBrightness(Brightness brightness) {
  return pimpl_->SetBrightness(brightness);
}

Brightness Application::GetSystemBrightness() const {
  return pimpl_->GetSystemBrightness();
}

std::string Application::GetSystemLocale() const {
  return pimpl_->GetSystemLocale();
}

std::vector<std::string> Application::GetPreferredLanguages() const {
  return pimpl_->GetPreferredLanguages();
}

bool Application::SetMenuBar(std::shared_ptr<Menu> menu) {
  return pimpl_->SetMenuBar(menu);
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return primary_window_;
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  primary_window_ = window;
}

std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  auto& window_manager = WindowManager::GetInstance();
  return window_manager.GetAll();
}

FrontmostApplication Application::GetFrontmostApplication() const {
  FrontmostApplication info;
#ifdef GDK_WINDOWING_X11
  GdkDisplay* display = gdk_display_get_default();
  if (!display || !GDK_IS_X11_DISPLAY(display)) {
    return info;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  if (!xdisplay) {
    return info;
  }
  Atom active_atom = XInternAtom(xdisplay, "_NET_ACTIVE_WINDOW", True);
  if (active_atom == 0) {
    return info;
  }
  Atom actual_type = 0;
  int actual_format = 0;
  unsigned long item_count = 0;
  unsigned long bytes_after = 0;
  unsigned char* prop_data = nullptr;
  ::Window active_window = 0;
  if (XGetWindowProperty(xdisplay, DefaultRootWindow(xdisplay), active_atom, 0, 1, False,
                         XA_WINDOW, &actual_type, &actual_format, &item_count, &bytes_after,
                         &prop_data) == Success &&
      prop_data != nullptr) {
    if (actual_format == 32 && item_count >= 1) {
      active_window = *reinterpret_cast<::Window*>(prop_data);
    }
    XFree(prop_data);
  }
  if (active_window == 0) {
    return info;
  }

  Atom pid_atom = XInternAtom(xdisplay, "_NET_WM_PID", True);
  if (pid_atom != 0) {
    prop_data = nullptr;
    if (XGetWindowProperty(xdisplay, active_window, pid_atom, 0, 1, False, XA_CARDINAL,
                           &actual_type, &actual_format, &item_count, &bytes_after,
                           &prop_data) == Success &&
        prop_data != nullptr) {
      if (actual_format == 32 && item_count >= 1) {
        const unsigned long pid = *reinterpret_cast<unsigned long*>(prop_data);
        info.process_id = static_cast<size_t>(pid);
      }
      XFree(prop_data);
    }
  }

  XClassHint class_hint{};
  if (XGetClassHint(xdisplay, active_window, &class_hint) != 0) {
    std::string res_name = class_hint.res_name ? class_hint.res_name : "";
    std::string res_class = class_hint.res_class ? class_hint.res_class : "";
    if (class_hint.res_name) {
      XFree(class_hint.res_name);
    }
    if (class_hint.res_class) {
      XFree(class_hint.res_class);
    }
    info.identifier = !res_name.empty() ? res_name : res_class;
    info.name = !res_class.empty() ? res_class : res_name;
  }

  if (info.identifier.empty() && info.process_id > 0) {
    std::ifstream comm("/proc/" + std::to_string(info.process_id) + "/comm");
    std::string proc_name;
    if (std::getline(comm, proc_name) && !proc_name.empty()) {
      info.identifier = proc_name;
      if (info.name.empty()) {
        info.name = proc_name;
      }
    }
  }
#endif
  return info;
}

namespace {

std::string LowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string TrimWhitespace(const std::string& s) {
  size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
  size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
  return s.substr(start, end - start);
}

std::shared_ptr<Image> ResolveLinuxIcon(const std::string& icon_name) {
  if (icon_name.empty()) return nullptr;
  namespace fs = std::filesystem;
  std::error_code ec;
  if (icon_name[0] == '/' && fs::is_regular_file(icon_name, ec)) {
    return Image::FromFile(icon_name);
  }
  const std::vector<std::string> dirs = {
      "/usr/share/icons/hicolor/64x64/apps",
      "/usr/share/icons/hicolor/128x128/apps",
      "/usr/share/icons/hicolor/48x48/apps",
      "/usr/share/icons/hicolor/256x256/apps",
      "/usr/share/icons/hicolor/scalable/apps",
      "/usr/share/pixmaps",
  };
  for (const auto& dir : dirs) {
    for (const char* ext : {".png", ".svg", ".xpm", ""}) {
      fs::path candidate = fs::path(dir) / (icon_name + ext);
      if (fs::is_regular_file(candidate, ec)) {
        if (auto img = Image::FromFile(candidate.string())) {
          return img;
        }
      }
    }
  }
  return nullptr;
}

struct DesktopEntryInfo {
  std::string desktop_id;
  std::string name;
  std::string icon;
  std::string wm_class;
  std::string exec_base;
};

bool ParseDesktopFile(const std::filesystem::path& path, DesktopEntryInfo& out) {
  std::ifstream in(path);
  if (!in) return false;
  out = {};
  out.desktop_id = path.filename().string();
  bool in_entry = false;
  std::string line;
  while (std::getline(in, line)) {
    line = TrimWhitespace(line);
    if (line.empty() || line[0] == '#') continue;
    if (line.front() == '[' && line.back() == ']') {
      in_entry = (line == "[Desktop Entry]");
      continue;
    }
    if (!in_entry) continue;
    auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = TrimWhitespace(line.substr(0, eq));
    std::string val = TrimWhitespace(line.substr(eq + 1));
    if (key == "Name" && out.name.empty()) {
      out.name = val;
    } else if (key == "Icon" && out.icon.empty()) {
      out.icon = val;
    } else if (key == "StartupWMClass" && out.wm_class.empty()) {
      out.wm_class = val;
    } else if (key == "Exec" && out.exec_base.empty()) {
      // First whitespace-delimited token (strip surrounding quotes if any).
      std::string tok;
      if (!val.empty() && val.front() == '"') {
        auto close = val.find('"', 1);
        tok = close != std::string::npos ? val.substr(1, close - 1) : val.substr(1);
      } else {
        auto sp = val.find_first_of(" \t");
        tok = sp != std::string::npos ? val.substr(0, sp) : val;
      }
      out.exec_base = std::filesystem::path(tok).filename().string();
    }
  }
  return !out.name.empty();
}

ApplicationMetadata ResolveDesktopMetadata(const std::string& query) {
  ApplicationMetadata meta;
  if (query.empty()) return meta;
  namespace fs = std::filesystem;
  std::error_code ec;

  // Direct .desktop file path.
  if (query[0] == '/' && fs::is_regular_file(query, ec)) {
    DesktopEntryInfo info;
    if (fs::path(query).extension() == ".desktop" && ParseDesktopFile(query, info)) {
      meta.identifier = info.desktop_id;
      meta.name = info.name;
      meta.icon = ResolveLinuxIcon(info.icon);
      return meta;
    }
  }

  std::vector<fs::path> search_dirs;
  if (const char* xdg_data_home = std::getenv("XDG_DATA_HOME");
      xdg_data_home && *xdg_data_home) {
    search_dirs.push_back(fs::path(xdg_data_home) / "applications");
  } else if (const char* home = std::getenv("HOME"); home && *home) {
    search_dirs.push_back(fs::path(home) / ".local/share/applications");
  }
  search_dirs.emplace_back("/usr/local/share/applications");
  search_dirs.emplace_back("/usr/share/applications");

  const std::string query_lower = LowerAscii(query);
  const std::string query_stem =
      LowerAscii(fs::path(query).filename().string());
  const std::string query_desktop =
      query_lower.size() > 8 && query_lower.substr(query_lower.size() - 8) == ".desktop"
          ? query_lower
          : query_lower + ".desktop";

  for (const auto& dir : search_dirs) {
    if (!fs::is_directory(dir, ec)) continue;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
      if (!entry.is_regular_file(ec) || entry.path().extension() != ".desktop") continue;
      DesktopEntryInfo info;
      if (!ParseDesktopFile(entry.path(), info)) continue;
      const std::string id_lower = LowerAscii(info.desktop_id);
      const std::string wm_lower = LowerAscii(info.wm_class);
      const std::string exec_lower = LowerAscii(info.exec_base);
      const std::string name_lower = LowerAscii(info.name);
      if (id_lower == query_desktop || id_lower == query_lower ||
          (!wm_lower.empty() && wm_lower == query_lower) ||
          (!exec_lower.empty() && (exec_lower == query_lower || exec_lower == query_stem)) ||
          name_lower == query_lower) {
        meta.identifier = info.desktop_id;
        meta.name = info.name;
        meta.icon = ResolveLinuxIcon(info.icon);
        return meta;
      }
    }
  }

  if (query[0] == '/' && fs::exists(query, ec)) {
    fs::path p(query);
    meta.identifier = p.filename().string();
    meta.name = p.stem().string();
  }
  return meta;
}

}  // namespace

std::vector<std::shared_ptr<RunningApplication>> Application::GetRunningApplications() const {
  std::vector<std::shared_ptr<RunningApplication>> result;
#ifdef GDK_WINDOWING_X11
  GdkDisplay* display = gdk_display_get_default();
  if (!display || !GDK_IS_X11_DISPLAY(display)) {
    return result;
  }
  ::Display* xdisplay = gdk_x11_display_get_xdisplay(display);
  if (!xdisplay) {
    return result;
  }
  const ::Window root = DefaultRootWindow(xdisplay);
  Atom client_list_atom = XInternAtom(xdisplay, "_NET_CLIENT_LIST", True);
  if (client_list_atom == 0) {
    return result;
  }

  ::Window active_window = 0;
  Atom active_atom = XInternAtom(xdisplay, "_NET_ACTIVE_WINDOW", True);
  if (active_atom != 0) {
    Atom actual_type = 0;
    int actual_format = 0;
    unsigned long item_count = 0;
    unsigned long bytes_after = 0;
    unsigned char* prop_data = nullptr;
    if (XGetWindowProperty(xdisplay, root, active_atom, 0, 1, False, XA_WINDOW, &actual_type,
                           &actual_format, &item_count, &bytes_after, &prop_data) == Success &&
        prop_data != nullptr) {
      if (actual_format == 32 && item_count >= 1) {
        active_window = *reinterpret_cast<::Window*>(prop_data);
      }
      XFree(prop_data);
    }
  }

  Atom actual_type = 0;
  int actual_format = 0;
  unsigned long item_count = 0;
  unsigned long bytes_after = 0;
  unsigned char* list_data = nullptr;
  if (XGetWindowProperty(xdisplay, root, client_list_atom, 0, 4096, False, XA_WINDOW, &actual_type,
                         &actual_format, &item_count, &bytes_after, &list_data) != Success ||
      !list_data) {
    return result;
  }

  Atom pid_atom = XInternAtom(xdisplay, "_NET_WM_PID", True);
  std::unordered_set<uint32_t> seen_pids;
  auto* windows = reinterpret_cast<::Window*>(list_data);
  for (unsigned long i = 0; i < item_count; ++i) {
    const ::Window win = windows[i];
    uint32_t pid = 0;
    if (pid_atom != 0) {
      unsigned char* pid_data = nullptr;
      Atom p_type = 0;
      int p_fmt = 0;
      unsigned long p_cnt = 0;
      unsigned long p_after = 0;
      if (XGetWindowProperty(xdisplay, win, pid_atom, 0, 1, False, XA_CARDINAL, &p_type, &p_fmt,
                             &p_cnt, &p_after, &pid_data) == Success &&
          pid_data != nullptr) {
        if (p_fmt == 32 && p_cnt >= 1) {
          pid = static_cast<uint32_t>(*reinterpret_cast<unsigned long*>(pid_data));
        }
        XFree(pid_data);
      }
    }
    if (pid == 0 || !seen_pids.insert(pid).second) {
      continue;
    }

    detail::RunningApplicationData data;
    data.pid = pid;
    data.frontmost = (active_window != 0 && win == active_window);

    XClassHint class_hint{};
    if (XGetClassHint(xdisplay, win, &class_hint) != 0) {
      std::string res_name = class_hint.res_name ? class_hint.res_name : "";
      std::string res_class = class_hint.res_class ? class_hint.res_class : "";
      if (class_hint.res_name) XFree(class_hint.res_name);
      if (class_hint.res_class) XFree(class_hint.res_class);
      data.identifier = !res_name.empty() ? res_name : res_class;
      data.name = !res_class.empty() ? res_class : res_name;
    }

    if (data.identifier.empty()) {
      std::ifstream comm("/proc/" + std::to_string(pid) + "/comm");
      std::string proc_name;
      if (std::getline(comm, proc_name) && !proc_name.empty()) {
        data.identifier = proc_name;
        if (data.name.empty()) data.name = proc_name;
      }
    }

    if (!data.identifier.empty()) {
      auto meta = ResolveDesktopMetadata(data.identifier);
      if (!meta.name.empty()) data.name = meta.name;
      if (meta.icon) data.icon = meta.icon;
    }
    result.push_back(MakeRunningApplication(std::move(data)));
  }
  XFree(list_data);
#endif
  return result;
}

ApplicationMetadata Application::ResolveAppMetadata(const std::string& identifier_or_path) const {
  return ResolveDesktopMetadata(identifier_or_path);
}

void Application::StartEventListening() {
  auto update = CreateGuardedCallback<>(std::function<void()>([this] {
    if (pimpl_ && GetTotalListenerCount() > 0) {
      pimpl_->StartEventMonitoring();
    }
  }));
  if (IsMainThread()) {
    update();
  } else {
    (void)RunOnMainThread(std::move(update));
  }
}

void Application::StopEventListening() {
  auto update = CreateGuardedCallback<>(std::function<void()>([this] {
    if (pimpl_ && GetTotalListenerCount() == 0) {
      pimpl_->StopEventMonitoring();
    }
  }));
  if (IsMainThread()) {
    update();
  } else {
    (void)RunOnMainThread(std::move(update));
  }
}

}  // namespace nativeapi
