#include "../../system_typography_impl.h"

#include <gtk/gtk.h>
#include <pango/pango.h>

#include <algorithm>
#include <cmath>

namespace nativeapi {

namespace {

ControlSizingMetrics MakeScaledTier(ControlSize tier,
                                    bool is_native,
                                    double base_font,
                                    double base_height,
                                    double font_ratio,
                                    double height_ratio) {
  ControlSizingMetrics m{};
  m.control_size = tier;
  m.is_native_tier = is_native;
  m.font_size = std::round(base_font * font_ratio * 2.0) / 2.0;
  m.standard_height = std::round(base_height * height_ratio);
  m.min_height = std::max(16.0, std::round(m.standard_height * 0.85));
  return m;
}

}  // namespace

struct SystemTypography::Impl::Platform {
  GtkSettings* settings = nullptr;
  gulong font_signal_id = 0;
  gulong dpi_signal_id = 0;

  static void OnSettingChanged(GObject*, GParamSpec*, gpointer data) {
    if (auto* impl = static_cast<SystemTypography::Impl*>(data)) {
      impl->NotifyPlatformChanged();
    }
  }

  void Disconnect() {
    if (settings && G_IS_OBJECT(settings)) {
      if (font_signal_id != 0 && g_signal_handler_is_connected(settings, font_signal_id)) {
        g_signal_handler_disconnect(settings, font_signal_id);
      }
      if (dpi_signal_id != 0 && g_signal_handler_is_connected(settings, dpi_signal_id)) {
        g_signal_handler_disconnect(settings, dpi_signal_id);
      }
    }
    settings = nullptr;
    font_signal_id = 0;
    dpi_signal_id = 0;
  }

  ~Platform() { Disconnect(); }
};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemTypography::Impl::~Impl() {
  StopNativeListening();
}

bool SystemTypography::Impl::IsNativeSupported() {
  return true;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData& out_data) {
  std::string family = "Sans";
  double font_size = 13.0;
  int weight = 400;
  bool italic = false;
  double text_scale = 1.0;
  double display_scale = 1.0;

  if (GtkSettings* settings = gtk_settings_get_default()) {
    gchar* font_name = nullptr;
    gint xft_dpi = -1;
    g_object_get(settings, "gtk-font-name", &font_name, "gtk-xft-dpi", &xft_dpi, nullptr);
    if (font_name && *font_name) {
      if (PangoFontDescription* desc = pango_font_description_from_string(font_name)) {
        if (const char* fam = pango_font_description_get_family(desc)) {
          family = fam;
        }
        const gint raw_size = pango_font_description_get_size(desc);
        if (raw_size > 0) {
          const double pts = static_cast<double>(raw_size) / static_cast<double>(PANGO_SCALE);
          font_size = pango_font_description_get_size_is_absolute(desc) ? pts : pts * (96.0 / 72.0);
        }
        weight = std::clamp(static_cast<int>(pango_font_description_get_weight(desc)), 100, 900);
        const PangoStyle style = pango_font_description_get_style(desc);
        italic = (style == PANGO_STYLE_ITALIC || style == PANGO_STYLE_OBLIQUE);
        pango_font_description_free(desc);
      }
    }
    g_free(font_name);

    if (xft_dpi > 0) {
      text_scale = std::clamp(static_cast<double>(xft_dpi) / (96.0 * 1024.0), 0.5, 4.0);
    }
  }

  if (GdkDisplay* display = gdk_display_get_default()) {
#if defined(NATIVEAPI_LINUX_GTK4)
    GListModel* monitors = gdk_display_get_monitors(display);
    if (monitors && g_list_model_get_n_items(monitors) > 0) {
      auto* monitor = static_cast<GdkMonitor*>(g_list_model_get_item(monitors, 0));
      if (monitor) {
        const int sf = gdk_monitor_get_scale_factor(monitor);
        if (sf > 0) {
          display_scale = static_cast<double>(sf);
        }
        g_object_unref(monitor);
      }
    }
#else
    if (GdkMonitor* monitor = gdk_display_get_primary_monitor(display)) {
      const int sf = gdk_monitor_get_scale_factor(monitor);
      if (sf > 0) {
        display_scale = static_cast<double>(sf);
      }
    }
#endif
  }

  out_data.snapshot.valid = true;
  out_data.snapshot.body_font = SystemFontInfo{family, font_size, weight, italic};
  out_data.snapshot.label_font =
      SystemFontInfo{family, std::max(10.0, font_size - 2.0), weight, italic};
  out_data.snapshot.monospace_font = SystemFontInfo{"Monospace", font_size, 400, false};
  out_data.snapshot.text_scale_factor = text_scale;
  out_data.snapshot.display_scale_factor = display_scale;

  const double regular_height = std::max(30.0, std::round(font_size * 2.4));
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Regular)] =
      MakeScaledTier(ControlSize::Regular, true, font_size, regular_height, 1.0, 1.0);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Mini)] =
      MakeScaledTier(ControlSize::Mini, false, font_size, regular_height, 0.78, 0.68);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Small)] =
      MakeScaledTier(ControlSize::Small, false, font_size, regular_height, 0.88, 0.82);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::Large)] =
      MakeScaledTier(ControlSize::Large, false, font_size, regular_height, 1.15, 1.2);
  out_data.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)] =
      MakeScaledTier(ControlSize::ExtraLarge, false, font_size, regular_height, 1.3, 1.4);

  out_data.supported_control_sizes = {ControlSize::Regular};
  return true;
}

void SystemTypography::Impl::StartNativeListening() {
  if (!platform) {
    return;
  }
  platform->Disconnect();
  if (GtkSettings* settings = gtk_settings_get_default()) {
    platform->settings = settings;
    platform->font_signal_id = g_signal_connect(
        settings, "notify::gtk-font-name", G_CALLBACK(&Platform::OnSettingChanged), this);
    platform->dpi_signal_id = g_signal_connect(
        settings, "notify::gtk-xft-dpi", G_CALLBACK(&Platform::OnSettingChanged), this);
  }
}

void SystemTypography::Impl::StopNativeListening() {
  if (platform) {
    platform->Disconnect();
  }
}

}  // namespace nativeapi
