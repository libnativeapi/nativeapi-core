#pragma once

#include "gtk_compat_linux.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include "../../image.h"
#include "image_linux.h"

namespace nativeapi::detail {

// Converts top-down premultiplied BGRA (gdk_texture_download / Cairo ARGB32 on
// little-endian) into a straight-alpha RGBA Image via GdkPixbuf.
inline std::shared_ptr<Image> CreateLinuxImageFromPremulBgra(const uint8_t* bgra,
                                                             int width,
                                                             int height,
                                                             size_t src_stride) {
  if (!bgra || width <= 0 || height <= 0 || src_stride < static_cast<size_t>(width) * 4) {
    return nullptr;
  }
  GdkPixbuf* pixbuf = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, width, height);
  if (!pixbuf) {
    return nullptr;
  }
  guchar* dst_pixels = gdk_pixbuf_get_pixels(pixbuf);
  const int dst_stride = gdk_pixbuf_get_rowstride(pixbuf);

  for (int y = 0; y < height; ++y) {
    const uint8_t* src = bgra + static_cast<size_t>(y) * src_stride;
    guchar* dst = dst_pixels + static_cast<size_t>(y) * static_cast<size_t>(dst_stride);
    for (int x = 0; x < width; ++x) {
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
  return CreateImageFromGdkPixbuf(pixbuf, /*adopt_ref=*/true, "PNG");
}

// Captures a GtkWidget's rendered content into an independent Image without
// external window occlusion.
inline std::shared_ptr<Image> CaptureLinuxWidgetSnapshot(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  if (gtk_widget_in_destruction(widget)) {
    return nullptr;
  }
  const int w = gtk_widget_get_width(widget);
  const int h = gtk_widget_get_height(widget);
  if (w <= 0 || h <= 0) {
    return nullptr;
  }
  GdkDisplay* display = gtk_widget_get_display(widget);
  if (!display) {
    return nullptr;
  }
  const int scale_int = std::max(1, gtk_widget_get_scale_factor(widget));
  const int px_w = w * scale_int;
  const int px_h = h * scale_int;

  GdkPaintable* paintable = gtk_widget_paintable_new(widget);
  if (!paintable) {
    return nullptr;
  }
  GtkSnapshot* snapshot = gtk_snapshot_new();
  if (scale_int != 1) {
    gtk_snapshot_scale(snapshot, static_cast<float>(scale_int), static_cast<float>(scale_int));
  }
  gdk_paintable_snapshot(paintable, snapshot, static_cast<double>(w), static_cast<double>(h));
  GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
  g_object_unref(paintable);

  if (!node) {
    std::vector<uint8_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4, 0);
    return CreateLinuxImageFromPremulBgra(pixels.data(), px_w, px_h,
                                          static_cast<size_t>(px_w) * 4);
  }

  GskRenderer* renderer = gsk_cairo_renderer_new();
  GError* gerr = nullptr;
  if (!renderer || !gsk_renderer_realize_for_display(renderer, display, &gerr)) {
    g_clear_error(&gerr);
    if (renderer) g_object_unref(renderer);
    gsk_render_node_unref(node);
    return nullptr;
  }
  graphene_rect_t vp =
      GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(px_w), static_cast<float>(px_h));
  GdkTexture* texture = gsk_renderer_render_texture(renderer, node, &vp);
  gsk_renderer_unrealize(renderer);
  g_object_unref(renderer);
  gsk_render_node_unref(node);
  if (!texture) {
    return nullptr;
  }

  const int tw = gdk_texture_get_width(texture);
  const int th = gdk_texture_get_height(texture);
  if (tw <= 0 || th <= 0) {
    g_object_unref(texture);
    return nullptr;
  }
  std::vector<uint8_t> pixels(static_cast<size_t>(tw) * static_cast<size_t>(th) * 4, 0);
  gdk_texture_download(texture, pixels.data(), static_cast<gsize>(tw) * 4);
  g_object_unref(texture);
  return CreateLinuxImageFromPremulBgra(pixels.data(), tw, th, static_cast<size_t>(tw) * 4);
#else
  if (gtk_widget_in_destruction(widget)) {
    return nullptr;
  }
  GtkAllocation alloc{};
  gtk_widget_get_allocation(widget, &alloc);
  const bool unallocated =
      (alloc.x == -1 && alloc.y == -1 && alloc.width == 1 && alloc.height == 1);
  if (unallocated || alloc.width <= 0 || alloc.height <= 0) {
    return nullptr;
  }
  const int scale_int = std::max(1, gtk_widget_get_scale_factor(widget));
  const double scale = static_cast<double>(scale_int);
  const int px_w = alloc.width * scale_int;
  const int px_h = alloc.height * scale_int;

  cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px_w, px_h);
  if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    if (surface) cairo_surface_destroy(surface);
    return nullptr;
  }
  cairo_surface_set_device_scale(surface, scale, scale);
  cairo_t* cr = cairo_create(surface);
  cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  gtk_widget_draw(widget, cr);
  cairo_destroy(cr);
  cairo_surface_flush(surface);

  const uint8_t* data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  auto image = CreateLinuxImageFromPremulBgra(data, px_w, px_h, static_cast<size_t>(stride));
  cairo_surface_destroy(surface);
  return image;
#endif
}

}  // namespace nativeapi::detail
