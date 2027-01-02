#pragma once

#include <gtk/gtk.h>

#if defined(NATIVEAPI_LINUX_GTK4) && defined(NATIVEAPI_LINUX_GTK3)
#error "NATIVEAPI_LINUX_GTK4 and NATIVEAPI_LINUX_GTK3 cannot both be defined"
#endif

#if defined(NATIVEAPI_LINUX_GTK4) && (GTK_MAJOR_VERSION != 4)
#error "NATIVEAPI_LINUX_GTK4 is defined, but GTK headers are not GTK 4"
#endif

#if defined(NATIVEAPI_LINUX_GTK3) && (GTK_MAJOR_VERSION != 3)
#error "NATIVEAPI_LINUX_GTK3 is defined, but GTK headers are not GTK 3"
#endif

#if GTK_MAJOR_VERSION >= 4
#define NATIVEAPI_GTK4 1
#else
#define NATIVEAPI_GTK4 0
#endif

#if NATIVEAPI_GTK4
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../foundation/color.h"
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/wayland/gdkwayland.h>
#endif
#else
#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/gdkwayland.h>
#endif
#endif

namespace nativeapi {
class Menu;
}

namespace nativeapi::linux_gtk {

#if NATIVEAPI_GTK4
struct LibadwaitaRuntime {
  using AdwInitFn = void (*)(void);
  using AdwStyleManagerGetDefaultFn = void* (*)(void);
  using AdwStyleManagerSetColorSchemeFn = void (*)(void*, int);

  bool probed = false;
  bool available = false;
  AdwStyleManagerGetDefaultFn get_default = nullptr;
  AdwStyleManagerSetColorSchemeFn set_color_scheme = nullptr;
};

inline LibadwaitaRuntime& GetLibadwaitaRuntime() {
  static LibadwaitaRuntime runtime;
  return runtime;
}

inline bool TryInitLibadwaita() {
  LibadwaitaRuntime& rt = GetLibadwaitaRuntime();
  if (rt.available) {
    return true;
  }
  if (rt.probed || !gdk_display_get_default()) {
    return false;
  }
  rt.probed = true;
  void* handle = dlopen("libadwaita-1.so.0", RTLD_LAZY | RTLD_GLOBAL);
  if (!handle) {
    return false;
  }
  auto init_fn = reinterpret_cast<LibadwaitaRuntime::AdwInitFn>(dlsym(handle, "adw_init"));
  if (!init_fn) {
    return false;
  }
  init_fn();
  rt.get_default = reinterpret_cast<LibadwaitaRuntime::AdwStyleManagerGetDefaultFn>(
      dlsym(handle, "adw_style_manager_get_default"));
  rt.set_color_scheme = reinterpret_cast<LibadwaitaRuntime::AdwStyleManagerSetColorSchemeFn>(
      dlsym(handle, "adw_style_manager_set_color_scheme"));
  rt.available = true;
  return true;
}

inline bool HasLibadwaita() {
  return GetLibadwaitaRuntime().available;
}

inline bool SetLibadwaitaColorScheme(int adw_scheme) {
  LibadwaitaRuntime& rt = GetLibadwaitaRuntime();
  if (!rt.available || !rt.get_default || !rt.set_color_scheme) {
    return false;
  }
  if (void* manager = rt.get_default()) {
    rt.set_color_scheme(manager, adw_scheme);
    return true;
  }
  return false;
}

bool BindMenuBarToApplication(GtkApplication* gtk_app,
                              const std::shared_ptr<nativeapi::Menu>& menu,
                              std::vector<std::string>& registered_actions);
void UnbindMenuBarFromApplication(GtkApplication* gtk_app,
                                  std::vector<std::string>& registered_actions);

// GTK 4.14's GPU renderers (GskNglRenderer and GskVulkanRenderer) have an
// upstream bug where blurred GskOutsetShadowNode colors are composited without
// premultiplying RGB by alpha (`dst * (1 - a * mask) + rgb * mask` instead of
// `dst * (1 - a * mask) + (rgb * a) * mask`). Non-black semi-transparent
// blurred shadows therefore brighten and color-cast the region behind them,
// while blur == 0, pure-black shadows, and GL/Cairo renderers are unaffected.
//
// Probe each active GskRenderer GType once with a tiny offscreen blurred
// outset shadow over opaque black to decide whether CSS box-shadow RGB needs
// premultiplication.
struct BlurredOutsetShadowPremultiplyCache {
  std::unordered_map<GType, bool> by_renderer_type;
  std::optional<bool> last_known;
};

inline BlurredOutsetShadowPremultiplyCache& GetBlurredOutsetShadowPremultiplyCache() {
  static auto* cache = new BlurredOutsetShadowPremultiplyCache();
  return *cache;
}

inline GskRenderer* GetRealizedGskRenderer(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return nullptr;
  }
  GtkNative* native = gtk_widget_get_native(widget);
  if (!native) {
    return nullptr;
  }
  GskRenderer* renderer = gtk_native_get_renderer(native);
  if (!renderer || !gsk_renderer_is_realized(renderer)) {
    return nullptr;
  }
  return renderer;
}

