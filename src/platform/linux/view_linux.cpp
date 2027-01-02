#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <pango/pangocairo.h>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "../../font_manager.h"
#include "../../foundation/font_runtime_state.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#if !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) && !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
#include "../../screen_capturer.h"
#endif
#include "../../pixel_rounding.h"
#include "../../window.h"
#include "view_internal_linux.h"

namespace nativeapi {

namespace detail {
void InvalidateViewTextMetricsCache();
}  // namespace detail

namespace {

using PendingCssSet = std::unordered_set<ViewInternal::Impl::Platform*>;
thread_local PendingCssSet* g_pending_css = nullptr;
thread_local bool g_flushing_css = false;

struct PendingCssQueue {
  PendingCssSet entries;
  PendingCssQueue() { g_pending_css = &entries; }
  ~PendingCssQueue() { g_pending_css = nullptr; }
};

PendingCssSet& EnsurePendingCssQueue() {
  thread_local PendingCssQueue queue;
  return queue.entries;
}

struct CssFlushGuard {
  CssFlushGuard() { g_flushing_css = true; }
  ~CssFlushGuard() { g_flushing_css = false; }
};

struct FontDescKey {
  std::string family;
  int size_pango = -1;
  int weight = 400;
  bool italic = false;

  bool operator==(const FontDescKey& other) const {
    return size_pango == other.size_pango && weight == other.weight && italic == other.italic &&
           family == other.family;
  }
};

struct FontDescKeyHash {
  size_t operator()(const FontDescKey& key) const {
    size_t h = std::hash<std::string>{}(key.family);
    h ^= std::hash<int>{}(key.size_pango) + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= std::hash<int>{}(key.weight) + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= std::hash<bool>{}(key.italic) + 0x9e3779b9u + (h << 6) + (h >> 2);
    return h;
  }
};

constexpr size_t kMaxFontDescCacheEntries = 128;

struct MeasureTextCache {
  uint64_t font_epoch = 0;
  GtkSettings* settings = nullptr;
  gulong font_notify_id = 0;
  bool settings_checked = false;
  bool base_font_dirty = true;
  PangoFontDescription* base_desc = nullptr;
  std::unordered_map<FontDescKey, PangoFontDescription*, FontDescKeyHash> font_cache;
  PangoFontMap* cached_families_map = nullptr;
  std::unordered_set<std::string> cached_family_names_lower;

  PangoFontMap* owned_fallback_map = nullptr;
  PangoContext* fallback_context = nullptr;
  PangoLayout* layout = nullptr;
  PangoContext* layout_context = nullptr;
  const PangoFontDescription* last_desc = nullptr;
  int last_width = -1;
  int last_height = -1;
  int last_spacing = 0;
  PangoEllipsizeMode last_ellipsize = PANGO_ELLIPSIZE_NONE;
  bool has_attrs = false;
  int last_tracking = 0;

  void SyncFontEpoch() {
    const uint64_t current = detail::GetFontCacheEpoch();
    if (font_epoch == current) {
      return;
    }
    font_epoch = current;
    base_font_dirty = true;
    ClearFontCache();
    cached_families_map = nullptr;
    cached_family_names_lower.clear();
    if (layout) {
      g_object_unref(layout);
      layout = nullptr;
      layout_context = nullptr;
      ResetLayoutTracking();
    }
    if (fallback_context) {
      g_object_unref(fallback_context);
      fallback_context = nullptr;
    }
    if (owned_fallback_map) {
      g_object_unref(owned_fallback_map);
      owned_fallback_map = nullptr;
    }
  }

  void ClearFontCache() {
    for (auto& entry : font_cache) {
      if (entry.second) {
        pango_font_description_free(entry.second);
      }
    }
    font_cache.clear();
    last_desc = nullptr;
  }

  void ResetLayoutTracking() {
    last_desc = nullptr;
    last_width = -1;
    last_height = -1;
    last_spacing = 0;
    last_ellipsize = PANGO_ELLIPSIZE_NONE;
    has_attrs = false;
    last_tracking = 0;
  }
};

void OnGtkFontNameChanged(GObject*, GParamSpec*, gpointer data) {
  auto* cache = static_cast<MeasureTextCache*>(data);
  cache->base_font_dirty = true;
  cache->cached_families_map = nullptr;
  cache->cached_family_names_lower.clear();
  detail::InvalidateViewTextMetricsCache();
}

std::string AsciiLower(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
  }
  return out;
}

void EnsureBaseFontDescription(MeasureTextCache& cache) {
  GtkSettings* current_settings = gtk_settings_get_default();
  if (!cache.settings_checked || current_settings != cache.settings) {
    if (cache.settings && cache.font_notify_id != 0 && G_IS_OBJECT(cache.settings) &&
        g_signal_handler_is_connected(cache.settings, cache.font_notify_id)) {
      g_signal_handler_disconnect(cache.settings, cache.font_notify_id);
    }
    cache.font_notify_id = 0;
    cache.settings = current_settings;
    cache.settings_checked = true;
    if (current_settings) {
      cache.font_notify_id = g_signal_connect(current_settings, "notify::gtk-font-name",
                                              G_CALLBACK(OnGtkFontNameChanged), &cache);
    }
    cache.base_font_dirty = true;
  }
  if (cache.base_font_dirty) {
    cache.ClearFontCache();
    if (cache.base_desc) {
      pango_font_description_free(cache.base_desc);
      cache.base_desc = nullptr;
    }
    if (cache.settings) {
      gchar* font_name = nullptr;
      g_object_get(cache.settings, "gtk-font-name", &font_name, nullptr);
      if (font_name && *font_name) {
        cache.base_desc = pango_font_description_from_string(font_name);
      }
      g_free(font_name);
    }
    if (!cache.base_desc) {
      cache.base_desc = pango_font_description_new();
      pango_font_description_set_family(cache.base_desc, "Sans");
      pango_font_description_set_absolute_size(cache.base_desc, 13 * PANGO_SCALE);
    }
    cache.base_font_dirty = false;
  }
}

bool FontMapHasFamilyCached(MeasureTextCache& cache,
                            PangoFontMap* font_map,
                            const std::string& family) {
  if (!font_map || family.empty()) {
    return false;
  }
  if (cache.cached_families_map != font_map) {
    cache.cached_family_names_lower.clear();
    PangoFontFamily** families = nullptr;
    int n_families = 0;
    pango_font_map_list_families(font_map, &families, &n_families);
    cache.cached_family_names_lower.reserve(static_cast<size_t>(std::max(0, n_families)));
    for (int i = 0; i < n_families; ++i) {
      const char* name = families[i] ? pango_font_family_get_name(families[i]) : nullptr;
      if (name && *name) {
        cache.cached_family_names_lower.insert(AsciiLower(name));
      }
    }
    g_free(families);
    cache.cached_families_map = font_map;
  }
  return cache.cached_family_names_lower.find(AsciiLower(family)) !=
         cache.cached_family_names_lower.end();
}

MeasureTextCache& GetMeasureTextCache() {
  // Intentionally immortal so GLib/Pango objects are never touched after
  // process-exit teardown, matching probe_label / probe_window.
  static auto* cache = new MeasureTextCache();
  return *cache;
}

}  // namespace

void View::Impl::BeginNativeUpdates() {
  EnsurePendingCssQueue();
}

void View::Impl::EndNativeUpdates(bool) {
  if (!g_pending_css || g_pending_css->empty() || g_flushing_css) {
    return;
  }
  CssFlushGuard guard;
  while (g_pending_css && !g_pending_css->empty()) {
    auto it = g_pending_css->begin();
    Platform* platform = *it;
    g_pending_css->erase(it);
    if (!platform) {
      continue;
    }
    platform->css_dirty = false;
    platform->css_needs_resize = false;
    platform->ApplyCssNow();
  }
}

bool View::Impl::RequestNativeUpdate() {
  return PostUpdate();
}

namespace {

GtkWidget* FindGtkToplevelWindow(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  GtkRoot* root = gtk_widget_get_root(widget);
  return (root && GTK_IS_WINDOW(root)) ? GTK_WIDGET(root) : nullptr;
#else
  GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
  return (toplevel && GTK_IS_WINDOW(toplevel)) ? toplevel : nullptr;
#endif
}

bool IsGtkToplevelMinimized(GtkWidget* toplevel) {
  if (!toplevel || !GTK_IS_WIDGET(toplevel)) {
    return false;
  }
#if NATIVEAPI_GTK4
  GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(toplevel));
  if (surface && GDK_IS_TOPLEVEL(surface)) {
    return (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) != 0;
  }
  return false;
#else
  GdkWindow* gdk_win = gtk_widget_get_window(toplevel);
  if (gdk_win) {
    return (gdk_window_get_state(gdk_win) & GDK_WINDOW_STATE_ICONIFIED) != 0;
  }
  return false;
#endif
}

void DisconnectGtkFrameFence(ViewInternal::Impl::Platform& p) {
  p.frame_fence_token = 0;
  p.frame_fence_requested = ViewFrameStage::None;
  if (p.frame_fence_clock) {
    if (G_IS_OBJECT(p.frame_fence_clock)) {
      DisconnectSignal(p.frame_fence_clock, p.frame_fence_after_paint_id);
      g_object_unref(p.frame_fence_clock);
    } else {
      p.frame_fence_after_paint_id = 0;
    }
    p.frame_fence_clock = nullptr;
  } else {
    p.frame_fence_after_paint_id = 0;
  }
#if NATIVEAPI_GTK4
  if (p.frame_fence_surface) {
    if (G_IS_OBJECT(p.frame_fence_surface)) {
      DisconnectSignal(p.frame_fence_surface, p.frame_fence_surface_state_id);
      g_object_unref(p.frame_fence_surface);
    } else {
      p.frame_fence_surface_state_id = 0;
    }
    p.frame_fence_surface = nullptr;
  } else {
    p.frame_fence_surface_state_id = 0;
  }
#endif
  if (p.frame_fence_toplevel) {
    if (GTK_IS_WIDGET(p.frame_fence_toplevel)) {
      DisconnectSignal(p.frame_fence_toplevel, p.frame_fence_map_id);
      DisconnectSignal(p.frame_fence_toplevel, p.frame_fence_hide_id);
      DisconnectSignal(p.frame_fence_toplevel, p.frame_fence_unmap_id);
      DisconnectSignal(p.frame_fence_toplevel, p.frame_fence_destroy_id);
#if !NATIVEAPI_GTK4
      DisconnectSignal(p.frame_fence_toplevel, p.frame_fence_window_state_id);
#endif
    } else {
      p.frame_fence_map_id = 0;
      p.frame_fence_hide_id = 0;
      p.frame_fence_unmap_id = 0;
      p.frame_fence_destroy_id = 0;
#if !NATIVEAPI_GTK4
      p.frame_fence_window_state_id = 0;
#endif
    }
    p.frame_fence_toplevel = nullptr;
  }
}

void OnGtkFrameFenceAfterPaint(GdkFrameClock* clock, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0) {
    return;
  }
  auto& p = *impl->platform;
  const uint64_t token = p.frame_fence_token;
  const ViewFrameStage requested = p.frame_fence_requested;
  if (p.frame_fence_toplevel && GTK_IS_WIDGET(p.frame_fence_toplevel)) {
    if (GdkDisplay* display = gtk_widget_get_display(p.frame_fence_toplevel)) {
      gdk_display_flush(display);
    }
  }
  ViewFrameStage reached = ViewFrameStage::Painted;
  if (clock) {
    if (GdkFrameTimings* timings = gdk_frame_clock_get_current_timings(clock)) {
      if (gdk_frame_timings_get_complete(timings) &&
          gdk_frame_timings_get_presentation_time(timings) > 0) {
        reached = ViewFrameStage::Presented;
      }
    }
  }
  ViewFrameNotificationStatus status = ViewFrameNotificationStatus::Completed;
  if (requested == ViewFrameStage::Capturable) {
    status = ViewFrameNotificationStatus::Unsupported;
  } else if (requested == ViewFrameStage::Presented && reached != ViewFrameStage::Presented) {
    status = ViewFrameNotificationStatus::Unavailable;
  }
  auto weak_root = impl->owner->weak_from_this();
  DisconnectGtkFrameFence(p);
  RunOnMainThread([weak_root, token, reached, status]() {
    if (auto root = weak_root.lock()) {
      ViewInternal::Of(*root).CompleteNativeFrameFence(token, reached, status);
    }
  });
}

void OnGtkFrameFenceHide(GtkWidget* toplevel, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0) {
    return;
  }
  const ViewFrameNotificationStatus reason = IsGtkToplevelMinimized(toplevel)
                                                 ? ViewFrameNotificationStatus::WindowMinimized
                                                 : ViewFrameNotificationStatus::WindowHidden;
  impl->AbortNativeFrameFence(reason);
}

void OnGtkFrameFenceDestroy(GtkWidget*, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0) {
    return;
  }
  impl->platform->frame_fence_toplevel = nullptr;
  impl->platform->frame_fence_map_id = 0;
  impl->platform->frame_fence_hide_id = 0;
  impl->platform->frame_fence_unmap_id = 0;
  impl->platform->frame_fence_destroy_id = 0;
#if !NATIVEAPI_GTK4
  impl->platform->frame_fence_window_state_id = 0;
#endif
  impl->AbortNativeFrameFence(ViewFrameNotificationStatus::WindowClosed);
}

#if NATIVEAPI_GTK4
void OnGtkFrameFenceSurfaceState(GObject* object, GParamSpec*, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0) {
    return;
  }
  GdkSurface* surface = GDK_SURFACE(object);
  if (surface && GDK_IS_TOPLEVEL(surface) &&
      (gdk_toplevel_get_state(GDK_TOPLEVEL(surface)) & GDK_TOPLEVEL_STATE_MINIMIZED) != 0) {
    impl->AbortNativeFrameFence(ViewFrameNotificationStatus::WindowMinimized);
  }
}
#else
gboolean OnGtkFrameFenceWindowState(GtkWidget*, GdkEventWindowState* event, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0 || !event) {
    return FALSE;
  }
  if ((event->new_window_state & GDK_WINDOW_STATE_ICONIFIED) != 0) {
    impl->AbortNativeFrameFence(ViewFrameNotificationStatus::WindowMinimized);
  }
  return FALSE;
}
#endif

bool AttachGtkFrameClockFence(ViewInternal::Impl* impl, GtkWidget* toplevel) {
  if (!impl || !impl->platform || !toplevel) {
    return false;
  }
  auto& p = *impl->platform;
#if NATIVEAPI_GTK4
  if (!p.frame_fence_surface) {
    if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(toplevel))) {
      p.frame_fence_surface = GDK_SURFACE(g_object_ref(surface));
      p.frame_fence_surface_state_id = g_signal_connect(
          surface, "notify::state", G_CALLBACK(OnGtkFrameFenceSurfaceState), impl);
    }
  }
#endif
  GdkFrameClock* clock = gtk_widget_get_frame_clock(toplevel);
  if (!clock && p.widget) {
    clock = gtk_widget_get_frame_clock(p.widget);
  }
  if (!clock) {
    return false;
  }
  if (p.frame_fence_clock) {
    return true;
  }
  p.frame_fence_clock = GDK_FRAME_CLOCK(g_object_ref(clock));
  p.frame_fence_after_paint_id = g_signal_connect_after(
      clock, "after-paint", G_CALLBACK(OnGtkFrameFenceAfterPaint), impl);
  if (p.widget) {
    gtk_widget_queue_draw(p.widget);
  }
  gdk_frame_clock_request_phase(clock, GDK_FRAME_CLOCK_PHASE_PAINT);
  return true;
}

void OnGtkFrameFenceMap(GtkWidget* toplevel, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || !impl->platform || impl->platform->frame_fence_token == 0) {
    return;
  }
  auto& p = *impl->platform;
  DisconnectSignal(toplevel, p.frame_fence_map_id);
  const uint64_t token = p.frame_fence_token;
  if (!AttachGtkFrameClockFence(impl, toplevel)) {
    auto weak_root = impl->owner->weak_from_this();
    DisconnectGtkFrameFence(p);
    RunOnMainThread([weak_root, token]() {
      if (auto root = weak_root.lock()) {
        ViewInternal::Of(*root).CompleteNativeFrameFence(
            token, ViewFrameStage::LayoutCommitted, ViewFrameNotificationStatus::Unavailable);
      }
    });
  }
}

}  // namespace

ViewFrameStage View::Impl::GetGuaranteedNativeFrameStage() const {
  return ViewFrameStage::Painted;
}

ViewFrameNotificationStatus View::Impl::QueryNativeFrameWindowState() const {
  GtkWidget* widget = platform ? platform->widget : nullptr;
  GtkWidget* toplevel = FindGtkToplevelWindow(widget);
  if (!toplevel) {
    return ViewFrameNotificationStatus::WindowClosed;
  }
  if (IsGtkToplevelMinimized(toplevel)) {
    return ViewFrameNotificationStatus::WindowMinimized;
  }
  if (!gtk_widget_get_visible(toplevel)) {
    return ViewFrameNotificationStatus::WindowHidden;
  }
  return ViewFrameNotificationStatus::Completed;
}

void View::Impl::CancelNativeFrameFence() {
  if (platform) {
    DisconnectGtkFrameFence(*platform);
  }
}

void View::Impl::BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage requested_stage) {
  CancelNativeFrameFence();
  EndNativeUpdates(true);
  const ViewFrameNotificationStatus initial = QueryNativeFrameWindowState();
  if (initial != ViewFrameNotificationStatus::Completed) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None, initial);
    return;
  }
  if (requested_stage == ViewFrameStage::LayoutCommitted) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                             ViewFrameNotificationStatus::Completed);
    return;
  }

  GtkWidget* widget = platform->widget;
  GtkWidget* toplevel = FindGtkToplevelWindow(widget);
  if (!toplevel) {
    CompleteNativeFrameFence(fence_token, ViewFrameStage::None,
                             ViewFrameNotificationStatus::WindowClosed);
    return;
  }

  platform->frame_fence_token = fence_token;
  platform->frame_fence_requested = requested_stage;
  platform->frame_fence_toplevel = toplevel;

  platform->frame_fence_hide_id =
      g_signal_connect(toplevel, "hide", G_CALLBACK(OnGtkFrameFenceHide), this);
  platform->frame_fence_unmap_id =
      g_signal_connect(toplevel, "unmap", G_CALLBACK(OnGtkFrameFenceHide), this);
  platform->frame_fence_destroy_id =
      g_signal_connect(toplevel, "destroy", G_CALLBACK(OnGtkFrameFenceDestroy), this);
#if !NATIVEAPI_GTK4
  platform->frame_fence_window_state_id = g_signal_connect(
      toplevel, "window-state-event", G_CALLBACK(OnGtkFrameFenceWindowState), this);
#endif

  if (gtk_widget_get_mapped(toplevel) && AttachGtkFrameClockFence(this, toplevel)) {
    return;
  }
  if (!gtk_widget_get_mapped(toplevel)) {
    platform->frame_fence_map_id =
        g_signal_connect(toplevel, "map", G_CALLBACK(OnGtkFrameFenceMap), this);
    return;
  }

  DisconnectGtkFrameFence(*platform);
  CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                           ViewFrameNotificationStatus::Unavailable);
}

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  const TextMetrics metrics = MeasureNativeTextMetrics(text, options);
  if (metrics.valid) {
    return metrics.measured_size;
  }
  return MeasureTextFallback(text, options);
}

TextMetrics View::Impl::MeasureNativeTextMetrics(const std::string& text,
                                                 const TextMeasureOptions& options) {
  TextMetrics metrics{};
  metrics.backend = ViewBackend::Native;
  if (text.empty()) {
    metrics.valid = true;
    metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
    FinalizeTextMetrics(metrics, EdgeInsets{0.0, 0.0, 0.0, 0.0});
    return metrics;
  }

  MeasureTextCache& cache = GetMeasureTextCache();
  cache.SyncFontEpoch();
  PangoContext* context = nullptr;
#if NATIVEAPI_GTK4
  if (gtk_is_initialized()) {
    // GTK 4.16+ GtkLabel disables glyph position rounding (subpixel metrics),
    // which a bare pango_cairo_font_map context does not match. Borrowing a
    // cached GtkLabel's PangoContext measures with identical font options.
    static GtkWidget* probe_label = nullptr;
    if (!probe_label) {
      probe_label = gtk_label_new(nullptr);
      g_object_ref_sink(probe_label);
    }
    context = gtk_widget_get_pango_context(probe_label);
  }
#endif
  if (!context) {
    if (!cache.fallback_context) {
      cache.owned_fallback_map = pango_cairo_font_map_new();
      PangoFontMap* font_map =
          cache.owned_fallback_map ? cache.owned_fallback_map : pango_cairo_font_map_get_default();
      cache.fallback_context = font_map ? pango_font_map_create_context(font_map) : nullptr;
    }
    context = cache.fallback_context;
  }
  if (!context) {
    return metrics;
  }
  if (!cache.layout || cache.layout_context != context) {
    if (cache.layout) {
      g_object_unref(cache.layout);
      cache.layout = nullptr;
    }
    cache.layout = pango_layout_new(context);
    cache.layout_context = cache.layout ? context : nullptr;
    cache.ResetLayoutTracking();
    if (cache.layout) {
      pango_layout_set_wrap(cache.layout, PANGO_WRAP_WORD_CHAR);
    }
  }
  PangoLayout* layout = cache.layout;
  if (!layout) {
    return metrics;
  }

  EnsureBaseFontDescription(cache);

  PangoFontMap* font_map = pango_context_get_font_map(context);
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
  }
  std::string resolved_family = NormalizeLinuxFontFamily(options.font_family);
  if (!linux_font::IsLinuxGenericFamily(options.font_family) && !resolved_family.empty() &&
      font_map && !FontMapHasFamilyCached(cache, font_map, resolved_family)) {
    // Missing explicit family falls back to the GTK theme default font,
    // matching MeasureNativeFontMetrics() and FontManager::ResolveFont().
    resolved_family.clear();
  }

  FontDescKey key;
  key.family = std::move(resolved_family);
  key.size_pango =
      options.font_size > 0.0 ? static_cast<int>(std::lround(options.font_size * PANGO_SCALE)) : -1;
  key.weight = options.font_weight;
  key.italic = options.italic;

  PangoFontDescription* desc = nullptr;
  auto it = cache.font_cache.find(key);
  if (it != cache.font_cache.end()) {
    desc = it->second;
  } else {
    if (cache.font_cache.size() >= kMaxFontDescCacheEntries) {
      cache.ClearFontCache();
    }
    desc = pango_font_description_copy(cache.base_desc);
    if (!key.family.empty()) {
      pango_font_description_set_family(desc, key.family.c_str());
    }
    if (key.size_pango >= 0) {
      // NativeAPI font_size is in logical pixels (DIPs), matching CSS `px` and
      // SwiftUI logical points; Pango `set_size` would inflate by 96/72 (1.333x).
      pango_font_description_set_absolute_size(desc, static_cast<gint>(key.size_pango));
    }
    pango_font_description_set_weight(desc, static_cast<PangoWeight>(key.weight));
    pango_font_description_set_style(desc, key.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
    cache.font_cache.emplace(std::move(key), desc);
  }
  if (desc != cache.last_desc) {
    pango_layout_set_font_description(layout, desc);
    cache.last_desc = desc;
  }

  const TextTruncationMode mode = NormalizeTextTruncationMode(options.truncation_mode);
  const bool has_nl = TextContainsNewline(text);
  const int width_pango =
      options.max_width > 0.0 ? static_cast<int>(std::lround(options.max_width * PANGO_SCALE)) : -1;
  const int spacing_pango =
      options.line_spacing != 0.0
          ? static_cast<int>(std::lround(options.line_spacing * PANGO_SCALE))
          : 0;
  if (spacing_pango != cache.last_spacing) {
    pango_layout_set_spacing(layout, spacing_pango);
    cache.last_spacing = spacing_pango;
  }
  if (options.tracking != 0.0) {
    const int tracking_pango = static_cast<int>(std::lround(options.tracking * PANGO_SCALE));
    if (!cache.has_attrs || tracking_pango != cache.last_tracking) {
      PangoAttrList* attrs = pango_attr_list_new();
      pango_attr_list_insert(attrs, pango_attr_letter_spacing_new(tracking_pango));
      pango_layout_set_attributes(layout, attrs);
      pango_attr_list_unref(attrs);
      cache.has_attrs = true;
      cache.last_tracking = tracking_pango;
    }
  } else if (cache.has_attrs) {
    pango_layout_set_attributes(layout, nullptr);
    cache.has_attrs = false;
    cache.last_tracking = 0;
  }

  const bool manual_truncate =
      options.line_limit > 0 && (has_nl || (options.max_width > 0.0 && mode == TextTruncationMode::None));
  bool manually_truncated = false;
  std::string measured_text = text;
  if (manual_truncate) {
    auto measure_single = [&](const std::string& candidate) -> double {
      if (candidate.empty()) return 0.0;
      if (cache.last_width != -1) {
        pango_layout_set_width(layout, -1);
        cache.last_width = -1;
      }
      if (cache.last_height != -1) {
        pango_layout_set_height(layout, -1);
        cache.last_height = -1;
      }
      if (cache.last_ellipsize != PANGO_ELLIPSIZE_NONE) {
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_NONE);
        cache.last_ellipsize = PANGO_ELLIPSIZE_NONE;
      }
      pango_layout_set_text(layout, candidate.c_str(), static_cast<int>(candidate.size()));
      PangoRectangle logical = {};
      pango_layout_get_extents(layout, nullptr, &logical);
      return std::max(0.0, static_cast<double>(logical.width) / PANGO_SCALE);
    };
    const auto truncated =
        TruncateMultilineUtf8(text, options.max_width, options.line_limit, mode, measure_single);
    measured_text = truncated.text;
    manually_truncated = truncated.truncated;
  }

  if (width_pango != cache.last_width) {
    pango_layout_set_width(layout, width_pango);
    cache.last_width = width_pango;
  }
  const PangoEllipsizeMode ellipsize_mode =
      (!manual_truncate && options.line_limit > 0 && options.max_width > 0.0)
          ? ToPangoEllipsizeMode(mode)
          : PANGO_ELLIPSIZE_NONE;
  if (ellipsize_mode != cache.last_ellipsize) {
    pango_layout_set_ellipsize(layout, ellipsize_mode);
    cache.last_ellipsize = ellipsize_mode;
  }
  const int height_pango =
      (!manual_truncate && options.line_limit > 0) ? -options.line_limit : -1;
  if (height_pango != cache.last_height) {
    pango_layout_set_height(layout, height_pango);
    cache.last_height = height_pango;
  }

  pango_layout_set_text(layout, measured_text.c_str(), static_cast<int>(measured_text.size()));

  const int total_lines = pango_layout_get_line_count(layout);
  const int max_lines =
      options.line_limit > 0 ? std::min(total_lines, options.line_limit) : total_lines;
  const bool truncated = manually_truncated || (options.line_limit > 0 && total_lines > options.line_limit) ||
                         (pango_layout_is_ellipsized(layout) != FALSE);

  PangoLayoutIter* iter = pango_layout_get_iter(layout);
  int logical_min_x = 0;
  int logical_max_right = 0;
  int logical_first_y = 0;
  int logical_max_bottom = 0;
  int first_baseline_units = 0;
  int last_baseline_units = 0;
  bool has_ink = false;
  int ink_min_x = 0;
  int ink_min_y = 0;
  int ink_max_x = 0;
  int ink_max_y = 0;
  int count = 0;

  if (iter && max_lines > 0) {
    do {
      PangoRectangle line_ink = {};
      PangoRectangle line_logical = {};
      pango_layout_iter_get_line_extents(iter, &line_ink, &line_logical);
      const int baseline_units = pango_layout_iter_get_baseline(iter);
      if (count == 0) {
        logical_min_x = line_logical.x;
        logical_max_right = line_logical.x + line_logical.width;
        logical_first_y = line_logical.y;
        logical_max_bottom = line_logical.y + line_logical.height;
        first_baseline_units = baseline_units;
      } else {
        logical_min_x = std::min(logical_min_x, line_logical.x);
        logical_max_right = std::max(logical_max_right, line_logical.x + line_logical.width);
        logical_max_bottom = std::max(logical_max_bottom, line_logical.y + line_logical.height);
      }
      last_baseline_units = baseline_units;
      if (line_ink.width > 0 && line_ink.height > 0) {
        if (!has_ink) {
          ink_min_x = line_ink.x;
          ink_min_y = line_ink.y;
          ink_max_x = line_ink.x + line_ink.width;
          ink_max_y = line_ink.y + line_ink.height;
          has_ink = true;
        } else {
          ink_min_x = std::min(ink_min_x, line_ink.x);
          ink_min_y = std::min(ink_min_y, line_ink.y);
          ink_max_x = std::max(ink_max_x, line_ink.x + line_ink.width);
          ink_max_y = std::max(ink_max_y, line_ink.y + line_ink.height);
        }
      }
      ++count;
    } while (count < max_lines && pango_layout_iter_next_line(iter));
  }
  if (iter) {
    pango_layout_iter_free(iter);
  }

  const double scale = static_cast<double>(PANGO_SCALE);
  const double layout_w = std::max(0.0, static_cast<double>(logical_max_right - logical_min_x) / scale);
  const double layout_h = std::max(0.0, static_cast<double>(logical_max_bottom - logical_first_y) / scale);

  double measured_w = layout_w;
  double measured_h = layout_h;
  if (measured_w > 0.0) {
    measured_w = std::ceil(measured_w) + 3.0;
    if (options.max_width > 0.0 && measured_w > options.max_width) {
      measured_w = options.max_width;
    }
  }
  if (measured_h > 0.0) {
    measured_h = std::ceil(measured_h);
  }

  metrics.valid = true;
  metrics.ink_source = TextInkMetricsSource::NativeGlyphBounds;
  metrics.has_ink = has_ink;
  metrics.is_truncated = truncated;
  metrics.line_count = count;
  metrics.first_baseline =
      count > 0 ? std::max(0.0, static_cast<double>(first_baseline_units - logical_first_y) / scale)
                : 0.0;
  metrics.last_baseline =
      count > 0 ? std::max(0.0, static_cast<double>(last_baseline_units - logical_first_y) / scale)
                : 0.0;
  metrics.layout_bounds = Rectangle{0.0, 0.0, layout_w, layout_h};
  if (has_ink) {
    metrics.ink_bounds = Rectangle{
        static_cast<double>(ink_min_x - logical_min_x) / scale,
        static_cast<double>(ink_min_y - logical_first_y) / scale,
        static_cast<double>(ink_max_x - ink_min_x) / scale,
        static_cast<double>(ink_max_y - ink_min_y) / scale,
    };
  }
  metrics.measured_size = Size{measured_w, measured_h};
  const EdgeInsets pango_cushion{0.0, layout_w > 0.0 ? 3.0 : 0.0, 0.0, 0.0};
  FinalizeTextMetrics(metrics, pango_cushion);
  return metrics;
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions& options) {
  FontMetrics metrics{};
  MeasureTextCache& cache = GetMeasureTextCache();
  cache.SyncFontEpoch();
  PangoContext* context = nullptr;
#if NATIVEAPI_GTK4
  if (gtk_is_initialized()) {
    static GtkWidget* probe_label = nullptr;
    if (!probe_label) {
      probe_label = gtk_label_new(nullptr);
      g_object_ref_sink(probe_label);
    }
    context = gtk_widget_get_pango_context(probe_label);
  }
#endif
  if (!context) {
    if (!cache.fallback_context) {
      cache.owned_fallback_map = pango_cairo_font_map_new();
      PangoFontMap* default_map =
          cache.owned_fallback_map ? cache.owned_fallback_map : pango_cairo_font_map_get_default();
      cache.fallback_context = default_map ? pango_font_map_create_context(default_map) : nullptr;
    }
    context = cache.fallback_context;
  }
  if (!context) {
    return metrics;
  }

  PangoFontMap* font_map = pango_context_get_font_map(context);
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
  }
  if (!font_map) {
    return metrics;
  }

  EnsureBaseFontDescription(cache);

  const bool is_generic = linux_font::IsLinuxGenericFamily(options.font_family);

  bool is_fallback = false;
  const std::string normalized_family = NormalizeLinuxFontFamily(options.font_family);
  if (!is_generic && !normalized_family.empty()) {
    is_fallback = !FontMapHasFamilyCached(cache, font_map, normalized_family);
  }

  PangoFontDescription* desc = pango_font_description_copy(cache.base_desc);
  if (!is_fallback && !normalized_family.empty()) {
    pango_font_description_set_family(desc, normalized_family.c_str());
  }
  if (options.font_size > 0.0) {
    pango_font_description_set_absolute_size(
        desc, static_cast<gint>(std::lround(options.font_size * PANGO_SCALE)));
  }
  pango_font_description_set_weight(desc, static_cast<PangoWeight>(options.font_weight));
  pango_font_description_set_style(
      desc, options.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);

  PangoFont* font = pango_font_map_load_font(font_map, context, desc);
  if (!font) {
    pango_font_description_free(desc);
    return metrics;
  }

  PangoFontMetrics* pango_metrics =
      pango_font_get_metrics(font, pango_context_get_language(context));
  if (!pango_metrics) {
    g_object_unref(font);
    pango_font_description_free(desc);
    return metrics;
  }

  metrics.valid = true;
  metrics.is_fallback = is_fallback;
  metrics.font_size =
      options.font_size > 0.0
          ? options.font_size
          : std::max(0.0, static_cast<double>(pango_font_description_get_size(desc)) /
                              static_cast<double>(PANGO_SCALE));
  metrics.ascent = std::max(
      0.0, static_cast<double>(pango_font_metrics_get_ascent(pango_metrics)) / PANGO_SCALE);
  metrics.descent = std::max(
      0.0, static_cast<double>(pango_font_metrics_get_descent(pango_metrics)) / PANGO_SCALE);
