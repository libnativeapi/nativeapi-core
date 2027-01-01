#include "../../system_colors_impl.h"

#include <gio/gio.h>
#include <glib.h>
#include "gtk_compat_linux.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <mutex>
#include <string>
#include <unordered_map>

namespace nativeapi::detail {
Brightness GetLinuxApplicationBrightnessOverride();
}  // namespace nativeapi::detail

namespace nativeapi {

namespace {

constexpr const char* kA11yInterfaceSchema = "org.gnome.desktop.a11y.interface";

unsigned char FloatChannelToByte(double value) {
  const double clamped = std::clamp(value, 0.0, 1.0);
  return static_cast<unsigned char>(std::clamp<long>(std::lround(clamped * 255.0), 0, 255));
}

Color FromGdkRgba(const GdkRGBA& rgba) {
  return Color::FromRGBA(FloatChannelToByte(rgba.red), FloatChannelToByte(rgba.green),
                         FloatChannelToByte(rgba.blue), FloatChannelToByte(rgba.alpha));
}

SystemColorEntry MakeEntry(Color color, SystemColorSource source) {
  SystemColorEntry entry{};
  entry.available = true;
  entry.color = color;
  entry.source = source;
  return entry;
}

GSettings* TryCreateGSettings(const char* schema_id) {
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

bool GSettingsSchemaHasKey(GSettings* settings, const char* key) {
  if (!settings) {
    return false;
  }
  GSettingsSchema* schema = nullptr;
  g_object_get(settings, "settings-schema", &schema, nullptr);
  if (!schema) {
    return false;
  }
  const bool has = g_settings_schema_has_key(schema, key) != FALSE;
  g_settings_schema_unref(schema);
  return has;
}

bool ReadPortalAppearanceVariant(const char* key, GVariant** out_value) {
  if (!out_value) {
    return false;
  }
  *out_value = nullptr;
  GDBusConnection* bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!bus) {
    return false;
  }
  GVariant* reply = g_dbus_connection_call_sync(
      bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
      "org.freedesktop.portal.Settings", "Read",
      g_variant_new("(ss)", "org.freedesktop.appearance", key), G_VARIANT_TYPE("(v)"),
      G_DBUS_CALL_FLAGS_NONE, 150, nullptr, nullptr);
  g_object_unref(bus);
  if (!reply) {
    return false;
  }
  GVariant* outer = nullptr;
  g_variant_get(reply, "(v)", &outer);
  g_variant_unref(reply);
  if (!outer) {
    return false;
  }
  if (g_variant_is_of_type(outer, G_VARIANT_TYPE_VARIANT)) {
    *out_value = g_variant_get_variant(outer);
    g_variant_unref(outer);
  } else {
    *out_value = outer;
  }
  return *out_value != nullptr;
}

bool QueryPortalAccentColor(Color& out_color) {
  GVariant* val = nullptr;
  if (!ReadPortalAppearanceVariant("accent-color", &val) || !val) {
    return false;
  }
  bool ok = false;
  if (g_variant_is_of_type(val, G_VARIANT_TYPE("(ddd)"))) {
    gdouble r = 0.0;
    gdouble g = 0.0;
    gdouble b = 0.0;
    g_variant_get(val, "(ddd)", &r, &g, &b);
    if (std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && r >= 0.0 && r <= 1.0 &&
        g >= 0.0 && g <= 1.0 && b >= 0.0 && b <= 1.0) {
      out_color = Color::FromRGBA(FloatChannelToByte(r), FloatChannelToByte(g),
                                  FloatChannelToByte(b), 255);
      ok = true;
    }
  }
  g_variant_unref(val);
  return ok;
}

bool QueryHighContrast() {
  GVariant* val = nullptr;
  if (ReadPortalAppearanceVariant("contrast", &val) && val) {
    if (g_variant_is_of_type(val, G_VARIANT_TYPE_UINT32)) {
      const bool hc = g_variant_get_uint32(val) == 1;
      g_variant_unref(val);
      return hc;
    }
    g_variant_unref(val);
  }

  if (GSettings* a11y = TryCreateGSettings(kA11yInterfaceSchema)) {
    bool hc = false;
    if (GSettingsSchemaHasKey(a11y, "high-contrast")) {
      hc = g_settings_get_boolean(a11y, "high-contrast") != FALSE;
    }
    g_object_unref(a11y);
    return hc;
  }

  if (GtkSettings* settings = gtk_settings_get_default()) {
    gchar* theme_name = nullptr;
    g_object_get(settings, "gtk-theme-name", &theme_name, nullptr);
    bool hc = false;
    if (theme_name) {
      gchar* lower = g_ascii_strdown(theme_name, -1);
      hc = lower && (std::strstr(lower, "highcontrast") != nullptr ||
                     std::strstr(lower, "high-contrast") != nullptr);
      g_free(lower);
      g_free(theme_name);
    }
    return hc;
  }
  return false;
}

std::string CurrentGtkBaseThemeName(bool* out_theme_is_dark) {
  if (out_theme_is_dark) {
    *out_theme_is_dark = false;
  }
  GtkSettings* settings = gtk_settings_get_default();
  if (!settings) {
    return "Adwaita";
  }
  gchar* raw_name = nullptr;
  gboolean prefer_dark = FALSE;
  g_object_get(settings, "gtk-theme-name", &raw_name, "gtk-application-prefer-dark-theme",
               &prefer_dark, nullptr);
  std::string name = raw_name ? raw_name : "Adwaita";
  g_free(raw_name);

  bool is_dark = prefer_dark != FALSE;
  if (name.size() > 5) {
    const char* suffix = name.c_str() + (name.size() - 5);
    if (g_ascii_strcasecmp(suffix, "-dark") == 0) {
      is_dark = true;
      name.resize(name.size() - 5);
    }
  }
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 20, 0)
  GtkInterfaceColorScheme scheme = GTK_INTERFACE_COLOR_SCHEME_UNSUPPORTED;
  g_object_get(settings, "gtk-interface-color-scheme", &scheme, nullptr);
  if (scheme == GTK_INTERFACE_COLOR_SCHEME_DARK) {
    is_dark = true;
  } else if (scheme == GTK_INTERFACE_COLOR_SCHEME_LIGHT) {
    is_dark = false;
  }
#endif
  if (out_theme_is_dark) {
    *out_theme_is_dark = is_dark;
  }
  return name.empty() ? "Adwaita" : name;
}

Brightness QuerySystemBrightness() {
  GVariant* val = nullptr;
  if (ReadPortalAppearanceVariant("color-scheme", &val) && val) {
    if (g_variant_is_of_type(val, G_VARIANT_TYPE_UINT32)) {
      const guint32 scheme = g_variant_get_uint32(val);
      g_variant_unref(val);
      if (scheme == 1) {
        return Brightness::Dark;
      }
      if (scheme == 2) {
        return Brightness::Light;
      }
    } else {
      g_variant_unref(val);
    }
  }
  bool theme_dark = false;
  (void)CurrentGtkBaseThemeName(&theme_dark);
  return theme_dark ? Brightness::Dark : Brightness::Light;
}

Brightness ResolveEffectiveBrightness(GtkWidget* widget) {
  if (widget && GTK_IS_WINDOW(widget)) {
    const int stored = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(widget), "nativeapi-brightness"));
    if (stored == static_cast<int>(Brightness::Light)) {
      return Brightness::Light;
    }
    if (stored == static_cast<int>(Brightness::Dark)) {
      return Brightness::Dark;
    }
  }
  const Brightness app_override = detail::GetLinuxApplicationBrightnessOverride();
  if (app_override == Brightness::Light || app_override == Brightness::Dark) {
    return app_override;
  }
  return QuerySystemBrightness();
}

