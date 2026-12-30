#include "../../screen_capture_backend.h"
#include "../../screen_capturer.h"

#include "gtk_compat_linux.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../view.h"
#include "../../window.h"
#include "image_linux.h"

#if NATIVEAPI_GTK4
#include <chrono>
#include <condition_variable>
#include <mutex>
#endif

namespace nativeapi::detail {

namespace {

std::shared_ptr<Image> CreateLinuxImageFromPremulBgra(const uint8_t* bgra,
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

  // Convert top-down premultiplied BGRA (gdk_texture_download / Cairo ARGB32 on LE)
  // to straight RGBA (GdkPixbuf).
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

}  // namespace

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
  bool MatchesNativeWindow(void* native_window) const override {
    if (!native_window) return false;
    GtkWidget* widget = holder_->Lock();
    if (!widget) return false;
    const bool match = (widget == static_cast<GtkWidget*>(native_window));
    g_object_unref(widget);
    return match;
  }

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
      frame.pixels.size() !=
          static_cast<size_t>(frame.width) * static_cast<size_t>(frame.height) * 4) {
    return nullptr;
  }
  return CreateLinuxImageFromPremulBgra(frame.pixels.data(), frame.width, frame.height,
                                        static_cast<size_t>(frame.width) * 4);
}

std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string&,
                                                     int,
                                                     int,
                                                     const ScreenRecordingOptions&,
                                                     std::string& error) {
  error = "Screen recording is not supported on this platform";
  return nullptr;
}

namespace {

bool Gtk4PointInTarget(GtkWidget* src, GtkWidget* target, double x, double y, Point& out) {
#if GTK_CHECK_VERSION(4, 10, 0)
  graphene_point_t in_pt = GRAPHENE_POINT_INIT(static_cast<float>(x), static_cast<float>(y));
  graphene_point_t res = GRAPHENE_POINT_INIT(0.0f, 0.0f);
  if (!gtk_widget_compute_point(src, target, &in_pt, &res)) {
    return false;
  }
  out = Point{static_cast<double>(res.x), static_cast<double>(res.y)};
  return true;
#else
  double dest_x = 0.0;
  double dest_y = 0.0;
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  const gboolean ok = gtk_widget_translate_coordinates(src, target, x, y, &dest_x, &dest_y);
  G_GNUC_END_IGNORE_DEPRECATIONS
  if (!ok) {
    return false;
  }
  out = Point{dest_x, dest_y};
  return true;
#endif
}

bool Gtk4RectBoundsInTarget(GtkWidget* src,
                            GtkWidget* target,
                            const Rectangle& local_rect,
                            Rectangle& out) {
  Point corners[4];
  if (!Gtk4PointInTarget(src, target, local_rect.x, local_rect.y, corners[0]) ||
      !Gtk4PointInTarget(src, target, local_rect.x + local_rect.width, local_rect.y, corners[1]) ||
      !Gtk4PointInTarget(src, target, local_rect.x, local_rect.y + local_rect.height, corners[2]) ||
      !Gtk4PointInTarget(src, target, local_rect.x + local_rect.width,
                         local_rect.y + local_rect.height, corners[3])) {
    return false;
  }
  double min_x = corners[0].x, max_x = corners[0].x;
  double min_y = corners[0].y, max_y = corners[0].y;
  for (int i = 1; i < 4; ++i) {
    min_x = std::min(min_x, corners[i].x);
    max_x = std::max(max_x, corners[i].x);
    min_y = std::min(min_y, corners[i].y);
    max_y = std::max(max_y, corners[i].y);
  }
  out = Rectangle{min_x, min_y, std::max(0.0, max_x - min_x), std::max(0.0, max_y - min_y)};
  return out.width > 0.0 && out.height > 0.0;
}

}  // namespace

bool CaptureViewBackendSupported(ViewBackend backend, ViewCaptureMethod method) {
  if (backend != ViewBackend::Native || !CaptureBackendSupported()) {
    return false;
  }
  return method == ViewCaptureMethod::Auto || method == ViewCaptureMethod::DirectSnapshot ||
         method == ViewCaptureMethod::WindowCrop;
}