#if PANGO_VERSION_CHECK(1, 44, 0)
  const double total_height = std::max(
      0.0, static_cast<double>(pango_font_metrics_get_height(pango_metrics)) / PANGO_SCALE);
  metrics.leading = std::max(0.0, total_height - (metrics.ascent + metrics.descent));
#else
  metrics.leading = 0.0;
#endif
  metrics.line_height = metrics.ascent + metrics.descent + metrics.leading;

  if (PangoFontDescription* resolved_desc = pango_font_describe(font)) {
    if (const char* family = pango_font_description_get_family(resolved_desc)) {
      metrics.resolved_family = family;
    }
    pango_font_description_free(resolved_desc);
  }

  pango_font_metrics_unref(pango_metrics);
  g_object_unref(font);
  pango_font_description_free(desc);
  return metrics;
}

TextLayoutMetrics MeasurePangoTextRunsLayout(PangoContext* context,
                                             const std::vector<TextRun>& runs,
                                             const TextLayoutOptions& options,
                                             bool preserve_horizontal_origin) {
  TextLayoutMetrics out{};
  MeasureTextCache& cache = GetMeasureTextCache();
  cache.SyncFontEpoch();
  if (!context) {
#if NATIVEAPI_GTK4
    if (gtk_is_initialized()) {
      static GtkWidget* probe_label = nullptr;
      if (!probe_label) {
        probe_label = gtk_label_new(nullptr);
        g_object_ref_sink(probe_label);
      }
      context = gtk_widget_get_pango_context(probe_label);
    }
#endif
    if (!context) {
      if (!cache.fallback_context) {
        PangoFontMap* font_map = pango_cairo_font_map_get_default();
        cache.fallback_context = font_map ? pango_font_map_create_context(font_map) : nullptr;
      }
      context = cache.fallback_context;
    }
  }
  if (!context) {
    return out;
  }

  out.valid = true;
  out.backend = ViewBackend::Native;
  out.scale_factor = options.scale_factor > 0.0 ? options.scale_factor : 1.0;

  std::string combined;
  for (const auto& run : runs) {
    combined += run.text;
  }
  if (combined.empty()) {
    return out;
  }

  PangoLayout* layout = pango_layout_new(context);
  if (!layout) {
    return TextLayoutMetrics{};
  }

  EnsureBaseFontDescription(cache);
  const PangoFontDescription* ctx_desc = pango_context_get_font_description(context);
  PangoFontDescription* base_desc =
      ctx_desc ? pango_font_description_copy(ctx_desc) : pango_font_description_copy(cache.base_desc);
  const std::string base_family = NormalizeLinuxFontFamily(options.font_family);
  if (!base_family.empty()) {
    pango_font_description_set_family(base_desc, base_family.c_str());
  }
  if (options.font_size > 0.0) {
    pango_font_description_set_absolute_size(
        base_desc, static_cast<gint>(std::lround(options.font_size * PANGO_SCALE)));
  }
  pango_font_description_set_weight(base_desc, static_cast<PangoWeight>(options.font_weight));
  pango_font_description_set_style(base_desc,
                                   options.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
  pango_layout_set_font_description(layout, base_desc);
  pango_font_description_free(base_desc);

  pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
  const bool has_width = options.max_width > 0.0;
  pango_layout_set_width(
      layout, has_width ? static_cast<int>(std::lround(options.max_width * PANGO_SCALE)) : -1);
  pango_layout_set_height(layout, -1);
  pango_layout_set_alignment(
      layout, has_width ? ToPangoAlignment(options.text_alignment) : PANGO_ALIGN_LEFT);
  const int spacing_units = static_cast<int>(std::lround(std::clamp(
      options.line_spacing * PANGO_SCALE, static_cast<double>(std::numeric_limits<int>::min()),
      static_cast<double>(std::numeric_limits<int>::max()))));
  pango_layout_set_spacing(layout, spacing_units);

  PangoAttrList* attrs = pango_attr_list_new();
  guint offset = 0;
  for (const auto& run : runs) {
    const guint start = offset;
    offset += static_cast<guint>(run.text.size());
    const guint end = offset;
    if (start == end) {
      continue;
    }
    auto attach = [&](PangoAttribute* attr) {
      if (!attr) return;
      attr->start_index = start;
      attr->end_index = end;
      pango_attr_list_insert(attrs, attr);
    };
    const std::string run_family = NormalizeLinuxFontFamily(run.font_family);
    if (!run_family.empty()) {
      attach(pango_attr_family_new(run_family.c_str()));
    }
    if (run.font_size > 0.0) {
      attach(pango_attr_size_new_absolute(
          static_cast<int>(std::lround(run.font_size * PANGO_SCALE))));
    }
    if (run.font_weight > 0) {
      attach(pango_attr_weight_new(
          static_cast<PangoWeight>(std::clamp(run.font_weight, 100, 900))));
    }
    if (run.italic || options.italic) {
      attach(pango_attr_style_new(PANGO_STYLE_ITALIC));
    }
    if (run.underline) {
      attach(pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
    }
    if (run.strikethrough) {
      attach(pango_attr_strikethrough_new(TRUE));
    }
    const double eff_tracking = run.tracking != 0.0 ? run.tracking : options.tracking;
    if (eff_tracking != 0.0) {
      attach(pango_attr_letter_spacing_new(
          static_cast<int>(std::lround(eff_tracking * PANGO_SCALE))));
    }
  }
#if PANGO_VERSION_CHECK(1, 50, 0)
  if (options.line_height > 0.0) {
    const int lh_units =
        std::max(1, static_cast<int>(std::lround(options.line_height * PANGO_SCALE)));
    pango_attr_list_insert(attrs, pango_attr_line_height_new_absolute(lh_units));
  }
#endif
  pango_layout_set_attributes(layout, attrs);
  pango_attr_list_unref(attrs);

  pango_layout_set_text(layout, combined.c_str(), static_cast<int>(combined.size()));

  const int total_lines = pango_layout_get_line_count(layout);
  const int max_lines =
      (options.line_limit > 0 && total_lines > options.line_limit) ? options.line_limit : total_lines;
  if (max_lines <= 0) {
    g_object_unref(layout);
    return out;
  }

  PangoLayoutIter* iter = pango_layout_get_iter(layout);
  if (!iter) {
    g_object_unref(layout);
    return TextLayoutMetrics{};
  }

  int count = 0;
  int first_baseline_u = 0;
  int last_baseline_u = 0;
  bool has_log = false;
  int log_x0 = 0, log_y0 = 0, log_x1 = 0, log_y1 = 0;
  bool has_ink = false;
  int ink_x0 = 0, ink_y0 = 0, ink_x1 = 0, ink_y1 = 0;

  do {
    PangoRectangle ink_rect{};
    PangoRectangle log_rect{};
    pango_layout_iter_get_line_extents(iter, &ink_rect, &log_rect);
    const int baseline_u = pango_layout_iter_get_baseline(iter);
    if (count == 0) {
      first_baseline_u = baseline_u;
    }
    last_baseline_u = baseline_u;
    if (!has_log) {
      log_x0 = log_rect.x;
      log_y0 = log_rect.y;
      log_x1 = log_rect.x + log_rect.width;
      log_y1 = log_rect.y + log_rect.height;
      has_log = true;
    } else {
      log_x0 = std::min(log_x0, log_rect.x);
      log_y0 = std::min(log_y0, log_rect.y);
      log_x1 = std::max(log_x1, log_rect.x + log_rect.width);
      log_y1 = std::max(log_y1, log_rect.y + log_rect.height);
    }
    if (ink_rect.width > 0 && ink_rect.height > 0) {
      if (!has_ink) {
        ink_x0 = ink_rect.x;
        ink_y0 = ink_rect.y;
        ink_x1 = ink_rect.x + ink_rect.width;
        ink_y1 = ink_rect.y + ink_rect.height;
        has_ink = true;
      } else {
        ink_x0 = std::min(ink_x0, ink_rect.x);
        ink_y0 = std::min(ink_y0, ink_rect.y);
        ink_x1 = std::max(ink_x1, ink_rect.x + ink_rect.width);
        ink_y1 = std::max(ink_y1, ink_rect.y + ink_rect.height);
      }
    }
    ++count;
  } while (count < max_lines && pango_layout_iter_next_line(iter));

  pango_layout_iter_free(iter);
  g_object_unref(layout);

  constexpr double kPangoScale = static_cast<double>(PANGO_SCALE);
  const double lx0 = static_cast<double>(log_x0) / kPangoScale;
  const double ly0 = static_cast<double>(log_y0) / kPangoScale;
  const double lx1 = static_cast<double>(log_x1) / kPangoScale;
  const double ly1 = static_cast<double>(log_y1) / kPangoScale;
  const double shift_x = preserve_horizontal_origin ? 0.0 : lx0;
  const double shift_y = ly0;

  out.line_count = count;
  out.size = Size{std::max(0.0, lx1 - lx0), std::max(0.0, ly1 - ly0)};
  out.logical_bounds = Rectangle{lx0 - shift_x, 0.0, out.size.width, out.size.height};
  out.first_baseline = static_cast<double>(first_baseline_u) / kPangoScale - shift_y;
  out.last_baseline = static_cast<double>(last_baseline_u) / kPangoScale - shift_y;
  if (has_ink) {
    const double ix0 = static_cast<double>(ink_x0) / kPangoScale - shift_x;
    const double iy0 = static_cast<double>(ink_y0) / kPangoScale - shift_y;
    const double ix1 = static_cast<double>(ink_x1) / kPangoScale - shift_x;
    const double iy1 = static_cast<double>(ink_y1) / kPangoScale - shift_y;
    out.ink_bounds = Rectangle{ix0, iy0, std::max(0.0, ix1 - ix0), std::max(0.0, iy1 - iy0)};
    out.clip_margins = EdgeInsets{
        std::max(0.0, out.logical_bounds.y - out.ink_bounds.y),
        std::max(0.0, (out.ink_bounds.x + out.ink_bounds.width) -
                          (out.logical_bounds.x + out.logical_bounds.width)),
        std::max(0.0, (out.ink_bounds.y + out.ink_bounds.height) -
                          (out.logical_bounds.y + out.logical_bounds.height)),
        std::max(0.0, out.logical_bounds.x - out.ink_bounds.x),
    };
  } else {
    out.ink_bounds = Rectangle{out.logical_bounds.x, out.logical_bounds.y, 0.0, 0.0};
    out.clip_margins = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  }
  return out;
}

TextLayoutMetrics View::Impl::MeasureNativeTextLayout(const std::string& text,
                                                      const TextLayoutOptions& options) {
  if (text.empty()) {
    return MeasurePangoTextRunsLayout(nullptr, {}, options, false);
  }
  TextRun run;
  run.text = text;
  run.font_family = options.font_family;
  run.font_size = options.font_size;
  run.font_weight = options.font_weight;
  run.italic = options.italic;
  run.tracking = options.tracking;
  return MeasurePangoTextRunsLayout(nullptr, {run}, options, options.max_width > 0.0);
}

TextLayoutMetrics View::Impl::MeasureNativeTextRunsLayout(const std::vector<TextRun>& runs,
                                                          const TextLayoutOptions& options) {
  return MeasurePangoTextRunsLayout(nullptr, runs, options, options.max_width > 0.0);
}

namespace {

using Impl = ViewInternal::Impl;

/// Set on the GTK wrapper widget (NativeApiRootBox or GtkOverlay) this library
/// installs as a GtkWindow's child to point at its inner root GtkFixed.
const char* kContentFixedKey = "nativeapi-content-fixed";

#if NATIVEAPI_GTK4
/// Single-child container wrapping the window's root GtkFixed so GTK 4 does
/// not lock the GtkWindow's minimum size to the bounding box of all positioned
/// children. Layer 3 re-layouts children whenever the window resizes.
struct _NativeApiRootBox {
  GtkWidget parent_instance;
  GtkWidget* child;
  void (*on_allocated)(int width, int height, gpointer user_data);
  gpointer user_data;
};

struct _NativeApiRootBoxClass {
  GtkWidgetClass parent_class;
};

using NativeApiRootBox = _NativeApiRootBox;
using NativeApiRootBoxClass = _NativeApiRootBoxClass;

G_DEFINE_TYPE(NativeApiRootBox, nativeapi_root_box, GTK_TYPE_WIDGET)

static void nativeapi_root_box_measure(GtkWidget* /*widget*/,
                                       GtkOrientation /*orientation*/,
                                       int /*for_size*/,
                                       int* minimum,
                                       int* natural,
                                       int* minimum_baseline,
                                       int* natural_baseline) {
  if (minimum) *minimum = 0;
  if (natural) *natural = 0;
  if (minimum_baseline) *minimum_baseline = -1;
  if (natural_baseline) *natural_baseline = -1;
}

static void nativeapi_root_box_size_allocate(GtkWidget* widget,
                                             int width,
                                             int height,
                                             int baseline) {
  auto* self = reinterpret_cast<NativeApiRootBox*>(widget);
  if (self->child && gtk_widget_should_layout(self->child)) {
    int min_w = 0;
    int nat_w = 0;
    int min_h = 0;
    int nat_h = 0;
    gtk_widget_measure(self->child, GTK_ORIENTATION_HORIZONTAL, -1, &min_w, &nat_w, nullptr,
                       nullptr);
    gtk_widget_measure(self->child, GTK_ORIENTATION_VERTICAL, -1, &min_h, &nat_h, nullptr, nullptr);
    gtk_widget_allocate(self->child, std::max(width, min_w), std::max(height, min_h), baseline,
                        nullptr);
  }
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (child != self->child && GTK_IS_POPOVER(child) && gtk_widget_get_visible(child)) {
      gtk_popover_present(GTK_POPOVER(child));
    }
  }
  if (self->on_allocated) {
    self->on_allocated(width, height, self->user_data);
  }
}

static void nativeapi_root_box_dispose(GObject* object) {
  auto* self = reinterpret_cast<NativeApiRootBox*>(object);
  self->on_allocated = nullptr;
  self->user_data = nullptr;
  while (GtkWidget* child = gtk_widget_get_first_child(GTK_WIDGET(self))) {
    gtk_widget_unparent(child);
  }
  self->child = nullptr;
  G_OBJECT_CLASS(nativeapi_root_box_parent_class)->dispose(object);
}

static void nativeapi_root_box_class_init(NativeApiRootBoxClass* klass) {
  GObjectClass* object_class = G_OBJECT_CLASS(klass);
  object_class->dispose = nativeapi_root_box_dispose;

  GtkWidgetClass* widget_class = GTK_WIDGET_CLASS(klass);
  widget_class->measure = nativeapi_root_box_measure;
  widget_class->size_allocate = nativeapi_root_box_size_allocate;
}

static void nativeapi_root_box_init(NativeApiRootBox* self) {
  self->child = nullptr;
  self->on_allocated = nullptr;
  self->user_data = nullptr;
  gtk_widget_set_overflow(GTK_WIDGET(self), GTK_OVERFLOW_HIDDEN);
}

static bool IsNativeApiRootBox(GtkWidget* widget) {
  return widget != nullptr && G_TYPE_CHECK_INSTANCE_TYPE(widget, nativeapi_root_box_get_type());
}

GtkWidget* MakeNativeApiRootBox(GtkWidget* child) {
  auto* self =
      reinterpret_cast<NativeApiRootBox*>(g_object_new(nativeapi_root_box_get_type(), nullptr));
  self->child = child;
  if (child) {
    gtk_widget_set_parent(child, GTK_WIDGET(self));
  }
  return GTK_WIDGET(self);
}

GtkWidget* RootSizeWidget(GtkWidget* widget) {
  GtkWidget* parent = widget ? gtk_widget_get_parent(widget) : nullptr;
  if (parent && g_object_get_data(G_OBJECT(parent), kContentFixedKey) == widget) {
    return parent;
  }
  return widget;
}

const char* const kClipRadiusKey = "nativeapi.clip_radius";

void GetFixedPosition(GtkWidget* child, int* x, int* y);

// GtkFixed subclass that enforces clip_to_bounds at the requested frame size
// even when an oversized or CSS-scaled child (e.g. a scaled emoji halo) forces
// allocation or post-transform visuals outside its requested clip rect.
struct _NativeApiFixed {
  GtkFixed parent_instance;
};

struct _NativeApiFixedClass {
  GtkFixedClass parent_class;
};

using NativeApiFixed = _NativeApiFixed;
using NativeApiFixedClass = _NativeApiFixedClass;

G_DEFINE_TYPE(NativeApiFixed, nativeapi_fixed, GTK_TYPE_FIXED)

static double GetWidgetClipRadius(GtkWidget* widget) {
  if (!widget) return 0.0;
  const auto bits = reinterpret_cast<uintptr_t>(g_object_get_data(G_OBJECT(widget), kClipRadiusKey));
  return static_cast<double>(bits) / 100.0;
}

static void PushWidgetClip(GtkSnapshot* snapshot, float x, float y, float w, float h, double r_in) {
  const float r = static_cast<float>(std::max(0.0, std::min(r_in, std::min<double>(w, h) * 0.5)));
  graphene_rect_t bounds = GRAPHENE_RECT_INIT(x, y, w, h);
  if (r > 0.0f) {
    GskRoundedRect rr;
    gsk_rounded_rect_init_from_rect(&rr, &bounds, r);
    gtk_snapshot_push_rounded_clip(snapshot, &rr);
  } else {
    gtk_snapshot_push_clip(snapshot, &bounds);
  }
}

static void nativeapi_fixed_snapshot(GtkWidget* widget, GtkSnapshot* snapshot) {
  bool pushed_self = false;
  if (gtk_widget_get_overflow(widget) == GTK_OVERFLOW_HIDDEN) {
    int req_w = -1;
    int req_h = -1;
    gtk_widget_get_size_request(widget, &req_w, &req_h);
    const int alloc_w = gtk_widget_get_width(widget);
    const int alloc_h = gtk_widget_get_height(widget);
    if ((req_w >= 0 && req_w < alloc_w) || (req_h >= 0 && req_h < alloc_h)) {
      const float clip_w =
          static_cast<float>(req_w >= 0 ? std::min(req_w, alloc_w) : alloc_w);
      const float clip_h =
          static_cast<float>(req_h >= 0 ? std::min(req_h, alloc_h) : alloc_h);
      PushWidgetClip(snapshot, 0.0f, 0.0f, clip_w, clip_h, GetWidgetClipRadius(widget));
      pushed_self = true;
    }
  }
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    bool pushed_child = false;
    // GTK 4 already clips GTK_OVERFLOW_HIDDEN children's descendants inside
    // their border-radius without clipping their own box-shadow or border.
    // Only clip non-container children whose allocated size exceeds their
    // requested frame; pushing a clip outside gtk_widget_snapshot_child on a
    // container would chop off its CSS box-shadow and outer border strokes.
    if (!GTK_IS_FIXED(child) && gtk_widget_get_overflow(child) == GTK_OVERFLOW_HIDDEN) {
      int cw = -1;
      int ch = -1;
      gtk_widget_get_size_request(child, &cw, &ch);
      const int alloc_w = gtk_widget_get_width(child);
      const int alloc_h = gtk_widget_get_height(child);
      if ((cw >= 0 && cw < alloc_w) || (ch >= 0 && ch < alloc_h)) {
        int cx = 0;
        int cy = 0;
        GetFixedPosition(child, &cx, &cy);
        const float clip_w = static_cast<float>(cw >= 0 ? std::min(cw, alloc_w) : alloc_w);
        const float clip_h = static_cast<float>(ch >= 0 ? std::min(ch, alloc_h) : alloc_h);
        PushWidgetClip(snapshot, static_cast<float>(cx), static_cast<float>(cy), clip_w, clip_h,
                       GetWidgetClipRadius(child));
        pushed_child = true;
      }
    }
    gtk_widget_snapshot_child(widget, child, snapshot);
    if (pushed_child) {
      gtk_snapshot_pop(snapshot);
    }
  }
  if (pushed_self) {
    gtk_snapshot_pop(snapshot);
  }
}

static void nativeapi_fixed_measure(GtkWidget* widget,
                                    GtkOrientation orientation,
                                    int for_size,
                                    int* minimum,
                                    int* natural,
                                    int* minimum_baseline,
                                    int* natural_baseline) {
  int req_w = -1;
  int req_h = -1;
  gtk_widget_get_size_request(widget, &req_w, &req_h);
  const int req = (orientation == GTK_ORIENTATION_HORIZONTAL) ? req_w : req_h;
  if (req >= 0) {
    // Keep explicitly framed containers at their requested frame size so
    // overflowing children never stretch the parent's background, border, or
    // rounded clip region.
    if (minimum) *minimum = 0;
    if (natural) *natural = 0;
    if (minimum_baseline) *minimum_baseline = -1;
    if (natural_baseline) *natural_baseline = -1;
    return;
  }
  GTK_WIDGET_CLASS(nativeapi_fixed_parent_class)
      ->measure(widget, orientation, for_size, minimum, natural, minimum_baseline,
                natural_baseline);
}

static void (*g_orig_fixed_layout_measure)(GtkLayoutManager*,
                                           GtkWidget*,
                                           GtkOrientation,
                                           int,
                                           int*,
                                           int*,
                                           int*,
                                           int*) = nullptr;

static void nativeapi_fixed_layout_measure(GtkLayoutManager* manager,
                                           GtkWidget* widget,
                                           GtkOrientation orientation,
                                           int for_size,
                                           int* minimum,
                                           int* natural,
                                           int* minimum_baseline,
                                           int* natural_baseline) {
  if (widget && G_TYPE_CHECK_INSTANCE_TYPE(widget, nativeapi_fixed_get_type())) {
    int req_w = -1;
    int req_h = -1;
    gtk_widget_get_size_request(widget, &req_w, &req_h);
    const int req = (orientation == GTK_ORIENTATION_HORIZONTAL) ? req_w : req_h;
    if (req >= 0) {
      // Keep explicitly framed containers at their requested frame size so
      // overflowing children never stretch the parent's background, border, or
      // rounded clip region.
      if (minimum) *minimum = 0;
      if (natural) *natural = 0;
      if (minimum_baseline) *minimum_baseline = -1;
      if (natural_baseline) *natural_baseline = -1;
      return;
    }
  }
  if (g_orig_fixed_layout_measure) {
    g_orig_fixed_layout_measure(manager, widget, orientation, for_size, minimum, natural,
                                minimum_baseline, natural_baseline);
  }
}

static void nativeapi_fixed_class_init(NativeApiFixedClass* klass) {
  GtkWidgetClass* widget_class = GTK_WIDGET_CLASS(klass);
  widget_class->measure = nativeapi_fixed_measure;
  widget_class->snapshot = nativeapi_fixed_snapshot;
  // GtkFixed uses GtkFixedLayout, so gtk_widget_measure() dispatches to
  // GtkLayoutManager::measure rather than GtkWidget::measure. Hook it for
  // NativeApiFixed instances so framed containers ignore overflowing children.
  auto* lm_class = GTK_LAYOUT_MANAGER_CLASS(g_type_class_ref(GTK_TYPE_FIXED_LAYOUT));
  if (lm_class && lm_class->measure != nativeapi_fixed_layout_measure) {
    g_orig_fixed_layout_measure = lm_class->measure;
    lm_class->measure = nativeapi_fixed_layout_measure;
  }
}

static void nativeapi_fixed_init(NativeApiFixed* self) {
  // GtkFixed defaults to GTK_OVERFLOW_HIDDEN in GTK 4, whereas NativeAPI
  // View starts unclipped (overflow visible) until SetClipToBounds(true) is
  // explicitly requested.
  gtk_widget_set_overflow(GTK_WIDGET(self), GTK_OVERFLOW_VISIBLE);
}

GtkWidget* MakeNativeApiFixed() {
  return GTK_WIDGET(g_object_new(nativeapi_fixed_get_type(), nullptr));
}
#endif

/// Whether GTK has allocated `widget` yet: a fresh widget carries the
/// placeholder allocation {-1, -1, 1, 1} on GTK 3, or 0x0 on GTK 4.
bool IsAllocated(GtkWidget* widget) {
#if NATIVEAPI_GTK4
  return gtk_widget_get_width(widget) > 0 || gtk_widget_get_height(widget) > 0;
#else
  GtkAllocation allocation;
  gtk_widget_get_allocation(widget, &allocation);
  return !(allocation.x == -1 && allocation.y == -1 && allocation.width == 1 &&
           allocation.height == 1);
#endif
}

/// The position of `child` inside its GtkFixed parent; (0, 0) elsewhere.
void GetFixedPosition(GtkWidget* child, int* x, int* y) {
  *x = 0;
  *y = 0;
  GtkWidget* parent = child ? gtk_widget_get_parent(child) : nullptr;
  if (parent && GTK_IS_FIXED(parent)) {
#if NATIVEAPI_GTK4
    // gtk_fixed_get_child_position() returns (0, 0) on unallocated widgets in
    // GTK 4; reading the child transform directly reflects gtk_fixed_put/move
    // immediately before layout allocation.
    GskTransform* transform = gtk_fixed_get_child_transform(GTK_FIXED(parent), child);
    if (transform) {
      if (gsk_transform_get_category(transform) >= GSK_TRANSFORM_CATEGORY_2D) {
        float xx = 1.0f;
        float yx = 0.0f;
        float xy = 0.0f;
        float yy = 1.0f;
        float dx = 0.0f;
        float dy = 0.0f;
        gsk_transform_to_2d(transform, &xx, &yx, &xy, &yy, &dx, &dy);
        *x = static_cast<int>(std::lround(dx));
        *y = static_cast<int>(std::lround(dy));
      } else {
        double px = 0.0;
        double py = 0.0;
        gtk_fixed_get_child_position(GTK_FIXED(parent), child, &px, &py);
        *x = static_cast<int>(std::lround(px));
        *y = static_cast<int>(std::lround(py));
      }
    }
#else
    gtk_container_child_get(GTK_CONTAINER(parent), child, "x", x, "y", y, nullptr);
#endif
  }
}

#if NATIVEAPI_GTK4
/// Returns the integer CSS border inset that GTK 4 reserves between a GtkFixed
/// container's border box and its child content box. NativeAPI frames are in
/// the parent's border-box coordinates, whereas GtkFixed places children
/// relative to its CSS content box; subtracting this inset keeps child bounds
/// aligned with macOS/Windows and prevents focused borders from shifting or
/// inflating bordered controls.
int DesiredGtkFixedBorderInset(const ViewInternal::Impl& parent_impl) {
  GtkWidget* parent_widget = parent_impl.platform ? parent_impl.platform->widget : nullptr;
  if (!parent_widget || !GTK_IS_FIXED(parent_widget)) {
    return 0;
  }
  if (parent_impl.border_width <= 0.0 || parent_impl.border_color.a == 0) {
    return 0;
  }
  const double clamped = std::clamp(parent_impl.border_width, 0.0, 100000.0);
  return static_cast<int>(std::lround(clamped));
}

int ParentGtkFixedBorderInset(const ViewInternal::Impl& child) {
  auto parent_view = child.parent.lock();
  if (!parent_view) {
    return 0;
  }
  const auto& parent_impl = ViewInternal::Of(*parent_view);
  GtkWidget* widget = child.platform ? child.platform->widget : nullptr;
  GtkWidget* parent_widget = parent_impl.platform ? parent_impl.platform->widget : nullptr;
  if (!widget || !parent_widget || !GTK_IS_FIXED(parent_widget) ||
      gtk_widget_get_parent(widget) != parent_widget) {
    return 0;
  }
  return parent_impl.platform->applied_fixed_border_inset;
}
#endif

#if NATIVEAPI_GTK4
// GTK 4 leaves GTK_STATE_FLAG_INSENSITIVE cached on a widget detached from an
// insensitive parent even after reparenting into a sensitive one, and a direct
// gtk_widget_set_sensitive(w, TRUE) short-circuits because get_sensitive() is
// already TRUE. Toggling FALSE -> TRUE forces GTK to recompute effective
// sensitivity across the subtree while preserving explicitly disabled children.
void SyncNativeSensitivityAfterReparent(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget) || !gtk_widget_get_sensitive(widget)) {
    return;
  }
  GtkWidget* parent = gtk_widget_get_parent(widget);
  const bool parent_sensitive = !parent || gtk_widget_is_sensitive(parent);
  if (parent_sensitive && !gtk_widget_is_sensitive(widget)) {
    gtk_widget_set_sensitive(widget, FALSE);
    gtk_widget_set_sensitive(widget, TRUE);
  }
}
#endif