inline bool ProbeBlurredOutsetShadowNeedsPremultiply(GskRenderer* renderer) {
  if (!renderer || !gsk_renderer_is_realized(renderer)) {
    return false;
  }
  auto& cache = GetBlurredOutsetShadowPremultiplyCache();
  const GType renderer_type = G_OBJECT_TYPE(renderer);
  if (auto it = cache.by_renderer_type.find(renderer_type);
      it != cache.by_renderer_type.end()) {
    cache.last_known = it->second;
    return it->second;
  }

  constexpr int kSize = 24;
  const graphene_rect_t bounds =
      GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(kSize), static_cast<float>(kSize));
  const GdkRGBA black = {0.0f, 0.0f, 0.0f, 1.0f};
  GskRenderNode* bg_node = gsk_color_node_new(&black, &bounds);

  GskRoundedRect outline;
  const graphene_rect_t box = GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(kSize), 8.0f);
  gsk_rounded_rect_init_from_rect(&outline, &box, 0.0f);
  // Unpremultiplied red at 10% alpha with blur=2px over opaque black:
  // correct compositing yields R <= 26, whereas unpremultiplied compositing
  // yields R ~= 255.
  const GdkRGBA shadow_color = {1.0f, 0.0f, 0.0f, 0.10f};
  GskRenderNode* shadow_node =
      gsk_outset_shadow_node_new(&outline, &shadow_color, 0.0f, 12.0f, 0.0f, 2.0f);

  GskRenderNode* children[2] = {bg_node, shadow_node};
  GskRenderNode* root = gsk_container_node_new(children, 2);
  gsk_render_node_unref(bg_node);
  gsk_render_node_unref(shadow_node);

  bool probed_ok = false;
  bool needs_premultiply = false;
  if (GdkTexture* texture = gsk_renderer_render_texture(renderer, root, &bounds)) {
    const int tex_w = gdk_texture_get_width(texture);
    const int tex_h = gdk_texture_get_height(texture);
    if (tex_w > 0 && tex_h > 0) {
      const size_t stride = static_cast<size_t>(tex_w) * 4;
      std::vector<guchar> pixels(stride * static_cast<size_t>(tex_h), 0);
      // gdk_texture_download() writes native-endian ARGB32 (Cairo format).
      gdk_texture_download(texture, pixels.data(), static_cast<gsize>(stride));
      const size_t sx = static_cast<size_t>(tex_w / 2);
      const size_t sy = static_cast<size_t>((tex_h * 2) / 3);
      const size_t offset = sy * stride + sx * 4;
      uint32_t pixel = 0;
      if (offset + sizeof(pixel) <= pixels.size()) {
        std::memcpy(&pixel, pixels.data() + offset, sizeof(pixel));
        const uint8_t red = static_cast<uint8_t>((pixel >> 16) & 0xFFu);
        needs_premultiply = (red > 100);
        probed_ok = true;
      }
    }
    g_object_unref(texture);
  }
  gsk_render_node_unref(root);

  if (!probed_ok) {
    return false;
  }
  cache.by_renderer_type[renderer_type] = needs_premultiply;
  cache.last_known = needs_premultiply;
  return needs_premultiply;
}

inline bool BlurredOutsetShadowColorIsAffected(nativeapi::Color color, double blur_radius) {
  return blur_radius > 0.0 && color.a > 0 && color.a < 255 &&
         (color.r != 0 || color.g != 0 || color.b != 0);
}

inline nativeapi::Color AdjustBlurredBoxShadowColor(GtkWidget* widget,
                                                    nativeapi::Color color,
                                                    double blur_radius,
                                                    bool* needs_realize_refresh = nullptr) {
  if (needs_realize_refresh) {
    *needs_realize_refresh = false;
  }
  if (!BlurredOutsetShadowColorIsAffected(color, blur_radius)) {
    return color;
  }
  bool should_premultiply = false;
  if (GskRenderer* renderer = GetRealizedGskRenderer(widget)) {
    should_premultiply = ProbeBlurredOutsetShadowNeedsPremultiply(renderer);
  } else {
    if (needs_realize_refresh) {
      *needs_realize_refresh = true;
    }
    const auto& cache = GetBlurredOutsetShadowPremultiplyCache();
    should_premultiply = cache.last_known.value_or(false);
  }
  if (!should_premultiply) {
    return color;
  }
  const auto premul = [a = static_cast<unsigned int>(color.a)](unsigned char c) -> unsigned char {
    return static_cast<unsigned char>((static_cast<unsigned int>(c) * a + 127u) / 255u);
  };
  return nativeapi::Color::FromRGBA(premul(color.r), premul(color.g), premul(color.b), color.a);
}
#endif

inline bool InitCheck() {
#if NATIVEAPI_GTK4
  return gtk_init_check() != FALSE;
#else
  return gtk_init_check(nullptr, nullptr) != FALSE;
#endif
}

inline void PumpMainContext() {
#if NATIVEAPI_GTK4
  GMainContext* ctx = g_main_context_default();
  while (g_main_context_pending(ctx)) {
    g_main_context_iteration(ctx, FALSE);
  }
#else
  while (gtk_events_pending()) {
    gtk_main_iteration();
  }
#endif
}

inline bool IsX11Display(GdkDisplay* display) {
  if (!display) {
    return false;
  }
  const GType x11_type = g_type_from_name("GdkX11Display");
  return x11_type != 0 && G_TYPE_CHECK_INSTANCE_TYPE(display, x11_type);
}

inline bool IsWaylandDisplay(GdkDisplay* display) {
  if (!display) {
    return false;
  }
#ifdef GDK_WINDOWING_WAYLAND
  return GDK_IS_WAYLAND_DISPLAY(display) != FALSE;
#else
  return false;
#endif
}

}  // namespace nativeapi::linux_gtk