bool LookupCssColor(GtkStyleContext* ctx,
                    std::initializer_list<const char*> names,
                    Color& out_color) {
  if (!ctx) {
    return false;
  }
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  for (const char* name : names) {
    GdkRGBA rgba{};
    if (gtk_style_context_lookup_color(ctx, name, &rgba) != FALSE) {
      out_color = FromGdkRgba(rgba);
      G_GNUC_END_IGNORE_DEPRECATIONS
      return true;
    }
  }
  G_GNUC_END_IGNORE_DEPRECATIONS
  return false;
}

double RelativeLuminance(Color c) {
  return (0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) / 255.0;
}

bool IsWidgetAlive(GtkWidget* widget) {
  if (!widget || !GTK_IS_WINDOW(widget)) {
    return false;
  }
#if NATIVEAPI_GTK4
  return !gtk_widget_in_destruction(widget);
#else
  if (gtk_widget_in_destruction(widget)) {
    return false;
  }
  if (GdkWindow* gdk_win = gtk_widget_get_window(widget)) {
    return !gdk_window_is_destroyed(gdk_win);
  }
  return true;
#endif
}

bool QueryLinuxSnapshot(GtkWidget* window_widget,
                        WindowId window_id,
                        SystemColorsSnapshot& out_snapshot) {
  if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
    return false;
  }
  if (!gdk_display_get_default()) {
    return false;
  }

  const bool high_contrast = QueryHighContrast();
  const Brightness effective = ResolveEffectiveBrightness(window_widget);
  const bool want_dark = effective == Brightness::Dark;
  bool current_theme_is_dark = false;
  const std::string base_theme = CurrentGtkBaseThemeName(&current_theme_is_dark);

  const bool window_active = window_widget && GTK_IS_WINDOW(window_widget) &&
                             gtk_window_is_active(GTK_WINDOW(window_widget)) != FALSE;

  // Build an isolated scratch GtkWidget with a named theme provider when the
  // window requests a light/dark variant different from the display's current
  // theme, so we never mutate global GtkSettings for other windows.
  GtkWidget* scratch_widget = nullptr;
  GtkCssProvider* variant_provider = nullptr;
  GtkStyleContext* ctx = nullptr;
  bool per_window_resolved = false;

  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  const bool needs_variant = (want_dark != current_theme_is_dark) || !window_widget;
  if (needs_variant) {
    scratch_widget = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    g_object_ref_sink(scratch_widget);
    ctx = gtk_widget_get_style_context(scratch_widget);
    const char* variant = want_dark ? "dark" : nullptr;
#if NATIVEAPI_GTK4
    variant_provider = gtk_css_provider_new();
    gtk_css_provider_load_named(variant_provider, base_theme.c_str(), variant);
    if (ctx && variant_provider) {
      gtk_style_context_add_provider(ctx, GTK_STYLE_PROVIDER(variant_provider),
                                     GTK_STYLE_PROVIDER_PRIORITY_THEME + 1);
    }
#else
    variant_provider = gtk_css_provider_get_named(base_theme.c_str(), variant);
    if (variant_provider) {
      g_object_ref(variant_provider);
      if (ctx) {
        gtk_style_context_add_provider(ctx, GTK_STYLE_PROVIDER(variant_provider),
                                       GTK_STYLE_PROVIDER_PRIORITY_THEME + 1);
      }
    }
#endif
  } else {
    ctx = gtk_widget_get_style_context(window_widget);
    per_window_resolved = true;
  }

  // Verify whether the loaded named variant actually matches the requested
  // brightness (e.g. a theme without a "-dark" variant will still look light).
  if (needs_variant && ctx) {
    Color probe_bg{};
    if (LookupCssColor(ctx, {"window_bg_color", "theme_bg_color", "bg_color"}, probe_bg)) {
      const double lum = RelativeLuminance(probe_bg);
      per_window_resolved = want_dark ? (lum < 0.5) : (lum >= 0.5);
    }
  }

  const SystemColorSource base_source =
      high_contrast
          ? SystemColorSource::HighContrast
          : (per_window_resolved ? SystemColorSource::Native : SystemColorSource::SystemFallback);

  out_snapshot = SystemColorsSnapshot{};
  out_snapshot.valid = true;
  out_snapshot.window_id = window_id;
  out_snapshot.backend = SystemColorBackend::Native;
  out_snapshot.color_space = SystemColorSpace::SRGB;
  out_snapshot.effective_brightness = effective;
  out_snapshot.high_contrast = high_contrast;
  out_snapshot.window_active = window_active;
  out_snapshot.per_window_appearance_supported = per_window_resolved;

  Color c{};

  // Primary text (honors :backdrop / unfocused token when window is inactive).
  if (!window_active && window_widget &&
      LookupCssColor(ctx, {"theme_unfocused_fg_color", "window_fg_color", "theme_fg_color",
                           "fg_color"},
                     c)) {
    out_snapshot.primary_text = MakeEntry(c, base_source);
  } else if (LookupCssColor(ctx, {"window_fg_color", "theme_fg_color", "fg_color"}, c)) {
    out_snapshot.primary_text = MakeEntry(c, base_source);
  } else if (ctx) {
    GdkRGBA fg{};
#if NATIVEAPI_GTK4
    gtk_widget_get_color(scratch_widget ? scratch_widget : window_widget, &fg);
#else
    gtk_style_context_get_color(
        ctx, window_active ? GTK_STATE_FLAG_NORMAL : GTK_STATE_FLAG_BACKDROP, &fg);
#endif
    out_snapshot.primary_text = MakeEntry(FromGdkRgba(fg), base_source);
  }

  // Secondary text.
  if (LookupCssColor(ctx, {"dim_label_color", "secondary_fg_color", "theme_unfocused_fg_color"},
                     c)) {
    out_snapshot.secondary_text = MakeEntry(c, base_source);
  } else if (out_snapshot.primary_text.available) {
    // Standard GTK/Adwaita .dim-label applies 0.55 alpha to primary text.
    Color dimmed = out_snapshot.primary_text.color;
    dimmed.a = FloatChannelToByte((dimmed.a / 255.0) * 0.55);
    out_snapshot.secondary_text = MakeEntry(dimmed, SystemColorSource::Derived);
  }

  // Disabled text.
  if (LookupCssColor(ctx, {"insensitive_fg_color", "theme_insensitive_fg_color",
                           "theme_unfocused_insensitive_fg_color"},
                     c)) {
    out_snapshot.disabled_text = MakeEntry(c, base_source);
  } else if (out_snapshot.primary_text.available) {
    Color disabled = out_snapshot.primary_text.color;
    disabled.a = FloatChannelToByte((disabled.a / 255.0) * 0.45);
    out_snapshot.disabled_text = MakeEntry(disabled, SystemColorSource::Derived);
  }

  // Window background.
  if (!window_active && window_widget &&
      LookupCssColor(ctx, {"theme_unfocused_bg_color", "window_bg_color", "theme_bg_color",
                           "bg_color"},
                     c)) {
    out_snapshot.window_background = MakeEntry(c, base_source);
  } else if (LookupCssColor(ctx, {"window_bg_color", "theme_bg_color", "bg_color"}, c)) {
    out_snapshot.window_background = MakeEntry(c, base_source);
  }

  // Control background.
  if (LookupCssColor(ctx, {"view_bg_color", "card_bg_color", "theme_base_color", "content_view_bg",
                           "base_color"},
                     c)) {
    out_snapshot.control_background = MakeEntry(c, base_source);
  }

  // Separator.
  if (LookupCssColor(ctx, {"borders", "unfocused_borders", "border_color", "shade_color"}, c)) {
    out_snapshot.separator = MakeEntry(c, base_source);
  }

  // Accent: prefer XDG Desktop Portal accent-color, then GTK CSS accent tokens.
  if (QueryPortalAccentColor(c)) {
    out_snapshot.accent =
        MakeEntry(c, high_contrast ? SystemColorSource::HighContrast : SystemColorSource::Native);
  } else if (LookupCssColor(ctx, {"accent_bg_color", "accent_color", "theme_selected_bg_color"},
                            c)) {
    out_snapshot.accent = MakeEntry(c, base_source);
  }

  // Active / focused selection.
  if (LookupCssColor(ctx, {"theme_selected_bg_color", "accent_bg_color", "selected_bg_color"}, c)) {
    out_snapshot.selected_background = MakeEntry(c, base_source);
  }
  if (LookupCssColor(ctx, {"theme_selected_fg_color", "accent_fg_color", "selected_fg_color"}, c)) {
    out_snapshot.selected_text = MakeEntry(c, base_source);
  }

  // Unfocused / backdrop selection.
  if (LookupCssColor(ctx, {"theme_unfocused_selected_bg_color", "unfocused_selected_bg_color",
                           "backdrop_selected_bg_color"},
                     c)) {
    out_snapshot.unfocused_selected_background = MakeEntry(c, base_source);
  } else if (out_snapshot.selected_background.available) {
    Color muted = out_snapshot.selected_background.color;
    muted.a = FloatChannelToByte((muted.a / 255.0) * 0.45);
    out_snapshot.unfocused_selected_background = MakeEntry(muted, SystemColorSource::Derived);
  }

  if (LookupCssColor(ctx, {"theme_unfocused_selected_fg_color", "unfocused_selected_fg_color",
                           "backdrop_selected_fg_color"},
                     c)) {
    out_snapshot.unfocused_selected_text = MakeEntry(c, base_source);
  } else if (out_snapshot.primary_text.available) {
    out_snapshot.unfocused_selected_text =
        MakeEntry(out_snapshot.primary_text.color, SystemColorSource::Derived);
  }

  // Focus ring.
  if (LookupCssColor(ctx, {"focus_color", "accent_color", "accent_bg_color",
                           "theme_selected_bg_color"},
                     c)) {
    out_snapshot.focus_ring = MakeEntry(c, base_source);
  } else if (out_snapshot.accent.available) {
    out_snapshot.focus_ring = MakeEntry(out_snapshot.accent.color, SystemColorSource::Derived);
  }

  if (variant_provider && ctx) {
    gtk_style_context_remove_provider(ctx, GTK_STYLE_PROVIDER(variant_provider));
  }
  G_GNUC_END_IGNORE_DEPRECATIONS

  if (variant_provider) {
    g_object_unref(variant_provider);
  }
  if (scratch_widget) {
    g_object_unref(scratch_widget);
  }
  return true;
}

}  // namespace