void RemoveFromParent(GtkWidget* parent, GtkWidget* child) {
  if (!parent || !child) {
    return;
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_FIXED(parent)) {
    gtk_fixed_remove(GTK_FIXED(parent), child);
  } else if (GTK_IS_WINDOW(parent)) {
    gtk_window_set_child(GTK_WINDOW(parent), nullptr);
  } else if (GTK_IS_OVERLAY(parent)) {
    if (gtk_overlay_get_child(GTK_OVERLAY(parent)) == child) {
      gtk_overlay_set_child(GTK_OVERLAY(parent), nullptr);
    } else {
      gtk_overlay_remove_overlay(GTK_OVERLAY(parent), child);
    }
  } else {
    gtk_widget_unparent(child);
  }
  SyncNativeSensitivityAfterReparent(child);
#else
  gtk_container_remove(GTK_CONTAINER(parent), child);
#endif
}

#if !NATIVEAPI_GTK4
/// Re-appends `child` to `fixed` so it draws above every other child. GtkFixed
/// paints its children in insertion order and offers no reorder call, so this
/// (remove + put at the same position) is how the z-order is arranged.
void MoveToEnd(GtkWidget* fixed, GtkWidget* child) {
  if (!fixed || !child || gtk_widget_get_parent(child) != fixed) {
    return;
  }
  int x = 0;
  int y = 0;
  GetFixedPosition(child, &x, &y);
  g_object_ref(child);
  RemoveFromParent(fixed, child);
  gtk_fixed_put(GTK_FIXED(fixed), child, x, y);
  g_object_unref(child);
}
#endif

int ToPixels(double value) {
  return static_cast<int>(std::lround(value));
}

/// Appends "%.2f" independent of the locale: CSS wants a dot.
void AppendDouble(std::string& out, double value) {
  gchar buffer[G_ASCII_DTOSTR_BUF_SIZE];
  g_ascii_formatd(buffer, sizeof(buffer), "%.2f", value);
  out += buffer;
}

void AppendCssRgba(std::string& out, Color color) {
  char prefix[32];
  std::snprintf(prefix, sizeof(prefix), "rgba(%u, %u, %u, ", static_cast<unsigned>(color.r),
                static_cast<unsigned>(color.g), static_cast<unsigned>(color.b));
  out += prefix;
  AppendDouble(out, color.a / 255.0);
  out.push_back(')');
}

void AppendEscapedCssString(std::string& out, const std::string& value) {
  for (char ch : value) {
    if (ch == '\\' || ch == '"') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
}

// ---------------------------------------------------------------------------
// Signal handlers
// ---------------------------------------------------------------------------

void OnButtonClicked(GtkButton*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(ButtonClickedEvent(impl->id));
}

void OnEntryChanged(GtkEditable*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  auto& platform = *impl->platform;
  if (platform.suppress_changed > 0) {
    return;
  }
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(TextFieldChangedEvent(impl->id, ReadWidgetText(platform.widget, nullptr)));
}

void OnEntryActivate(GtkEntry*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(TextFieldSubmittedEvent(impl->id));
}

void OnBufferChanged(GtkTextBuffer*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  auto& platform = *impl->platform;
  if (platform.suppress_changed > 0) {
    return;
  }
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  if (impl->editor) {
    impl->editor->Changed();
    return;
  }
  impl->Emit(TextFieldChangedEvent(impl->id, ReadWidgetText(nullptr, platform.text_view)));
}

void OnPlaceholderBufferChanged(GtkTextBuffer*, gpointer data) {
  auto* platform = static_cast<Impl::Platform*>(data);
  platform->SyncPlaceholderVisibility();
  if (platform->impl) {
    platform->impl->InvalidateIntrinsicSize();
  }
}

int FromGdkModifiers(guint state) {
  uint32_t mods = 0;
  if (state & GDK_SHIFT_MASK) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (state & GDK_CONTROL_MASK) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
#if NATIVEAPI_GTK4
  if (state & GDK_ALT_MASK) mods |= static_cast<uint32_t>(ModifierKey::Alt);
#else
  if (state & GDK_MOD1_MASK) mods |= static_cast<uint32_t>(ModifierKey::Alt);
#endif
  if (state & (GDK_SUPER_MASK | GDK_META_MASK)) mods |= static_cast<uint32_t>(ModifierKey::Meta);
  if (state & GDK_LOCK_MASK) mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  return static_cast<int>(mods);
}

void ToRootCoordinates(Impl* impl, double local_x, double local_y, double* root_x, double* root_y) {
  GtkWidget* widget = impl->platform ? impl->platform->widget : nullptr;
  View* root_view = impl->Root();
  GtkWidget* root_widget =
      (root_view && ViewInternal::Of(*root_view).platform) ? ViewInternal::Of(*root_view).platform->widget : nullptr;
  if (widget && root_widget) {
    if (widget == root_widget) {
      *root_x = local_x;
      *root_y = local_y;
      return;
    }
#if NATIVEAPI_GTK4
#if GTK_CHECK_VERSION(4, 12, 0)
    graphene_point_t pt_in = GRAPHENE_POINT_INIT(static_cast<float>(local_x), static_cast<float>(local_y));
    graphene_point_t pt_out{};
    if (gtk_widget_compute_point(widget, root_widget, &pt_in, &pt_out)) {
      *root_x = static_cast<double>(pt_out.x);
      *root_y = static_cast<double>(pt_out.y);
      return;
    }
#else
    if (gtk_widget_translate_coordinates(widget, root_widget, local_x, local_y, root_x, root_y)) {
      return;
    }
#endif
#else
    gint dx = 0, dy = 0;
    if (gtk_widget_translate_coordinates(widget, root_widget, static_cast<gint>(std::lround(local_x)),
                                         static_cast<gint>(std::lround(local_y)), &dx, &dy)) {
      *root_x = static_cast<double>(dx);
      *root_y = static_cast<double>(dy);
      return;
    }
#endif
  }
  const Rectangle bounds = impl->owner ? impl->owner->GetBoundsInRoot() : Rectangle{0, 0, 0, 0};
  *root_x = bounds.x + local_x;
  *root_y = bounds.y + local_y;
}

std::string KeyvalToUtf8(guint keyval) {
  const gunichar uc = gdk_keyval_to_unicode(keyval);
  if (uc == 0) return "";
  gchar buf[8] = {};
  const gint len = g_unichar_to_utf8(uc, buf);
  return len > 0 ? std::string(buf, static_cast<size_t>(len)) : "";
}

#if NATIVEAPI_GTK4
void OnFocusEnter(GtkEventControllerFocus*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(ViewFocusedEvent(impl->id));
  impl->NotifyInteractionStateChanged();
}

void OnFocusLeave(GtkEventControllerFocus*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(ViewBlurredEvent(impl->id));
  impl->NotifyInteractionStateChanged();
}

void EmitGtk4Pointer(Impl* impl,
                     GtkEventController* controller,
                     ViewPointerEventKind kind,
                     double x,
                     double y,
                     bool has_xy,
                     int clicks = 0) {
  if (!impl->hit_test_visible) return;
  double rx = impl->platform->last_root_x;
  double ry = impl->platform->last_root_y;
  if (has_xy) {
    ToRootCoordinates(impl, x, y, &rx, &ry);
    impl->platform->last_root_x = rx;
    impl->platform->last_root_y = ry;
  }
  const int mods = FromGdkModifiers(gtk_event_controller_get_current_event_state(controller));
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  impl->Emit(ViewPointerEvent(impl->id, kind, rx, ry, mods, clicks));
  if (kind == ViewPointerEventKind::Enter) {
    impl->Emit(ViewMouseEnteredEvent(impl->id));
  } else if (kind == ViewPointerEventKind::Leave) {
    impl->Emit(ViewMouseExitedEvent(impl->id));
  }
}

void OnClickPressed(GtkGestureClick* gesture, gint n_press, gdouble x, gdouble y, gpointer data) {
  const guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
  const ViewPointerEventKind kind =
      button == GDK_BUTTON_SECONDARY ? ViewPointerEventKind::SecondaryDown
                                     : ViewPointerEventKind::Down;
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(gesture), kind, x, y, true,
                  static_cast<int>(n_press));
}

void OnClickReleased(GtkGestureClick* gesture, gint n_press, gdouble x, gdouble y, gpointer data) {
  if (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)) != GDK_BUTTON_PRIMARY) {
    return;
  }
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(gesture), ViewPointerEventKind::Up,
                  x, y, true, static_cast<int>(n_press));
}

void OnLongPressPressed(GtkGestureLongPress* gesture, gdouble x, gdouble y, gpointer data) {
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(gesture),
                  ViewPointerEventKind::SecondaryDown, x, y, true, 1);
}

void OnClickCancel(GtkGesture* gesture, GdkEventSequence*, gpointer data) {
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(gesture),
                  ViewPointerEventKind::Cancel, 0.0, 0.0, false);
}

void OnTouchDragUpdate(GtkGestureDrag* gesture, gdouble offset_x, gdouble offset_y, gpointer data) {
  double sx = 0.0, sy = 0.0;
  if (!gtk_gesture_drag_get_start_point(gesture, &sx, &sy)) return;
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(gesture),
                  ViewPointerEventKind::Move, sx + offset_x, sy + offset_y, true);
}

void OnMotionEnter(GtkEventControllerMotion* controller, gdouble x, gdouble y, gpointer data) {
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(controller),
                  ViewPointerEventKind::Enter, x, y, true);
}

void OnMotionMove(GtkEventControllerMotion* controller, gdouble x, gdouble y, gpointer data) {
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(controller),
                  ViewPointerEventKind::Move, x, y, true);
}

void OnMotionLeave(GtkEventControllerMotion* controller, gpointer data) {
  EmitGtk4Pointer(static_cast<Impl*>(data), GTK_EVENT_CONTROLLER(controller),
                  ViewPointerEventKind::Leave, 0.0, 0.0, false);
}

gboolean OnScroll(GtkEventControllerScroll* controller, gdouble dx, gdouble dy, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl->hit_test_visible) return FALSE;
  const int mods =
      FromGdkModifiers(gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(controller)));
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  impl->Emit(ViewScrollEvent(impl->id, impl->platform->last_root_x, impl->platform->last_root_y,
                             dx, dy, mods));
  return FALSE;
}

gboolean OnKeyPressed(GtkEventControllerKey*,
                      guint keyval,
                      guint /*keycode*/,
                      GdkModifierType state,
                      gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  return impl->EmitKeyEvent(static_cast<int>(keyval), true, FromGdkModifiers(state),
                            KeyvalToUtf8(keyval), true)
             ? TRUE
             : FALSE;
}

void OnKeyReleased(GtkEventControllerKey*,
                   guint keyval,
                   guint /*keycode*/,
                   GdkModifierType state,
                   gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  impl->EmitKeyEvent(static_cast<int>(keyval), false, FromGdkModifiers(state),
                     KeyvalToUtf8(keyval), false);
}
#else
gboolean OnFocusIn(GtkWidget*, GdkEventFocus*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(ViewFocusedEvent(impl->id));
  impl->NotifyInteractionStateChanged();
  return FALSE;  // let GTK's own handler run too
}

gboolean OnFocusOut(GtkWidget*, GdkEventFocus*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  std::shared_ptr<View> keep_alive = impl->owner ? impl->owner->shared_from_this() : nullptr;
  impl->Emit(ViewBlurredEvent(impl->id));
  impl->NotifyInteractionStateChanged();
  return FALSE;
}

gboolean EmitGtk3Pointer(Impl* impl,
                         double x,
                         double y,
                         guint state,
                         ViewPointerEventKind kind,
                         int clicks = 0) {
  if (!impl->hit_test_visible) return FALSE;
  double rx = 0.0, ry = 0.0;
  ToRootCoordinates(impl, x, y, &rx, &ry);
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  impl->Emit(ViewPointerEvent(impl->id, kind, rx, ry, FromGdkModifiers(state), clicks));
  if (kind == ViewPointerEventKind::Enter) {
    impl->Emit(ViewMouseEnteredEvent(impl->id));
  } else if (kind == ViewPointerEventKind::Leave) {
    impl->Emit(ViewMouseExitedEvent(impl->id));
  }
  return FALSE;
}

gboolean OnButtonPress(GtkWidget* widget, GdkEventButton* event, gpointer data) {
  if (!event) return FALSE;
  auto* impl = static_cast<Impl*>(data);
  if (event->button == 1 && impl->hit_test_visible && widget && gtk_widget_is_sensitive(widget) &&
      gtk_widget_get_visible(widget)) {
    impl->platform->state_press_tracking = true;
    impl->platform->state_pressed = true;
    impl->platform->state_hovered = true;
    impl->platform->suppress_stale_prelight = false;
    impl->NotifyInteractionStateChanged();
  }
  const ViewPointerEventKind kind =
      event->button == 3 ? ViewPointerEventKind::SecondaryDown : ViewPointerEventKind::Down;
  const int click_count =
      event->type == GDK_3BUTTON_PRESS ? 3 : (event->type == GDK_2BUTTON_PRESS ? 2 : 1);
  impl->platform->last_click_count = click_count;
  return EmitGtk3Pointer(impl, event->x, event->y, event->state, kind, click_count);
}

gboolean OnButtonRelease(GtkWidget*, GdkEventButton* event, gpointer data) {
  if (!event || event->button != 1) return FALSE;
  auto* impl = static_cast<Impl*>(data);
  const bool was_pressed = impl->platform->state_pressed || impl->platform->state_press_tracking;
  impl->platform->state_press_tracking = false;
  impl->platform->state_pressed = false;
  if (was_pressed) {
    impl->NotifyInteractionStateChanged();
  }
  return EmitGtk3Pointer(impl, event->x, event->y, event->state, ViewPointerEventKind::Up,
                         impl->platform->last_click_count);
}

gboolean OnMotionNotify(GtkWidget* widget, GdkEventMotion* event, gpointer data) {
  if (!event) return FALSE;
  auto* impl = static_cast<Impl*>(data);
  impl->platform->suppress_stale_prelight = false;
  if (impl->platform->state_press_tracking && widget) {
    GtkAllocation alloc{};
    gtk_widget_get_allocation(widget, &alloc);
    const bool inside = event->x >= 0.0 && event->y >= 0.0 &&
                        event->x <= static_cast<double>(alloc.width) &&
                        event->y <= static_cast<double>(alloc.height) &&
                        gtk_widget_is_sensitive(widget) && gtk_widget_get_visible(widget);
    if (impl->platform->state_pressed != inside || impl->platform->state_hovered != inside) {
      impl->platform->state_pressed = inside;
      impl->platform->state_hovered = inside;
      impl->NotifyInteractionStateChanged();
    }
  }
  return EmitGtk3Pointer(impl, event->x, event->y, event->state, ViewPointerEventKind::Move);
}

gboolean OnEnterNotify(GtkWidget* widget, GdkEventCrossing* event, gpointer data) {
  if (!event) return FALSE;
  auto* impl = static_cast<Impl*>(data);
  if (impl->hit_test_visible && widget && gtk_widget_is_sensitive(widget) &&
      gtk_widget_get_visible(widget)) {
    impl->platform->suppress_stale_prelight = false;
    if (!impl->platform->state_hovered) {
      impl->platform->state_hovered = true;
      impl->NotifyInteractionStateChanged();
    }
  }
  return EmitGtk3Pointer(impl, event->x, event->y, event->state, ViewPointerEventKind::Enter);
}

gboolean OnLeaveNotify(GtkWidget*, GdkEventCrossing* event, gpointer data) {
  if (!event) return FALSE;
  auto* impl = static_cast<Impl*>(data);
  const bool changed =
      impl->platform->state_hovered ||
      (impl->platform->state_press_tracking && impl->platform->state_pressed);
  impl->platform->state_hovered = false;
  if (impl->platform->state_press_tracking) {
    impl->platform->state_pressed = false;
  }
  if (changed) {
    impl->NotifyInteractionStateChanged();
  }
  return EmitGtk3Pointer(impl, event->x, event->y, event->state, ViewPointerEventKind::Leave);
}

gboolean OnGrabBroken(GtkWidget*, GdkEventGrabBroken*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (impl && impl->platform) {
    const bool changed = impl->platform->state_pressed || impl->platform->state_press_tracking;
    impl->platform->state_press_tracking = false;
    impl->platform->state_pressed = false;
    if (changed) {
      impl->NotifyInteractionStateChanged();
    }
  }
  return FALSE;
}

gboolean OnScrollEvent(GtkWidget*, GdkEventScroll* event, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl->hit_test_visible || !event) {
    return FALSE;
  }
  double rx = 0.0, ry = 0.0;
  ToRootCoordinates(impl, event->x, event->y, &rx, &ry);
  double dx = event->delta_x;
  double dy = event->delta_y;
  if (event->direction == GDK_SCROLL_UP) dy = -1.0;
  else if (event->direction == GDK_SCROLL_DOWN) dy = 1.0;
  else if (event->direction == GDK_SCROLL_LEFT) dx = -1.0;
  else if (event->direction == GDK_SCROLL_RIGHT) dx = 1.0;
  auto keep_alive = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
  impl->Emit(ViewScrollEvent(impl->id, rx, ry, dx, dy, FromGdkModifiers(event->state)));
  return FALSE;
}

gboolean OnKeyPressEvent(GtkWidget*, GdkEventKey* event, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!event) {
    return FALSE;
  }
  return impl->EmitKeyEvent(static_cast<int>(event->keyval), true, FromGdkModifiers(event->state),
                            KeyvalToUtf8(event->keyval), true)
             ? TRUE
             : FALSE;
}

gboolean OnKeyReleaseEvent(GtkWidget*, GdkEventKey* event, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!event) {
    return FALSE;
  }
  return impl->EmitKeyEvent(static_cast<int>(event->keyval), false, FromGdkModifiers(event->state),
                            KeyvalToUtf8(event->keyval), true)
             ? TRUE
             : FALSE;
}
#endif

gboolean RelayoutRootWhenIdle(gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  impl->platform->relayout_source_id = 0;
  impl->OnNativeResized();
  return G_SOURCE_REMOVE;
}

#if NATIVEAPI_GTK4
double EffectiveWidgetScale(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return 1.0;
  }
#if GTK_CHECK_VERSION(4, 12, 0)
  if (GtkRoot* root = gtk_widget_get_root(widget); root && GTK_IS_NATIVE(root)) {
    if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(root))) {
      const double fractional = gdk_surface_get_scale(surface);
      if (std::isfinite(fractional) && fractional > 0.0) {
        return fractional;
      }
    }
  }
#endif
  const int integer_scale = gtk_widget_get_scale_factor(widget);
  return integer_scale > 0 ? static_cast<double>(integer_scale) : 1.0;
}

void HandleRootScaleObserved(Impl* impl) {
  if (!impl || !impl->platform || !impl->platform->widget) {
    return;
  }
  const double next_scale = EffectiveWidgetScale(impl->platform->widget);
  if (impl->platform->last_scale > 0.0 &&
      std::fabs(next_scale - impl->platform->last_scale) <= 1e-4) {
    return;
  }
  impl->platform->last_scale = next_scale;
  detail::InvalidateViewTextMetricsCache();
  impl->platform->RefreshForScaleChangeRecursive();
  impl->OnNativeScaleChanged();
}

void OnRootScaleFactorNotify(GtkWidget*, GParamSpec*, gpointer data) {
  HandleRootScaleObserved(static_cast<Impl*>(data));
}

#if GTK_CHECK_VERSION(4, 12, 0)
void OnRootSurfaceScaleNotify(GdkSurface*, GParamSpec*, gpointer data) {
  HandleRootScaleObserved(static_cast<Impl*>(data));
}

void AttachRootSurfaceScaleObserver(Impl* impl) {
  if (!impl || !impl->platform || !impl->platform->widget) {
    return;
  }
  auto& platform = *impl->platform;
  GtkRoot* root = gtk_widget_get_root(platform.widget);
  GdkSurface* surface = (root && GTK_IS_NATIVE(root)) ? gtk_native_get_surface(GTK_NATIVE(root))
                                                      : nullptr;
  if (surface == platform.scale_surface) {
    return;
  }
  DisconnectSignal(platform.scale_surface, platform.surface_scale_id);
  g_clear_object(&platform.scale_surface);
  if (surface) {
    platform.scale_surface = GDK_SURFACE(g_object_ref(surface));
    platform.surface_scale_id =
        g_signal_connect(surface, "notify::scale", G_CALLBACK(OnRootSurfaceScaleNotify), impl);
  }
}
#endif

void NotifyRootSizeObserved(Impl* impl, int width, int height) {
  if (!impl || !impl->platform) {
    return;
  }
  auto& platform = *impl->platform;
  if ((width > 0 || height > 0) && (width != platform.last_width || height != platform.last_height)) {
    platform.last_width = width;
    platform.last_height = height;
    if (platform.relayout_source_id == 0) {
      platform.relayout_source_id =
          g_idle_add_full(G_PRIORITY_HIGH_IDLE, RelayoutRootWhenIdle, impl, nullptr);
    }
  }
}

void OnRootBoxAllocated(int width, int height, gpointer data) {
  NotifyRootSizeObserved(static_cast<Impl*>(data), width, height);
}

// Ordinary widgets have no size-allocate signal in GTK 4. Observe GTK's
// existing layout passes without keeping the frame clock running when idle.
void OnResizeLayout(GdkFrameClock*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  GtkWidget* size_widget = RootSizeWidget(impl->platform->widget);
  NotifyRootSizeObserved(impl, gtk_widget_get_width(size_widget),
                         gtk_widget_get_height(size_widget));
}

void OnResizeUnmap(GtkWidget*, gpointer data) {
  auto& platform = *static_cast<Impl*>(data)->platform;
  DisconnectSignal(platform.resize_clock, platform.size_allocate_id);
  g_clear_object(&platform.resize_clock);
#if GTK_CHECK_VERSION(4, 12, 0)
  DisconnectSignal(platform.scale_surface, platform.surface_scale_id);
  g_clear_object(&platform.scale_surface);
#endif
}

void OnResizeMap(GtkWidget* widget, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  auto& platform = *impl->platform;
  if (!IsNativeApiRootBox(RootSizeWidget(widget))) {
    auto* clock = gtk_widget_get_frame_clock(widget);
    if (clock && !platform.resize_clock) {
      platform.resize_clock = GDK_FRAME_CLOCK(g_object_ref(clock));
      platform.size_allocate_id =
          g_signal_connect_after(clock, "layout", G_CALLBACK(OnResizeLayout), data);
      OnResizeLayout(clock, data);
    }
  }
#if GTK_CHECK_VERSION(4, 12, 0)
  AttachRootSurfaceScaleObserver(impl);
#endif
}