bool IsViewMountedNow(const std::shared_ptr<View>& view) {
  if (!view) return false;
  auto* widget = static_cast<GtkWidget*>(view->GetNativeObject());
  if (!widget || !GTK_IS_WIDGET(widget)) return false;
  GtkRoot* root = gtk_widget_get_root(widget);
  return root && GTK_IS_WINDOW(root) && !gtk_widget_in_destruction(GTK_WIDGET(root));
}

void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)>,
    std::function<void(ViewCaptureResult)> finish) {
  auto fail = [&](ViewCaptureStatus status, const std::string& message) {
    ViewCaptureResult r;
    r.status = status;
    r.method = resolved_method;
    r.view_backend = ViewBackend::Native;
    r.error_message = message;
    finish(std::move(r));
  };

  if (cancel->load()) {
    fail(ViewCaptureStatus::Cancelled, "View capture was cancelled");
    return;
  }
  if (resolved_method == ViewCaptureMethod::WindowCrop && options.include_cursor) {
    fail(ViewCaptureStatus::Unsupported,
         "GTK 4 WindowCrop cannot include the hardware cursor");
    return;
  }

  auto* widget = static_cast<GtkWidget*>(view->GetNativeObject());
  GtkRoot* root = (widget && GTK_IS_WIDGET(widget)) ? gtk_widget_get_root(widget) : nullptr;
  GtkWidget* window_widget = (root && GTK_IS_WINDOW(root)) ? GTK_WIDGET(root) : nullptr;
  if (!widget || !window_widget || gtk_widget_in_destruction(window_widget)) {
    fail(was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted,
         was_mounted ? "Owning GTK window was destroyed before capture completed"
                     : "Target view is not mounted in a GTK window");
    return;
  }
  if (!gtk_widget_get_visible(window_widget) || !gtk_widget_is_visible(widget)) {
    fail(ViewCaptureStatus::Hidden, "Target view or owning GTK window is hidden");
    return;
  }
  if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(root));
      surface && GDK_IS_TOPLEVEL(surface)) {
    if (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) {
      fail(ViewCaptureStatus::Hidden, "Owning GTK window is minimized");
      return;
    }
  }
  for (auto cur = view; cur; cur = cur->GetParent()) {
    if (!cur->IsVisible()) {
      fail(ViewCaptureStatus::Hidden, "Target view or an ancestor view is hidden");
      return;
    }
  }

  const int w = gtk_widget_get_width(widget);
  const int h = gtk_widget_get_height(widget);
  Rectangle local_region{0, 0, 0, 0};
  std::string error;
  const ViewCaptureStatus region_status =
      ResolveViewLocalRegion(Size{static_cast<double>(w), static_cast<double>(h)}, options,
                             local_region, error);
  if (region_status != ViewCaptureStatus::Succeeded) {
    fail(region_status, error);
    return;
  }

  GtkWidget* content_root = gtk_window_get_child(GTK_WINDOW(window_widget));
  if (!content_root) content_root = window_widget;

  Rectangle effective{0, 0, 0, 0};
  if (!Gtk4RectBoundsInTarget(widget, content_root, local_region, effective)) {
    fail(ViewCaptureStatus::EmptyRegion, "Failed to resolve view bounds in GTK window content");
    return;
  }

  if (options.clip_to_ancestors) {
    for (GtkWidget* anc = gtk_widget_get_parent(widget); anc != nullptr;
         anc = gtk_widget_get_parent(anc)) {
      const bool clips = (anc == content_root) || GTK_IS_VIEWPORT(anc) ||
                         GTK_IS_SCROLLED_WINDOW(anc) ||
                         gtk_widget_get_overflow(anc) == GTK_OVERFLOW_HIDDEN;
      if (clips) {
        int width = gtk_widget_get_width(anc);
        int height = gtk_widget_get_height(anc);
        if (GTK_IS_FIXED(anc) && gtk_widget_get_overflow(anc) == GTK_OVERFLOW_HIDDEN) {
          // Match nativeapi_fixed_snapshot: overflow can inflate a GtkFixed
          // allocation beyond the application's requested clip rectangle.
          int req_w = -1, req_h = -1;
          gtk_widget_get_size_request(anc, &req_w, &req_h);
          if (req_w >= 0) width = std::min(width, req_w);
          if (req_h >= 0) height = std::min(height, req_h);
        }
        const Rectangle anc_local{0.0, 0.0, static_cast<double>(width),
                                  static_cast<double>(height)};
        Rectangle anc_rect{0, 0, 0, 0};
        if (!Gtk4RectBoundsInTarget(anc, content_root, anc_local, anc_rect) ||
            !IntersectLogicalRect(effective, anc_rect, effective)) {
          fail(ViewCaptureStatus::EmptyRegion,
               "Target view is completely clipped by an ancestor or scroll viewport");
          return;
        }
      }
      if (anc == content_root) {
        break;
      }
    }
  }

  const int scale_int = std::max(1, gtk_widget_get_scale_factor(widget));
  const double scale = static_cast<double>(scale_int);

  if (resolved_method == ViewCaptureMethod::WindowCrop) {
    std::shared_ptr<CaptureLease> lease;
    if (options.window_source) {
      lease = std::make_shared<CaptureLease>(options.window_source);
      if (!lease->target) {
        fail(ViewCaptureStatus::Failed, "Provided window_source is invalid or busy");
        return;
      }
      if (!lease->target->MatchesNativeWindow(window_widget)) {
        fail(ViewCaptureStatus::Failed,
             "Provided window_source does not match the target view's owning GTK window");
        return;
      }
    }
    const int win_w = gtk_widget_get_width(window_widget);
    const int win_h = gtk_widget_get_height(window_widget);
    if (win_w <= 0 || win_h <= 0) {
      fail(ViewCaptureStatus::EmptyRegion, "Owning GTK window has empty dimensions");
      return;
    }
    Rectangle win_bounds{0, 0, 0, 0};
    if (!Gtk4RectBoundsInTarget(content_root, window_widget, effective, win_bounds)) {
      fail(ViewCaptureStatus::EmptyRegion, "View bounds could not be mapped to GTK window");
      return;
    }
    const int tex_win_w = win_w * scale_int;
    const int tex_win_h = win_h * scale_int;
    Rectangle crop_px{0, 0, 0, 0};
    if (!LogicalRectToPixelRect(win_bounds, scale, tex_win_w, tex_win_h, crop_px)) {
      fail(ViewCaptureStatus::EmptyRegion, "View bounds rounded to an empty crop region");
      return;
    }

    GdkPaintable* paintable = gtk_widget_paintable_new(window_widget);
    if (!paintable) {
      fail(ViewCaptureStatus::Failed, "gtk_widget_paintable_new failed for window");
      return;
    }
    GtkSnapshot* snapshot = gtk_snapshot_new();
    gtk_snapshot_scale(snapshot, static_cast<float>(scale), static_cast<float>(scale));
    gdk_paintable_snapshot(paintable, snapshot, static_cast<double>(win_w),
                           static_cast<double>(win_h));
    GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
    g_object_unref(paintable);
    if (!node) {
      fail(ViewCaptureStatus::Failed, "GTK window has not produced a render node yet");
      return;
    }
    GskRenderer* renderer = gsk_cairo_renderer_new();
    GError* gerr = nullptr;
    if (!renderer ||
        !gsk_renderer_realize_for_display(renderer, gtk_widget_get_display(window_widget), &gerr)) {
      std::string msg = gerr && gerr->message ? gerr->message : "gsk_renderer realize failed";
      g_clear_error(&gerr);
      if (renderer) g_object_unref(renderer);
      gsk_render_node_unref(node);
      fail(ViewCaptureStatus::Failed, msg);
      return;
    }
    graphene_rect_t vp = GRAPHENE_RECT_INIT(
        static_cast<float>(crop_px.x), static_cast<float>(crop_px.y),
        static_cast<float>(crop_px.width), static_cast<float>(crop_px.height));
    GdkTexture* texture = gsk_renderer_render_texture(renderer, node, &vp);
    gsk_renderer_unrealize(renderer);
    g_object_unref(renderer);
    gsk_render_node_unref(node);
    if (!texture) {
      fail(ViewCaptureStatus::Failed, "gsk_renderer_render_texture failed for GTK WindowCrop");
      return;
    }
    const int tw = gdk_texture_get_width(texture);
    const int th = gdk_texture_get_height(texture);
    std::vector<uint8_t> pixels(static_cast<size_t>(tw) * static_cast<size_t>(th) * 4);
    gdk_texture_download(texture, pixels.data(), static_cast<gsize>(tw) * 4);
    g_object_unref(texture);

    auto image = CreateLinuxImageFromPremulBgra(pixels.data(), tw, th, static_cast<size_t>(tw) * 4);
    if (!image) {
      fail(ViewCaptureStatus::Failed, "Failed to create Image from GTK WindowCrop pixels");
      return;
    }
    ViewCaptureResult result;
    result.status = ViewCaptureStatus::Succeeded;
    result.method = ViewCaptureMethod::WindowCrop;
    result.view_backend = ViewBackend::Native;
    result.image = std::move(image);
    result.pixel_size = Size{static_cast<double>(tw), static_cast<double>(th)};
    result.scale_factor = scale;
    result.pixel_format = ViewCapturePixelFormat::Rgba8Straight;
    result.color_space = ViewCaptureColorSpace::Srgb;
    result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
    result.logical_bounds = effective;
    result.pixel_bounds = crop_px;
    result.preserves_transparency = true;
    finish(std::move(result));
    return;
  }

  // GTK 4 DirectSnapshot: render widget subtree directly with transform, clipping, and alpha.
  const int content_px_w =
      options.clip_to_ancestors ? gtk_widget_get_width(content_root) * scale_int : 0;
  const int content_px_h =
      options.clip_to_ancestors ? gtk_widget_get_height(content_root) * scale_int : 0;
  Rectangle pixel_rect{0, 0, 0, 0};
  if (!LogicalRectToPixelRect(effective, scale, content_px_w, content_px_h, pixel_rect)) {
    fail(ViewCaptureStatus::EmptyRegion, "Target view rounded to an empty pixel region");
    return;
  }
  const int px_w = static_cast<int>(pixel_rect.width);
  const int px_h = static_cast<int>(pixel_rect.height);

  double a = 1.0, b = 0.0, c = 0.0, d = 1.0, tx = 0.0, ty = 0.0;
  if (widget != content_root) {
    Point o{}, px{}, py{};
    if (!Gtk4PointInTarget(widget, content_root, 0.0, 0.0, o) ||
        !Gtk4PointInTarget(widget, content_root, static_cast<double>(w), 0.0, px) ||
        !Gtk4PointInTarget(widget, content_root, 0.0, static_cast<double>(h), py)) {
      fail(ViewCaptureStatus::Failed, "Failed to compute GTK widget transform to root");
      return;
    }
    a = (px.x - o.x) / static_cast<double>(w);
    b = (px.y - o.y) / static_cast<double>(w);
    c = (py.x - o.x) / static_cast<double>(h);
    d = (py.y - o.y) / static_cast<double>(h);
    tx = o.x;
    ty = o.y;
  }

  DecomposedAffine2D xform{};
  if (!DecomposeAffine2D(a, b, c, d, tx, ty, xform)) {
    fail(ViewCaptureStatus::EmptyRegion,
         "Target GTK widget has a degenerate or non-finite 2D transform");
    return;
  }

  GdkPaintable* paintable = gtk_widget_paintable_new(widget);
  if (!paintable) {
    fail(ViewCaptureStatus::Failed, "gtk_widget_paintable_new failed");
    return;
  }

  // Use only 2D GSK snapshot operations (translate/rotate/scale) and omit identity
  // transforms. gsk_transform_matrix creates a GSK_TRANSFORM_CATEGORY_ANY transform
  // even for an identity matrix, which gsk_cairo_renderer paints as solid hot pink.
  GtkSnapshot* snapshot = gtk_snapshot_new();
  if (pixel_rect.x != 0.0 || pixel_rect.y != 0.0) {
    graphene_point_t shift = GRAPHENE_POINT_INIT(static_cast<float>(-pixel_rect.x),
                                                 static_cast<float>(-pixel_rect.y));
    gtk_snapshot_translate(snapshot, &shift);
  }
  if (scale != 1.0) {
    gtk_snapshot_scale(snapshot, static_cast<float>(scale), static_cast<float>(scale));
  }
  if (xform.has_translate) {
    graphene_point_t offset =
        GRAPHENE_POINT_INIT(static_cast<float>(xform.tx), static_cast<float>(xform.ty));
    gtk_snapshot_translate(snapshot, &offset);
  }
  if (xform.has_pre_rotate) {
    gtk_snapshot_rotate(snapshot, static_cast<float>(xform.pre_rotate_deg));
  }
  if (xform.has_scale) {
    gtk_snapshot_scale(snapshot, static_cast<float>(xform.scale_x),
                       static_cast<float>(xform.scale_y));
  }
  if (xform.has_post_rotate) {
    gtk_snapshot_rotate(snapshot, static_cast<float>(xform.post_rotate_deg));
  }

  gdk_paintable_snapshot(paintable, snapshot, static_cast<double>(w), static_cast<double>(h));
  GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
  g_object_unref(paintable);

  std::vector<uint8_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4, 0);
  if (node) {
    GskRenderer* renderer = gsk_cairo_renderer_new();
    GError* gerr = nullptr;
    if (!renderer ||
        !gsk_renderer_realize_for_display(renderer, gtk_widget_get_display(widget), &gerr)) {
      std::string msg = gerr && gerr->message ? gerr->message : "gsk_renderer realize failed";
      g_clear_error(&gerr);
      if (renderer) g_object_unref(renderer);
      gsk_render_node_unref(node);
      fail(ViewCaptureStatus::Failed, msg);
      return;
    }
    graphene_rect_t vp = GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(px_w),
                                            static_cast<float>(px_h));
    GdkTexture* texture = gsk_renderer_render_texture(renderer, node, &vp);
    gsk_renderer_unrealize(renderer);
    g_object_unref(renderer);
    gsk_render_node_unref(node);
    if (!texture) {
      fail(ViewCaptureStatus::Failed, "gsk_renderer_render_texture failed");
      return;
    }
    const int tw = gdk_texture_get_width(texture);
    const int th = gdk_texture_get_height(texture);
    if (tw <= 0 || th <= 0) {
      g_object_unref(texture);
      fail(ViewCaptureStatus::Failed, "Rendered GTK texture has empty dimensions");
      return;
    }
    if (tw != px_w || th != px_h) {
      pixels.assign(static_cast<size_t>(tw) * static_cast<size_t>(th) * 4, 0);
    }
    gdk_texture_download(texture, pixels.data(), static_cast<gsize>(tw) * 4);
    g_object_unref(texture);
    auto image = CreateLinuxImageFromPremulBgra(pixels.data(), tw, th, static_cast<size_t>(tw) * 4);
    if (!image) {
      fail(ViewCaptureStatus::Failed, "Failed to create Image from GTK DirectSnapshot");
      return;
    }
    ViewCaptureResult result;
    result.status = ViewCaptureStatus::Succeeded;
    result.method = ViewCaptureMethod::DirectSnapshot;
    result.view_backend = ViewBackend::Native;
    result.image = std::move(image);
    result.pixel_size = Size{static_cast<double>(tw), static_cast<double>(th)};
    result.scale_factor = scale;
    result.pixel_format = ViewCapturePixelFormat::Rgba8Straight;
    result.color_space = ViewCaptureColorSpace::Srgb;
    result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
    result.logical_bounds = effective;
    result.pixel_bounds = pixel_rect;
    result.preserves_transparency = true;
    finish(std::move(result));
    return;
  }

  // An empty render node (for example, a completely transparent container with no visible content)
  // legitimately produces a transparent px_w x px_h image.
  auto image = CreateLinuxImageFromPremulBgra(pixels.data(), px_w, px_h,
                                              static_cast<size_t>(px_w) * 4);
  if (!image) {
    fail(ViewCaptureStatus::Failed, "Failed to create empty transparent Image");
    return;
  }
  ViewCaptureResult result;
  result.status = ViewCaptureStatus::Succeeded;
  result.method = ViewCaptureMethod::DirectSnapshot;
  result.view_backend = ViewBackend::Native;
  result.image = std::move(image);
  result.pixel_size = Size{static_cast<double>(px_w), static_cast<double>(px_h)};
  result.scale_factor = scale;
  result.pixel_format = ViewCapturePixelFormat::Rgba8Straight;
  result.color_space = ViewCaptureColorSpace::Srgb;
  result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
  result.logical_bounds = effective;
  result.pixel_bounds = pixel_rect;
  result.preserves_transparency = true;
  finish(std::move(result));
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