struct SystemColors::Impl::Platform {
  struct WindowSignals {
    SystemColorsInternal::Impl* impl = nullptr;
    WindowId window_id = IdAllocator::kInvalidId;
    GtkWidget* widget = nullptr;
    gulong active_handler_id = 0;
    gulong destroy_handler_id = 0;
  };

  std::mutex signal_mutex;
  GDBusConnection* portal_bus = nullptr;
  guint portal_signal_id = 0;
  GtkSettings* gtk_settings = nullptr;
  gulong theme_name_handler_id = 0;
  gulong prefer_dark_handler_id = 0;
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 20, 0)
  gulong color_scheme_handler_id = 0;
#endif
  GSettings* a11y_settings = nullptr;
  gulong high_contrast_handler_id = 0;
  std::unordered_map<WindowId, std::unique_ptr<WindowSignals>> window_signals;

  static void OnPortalChanged(GDBusConnection*,
                              const gchar*,
                              const gchar*,
                              const gchar*,
                              const gchar*,
                              GVariant* parameters,
                              gpointer user_data) {
    auto* impl = static_cast<SystemColorsInternal::Impl*>(user_data);
    if (!impl || !parameters) {
      return;
    }
    const gchar* ns = nullptr;
    const gchar* key = nullptr;
    GVariant* value = nullptr;
    g_variant_get(parameters, "(&s&sv)", &ns, &key, &value);
    if (value) {
      g_variant_unref(value);
    }
    if (!ns || !key || std::strcmp(ns, "org.freedesktop.appearance") != 0) {
      return;
    }
    if (std::strcmp(key, "color-scheme") == 0) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::Theme);
    } else if (std::strcmp(key, "accent-color") == 0) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::AccentColor);
    } else if (std::strcmp(key, "contrast") == 0) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::HighContrast);
    }
  }

  static void OnGtkThemeChanged(GObject*, GParamSpec*, gpointer user_data) {
    if (auto* impl = static_cast<SystemColorsInternal::Impl*>(user_data)) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::Theme);
    }
  }

  static void OnHighContrastChanged(GSettings*, const gchar*, gpointer user_data) {
    if (auto* impl = static_cast<SystemColorsInternal::Impl*>(user_data)) {
      impl->NotifyPlatformSystemChanged(SystemColorChangeReason::HighContrast);
    }
  }

  static void OnWindowActiveChanged(GObject*, GParamSpec*, gpointer user_data) {
    auto* sig = static_cast<WindowSignals*>(user_data);
    if (sig && sig->impl) {
      sig->impl->NotifyPlatformWindowChanged(sig->window_id,
                                             SystemColorChangeReason::WindowActivation);
    }
  }

  static void OnWindowDestroyed(GtkWidget*, gpointer user_data) {
    auto* sig = static_cast<WindowSignals*>(user_data);
    if (!sig || !sig->impl) {
      return;
    }
    SystemColorsInternal::Impl* target_impl = sig->impl;
    const WindowId target_id = sig->window_id;
    target_impl->NotifyPlatformWindowDestroyed(target_id);
  }

  void DisconnectSystem() {
    if (portal_bus) {
      if (portal_signal_id != 0) {
        g_dbus_connection_signal_unsubscribe(portal_bus, portal_signal_id);
        portal_signal_id = 0;
      }
      g_object_unref(portal_bus);
      portal_bus = nullptr;
    }
    if (gtk_settings && G_IS_OBJECT(gtk_settings)) {
      if (theme_name_handler_id &&
          g_signal_handler_is_connected(gtk_settings, theme_name_handler_id)) {
        g_signal_handler_disconnect(gtk_settings, theme_name_handler_id);
      }
      if (prefer_dark_handler_id &&
          g_signal_handler_is_connected(gtk_settings, prefer_dark_handler_id)) {
        g_signal_handler_disconnect(gtk_settings, prefer_dark_handler_id);
      }
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 20, 0)
      if (color_scheme_handler_id &&
          g_signal_handler_is_connected(gtk_settings, color_scheme_handler_id)) {
        g_signal_handler_disconnect(gtk_settings, color_scheme_handler_id);
      }
      color_scheme_handler_id = 0;
#endif
    }
    gtk_settings = nullptr;
    theme_name_handler_id = 0;
    prefer_dark_handler_id = 0;

    if (a11y_settings) {
      if (high_contrast_handler_id &&
          g_signal_handler_is_connected(a11y_settings, high_contrast_handler_id)) {
        g_signal_handler_disconnect(a11y_settings, high_contrast_handler_id);
      }
      g_object_unref(a11y_settings);
      a11y_settings = nullptr;
    }
    high_contrast_handler_id = 0;
  }

  void DetachSignals(WindowSignals* sig) {
    if (!sig) {
      return;
    }
    if (sig->widget && G_IS_OBJECT(sig->widget)) {
      if (sig->active_handler_id &&
          g_signal_handler_is_connected(sig->widget, sig->active_handler_id)) {
        g_signal_handler_disconnect(sig->widget, sig->active_handler_id);
      }
      if (sig->destroy_handler_id &&
          g_signal_handler_is_connected(sig->widget, sig->destroy_handler_id)) {
        g_signal_handler_disconnect(sig->widget, sig->destroy_handler_id);
      }
      g_object_remove_weak_pointer(G_OBJECT(sig->widget), reinterpret_cast<gpointer*>(&sig->widget));
    }
    sig->widget = nullptr;
    sig->active_handler_id = 0;
    sig->destroy_handler_id = 0;
  }

  void RemoveWindowSignals(WindowId window_id) {
    std::unique_ptr<WindowSignals> removed;
    {
      std::lock_guard<std::mutex> lock(signal_mutex);
      auto it = window_signals.find(window_id);
      if (it != window_signals.end()) {
        removed = std::move(it->second);
        window_signals.erase(it);
      }
    }
    if (removed) {
      DetachSignals(removed.get());
    }
  }

  void RemoveAllWindowSignals() {
    std::unordered_map<WindowId, std::unique_ptr<WindowSignals>> copy;
    {
      std::lock_guard<std::mutex> lock(signal_mutex);
      copy.swap(window_signals);
    }
    for (auto& [id, sig] : copy) {
      (void)id;
      DetachSignals(sig.get());
    }
  }

  ~Platform() {
    DisconnectSystem();
    RemoveAllWindowSignals();
  }
};