void DisconnectResize(Impl::Platform& platform) {
  DisconnectSignal(platform.widget, platform.resize_map_id);
  DisconnectSignal(platform.widget, platform.resize_unmap_id);
  DisconnectSignal(platform.widget, platform.scale_factor_id);
  DisconnectSignal(platform.resize_clock, platform.size_allocate_id);
  g_clear_object(&platform.resize_clock);
  DisconnectSignal(platform.scale_surface, platform.surface_scale_id);
  g_clear_object(&platform.scale_surface);
  GtkWidget* size_widget = RootSizeWidget(platform.widget);
  if (IsNativeApiRootBox(size_widget)) {
    auto* box = reinterpret_cast<NativeApiRootBox*>(size_widget);
    if (box->user_data == platform.impl) {
      box->on_allocated = nullptr;
      box->user_data = nullptr;
    }
  }
}
#else
/// A root's "size-allocate": lays the tree out again when the size changed.
///
/// Not from inside the handler: GTK is in the middle of an allocation pass
/// there, and the size requests the relayout sets on nested containers (a Row
/// growing with the window) are only queued, not applied, so their children
/// end up outside their parent's old allocation — undrawn and unclickable. An
/// idle callback runs the relayout in a fresh layout cycle. The size
/// comparison stops the allocation that relayout causes from looping.
void OnRootScaleFactorNotifyGtk3(GtkWidget* widget, GParamSpec*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || !impl->platform || !widget) {
    return;
  }
  const int raw = gtk_widget_get_scale_factor(widget);
  const double next_scale = raw > 0 ? static_cast<double>(raw) : 1.0;
  if (impl->platform->last_scale > 0.0 &&
      std::fabs(next_scale - impl->platform->last_scale) <= 1e-4) {
    return;
  }
  impl->platform->last_scale = next_scale;
  detail::InvalidateViewTextMetricsCache();
  impl->platform->RefreshForScaleChangeRecursive();
  impl->OnNativeScaleChanged();
}

void OnRootSizeAllocate(GtkWidget*, GtkAllocation* allocation, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  auto& platform = *impl->platform;
  if (!allocation ||
      (allocation->width == platform.last_width && allocation->height == platform.last_height)) {
    return;
  }
  platform.last_width = allocation->width;
  platform.last_height = allocation->height;
  if (platform.relayout_source_id == 0) {
    platform.relayout_source_id =
        g_idle_add_full(G_PRIORITY_HIGH_IDLE, RelayoutRootWhenIdle, impl, nullptr);
  }
}

/// GtkFixed paints no background or border of its own; render the ones the
/// stylesheet gives it (nothing while transparent/borderless) before children.
gboolean OnDrawContainerBackground(GtkWidget* widget, cairo_t* cr, gpointer) {
  GtkStyleContext* ctx = gtk_widget_get_style_context(widget);
  const int w = gtk_widget_get_allocated_width(widget);
  const int h = gtk_widget_get_allocated_height(widget);
  gtk_render_background(ctx, cr, 0, 0, w, h);
  gtk_render_frame(ctx, cr, 0, 0, w, h);
  return FALSE;  // the default handler draws the children
}
#endif

GtkWidget* ToplevelWindowOf(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  GtkRoot* root = gtk_widget_get_root(widget);
  return (root && GTK_IS_WINDOW(root)) ? GTK_WIDGET(root) : nullptr;
#else
  GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
  return (toplevel && GTK_IS_WINDOW(toplevel)) ? toplevel : nullptr;
#endif
}

GtkWidget* FindInnerPickerButton(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  if (!GTK_IS_DROP_DOWN(widget)) {
    return nullptr;
  }
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_TOGGLE_BUTTON(child) || GTK_IS_BUTTON(child)) {
      return child;
    }
  }
  return nullptr;
#else
  if (!GTK_IS_COMBO_BOX(widget)) {
    return nullptr;
  }
  GtkWidget* found = nullptr;
  gtk_container_forall(
      GTK_CONTAINER(widget),
      [](GtkWidget* child, gpointer data) {
        auto** out = static_cast<GtkWidget**>(data);
        if (!*out && GTK_IS_TOGGLE_BUTTON(child)) {
          *out = child;
        }
      },
      &found);
  return found;
#endif
}

void OnStateFlagsChanged(GtkWidget* widget, GtkStateFlags, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  if (widget && (gtk_widget_get_state_flags(widget) & GTK_STATE_FLAG_INSENSITIVE) != 0) {
    impl->platform->state_hovered = false;
    impl->platform->state_pressed = false;
    impl->platform->state_press_tracking = false;
  }
  impl->NotifyInteractionStateChanged();
}

void OnWidgetUnmap(GtkWidget*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  impl->platform->state_hovered = false;
  impl->platform->state_pressed = false;
  impl->platform->state_press_tracking = false;
  impl->NotifyInteractionStateChanged();
}

#if NATIVEAPI_GTK4
void OnWidgetRootChanged(GObject*, GParamSpec*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying) {
    return;
  }
  impl->SyncNativeWindowObservation();
  impl->NotifyInteractionStateChanged();
}

void OnStateClickPressed(GtkGestureClick* gesture, gint, gdouble, gdouble, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform || !impl->platform->widget) {
    return;
  }
  if (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)) != GDK_BUTTON_PRIMARY) {
    return;
  }
  GtkWidget* w = impl->platform->widget;
  if (!impl->hit_test_visible || !gtk_widget_is_sensitive(w) || !gtk_widget_get_visible(w)) {
    return;
  }
  impl->platform->state_press_tracking = true;
  impl->platform->state_pressed = true;
  impl->platform->state_hovered = true;
  impl->platform->suppress_stale_prelight = false;
  impl->NotifyInteractionStateChanged();
}

void OnStateClickReleased(GtkGestureClick* gesture, gint, gdouble, gdouble, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  if (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)) != GDK_BUTTON_PRIMARY) {
    return;
  }
  const bool changed = impl->platform->state_pressed || impl->platform->state_press_tracking;
  impl->platform->state_press_tracking = false;
  impl->platform->state_pressed = false;
  if (changed) {
    impl->NotifyInteractionStateChanged();
  }
}

void OnStateClickCancel(GtkGesture*, GdkEventSequence*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  const bool changed = impl->platform->state_pressed || impl->platform->state_press_tracking;
  impl->platform->state_press_tracking = false;
  impl->platform->state_pressed = false;
  if (changed) {
    impl->NotifyInteractionStateChanged();
  }
}

void OnStateMotionEnter(GtkEventControllerMotion*, gdouble, gdouble, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform || !impl->platform->widget) {
    return;
  }
  GtkWidget* w = impl->platform->widget;
  if (!impl->hit_test_visible || !gtk_widget_is_sensitive(w) || !gtk_widget_get_visible(w)) {
    return;
  }
  impl->platform->suppress_stale_prelight = false;
  const bool changed = !impl->platform->state_hovered ||
                       (impl->platform->state_press_tracking && !impl->platform->state_pressed);
  impl->platform->state_hovered = true;
  if (impl->platform->state_press_tracking) {
    impl->platform->state_pressed = true;
  }
  if (changed) {
    impl->NotifyInteractionStateChanged();
  }
}

void OnStateMotionMove(GtkEventControllerMotion*, gdouble x, gdouble y, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform || !impl->platform->widget) {
    return;
  }
  impl->platform->suppress_stale_prelight = false;
  if (!impl->platform->state_press_tracking) {
    return;
  }
  GtkWidget* w = impl->platform->widget;
  const int width = gtk_widget_get_width(w);
  const int height = gtk_widget_get_height(w);
  const bool inside = width > 0 && height > 0 && x >= 0.0 && y >= 0.0 &&
                      x <= static_cast<double>(width) && y <= static_cast<double>(height) &&
                      gtk_widget_is_sensitive(w) && gtk_widget_get_visible(w);
  if (impl->platform->state_pressed != inside || impl->platform->state_hovered != inside) {
    impl->platform->state_pressed = inside;
    impl->platform->state_hovered = inside;
    impl->NotifyInteractionStateChanged();
  }
}

void OnStateMotionLeave(GtkEventControllerMotion*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  const bool changed =
      impl->platform->state_hovered ||
      (impl->platform->state_press_tracking && impl->platform->state_pressed);
  impl->platform->state_hovered = false;
  if (impl->platform->state_press_tracking) {
    impl->platform->state_pressed = false;
  }
  if (changed) {
    impl->NotifyInteractionStateChanged();
  }
}
#else
void OnWidgetHierarchyChanged(GtkWidget*, GtkWidget*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying) {
    return;
  }
  impl->SyncNativeWindowObservation();
  impl->NotifyInteractionStateChanged();
}
#endif

void OnWindowIsActiveChanged(GObject* obj, GParamSpec*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying || !impl->platform || !GTK_IS_WINDOW(obj)) {
    return;
  }
  const bool active = gtk_window_is_active(GTK_WINDOW(obj)) != FALSE;
  if (impl->platform->last_window_active && !active) {
    impl->platform->state_hovered = false;
    impl->platform->state_pressed = false;
    impl->platform->state_press_tracking = false;
    impl->platform->suppress_stale_prelight = true;
  } else if (active) {
    impl->platform->suppress_stale_prelight = false;
  }
  impl->platform->last_window_active = active;
  impl->NotifyInteractionStateChanged();
}

void OnWindowFocusWidgetChanged(GObject*, GParamSpec*, gpointer data) {
  auto* impl = static_cast<Impl*>(data);
  if (!impl || impl->destroying) {
    return;
  }
  impl->NotifyInteractionStateChanged();
}

}  // namespace

// ---------------------------------------------------------------------------
// Platform state
// ---------------------------------------------------------------------------

View::Impl::Platform::Platform(Impl* impl, GtkWidget* widget, bool owned)
    : impl(impl), widget(widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    this->widget = nullptr;
    return;
  }
  if (!owned) {
    // A wrapped widget belongs to someone else: keep it alive while this view
    // refers to it.
    g_object_ref(widget);
  } else if (g_object_is_floating(widget)) {
    // An owned control normally arrives with the floating reference already
    // sunk by Adopt() / CreateNativeContainer(); sink defensively here so
    // Platform always holds a strong reference without leaking already-sunk
    // widgets.
    g_object_ref_sink(widget);
  }
  // The stylesheet selects the widget by this name. A wrapped widget keeps a
  // name its owner gave it (gtk_widget_get_name() falls back to the type name).
  if (owned || g_strcmp0(gtk_widget_get_name(widget), G_OBJECT_TYPE_NAME(widget)) == 0) {
    gchar* name = g_strdup_printf("nativeapi-view-%llu", static_cast<unsigned long long>(impl->id));
    gtk_widget_set_name(widget, name);
    g_free(name);
  }
#if !NATIVEAPI_GTK4
  if (GTK_IS_FIXED(widget)) {
    draw_id = g_signal_connect(widget, "draw", G_CALLBACK(OnDrawContainerBackground), this);
  }
#endif
  if (owned) {
    InstallStateTrackers();
  }
}

namespace {

void DetachPlaceholderAndRelayout(ViewInternal::Impl::Platform& p) {
  if (p.relayout_source_id) {
    g_source_remove(p.relayout_source_id);
    p.relayout_source_id = 0;
  }
  if (p.placeholder_buffer) {
    if (G_IS_OBJECT(p.placeholder_buffer)) {
      DisconnectSignal(p.placeholder_buffer, p.placeholder_buffer_changed_id);
    } else {
      p.placeholder_buffer_changed_id = 0;
    }
    p.placeholder_buffer = nullptr;
  }
  p.placeholder_label = nullptr;
}

void DetachCssProviders(ViewInternal::Impl::Platform& p) {
#if NATIVEAPI_GTK4
  if (p.shadow_realize_widget) {
    if (GTK_IS_WIDGET(p.shadow_realize_widget)) {
      DisconnectSignal(p.shadow_realize_widget, p.shadow_realize_id);
    } else {
      p.shadow_realize_id = 0;
    }
    p.shadow_realize_widget = nullptr;
  } else {
    p.shadow_realize_id = 0;
  }
#endif
  if (!p.css_provider) return;
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  auto detach_one = [&](GtkWidget*& target) {
    if (target) {
      if (GTK_IS_WIDGET(target)) {
        gtk_style_context_remove_provider(gtk_widget_get_style_context(target),
                                          GTK_STYLE_PROVIDER(p.css_provider));
      }
      target = nullptr;
    }
  };
  detach_one(p.placeholder_css_widget);
  detach_one(p.css_widget);
  G_GNUC_END_IGNORE_DEPRECATIONS
}

#if NATIVEAPI_GTK4
void OnShadowTargetRealized(GtkWidget*, gpointer data) {
  auto* impl = static_cast<ViewInternal::Impl*>(data);
  if (!impl || impl->destroying || !impl->platform) {
    return;
  }
  auto& p = *impl->platform;
  if (p.shadow_realize_widget) {
    if (GTK_IS_WIDGET(p.shadow_realize_widget)) {
      DisconnectSignal(p.shadow_realize_widget, p.shadow_realize_id);
    } else {
      p.shadow_realize_id = 0;
    }
    p.shadow_realize_widget = nullptr;
  } else {
    p.shadow_realize_id = 0;
  }
  p.ApplyCss(false);
}

void SyncShadowRealizeHook(ViewInternal::Impl::Platform& p, GtkWidget* target, bool need_hook) {
  if (!need_hook || p.shadow_realize_widget != target) {
    if (p.shadow_realize_widget) {
      if (GTK_IS_WIDGET(p.shadow_realize_widget)) {
        DisconnectSignal(p.shadow_realize_widget, p.shadow_realize_id);
      } else {
        p.shadow_realize_id = 0;
      }
      p.shadow_realize_widget = nullptr;
    } else {
      p.shadow_realize_id = 0;
    }
  }
  if (need_hook && target && GTK_IS_WIDGET(target) && p.shadow_realize_id == 0) {
    p.shadow_realize_widget = target;
    p.shadow_realize_id =
        g_signal_connect_after(target, "realize", G_CALLBACK(OnShadowTargetRealized), p.impl);
  }
}
#endif

}  // namespace

View::Impl::Platform::~Platform() {
  DisconnectGtkFrameFence(*this);
  if (css_dirty) {
    if (g_pending_css) g_pending_css->erase(this);
    css_dirty = false;
    css_needs_resize = false;
  }
  DetachPlaceholderAndRelayout(*this);
  RemoveWindowObservers();
  RemoveStateTrackers();
  UnhookControl();
  if (widget && GTK_IS_WIDGET(widget)) {
#if NATIVEAPI_GTK4
    DisconnectResize(*this);
#else
    DisconnectSignal(widget, size_allocate_id);
    DisconnectSignal(widget, scale_factor_id);
    DisconnectSignal(widget, draw_id);
#endif
  } else {
#if NATIVEAPI_GTK4
    DisconnectSignal(resize_clock, size_allocate_id);
    g_clear_object(&resize_clock);
    DisconnectSignal(scale_surface, surface_scale_id);
    g_clear_object(&scale_surface);
#else
    size_allocate_id = 0;
    scale_factor_id = 0;
    draw_id = 0;
#endif
  }
  DetachCssProviders(*this);
  if (css_provider) {
    g_object_unref(css_provider);
    css_provider = nullptr;
  }
  if (pixbuf) {
    g_object_unref(pixbuf);
    pixbuf = nullptr;
  }
  impl->image.reset();
  text_view = nullptr;
  if (widget) {
    if (G_IS_OBJECT(widget)) g_object_unref(widget);
    widget = nullptr;
  }
}

GtkWidget* View::Impl::Platform::FocusWidget() const {
  return text_view ? GTK_WIDGET(text_view) : widget;
}

GtkWidget* View::Impl::Platform::StyleWidget() const {
  return text_view ? GTK_WIDGET(text_view) : widget;
}

void View::Impl::Platform::HookControl() {
  if (!listening || !widget) {
    return;
  }
  UnhookControl();
  if (GTK_IS_BUTTON(widget) && !GTK_IS_CHECK_BUTTON(widget)) {
    clicked_id = g_signal_connect(widget, "clicked", G_CALLBACK(OnButtonClicked), impl);
  } else if (GTK_IS_ENTRY(widget)) {
    changed_id = g_signal_connect(widget, "changed", G_CALLBACK(OnEntryChanged), impl);
    activate_id = g_signal_connect(widget, "activate", G_CALLBACK(OnEntryActivate), impl);
  } else if (text_view) {
    hooked_buffer = gtk_text_view_get_buffer(text_view);
    if (hooked_buffer) {
      buffer_changed_id =
          g_signal_connect(hooked_buffer, "changed", G_CALLBACK(OnBufferChanged), impl);
    }
  }
  GtkWidget* focusable = FocusWidget();
  if (focusable && gtk_widget_get_can_focus(focusable)) {
#if NATIVEAPI_GTK4
    focus_controller = gtk_event_controller_focus_new();
    focus_in_id = g_signal_connect(focus_controller, "enter", G_CALLBACK(OnFocusEnter), impl);
    focus_out_id = g_signal_connect(focus_controller, "leave", G_CALLBACK(OnFocusLeave), impl);
    focus_controller_widget = focusable;
    gtk_widget_add_controller(focusable, focus_controller);
#else
    focus_in_id = g_signal_connect(focusable, "focus-in-event", G_CALLBACK(OnFocusIn), impl);
    focus_out_id = g_signal_connect(focusable, "focus-out-event", G_CALLBACK(OnFocusOut), impl);
#endif
  }
#if NATIVEAPI_GTK4
  auto attach_ctrl = [&](GtkEventController* ctrl, bool capture) {
    if (capture) gtk_event_controller_set_propagation_phase(ctrl, GTK_PHASE_CAPTURE);
    gtk_widget_add_controller(widget, ctrl);
  };
  input_controller_widget = widget;
  // Capture phase ensures root hostView observes pointer presses/releases
  // even when child GtkScrolledWindow/GtkEntry/GtkButton claim the bubble phase.
  click_gesture = gtk_gesture_click_new();
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click_gesture), 0);
  g_signal_connect(click_gesture, "pressed", G_CALLBACK(OnClickPressed), impl);
  g_signal_connect(click_gesture, "released", G_CALLBACK(OnClickReleased), impl);
  g_signal_connect(click_gesture, "cancel", G_CALLBACK(OnClickCancel), impl);
  attach_ctrl(GTK_EVENT_CONTROLLER(click_gesture), impl->is_root);

  long_press_gesture = gtk_gesture_long_press_new();
  gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(long_press_gesture), TRUE);
  g_signal_connect(long_press_gesture, "pressed", G_CALLBACK(OnLongPressPressed), impl);
  attach_ctrl(GTK_EVENT_CONTROLLER(long_press_gesture), impl->is_root);

  // Observe touch drags passively so DragGesture receives Move events on touchscreens.
  touch_drag_gesture = gtk_gesture_drag_new();
  gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(touch_drag_gesture), TRUE);
  g_signal_connect(touch_drag_gesture, "drag-update", G_CALLBACK(OnTouchDragUpdate), impl);
  attach_ctrl(GTK_EVENT_CONTROLLER(touch_drag_gesture), impl->is_root);

  motion_controller = gtk_event_controller_motion_new();
  g_signal_connect(motion_controller, "enter", G_CALLBACK(OnMotionEnter), impl);
  g_signal_connect(motion_controller, "motion", G_CALLBACK(OnMotionMove), impl);
  g_signal_connect(motion_controller, "leave", G_CALLBACK(OnMotionLeave), impl);
  attach_ctrl(motion_controller, false);

  scroll_controller = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
  g_signal_connect(scroll_controller, "scroll", G_CALLBACK(OnScroll), impl);
  attach_ctrl(scroll_controller, false);

  SyncKeyControllerTarget();
#else
  gtk_widget_add_events(widget, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                                    GDK_POINTER_MOTION_MASK | GDK_ENTER_NOTIFY_MASK |
                                    GDK_LEAVE_NOTIFY_MASK | GDK_SCROLL_MASK |
                                    GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK);
  button_press_id = g_signal_connect(widget, "button-press-event", G_CALLBACK(OnButtonPress), impl);
  button_release_id =
      g_signal_connect(widget, "button-release-event", G_CALLBACK(OnButtonRelease), impl);
  motion_notify_id =
      g_signal_connect(widget, "motion-notify-event", G_CALLBACK(OnMotionNotify), impl);
  enter_notify_id = g_signal_connect(widget, "enter-notify-event", G_CALLBACK(OnEnterNotify), impl);
  leave_notify_id = g_signal_connect(widget, "leave-notify-event", G_CALLBACK(OnLeaveNotify), impl);
  scroll_event_id = g_signal_connect(widget, "scroll-event", G_CALLBACK(OnScrollEvent), impl);
  key_press_id = g_signal_connect(widget, "key-press-event", G_CALLBACK(OnKeyPressEvent), impl);
  key_release_id =
      g_signal_connect(widget, "key-release-event", G_CALLBACK(OnKeyReleaseEvent), impl);
  grab_broken_id =
      g_signal_connect(widget, "grab-broken-event", G_CALLBACK(OnGrabBroken), impl);
#endif
}

void View::Impl::Platform::InstallStateTrackers() {
  RemoveStateTrackers();
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return;
  }
  state_flags_changed_id =
      g_signal_connect(widget, "state-flags-changed", G_CALLBACK(OnStateFlagsChanged), impl);
  unmap_id = g_signal_connect(widget, "unmap", G_CALLBACK(OnWidgetUnmap), impl);
#if NATIVEAPI_GTK4
  hierarchy_id =
      g_signal_connect(widget, "notify::root", G_CALLBACK(OnWidgetRootChanged), impl);
#else
  hierarchy_id =
      g_signal_connect(widget, "hierarchy-changed", G_CALLBACK(OnWidgetHierarchyChanged), impl);
#endif
  if (GtkWidget* inner = FindInnerPickerButton(widget)) {
    inner_state_widget = inner;
    g_object_add_weak_pointer(G_OBJECT(inner_state_widget),
                              reinterpret_cast<gpointer*>(&inner_state_widget));
    inner_state_flags_changed_id = g_signal_connect(inner, "state-flags-changed",
                                                    G_CALLBACK(OnStateFlagsChanged), impl);
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_BUTTON(widget) || GTK_IS_CHECK_BUTTON(widget) || GTK_IS_SWITCH(widget) ||
      GTK_IS_DROP_DOWN(widget)) {
    state_tracker_widget = widget;
    state_click_gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(state_click_gesture), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(state_click_gesture),
                                               GTK_PHASE_CAPTURE);
    g_signal_connect(state_click_gesture, "pressed", G_CALLBACK(OnStateClickPressed), impl);
    g_signal_connect(state_click_gesture, "released", G_CALLBACK(OnStateClickReleased), impl);
    g_signal_connect(state_click_gesture, "cancel", G_CALLBACK(OnStateClickCancel), impl);
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(state_click_gesture));

    state_motion_controller = gtk_event_controller_motion_new();
    gtk_event_controller_set_propagation_phase(state_motion_controller, GTK_PHASE_CAPTURE);
    g_signal_connect(state_motion_controller, "enter", G_CALLBACK(OnStateMotionEnter), impl);
    g_signal_connect(state_motion_controller, "motion", G_CALLBACK(OnStateMotionMove), impl);
    g_signal_connect(state_motion_controller, "leave", G_CALLBACK(OnStateMotionLeave), impl);
    gtk_widget_add_controller(widget, state_motion_controller);
  }
#endif
}

void View::Impl::Platform::RemoveStateTrackers() {
  if (widget && GTK_IS_WIDGET(widget)) {
    DisconnectSignal(widget, state_flags_changed_id);
    DisconnectSignal(widget, unmap_id);
    DisconnectSignal(widget, hierarchy_id);
  } else {
    state_flags_changed_id = unmap_id = hierarchy_id = 0;
  }
  if (inner_state_widget) {
    if (GTK_IS_WIDGET(inner_state_widget)) {
      DisconnectSignal(inner_state_widget, inner_state_flags_changed_id);
      g_object_remove_weak_pointer(G_OBJECT(inner_state_widget),
                                   reinterpret_cast<gpointer*>(&inner_state_widget));
    } else {
      inner_state_flags_changed_id = 0;
    }
    inner_state_widget = nullptr;
  } else {
    inner_state_flags_changed_id = 0;
  }
#if NATIVEAPI_GTK4
  if (state_tracker_widget && GTK_IS_WIDGET(state_tracker_widget)) {
    if (state_click_gesture && GTK_IS_EVENT_CONTROLLER(state_click_gesture)) {
      gtk_widget_remove_controller(state_tracker_widget, GTK_EVENT_CONTROLLER(state_click_gesture));
    }
    if (state_motion_controller && GTK_IS_EVENT_CONTROLLER(state_motion_controller)) {
      gtk_widget_remove_controller(state_tracker_widget, state_motion_controller);
    }
  }
  state_click_gesture = nullptr;
  state_motion_controller = nullptr;
  state_tracker_widget = nullptr;
#endif
  state_hovered = false;
  state_pressed = false;
  state_press_tracking = false;
}

void View::Impl::Platform::RemoveWindowObservers() {
  if (observed_window) {
    if (G_IS_OBJECT(observed_window)) {
      DisconnectSignal(observed_window, window_active_id);
      DisconnectSignal(observed_window, window_focus_id);
      g_object_remove_weak_pointer(G_OBJECT(observed_window),
                                   reinterpret_cast<gpointer*>(&observed_window));
    } else {
      window_active_id = 0;
      window_focus_id = 0;
    }
    observed_window = nullptr;
  } else {
    window_active_id = 0;
    window_focus_id = 0;
  }
  last_window_active = false;
}

void View::Impl::Platform::UpdateWindowObservers() {
  GtkWidget* top = (listening && widget) ? ToplevelWindowOf(widget) : nullptr;
#if NATIVEAPI_GTK4
  if (listening && impl && impl->is_root) {
    SyncKeyControllerTarget();
  }
#endif
  if (top == observed_window) {
    return;
  }
  RemoveWindowObservers();
  if (!top || !GTK_IS_WINDOW(top)) {
    return;
  }
  observed_window = top;
  g_object_add_weak_pointer(G_OBJECT(observed_window),
                            reinterpret_cast<gpointer*>(&observed_window));
  last_window_active = gtk_window_is_active(GTK_WINDOW(top)) != FALSE;
  window_active_id =
      g_signal_connect(top, "notify::is-active", G_CALLBACK(OnWindowIsActiveChanged), impl);
  window_focus_id =
      g_signal_connect(top, "notify::focus-widget", G_CALLBACK(OnWindowFocusWidgetChanged), impl);
}

#if NATIVEAPI_GTK4
void View::Impl::Platform::DetachKeyController() {
  GtkEventController* controller = key_controller;
  GtkWidget* target = key_controller_widget;
  if (key_controller) {
    g_object_remove_weak_pointer(G_OBJECT(key_controller),
                                 reinterpret_cast<gpointer*>(&key_controller));
    key_controller = nullptr;
  }
  if (key_controller_widget) {
    g_object_remove_weak_pointer(G_OBJECT(key_controller_widget),
                                 reinterpret_cast<gpointer*>(&key_controller_widget));
    key_controller_widget = nullptr;
  }
  if (target && GTK_IS_WIDGET(target) && controller && GTK_IS_EVENT_CONTROLLER(controller)) {
    gtk_widget_remove_controller(target, controller);
  }
}

void View::Impl::Platform::SyncKeyControllerTarget() {
  if (!listening || !widget || !GTK_IS_WIDGET(widget)) {
    DetachKeyController();
    return;
  }
  GtkWidget* desired = widget;
  if (impl && impl->is_root) {
    if (GtkWidget* top = ToplevelWindowOf(widget); top && GTK_IS_WIDGET(top)) {
      desired = top;
    }
  }
  if (key_controller && key_controller_widget == desired) {
    return;
  }
  DetachKeyController();
  key_controller = gtk_event_controller_key_new();
  g_object_add_weak_pointer(G_OBJECT(key_controller),
                            reinterpret_cast<gpointer*>(&key_controller));
  g_signal_connect(key_controller, "key-pressed", G_CALLBACK(OnKeyPressed), impl);
  g_signal_connect(key_controller, "key-released", G_CALLBACK(OnKeyReleased), impl);
  gtk_event_controller_set_propagation_phase(key_controller, GTK_PHASE_CAPTURE);
  key_controller_widget = desired;
  g_object_add_weak_pointer(G_OBJECT(key_controller_widget),
                            reinterpret_cast<gpointer*>(&key_controller_widget));
  gtk_widget_add_controller(key_controller_widget, key_controller);
}
#endif