bool CaptureViewBackendSupported(ViewBackend backend, ViewCaptureMethod method) {
  if (backend != ViewBackend::Native) {
    return false;
  }
  if (!gdk_display_get_default()) {
    linux_gtk::InitCheck();
  }
  if (!gdk_display_get_default()) {
    return false;
  }
  return method == ViewCaptureMethod::Auto || method == ViewCaptureMethod::DirectSnapshot;
}

bool IsViewMountedNow(const std::shared_ptr<View>& view) {
  if (!view) return false;
  auto* widget = static_cast<GtkWidget*>(view->GetNativeObject());
  if (!widget || !GTK_IS_WIDGET(widget)) return false;
  GtkWidget* top = gtk_widget_get_toplevel(widget);
  return top && GTK_IS_WINDOW(top) && gtk_widget_is_toplevel(top);
}

void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)>,
    std::function<void(ViewCaptureResult)> finish) {
  auto fail = [&](ViewCaptureStatus status, const std::string& message) {
    ViewCaptureResult r;
    r.status = status;
    r.method = resolved_method;
    r.view_backend = ViewBackend::Native;
    r.error_message = message;
    finish(std::move(r));
  };

  if (cancel->load()) {
    fail(ViewCaptureStatus::Cancelled, "View capture was cancelled");
    return;
  }
  if (resolved_method != ViewCaptureMethod::DirectSnapshot) {
    fail(ViewCaptureStatus::Unsupported, "WindowCrop is not supported on Linux GTK 3");
    return;
  }

  auto* widget = static_cast<GtkWidget*>(view->GetNativeObject());
  GtkWidget* top = (widget && GTK_IS_WIDGET(widget)) ? gtk_widget_get_toplevel(widget) : nullptr;
  if (!widget || !top || !GTK_IS_WINDOW(top) || !gtk_widget_is_toplevel(top)) {
    fail(was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted,
         was_mounted ? "Owning GTK 3 window was destroyed before capture completed"
                     : "Target view is not mounted in a GTK 3 window");
    return;
  }
  if (!gtk_widget_get_visible(top) || !gtk_widget_is_visible(widget)) {
    fail(ViewCaptureStatus::Hidden, "Target view or owning GTK 3 window is hidden");
    return;
  }
  if (GdkWindow* gdk_win = gtk_widget_get_window(top)) {
    if (gdk_window_get_state(gdk_win) & GDK_WINDOW_STATE_ICONIFIED) {
      fail(ViewCaptureStatus::Hidden, "Owning GTK 3 window is minimized");
      return;
    }
  }
  for (auto cur = view; cur; cur = cur->GetParent()) {
    if (!cur->IsVisible()) {
      fail(ViewCaptureStatus::Hidden, "Target view or an ancestor view is hidden");
      return;
    }
  }

  GtkAllocation alloc{};
  gtk_widget_get_allocation(widget, &alloc);
  const bool unallocated =
      (alloc.x == -1 && alloc.y == -1 && alloc.width == 1 && alloc.height == 1);
  const Size view_size = unallocated
                             ? Size{0.0, 0.0}
                             : Size{static_cast<double>(alloc.width),
                                    static_cast<double>(alloc.height)};
  Rectangle local_region{0, 0, 0, 0};
  std::string error;
  const ViewCaptureStatus region_status =
      ResolveViewLocalRegion(view_size, options, local_region, error);
  if (region_status != ViewCaptureStatus::Succeeded) {
    fail(region_status, error);
    return;
  }

  GtkWidget* content_root = gtk_bin_get_child(GTK_BIN(top));
  if (!content_root) content_root = top;

  gint tx = 0;
  gint ty = 0;
  if (widget != content_root &&
      !gtk_widget_translate_coordinates(widget, content_root, 0, 0, &tx, &ty)) {
    fail(ViewCaptureStatus::NotMounted, "Failed to map GTK 3 view coordinates to window content");
    return;
  }
  Rectangle effective{static_cast<double>(tx) + local_region.x,
                      static_cast<double>(ty) + local_region.y,
                      local_region.width, local_region.height};

  if (options.clip_to_ancestors) {
    for (GtkWidget* anc = gtk_widget_get_parent(widget); anc != nullptr;
         anc = gtk_widget_get_parent(anc)) {
      const bool clips =
          (anc == content_root) || GTK_IS_VIEWPORT(anc) || GTK_IS_SCROLLED_WINDOW(anc);
      if (clips) {
        GtkAllocation anc_alloc{};
        gtk_widget_get_allocation(anc, &anc_alloc);
        gint ax = 0;
        gint ay = 0;
        if (anc == content_root ||
            gtk_widget_translate_coordinates(anc, content_root, 0, 0, &ax, &ay)) {
          const Rectangle anc_rect{static_cast<double>(ax), static_cast<double>(ay),
                                   static_cast<double>(anc_alloc.width),
                                   static_cast<double>(anc_alloc.height)};
          if (!IntersectLogicalRect(effective, anc_rect, effective)) {
            fail(ViewCaptureStatus::EmptyRegion,
                 "Target GTK 3 view is completely clipped by an ancestor or scroll viewport");
            return;
          }
        }
      }
      if (anc == content_root) {
        break;
      }
    }
  }

  const int scale_int = std::max(1, gtk_widget_get_scale_factor(widget));
  const double scale = static_cast<double>(scale_int);
  GtkAllocation content_alloc{};
  gtk_widget_get_allocation(content_root, &content_alloc);
  const int surf_w = options.clip_to_ancestors ? content_alloc.width * scale_int : 0;
  const int surf_h = options.clip_to_ancestors ? content_alloc.height * scale_int : 0;
  Rectangle pixel_rect{0, 0, 0, 0};
  if (!LogicalRectToPixelRect(effective, scale, surf_w, surf_h, pixel_rect)) {
    fail(ViewCaptureStatus::EmptyRegion, "Target GTK 3 view rounded to an empty pixel region");
    return;
  }

  const int px_w = static_cast<int>(pixel_rect.width);
  const int px_h = static_cast<int>(pixel_rect.height);
  cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px_w, px_h);
  if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    if (surface) cairo_surface_destroy(surface);
    fail(ViewCaptureStatus::Failed, "Failed to create Cairo ARGB32 surface for GTK 3 snapshot");
    return;
  }
  cairo_surface_set_device_scale(surface, scale, scale);
  cairo_t* cr = cairo_create(surface);
  cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
  cairo_translate(cr, static_cast<double>(tx) - pixel_rect.x / scale,
                  static_cast<double>(ty) - pixel_rect.y / scale);
  gtk_widget_draw(widget, cr);
  cairo_destroy(cr);
  cairo_surface_flush(surface);

  const uint8_t* data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);
  auto image = CreateLinuxImageFromPremulBgra(data, px_w, px_h, static_cast<size_t>(stride));
  cairo_surface_destroy(surface);
  if (!image) {
    fail(ViewCaptureStatus::Failed, "Failed to create Image from GTK 3 Cairo surface");
    return;
  }

  ViewCaptureResult result;
  result.status = ViewCaptureStatus::Succeeded;
  result.method = ViewCaptureMethod::DirectSnapshot;
  result.view_backend = ViewBackend::Native;
  result.image = std::move(image);
  result.pixel_size = Size{static_cast<double>(px_w), static_cast<double>(px_h)};
  result.scale_factor = scale;
  result.pixel_format = ViewCapturePixelFormat::Rgba8Straight;
  result.color_space = ViewCaptureColorSpace::Srgb;
  result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
  result.logical_bounds = effective;
  result.pixel_bounds = pixel_rect;
  result.preserves_transparency = true;
  finish(std::move(result));
}

#endif

}  // namespace nativeapi::detail

namespace nativeapi {
bool ScreenCapturer::HasPermission() { return false; }
bool ScreenCapturer::RequestPermission() { return false; }
bool ScreenCapturer::OpenPermissionSettings() { return false; }
}  // namespace nativeapi