SystemColors::Impl::Impl(SystemColors* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemColors::Impl::~Impl() {
  ShutdownAll();
}

bool SystemColors::Impl::IsNativeSupported() {
  return gdk_display_get_default() != nullptr || linux_gtk::InitCheck();
}

bool SystemColors::Impl::IsNativeBackendSupported(SystemColorBackend backend) {
  if (backend != SystemColorBackend::Auto && backend != SystemColorBackend::Native) {
    return false;
  }
  return IsNativeSupported();
}

bool SystemColors::Impl::IsNativePerWindowAppearanceSupported(SystemColorBackend backend) {
  return IsNativeBackendSupported(backend);
}

bool SystemColors::Impl::QueryNativeSystemSnapshot(SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!IsNativeBackendSupported(backend)) {
    return false;
  }
  return QueryLinuxSnapshot(nullptr, IdAllocator::kInvalidId, out_snapshot);
}

bool SystemColors::Impl::QueryNativeWindowSnapshot(const std::shared_ptr<Window>& window,
                                                   SystemColorBackend backend,
                                                   SystemColorsSnapshot& out_snapshot) {
  if (!window || !IsNativeBackendSupported(backend)) {
    return false;
  }
  GtkWidget* widget = static_cast<GtkWidget*>(window->GetNativeObject());
  if (!IsWidgetAlive(widget)) {
    return false;
  }
  return QueryLinuxSnapshot(widget, window->GetId(), out_snapshot);
}