void View::Impl::Platform::UnhookControl() {
  if (widget && GTK_IS_WIDGET(widget)) {
    for (gulong* id : {&clicked_id, &changed_id, &activate_id,
#if !NATIVEAPI_GTK4
                       &button_press_id, &button_release_id, &motion_notify_id, &enter_notify_id,
                       &leave_notify_id, &grab_broken_id, &scroll_event_id, &key_press_id,
                       &key_release_id,
#endif
         }) {
      DisconnectSignal(widget, *id);
    }
  } else {
    clicked_id = changed_id = activate_id = 0;
#if !NATIVEAPI_GTK4
    button_press_id = button_release_id = motion_notify_id = enter_notify_id = leave_notify_id =
        grab_broken_id = scroll_event_id = key_press_id = key_release_id = 0;
#endif
  }
#if NATIVEAPI_GTK4
  if (input_controller_widget && GTK_IS_WIDGET(input_controller_widget)) {
    GtkEventController* ctrls[] = {
        click_gesture ? GTK_EVENT_CONTROLLER(click_gesture) : nullptr,
        long_press_gesture ? GTK_EVENT_CONTROLLER(long_press_gesture) : nullptr,
        touch_drag_gesture ? GTK_EVENT_CONTROLLER(touch_drag_gesture) : nullptr,
        motion_controller,
        scroll_controller,
    };
    for (GtkEventController* ctrl : ctrls) {
      if (ctrl && GTK_IS_EVENT_CONTROLLER(ctrl)) {
        gtk_widget_remove_controller(input_controller_widget, ctrl);
      }
    }
  }
  DetachKeyController();
  click_gesture = long_press_gesture = touch_drag_gesture = nullptr;
  motion_controller = scroll_controller = nullptr;
  input_controller_widget = nullptr;
#endif
  if (hooked_buffer && G_IS_OBJECT(hooked_buffer)) {
    DisconnectSignal(hooked_buffer, buffer_changed_id);
  } else {
    buffer_changed_id = 0;
  }
  hooked_buffer = nullptr;
#if NATIVEAPI_GTK4
  if (focus_controller && G_IS_OBJECT(focus_controller)) {
    DisconnectSignal(focus_controller, focus_in_id);
    DisconnectSignal(focus_controller, focus_out_id);
  } else {
    focus_in_id = focus_out_id = 0;
  }
  if (focus_controller && focus_controller_widget && GTK_IS_WIDGET(focus_controller_widget) &&
      GTK_IS_EVENT_CONTROLLER(focus_controller)) {
    gtk_widget_remove_controller(focus_controller_widget, focus_controller);
  }
  focus_controller = nullptr;
  focus_controller_widget = nullptr;
#else
  if (GtkWidget* focusable = FocusWidget(); focusable && GTK_IS_WIDGET(focusable)) {
    DisconnectSignal(focusable, focus_in_id);
    DisconnectSignal(focusable, focus_out_id);
  } else {
    focus_in_id = focus_out_id = 0;
  }
#endif
}

void View::Impl::Platform::ApplyCss(bool affects_layout) {
  if (View::IsUpdating() && !g_flushing_css) {
    css_dirty = true;
    if (affects_layout) {
      css_needs_resize = true;
    }
    EnsurePendingCssQueue().insert(this);
    return;
  }
  if (css_dirty) {
    if (g_pending_css) {
      g_pending_css->erase(this);
    }
    css_dirty = false;
    css_needs_resize = false;
  }
  ApplyCssNow();
}

void View::Impl::Platform::FlushCss() {
  if (!css_dirty) {
    return;
  }
  if (g_pending_css) {
    g_pending_css->erase(this);
  }
  css_dirty = false;
  css_needs_resize = false;
  ApplyCssNow();
}

void View::Impl::Platform::ApplyCssNow() {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return;
  }
#if !NATIVEAPI_GTK4
  if (gtk_widget_in_destruction(widget)) {
    return;
  }
#endif
  GtkWidget* target = StyleWidget();
  if (!target || !GTK_IS_WIDGET(target)) {
    return;
  }
#if !NATIVEAPI_GTK4
  if (gtk_widget_in_destruction(target)) {
    return;
  }
#endif
  GtkWidget* ph_target = placeholder_label ? GTK_WIDGET(placeholder_label) : nullptr;
  if (ph_target && !GTK_IS_WIDGET(ph_target)) {
    ph_target = nullptr;
  }

  auto append_px = [](std::string& dst, const char* prop, double val) {
    dst += prop;
    AppendDouble(dst, val);
    dst += "px; ";
  };
  auto append_color = [](std::string& dst, const char* prop, Color c, const char* tail = "; ") {
    dst += prop;
    AppendCssRgba(dst, c);
    dst += tail;
  };

  std::string font_declarations;
  if (impl->font_size > 0.0) append_px(font_declarations, "font-size: ", impl->font_size);
  if (impl->font_family) {
    const std::string normalized_family = NormalizeLinuxFontFamily(*impl->font_family);
    if (!normalized_family.empty()) {
      if (normalized_family == "monospace" || normalized_family == "sans-serif" ||
          normalized_family == "serif") {
        font_declarations += "font-family: " + normalized_family + "; ";
      } else {
        MeasureTextCache& cache = GetMeasureTextCache();
        cache.SyncFontEpoch();
        PangoContext* pctx = gtk_widget_get_pango_context(target);
        PangoFontMap* pmap = pctx ? pango_context_get_font_map(pctx) : nullptr;
        if (!pmap) pmap = pango_cairo_font_map_get_default();
        // Omit CSS family override when an explicit font is not installed so
        // GTK rendering falls back to the theme default font consistently with
        // MeasureText(), MeasureFontMetrics(), and FontManager::ResolveFont().
        if (!pmap || FontMapHasFamilyCached(cache, pmap, normalized_family)) {
          font_declarations += "font-family: \"";
          AppendEscapedCssString(font_declarations, normalized_family);
          font_declarations += "\"; ";
        }
      }
    }
  }
  if (impl->font_weight > 0) {
    font_declarations +=
        "font-weight: " + std::to_string(std::clamp(impl->font_weight, 100, 900)) + "; ";
  }

  std::string declarations;
  declarations.reserve(font_declarations.size() + 128);
  declarations += font_declarations;
#if defined(NATIVEAPI_LINUX_GTK4)
  // Pango maps both extra-bold and black to the same bold face in a
  // two-weight family. Reinforce antialiased edges with extra passes at
  // the same origin, without widening advances or moving the baseline.
  if (GTK_IS_LABEL(target) && impl->font_weight >= 800 && impl->font_family &&
      impl->text_runs.empty()) {
    const auto& family = *impl->font_family;
    const auto caps = FontManager::GetInstance().GetFamilyCapabilities(family);
    if (caps.is_available && caps.resolved_family == family && caps.max_weight == 700 &&
        caps.weight_matching_mode == FontWeightMatchingMode::DiscreteFaces) {
      // Light foregrounds need more edge coverage on dark surfaces. Only
      // adapt to an explicit color. Reading the widget's computed color here
      // would pick up a stale override when the label is reused.
      const auto& color = impl->text_color;
      const bool light = color.a != 0 && 0.2126 * color.r + 0.7152 * color.g + 0.0722 * color.b >= 192;
      declarations += "text-shadow: ";
      if (light) declarations += "0 0 currentColor, ";
      if (impl->font_weight >= 900) {
        declarations += "0 0 currentColor; ";
      } else {
        declarations += light ? "0 0 alpha(currentColor, 0.9); "
                              : "0 0 alpha(currentColor, 0.97); ";
      }
    }
  }
#endif
  if (impl->text_color.a != 0) append_color(declarations, "color: ", impl->text_color);
  const bool unbordered_field =
      !impl->bordered && ((widget && GTK_IS_ENTRY(widget)) || text_view != nullptr);
  if (unbordered_field) {
    declarations +=
        "border: none; box-shadow: none; outline: none; padding: 0; min-height: 0; min-width: 0; ";
  }
  // GTK 4 GtkDrawingArea renders CSS box background/border/radius BEFORE
  // draw_func; CanvasView paints its own fills & strokes.
  const bool is_drawing_area = GTK_IS_DRAWING_AREA(target);
  const bool is_switch = GTK_IS_SWITCH(target);
  const bool has_border =
      !is_drawing_area && impl->border_width > 0.0 && impl->border_color.a != 0;
  const int64_t border_width_cpx =
      has_border ? static_cast<int64_t>(std::llround(impl->border_width * 100.0)) : 0;
  std::string switch_checked_css;
  if (!is_drawing_area) {
    if (is_switch) {
      if (background_color.a != 0) {
        const gchar* name = gtk_widget_get_name(target);
        switch_checked_css.reserve(96);
        switch_checked_css.push_back('#');
        if (name) switch_checked_css += name;
        append_color(switch_checked_css, ":checked { background-color: ", background_color,
                     "; background-image: none; }");
      }
    } else if (background_color.a != 0) {
      // Themes paint buttons and entries with a gradient image; drop it or the colour never shows.
      append_color(declarations, "background-color: ", background_color,
                   "; background-image: none; ");
    } else if (unbordered_field) {
      declarations += "background-color: transparent; background-image: none; ";
    }
    if (has_border) {
      declarations += "border: ";
      AppendDouble(declarations, impl->border_width);
      append_color(declarations, "px solid ", impl->border_color);
    }
    if (impl->corner_radius > 0.0) append_px(declarations, "border-radius: ", impl->corner_radius);
  }
#if NATIVEAPI_GTK4
  bool needs_shadow_realize_refresh = false;
#endif
  if (impl->has_shadow && impl->shadow_color.a != 0 &&
      (background_color.a != 0 || impl->corner_radius > 0.0)) {
    Color effective_shadow_color = impl->shadow_color;
#if NATIVEAPI_GTK4
    const double css_blur = std::round(impl->shadow_radius * 100.0) / 100.0;
    effective_shadow_color = linux_gtk::AdjustBlurredBoxShadowColor(
        target, impl->shadow_color, css_blur, &needs_shadow_realize_refresh);
#endif
    declarations += "box-shadow: ";
    AppendDouble(declarations, impl->shadow_offset_x);
    declarations += "px ";
    AppendDouble(declarations, impl->shadow_offset_y);
    declarations += "px ";
    AppendDouble(declarations, impl->shadow_radius);
    append_color(declarations, "px ", effective_shadow_color);
  }
#if NATIVEAPI_GTK4
  SyncShadowRealizeHook(*this, target, needs_shadow_realize_refresh);
#endif
#if NATIVEAPI_GTK4
  if (impl->scale_x != 1.0 || impl->scale_y != 1.0 || impl->rotation_degrees != 0.0) {
    // CSS applies transform functions right-to-left: `rotate(...) scale(...)`
    // scales first along local axes and then rotates clockwise around centre,
    // matching CoreAnimation CATransform3D, WinUI 3 CompositeTransform, and ArkUI.
    declarations += "transform: rotate(";
    AppendDouble(declarations, impl->rotation_degrees);
    declarations += "deg) scale(";
    AppendDouble(declarations, impl->scale_x);
    declarations += ", ";
    AppendDouble(declarations, impl->scale_y);
    declarations += "); ";
  }
#endif
  std::string css;
  if (!declarations.empty()) {
    const gchar* name = gtk_widget_get_name(target);
    const char* name_str = name ? name : "";
    css.reserve(declarations.size() + 64);
    // "<name> text" reaches the text node a GtkTextView draws its contents in.
    css += '#';
    css += name_str;
    css += ", #";
    css += name_str;
    css += " text { " + declarations + "}";
  }
  if (!switch_checked_css.empty()) {
    if (!css.empty()) css.push_back(' ');
    css += switch_checked_css;
  }
  if (ph_target && !font_declarations.empty()) {
    if (!css.empty()) css.push_back(' ');
    css += "label.dim-label { " + font_declarations +
           "background-color: transparent; background-image: none; }";
  }

  if (auto editor = impl->editor) {
    append_color(css, " textview text selection { background-color: ", editor->selection_color,
                 "; }");
    append_color(css, " label.dim-label { opacity: 1; color: ", editor->placeholder_color, "; }");
#if NATIVEAPI_GTK4
    if (editor->line_height > 0) {
      css += " textview text { line-height: " + std::to_string(editor->line_height) + "px; }";
    }
#endif
  }
  if (css.empty() && !css_provider) {
    last_css.clear();
    last_font_css.clear();
    last_unbordered_field = false;
    last_has_border = false;
    last_border_width_cpx = 0;
    return;
  }

  if (!css_provider) css_provider = gtk_css_provider_new();
  bool provider_reattached = false;
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  auto reattach_provider = [&](GtkWidget*& slot, GtkWidget* next) {
    if (slot == next) return;
    if (slot && GTK_IS_WIDGET(slot)) {
      gtk_style_context_remove_provider(gtk_widget_get_style_context(slot),
                                        GTK_STYLE_PROVIDER(css_provider));
    }
    if (next) {
      gtk_style_context_add_provider(gtk_widget_get_style_context(next),
                                     GTK_STYLE_PROVIDER(css_provider),
                                     GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    slot = next;
    provider_reattached = true;
  };
  reattach_provider(css_widget, target);
  reattach_provider(placeholder_css_widget, ph_target);
  G_GNUC_END_IGNORE_DEPRECATIONS

  const bool css_changed = (css != last_css);
  const bool layout_css_changed =
      (font_declarations != last_font_css) || (unbordered_field != last_unbordered_field) ||
      (has_border != last_has_border) || (border_width_cpx != last_border_width_cpx);
  const bool has_layout_css = !font_declarations.empty() || unbordered_field || has_border;

  if (css_changed) {
#if NATIVEAPI_GTK4
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_css_provider_load_from_data(css_provider, css.c_str(), -1);
    G_GNUC_END_IGNORE_DEPRECATIONS
#else
    GError* error = nullptr;
    if (!gtk_css_provider_load_from_data(css_provider, css.c_str(), -1, &error)) {
      NATIVEAPI_LOG_WARN("View",
                         "gtk_css_provider_load_from_data failed: "
                             << (error ? error->message : "unknown"));
      g_clear_error(&error);
    }
#endif
    last_css = std::move(css);
    last_font_css = std::move(font_declarations);
    last_unbordered_field = unbordered_field;
    last_has_border = has_border;
    last_border_width_cpx = border_width_cpx;
  }

  if (!css_changed && !(provider_reattached && !last_css.empty())) {
    return;
  }

  const bool should_resize = layout_css_changed || (provider_reattached && has_layout_css);
  if (should_resize) {
    if (GTK_IS_LABEL(widget) && impl->line_limit > 0) {
      SyncLabelDisplay();
    }
    gtk_widget_queue_resize(target);
    if (ph_target) {
      gtk_widget_queue_resize(ph_target);
    }
  } else {
    gtk_widget_queue_draw(target);
    if (widget != target) {
      gtk_widget_queue_draw(widget);
    }
    if (ph_target) {
      gtk_widget_queue_draw(ph_target);
    }
  }
}

void View::Impl::Platform::ScaleImage(int width, int height) {
#if NATIVEAPI_GTK4
  if (!widget || !GTK_IS_PICTURE(widget)) {
    return;
  }
  if (!pixbuf) {
    gtk_picture_set_paintable(GTK_PICTURE(widget), nullptr);
    scaled_width = 0;
    scaled_height = 0;
    return;
  }
  const int source_width = gdk_pixbuf_get_width(pixbuf);
  const int source_height = gdk_pixbuf_get_height(pixbuf);
  if (source_width == scaled_width && source_height == scaled_height &&
      gtk_picture_get_paintable(GTK_PICTURE(widget)) != nullptr) {
    return;
  }
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  GdkTexture* texture = gdk_texture_new_for_pixbuf(pixbuf);
  G_GNUC_END_IGNORE_DEPRECATIONS
  if (texture) {
    gtk_picture_set_paintable(GTK_PICTURE(widget), GDK_PAINTABLE(texture));
    g_object_unref(texture);
  }
  scaled_width = source_width;
  scaled_height = source_height;
  (void)width;
  (void)height;
#else
  if (!widget || !GTK_IS_IMAGE(widget)) {
    return;
  }
  if (!pixbuf) {
    gtk_image_clear(GTK_IMAGE(widget));
    scaled_width = 0;
    scaled_height = 0;
    return;
  }
  const int source_width = gdk_pixbuf_get_width(pixbuf);
  const int source_height = gdk_pixbuf_get_height(pixbuf);
  int target_width = source_width;
  int target_height = source_height;
  if (width > 0 && height > 0 && source_width > 0 && source_height > 0) {
    const double scale = std::min(width / static_cast<double>(source_width),
                                  height / static_cast<double>(source_height));
    target_width = std::max(1, static_cast<int>(std::lround(source_width * scale)));
    target_height = std::max(1, static_cast<int>(std::lround(source_height * scale)));
  }
  if (target_width == scaled_width && target_height == scaled_height &&
      gtk_image_get_pixbuf(GTK_IMAGE(widget)) != nullptr) {
    return;
  }
  if (target_width == source_width && target_height == source_height) {
    gtk_image_set_from_pixbuf(GTK_IMAGE(widget), pixbuf);
  } else {
    GdkPixbuf* scaled =
        gdk_pixbuf_scale_simple(pixbuf, target_width, target_height, GDK_INTERP_BILINEAR);
    if (!scaled) {
      NATIVEAPI_LOG_WARN("View",
                         "gdk_pixbuf_scale_simple failed for " << target_width << "x"
                                                               << target_height);
      return;
    }
    gtk_image_set_from_pixbuf(GTK_IMAGE(widget), scaled);
    g_object_unref(scaled);
  }
  scaled_width = target_width;
  scaled_height = target_height;
#endif
}

void View::Impl::Platform::SyncPlaceholderVisibility() {
  if (!placeholder_label || !text_view) {
    return;
  }
  const bool has_placeholder = impl->placeholder.has_value() && !impl->placeholder->empty();
  const bool empty_text = ReadWidgetText(nullptr, text_view).empty();
  gtk_label_set_text(placeholder_label, has_placeholder ? impl->placeholder->c_str() : "");
  gtk_widget_set_visible(GTK_WIDGET(placeholder_label),
                         (has_placeholder && empty_text && (!impl->editor || !impl->editor->composing)) ? TRUE : FALSE);
}

void View::Impl::Platform::ReplaceWidget(GtkWidget* replacement,
                                         GtkTextView* replacement_text_view,
                                         GtkLabel* replacement_placeholder) {
  if (!replacement || replacement == widget) {
    return;
  }
  GtkWidget* old = widget;
  const bool had_focus = old && FocusWidget() && gtk_widget_is_focus(FocusWidget());
#if NATIVEAPI_GTK4
  const bool had_size_allocate = resize_map_id != 0 || impl->is_root;
  DisconnectResize(*this);
#else
  const bool had_size_allocate = size_allocate_id != 0;
  if (old) {
    DisconnectSignal(old, size_allocate_id);
  }
#endif
  DetachPlaceholderAndRelayout(*this);
  RemoveWindowObservers();
  RemoveStateTrackers();
  UnhookControl();
  DetachCssProviders(*this);
  g_object_ref_sink(replacement);

  if (old) {
    // Carry over what the shared half and the caller set on the old widget.
    int request_width = -1;
    int request_height = -1;
    gtk_widget_get_size_request(old, &request_width, &request_height);
    gtk_widget_set_size_request(replacement, request_width, request_height);
    gtk_widget_set_sensitive(replacement, gtk_widget_get_sensitive(old));
    gtk_widget_set_visible(replacement, gtk_widget_get_visible(old));
#if NATIVEAPI_GTK4
    const char* tooltip = gtk_widget_get_tooltip_text(old);
    gtk_widget_set_tooltip_text(replacement, tooltip);
#else
    gchar* tooltip = gtk_widget_get_tooltip_text(old);
    gtk_widget_set_tooltip_text(replacement, tooltip);
    g_free(tooltip);
#endif
    const gchar* name = gtk_widget_get_name(old);
    gtk_widget_set_name(replacement, name);
    if (replacement_text_view) {
      gtk_widget_set_name(GTK_WIDGET(replacement_text_view), name);
    }

    GtkWidget* parent = gtk_widget_get_parent(old);
    if (parent && GTK_IS_FIXED(parent)) {
      int x = 0;
      int y = 0;
      GetFixedPosition(old, &x, &y);
      gtk_fixed_put(GTK_FIXED(parent), replacement, x, y);
      // Keep the z-order: whatever drew above the old widget goes back above
      // the replacement, which gtk_fixed_put has just appended.
#if NATIVEAPI_GTK4
      // O(1) sibling reorder in GTK 4 without unparenting trailing siblings.
      gtk_widget_insert_before(replacement, parent, old);
      RemoveFromParent(parent, old);
#else
      GList* children = gtk_container_get_children(GTK_CONTAINER(parent));
      bool after_old = false;
      for (GList* it = children; it; it = it->next) {
        GtkWidget* sibling = GTK_WIDGET(it->data);
        if (sibling == old) {
          after_old = true;
        } else if (after_old && sibling != replacement) {
          MoveToEnd(parent, sibling);
        }
      }
      g_list_free(children);
      gtk_container_remove(GTK_CONTAINER(parent), old);
#endif
    }
  }

  widget = replacement;
  text_view = replacement_text_view;
  placeholder_label = replacement_placeholder;
  if (text_view && placeholder_label) {
    placeholder_buffer = gtk_text_view_get_buffer(text_view);
    if (placeholder_buffer) {
      placeholder_buffer_changed_id = g_signal_connect(
          placeholder_buffer, "changed", G_CALLBACK(OnPlaceholderBufferChanged), this);
    }
    SyncPlaceholderVisibility();
  }
  impl->native = replacement;
  if (old) {
    g_object_unref(old);
  }
  if (impl->accessibility_label) {
    impl->SetNativeAccessibilityLabel(impl->accessibility_label);
  }
  if (css_provider || css_dirty || !impl->bordered || impl->font_size > 0.0 ||
      impl->font_weight > 0 || impl->font_family.has_value()) {
    ApplyCss(true);
  }
  if (had_size_allocate) {
    impl->ObserveNativeResize(true);
  }
  if (had_focus) {
    GtkWidget* focusable = FocusWidget();
    if (focusable && gtk_widget_get_can_focus(focusable)) {
      gtk_widget_grab_focus(focusable);
    }
  }
  if (impl->owned) {
    InstallStateTrackers();
  }
  HookControl();
  UpdateWindowObservers();
}

// ---------------------------------------------------------------------------
// Impl: construction and the platform seam
// ---------------------------------------------------------------------------

View::Impl::Impl(View* owner, void* native, bool owned)
    : owner(owner),
      native(native),
      owned(owned),
      requested_backend(View::GetDefaultBackend()),
      id(IdAllocator::Allocate<View>()) {
  if (!this->native && owned) {
    this->native = CreateNativeContainer();
  }
  GtkWidget* widget = nullptr;
  if (this->native && GTK_IS_WIDGET(this->native)) {
    widget = static_cast<GtkWidget*>(this->native);
  } else {
    this->native = nullptr;
  }
  platform = std::make_unique<Platform>(this, widget, owned);
}

View::Impl::~Impl() {
  if (platform && platform->widget && owned) {
    // Subviews that outlive this view must keep a usable widget: detach them
    // before the container goes, since a GtkContainer destroys whatever it
    // still holds when it is finalized.
    for (const auto& subview : subviews) {
      if (subview && subview->pimpl_) {
        RemoveNativeSubview(*subview->pimpl_);
      }
    }
    GtkWidget* parent = gtk_widget_get_parent(platform->widget);
    if (parent) {
      RemoveFromParent(parent, platform->widget);
    }
  }
  platform.reset();
  native = nullptr;
}

void* View::Impl::CreateNativeContainer() {
#if NATIVEAPI_GTK4
  GtkWidget* fixed = MakeNativeApiFixed();
#else
  GtkWidget* fixed = gtk_fixed_new();
#endif
  if (!fixed) {
    return nullptr;
  }
  g_object_ref_sink(fixed);
  gtk_widget_set_visible(fixed, TRUE);
  return fixed;
}

void View::Impl::Platform::RefreshForScaleChangeRecursive() {
  if (widget && GTK_IS_WIDGET(widget)) {
    if (GTK_IS_LABEL(widget)) {
      last_label_clamp_width = -1;
      SyncLabelDisplay();
    } else if (GTK_IS_DRAWING_AREA(widget)) {
      gtk_widget_queue_draw(widget);
    }
#if !NATIVEAPI_GTK4
    if (GTK_IS_IMAGE(widget) && pixbuf && scaled_width > 0 && scaled_height > 0) {
      const int w = scaled_width;
      const int h = scaled_height;
      scaled_width = 0;
      scaled_height = 0;
      ScaleImage(w, h);
    }
#endif
    gtk_widget_queue_resize(widget);
  }
  for (const auto& subview : impl->subviews) {
    if (subview && subview->pimpl_ && subview->pimpl_->platform) {
      subview->pimpl_->platform->RefreshForScaleChangeRecursive();
    }
  }
}

void View::Impl::SetNativeFrame(Rectangle frame) {
  GtkWidget* widget = platform->widget;
  if (!widget || is_root) {
    return;
  }
  // Edge-snap in logical space using consistent half-up rounding so adjacent
  // rectangles share exact boundaries with zero 1-pixel gaps or overlaps.
  const auto snapped = pixel_rounding::SnapRectToPixels(frame, 1.0);
  const int x = static_cast<int>(snapped.left);
  const int y = static_cast<int>(snapped.top);
  const bool is_canvas = GTK_IS_DRAWING_AREA(widget) != FALSE;
  int width = static_cast<int>(snapped.Width());
  int height = static_cast<int>(snapped.Height());
  if (is_canvas) {
    if (frame.width > 0.0 && width == 0) width = 1;
    if (frame.height > 0.0 && height == 0) height = 1;
  }
  GtkWidget* parent = gtk_widget_get_parent(widget);
  if (parent && GTK_IS_FIXED(parent)) {
#if NATIVEAPI_GTK4
    const int border_inset = ParentGtkFixedBorderInset(*this);
    const int fixed_x = x - border_inset;
    const int fixed_y = y - border_inset;
#else
    const int fixed_x = x;
    const int fixed_y = y;
#endif
    int cur_x = 0;
    int cur_y = 0;
    GetFixedPosition(widget, &cur_x, &cur_y);
    if (cur_x != fixed_x || cur_y != fixed_y) {
      gtk_fixed_move(GTK_FIXED(parent), widget, fixed_x, fixed_y);
    }
  }
  // GtkFixed allocates each child its minimum size, and the size request is
  // the only public way to raise that minimum. A control cannot go below its
  // own minimum, so a frame smaller than that is widened by GTK.
  int req_w = -1;
  int req_h = -1;
  gtk_widget_get_size_request(widget, &req_w, &req_h);
  const bool size_changed = (req_w != width || req_h != height);
  if (size_changed) {
    gtk_widget_set_size_request(widget, width, height);
  }
#if !NATIVEAPI_GTK4
  // GTK 3 clamps gtk_widget_set_size_request(..., 0, 0) to 1x1; track explicit
  // empty frames so view capture can report EmptyRegion accurately.
  g_object_set_data(G_OBJECT(widget), "nativeapi.empty_frame",
                    (width <= 0 || height <= 0) ? GINT_TO_POINTER(1) : nullptr);
#endif
  if (GTK_IS_LABEL(widget) && line_limit > 0 && width != platform->last_label_clamp_width) {
    platform->SyncLabelDisplay();
  }
#if NATIVEAPI_GTK4
  if (size_changed && GTK_IS_PICTURE(widget)) {
#else
  if (size_changed && GTK_IS_IMAGE(widget)) {
#endif
    platform->ScaleImage(width, height);
  }
}

Rectangle View::Impl::GetNativeFrame() const {
  GtkWidget* widget = platform->widget;
  if (!widget) {
    return Rectangle{0, 0, 0, 0};
  }
  if (is_root) {
#if NATIVEAPI_GTK4
    GtkWidget* size_widget = RootSizeWidget(widget);
    int width = gtk_widget_get_width(size_widget);
    int height = gtk_widget_get_height(size_widget);
    if (!IsAllocated(size_widget)) {
      width = 0;
      height = 0;
      GtkRoot* root = gtk_widget_get_root(widget);
      if (root && GTK_IS_WINDOW(root)) {
        gtk_window_get_default_size(GTK_WINDOW(root), &width, &height);
      }
    }
#else
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    int width = allocation.width;
    int height = allocation.height;
    if (!IsAllocated(widget)) {
      // Not laid out yet: the window's requested size is the best guess.
      width = 0;
      height = 0;
      GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
      if (toplevel && GTK_IS_WINDOW(toplevel)) {
        gtk_window_get_size(GTK_WINDOW(toplevel), &width, &height);
      }
    }
#endif
    return Rectangle{0, 0, static_cast<double>(width), static_cast<double>(height)};
  }
  int x = 0;
  int y = 0;
  GetFixedPosition(widget, &x, &y);
#if NATIVEAPI_GTK4
  const int border_inset = ParentGtkFixedBorderInset(*this);
  x += border_inset;
  y += border_inset;
#endif
  int width = -1;
  int height = -1;
  gtk_widget_get_size_request(widget, &width, &height);
  if (width < 0 || height < 0) {
#if NATIVEAPI_GTK4
    const bool allocated = IsAllocated(widget);
    if (width < 0) {
      width = allocated ? gtk_widget_get_width(widget) : 0;
    }
    if (height < 0) {
      height = allocated ? gtk_widget_get_height(widget) : 0;
    }
#else
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    const bool allocated = IsAllocated(widget);
    if (width < 0) {
      width = allocated ? allocation.width : 0;
    }
    if (height < 0) {
      height = allocated ? allocation.height : 0;
    }
#endif
  }
  return Rectangle{static_cast<double>(x), static_cast<double>(y), static_cast<double>(width),
                   static_cast<double>(height)};
}

Rectangle View::Impl::GetNativeBoundsInRoot(const Impl& root) const {
  GtkWidget* widget = platform->widget;
  GtkWidget* root_widget = root.platform ? root.platform->widget : nullptr;
#if NATIVEAPI_GTK4
  // Prefer the owning GtkWindow's content child over View::Impl::Root() so
  // views inside ScrollView/VirtualList (whose content_view has no View parent
  // pointer) still report exact window-root coordinates including scroll offsets.
  if (widget) {
    if (GtkRoot* gtk_root = gtk_widget_get_root(widget);
        gtk_root && GTK_IS_WINDOW(gtk_root)) {
      if (GtkWidget* window_child = gtk_window_get_child(GTK_WINDOW(gtk_root))) {
        root_widget = window_child;
      }
    }
  }
#else
  if (widget) {
    GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
    if (toplevel && GTK_IS_WINDOW(toplevel)) {
      if (GtkWidget* window_child = gtk_bin_get_child(GTK_BIN(toplevel))) {
        root_widget = window_child;
      }
    }
  }
#endif
  if (!widget || !root_widget) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  if (this == &root || widget == root_widget) {
    const Rectangle own = GetNativeFrame();
    return Rectangle{0.0, 0.0, own.width, own.height};
  }
#if NATIVEAPI_GTK4
#if GTK_CHECK_VERSION(4, 12, 0)
  graphene_rect_t bounds{};
  if (gtk_widget_get_realized(widget) && gtk_widget_get_realized(root_widget) &&
      IsAllocated(widget) && IsAllocated(root_widget) &&
      gtk_widget_compute_bounds(widget, root_widget, &bounds) &&
      (bounds.size.width > 0.0f || bounds.size.height > 0.0f)) {
    return Rectangle{static_cast<double>(bounds.origin.x),
                     static_cast<double>(bounds.origin.y),
                     static_cast<double>(bounds.size.width),
                     static_cast<double>(bounds.size.height)};
  }
#else
  double dest_x = 0.0;
  double dest_y = 0.0;
  if (gtk_widget_get_realized(widget) && gtk_widget_get_realized(root_widget) &&
      IsAllocated(widget) && IsAllocated(root_widget) &&
      gtk_widget_translate_coordinates(widget, root_widget, 0.0, 0.0, &dest_x, &dest_y)) {
    return Rectangle{dest_x, dest_y, static_cast<double>(gtk_widget_get_width(widget)),
                     static_cast<double>(gtk_widget_get_height(widget))};
  }
#endif
#else
  gint dest_x = 0;
  gint dest_y = 0;
  if (IsAllocated(widget) &&
      gtk_widget_translate_coordinates(widget, root_widget, 0, 0, &dest_x, &dest_y)) {
    GtkAllocation allocation;
    gtk_widget_get_allocation(widget, &allocation);
    return Rectangle{static_cast<double>(dest_x), static_cast<double>(dest_y),
                     static_cast<double>(allocation.width),
                     static_cast<double>(allocation.height)};
  }
#endif
  return AccumulateBoundsInRoot(root);
}

namespace {

bool IsLinuxGenericFamily(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "-apple-system" ||
         family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
         family == "sans" || family == "monospace" || family == "ui-monospace" ||
         family == "serif" || family == "ui-serif" || family == "Segoe UI" ||
         family == "SF Pro" || family == "SF Pro Text" || family == "SF Pro Display" ||
         family == ".AppleSystemUIFont";
}

double PangoFontSizeToLogicalPx(const PangoFontDescription* desc, PangoContext* ctx) {
  if (!desc) {
    return 0.0;
  }
  const int raw = pango_font_description_get_size(desc);
  if (raw <= 0) {
    return 0.0;
  }
  const double value = static_cast<double>(raw) / static_cast<double>(PANGO_SCALE);
  if (pango_font_description_get_size_is_absolute(desc)) {
    return value;
  }
  double dpi = ctx ? pango_cairo_context_get_resolution(ctx) : -1.0;
  if (dpi <= 0.0) {
    dpi = 96.0;
  }
  return value * dpi / 72.0;
}

void PopulatePangoFontFromResolved(PangoFont* font,
                                   PangoContext* ctx,
                                   PangoFontMap* font_map,
                                   const std::optional<std::string>& requested_family,
                                   ViewTextDiagnostics& td) {
  td.requested_font_family = requested_family.value_or("");
  if (font) {
    if (PangoFontDescription* desc = pango_font_describe(font)) {
      if (const char* fam = pango_font_description_get_family(desc); fam && *fam) {
        td.actual_font_family = fam;
        td.has_actual_font_family = true;
      }
      const int w = static_cast<int>(pango_font_description_get_weight(desc));
      if (w > 0) {
        td.actual_font_weight = w;
        td.has_actual_font_weight = true;
      }
      const double sz = PangoFontSizeToLogicalPx(desc, ctx);
      if (sz > 0.0 && std::isfinite(sz)) {
        td.actual_font_size = sz;
        td.has_actual_font_size = true;
      }
      pango_font_description_free(desc);
    }
  }
  const bool is_generic = IsLinuxGenericFamily(td.requested_font_family);
  const std::string norm_req = NormalizeLinuxFontFamily(td.requested_font_family);
  if (!is_generic && !norm_req.empty()) {
    bool fell_back = false;
    if (font_map) {
      fell_back = !FontMapHasFamilyCached(GetMeasureTextCache(), font_map, norm_req);
    }
    if (!fell_back && td.has_actual_font_family) {
      fell_back = (AsciiLower(td.actual_font_family) != AsciiLower(norm_req));
    }
    td.has_font_fallback = true;
    td.is_font_fallback = fell_back;
  } else {
    td.has_font_fallback = true;
    td.is_font_fallback = false;
  }
}

void InspectPangoLayout(PangoLayout* layout,
                        double off_x,
                        double off_y,
                        double view_width,
                        double view_height,
                        const std::optional<std::string>& requested_family,
                        bool extra_truncated,
                        ViewTextDiagnostics& td,
                        ViewDiagnostics& diag) {
  if (!layout) {
    return;
  }
  PangoContext* ctx = pango_layout_get_context(layout);
  PangoFontMap* font_map = ctx ? pango_context_get_font_map(ctx) : nullptr;
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
  }

  const char* raw_text = pango_layout_get_text(layout);
  const bool has_text = (raw_text && raw_text[0] != '\0');

  PangoFont* primary_font = nullptr;
  bool owns_primary_font = false;
  bool glyph_fallback = false;
  const std::string norm_req = NormalizeLinuxFontFamily(requested_family.value_or(""));
  const bool check_run_fallback = !IsLinuxGenericFamily(requested_family.value_or("")) &&
                                  !norm_req.empty();
  const std::string req_lower = AsciiLower(norm_req);

  if (has_text) {
    PangoLayoutIter* iter = pango_layout_get_iter(layout);
    if (iter) {
      do {
        PangoLayoutRun* run = pango_layout_iter_get_run_readonly(iter);
        if (run && run->item && run->item->analysis.font) {
          PangoFont* rf = run->item->analysis.font;
          if (!primary_font) {
            primary_font = rf;
          }
          if (check_run_fallback && !glyph_fallback) {
            if (PangoFontDescription* rdesc = pango_font_describe(rf)) {
              const char* rfam = pango_font_description_get_family(rdesc);
              if (rfam && *rfam && AsciiLower(rfam) != req_lower) {
                glyph_fallback = true;
              }
              pango_font_description_free(rdesc);
            }
          }
        }
      } while (pango_layout_iter_next_run(iter));
      pango_layout_iter_free(iter);
    }
  }

  if (!primary_font && font_map && ctx) {
    const PangoFontDescription* desc = pango_layout_get_font_description(layout);
    if (!desc) {
      desc = pango_context_get_font_description(ctx);
    }
    if (desc) {
      primary_font = pango_font_map_load_font(font_map, ctx, desc);
      owns_primary_font = (primary_font != nullptr);
    }
  }

  PopulatePangoFontFromResolved(primary_font, ctx, font_map, requested_family, td);
  if (glyph_fallback) {
    td.has_font_fallback = true;
    td.is_font_fallback = true;
  }
  if (owns_primary_font && primary_font) {
    g_object_unref(primary_font);
  }

  if (!has_text) {
    td.has_line_count = true;
    td.line_count = 0;
    td.has_baselines = false;
    td.has_ink_bounds = true;
    td.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_layout_bounds = true;
    td.layout_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_truncation = true;
    td.is_truncated = false;
    diag.has_content_overflow = true;
    diag.overflows_horizontally = false;
    diag.overflows_vertically = false;
    diag.clipped_by_self_overflow = false;
    return;
  }

  const int line_count = pango_layout_get_line_count(layout);
  td.has_line_count = true;
  td.line_count = std::max(0, line_count);

  if (line_count > 0) {
    PangoLayoutIter* iter = pango_layout_get_iter(layout);
    if (iter) {
      const int first_bl = pango_layout_iter_get_baseline(iter);
      int last_bl = first_bl;
      while (pango_layout_iter_next_line(iter)) {
        last_bl = pango_layout_iter_get_baseline(iter);
      }
      pango_layout_iter_free(iter);
      td.has_baselines = true;
      td.first_baseline = off_y + static_cast<double>(first_bl) / static_cast<double>(PANGO_SCALE);
      td.last_baseline = off_y + static_cast<double>(last_bl) / static_cast<double>(PANGO_SCALE);
    }
  }

  PangoRectangle ink{};
  PangoRectangle logical{};
  pango_layout_get_extents(layout, &ink, &logical);
  td.has_ink_bounds = true;
  td.ink_bounds = Rectangle{
      off_x + static_cast<double>(ink.x) / static_cast<double>(PANGO_SCALE),
      off_y + static_cast<double>(ink.y) / static_cast<double>(PANGO_SCALE),
      std::max(0.0, static_cast<double>(ink.width) / static_cast<double>(PANGO_SCALE)),
      std::max(0.0, static_cast<double>(ink.height) / static_cast<double>(PANGO_SCALE)),
  };
  td.has_layout_bounds = true;
  td.layout_bounds = Rectangle{
      off_x + static_cast<double>(logical.x) / static_cast<double>(PANGO_SCALE),
      off_y + static_cast<double>(logical.y) / static_cast<double>(PANGO_SCALE),
      std::max(0.0, static_cast<double>(logical.width) / static_cast<double>(PANGO_SCALE)),
      std::max(0.0, static_cast<double>(logical.height) / static_cast<double>(PANGO_SCALE)),
  };

  const bool overflows_h =
      (view_width > 0.0) &&
      ((td.layout_bounds.x + td.layout_bounds.width > view_width + 0.5) ||
       (td.ink_bounds.x + td.ink_bounds.width > view_width + 0.5));
  const bool overflows_v =
      (view_height > 0.0) &&
      ((td.layout_bounds.y + td.layout_bounds.height > view_height + 0.5) ||
       (td.ink_bounds.y + td.ink_bounds.height > view_height + 0.5));

  diag.has_content_overflow = true;
  diag.overflows_horizontally = overflows_h;
  diag.overflows_vertically = overflows_v;
  diag.clipped_by_self_overflow = overflows_h || overflows_v;

  const bool ellipsized = pango_layout_is_ellipsized(layout) != FALSE;
  td.has_truncation = true;
  td.is_truncated = ellipsized || extra_truncated || overflows_h || overflows_v;
}

PangoFontDescription* BuildWidgetFontDesc(PangoContext* ctx, const ViewInternal::Impl& impl) {
  MeasureTextCache& cache = GetMeasureTextCache();
  EnsureBaseFontDescription(cache);
  const PangoFontDescription* base = ctx ? pango_context_get_font_description(ctx) : nullptr;
  PangoFontDescription* desc =
      base ? pango_font_description_copy(base) : pango_font_description_copy(cache.base_desc);
  if (impl.font_family) {
    const std::string norm = NormalizeLinuxFontFamily(*impl.font_family);
    if (!norm.empty()) {
      pango_font_description_set_family(desc, norm.c_str());
    }
  }
  const double effective_size =
      impl.editor ? impl.editor->font_size : impl.font_size;
  if (effective_size > 0.0) {
    pango_font_description_set_absolute_size(
        desc, static_cast<gint>(std::lround(effective_size * PANGO_SCALE)));
  }
  if (impl.font_weight > 0) {
    pango_font_description_set_weight(
        desc, static_cast<PangoWeight>(std::clamp(impl.font_weight, 100, 900)));
  }
  return desc;
}

}  // namespace

ViewDiagnostics View::Impl::GetNativeDiagnostics() const {
  ViewDiagnostics diag{};
  FillSharedDiagnosticsBase(diag);
#if NATIVEAPI_GTK4
  diag.backend_name = "GTK4";
#else
  diag.backend_name = "GTK3";
#endif

  GtkWidget* widget = platform ? platform->widget : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget)) {
    diag.valid = false;
    FinalizeDiagnostics(diag);
    return diag;
  }
#if !NATIVEAPI_GTK4
  if (gtk_widget_in_destruction(widget)) {
    diag.valid = false;
    FinalizeDiagnostics(diag);
    return diag;
  }
#endif

  GtkWindow* gtk_win = nullptr;
  GtkWidget* root_widget = nullptr;
#if NATIVEAPI_GTK4
  if (GtkRoot* gtk_root = gtk_widget_get_root(widget); gtk_root && GTK_IS_WINDOW(gtk_root)) {
    gtk_win = GTK_WINDOW(gtk_root);
    root_widget = gtk_window_get_child(gtk_win);
  }
#else
  GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
  if (toplevel && GTK_IS_WINDOW(toplevel) && !gtk_widget_in_destruction(toplevel)) {
    gtk_win = GTK_WINDOW(toplevel);
    root_widget = gtk_bin_get_child(GTK_BIN(gtk_win));
  }
#endif

  diag.valid = true;
  diag.mounted = (gtk_win != nullptr);

  if (gtk_win) {
    double scale = 0.0;
#if NATIVEAPI_GTK4 && GTK_CHECK_VERSION(4, 12, 0)
    if (GdkSurface* surface = gtk_native_get_surface(GTK_NATIVE(gtk_win))) {
      scale = gdk_surface_get_scale(surface);
    }
#endif
    if (scale <= 0.0) {
      scale = static_cast<double>(gtk_widget_get_scale_factor(GTK_WIDGET(gtk_win)));
    }
    if (scale > 0.0 && std::isfinite(scale)) {
      diag.has_window_scale_factor = true;
      diag.window_scale_factor = scale;
    }
  }

  bool eff_visible = gtk_widget_get_visible(widget) != FALSE;
  if (eff_visible) {
    for (GtkWidget* cur = gtk_widget_get_parent(widget);
         cur != nullptr && cur != reinterpret_cast<GtkWidget*>(gtk_win);
         cur = gtk_widget_get_parent(cur)) {
      if (!gtk_widget_get_visible(cur)) {
        eff_visible = false;
        break;
      }
      if (cur == root_widget) {
        break;
      }
    }
  }
  diag.is_visible = eff_visible;

  if (!is_root && IsAllocated(widget)) {
    int fx = 0;
    int fy = 0;
    GetFixedPosition(widget, &fx, &fy);
#if NATIVEAPI_GTK4
    const int parent_border_inset = ParentGtkFixedBorderInset(*this);
    fx += parent_border_inset;
    fy += parent_border_inset;
    int aw = gtk_widget_get_width(widget);
    int ah = gtk_widget_get_height(widget);
    if (GTK_IS_FIXED(widget)) {
      GtkBorder css_border{};
      G_GNUC_BEGIN_IGNORE_DEPRECATIONS
      gtk_style_context_get_border(gtk_widget_get_style_context(widget), &css_border);
      G_GNUC_END_IGNORE_DEPRECATIONS
      aw += css_border.left + css_border.right;
      ah += css_border.top + css_border.bottom;
    }
    diag.actual_frame = Rectangle{static_cast<double>(fx), static_cast<double>(fy),
                                  static_cast<double>(aw), static_cast<double>(ah)};
#else
    GtkAllocation alloc{};
    gtk_widget_get_allocation(widget, &alloc);
    diag.actual_frame = Rectangle{static_cast<double>(fx), static_cast<double>(fy),
                                  static_cast<double>(alloc.width),
                                  static_cast<double>(alloc.height)};
#endif
  } else {
    diag.actual_frame = GetNativeFrame();
  }
  diag.has_actual_frame = true;

  auto try_native_bounds_in_root = [&](GtkWidget* target, Rectangle* out_rect) -> bool {
    if (!target || !root_widget || !out_rect) {
      return false;
    }
    if (target == root_widget) {
#if NATIVEAPI_GTK4
      GtkWidget* sz_w = RootSizeWidget(target);
      if (IsAllocated(sz_w)) {
        *out_rect = Rectangle{0.0, 0.0, static_cast<double>(gtk_widget_get_width(sz_w)),
                              static_cast<double>(gtk_widget_get_height(sz_w))};
        return true;
      }
#else
      if (IsAllocated(target)) {
        GtkAllocation alloc{};
        gtk_widget_get_allocation(target, &alloc);
        *out_rect = Rectangle{0.0, 0.0, static_cast<double>(alloc.width),
                              static_cast<double>(alloc.height)};
        return true;
      }
#endif
      return false;
    }
#if NATIVEAPI_GTK4
#if GTK_CHECK_VERSION(4, 12, 0)
    graphene_rect_t gb{};
    if (gtk_widget_get_realized(target) && gtk_widget_get_realized(root_widget) &&
        IsAllocated(target) && IsAllocated(root_widget) &&
        gtk_widget_compute_bounds(target, root_widget, &gb) &&
        (gb.size.width > 0.0f || gb.size.height > 0.0f)) {
      *out_rect = Rectangle{static_cast<double>(gb.origin.x), static_cast<double>(gb.origin.y),
                            static_cast<double>(gb.size.width),
                            static_cast<double>(gb.size.height)};
      return true;
    }
#else
    double dx = 0.0;
    double dy = 0.0;
    if (gtk_widget_get_realized(target) && gtk_widget_get_realized(root_widget) &&
        IsAllocated(target) && IsAllocated(root_widget) &&
        gtk_widget_translate_coordinates(target, root_widget, 0.0, 0.0, &dx, &dy)) {
      *out_rect = Rectangle{dx, dy, static_cast<double>(gtk_widget_get_width(target)),
                            static_cast<double>(gtk_widget_get_height(target))};
      return true;
    }
#endif
#else
    gint dx = 0;
    gint dy = 0;
    if (IsAllocated(target) && IsAllocated(root_widget) &&
        gtk_widget_translate_coordinates(target, root_widget, 0, 0, &dx, &dy)) {
      GtkAllocation alloc{};
      gtk_widget_get_allocation(target, &alloc);
      *out_rect = Rectangle{static_cast<double>(dx), static_cast<double>(dy),
                            static_cast<double>(alloc.width), static_cast<double>(alloc.height)};
      return true;
    }
#endif
    return false;
  };

  auto compute_logical_bounds_in_root = [](const Impl& node) -> Rectangle {
    const Rectangle own = node.GetNativeFrame();
    if (node.is_root || !node.LogicalParent()) {
      return Rectangle{0.0, 0.0, own.width, own.height};
    }
    double x = own.x;
    double y = own.y;
    const Impl* prev = &node;
    for (View* cur = node.LogicalParent(); cur != nullptr;) {
      const auto& ci = ViewInternal::Of(*cur);
      if (ci.is_scroll_viewport && ci.platform && ci.platform->widget &&
          GTK_IS_SCROLLED_WINDOW(ci.platform->widget) && prev->scroll_host == cur) {
        GtkAdjustment* hadj =
            gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(ci.platform->widget));
        GtkAdjustment* vadj =
            gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(ci.platform->widget));
        if (hadj) x -= std::max(0.0, gtk_adjustment_get_value(hadj));
        if (vadj) y -= std::max(0.0, gtk_adjustment_get_value(vadj));
      }
      if (ci.is_root || !ci.LogicalParent()) {
        break;
      }
      const Rectangle cf = ci.GetNativeFrame();
      x += cf.x;
      y += cf.y;
      prev = &ci;
      cur = ci.LogicalParent();
    }
    return Rectangle{x, y, own.width, own.height};
  };

  Rectangle root_bounds{};
  if (try_native_bounds_in_root(widget, &root_bounds)) {
    diag.bounds_in_root = root_bounds;
  } else {
    diag.bounds_in_root = compute_logical_bounds_in_root(*this);
  }
  diag.has_bounds_in_root = true;

  // Walk logical ancestors for reliable clipping & nested scroll viewports both
  // before and after GTK allocation/realization.
  for (View* anc = LogicalParent(); anc != nullptr; anc = ViewInternal::Of(*anc).LogicalParent()) {
    const auto& ai = ViewInternal::Of(*anc);
    GtkWidget* aw = ai.platform ? ai.platform->widget : nullptr;
    Rectangle anc_rect{};
    if (!try_native_bounds_in_root(aw, &anc_rect)) {
      anc_rect = compute_logical_bounds_in_root(ai);
    }
    if (ai.is_scroll_viewport || (aw && GTK_IS_SCROLLED_WINDOW(aw))) {
      diag.inside_scroll_viewport = true;
      ++diag.scroll_viewport_depth;
      if (!diag.has_scroll_viewport_bounds) {
        diag.scroll_viewport_bounds_in_root = anc_rect;
        diag.has_scroll_viewport_bounds = true;
      } else {
        diag.scroll_viewport_bounds_in_root =
            IntersectRectangles(diag.scroll_viewport_bounds_in_root, anc_rect);
      }
    } else if (ai.is_root) {
      Rectangle r_rect = anc_rect;
      r_rect.x = 0.0;
      r_rect.y = 0.0;
      if (!diag.has_parent_clip_bounds) {
        diag.parent_clip_bounds_in_root = r_rect;
        diag.has_parent_clip_bounds = true;
      } else {
        diag.parent_clip_bounds_in_root =
            IntersectRectangles(diag.parent_clip_bounds_in_root, r_rect);
      }
    } else {
      bool clips = ai.clip_to_bounds;
#if NATIVEAPI_GTK4
      if (!clips && aw && GTK_IS_WIDGET(aw)) {
        clips = (gtk_widget_get_overflow(aw) == GTK_OVERFLOW_HIDDEN);
      }
#endif
      if (clips) {
        if (!diag.has_parent_clip_bounds) {
          diag.parent_clip_bounds_in_root = anc_rect;
          diag.has_parent_clip_bounds = true;
        } else {
          diag.parent_clip_bounds_in_root =
              IntersectRectangles(diag.parent_clip_bounds_in_root, anc_rect);
        }
      }
    }
  }

  if (diag.has_parent_clip_bounds) {
    diag.clipped_by_parent = IsRectClippedBy(diag.bounds_in_root, diag.parent_clip_bounds_in_root);
  }
  if (diag.has_scroll_viewport_bounds) {
    diag.clipped_by_scroll_viewport =
        IsRectClippedBy(diag.bounds_in_root, diag.scroll_viewport_bounds_in_root);
  }
  Rectangle vis = diag.bounds_in_root;
  if (!diag.is_visible) {
    vis.width = 0.0;
    vis.height = 0.0;
  } else {
    if (diag.has_parent_clip_bounds) {
      vis = IntersectRectangles(vis, diag.parent_clip_bounds_in_root);
    }
    if (diag.has_scroll_viewport_bounds) {
      vis = IntersectRectangles(vis, diag.scroll_viewport_bounds_in_root);
    }
  }
  diag.visible_bounds_in_root = vis;
  diag.has_visible_bounds = true;

  // Text control diagnostics via live or read-only Pango layouts (never mutates widget).
  if (GTK_IS_LABEL(widget)) {
    diag.text.is_text_control = true;
    diag.text.available = true;
    diag.text.is_secure = false;

    const char* shown_text = gtk_label_get_text(GTK_LABEL(widget));
    const std::string shown_str = shown_text ? shown_text : "";
    const bool multipara_clamped = platform->label_display_clamped ||
        (line_limit > 0 && !platform->label_text.empty() && shown_str != platform->label_text);

    if (gtk_widget_get_realized(widget) && IsAllocated(widget) && !platform->css_dirty) {
      PangoLayout* live_layout = gtk_label_get_layout(GTK_LABEL(widget));
      gint ox = 0;
      gint oy = 0;
      gtk_label_get_layout_offsets(GTK_LABEL(widget), &ox, &oy);
#if !NATIVEAPI_GTK4
      GtkAllocation alloc{};
      gtk_widget_get_allocation(widget, &alloc);
      ox -= alloc.x;
      oy -= alloc.y;
#endif
      InspectPangoLayout(live_layout, static_cast<double>(ox), static_cast<double>(oy),
                         diag.actual_frame.width, diag.actual_frame.height, font_family,
                         multipara_clamped, diag.text, diag);
    } else {
      PangoContext* ctx = gtk_widget_get_pango_context(widget);
      PangoLayout* tmp = ctx ? pango_layout_new(ctx) : nullptr;
      if (tmp) {
        PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
        pango_layout_set_font_description(tmp, desc);
        pango_font_description_free(desc);
        pango_layout_set_wrap(tmp, PANGO_WRAP_WORD_CHAR);
        if (diag.actual_frame.width > 0.0) {
          pango_layout_set_width(
              tmp, static_cast<int>(std::lround(diag.actual_frame.width * PANGO_SCALE)));
        }
        if (line_limit > 0) {
          pango_layout_set_height(tmp, -line_limit);
          pango_layout_set_ellipsize(tmp, multipara_clamped ? PANGO_ELLIPSIZE_NONE
                                                           : ToPangoEllipsizeMode(truncation_mode));
        }
        if (line_spacing != 0.0) {
          pango_layout_set_spacing(tmp, static_cast<int>(std::lround(line_spacing * PANGO_SCALE)));
        }
        if (PangoAttrList* attrs = gtk_label_get_attributes(GTK_LABEL(widget))) {
          pango_layout_set_attributes(tmp, attrs);
        }
        pango_layout_set_text(tmp, shown_str.c_str(), static_cast<int>(shown_str.size()));
        int layout_height = 0;
        pango_layout_get_pixel_size(tmp, nullptr, &layout_height);
        const double off_y = std::max(0.0, diag.actual_frame.height - layout_height) *
                             ToGtkYAlign(text_vertical_alignment);
        InspectPangoLayout(tmp, 0.0, off_y, diag.actual_frame.width, diag.actual_frame.height,
                           font_family, multipara_clamped, diag.text, diag);
        g_object_unref(tmp);
      }
    }
  } else if (GTK_IS_BUTTON(widget)) {
    diag.text.is_text_control = true;
    diag.text.available = true;
    diag.text.is_secure = false;
#if NATIVEAPI_GTK4
    GtkWidget* child = gtk_button_get_child(GTK_BUTTON(widget));
#else
    GtkWidget* child = gtk_bin_get_child(GTK_BIN(widget));
#endif
    if (child && GTK_IS_LABEL(child)) {
      if (gtk_widget_get_realized(child) && IsAllocated(child) && !platform->css_dirty) {
        PangoLayout* live_layout = gtk_label_get_layout(GTK_LABEL(child));
        gint ox = 0;
        gint oy = 0;
        gtk_label_get_layout_offsets(GTK_LABEL(child), &ox, &oy);
        double dx = static_cast<double>(ox);
        double dy = static_cast<double>(oy);
#if NATIVEAPI_GTK4
        graphene_point_t in_pt = GRAPHENE_POINT_INIT(0.0f, 0.0f);
        graphene_point_t out_pt{};
        if (gtk_widget_compute_point(child, widget, &in_pt, &out_pt)) {
          dx += static_cast<double>(out_pt.x);
          dy += static_cast<double>(out_pt.y);
        }
#else
        GtkAllocation alloc{};
        gtk_widget_get_allocation(widget, &alloc);
        dx -= static_cast<double>(alloc.x);
        dy -= static_cast<double>(alloc.y);
#endif
        InspectPangoLayout(live_layout, dx, dy, diag.actual_frame.width, diag.actual_frame.height,
                           font_family, false, diag.text, diag);
      } else {
        PangoContext* ctx = gtk_widget_get_pango_context(child);
        PangoLayout* tmp = ctx ? pango_layout_new(ctx) : nullptr;
        if (tmp) {
          PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
          pango_layout_set_font_description(tmp, desc);
          pango_font_description_free(desc);
          const char* title = gtk_label_get_text(GTK_LABEL(child));
          pango_layout_set_text(tmp, title ? title : "", -1);
          InspectPangoLayout(tmp, 0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height,
                             font_family, false, diag.text, diag);
          g_object_unref(tmp);
        }
      }
    }
  } else if (GTK_IS_ENTRY(widget) || platform->text_view != nullptr) {
    diag.text.is_text_control = true;
    diag.text.available = true;
    diag.text.is_secure = secure;

    GtkWidget* target_w =
        platform->text_view ? GTK_WIDGET(platform->text_view) : widget;
    PangoContext* ctx = gtk_widget_get_pango_context(target_w);
    if (secure) {
      PangoFontMap* font_map = ctx ? pango_context_get_font_map(ctx) : nullptr;
      if (!font_map) font_map = pango_cairo_font_map_get_default();
      PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
      PangoFont* resolved = (font_map && ctx && desc)
                                ? pango_font_map_load_font(font_map, ctx, desc)
                                : nullptr;
      PopulatePangoFontFromResolved(resolved, ctx, font_map, font_family, diag.text);
      if (resolved) g_object_unref(resolved);
      if (desc) pango_font_description_free(desc);
    } else if (!platform->text_view && GTK_IS_ENTRY(widget)) {
#if !NATIVEAPI_GTK4
      if (gtk_widget_get_realized(widget) && IsAllocated(widget) && !platform->css_dirty) {
        PangoLayout* live_layout = gtk_entry_get_layout(GTK_ENTRY(widget));
        gint ox = 0;
        gint oy = 0;
        gtk_entry_get_layout_offsets(GTK_ENTRY(widget), &ox, &oy);
        InspectPangoLayout(live_layout, static_cast<double>(ox), static_cast<double>(oy),
                           diag.actual_frame.width, diag.actual_frame.height, font_family, false,
                           diag.text, diag);
      } else
#endif
      {
        PangoLayout* tmp = ctx ? pango_layout_new(ctx) : nullptr;
        if (tmp) {
          PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
          pango_layout_set_font_description(tmp, desc);
          pango_font_description_free(desc);
          const std::string entry_text = ReadWidgetText(widget, nullptr);
          pango_layout_set_text(tmp, entry_text.c_str(), static_cast<int>(entry_text.size()));
          InspectPangoLayout(tmp, 0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height,
                             font_family, false, diag.text, diag);
          g_object_unref(tmp);
        }
      }
    } else if (platform->text_view != nullptr) {
      PangoLayout* tmp = ctx ? pango_layout_new(ctx) : nullptr;
      if (tmp) {
        PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
        pango_layout_set_font_description(tmp, desc);
        pango_font_description_free(desc);
        pango_layout_set_wrap(tmp, PANGO_WRAP_WORD_CHAR);
        if (diag.actual_frame.width > 0.0) {
          pango_layout_set_width(
              tmp, static_cast<int>(std::lround(diag.actual_frame.width * PANGO_SCALE)));
        }
        const std::string doc_text = ReadWidgetText(nullptr, platform->text_view);
        pango_layout_set_text(tmp, doc_text.c_str(), static_cast<int>(doc_text.size()));
        InspectPangoLayout(tmp, 0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height,
                           font_family, false, diag.text, diag);
        g_object_unref(tmp);
      }
    }
  }

  FinalizeDiagnostics(diag);
  return diag;
}