void SystemColors::Impl::StartNativeSystemListening() {
  if (!platform) {
    return;
  }
  platform->DisconnectSystem();

  platform->portal_bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (platform->portal_bus) {
    platform->portal_signal_id = g_dbus_connection_signal_subscribe(
        platform->portal_bus, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Settings",
        "SettingChanged", "/org/freedesktop/portal/desktop", "org.freedesktop.appearance",
        G_DBUS_SIGNAL_FLAGS_NONE, &Platform::OnPortalChanged, this, nullptr);
  }

  if (GtkSettings* settings = gtk_settings_get_default()) {
    platform->gtk_settings = settings;
    platform->theme_name_handler_id = g_signal_connect(
        settings, "notify::gtk-theme-name", G_CALLBACK(&Platform::OnGtkThemeChanged), this);
    platform->prefer_dark_handler_id =
        g_signal_connect(settings, "notify::gtk-application-prefer-dark-theme",
                         G_CALLBACK(&Platform::OnGtkThemeChanged), this);
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 20, 0)
    platform->color_scheme_handler_id = g_signal_connect(
        settings, "notify::gtk-interface-color-scheme", G_CALLBACK(&Platform::OnGtkThemeChanged),
        this);
#endif
  }

  platform->a11y_settings = TryCreateGSettings(kA11yInterfaceSchema);
  if (platform->a11y_settings && GSettingsSchemaHasKey(platform->a11y_settings, "high-contrast")) {
    platform->high_contrast_handler_id =
        g_signal_connect(platform->a11y_settings, "changed::high-contrast",
                         G_CALLBACK(&Platform::OnHighContrastChanged), this);
  }
}