namespace {

struct LinuxControlMeasureState {
  GtkWidget* probe_window = nullptr;
  GtkWidget* probe_fixed = nullptr;
  GtkCssProvider* css_provider = nullptr;

  std::string settings_font;
  std::string settings_theme;

  bool EnsureWindow() {
    // A hidden GTK root need not receive another style frame. Rebuild its
    // inherited CSS immediately when GtkSettings changes between measurements.
    if (GtkSettings* settings = gtk_settings_get_default()) {
      gchar* font = nullptr;
      gchar* theme = nullptr;
      g_object_get(settings, "gtk-font-name", &font, "gtk-theme-name", &theme, nullptr);
      const std::string new_font = font ? font : "";
      const std::string new_theme = theme ? theme : "";
      g_free(font);
      g_free(theme);
      if (settings_font != new_font || settings_theme != new_theme) {
        Release();
        settings_font = new_font;
        settings_theme = new_theme;
      }
    }
    if (probe_window && probe_fixed && GTK_IS_WIDGET(probe_window) &&
        GTK_IS_FIXED(probe_fixed)) {
      return true;
    }
    Release();
#if NATIVEAPI_GTK4
    probe_window = gtk_window_new();
    probe_fixed = gtk_fixed_new();
    if (!probe_window || !probe_fixed) {
      Release();
      return false;
    }
    gtk_window_set_child(GTK_WINDOW(probe_window), probe_fixed);
#else
    probe_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    probe_fixed = gtk_fixed_new();
    if (!probe_window || !probe_fixed) {
      Release();
      return false;
    }
    gtk_container_add(GTK_CONTAINER(probe_window), probe_fixed);
    gtk_widget_show(probe_fixed);
#endif
    return true;
  }

  void Release() {
    if (css_provider) {
      g_object_unref(css_provider);
      css_provider = nullptr;
    }
    probe_fixed = nullptr;
    if (probe_window) {
      if (GTK_IS_WIDGET(probe_window)) {
#if NATIVEAPI_GTK4
        gtk_window_destroy(GTK_WINDOW(probe_window));
#else
        gtk_widget_destroy(probe_window);
#endif
      }
      probe_window = nullptr;
    }
  }
};

LinuxControlMeasureState& GetLinuxControlMeasureState() {
  // Intentionally immortal so GLib/GTK objects are never touched after
  // process-exit teardown; callers can release explicitly at any time via
  // View::ReleaseControlMeasureResources().
  static auto* state = new LinuxControlMeasureState();
  return *state;
}

LinuxControlMeasureState& GetLinuxIntrinsicMeasureState() {
  // Intrinsic queries must not inherit a prior window-specific brightness override.
  static auto* state = new LinuxControlMeasureState();
  return *state;
}

}  // namespace

Size View::Impl::GetNativeIntrinsicSize() const {
  GtkWidget* widget = platform->widget;
  if (!widget || GTK_IS_FIXED(widget)) {
    return Size{0, 0};
  }
#if NATIVEAPI_GTK4
  if (GTK_IS_PICTURE(widget)) {
#else
  if (GTK_IS_IMAGE(widget)) {
#endif
    // The unscaled image, not the copy scaled into the current frame.
    if (!platform->pixbuf) {
      return Size{0, 0};
    }
    return Size{static_cast<double>(gdk_pixbuf_get_width(platform->pixbuf)),
                static_cast<double>(gdk_pixbuf_get_height(platform->pixbuf))};
  }
  if (platform->css_dirty && platform->css_needs_resize) {
    platform->FlushCss();
  }
  if (GTK_IS_LABEL(widget) && platform->label_display_clamped) {
    TextMeasureOptions opts;
    opts.font_family = font_family.value_or("");
    opts.font_size = font_size;
    opts.font_weight = font_weight > 0 ? font_weight : 400;
    opts.line_limit = line_limit;
    opts.truncation_mode = truncation_mode;
    opts.line_spacing = line_spacing;
    opts.tracking = tracking;
    return MeasureNativeText(platform->label_text, opts);
  }
  // GTK resolves inherited font styles on a frame clock. A reused label can
  // still have its previous font when measured synchronously. For standard
  // text buttons, resolve a fresh native label against the same CSS provider
  // in the hidden probe host. Never move or resize the live button.
  GtkWidget* probe_button = nullptr;
  if (G_OBJECT_TYPE(widget) == GTK_TYPE_BUTTON) {
    const char* title = gtk_button_get_label(GTK_BUTTON(widget));
    if (title) {
      probe_button = gtk_button_new_with_label(title);
      g_object_ref_sink(probe_button);
      gtk_widget_set_name(probe_button, gtk_widget_get_name(widget));
      gtk_widget_set_direction(probe_button, gtk_widget_get_direction(widget));
      if (platform->css_provider) {
        G_GNUC_BEGIN_IGNORE_DEPRECATIONS
        gtk_style_context_add_provider(gtk_widget_get_style_context(probe_button),
                                       GTK_STYLE_PROVIDER(platform->css_provider),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        G_GNUC_END_IGNORE_DEPRECATIONS
      }
      widget = probe_button;
    }
  }
  // The size request set by SetNativeFrame() is folded into every preferred
  // size GTK reports; lift it for the measurement so a frame given earlier
  // does not pass for the control's own wish.
  int request_width = -1;
  int request_height = -1;
  gtk_widget_get_size_request(widget, &request_width, &request_height);
  const bool has_request = request_width >= 0 || request_height >= 0;
  if (has_request) {
    gtk_widget_set_size_request(widget, -1, -1);
  }
  GtkRequisition minimum{};
  GtkRequisition natural{};
  // Detached probe widgets (not inside any GtkWindow) miss the active desktop
  // theme's CSS (e.g. GtkDropDown / GtkComboBoxText button padding + arrow).
  // Temporarily host detached widgets inside a hidden top-level GtkWindow so
  // GTK 4 and GTK 3 resolve true themed size.
  GtkWidget* temp_probe_fixed = nullptr;
  if (!gtk_widget_get_parent(widget) && !GTK_IS_WINDOW(widget)) {
    auto& host = GetLinuxIntrinsicMeasureState();
    if (host.EnsureWindow()) {
      GtkWidget* probe_fixed = host.probe_fixed;
      gtk_fixed_put(GTK_FIXED(probe_fixed), widget, 0, 0);
#if !NATIVEAPI_GTK4
      gtk_widget_show_all(widget);
#endif
      temp_probe_fixed = probe_fixed;
    }
  }
  const int label_spacing_units =
      (temp_probe_fixed && GTK_IS_LABEL(widget) && line_spacing != 0.0)
          ? static_cast<int>(std::lround(std::clamp(
                line_spacing * PANGO_SCALE,
                static_cast<double>(std::numeric_limits<int>::min()),
                static_cast<double>(std::numeric_limits<int>::max()))))
          : 0;
  if (label_spacing_units != 0) {
    // Parenting a detached GtkLabel into the probe window can clear its cached
    // PangoLayout; re-apply line spacing before measuring and after detaching.
    pango_layout_set_spacing(gtk_label_get_layout(GTK_LABEL(widget)), label_spacing_units);
  }
  int min_w = 0;
  int nat_w = 0;
  int min_h = 0;
  int nat_h = 0;
#if NATIVEAPI_GTK4
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &min_w, &nat_w, nullptr, nullptr);
  const int final_w = std::max({0, min_w, nat_w});
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL,
                     (GTK_IS_LABEL(widget) && final_w > 0) ? final_w : -1, &min_h, &nat_h,
                     nullptr, nullptr);
#else
  gtk_widget_get_preferred_width(widget, &min_w, &nat_w);
  const int final_w = std::max({0, min_w, nat_w});
  if (GTK_IS_LABEL(widget) && final_w > 0) {
    gtk_widget_get_preferred_height_for_width(widget, final_w, &min_h, &nat_h);
  } else {
    gtk_widget_get_preferred_height(widget, &min_h, &nat_h);
  }
#endif
  const int final_h = std::max({0, min_h, nat_h});
  double multiline_height = -1.0;
  if (platform->text_view != nullptr) {
    // Multiline fields wrap GtkTextView in a non-propagating GtkScrolledWindow
    // whose scrollbar vertical min-height is zeroed so compact vertical fields
    // are not forced to ~54px. Derive intrinsic height from the Pango layout of
    // the text (or placeholder / single-line sample when empty) plus any frame
    // chrome and text-view margins, with width 0 matching macOS and Windows.
    const double chrome_h = static_cast<double>(final_h);
    const double margins_h = static_cast<double>(
        gtk_text_view_get_top_margin(platform->text_view) +
        gtk_text_view_get_bottom_margin(platform->text_view));
    double text_h = 0.0;
    PangoContext* ctx = gtk_widget_get_pango_context(GTK_WIDGET(platform->text_view));
    if (PangoLayout* layout = ctx ? pango_layout_new(ctx) : nullptr) {
      PangoFontDescription* desc = BuildWidgetFontDesc(ctx, *this);
      pango_layout_set_font_description(layout, desc);
      pango_font_description_free(desc);
#if PANGO_VERSION_CHECK(1, 50, 0)
      if (editor && editor->line_height > 0.0) {
        PangoAttrList* attrs = pango_attr_list_new();
        const int lh_units =
            std::max(1, static_cast<int>(std::lround(editor->line_height * PANGO_SCALE)));
        pango_attr_list_insert(attrs, pango_attr_line_height_new_absolute(lh_units));
        pango_layout_set_attributes(layout, attrs);
        pango_attr_list_unref(attrs);
      }
#endif
      std::string sample = ReadWidgetText(nullptr, platform->text_view);
      if (sample.empty()) {
        sample = (placeholder && !placeholder->empty()) ? *placeholder : "A";
      }
      pango_layout_set_text(layout, sample.c_str(), static_cast<int>(sample.size()));
      PangoRectangle logical_rect{};
      pango_layout_get_extents(layout, nullptr, &logical_rect);
      text_h = std::ceil(static_cast<double>(logical_rect.height) / PANGO_SCALE);
      g_object_unref(layout);
    }
    multiline_height = std::max(0.0, text_h + margins_h + chrome_h);
  }
  if (temp_probe_fixed) {
#if NATIVEAPI_GTK4
    gtk_fixed_remove(GTK_FIXED(temp_probe_fixed), widget);
#else
    gtk_container_remove(GTK_CONTAINER(temp_probe_fixed), widget);
#endif
    if (label_spacing_units != 0) {
      pango_layout_set_spacing(gtk_label_get_layout(GTK_LABEL(widget)), label_spacing_units);
    }
  }
  if (has_request) {
    gtk_widget_set_size_request(widget, request_width, request_height);
  }
  if (probe_button) g_object_unref(probe_button);
  if (multiline_height >= 0.0) {
    return Size{0.0, multiline_height};
  }
  return Size{static_cast<double>(final_w), static_cast<double>(final_h)};
}

namespace {

void AttachCssProviderSubtree(GtkWidget* widget, GtkCssProvider* provider, int depth = 0) {
  if (!widget || !provider || !GTK_IS_WIDGET(widget) || depth > 4) {
    return;
  }
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_style_context_add_provider(gtk_widget_get_style_context(widget),
                                 GTK_STYLE_PROVIDER(provider),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  G_GNUC_END_IGNORE_DEPRECATIONS
#if NATIVEAPI_GTK4
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    AttachCssProviderSubtree(child, provider, depth + 1);
  }
#else
  if (GTK_IS_CONTAINER(widget)) {
    GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
    for (GList* it = children; it != nullptr; it = it->next) {
      AttachCssProviderSubtree(GTK_WIDGET(it->data), provider, depth + 1);
    }
    g_list_free(children);
  }
#endif
}

GtkWidget* FindInnerButtonWidget(GtkWidget* widget, int depth = 0) {
  if (!widget || !GTK_IS_WIDGET(widget) || depth > 3) {
    return nullptr;
  }
  if (depth > 0 && (GTK_IS_TOGGLE_BUTTON(widget) || GTK_IS_BUTTON(widget))) {
    return widget;
  }
#if NATIVEAPI_GTK4
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    if (GtkWidget* found = FindInnerButtonWidget(child, depth + 1)) {
      return found;
    }
  }
#else
  if (GTK_IS_CONTAINER(widget)) {
    GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
    GtkWidget* found = nullptr;
    for (GList* it = children; it != nullptr && !found; it = it->next) {
      found = FindInnerButtonWidget(GTK_WIDGET(it->data), depth + 1);
    }
    g_list_free(children);
    return found;
  }
#endif
  return nullptr;
}

bool QueryWidgetBoxInsets(GtkWidget* target, EdgeInsets* out) {
  if (!target || !GTK_IS_WIDGET(target) || !out) {
    return false;
  }
  GtkBorder padding{};
  GtkBorder border{};
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  GtkStyleContext* ctx = gtk_widget_get_style_context(target);
  if (!ctx) {
    G_GNUC_END_IGNORE_DEPRECATIONS
    return false;
  }
#if NATIVEAPI_GTK4
  gtk_style_context_get_padding(ctx, &padding);
  gtk_style_context_get_border(ctx, &border);
#else
  const GtkStateFlags state = gtk_style_context_get_state(ctx);
  gtk_style_context_get_padding(ctx, state, &padding);
  gtk_style_context_get_border(ctx, state, &border);
#endif
  G_GNUC_END_IGNORE_DEPRECATIONS
  *out = EdgeInsets{
      static_cast<double>(std::max(0, padding.top + border.top)),
      static_cast<double>(std::max(0, padding.right + border.right)),
      static_cast<double>(std::max(0, padding.bottom + border.bottom)),
      static_cast<double>(std::max(0, padding.left + border.left)),
  };
  return true;
}

double QueryGtkScaleFactor(GtkWidget* win_widget) {
  if (win_widget && GTK_IS_WIDGET(win_widget)) {
    const int sf = gtk_widget_get_scale_factor(win_widget);
    if (sf > 0) {
      return static_cast<double>(sf);
    }
  }
  if (GdkDisplay* display = gdk_display_get_default()) {
#if NATIVEAPI_GTK4
    if (GListModel* monitors = gdk_display_get_monitors(display)) {
      if (g_list_model_get_n_items(monitors) > 0) {
        if (auto* monitor = static_cast<GdkMonitor*>(g_list_model_get_item(monitors, 0))) {
          const int sf = gdk_monitor_get_scale_factor(monitor);
          g_object_unref(monitor);
          if (sf > 0) {
            return static_cast<double>(sf);
          }
        }
      }
    }
#else
    if (GdkMonitor* monitor = gdk_display_get_primary_monitor(display)) {
      const int sf = gdk_monitor_get_scale_factor(monitor);
      if (sf > 0) {
        return static_cast<double>(sf);
      }
    }
#endif
  }
  return 1.0;
}

void SyncProbeWindowBrightnessClasses(GtkWidget* probe_window, GtkWidget* ref_window) {
  if (!probe_window || !GTK_IS_WIDGET(probe_window)) {
    return;
  }
  bool has_dark = false;
  bool has_light = false;
  if (ref_window && GTK_IS_WIDGET(ref_window)) {
#if NATIVEAPI_GTK4
    has_dark = gtk_widget_has_css_class(ref_window, "nativeapi-brightness-dark") != FALSE;
    has_light = gtk_widget_has_css_class(ref_window, "nativeapi-brightness-light") != FALSE;
#else
    GtkStyleContext* ctx = gtk_widget_get_style_context(ref_window);
    if (ctx) {
      has_dark = gtk_style_context_has_class(ctx, "nativeapi-brightness-dark") != FALSE;
      has_light = gtk_style_context_has_class(ctx, "nativeapi-brightness-light") != FALSE;
    }
#endif
  }
#if NATIVEAPI_GTK4
  if (has_dark) {
    gtk_widget_add_css_class(probe_window, "nativeapi-brightness-dark");
  } else {
    gtk_widget_remove_css_class(probe_window, "nativeapi-brightness-dark");
  }
  if (has_light) {
    gtk_widget_add_css_class(probe_window, "nativeapi-brightness-light");
  } else {
    gtk_widget_remove_css_class(probe_window, "nativeapi-brightness-light");
  }
#else
  GtkStyleContext* probe_ctx = gtk_widget_get_style_context(probe_window);
  if (probe_ctx) {
    if (has_dark) {
      gtk_style_context_add_class(probe_ctx, "nativeapi-brightness-dark");
    } else {
      gtk_style_context_remove_class(probe_ctx, "nativeapi-brightness-dark");
    }
    if (has_light) {
      gtk_style_context_add_class(probe_ctx, "nativeapi-brightness-light");
    } else {
      gtk_style_context_remove_class(probe_ctx, "nativeapi-brightness-light");
    }
  }
#endif
}

}  // namespace

ControlMeasureResult View::Impl::MeasureNativeControl(const ControlMeasureOptions& options,
                                                      const std::vector<std::string>& items,
                                                      const std::shared_ptr<Window>& window) {
  ControlMeasureResult result{};
  result.backend = ViewBackend::Native;
#if NATIVEAPI_GTK4
  if (!gtk_is_initialized()) {
    return result;
  }
#else
  if (!gdk_display_get_default()) {
    return result;
  }
#endif

  GtkWidget* ref_window = nullptr;
  if (window) {
    void* native_win = window->GetNativeObject();
    if (native_win && GTK_IS_WIDGET(native_win)) {
      ref_window = GTK_WIDGET(native_win);
    }
  }
  result.scale_factor = QueryGtkScaleFactor(ref_window);

  auto& state = GetLinuxControlMeasureState();
  if (!state.EnsureWindow()) {
    return result;
  }
  SyncProbeWindowBrightnessClasses(state.probe_window, ref_window);

  GtkWidget* widget = nullptr;
  if (options.kind == ControlKind::Button) {
    widget = gtk_button_new_with_label(options.text.c_str());
  } else if (options.kind == ControlKind::Checkbox) {
    widget = gtk_check_button_new_with_label(options.text.c_str());
    if (widget) {
#if NATIVEAPI_GTK4
      gtk_check_button_set_active(GTK_CHECK_BUTTON(widget), options.checked ? TRUE : FALSE);
#else
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(widget), options.checked ? TRUE : FALSE);
#endif
    }
  } else if (options.kind == ControlKind::Picker) {
#if NATIVEAPI_GTK4
    std::vector<const char*> c_items;
    c_items.reserve(items.size() + 1);
    for (const auto& item : items) {
      c_items.push_back(item.c_str());
    }
    c_items.push_back(nullptr);
    GtkStringList* list = gtk_string_list_new(c_items.data());
    widget = gtk_drop_down_new(G_LIST_MODEL(list), nullptr);
    if (widget) {
      gtk_drop_down_set_selected(
          GTK_DROP_DOWN(widget),
          options.selected_index >= 0 ? static_cast<guint>(options.selected_index)
                                      : GTK_INVALID_LIST_POSITION);
    }
#else
    widget = gtk_combo_box_text_new();
    if (widget) {
      for (const auto& item : items) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(widget), item.c_str());
      }
      gtk_combo_box_set_active(GTK_COMBO_BOX(widget), options.selected_index);
    }
#endif
  }

  if (!widget) {
    return result;
  }
  g_object_ref_sink(widget);
  gtk_widget_set_visible(widget, TRUE);

  std::string font_declarations;
  if (options.font_size > 0.0) {
    font_declarations += "font-size: ";
    AppendDouble(font_declarations, options.font_size);
    font_declarations += "px; ";
  }
  if (!options.font_family.empty()) {
    const std::string normalized_family = NormalizeLinuxFontFamily(options.font_family);
    if (!normalized_family.empty()) {
      if (normalized_family == "monospace" || normalized_family == "sans-serif" ||
          normalized_family == "serif") {
        font_declarations += "font-family: " + normalized_family + "; ";
      } else {
        font_declarations += "font-family: \"";
        AppendEscapedCssString(font_declarations, normalized_family);
        font_declarations += "\"; ";
      }
    }
  }
  if (options.font_weight > 0) {
    font_declarations += "font-weight: " + std::to_string(options.font_weight) + "; ";
  }
  if (options.italic) {
    font_declarations += "font-style: italic; ";
  }

  if (!font_declarations.empty()) {
    if (!state.css_provider) {
      state.css_provider = gtk_css_provider_new();
    }
    const std::string css = "* { " + font_declarations + "}";
#if NATIVEAPI_GTK4
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    gtk_css_provider_load_from_data(state.css_provider, css.c_str(), -1);
    G_GNUC_END_IGNORE_DEPRECATIONS
#else
    GError* error = nullptr;
    if (!gtk_css_provider_load_from_data(state.css_provider, css.c_str(), -1, &error)) {
      g_clear_error(&error);
    }
#endif
    AttachCssProviderSubtree(widget, state.css_provider);
  }

  gtk_fixed_put(GTK_FIXED(state.probe_fixed), widget, 0, 0);
#if !NATIVEAPI_GTK4
  gtk_widget_show_all(widget);
#endif

  int min_w = 0;
  int nat_w = 0;
  int min_h = 0;
  int nat_h = 0;
  int min_baseline = -1;
  int nat_baseline = -1;
#if NATIVEAPI_GTK4
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, &min_w, &nat_w, nullptr, nullptr);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1, &min_h, &nat_h, &min_baseline,
                     &nat_baseline);
#else
  gtk_widget_get_preferred_width(widget, &min_w, &nat_w);
  gtk_widget_get_preferred_height_and_baseline_for_width(widget, -1, &min_h, &nat_h, &min_baseline,
                                                         &nat_baseline);
#endif

  const double final_nat_w = static_cast<double>(std::max({0, min_w, nat_w}));
  const double final_nat_h = static_cast<double>(std::max({0, min_h, nat_h}));
  const double final_min_w = static_cast<double>(std::max(0, min_w));
  const double final_min_h = static_cast<double>(std::max(0, min_h));

  if (final_nat_w > 0.0 || final_nat_h > 0.0) {
    result.valid = true;
    result.natural_size = Size{final_nat_w, final_nat_h};
    result.has_minimum_size = true;
    result.minimum_size = Size{std::min(final_min_w, final_nat_w),
                               std::min(final_min_h, final_nat_h)};

    EdgeInsets insets{};
    bool got_insets = QueryWidgetBoxInsets(widget, &insets);
    if (options.kind == ControlKind::Picker &&
        (!got_insets ||
         (insets.top == 0.0 && insets.right == 0.0 && insets.bottom == 0.0 && insets.left == 0.0))) {
      if (GtkWidget* inner_btn = FindInnerButtonWidget(widget)) {
        EdgeInsets inner_insets{};
        if (QueryWidgetBoxInsets(inner_btn, &inner_insets)) {
          insets = inner_insets;
          got_insets = true;
        }
      }
    }
    if (got_insets && insets.left + insets.right <= final_nat_w + 1e-2 &&
        insets.top + insets.bottom <= final_nat_h + 1e-2) {
      result.has_content_insets = true;
      result.content_insets = insets;
    }

    const int chosen_baseline = nat_baseline >= 0 ? nat_baseline : min_baseline;
    if (chosen_baseline >= 0 && static_cast<double>(chosen_baseline) <= final_nat_h + 0.5) {
      result.has_baseline = true;
      result.baseline_from_top =
          std::min(static_cast<double>(chosen_baseline), final_nat_h);
    }
  }

#if NATIVEAPI_GTK4
  gtk_fixed_remove(GTK_FIXED(state.probe_fixed), widget);
#else
  gtk_container_remove(GTK_CONTAINER(state.probe_fixed), widget);
#endif
  g_object_unref(widget);
  return result;
}

void View::Impl::ReleaseNativeControlMeasureResources() {
  GetLinuxControlMeasureState().Release();
  GetLinuxIntrinsicMeasureState().Release();
}

void View::Impl::AddNativeSubview(Impl& child, size_t index) {
  GtkWidget* widget = platform->widget;
  GtkWidget* child_widget = child.platform ? child.platform->widget : nullptr;
  if (!widget || !child_widget || !GTK_IS_FIXED(widget)) {
    return;
  }
  GtkWidget* old_parent = gtk_widget_get_parent(child_widget);
  if (old_parent && old_parent != widget) {
    // The child's Platform holds its own reference, so the removal cannot
    // finalize it.
    RemoveFromParent(old_parent, child_widget);
  }
  if (gtk_widget_get_parent(child_widget) != widget) {
    // Position and size follow in the relayout the shared half runs next.
#if NATIVEAPI_GTK4
    const int initial_offset = -platform->applied_fixed_border_inset;
    gtk_fixed_put(GTK_FIXED(widget), child_widget, initial_offset, initial_offset);
    SyncNativeSensitivityAfterReparent(child_widget);
#else
    gtk_fixed_put(GTK_FIXED(widget), child_widget, 0, 0);
#endif
  }
#if NATIVEAPI_GTK4
  // O(1) z-order insertion in GTK 4 via gtk_widget_insert_before instead of
  // O(N) MoveToEnd unparent/reparent of every trailing sibling.
  GtkWidget* next_sibling = nullptr;
  for (size_t i = index + 1; i < subviews.size(); ++i) {
    const auto& above = subviews[i];
    if (above && above->pimpl_ && above->pimpl_->platform && above->pimpl_->platform->widget &&
        gtk_widget_get_parent(above->pimpl_->platform->widget) == widget) {
      next_sibling = above->pimpl_->platform->widget;
      break;
    }
  }
  if (next_sibling) {
    gtk_widget_insert_before(child_widget, widget, next_sibling);
  }
#else
  // gtk_fixed_put appends: the subviews meant to stay above the new one are
  // re-appended in order so the paint order matches the subview list.
  for (size_t i = index + 1; i < subviews.size(); ++i) {
    const auto& above = subviews[i];
    if (above && above->pimpl_ && above->pimpl_->platform) {
      MoveToEnd(widget, above->pimpl_->platform->widget);
    }
  }
#endif
}