void SystemColors::Impl::StopNativeSystemListening() {
  if (platform) {
    platform->DisconnectSystem();
  }
}

void SystemColors::Impl::StartNativeWindowListening(WindowId window_id,
                                                    const std::shared_ptr<Window>& window) {
  if (!platform || !window) {
    return;
  }
  GtkWidget* widget = static_cast<GtkWidget*>(window->GetNativeObject());
  if (!IsWidgetAlive(widget)) {
    return;
  }
  platform->RemoveWindowSignals(window_id);

  auto sig = std::make_unique<Platform::WindowSignals>();
  sig->impl = this;
  sig->window_id = window_id;
  sig->widget = widget;
  g_object_add_weak_pointer(G_OBJECT(widget), reinterpret_cast<gpointer*>(&sig->widget));
  sig->active_handler_id = g_signal_connect(
      widget, "notify::is-active", G_CALLBACK(&Platform::OnWindowActiveChanged), sig.get());
  sig->destroy_handler_id =
      g_signal_connect(widget, "destroy", G_CALLBACK(&Platform::OnWindowDestroyed), sig.get());

  std::lock_guard<std::mutex> lock(platform->signal_mutex);
  platform->window_signals[window_id] = std::move(sig);
}

void SystemColors::Impl::StopNativeWindowListening(WindowId window_id) {
  if (platform) {
    platform->RemoveWindowSignals(window_id);
  }
}

void SystemColors::Impl::StopAllNativeWindowListening() {
  if (platform) {
    platform->RemoveAllWindowSignals();
  }
}

}  // namespace nativeapi