void View::Impl::RemoveNativeSubview(Impl& child) {
  GtkWidget* widget = platform->widget;
  GtkWidget* child_widget = child.platform ? child.platform->widget : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget) || !child_widget || !GTK_IS_WIDGET(child_widget) ||
      gtk_widget_get_parent(child_widget) != widget) {
    return;
  }
  // The child's Platform keeps its reference: the widget survives for reuse.
  RemoveFromParent(widget, child_widget);
}

void View::Impl::SetNativeVisible(bool is_visible) {
  if (platform->widget) {
    gtk_widget_set_visible(platform->widget, is_visible ? TRUE : FALSE);
  }
}

void View::Impl::SetNativeEnabled(bool is_enabled) {
  if (platform->widget) {
    gtk_widget_set_sensitive(platform->widget, is_enabled ? TRUE : FALSE);
  }
}

bool View::Impl::IsNativeEnabled() const {
  if (!platform->widget) {
    return true;
  }
  return gtk_widget_get_sensitive(platform->widget) == TRUE;
}

void View::Impl::SetNativeBackgroundColor(Color color) {
  if (!platform->widget) {
    return;
  }
  platform->background_color = color;
  platform->ApplyCss(false);
  if (GTK_IS_DRAWING_AREA(platform->widget)) {
    gtk_widget_queue_draw(platform->widget);
  }
}

void View::Impl::SetNativeBorder(Color color, double width) {
  if (!platform->widget) {
    return;
  }
  const bool has_border = width > 0.0 && color.a != 0;
  const int64_t width_cpx = has_border ? static_cast<int64_t>(std::llround(width * 100.0)) : 0;
  const bool affects_layout =
      has_border != platform->last_has_border || width_cpx != platform->last_border_width_cpx;
#if NATIVEAPI_GTK4
  const int next_inset = DesiredGtkFixedBorderInset(*this);
  const int prev_inset = platform->applied_fixed_border_inset;
  if (next_inset != prev_inset) {
    platform->applied_fixed_border_inset = next_inset;
    if (GTK_IS_FIXED(platform->widget)) {
      const int delta = next_inset - prev_inset;
      for (const auto& subview : subviews) {
        if (!subview || !subview->pimpl_ || !subview->pimpl_->platform ||
            !subview->pimpl_->platform->widget) {
          continue;
        }
        GtkWidget* child_widget = subview->pimpl_->platform->widget;
        if (gtk_widget_get_parent(child_widget) != platform->widget) {
          continue;
        }
        int cur_x = 0;
        int cur_y = 0;
        GetFixedPosition(child_widget, &cur_x, &cur_y);
        gtk_fixed_move(GTK_FIXED(platform->widget), child_widget, cur_x - delta, cur_y - delta);
      }
    }
  }
#endif
  platform->ApplyCss(affects_layout);
  if (GTK_IS_DRAWING_AREA(platform->widget)) {
    gtk_widget_queue_draw(platform->widget);
  }
}

void View::Impl::SetNativeCornerRadius(double radius) {
  if (!platform->widget) {
    return;
  }
#if NATIVEAPI_GTK4
  const auto encoded = static_cast<uintptr_t>(
      std::llround(std::max(0.0, std::min(radius, 100000.0)) * 100.0));
  g_object_set_data(G_OBJECT(platform->widget), kClipRadiusKey,
                    reinterpret_cast<gpointer>(encoded));
#else
  (void)radius;
#endif
  platform->ApplyCss(false);
  if (GTK_IS_DRAWING_AREA(platform->widget)) {
    gtk_widget_queue_draw(platform->widget);
  }
}

void View::Impl::SetNativeOpacity(double value) {
  if (!platform->widget) {
    return;
  }
  gtk_widget_set_opacity(platform->widget, value);
}

void View::Impl::SetNativeClipToBounds(bool is_clip_to_bounds) {
  if (!platform->widget) {
    return;
  }
#if NATIVEAPI_GTK4
  const bool force_label_clip = GTK_IS_LABEL(platform->widget) && line_limit > 0;
  gtk_widget_set_overflow(platform->widget,
                          (is_clip_to_bounds || force_label_clip) ? GTK_OVERFLOW_HIDDEN
                                                                   : GTK_OVERFLOW_VISIBLE);
#else
  g_object_set_data(G_OBJECT(platform->widget), "nativeapi.clip_to_bounds",
                    is_clip_to_bounds ? GINT_TO_POINTER(1) : nullptr);
#endif
  if (GTK_IS_DRAWING_AREA(platform->widget)) {
    gtk_widget_queue_draw(platform->widget);
  }
}

void View::Impl::SetNativeHitTestVisible(bool is_hit_test_visible) {
  if (!platform->widget) {
    return;
  }
#if NATIVEAPI_GTK4
  gtk_widget_set_can_target(platform->widget, is_hit_test_visible ? TRUE : FALSE);
#else
  (void)is_hit_test_visible;
#endif
}

void View::Impl::SetNativeInactiveHoverEnabled(bool) {}

void View::Impl::SetNativeShadow(bool, Color, double, double, double) {
  if (!platform->widget) {
    return;
  }
  platform->ApplyCss(false);
}

void View::Impl::SetNativeTransform(double, double, double) {
  if (!platform->widget) {
    return;
  }
  platform->ApplyCss(false);
}

void View::Impl::SetNativeTooltip(const std::optional<std::string>& tooltip) {
  if (platform->widget) {
    gtk_widget_set_tooltip_text(platform->widget, tooltip ? tooltip->c_str() : nullptr);
  }
}

namespace {

const char* GtkCursorName(ViewCursor cursor) {
  switch (cursor) {
    case ViewCursor::Default:
      return "default";
    case ViewCursor::Pointer:
      return "pointer";
    case ViewCursor::Text:
      return "text";
    case ViewCursor::Crosshair:
      return "crosshair";
    case ViewCursor::Grab:
      return "grab";
    case ViewCursor::Grabbing:
      return "grabbing";
    case ViewCursor::ResizeHorizontal:
      return "ew-resize";
    case ViewCursor::ResizeVertical:
      return "ns-resize";
    case ViewCursor::NotAllowed:
      return "not-allowed";
    case ViewCursor::Inherit:
    default:
      return nullptr;
  }
}

#if !NATIVEAPI_GTK4
void ApplyGtk3Cursor(GtkWidget* widget, ViewCursor cursor) {
  if (!widget || !gtk_widget_get_realized(widget)) {
    return;
  }
  GdkWindow* gdk_window = gtk_widget_get_window(widget);
  if (!gdk_window) {
    return;
  }
  const char* name = GtkCursorName(cursor);
  if (!name) {
    gdk_window_set_cursor(gdk_window, nullptr);
    return;
  }
  GdkDisplay* display = gdk_window_get_display(gdk_window);
  GdkCursor* gdk_cursor = display ? gdk_cursor_new_from_name(display, name) : nullptr;
  gdk_window_set_cursor(gdk_window, gdk_cursor);
  if (gdk_cursor) {
    g_object_unref(gdk_cursor);
  }
}

void OnGtk3CursorRealize(GtkWidget* widget, gpointer user_data) {
  auto* impl = static_cast<ViewInternal::Impl*>(user_data);
  if (impl) {
    ApplyGtk3Cursor(widget, impl->cursor);
  }
}
#endif

}  // namespace

void View::Impl::SetNativeCursor(ViewCursor cursor) {
  if (!platform->widget) {
    return;
  }
#if NATIVEAPI_GTK4
  const char* name = GtkCursorName(cursor);
  if (name) {
    gtk_widget_set_cursor_from_name(platform->widget, name);
  } else {
    gtk_widget_set_cursor(platform->widget, nullptr);
  }
#else
  g_signal_handlers_disconnect_by_func(platform->widget,
                                       reinterpret_cast<gpointer>(OnGtk3CursorRealize), this);
  if (gtk_widget_get_realized(platform->widget)) {
    ApplyGtk3Cursor(platform->widget, cursor);
  } else if (cursor != ViewCursor::Inherit) {
    g_signal_connect(platform->widget, "realize", G_CALLBACK(OnGtk3CursorRealize), this);
  }
#endif
}

void View::Impl::SetNativeAccessibilityLabel(const std::optional<std::string>& label) {
  GtkWidget* target = platform->FocusWidget();
  if (!target) {
    return;
  }
  if (GTK_IS_LABEL(target)) {
    platform->SyncLabelAccessibility();
    return;
  }
#if NATIVEAPI_GTK4
  if (label) {
    gtk_accessible_update_property(GTK_ACCESSIBLE(target), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   label->c_str(), -1);
  } else {
    gtk_accessible_reset_property(GTK_ACCESSIBLE(target), GTK_ACCESSIBLE_PROPERTY_LABEL);
  }
#else
  if (AtkObject* accessible = gtk_widget_get_accessible(target)) {
    atk_object_set_name(accessible, label ? label->c_str() : nullptr);
  }
#endif
}

void View::Impl::NativeFocus() {
  GtkWidget* focusable = platform->FocusWidget();
  if (!focusable || !gtk_widget_is_sensitive(focusable) || !gtk_widget_get_visible(focusable)) {
    return;
  }
  if (gtk_widget_get_can_focus(focusable)) {
    gtk_widget_grab_focus(focusable);
  } else if (GtkWidget* inner = FindInnerPickerButton(focusable);
             inner && gtk_widget_get_can_focus(inner)) {
    gtk_widget_grab_focus(inner);
  }
}

void View::Impl::NativeBlur() {
  GtkWidget* focusable = platform->FocusWidget();
  if (!focusable) {
    return;
  }
  if (!IsNativeFocused()) {
#if NATIVEAPI_GTK4
    // Blurring a container/root view clears focus from any focused descendant.
    GtkRoot* root = gtk_widget_get_root(focusable);
    if (root && GTK_IS_WINDOW(root)) {
      GtkWidget* current = gtk_window_get_focus(GTK_WINDOW(root));
      if (current && (current == focusable || gtk_widget_is_ancestor(current, focusable))) {
        gtk_window_set_focus(GTK_WINDOW(root), nullptr);
      }
    }
#endif
    return;
  }
#if NATIVEAPI_GTK4
  GtkRoot* root = gtk_widget_get_root(focusable);
  if (root && GTK_IS_WINDOW(root)) {
    gtk_window_set_focus(GTK_WINDOW(root), nullptr);
  }
#else
  GtkWidget* toplevel = gtk_widget_get_toplevel(focusable);
  if (toplevel && GTK_IS_WINDOW(toplevel)) {
    gtk_window_set_focus(GTK_WINDOW(toplevel), nullptr);
  }
#endif
}

bool View::Impl::IsNativeFocused() const {
  GtkWidget* focusable = platform->FocusWidget();
  if (!focusable) {
    return false;
  }
  // is_focus: the toplevel's focus widget, whether or not the window is
  // active; has_focus would also demand an active window.
  if (gtk_widget_is_focus(focusable) == TRUE) {
    return true;
  }
  GtkWidget* top = ToplevelWindowOf(focusable);
  if (top && GTK_IS_WINDOW(top)) {
    GtkWidget* current = gtk_window_get_focus(GTK_WINDOW(top));
    if (current && (current == focusable || gtk_widget_is_ancestor(current, focusable))) {
      return true;
    }
  }
  return false;
}

ViewInteractionState View::Impl::GetNativeInteractionState() const {
  ViewInteractionState state{};
  GtkWidget* widget = platform ? platform->widget : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return state;
  }

  const bool is_checkbox = GTK_IS_CHECK_BUTTON(widget) != FALSE;
  const bool is_toggle = GTK_IS_SWITCH(widget) != FALSE;
#if NATIVEAPI_GTK4
  const bool is_picker = GTK_IS_DROP_DOWN(widget) != FALSE;
#else
  const bool is_picker = GTK_IS_COMBO_BOX(widget) != FALSE;
#endif
  const bool is_button = (GTK_IS_BUTTON(widget) != FALSE) && !is_checkbox;
  const bool is_slider = GTK_IS_RANGE(widget) != FALSE;
  const bool is_text = (GTK_IS_ENTRY(widget) != FALSE) || (platform->text_view != nullptr);
  const bool is_focusable =
      is_button || is_checkbox || is_toggle || is_picker || is_slider || is_text;
  const bool is_pressable = is_button || is_checkbox || is_toggle || is_picker;

  GtkWidget* top = ToplevelWindowOf(widget);
  const bool attached = top != nullptr && GTK_IS_WINDOW(top);
  const bool win_active = attached && gtk_window_is_active(GTK_WINDOW(top)) != FALSE;
  state.window_focused = win_active ? ViewStateValue::Active : ViewStateValue::Inactive;

  const GtkStateFlags flags = gtk_widget_get_state_flags(widget);
  const bool insensitive =
      (flags & GTK_STATE_FLAG_INSENSITIVE) != 0 || !gtk_widget_is_sensitive(widget);
  state.disabled = insensitive ? ViewStateValue::Active : ViewStateValue::Inactive;

  const bool visible_ok = gtk_widget_get_visible(widget) != FALSE;
  const bool can_interact = attached && visible_ok && !insensitive && hit_test_visible;

  if (is_focusable) {
    state.focused =
        (can_interact && IsNativeFocused()) ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.focused = ViewStateValue::NotApplicable;
  }

  GtkWidget* inner_btn = is_picker ? FindInnerPickerButton(widget) : nullptr;
  const GtkStateFlags inner_flags =
      inner_btn ? gtk_widget_get_state_flags(inner_btn) : static_cast<GtkStateFlags>(0);

  const bool hover_applicable = is_focusable || (GTK_IS_FIXED(widget) != FALSE);
  if (hover_applicable) {
    bool is_hovered = false;
    if (can_interact && !platform->suppress_stale_prelight) {
      is_hovered = platform->state_hovered || ((flags & GTK_STATE_FLAG_PRELIGHT) != 0) ||
                   ((inner_flags & GTK_STATE_FLAG_PRELIGHT) != 0);
    }
    state.hovered = is_hovered ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.hovered = ViewStateValue::NotApplicable;
  }

  if (is_pressable) {
    bool is_pressed = false;
    if (can_interact) {
#if NATIVEAPI_GTK4
      if (is_button || is_checkbox) {
        is_pressed = ((flags & GTK_STATE_FLAG_ACTIVE) != 0) || platform->state_pressed;
      } else if (is_toggle) {
        is_pressed = platform->state_pressed;
      } else if (is_picker) {
        is_pressed = ((inner_flags & GTK_STATE_FLAG_ACTIVE) != 0) || platform->state_pressed;
      }
#else
      if (is_button && !GTK_IS_TOGGLE_BUTTON(widget)) {
        is_pressed = ((flags & GTK_STATE_FLAG_ACTIVE) != 0) || platform->state_pressed;
      } else {
        // GTK 3 GtkToggleButton / GtkSwitch conflates GTK_STATE_FLAG_ACTIVE with
        // checked state; rely on pointer press/motion/release/grab-broken tracking.
        is_pressed = platform->state_pressed;
      }
#endif
    }
    state.pressed = is_pressed ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.pressed = ViewStateValue::NotApplicable;
  }

  if (is_checkbox) {
#if NATIVEAPI_GTK4
    const bool checked = gtk_check_button_get_active(GTK_CHECK_BUTTON(widget)) != FALSE;
#else
    const bool checked = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(widget)) != FALSE;
#endif
    state.checked = checked ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else if (is_toggle) {
    const bool checked = gtk_switch_get_active(GTK_SWITCH(widget)) != FALSE;
    state.checked = checked ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.checked = ViewStateValue::NotApplicable;
  }

  if (is_picker) {
#if NATIVEAPI_GTK4
    const bool unselected =
        g_object_get_data(G_OBJECT(widget), "NativeAPIDropDownUnselected") != nullptr;
    const bool selected =
        !unselected &&
        gtk_drop_down_get_selected(GTK_DROP_DOWN(widget)) != GTK_INVALID_LIST_POSITION;
#else
    const bool selected = gtk_combo_box_get_active(GTK_COMBO_BOX(widget)) >= 0;
#endif
    state.selected = selected ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.selected = ViewStateValue::NotApplicable;
  }

  return state;
}

void View::Impl::ResetNativeTransientInteractionState() {
  if (!platform) {
    return;
  }
  platform->state_hovered = false;
  platform->state_pressed = false;
  platform->state_press_tracking = false;
}

void View::Impl::SyncNativeWindowObservation() {
  if (platform) {
    platform->UpdateWindowObservers();
  }
}

void View::Impl::StartNativeListening() {
  platform->listening = true;
  platform->HookControl();
}

void View::Impl::StopNativeListening() {
  platform->listening = false;
  platform->UnhookControl();
}

void View::Impl::ObserveNativeResize(bool observe) {
  GtkWidget* widget = platform->widget;
  if (!widget) {
    return;
  }
#if NATIVEAPI_GTK4
  if (observe) {
    GtkWidget* size_widget = RootSizeWidget(widget);
    platform->last_width = -1;
    platform->last_height = -1;
    platform->last_scale = EffectiveWidgetScale(widget);
    if (!platform->scale_factor_id) {
      platform->scale_factor_id =
          g_signal_connect(widget, "notify::scale-factor", G_CALLBACK(OnRootScaleFactorNotify),
                           this);
    }
    if (IsNativeApiRootBox(size_widget)) {
      auto* box = reinterpret_cast<NativeApiRootBox*>(size_widget);
      box->on_allocated = OnRootBoxAllocated;
      box->user_data = this;
      // The window may have been allocated before its content view was wrapped.
      NotifyRootSizeObserved(this, gtk_widget_get_width(size_widget),
                             gtk_widget_get_height(size_widget));
    }
    if (!platform->resize_map_id) {
      platform->resize_map_id = g_signal_connect(widget, "map", G_CALLBACK(OnResizeMap), this);
      platform->resize_unmap_id = g_signal_connect(widget, "unmap", G_CALLBACK(OnResizeUnmap), this);
      if (gtk_widget_get_mapped(widget)) {
        OnResizeMap(widget, this);
      }
    }
#if GTK_CHECK_VERSION(4, 12, 0)
    AttachRootSurfaceScaleObserver(this);
#endif
  } else {
    DisconnectResize(*platform);
    if (platform->relayout_source_id) {
      g_source_remove(platform->relayout_source_id);
      platform->relayout_source_id = 0;
    }
  }
#else
  if (observe && platform->size_allocate_id == 0) {
    platform->last_width = -1;
    platform->last_height = -1;
    const int raw_scale = gtk_widget_get_scale_factor(widget);
    platform->last_scale = raw_scale > 0 ? static_cast<double>(raw_scale) : 1.0;
    // After GtkFixed has placed the children, so a relayout reads fresh
    // allocations.
    platform->size_allocate_id =
        g_signal_connect_after(widget, "size-allocate", G_CALLBACK(OnRootSizeAllocate), this);
    if (platform->scale_factor_id == 0) {
      platform->scale_factor_id =
          g_signal_connect(widget, "notify::scale-factor", G_CALLBACK(OnRootScaleFactorNotifyGtk3),
                           this);
    }
  } else if (!observe) {
    DisconnectSignal(widget, platform->size_allocate_id);
    DisconnectSignal(widget, platform->scale_factor_id);
    if (platform->relayout_source_id) {
      g_source_remove(platform->relayout_source_id);
      platform->relayout_source_id = 0;
    }
  }
#endif
}

bool View::IsSupported() {
  return true;
}

bool View::IsBackendSupported(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

bool View::SetDefaultBackend(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

ViewBackend View::GetDefaultBackend() {
  return ViewBackend::Native;
}

namespace {

bool HasLinuxFixedLineHeightPango() {
#if PANGO_VERSION_CHECK(1, 50, 0)
  return pango_version_check(1, 50, 0) == nullptr;
#else
  return false;
#endif
}

bool HasLinuxNumericFontWeightPango() {
  return pango_version_check(1, 44, 0) == nullptr;
}

bool HasLinuxTextViewFixedLineHeight() {
#if NATIVEAPI_GTK4
  // GTK 4.6 introduced CSS `line-height` support for GtkTextView.
  return gtk_check_version(4, 6, 0) == nullptr;
#else
  return false;
#endif
}

ViewFeatureSupport QueryLinuxPartialCaptureSupport(bool has_display) {
#if !NATIVEAPI_GTK4 || defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) || \
    defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
  (void)has_display;
  return ViewFeatureSupport::Unavailable;
#else
  if (!has_display) {
    return ViewFeatureSupport::Unknown;
  }
  // GTK 4 captures in-process GtkWindows via GtkWidgetPaintable + GSK Cairo
  // renderer and crops the frame; display capture and picker are unavailable.
  // Backend support is intentionally independent of ScreenCapturer::HasPermission().
  return ScreenCapturer::IsSupported() ? ViewFeatureSupport::Approximate
                                       : ViewFeatureSupport::Unavailable;
#endif
}

}  // namespace

uint64_t View::Impl::GetNativeFeatureContextToken(ViewBackend backend) {
  if (backend != ViewBackend::Native) {
    return 0;
  }
  GdkDisplay* display = gdk_display_get_default();
  uint64_t token = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(display)) << 2;
  if (IsMainThreadDispatchSupported()) {
    token |= 1ULL;
  }
  if (display != nullptr) {
    token |= 2ULL;
  }
  return token;
}

ViewFeatureSupport View::Impl::QueryNativeBackendFeatureSupport(ViewBackend backend,
                                                                ViewFeature feature) {
  if (backend != ViewBackend::Native) {
    return ViewFeatureSupport::Unavailable;
  }
  const bool has_display = gdk_display_get_default() != nullptr;
  switch (feature) {
    case ViewFeature::FixedLineHeight:
      if (!HasLinuxFixedLineHeightPango()) {
        return ViewFeatureSupport::StoredOnly;
      }
      return has_display ? ViewFeatureSupport::Native : ViewFeatureSupport::Unknown;
    case ViewFeature::TextTruncation:
      return has_display ? ViewFeatureSupport::Native : ViewFeatureSupport::Unknown;
    case ViewFeature::FontWeightResolution:
      if (!has_display) {
        return ViewFeatureSupport::Unknown;
      }
      return HasLinuxNumericFontWeightPango() ? ViewFeatureSupport::Native
                                              : ViewFeatureSupport::Approximate;
    case ViewFeature::RoundedCornerClipping:
#if NATIVEAPI_GTK4
      return has_display ? ViewFeatureSupport::Native : ViewFeatureSupport::Unknown;
#else
      return ViewFeatureSupport::StoredOnly;
#endif
    case ViewFeature::Antialiasing:
      return has_display ? ViewFeatureSupport::Native : ViewFeatureSupport::Unknown;
    case ViewFeature::PartialCapture:
      return QueryLinuxPartialCaptureSupport(has_display);
    case ViewFeature::FrameNotification:
      return IsMainThreadDispatchSupported() ? ViewFeatureSupport::Approximate
                                             : ViewFeatureSupport::Unavailable;
  }
  return ViewFeatureSupport::Unknown;
}

ViewFeatureSupport View::Impl::QueryNativeFeatureSupport(ViewFeature feature) const {
  if (feature == ViewFeature::PartialCapture) {
    return QueryLinuxPartialCaptureSupport(gdk_display_get_default() != nullptr);
  }
  if (!platform || !platform->widget || !GTK_IS_WIDGET(platform->widget)) {
    if (feature == ViewFeature::FrameNotification) {
      return ViewFeatureSupport::Unavailable;
    }
    return ViewFeatureSupport::Unknown;
  }
  if (feature == ViewFeature::FixedLineHeight && editor != nullptr) {
    return HasLinuxTextViewFixedLineHeight() ? ViewFeatureSupport::Native
                                             : ViewFeatureSupport::StoredOnly;
  }
  if (feature == ViewFeature::RoundedCornerClipping) {
#if NATIVEAPI_GTK4
    if (is_canvas || GTK_IS_DRAWING_AREA(platform->widget)) {
      // GtkDrawingArea skips CSS border-radius; only parent NativeApiFixed
      // rounded clip applies when oversized.
      return ViewFeatureSupport::Approximate;
    }
    return ViewFeatureSupport::Native;
#else
    return ViewFeatureSupport::StoredOnly;
#endif
  }
  if (feature == ViewFeature::FrameNotification) {
    return IsMainThreadDispatchSupported() ? ViewFeatureSupport::Approximate
                                           : ViewFeatureSupport::Unavailable;
  }
  return View::GetBackendFeatureSupport(backend, feature);
}

// ---------------------------------------------------------------------------
// Window::GetContentView
// ---------------------------------------------------------------------------

// The root view is a GtkFixed that fills the window. A GtkWindow is a GtkBin
// with a single child, and what that child is depends on who made the window:
//
// - A window this library created has no child: a GtkFixed is added as the
//   content (wrapped in NativeApiRootBox on GTK 4 so child frames do not lock
//   the window's minimum size) and the root view wraps it.
// - The child is already a GtkFixed: it is wrapped as is (the case above on a
//   second call, or a host that chose a GtkFixed itself).
// - The child is a host framework's widget (a Flutter FlView, say): it is moved
//   into a GtkOverlay as the main child and a pass-through GtkFixed is laid over
//   it, so native controls sit above the host content while the empty parts of
//   the overlay still deliver input to it. The overlay remembers its GtkFixed,
//   so every later call finds the same one. Moving the host widget re-parents
//   it once (it is unrealized and realized again); hosts that cannot survive
//   that should hand the window a GtkFixed themselves.
std::shared_ptr<View> Window::GetContentView() const {
  void* native = GetNativeObject();
  if (!native || !GTK_IS_WINDOW(native) || !View::IsSupported()) {
    return nullptr;
  }
  GtkWidget* window = GTK_WIDGET(native);
#if NATIVEAPI_GTK4
  if (gpointer popover_fixed =
          g_object_get_data(G_OBJECT(window), "NativeAPIGtk4PopoverContentFixed")) {
    GtkWidget* fixed = GTK_WIDGET(popover_fixed);
    if (GTK_IS_FIXED(fixed)) {
      return ContentViewFor(fixed);
    }
  }
  GtkWidget* child = gtk_window_get_child(GTK_WINDOW(window));
#else
  GtkWidget* child = gtk_bin_get_child(GTK_BIN(window));
#endif
  GtkWidget* fixed = nullptr;
  if (!child) {
    fixed = gtk_fixed_new();
    if (!fixed) {
      return nullptr;
    }
#if NATIVEAPI_GTK4
    GtkWidget* root_box = MakeNativeApiRootBox(fixed);
    g_object_set_data(G_OBJECT(root_box), kContentFixedKey, fixed);
    gtk_window_set_child(GTK_WINDOW(window), root_box);
#else
    gtk_container_add(GTK_CONTAINER(window), fixed);
    gtk_widget_show(fixed);
#endif
  } else if (GTK_IS_FIXED(child)) {
    fixed = child;
  } else if (gpointer marked = g_object_get_data(G_OBJECT(child), kContentFixedKey)) {
    fixed = GTK_WIDGET(marked);
  } else {
    GtkWidget* overlay = gtk_overlay_new();
    fixed = gtk_fixed_new();
    if (!overlay || !fixed) {
      return nullptr;
    }
    g_object_ref(child);
#if NATIVEAPI_GTK4
    gtk_window_set_child(GTK_WINDOW(window), nullptr);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), child);
    g_object_unref(child);
    gtk_widget_set_halign(fixed, GTK_ALIGN_FILL);
    gtk_widget_set_valign(fixed, GTK_ALIGN_FILL);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), fixed);
    gtk_widget_set_can_target(fixed, FALSE);
    g_object_set_data(G_OBJECT(overlay), kContentFixedKey, fixed);
    gtk_window_set_child(GTK_WINDOW(window), overlay);
#else
    gtk_container_remove(GTK_CONTAINER(window), child);
    gtk_container_add(GTK_CONTAINER(overlay), child);
    g_object_unref(child);
    gtk_widget_set_halign(fixed, GTK_ALIGN_FILL);
    gtk_widget_set_valign(fixed, GTK_ALIGN_FILL);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), fixed);
    gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(overlay), fixed, TRUE);
    g_object_set_data(G_OBJECT(overlay), kContentFixedKey, fixed);
    gtk_widget_show(fixed);
    gtk_widget_show(overlay);
    gtk_container_add(GTK_CONTAINER(window), overlay);
#endif
  }
  return ContentViewFor(fixed);
}

}  // namespace nativeapi
