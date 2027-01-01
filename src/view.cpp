#include "view.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <list>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "foundation/dispatcher.h"
#include "foundation/event_request_dispatch.h"
#include "foundation/font_runtime_state.h"
#include "image.h"
#include "view_impl.h"
#include "view_layout.h"
#include "window_close_dispatch.h"

namespace nativeapi {
namespace detail {
void InvalidateViewTextMetricsCache();
}  // namespace detail

namespace {

// Layout passes in progress on this thread, and a number per pass. Within one
// pass nothing changes size, so IntrinsicSize() measures each view once; a
// container's size depends on its whole subtree and would otherwise be
// measured again at every level above it.
thread_local int g_layout_depth = 0;
thread_local uint64_t g_layout_pass = 0;
thread_local size_t g_update_depth = 0;
thread_local bool g_flushing_updates = false;
using LayoutSet = std::unordered_set<ViewInternal::Impl*>;
thread_local LayoutSet* g_pending_layouts = nullptr;
struct LayoutQueue {
  LayoutSet entries;
  LayoutQueue() { g_pending_layouts = &entries; }
  ~LayoutQueue() { g_pending_layouts = nullptr; }
};

void InitializeLayoutQueue() {
  thread_local LayoutQueue queue;
}

using FrameSyncDeferredList = std::vector<std::weak_ptr<ViewFrameSyncState>>;
thread_local FrameSyncDeferredList* g_pending_frame_syncs = nullptr;
struct PendingFrameSyncQueue {
  FrameSyncDeferredList entries;
  PendingFrameSyncQueue() { g_pending_frame_syncs = &entries; }
  ~PendingFrameSyncQueue() { g_pending_frame_syncs = nullptr; }
};

void InitializeFrameSyncQueue() {
  thread_local PendingFrameSyncQueue queue;
}

std::atomic<uint64_t> g_next_frame_update_id{1};

uint64_t AllocateFrameUpdateId() {
  uint64_t id = g_next_frame_update_id.fetch_add(1, std::memory_order_relaxed);
  if (id == 0) {
    id = g_next_frame_update_id.fetch_add(1, std::memory_order_relaxed);
  }
  return id;
}

bool IsValidRequestedFrameStage(ViewFrameStage stage) {
  switch (stage) {
    case ViewFrameStage::LayoutCommitted:
    case ViewFrameStage::Painted:
    case ViewFrameStage::Presented:
    case ViewFrameStage::Capturable:
      return true;
    case ViewFrameStage::None:
    default:
      return false;
  }
}

int FrameStageRank(ViewFrameStage stage) {
  switch (stage) {
    case ViewFrameStage::None:
      return 0;
    case ViewFrameStage::LayoutCommitted:
      return 1;
    case ViewFrameStage::Painted:
      return 2;
    case ViewFrameStage::Presented:
      return 3;
    case ViewFrameStage::Capturable:
      return 4;
    default:
      return 0;
  }
}

bool IsTerminalAbortStatus(ViewFrameNotificationStatus status) {
  return status == ViewFrameNotificationStatus::WindowHidden ||
         status == ViewFrameNotificationStatus::WindowMinimized ||
         status == ViewFrameNotificationStatus::WindowClosed ||
         status == ViewFrameNotificationStatus::ViewDetached;
}

}  // namespace

struct ViewFrameSyncState : std::enable_shared_from_this<ViewFrameSyncState> {
  struct Waiter {
    uint64_t update_id = 0;
    ViewFrameStage requested_stage = ViewFrameStage::Capturable;
    std::weak_ptr<View> target_view;
    ViewId target_view_id = IdAllocator::kInvalidId;
  };

  std::weak_ptr<View> root_view;
  uint64_t latest_update_id = 0;
  bool deferred_for_batch = false;
  bool schedule_posted = false;
  bool fence_in_flight = false;
  uint64_t in_flight_revision = 0;
  uint64_t active_fence_token = 0;
  std::vector<Waiter> waiters;
};

namespace {

using PendingFrameWaiter = ViewFrameSyncState::Waiter;

void DispatchDirectFrameNotification(const std::shared_ptr<View>& target,
                                     uint64_t update_id,
                                     uint64_t presented_update_id,
                                     ViewFrameStage requested_stage,
                                     ViewFrameStage reached_stage,
                                     ViewFrameNotificationStatus status) {
  if (!target) {
    return;
  }
  auto& impl = ViewInternal::Of(*target);
  impl.pending_frame_waiters[update_id] = std::weak_ptr<ViewFrameSyncState>{};
  const auto backend = target->GetBackend();
  const ViewId view_id = target->GetId();
  std::weak_ptr<View> weak_target = target;
  auto deliver = [weak_target, view_id, update_id, presented_update_id, backend, requested_stage,
                  reached_stage, status]() {
    auto live = weak_target.lock();
    if (!live) {
      return;
    }
    auto& live_impl = ViewInternal::Of(*live);
    if (live_impl.pending_frame_waiters.erase(update_id) == 0) {
      return;
    }
    live_impl.Emit(ViewFrameNotificationEvent(view_id, update_id, presented_update_id, backend,
                                              requested_stage, reached_stage, status));
  };
  if (!RunOnMainThread(deliver)) {
    deliver();
  }
}

void DeliverTerminalWaitersNow(std::vector<PendingFrameWaiter>& waiters,
                               ViewFrameNotificationStatus status) {
  for (auto& w : waiters) {
    auto target = w.target_view.lock();
    if (!target) {
      continue;
    }
    auto& impl = ViewInternal::Of(*target);
    if (impl.pending_frame_waiters.erase(w.update_id) == 0) {
      continue;
    }
    impl.Emit(ViewFrameNotificationEvent(w.target_view_id, w.update_id, 0, target->GetBackend(),
                                         w.requested_stage, ViewFrameStage::None, status));
  }
}

void DeliverTerminalWaitersAsync(std::vector<PendingFrameWaiter> waiters,
                                 ViewFrameNotificationStatus status) {
  if (waiters.empty()) {
    return;
  }
  // Detach root link while keeping each update_id pending so CancelFrameNotification
  // or StopEventListening before the async turn can still suppress delivery.
  for (auto& w : waiters) {
    if (auto target = w.target_view.lock()) {
      auto& map = ViewInternal::Of(*target).pending_frame_waiters;
      auto it = map.find(w.update_id);
      if (it != map.end()) {
        it->second.reset();
      }
    }
  }
  auto shared = std::make_shared<std::vector<PendingFrameWaiter>>(std::move(waiters));
  auto deliver = [shared, status]() { DeliverTerminalWaitersNow(*shared, status); };
  if (!RunOnMainThread(deliver)) {
    deliver();
  }
}

void ScheduleFenceKickoff(const std::shared_ptr<ViewFrameSyncState>& sync);

void KickoffFence(const std::shared_ptr<ViewFrameSyncState>& sync) {
  if (!sync) {
    return;
  }
  sync->schedule_posted = false;
  if (sync->fence_in_flight || sync->deferred_for_batch || sync->waiters.empty()) {
    return;
  }

  // Prune waiters whose view expired or was already cancelled.
  sync->waiters.erase(
      std::remove_if(sync->waiters.begin(), sync->waiters.end(),
                     [](const PendingFrameWaiter& w) {
                       auto target = w.target_view.lock();
                       if (!target) return true;
                       return ViewInternal::Of(*target).pending_frame_waiters.count(w.update_id) ==
                              0;
                     }),
      sync->waiters.end());
  if (sync->waiters.empty()) {
    return;
  }

  auto root = sync->root_view.lock();
  if (!root || !ViewInternal::Of(*root).native) {
    auto doomed = std::move(sync->waiters);
    sync->waiters.clear();
    DeliverTerminalWaitersNow(doomed, ViewFrameNotificationStatus::ViewDetached);
    return;
  }

  auto& root_impl = ViewInternal::Of(*root);
  const ViewFrameNotificationStatus win_status = root_impl.QueryNativeFrameWindowState();
  if (win_status != ViewFrameNotificationStatus::Completed) {
    auto doomed = std::move(sync->waiters);
    sync->waiters.clear();
    DeliverTerminalWaitersNow(doomed, win_status);
    return;
  }

  ViewFrameStage max_requested = ViewFrameStage::LayoutCommitted;
  for (const auto& w : sync->waiters) {
    if (FrameStageRank(w.requested_stage) > FrameStageRank(max_requested)) {
      max_requested = w.requested_stage;
    }
  }

  const uint64_t fence_rev = sync->latest_update_id;
  const uint64_t fence_token = ++sync->active_fence_token;
  sync->fence_in_flight = true;
  sync->in_flight_revision = fence_rev;
  root_impl.BeginNativeFrameFence(fence_token, max_requested);
}

void ScheduleFenceKickoff(const std::shared_ptr<ViewFrameSyncState>& sync) {
  if (!sync || sync->schedule_posted || sync->fence_in_flight || sync->deferred_for_batch ||
      sync->waiters.empty()) {
    return;
  }
  sync->schedule_posted = true;
  std::weak_ptr<ViewFrameSyncState> weak_sync = sync;
  auto kickoff = [weak_sync]() {
    if (auto live = weak_sync.lock()) {
      KickoffFence(live);
    }
  };
  if (!RunOnMainThread(kickoff)) {
    kickoff();
  }
}

void FlushDeferredFrameSyncs() {
  if (!g_pending_frame_syncs || g_pending_frame_syncs->empty()) {
    return;
  }
  auto pending = std::move(*g_pending_frame_syncs);
  g_pending_frame_syncs->clear();
  for (auto& weak_sync : pending) {
    if (auto sync = weak_sync.lock()) {
      sync->deferred_for_batch = false;
      ScheduleFenceKickoff(sync);
    }
  }
}

bool SameFrame(Rectangle a, Rectangle b) {
  return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

uint64_t CanonicalDoubleBits(double value) {
  if (value == 0.0) {
    value = 0.0;  // Canonicalize -0.0 to +0.0.
  }
  uint64_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}

void HashCombine(size_t& seed, size_t value) noexcept {
  seed ^= value + static_cast<size_t>(0x9e3779b97f4a7c15ULL) + (seed << 6) + (seed >> 2);
}

std::atomic<uint64_t> g_text_metrics_cache_epoch{1};
std::atomic<uint64_t> g_feature_support_cache_epoch{1};

bool IsValidViewFeature(ViewFeature feature) {
  switch (feature) {
    case ViewFeature::FixedLineHeight:
    case ViewFeature::TextTruncation:
    case ViewFeature::FontWeightResolution:
    case ViewFeature::RoundedCornerClipping:
    case ViewFeature::Antialiasing:
    case ViewFeature::PartialCapture:
    case ViewFeature::FrameNotification:
      return true;
  }
  return false;
}

bool IsValidViewBackend(ViewBackend backend) {
  return backend == ViewBackend::Native || backend == ViewBackend::WinUI3;
}

struct FeatureSupportCacheKey {
  uint64_t epoch = 0;
  uint64_t context_token = 0;
  int backend = 0;
  int feature = 0;

  bool operator==(const FeatureSupportCacheKey& o) const {
    return epoch == o.epoch && context_token == o.context_token && backend == o.backend &&
           feature == o.feature;
  }
};

struct FeatureSupportCacheKeyHash {
  size_t operator()(const FeatureSupportCacheKey& k) const noexcept {
    size_t h = std::hash<uint64_t>{}(k.epoch);
    HashCombine(h, std::hash<uint64_t>{}(k.context_token));
    HashCombine(h, static_cast<size_t>(k.backend));
    HashCombine(h, static_cast<size_t>(k.feature));
    return h;
  }
};
std::atomic<uint64_t> g_last_seen_font_cache_epoch{0};

uint64_t SyncViewTextMetricsEpoch() {
  const uint64_t font_epoch = detail::GetFontCacheEpoch();
  uint64_t seen = g_last_seen_font_cache_epoch.load(std::memory_order_acquire);
  if (seen != font_epoch &&
      g_last_seen_font_cache_epoch.compare_exchange_strong(seen, font_epoch,
                                                           std::memory_order_acq_rel)) {
    detail::InvalidateViewTextMetricsCache();
  }
  return g_text_metrics_cache_epoch.load(std::memory_order_acquire) ^
         (font_epoch * 0x9e3779b97f4a7c15ULL);
}

struct TextMeasureCacheKey {
  uint64_t epoch = 0;
  int backend = 0;
  std::string text;
  std::string font_family;
  uint64_t font_size_bits = 0;
  int font_weight = 400;
  bool italic = false;
  uint64_t max_width_bits = 0;
  int line_limit = 0;
  int truncation_mode = 0;
  uint64_t line_spacing_bits = 0;
  uint64_t tracking_bits = 0;

  bool operator==(const TextMeasureCacheKey& o) const {
    return epoch == o.epoch && backend == o.backend && font_size_bits == o.font_size_bits &&
           font_weight == o.font_weight && italic == o.italic &&
           max_width_bits == o.max_width_bits && line_limit == o.line_limit &&
           truncation_mode == o.truncation_mode && line_spacing_bits == o.line_spacing_bits &&
           tracking_bits == o.tracking_bits && font_family == o.font_family && text == o.text;
  }
};

struct TextMeasureCacheKeyHash {
  size_t operator()(const TextMeasureCacheKey& k) const noexcept {
    size_t h = std::hash<std::string>{}(k.text);
    HashCombine(h, std::hash<std::string>{}(k.font_family));
    HashCombine(h, std::hash<uint64_t>{}(k.epoch));
    HashCombine(h, static_cast<size_t>(k.backend));
    HashCombine(h, std::hash<uint64_t>{}(k.font_size_bits));
    HashCombine(h, static_cast<size_t>(k.font_weight));
    HashCombine(h, static_cast<size_t>(k.italic ? 1 : 0));
    HashCombine(h, std::hash<uint64_t>{}(k.max_width_bits));
    HashCombine(h, static_cast<size_t>(k.line_limit));
    HashCombine(h, static_cast<size_t>(k.truncation_mode));
    HashCombine(h, std::hash<uint64_t>{}(k.line_spacing_bits));
    HashCombine(h, std::hash<uint64_t>{}(k.tracking_bits));
    return h;
  }
};

struct FontMetricsCacheKey {
  uint64_t epoch = 0;
  int backend = 0;
  std::string font_family;
  uint64_t font_size_bits = 0;
  int font_weight = 400;
  bool italic = false;

  bool operator==(const FontMetricsCacheKey& o) const {
    return epoch == o.epoch && backend == o.backend && font_size_bits == o.font_size_bits &&
           font_weight == o.font_weight && italic == o.italic && font_family == o.font_family;
  }
};

struct FontMetricsCacheKeyHash {
  size_t operator()(const FontMetricsCacheKey& k) const noexcept {
    size_t h = std::hash<std::string>{}(k.font_family);
    HashCombine(h, std::hash<uint64_t>{}(k.epoch));
    HashCombine(h, static_cast<size_t>(k.backend));
    HashCombine(h, std::hash<uint64_t>{}(k.font_size_bits));
    HashCombine(h, static_cast<size_t>(k.font_weight));
    HashCombine(h, static_cast<size_t>(k.italic ? 1 : 0));
    return h;
  }
};

template <typename Key, typename Value, typename Hash, size_t Capacity>
class BoundedLruCache {
 public:
  bool Get(const Key& key, Value* out) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = index_.find(key);
    if (it == index_.end()) {
      return false;
    }
    order_.splice(order_.begin(), order_, it->second);
    *out = it->second->second;
    return true;
  }

  void Put(const Key& key, const Value& value) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = index_.find(key);
    if (it != index_.end()) {
      it->second->second = value;
      order_.splice(order_.begin(), order_, it->second);
      return;
    }
    if (order_.size() >= Capacity) {
      index_.erase(order_.back().first);
      order_.pop_back();
    }
    order_.emplace_front(key, value);
    index_.emplace(order_.front().first, order_.begin());
  }

  void Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    order_.clear();
    index_.clear();
  }

 private:
  std::mutex mutex_;
  std::list<std::pair<Key, Value>> order_;
  std::unordered_map<Key, typename std::list<std::pair<Key, Value>>::iterator, Hash> index_;
};

BoundedLruCache<TextMeasureCacheKey, Size, TextMeasureCacheKeyHash, 1024>& TextMeasureCache() {
  static auto* cache =
      new BoundedLruCache<TextMeasureCacheKey, Size, TextMeasureCacheKeyHash, 1024>();
  return *cache;
}

BoundedLruCache<TextMeasureCacheKey, TextMetrics, TextMeasureCacheKeyHash, 1024>&
TextMetricsCache() {
  static auto* cache =
      new BoundedLruCache<TextMeasureCacheKey, TextMetrics, TextMeasureCacheKeyHash, 1024>();
  return *cache;
}

BoundedLruCache<FontMetricsCacheKey, FontMetrics, FontMetricsCacheKeyHash, 256>&
FontMetricsCache() {
  static auto* cache =
      new BoundedLruCache<FontMetricsCacheKey, FontMetrics, FontMetricsCacheKeyHash, 256>();
  return *cache;
}

BoundedLruCache<FeatureSupportCacheKey, ViewFeatureSupport, FeatureSupportCacheKeyHash, 128>&
FeatureSupportCache() {
  static auto* cache = new BoundedLruCache<FeatureSupportCacheKey, ViewFeatureSupport,
                                           FeatureSupportCacheKeyHash, 128>();
  return *cache;
}

bool HasOnlyAbsoluteAncestors(const ViewInternal::Impl* impl) {
  const ViewInternal::Impl* cur = impl;
  while (cur) {
    if (cur->layout != ViewLayout::Absolute || cur->host_layout) {
      return false;
    }
    auto parent_view = cur->parent.lock();
    cur = parent_view ? &ViewInternal::Of(*parent_view) : nullptr;
  }
  return true;
}

class LayoutPass {
 public:
  LayoutPass() {
    ++g_layout_depth;
    ++g_layout_pass;
  }
  ~LayoutPass() { --g_layout_depth; }
  LayoutPass(const LayoutPass&) = delete;
  LayoutPass& operator=(const LayoutPass&) = delete;
};

struct LiveViewRegistry {
  std::mutex mutex;
  std::unordered_map<ViewId, View*> by_id;
};

LiveViewRegistry& GetLiveViewRegistry() {
  // HandleTable can be constructed before the first view, so unregistering
  // its final views must remain safe during static teardown. Like the window
  // registry, this non-owning index outlives the process's static objects.
  static auto* registry = new LiveViewRegistry;
  return *registry;
}

void RegisterLiveView(ViewId id, View* view) {
  if (id == IdAllocator::kInvalidId || !view) {
    return;
  }
  auto& registry = GetLiveViewRegistry();
  std::lock_guard<std::mutex> lock(registry.mutex);
  registry.by_id[id] = view;
}

void UnregisterLiveView(ViewId id, View* view) {
  if (id == IdAllocator::kInvalidId) {
    return;
  }
  auto& registry = GetLiveViewRegistry();
  std::lock_guard<std::mutex> lock(registry.mutex);
  auto it = registry.by_id.find(id);
  if (it != registry.by_id.end() && it->second == view) {
    registry.by_id.erase(it);
  }
}

View* LookupLiveView(ViewId id) {
  if (id == IdAllocator::kInvalidId) {
    return nullptr;
  }
  auto& registry = GetLiveViewRegistry();
  std::lock_guard<std::mutex> lock(registry.mutex);
  auto it = registry.by_id.find(id);
  return it != registry.by_id.end() ? it->second : nullptr;
}

}  // namespace

namespace detail {

void InvalidateViewFeatureSupportCache() {
  g_feature_support_cache_epoch.fetch_add(1, std::memory_order_acq_rel);
  FeatureSupportCache().Clear();
}

void InvalidateViewTextMetricsCache() {
  g_text_metrics_cache_epoch.fetch_add(1, std::memory_order_acq_rel);
  TextMeasureCache().Clear();
  TextMetricsCache().Clear();
  FontMetricsCache().Clear();
  InvalidateViewFeatureSupportCache();
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Impl: the shared half
// ---------------------------------------------------------------------------

View* View::Impl::Root() const {
  View* view = owner;
  while (auto parent = view->pimpl_->parent.lock()) {
    view = parent.get();
  }
  return view;
}

View* View::Impl::LogicalParent() const {
  if (auto p = parent.lock()) {
    return p.get();
  }
  return scroll_host;
}

View* View::Impl::LogicalRoot() const {
  View* view = owner;
  for (int depth = 0; view && depth < 256; ++depth) {
    View* next = view->pimpl_->LogicalParent();
    if (!next || next == view) {
      break;
    }
    view = next;
  }
  return view;
}

std::shared_ptr<Window> View::Impl::OwningWindow() const {
  View* root = LogicalRoot();
  return (root && root->pimpl_) ? root->pimpl_->window.lock() : nullptr;
}

Rectangle View::Impl::IntersectRectangles(Rectangle a, Rectangle b) {
  const double a_w = std::max(0.0, a.width);
  const double a_h = std::max(0.0, a.height);
  const double b_w = std::max(0.0, b.width);
  const double b_h = std::max(0.0, b.height);
  const double left = std::max(a.x, b.x);
  const double top = std::max(a.y, b.y);
  const double right = std::min(a.x + a_w, b.x + b_w);
  const double bottom = std::min(a.y + a_h, b.y + b_h);
  if (right <= left || bottom <= top) {
    return Rectangle{left, top, 0.0, 0.0};
  }
  return Rectangle{left, top, right - left, bottom - top};
}

bool View::Impl::IsRectClippedBy(Rectangle original, Rectangle clip_rect, double eps) {
  if (original.width <= eps || original.height <= eps) {
    return false;
  }
  const Rectangle clipped = IntersectRectangles(original, clip_rect);
  return clipped.width < original.width - eps || clipped.height < original.height - eps ||
         clipped.x > original.x + eps || clipped.y > original.y + eps;
}

void View::Impl::FillSharedDiagnosticsBase(ViewDiagnostics& out) const {
  out.view_id = id;
  out.requested_backend = requested_backend;
  out.actual_backend = backend;
  out.backend_fell_back = (requested_backend != backend);
  if (has_requested_frame) {
    out.has_requested_frame = true;
    out.requested_frame = requested_frame;
  } else if (has_frame) {
    out.has_requested_frame = true;
    out.requested_frame = frame;
  } else if (is_root) {
    if (auto w = window.lock()) {
      const Size content = w->GetContentSize();
      out.has_requested_frame = true;
      out.requested_frame = Rectangle{0.0, 0.0, content.width, content.height};
    }
  }
}

void View::Impl::FinalizeDiagnostics(ViewDiagnostics& out) const {
  out.view_id = id;
  out.requested_backend = requested_backend;
  out.actual_backend = backend;
  out.backend_fell_back = (requested_backend != backend);

  if (!out.valid) {
    out.mounted = false;
    out.is_visible = false;
    out.has_window_scale_factor = false;
    out.window_scale_factor = 0.0;
    out.has_screen_bounds = false;
    out.has_visible_screen_bounds = false;
    return;
  }

  if (is_scroll_viewport && out.has_actual_frame && !out.has_content_overflow) {
    out.has_content_overflow = true;
    out.overflows_horizontally = scroll_content_size.width > out.actual_frame.width + 0.5;
    out.overflows_vertically = scroll_content_size.height > out.actual_frame.height + 0.5;
    out.clipped_by_self_overflow = out.overflows_horizontally || out.overflows_vertically;
  }

  // Defense-in-depth: secure fields never disclose glyph/line/ink/truncation geometry.
  if (out.text.is_secure) {
    out.text.has_line_count = false;
    out.text.line_count = 0;
    out.text.has_baselines = false;
    out.text.first_baseline = 0.0;
    out.text.last_baseline = 0.0;
    out.text.has_ink_bounds = false;
    out.text.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    out.text.has_layout_bounds = false;
    out.text.layout_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    out.text.has_truncation = false;
    out.text.is_truncated = false;
  }

  if (out.mounted) {
    if (auto w = OwningWindow()) {
      if (w->GetNativeObject() == nullptr || !detail::IsWindowCloseStateAlive(w->GetId())) {
        out.mounted = false;
      }
    } else {
      // The native host can outlive the last Window wrapper during teardown.
      out.mounted = false;
    }
  }

  if (!out.mounted) {
    out.has_window_scale_factor = false;
    out.window_scale_factor = 0.0;
    out.has_screen_bounds = false;
    out.screen_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    out.has_visible_screen_bounds = false;
    out.visible_screen_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    return;
  }

  if (auto w = OwningWindow()) {
    if (out.has_bounds_in_root && !out.has_screen_bounds) {
      const Point tl = w->ClientToScreen(Point{out.bounds_in_root.x, out.bounds_in_root.y});
      out.screen_bounds = Rectangle{tl.x, tl.y, out.bounds_in_root.width, out.bounds_in_root.height};
      out.has_screen_bounds = true;
    }
    if (out.has_visible_bounds && !out.has_visible_screen_bounds) {
      const Point vtl =
          w->ClientToScreen(Point{out.visible_bounds_in_root.x, out.visible_bounds_in_root.y});
      out.visible_screen_bounds =
          Rectangle{vtl.x, vtl.y, out.visible_bounds_in_root.width, out.visible_bounds_in_root.height};
      out.has_visible_screen_bounds = true;
    }
  }
}

void View::Impl::RelayoutTree() {
  // Walk up only through contiguous Row/Column ancestors; an Absolute parent
  // ignores its children's intrinsic sizes and only needs relayout itself if
  // this subtree has no explicit frame or a host_layout is installed on it.
  Impl* cur = this;
  while (auto parent_view = cur->parent.lock()) {
    Impl* parent_impl = parent_view->pimpl_.get();
    if (parent_impl->layout == ViewLayout::Absolute && !parent_impl->host_layout) {
      if (!cur->has_frame && !cur->is_root) {
        parent_impl->RequestLayout();
        return;
      }
      cur->RequestLayout();
      return;
    }
    cur = parent_impl;
  }
  cur->RequestLayout();
}

void View::Impl::RequestLayout() {
  if (g_update_depth > 0 || g_flushing_updates) {
    g_pending_layouts->insert(this);
    return;
  }
  LayoutPass pass;
  if (host_layout) {
    host_layout();
  }
  Relayout();
}

void View::Impl::InvalidateIntrinsicSize() {
  auto apply_intrinsic_frame = [this]() {
    const Rectangle target = AbsoluteFrame();
    const Rectangle before = GetNativeFrame();
    if (SameFrame(before, target)) return;
    SetNativeFrame(target);
    if (before.width != target.width || before.height != target.height) {
      EmitResizedIfNeeded();
      if (!subviews.empty()) RequestLayout();
    }
  };
  auto parent_view = parent.lock();
  if (!parent_view) {
    if (host_layout) {
      RequestLayout();
    } else if (!is_root && !has_frame) {
      apply_intrinsic_frame();
    }
    return;
  }
  if (parent_view->pimpl_->layout == ViewLayout::Absolute && !parent_view->pimpl_->host_layout) {
    // An Absolute parent's layout and intrinsic size never depend on a child's
    // intrinsic size. If this view has an explicit frame, nothing can change.
    if (!has_frame) apply_intrinsic_frame();
    return;
  }
  RelayoutTree();
}

void View::Impl::OnNativeResized() {
  if (is_root) {
    RequestLayout();
  }
  EmitResizedIfNeeded();
}

void View::Impl::EmitResizedIfNeeded() {
  if (!listening_events) {
    return;
  }
  auto lifetime = owner->weak_from_this().lock();
  if (editor) editor->ReportHeight();
  const Rectangle current = GetNativeFrame();
  const Size size{current.width, current.height};
  if (size.width != last_emitted_size.width || size.height != last_emitted_size.height) {
    last_emitted_size = size;
    Emit(ViewResizedEvent(id, size));
  }
}

bool View::Impl::EmitKeyEvent(int key_code,
                              bool is_key_down,
                              int modifiers,
                              std::string characters,
                              bool cancelable) {
  auto lifetime = owner ? owner->weak_from_this().lock() : nullptr;
  auto request = detail::EventRequestDispatch::Create(cancelable, [](bool) {});
  Emit(ViewKeyEvent(id, key_code, is_key_down, modifiers, std::move(characters), request));
  if (request) {
    detail::EventRequestDispatch::Finish(request);
    return cancelable && request->IsCancelled();
  }
  return false;
}

Size View::Impl::IntrinsicSize() const {
  if (g_layout_depth > 0 && measured_pass == g_layout_pass) {
    return measured;
  }
  Size size;
  if (layout == ViewLayout::Absolute || subviews.empty()) {
    size = GetNativeIntrinsicSize();
  } else {
    std::vector<LayoutChild> children;
    children.reserve(subviews.size());
    for (const auto& subview : subviews) {
      children.push_back(subview->pimpl_->AsLayoutChild());
    }
    size = ComputeStackContentSize(layout, padding, spacing, children);
  }
  if (g_layout_depth > 0) {
    measured = size;
    measured_pass = g_layout_pass;
  }
  return size;
}

LayoutChild View::Impl::AsLayoutChild() const {
  LayoutChild entry;
  entry.visible = visible;
  entry.preferred = preferred_size;
  entry.intrinsic = visible ? IntrinsicSize() : Size{0.0, 0.0};
  entry.flex = flex;
  entry.alignment = alignment;
  return entry;
}

Rectangle View::Impl::AbsoluteFrame() const {
  if (has_frame) {
    return frame;
  }
  const Size intrinsic = IntrinsicSize();
  return Rectangle{0.0, 0.0, intrinsic.width, intrinsic.height};
}

void View::Impl::Relayout() {
  if (g_pending_layouts)
    g_pending_layouts->erase(this);
  if (layout == ViewLayout::Absolute) {
    // Re-applied when a child's frame differs (including y-flip after a parent
    // height change on bottom-left platforms), while skipping unchanged frames
    // and avoiding recursion into untouched Absolute subtrees.
    for (const auto& subview : subviews) {
      auto& child = *subview->pimpl_;
      const Rectangle target = child.AbsoluteFrame();
      const Rectangle before = child.GetNativeFrame();
      const bool frame_changed = !SameFrame(before, target);
      const bool size_changed = before.width != target.width || before.height != target.height;
      if (frame_changed) {
        child.SetNativeFrame(target);
        if (size_changed) {
          child.EmitResizedIfNeeded();
        }
      }
      if (size_changed || child.layout != ViewLayout::Absolute ||
          (g_pending_layouts && g_pending_layouts->count(&child))) {
        child.Relayout();
      }
    }
    return;
  }
  if (!subviews.empty()) {
    std::vector<LayoutChild> children;
    children.reserve(subviews.size());
    for (const auto& subview : subviews) {
      children.push_back(subview->pimpl_->AsLayoutChild());
    }
    const Rectangle own = GetNativeFrame();
    const auto frames =
        ComputeStackLayout(layout, Size{own.width, own.height}, padding, spacing, children);
    for (size_t i = 0; i < subviews.size(); ++i) {
      if (children[i].visible) {
        subviews[i]->pimpl_->requested_frame = frames[i];
        subviews[i]->pimpl_->has_requested_frame = true;
        subviews[i]->pimpl_->SetNativeFrame(frames[i]);
        subviews[i]->pimpl_->EmitResizedIfNeeded();
      }
    }
  }
  for (const auto& subview : subviews) {
    subview->pimpl_->Relayout();
  }
}

void View::Impl::InvalidateTreeForScaleChange() {
  measured_pass = 0;
  if (editor) {
    editor->last_height = -1;
  }
  for (const auto& subview : subviews) {
    if (subview && subview->pimpl_) {
      subview->pimpl_->InvalidateTreeForScaleChange();
    }
  }
}

void View::Impl::ReapplyFramesForScaleChange() {
  if (g_pending_layouts)
    g_pending_layouts->erase(this);
  if (layout == ViewLayout::Absolute) {
    for (const auto& subview : subviews) {
      if (!subview || !subview->pimpl_) continue;
      auto& child = *subview->pimpl_;
      // Always re-apply from the unquantized logical `frame` (or freshly
      // measured intrinsic size) so physical pixels match the new scale on
      // frame 1 and repeated scale transitions never accumulate drift.
      child.SetNativeFrame(child.AbsoluteFrame());
      child.EmitResizedIfNeeded();
      child.ReapplyFramesForScaleChange();
    }
    return;
  }
  Relayout();
}

void View::Impl::RefreshTextEditorHeightsRecursive() {
  if (editor) {
    editor->ReportHeight();
  }
  for (const auto& subview : subviews) {
    if (subview && subview->pimpl_) {
      subview->pimpl_->RefreshTextEditorHeightsRecursive();
    }
  }
}

void View::Impl::OnNativeScaleChanged() {
  auto keep_alive = owner ? owner->weak_from_this().lock() : nullptr;
  View::BeginUpdates();
  InvalidateTreeForScaleChange();
  if (host_layout) {
    host_layout();
  }
  {
    LayoutPass pass;
    ReapplyFramesForScaleChange();
  }
  RefreshTextEditorHeightsRecursive();
  EmitResizedIfNeeded();
  View::EndUpdates();
}

void View::Impl::InitializeRoot(const std::shared_ptr<View>& view, std::weak_ptr<Window> window) {
  auto& impl = *view->pimpl_;
  impl.is_root = true;
  impl.window = std::move(window);
  impl.ObserveNativeResize(true);
}

// ---------------------------------------------------------------------------
// View
// ---------------------------------------------------------------------------

View::View() : pimpl_(std::make_unique<Impl>(this, nullptr, true)) {
  RegisterLiveView(pimpl_->id, this);
}

View::View(void* native_view) : pimpl_(std::make_unique<Impl>(this, native_view, false)) {
  RegisterLiveView(pimpl_->id, this);
}

View::View(NativeControl control) : pimpl_(std::make_unique<Impl>(this, control.native, true)) {
  RegisterLiveView(pimpl_->id, this);
}

View::~View() {
  if (pimpl_) {
    pimpl_->destroying = true;
    pimpl_->listening_events = false;
    pimpl_->has_last_interaction_state = false;
    pimpl_->ResetNativeTransientInteractionState();
  }
  ShutdownEmitter();
  pimpl_->CancelOwnFrameNotifications();
  if (pimpl_->is_root && pimpl_->frame_sync) {
    pimpl_->AbortNativeFrameFence(ViewFrameNotificationStatus::WindowClosed);
  } else {
    pimpl_->CancelNativeFrameFence();
  }
  UnregisterLiveView(pimpl_->id, this);
  // Main-thread TLS may already be gone when the process handle table releases
  // its last Views. Do not resurrect or access a destroyed update queue.
  if (g_pending_layouts)
    g_pending_layouts->erase(pimpl_.get());
  // Subviews must let go of their parent pointer before the native tree is
  // torn down, and a root stops watching the content view it never owned.
  for (const auto& subview : pimpl_->subviews) {
    subview->pimpl_->parent.reset();
  }
  if (pimpl_->is_root || pimpl_->listening_events) {
    pimpl_->ObserveNativeResize(false);
  }
}

ViewId View::GetId() const {
  return pimpl_->id;
}

ViewBackend View::GetBackend() const {
  return pimpl_->backend;
}

ViewFeatureSupport View::GetBackendFeatureSupport(ViewBackend backend, ViewFeature feature) {
  if (!IsValidViewFeature(feature)) {
    return ViewFeatureSupport::Unknown;
  }
  if (!IsValidViewBackend(backend)) {
    return ViewFeatureSupport::Unavailable;
  }
  const uint64_t epoch = g_feature_support_cache_epoch.load(std::memory_order_acquire);
  const uint64_t context_token = Impl::GetNativeFeatureContextToken(backend);
  const FeatureSupportCacheKey key{
      epoch,
      context_token,
      static_cast<int>(backend),
      static_cast<int>(feature),
  };
  ViewFeatureSupport cached = ViewFeatureSupport::Unknown;
  if (FeatureSupportCache().Get(key, &cached)) {
    return cached;
  }
  const ViewFeatureSupport resolved = Impl::QueryNativeBackendFeatureSupport(backend, feature);
  FeatureSupportCache().Put(key, resolved);
  return resolved;
}

ViewFeatureSupport View::GetFeatureSupport(ViewFeature feature) const {
  if (!IsValidViewFeature(feature)) {
    return ViewFeatureSupport::Unknown;
  }
  return pimpl_->QueryNativeFeatureSupport(feature);
}

void View::BeginUpdates() {
  if (g_update_depth++ == 0 && !g_flushing_updates) {
    InitializeLayoutQueue();
    Impl::BeginNativeUpdates();
  }
}

void View::EndUpdates(bool redraw) {
  if (g_update_depth == 0 || --g_update_depth != 0 || g_flushing_updates) {
    return;
  }
  g_flushing_updates = true;
  do {
    while (!g_pending_layouts->empty()) {
      auto* next = *g_pending_layouts->begin();
      // Lay out the highest dirty ancestor once. Descendant requests are
      // consumed by that traversal, including after a reparent in this batch.
      for (auto parent = next->parent.lock(); parent; parent = parent->pimpl_->parent.lock()) {
        if (g_pending_layouts->count(parent->pimpl_.get()))
          next = parent->pimpl_.get();
      }
      auto keep_alive = next->owner->weak_from_this().lock();
      LayoutPass pass;
      if (next->host_layout)
        next->host_layout();
      next->Relayout();
    }
    Impl::EndNativeUpdates(redraw);
    // Native position notifications may enqueue another layout. Drain that
    // work before returning, without recursively entering a partial layout.
    if (!g_pending_layouts->empty())
      Impl::BeginNativeUpdates();
  } while (!g_pending_layouts->empty());
  g_flushing_updates = false;
  FlushDeferredFrameSyncs();
}

bool View::IsUpdating() {
  // Synchronous native notifications during EndUpdates still observe a batch,
  // so hosts can defer their own work until its final publication boundary.
  return g_update_depth > 0 || g_flushing_updates;
}

void View::SetFrames(const std::vector<ViewFrameUpdate>& updates) {
  if (updates.empty()) {
    return;
  }
  BeginUpdates();
  for (const auto& entry : updates) {
    if (View* target = LookupLiveView(entry.view_id)) {
      auto keep_alive = target->weak_from_this().lock();
      target->SetFrame(entry.frame);
    }
  }
  EndUpdates();
}

namespace {

void NormalizeFontSizeAndWeight(double& font_size, int& font_weight) {
  if (!std::isfinite(font_size) || font_size < 0.0) font_size = 0.0;
  font_weight = font_weight <= 0 ? 400 : std::clamp(font_weight, 100, 900);
}

TextLayoutOptions NormalizeTextLayoutOptions(const TextLayoutOptions& options) {
  TextLayoutOptions normalized = options;
  NormalizeFontSizeAndWeight(normalized.font_size, normalized.font_weight);
  if (!std::isfinite(normalized.max_width) || normalized.max_width <= 0.0) {
    normalized.max_width = 0.0;
  }
  if (normalized.line_limit < 0) normalized.line_limit = 0;
  if (!std::isfinite(normalized.line_height) || normalized.line_height <= 0.0) {
    normalized.line_height = 0.0;
  }
  if (!std::isfinite(normalized.line_spacing)) normalized.line_spacing = 0.0;
  if (!std::isfinite(normalized.tracking)) normalized.tracking = 0.0;
  if (!std::isfinite(normalized.scale_factor) || normalized.scale_factor <= 0.0) {
    normalized.scale_factor = 0.0;
  }
  if (normalized.text_alignment != TextAlignment::Start &&
      normalized.text_alignment != TextAlignment::Center &&
      normalized.text_alignment != TextAlignment::End) {
    normalized.text_alignment = TextAlignment::Start;
  }
  return normalized;
}

std::vector<TextRun> NormalizeTextRuns(const std::vector<TextRun>& runs) {
  std::vector<TextRun> normalized;
  normalized.reserve(runs.size());
  for (const auto& run : runs) {
    TextRun copy = run;
    if (!std::isfinite(copy.font_size) || copy.font_size < 0.0) copy.font_size = 0.0;
    if (copy.font_weight < 0) {
      copy.font_weight = 0;
    } else if (copy.font_weight > 0) {
      copy.font_weight = std::clamp(copy.font_weight, 100, 900);
    }
    if (!std::isfinite(copy.tracking)) copy.tracking = 0.0;
    normalized.push_back(std::move(copy));
  }
  return normalized;
}

TextMeasureOptions NormalizeTextMeasureOptions(const TextMeasureOptions& options) {
  TextMeasureOptions normalized = options;
  NormalizeFontSizeAndWeight(normalized.font_size, normalized.font_weight);
  if (!std::isfinite(normalized.max_width) || normalized.max_width <= 0.0) {
    normalized.max_width = 0.0;
  }
  if (normalized.line_limit < 0) normalized.line_limit = 0;
  if (!std::isfinite(normalized.line_spacing)) normalized.line_spacing = 0.0;
  if (!std::isfinite(normalized.tracking)) normalized.tracking = 0.0;
  normalized.truncation_mode = NormalizeTextTruncationMode(normalized.truncation_mode);
  return normalized;
}

TextMeasureCacheKey MakeTextMeasureCacheKey(const std::string& text,
                                            const TextMeasureOptions& normalized) {
  return TextMeasureCacheKey{
      SyncViewTextMetricsEpoch(),
      static_cast<int>(View::GetDefaultBackend()),
      text,
      normalized.font_family,
      CanonicalDoubleBits(normalized.font_size),
      normalized.font_weight,
      normalized.italic,
      CanonicalDoubleBits(normalized.max_width),
      normalized.line_limit,
      static_cast<int>(normalized.truncation_mode),
      CanonicalDoubleBits(normalized.line_spacing),
      CanonicalDoubleBits(normalized.tracking),
  };
}

}  // namespace

Size View::MeasureText(const std::string& text, const TextMeasureOptions& options) {
  if (text.empty()) {
    return Size{0.0, 0.0};
  }
  const TextMeasureOptions normalized = NormalizeTextMeasureOptions(options);
  constexpr size_t kMaxCachedTextBytes = 4096;
  const bool cacheable = text.size() <= kMaxCachedTextBytes;
  TextMeasureCacheKey key;
  if (cacheable) {
    key = MakeTextMeasureCacheKey(text, normalized);
    Size cached{0.0, 0.0};
    if (TextMeasureCache().Get(key, &cached)) {
      return cached;
    }
  }
  const Size measured = Impl::MeasureNativeText(text, normalized);
  if (cacheable) {
    TextMeasureCache().Put(key, measured);
  }
  return measured;
}

TextMetrics View::MeasureTextMetrics(const std::string& text, const TextMeasureOptions& options) {
  const TextMeasureOptions normalized = NormalizeTextMeasureOptions(options);
  constexpr size_t kMaxCachedTextBytes = 4096;
  const bool cacheable = text.size() <= kMaxCachedTextBytes;
  TextMeasureCacheKey key;
  if (cacheable) {
    key = MakeTextMeasureCacheKey(text, normalized);
    TextMetrics cached{};
    if (TextMetricsCache().Get(key, &cached)) {
      return cached;
    }
  }
  const TextMetrics measured = Impl::MeasureNativeTextMetrics(text, normalized);
  if (cacheable && measured.valid) {
    TextMetricsCache().Put(key, measured);
  }
  return measured;
}

void View::Impl::FinalizeTextMetrics(TextMetrics& metrics, EdgeInsets backend_cushion) {
  auto clamp_non_neg = [](double value) -> double {
    return (std::isfinite(value) && value > 0.0) ? value : 0.0;
  };

  metrics.layout_bounds.x = 0.0;
  metrics.layout_bounds.y = 0.0;
  metrics.layout_bounds.width = clamp_non_neg(metrics.layout_bounds.width);
  metrics.layout_bounds.height = clamp_non_neg(metrics.layout_bounds.height);

  metrics.first_baseline = clamp_non_neg(metrics.first_baseline);
  metrics.last_baseline = clamp_non_neg(metrics.last_baseline);
  if (metrics.line_count < 0) {
    metrics.line_count = 0;
  }

  metrics.measured_size.width = clamp_non_neg(metrics.measured_size.width);
  metrics.measured_size.height = clamp_non_neg(metrics.measured_size.height);

  if (!metrics.valid || metrics.ink_source == TextInkMetricsSource::Unavailable ||
      !metrics.has_ink || !std::isfinite(metrics.ink_bounds.x) ||
      !std::isfinite(metrics.ink_bounds.y) || !std::isfinite(metrics.ink_bounds.width) ||
      !std::isfinite(metrics.ink_bounds.height) || metrics.ink_bounds.width <= 0.0 ||
      metrics.ink_bounds.height <= 0.0) {
    metrics.has_ink = false;
    metrics.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    metrics.clipped_ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    metrics.ink_overhang = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  } else {
    const double layout_l = metrics.layout_bounds.x;
    const double layout_t = metrics.layout_bounds.y;
    const double layout_r = layout_l + metrics.layout_bounds.width;
    const double layout_b = layout_t + metrics.layout_bounds.height;

    const double ink_l = metrics.ink_bounds.x;
    const double ink_t = metrics.ink_bounds.y;
    const double ink_r = ink_l + metrics.ink_bounds.width;
    const double ink_b = ink_t + metrics.ink_bounds.height;

    metrics.ink_overhang.left = clamp_non_neg(layout_l - ink_l);
    metrics.ink_overhang.top = clamp_non_neg(layout_t - ink_t);
    metrics.ink_overhang.right = clamp_non_neg(ink_r - layout_r);
    metrics.ink_overhang.bottom = clamp_non_neg(ink_b - layout_b);

    const double clip_l = std::max(layout_l, ink_l);
    const double clip_t = std::max(layout_t, ink_t);
    const double clip_r = std::min(layout_r, ink_r);
    const double clip_b = std::min(layout_b, ink_b);
    if (clip_r > clip_l && clip_b > clip_t) {
      metrics.clipped_ink_bounds = Rectangle{clip_l, clip_t, clip_r - clip_l, clip_b - clip_t};
    } else {
      metrics.clipped_ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    }
  }

  metrics.safety_margin.top = metrics.ink_overhang.top + clamp_non_neg(backend_cushion.top);
  metrics.safety_margin.right = metrics.ink_overhang.right + clamp_non_neg(backend_cushion.right);
  metrics.safety_margin.bottom =
      metrics.ink_overhang.bottom + clamp_non_neg(backend_cushion.bottom);
  metrics.safety_margin.left = metrics.ink_overhang.left + clamp_non_neg(backend_cushion.left);
}

FontMetrics View::MeasureFontMetrics(const FontMetricsOptions& options) {
  FontMetricsOptions normalized = options;
  NormalizeFontSizeAndWeight(normalized.font_size, normalized.font_weight);
  const FontMetricsCacheKey key{
      SyncViewTextMetricsEpoch(),
      static_cast<int>(View::GetDefaultBackend()),
      normalized.font_family,
      CanonicalDoubleBits(normalized.font_size),
      normalized.font_weight,
      normalized.italic,
  };
  FontMetrics cached{};
  if (FontMetricsCache().Get(key, &cached)) {
    return cached;
  }
  const FontMetrics result = Impl::MeasureNativeFontMetrics(normalized);
  if (result.valid) {
    FontMetricsCache().Put(key, result);
  }
  return result;
}

TextLayoutMetrics View::MeasureTextLayout(const std::string& text,
                                          const TextLayoutOptions& options) {
  return Impl::MeasureNativeTextLayout(text, NormalizeTextLayoutOptions(options));
}

TextLayoutMetrics View::MeasureTextRunsLayout(const std::vector<TextRun>& runs,
                                              const TextLayoutOptions& options) {
  return Impl::MeasureNativeTextRunsLayout(NormalizeTextRuns(runs),
                                           NormalizeTextLayoutOptions(options));
}

ControlMeasureResult View::MeasureControl(const ControlMeasureOptions& options,
                                          const std::vector<std::string>& items,
                                          std::shared_ptr<Window> window) {
  ControlMeasureOptions normalized = options;
  if (!std::isfinite(normalized.font_size) || normalized.font_size < 0.0) {
    normalized.font_size = 0.0;
  }
  if (normalized.font_weight < 0) {
    normalized.font_weight = 0;
  } else if (normalized.font_weight > 0) {
    normalized.font_weight = std::clamp(normalized.font_weight, 100, 900);
  }
  if (normalized.kind == ControlKind::Picker) {
    const int count = static_cast<int>(items.size());
    if (normalized.selected_index < 0 || normalized.selected_index >= count) {
      normalized.selected_index = -1;
    }
  } else {
    normalized.selected_index = -1;
  }

  ControlMeasureResult result = Impl::MeasureNativeControl(normalized, items, window);
  if (!std::isfinite(result.scale_factor) || result.scale_factor <= 0.0) {
    result.scale_factor = 1.0;
  }
  if (!result.valid || !std::isfinite(result.natural_size.width) ||
      !std::isfinite(result.natural_size.height) || result.natural_size.width < 0.0 ||
      result.natural_size.height < 0.0) {
    const ViewBackend backend = result.backend;
    const double scale = result.scale_factor;
    result = ControlMeasureResult{};
    result.backend = backend;
    result.scale_factor = scale;
    return result;
  }
  if (!result.has_minimum_size || !std::isfinite(result.minimum_size.width) ||
      !std::isfinite(result.minimum_size.height) || result.minimum_size.width < 0.0 ||
      result.minimum_size.height < 0.0) {
    result.has_minimum_size = false;
    result.minimum_size = Size{0.0, 0.0};
  }
  if (!result.has_content_insets || !std::isfinite(result.content_insets.top) ||
      !std::isfinite(result.content_insets.right) ||
      !std::isfinite(result.content_insets.bottom) ||
      !std::isfinite(result.content_insets.left) || result.content_insets.top < 0.0 ||
      result.content_insets.right < 0.0 || result.content_insets.bottom < 0.0 ||
      result.content_insets.left < 0.0) {
    result.has_content_insets = false;
    result.content_insets = EdgeInsets{0.0, 0.0, 0.0, 0.0};
  }
  if (!result.has_baseline || !std::isfinite(result.baseline_from_top) ||
      result.baseline_from_top < 0.0) {
    result.has_baseline = false;
    result.baseline_from_top = -1.0;
  }
  return result;
}

void View::ReleaseControlMeasureResources() {
  Impl::ReleaseNativeControlMeasureResources();
  detail::InvalidateViewTextMetricsCache();
}

namespace {

bool IsWideCodePoint(uint32_t cp) {
  return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0xA4CF) ||
         (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
         (cp >= 0xFE10 && cp <= 0xFE6F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
         (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x20000 && cp <= 0x2FFFD);
}

uint32_t DecodeUtf8(const std::string& text, size_t& index) {
  const auto byte0 = static_cast<unsigned char>(text[index]);
  if (byte0 < 0x80) {
    ++index;
    return byte0;
  }
  auto next_cont = [&](size_t offset) -> unsigned char {
    if (index + offset >= text.size()) {
      return 0;
    }
    return static_cast<unsigned char>(text[index + offset]);
  };
  if ((byte0 & 0xE0) == 0xC0 && index + 1 < text.size()) {
    const unsigned char b1 = next_cont(1);
    if ((b1 & 0xC0) == 0x80) {
      index += 2;
      return ((byte0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
    }
  } else if ((byte0 & 0xF0) == 0xE0 && index + 2 < text.size()) {
    const unsigned char b1 = next_cont(1);
    const unsigned char b2 = next_cont(2);
    if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
      index += 3;
      return ((byte0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
    }
  } else if ((byte0 & 0xF8) == 0xF0 && index + 3 < text.size()) {
    const unsigned char b1 = next_cont(1);
    const unsigned char b2 = next_cont(2);
    const unsigned char b3 = next_cont(3);
    if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
      index += 4;
      return ((byte0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
    }
  }
  ++index;
  return 0xFFFD;
}

double FallbackGlyphAdvance(uint32_t cp, double font_size, bool monospace, double weight_scale) {
  if (cp == '\t') {
    return font_size * (monospace ? 2.4 : 2.2) * weight_scale;
  }
  if (IsWideCodePoint(cp)) {
    return font_size * weight_scale;
  }
  if (monospace) {
    return font_size * 0.6 * weight_scale;
  }
  if (cp == ' ') {
    return font_size * 0.28 * weight_scale;
  }
  if (cp == 'i' || cp == 'l' || cp == 'I' || cp == '.' || cp == ',' || cp == ':' || cp == ';' ||
      cp == '!' || cp == '|') {
    return font_size * 0.30 * weight_scale;
  }
  if (cp == 'm' || cp == 'w' || cp == 'M' || cp == 'W') {
    return font_size * 0.78 * weight_scale;
  }
  return font_size * 0.55 * weight_scale;
}

}  // namespace

Size View::Impl::MeasureTextFallback(const std::string& text, const TextMeasureOptions& options) {
  if (text.empty()) {
    return Size{0.0, 0.0};
  }
  const double font_size = options.font_size > 0.0 ? options.font_size : 14.0;
  const double line_height = font_size * 1.25;
  const bool monospace =
      options.font_family == "monospace" || options.font_family == "ui-monospace";
  const double weight_scale = options.font_weight >= 600 ? 1.04 : 1.0;
  const double max_width = options.max_width > 0.0 ? options.max_width : 0.0;
  const int line_limit = options.line_limit > 0 ? options.line_limit : 0;

  auto measure_single_line = [&](const std::string& line) -> double {
    double w = 0.0;
    size_t chars = 0;
    size_t idx = 0;
    while (idx < line.size()) {
      const uint32_t cp = DecodeUtf8(line, idx);
      if (cp == '\r' || cp == '\n') continue;
      const double glyph_w = FallbackGlyphAdvance(cp, font_size, monospace, weight_scale);
      w += chars > 0 ? (glyph_w + options.tracking) : glyph_w;
      ++chars;
    }
    return std::max(0.0, w);
  };

  if (line_limit > 0) {
    const auto truncated = TruncateMultilineUtf8(text, max_width, line_limit,
                                                 options.truncation_mode, measure_single_line);
    if (truncated.truncated) {
      double max_line_w = 0.0;
      int lines = 1;
      size_t start = 0;
      for (size_t i = 0; i <= truncated.text.size(); ++i) {
        if (i == truncated.text.size() || truncated.text[i] == '\n') {
          max_line_w = std::max(max_line_w,
                                measure_single_line(truncated.text.substr(start, i - start)));
          if (i < truncated.text.size()) {
            ++lines;
            start = i + 1;
          }
        }
      }
      if (max_width > 0.0 && max_line_w > max_width) {
        max_line_w = max_width;
      }
      const double height =
          lines * line_height + (lines > 1 ? (lines - 1) * options.line_spacing : 0.0);
      return Size{std::max(0.0, max_line_w), std::max(0.0, height)};
    }
  }

  double max_line_width = 0.0;
  double current_line_width = 0.0;
  size_t current_line_chars = 0;
  int line_count = 1;

  auto finish_line = [&]() -> bool {
    max_line_width = std::max(max_line_width, current_line_width);
    if (line_limit > 0 && line_count >= line_limit) {
      return false;
    }
    ++line_count;
    current_line_width = 0.0;
    current_line_chars = 0;
    return true;
  };

  size_t i = 0;
  while (i < text.size()) {
    const uint32_t cp = DecodeUtf8(text, i);
    if (cp == '\r') {
      continue;
    }
    if (cp == '\n') {
      if (!finish_line()) {
        break;
      }
      continue;
    }
    const double glyph_w = FallbackGlyphAdvance(cp, font_size, monospace, weight_scale);
    const double step = current_line_chars > 0 ? (glyph_w + options.tracking) : glyph_w;
    if (max_width > 0.0 && current_line_chars > 0 && current_line_width + step > max_width) {
      if (!finish_line()) {
        break;
      }
      current_line_width = glyph_w;
      current_line_chars = 1;
    } else {
      current_line_width += step;
      ++current_line_chars;
    }
  }
  max_line_width = std::max(max_line_width, current_line_width);
  const double height = line_count * line_height +
                        (line_count > 1 ? (line_count - 1) * options.line_spacing : 0.0);
  return Size{std::max(0.0, max_line_width), std::max(0.0, height)};
}

Rectangle View::Impl::AccumulateBoundsInRoot(const Impl& root) const {
  const Rectangle own = GetNativeFrame();
  if (this == &root) {
    return Rectangle{0.0, 0.0, own.width, own.height};
  }
  double x = own.x;
  double y = own.y;
  auto current = parent.lock();
  while (current && current->pimpl_.get() != &root) {
    const Rectangle frame = current->pimpl_->GetNativeFrame();
    x += frame.x;
    y += frame.y;
    current = current->pimpl_->parent.lock();
  }
  return Rectangle{x, y, own.width, own.height};
}

bool View::RequestUpdate() {
  if (pimpl_->update_pending)
    return true;
  if (weak_from_this().expired())
    return false;
  pimpl_->update_pending = true;
  ++pimpl_->update_generation;
  if (pimpl_->RequestNativeUpdate())
    return true;
  pimpl_->update_pending = false;
  return false;
}

void View::CancelUpdate() {
  pimpl_->update_pending = false;
  ++pimpl_->update_generation;
}

bool View::IsUpdatePending() const {
  return pimpl_->update_pending;
}

ViewFrameStage View::GetGuaranteedFrameStage() const {
  if (!View::IsSupported() || !pimpl_->native) {
    return ViewFrameStage::None;
  }
  return pimpl_->GetGuaranteedNativeFrameStage();
}

uint64_t View::RequestFrameNotification(ViewFrameStage required_stage) {
  if (!IsValidRequestedFrameStage(required_stage)) {
    return 0;
  }
  auto self = weak_from_this().lock();
  if (!self) {
    return 0;
  }
  const uint64_t update_id = AllocateFrameUpdateId();
  if (!View::IsSupported() || !pimpl_->native) {
    DispatchDirectFrameNotification(self, update_id, 0, required_stage, ViewFrameStage::None,
                                    ViewFrameNotificationStatus::Unsupported);
    return update_id;
  }
  View* root_raw = pimpl_->Root();
  auto win = root_raw ? root_raw->GetWindow() : nullptr;
  auto root_shared = root_raw ? root_raw->weak_from_this().lock() : nullptr;
  if (!root_shared || !root_shared->pimpl_->is_root || !root_shared->pimpl_->native || !win ||
      !win->GetNativeObject()) {
    DispatchDirectFrameNotification(self, update_id, 0, required_stage, ViewFrameStage::None,
                                    ViewFrameNotificationStatus::ViewDetached);
    return update_id;
  }

  auto& root_impl = *root_shared->pimpl_;
  if (!root_impl.frame_sync) {
    root_impl.frame_sync = std::make_shared<ViewFrameSyncState>();
    root_impl.frame_sync->root_view = root_shared;
  }
  auto sync = root_impl.frame_sync;
  sync->latest_update_id = update_id;
  sync->waiters.push_back(PendingFrameWaiter{update_id, required_stage, self, pimpl_->id});
  pimpl_->pending_frame_waiters[update_id] = sync;

  if (IsUpdating()) {
    if (!sync->deferred_for_batch) {
      sync->deferred_for_batch = true;
      InitializeFrameSyncQueue();
      g_pending_frame_syncs->push_back(sync);
    }
  } else {
    ScheduleFenceKickoff(sync);
  }
  return update_id;
}

bool View::CancelFrameNotification(uint64_t update_id) {
  if (update_id == 0) {
    return false;
  }
  auto it = pimpl_->pending_frame_waiters.find(update_id);
  if (it == pimpl_->pending_frame_waiters.end()) {
    return false;
  }
  auto sync = it->second.lock();
  pimpl_->pending_frame_waiters.erase(it);
  if (sync) {
    sync->waiters.erase(
        std::remove_if(sync->waiters.begin(), sync->waiters.end(),
                       [update_id](const PendingFrameWaiter& w) {
                         return w.update_id == update_id;
                       }),
        sync->waiters.end());
    if (sync->waiters.empty()) {
      ++sync->active_fence_token;
      sync->fence_in_flight = false;
      sync->deferred_for_batch = false;
      if (auto root = sync->root_view.lock()) {
        ViewInternal::Of(*root).CancelNativeFrameFence();
      }
    }
  }
  return true;
}

void View::CancelAllFrameNotifications() {
  pimpl_->CancelOwnFrameNotifications();
}

bool View::HasPendingFrameNotifications() const {
  return !pimpl_->pending_frame_waiters.empty();
}

void View::Impl::CompleteNativeFrameFence(uint64_t fence_token,
                                          ViewFrameStage reached_stage,
                                          ViewFrameNotificationStatus status) {
  auto sync = frame_sync;
  if (!sync || !sync->fence_in_flight || fence_token != sync->active_fence_token) {
    return;
  }
  sync->fence_in_flight = false;
  CancelNativeFrameFence();

  if (IsTerminalAbortStatus(status)) {
    auto aborted = std::move(sync->waiters);
    sync->waiters.clear();
    DeliverTerminalWaitersNow(aborted, status);
    return;
  }

  const ViewFrameNotificationStatus win_status = QueryNativeFrameWindowState();
  if (win_status != ViewFrameNotificationStatus::Completed) {
    auto aborted = std::move(sync->waiters);
    sync->waiters.clear();
    DeliverTerminalWaitersNow(aborted, win_status);
    return;
  }

  const uint64_t fence_rev = sync->in_flight_revision;
  std::vector<PendingFrameWaiter> satisfied;
  std::vector<PendingFrameWaiter> remaining;
  satisfied.reserve(sync->waiters.size());
  for (auto& w : sync->waiters) {
    if (w.update_id <= fence_rev) {
      satisfied.push_back(std::move(w));
    } else {
      remaining.push_back(std::move(w));
    }
  }
  sync->waiters = std::move(remaining);

  if (!sync->waiters.empty() && !sync->deferred_for_batch) {
    ScheduleFenceKickoff(sync);
  }

  for (auto& w : satisfied) {
    auto target = w.target_view.lock();
    if (!target) {
      continue;
    }
    auto& target_impl = ViewInternal::Of(*target);
    if (target_impl.pending_frame_waiters.erase(w.update_id) == 0) {
      continue;
    }
    ViewFrameNotificationStatus waiter_status = ViewFrameNotificationStatus::Completed;
    uint64_t presented_id = 0;
    if (FrameStageRank(reached_stage) >= FrameStageRank(w.requested_stage)) {
      presented_id = fence_rev;
      waiter_status = (w.update_id < fence_rev) ? ViewFrameNotificationStatus::Coalesced
                                                : ViewFrameNotificationStatus::Completed;
    } else {
      presented_id = (reached_stage != ViewFrameStage::None) ? fence_rev : 0;
      waiter_status = (status == ViewFrameNotificationStatus::Unsupported ||
                       status == ViewFrameNotificationStatus::Unavailable)
                          ? status
                          : ViewFrameNotificationStatus::Unavailable;
    }
    target_impl.Emit(ViewFrameNotificationEvent(w.target_view_id, w.update_id, presented_id,
                                                target->GetBackend(), w.requested_stage,
                                                reached_stage, waiter_status));
  }
}

void View::Impl::AbortNativeFrameFence(ViewFrameNotificationStatus status) {
  auto sync = frame_sync;
  if (!sync) {
    return;
  }
  ++sync->active_fence_token;
  sync->fence_in_flight = false;
  sync->deferred_for_batch = false;
  CancelNativeFrameFence();
  if (sync->waiters.empty()) {
    return;
  }
  auto aborted = std::move(sync->waiters);
  sync->waiters.clear();
  DeliverTerminalWaitersAsync(std::move(aborted), status);
}

void View::Impl::CancelOwnFrameNotifications() {
  if (pending_frame_waiters.empty()) {
    return;
  }
  auto pending = std::move(pending_frame_waiters);
  pending_frame_waiters.clear();
  std::unordered_set<ViewFrameSyncState*> touched_syncs;
  std::vector<std::shared_ptr<ViewFrameSyncState>> keep_syncs;
  for (auto& [update_id, weak_sync] : pending) {
    if (auto sync = weak_sync.lock()) {
      sync->waiters.erase(
          std::remove_if(sync->waiters.begin(), sync->waiters.end(),
                         [update_id](const PendingFrameWaiter& w) {
                           return w.update_id == update_id;
                         }),
          sync->waiters.end());
      if (touched_syncs.insert(sync.get()).second) {
        keep_syncs.push_back(std::move(sync));
      }
    }
  }
  for (auto& sync : keep_syncs) {
    if (sync->waiters.empty()) {
      ++sync->active_fence_token;
      sync->fence_in_flight = false;
      sync->deferred_for_batch = false;
      if (auto root = sync->root_view.lock()) {
        ViewInternal::Of(*root).CancelNativeFrameFence();
      }
    }
  }
}

void View::Impl::DetachSubtreeFrameNotifications() {
  if (!pending_frame_waiters.empty()) {
    std::vector<PendingFrameWaiter> detached;
    std::unordered_set<ViewFrameSyncState*> touched_syncs;
    std::vector<std::shared_ptr<ViewFrameSyncState>> keep_syncs;
    for (auto& [update_id, weak_sync] : pending_frame_waiters) {
      if (auto sync = weak_sync.lock()) {
        for (auto it = sync->waiters.begin(); it != sync->waiters.end();) {
          if (it->update_id == update_id) {
            detached.push_back(std::move(*it));
            it = sync->waiters.erase(it);
          } else {
            ++it;
          }
        }
        weak_sync.reset();
        if (touched_syncs.insert(sync.get()).second) {
          keep_syncs.push_back(std::move(sync));
        }
      }
    }
    for (auto& sync : keep_syncs) {
      if (sync->waiters.empty()) {
        ++sync->active_fence_token;
        sync->fence_in_flight = false;
        sync->deferred_for_batch = false;
        if (auto root = sync->root_view.lock()) {
          ViewInternal::Of(*root).CancelNativeFrameFence();
        }
      }
    }
    if (!detached.empty()) {
      DeliverTerminalWaitersAsync(std::move(detached), ViewFrameNotificationStatus::ViewDetached);
    }
  }
  for (const auto& child : subviews) {
    if (child && child->pimpl_) {
      child->pimpl_->DetachSubtreeFrameNotifications();
    }
  }
}

bool View::Impl::DeliverUpdate(uint64_t generation) {
  if (!update_pending || generation != update_generation)
    return false;
  update_pending = false;
  Emit(ViewUpdatingEvent(id));
  return true;
}

bool View::Impl::PostUpdate() {
  const auto weak = owner->weak_from_this();
  const auto generation = update_generation;
  return RunOnMainThread([weak, generation] {
    if (auto view = weak.lock())
      ViewInternal::Of(*view).DeliverUpdate(generation);
  });
}

// === Tree ===

void View::AddSubview(std::shared_ptr<View> subview) {
  InsertSubview(pimpl_->subviews.size(), std::move(subview));
}

void View::InsertSubview(size_t index, std::shared_ptr<View> view) {
  if (!view || view.get() == this || !pimpl_->native || !view->pimpl_->native ||
      view->pimpl_->backend != pimpl_->backend) {
    return;
  }
  // No cycles: a view cannot be added under one of its own descendants.
  for (View* ancestor = this; ancestor != nullptr;) {
    if (ancestor == view.get()) {
      return;
    }
    auto parent = ancestor->pimpl_->parent.lock();
    ancestor = parent.get();
  }
  if (auto old_parent = view->pimpl_->parent.lock()) {
    old_parent->RemoveSubview(view);
  }
  index = std::min(index, pimpl_->subviews.size());
  view->pimpl_->ResetTransientInteractionStateRecursive(false);
  view->pimpl_->parent = weak_from_this();
  pimpl_->subviews.insert(pimpl_->subviews.begin() + static_cast<std::ptrdiff_t>(index), view);
  pimpl_->AddNativeSubview(*view->pimpl_, index);
  view->pimpl_->SyncWindowObservationRecursive(true);
  if (HasOnlyAbsoluteAncestors(pimpl_.get())) {
    LayoutPass pass;
    const Rectangle target = view->pimpl_->AbsoluteFrame();
    view->pimpl_->SetNativeFrame(target);
    view->pimpl_->EmitResizedIfNeeded();
    if (!view->pimpl_->subviews.empty() || view->pimpl_->host_layout) {
      view->pimpl_->RequestLayout();
    }
  } else {
    pimpl_->RelayoutTree();
  }
}

bool View::RemoveSubview(std::shared_ptr<View> subview) {
  if (!subview) {
    return false;
  }
  auto& subviews = pimpl_->subviews;
  auto it = std::find(subviews.begin(), subviews.end(), subview);
  if (it == subviews.end()) {
    return false;
  }
  return RemoveSubviewAt(static_cast<size_t>(it - subviews.begin()));
}

bool View::RemoveSubviewAt(size_t index) {
  auto& subviews = pimpl_->subviews;
  if (index >= subviews.size()) {
    return false;
  }
  // Keep the subview alive past the erase: the caller may hold no reference.
  std::shared_ptr<View> view = subviews[index];
  subviews.erase(subviews.begin() + static_cast<std::ptrdiff_t>(index));
  view->pimpl_->parent.reset();
  view->pimpl_->DetachSubtreeFrameNotifications();
  pimpl_->RemoveNativeSubview(*view->pimpl_);
  view->pimpl_->ResetTransientInteractionStateRecursive(true);
  view->pimpl_->SyncWindowObservationRecursive(true);
  if (!HasOnlyAbsoluteAncestors(pimpl_.get())) {
    pimpl_->RelayoutTree();
  }
  return true;
}

void View::ClearSubviews() {
  BeginUpdates();
  while (!pimpl_->subviews.empty()) {
    RemoveSubviewAt(pimpl_->subviews.size() - 1);
  }
  EndUpdates();
}

size_t View::GetSubviewCount() const {
  return pimpl_->subviews.size();
}

std::shared_ptr<View> View::GetSubviewAt(size_t index) const {
  if (index >= pimpl_->subviews.size()) {
    return nullptr;
  }
  return pimpl_->subviews[index];
}

std::vector<std::shared_ptr<View>> View::GetSubviews() const {
  return pimpl_->subviews;
}

std::shared_ptr<View> View::GetParent() const {
  return pimpl_->parent.lock();
}

std::shared_ptr<Window> View::GetWindow() const {
  return pimpl_->Root()->pimpl_->window.lock();
}

// === Geometry & layout ===

void View::SetFrame(Rectangle frame) {
  if (pimpl_->is_root) {
    return;
  }
  pimpl_->frame = frame;
  pimpl_->has_frame = true;
  pimpl_->requested_frame = frame;
  pimpl_->has_requested_frame = true;
  auto parent = pimpl_->parent.lock();
  if (!parent || parent->pimpl_->layout == ViewLayout::Absolute) {
    const auto before = pimpl_->GetNativeFrame();
    if (SameFrame(before, frame))
      return;
    pimpl_->SetNativeFrame(frame);
    // Absolute geometry cannot change the parent's intrinsic size. A pure
    // translation also leaves all local child frames and measurements intact.
    if (before.width != frame.width || before.height != frame.height) {
      pimpl_->RequestLayout();
      pimpl_->EmitResizedIfNeeded();
    }
  }
}

Rectangle View::GetFrame() const {
  return pimpl_->GetNativeFrame();
}

Rectangle View::GetBoundsInRoot() const {
  if (!pimpl_->native) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  const View* root = pimpl_->Root();
  if (!root || !root->pimpl_ || !root->pimpl_->native) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }
  return pimpl_->GetNativeBoundsInRoot(*root->pimpl_);
}

ViewDiagnostics View::GetDiagnostics() const {
  if (!pimpl_) {
    return ViewDiagnostics{};
  }
  return pimpl_->GetNativeDiagnostics();
}

void View::SetPreferredSize(Size size) {
  if (pimpl_->preferred_size.width == size.width && pimpl_->preferred_size.height == size.height)
    return;
  pimpl_->preferred_size = size;
  if (auto parent = pimpl_->parent.lock();
      (parent && parent->pimpl_->layout != ViewLayout::Absolute) || pimpl_->host_layout) {
    pimpl_->RelayoutTree();
  }
}

Size View::GetPreferredSize() const {
  return pimpl_->preferred_size;
}

Size View::GetIntrinsicSize() const {
  return pimpl_->IntrinsicSize();
}

void View::SetFlex(double flex) {
  flex = std::max(0.0, flex);
  if (pimpl_->flex == flex) return;
  pimpl_->flex = flex;
  if (auto p = pimpl_->parent.lock(); p && p->pimpl_->layout != ViewLayout::Absolute) {
    pimpl_->RelayoutTree();
  }
}

double View::GetFlex() const { return pimpl_->flex; }

void View::SetAlignment(ViewAlignment alignment) {
  if (pimpl_->alignment == alignment) return;
  pimpl_->alignment = alignment;
  if (auto p = pimpl_->parent.lock(); p && p->pimpl_->layout != ViewLayout::Absolute) {
    pimpl_->RelayoutTree();
  }
}

ViewAlignment View::GetAlignment() const { return pimpl_->alignment; }

void View::SetLayout(ViewLayout layout) {
  if (pimpl_->layout == layout) return;
  pimpl_->layout = layout;
  pimpl_->RelayoutTree();
}

ViewLayout View::GetLayout() const { return pimpl_->layout; }

void View::SetSpacing(double spacing) {
  spacing = std::max(0.0, spacing);
  if (pimpl_->spacing == spacing) return;
  pimpl_->spacing = spacing;
  if (pimpl_->layout != ViewLayout::Absolute) pimpl_->RelayoutTree();
}

double View::GetSpacing() const { return pimpl_->spacing; }

void View::SetPadding(EdgeInsets padding) {
  const auto old = pimpl_->padding;
  if (old.top == padding.top && old.right == padding.right && old.bottom == padding.bottom &&
      old.left == padding.left) {
    return;
  }
  pimpl_->padding = padding;
  if (pimpl_->layout != ViewLayout::Absolute) pimpl_->RelayoutTree();
}

EdgeInsets View::GetPadding() const { return pimpl_->padding; }

// === Appearance & state ===

void View::SetVisible(bool is_visible) {
  if (pimpl_->owned && pimpl_->visible == is_visible)
    return;
  pimpl_->visible = is_visible;
  if (!is_visible) {
    pimpl_->ResetTransientInteractionStateRecursive(false);
  }
  pimpl_->SetNativeVisible(is_visible);
  if (!is_visible) {
    pimpl_->ResetTransientInteractionStateRecursive(true);
  } else {
    pimpl_->NotifyInteractionStateChanged();
  }
  if (auto parent = pimpl_->parent.lock();
      parent && parent->pimpl_->layout != ViewLayout::Absolute) {
    pimpl_->RelayoutTree();
  } else if (pimpl_->host_layout) {
    pimpl_->RequestLayout();
  }
}

bool View::IsVisible() const {
  return pimpl_->visible;
}

void View::SetEnabled(bool is_enabled) {
  if (pimpl_->IsNativeEnabled() == is_enabled)
    return;
  if (!is_enabled) {
    pimpl_->ResetNativeTransientInteractionState();
  }
  pimpl_->SetNativeEnabled(is_enabled);
  if (!is_enabled) {
    pimpl_->ResetNativeTransientInteractionState();
  }
  pimpl_->NotifyInteractionStateChanged();
}

bool View::IsEnabled() const {
  return pimpl_->IsNativeEnabled();
}

void View::SetBackgroundColor(Color color) {
  if (pimpl_->background_color.ToRGBA() == color.ToRGBA())
    return;
  pimpl_->background_color = color;
  pimpl_->SetNativeBackgroundColor(color);
}

Color View::GetBackgroundColor() const {
  return pimpl_->background_color;
}

void View::SetBorder(const Color& color, double width) {
  if (!std::isfinite(width) || width < 0.0) {
    width = 0.0;
  }
  if (pimpl_->border_color.ToRGBA() == color.ToRGBA() && pimpl_->border_width == width) {
    return;
  }
  pimpl_->border_color = color;
  pimpl_->border_width = width;
  pimpl_->SetNativeBorder(color, width);
}

Color View::GetBorderColor() const {
  return pimpl_->border_color;
}

double View::GetBorderWidth() const {
  return pimpl_->border_width;
}

void View::SetCornerRadius(double radius) {
  if (!std::isfinite(radius) || radius < 0.0) {
    radius = 0.0;
  }
  if (pimpl_->corner_radius == radius) {
    return;
  }
  pimpl_->corner_radius = radius;
  pimpl_->SetNativeCornerRadius(radius);
}

double View::GetCornerRadius() const {
  return pimpl_->corner_radius;
}

void View::SetOpacity(double opacity) {
  if (!std::isfinite(opacity)) {
    return;
  }
  opacity = std::clamp(opacity, 0.0, 1.0);
  if (pimpl_->opacity == opacity) {
    return;
  }
  pimpl_->opacity = opacity;
  pimpl_->SetNativeOpacity(opacity);
}

double View::GetOpacity() const {
  return pimpl_->opacity;
}

void View::SetClipToBounds(bool is_clip_to_bounds) {
  if (pimpl_->clip_to_bounds == is_clip_to_bounds) {
    return;
  }
  pimpl_->clip_to_bounds = is_clip_to_bounds;
  pimpl_->SetNativeClipToBounds(is_clip_to_bounds);
}

bool View::IsClipToBounds() const {
  return pimpl_->clip_to_bounds;
}

void View::SetHitTestVisible(bool is_hit_test_visible) {
  if (pimpl_->hit_test_visible == is_hit_test_visible) {
    return;
  }
  pimpl_->hit_test_visible = is_hit_test_visible;
  if (!is_hit_test_visible) {
    pimpl_->ResetNativeTransientInteractionState();
  }
  pimpl_->SetNativeHitTestVisible(is_hit_test_visible);
  pimpl_->NotifyInteractionStateChanged();
}

bool View::IsHitTestVisible() const {
  return pimpl_->hit_test_visible;
}

void View::SetInactiveHoverEnabled(bool is_inactive_hover_enabled) {
  if (pimpl_->inactive_hover_enabled == is_inactive_hover_enabled) {
    return;
  }
  pimpl_->inactive_hover_enabled = is_inactive_hover_enabled;
  pimpl_->SetNativeInactiveHoverEnabled(is_inactive_hover_enabled);
}

bool View::IsInactiveHoverEnabled() const {
  return pimpl_->inactive_hover_enabled;
}

void View::SetShadow(const Color& color, double radius, double offset_x, double offset_y) {
  if (!std::isfinite(radius) || radius < 0.0) {
    radius = 0.0;
  }
  if (!std::isfinite(offset_x)) {
    offset_x = 0.0;
  }
  if (!std::isfinite(offset_y)) {
    offset_y = 0.0;
  }
  if (pimpl_->has_shadow && pimpl_->shadow_color.ToRGBA() == color.ToRGBA() &&
      pimpl_->shadow_radius == radius && pimpl_->shadow_offset_x == offset_x &&
      pimpl_->shadow_offset_y == offset_y) {
    return;
  }
  pimpl_->has_shadow = true;
  pimpl_->shadow_color = color;
  pimpl_->shadow_radius = radius;
  pimpl_->shadow_offset_x = offset_x;
  pimpl_->shadow_offset_y = offset_y;
  pimpl_->SetNativeShadow(true, color, radius, offset_x, offset_y);
}

void View::ClearShadow() {
  if (!pimpl_->has_shadow) {
    return;
  }
  pimpl_->has_shadow = false;
  pimpl_->shadow_color = Color{0, 0, 0, 0};
  pimpl_->shadow_radius = 0.0;
  pimpl_->shadow_offset_x = 0.0;
  pimpl_->shadow_offset_y = 0.0;
  pimpl_->SetNativeShadow(false, pimpl_->shadow_color, 0.0, 0.0, 0.0);
}

bool View::HasShadow() const {
  return pimpl_->has_shadow;
}

void View::SetTransform(double scale_x, double scale_y, double rotation_degrees) {
  if (!std::isfinite(scale_x) || !std::isfinite(scale_y) || !std::isfinite(rotation_degrees)) {
    return;
  }
  if (pimpl_->scale_x == scale_x && pimpl_->scale_y == scale_y &&
      pimpl_->rotation_degrees == rotation_degrees) {
    return;
  }
  pimpl_->scale_x = scale_x;
  pimpl_->scale_y = scale_y;
  pimpl_->rotation_degrees = rotation_degrees;
  pimpl_->SetNativeTransform(scale_x, scale_y, rotation_degrees);
}

void View::ResetTransform() {
  SetTransform(1.0, 1.0, 0.0);
}

void View::SetTooltip(const std::optional<std::string>& tooltip) {
  if (pimpl_->tooltip == tooltip)
    return;
  pimpl_->tooltip = tooltip;
  pimpl_->SetNativeTooltip(tooltip);
}

std::optional<std::string> View::GetTooltip() const {
  return pimpl_->tooltip;
}

ViewCursor View::Impl::EffectiveCursor() const {
  const View::Impl* cur = this;
  while (cur) {
    if (cur->cursor != ViewCursor::Inherit) {
      return cur->cursor;
    }
    auto p = cur->parent.lock();
    cur = p ? p->pimpl_.get() : nullptr;
  }
  return ViewCursor::Inherit;
}

void View::SetCursor(ViewCursor cursor) {
  if (pimpl_->cursor == cursor)
    return;
  pimpl_->cursor = cursor;
  pimpl_->SetNativeCursor(cursor);
}

ViewCursor View::GetCursor() const {
  return pimpl_->cursor;
}

void View::SetAccessibilityLabel(const std::optional<std::string>& label) {
  if (pimpl_->accessibility_label == label)
    return;
  pimpl_->accessibility_label = label;
  pimpl_->SetNativeAccessibilityLabel(label);
}

std::optional<std::string> View::GetAccessibilityLabel() const {
  return pimpl_->accessibility_label;
}

void View::Focus() {
  pimpl_->NativeFocus();
  pimpl_->NotifyInteractionStateChanged();
}

void View::Blur() {
  pimpl_->NativeBlur();
  pimpl_->NotifyInteractionStateChanged();
}

bool View::IsFocused() const {
  return pimpl_->IsNativeFocused();
}

ViewInteractionState View::Impl::QueryInteractionState() const {
  if (destroying || !native) {
    return ViewInteractionState{};
  }
  return GetNativeInteractionState();
}

void View::Impl::NotifyInteractionStateChanged() {
  if (destroying || !listening_events || !owner) {
    return;
  }
  auto lifetime = owner->weak_from_this().lock();
  const ViewInteractionState current = QueryInteractionState();
  if (has_last_interaction_state && SameInteractionState(last_interaction_state, current)) {
    return;
  }
  has_last_interaction_state = true;
  last_interaction_state = current;
  Emit(ViewInteractionStateChangedEvent(id, current));
}

void View::Impl::ResetTransientInteractionStateRecursive(bool notify) {
  ResetNativeTransientInteractionState();
  if (notify && !destroying && listening_events) {
    NotifyInteractionStateChanged();
  }
  for (const auto& subview : subviews) {
    if (subview && subview->pimpl_) {
      subview->pimpl_->ResetTransientInteractionStateRecursive(notify);
    }
  }
}

void View::Impl::SyncWindowObservationRecursive(bool notify) {
  SyncNativeWindowObservation();
  if (notify && !destroying && listening_events) {
    NotifyInteractionStateChanged();
  }
  for (const auto& subview : subviews) {
    if (subview && subview->pimpl_) {
      subview->pimpl_->SyncWindowObservationRecursive(notify);
    }
  }
}

ViewInteractionState View::GetInteractionState() const {
  return pimpl_->QueryInteractionState();
}

void View::StartEventListening() {
  pimpl_->listening_events = true;
  const Rectangle current = pimpl_->GetNativeFrame();
  pimpl_->last_emitted_size = Size{current.width, current.height};
  if (!pimpl_->is_root) {
    pimpl_->ObserveNativeResize(true);
  }
  pimpl_->StartNativeListening();
  pimpl_->SyncNativeWindowObservation();
  pimpl_->last_interaction_state = pimpl_->QueryInteractionState();
  pimpl_->has_last_interaction_state = true;
}

void View::StopEventListening() {
  pimpl_->listening_events = false;
  pimpl_->has_last_interaction_state = false;
  pimpl_->CancelOwnFrameNotifications();
  pimpl_->StopNativeListening();
  pimpl_->SyncNativeWindowObservation();
  if (!pimpl_->is_root) {
    pimpl_->ObserveNativeResize(false);
  }
}

void* View::GetNativeObjectInternal() const {
  return pimpl_->native;
}

// ---------------------------------------------------------------------------
// Window: the root view cache
// ---------------------------------------------------------------------------

std::shared_ptr<View> Window::ContentViewFor(void* native_content_view) const {
  if (!native_content_view || !View::IsSupported()) {
    return nullptr;
  }
  if (content_view_ && content_view_->GetNativeObject() == native_content_view) {
    return content_view_;
  }
  auto view = std::make_shared<View>(native_content_view);
  View::Impl::InitializeRoot(view, const_cast<Window*>(this)->weak_from_this());
  content_view_ = view;
  return view;
}

// Shared control state helpers, getters, and typography/alignment setters.

void View::Impl::SetControlTextColor(Color color) {
  if (text_color.ToRGBA() == color.ToRGBA()) return;
  text_color = color;
  ApplyNativeTextColor();
}

void View::Impl::SetControlFontSize(double size) {
  if (!std::isfinite(size)) return;
  const double clamped = size < 0.0 ? 0.0 : size;
  if (font_size == clamped) return;
  font_size = clamped;
  ApplyNativeFont();
  InvalidateIntrinsicSize();
}

void View::Impl::SetControlFontFamily(const std::optional<std::string>& family) {
  if ((family && family->find('\0') != std::string::npos) || font_family == family) return;
  font_family = family;
  ApplyNativeFont();
  InvalidateIntrinsicSize();
}

void View::Impl::SetControlFontWeight(int weight) {
  const int clamped = weight <= 0 ? 0 : std::clamp(weight, 100, 900);
  if (font_weight == clamped) return;
  font_weight = clamped;
  ApplyNativeFont();
  InvalidateIntrinsicSize();
}

void View::Impl::SetControlTextAlignment(TextAlignment alignment) {
  if (text_alignment == alignment) return;
  text_alignment = alignment;
  ApplyNativeTextAlignment();
}

Label::~Label() = default;
void Label::SetTextColor(Color color) { pimpl_->SetControlTextColor(color); }
Color Label::GetTextColor() const { return pimpl_->text_color; }
void Label::SetFontSize(double size) { pimpl_->SetControlFontSize(size); }
double Label::GetFontSize() const { return pimpl_->font_size; }
void Label::SetFontFamily(const std::optional<std::string>& family) { pimpl_->SetControlFontFamily(family); }
std::optional<std::string> Label::GetFontFamily() const { return pimpl_->font_family; }
void Label::SetFontWeight(int weight) { pimpl_->SetControlFontWeight(weight); }
int Label::GetFontWeight() const { return pimpl_->font_weight; }
void Label::SetTextAlignment(TextAlignment alignment) { pimpl_->SetControlTextAlignment(alignment); }
TextAlignment Label::GetTextAlignment() const { return pimpl_->text_alignment; }
void Label::SetTextVerticalAlignment(TextVerticalAlignment alignment) {
  if (alignment != TextVerticalAlignment::Top && alignment != TextVerticalAlignment::Center &&
      alignment != TextVerticalAlignment::Bottom) {
    return;
  }
  if (pimpl_->text_vertical_alignment == alignment) return;
  pimpl_->text_vertical_alignment = alignment;
  pimpl_->ApplyNativeTextVerticalAlignment();
}
TextVerticalAlignment Label::GetTextVerticalAlignment() const {
  return pimpl_->text_vertical_alignment;
}
TextLayoutMetrics Label::GetTextLayoutMetrics() const {
  return pimpl_->GetNativeLabelTextLayoutMetrics();
}
void Label::SetLineLimit(int limit) {
  const int normalized = limit > 0 ? limit : 0;
  if (pimpl_->line_limit == normalized) return;
  pimpl_->line_limit = normalized;
  pimpl_->ApplyNativeLabelTypography(pimpl_->line_spacing);
  pimpl_->InvalidateIntrinsicSize();
}
int Label::GetLineLimit() const { return pimpl_->line_limit; }
void Label::SetTruncationMode(TextTruncationMode mode) {
  const TextTruncationMode normalized = NormalizeTextTruncationMode(mode);
  if (pimpl_->truncation_mode == normalized) return;
  pimpl_->truncation_mode = normalized;
  pimpl_->ApplyNativeLabelTypography(pimpl_->line_spacing);
  pimpl_->InvalidateIntrinsicSize();
}
TextTruncationMode Label::GetTruncationMode() const { return pimpl_->truncation_mode; }
void Label::SetLineHeight(double height) {
  if (!std::isfinite(height) || height < 0.0 || pimpl_->line_height == height) return;
  pimpl_->line_height = height;
  pimpl_->ApplyNativeLabelTypography(pimpl_->line_spacing);
  pimpl_->InvalidateIntrinsicSize();
}
double Label::GetLineHeight() const { return pimpl_->line_height; }
void Label::SetLineSpacing(double spacing) {
  if (!std::isfinite(spacing) || pimpl_->line_spacing == spacing) return;
  const double prev = pimpl_->line_spacing;
  pimpl_->line_spacing = spacing;
  pimpl_->ApplyNativeLabelTypography(prev);
  pimpl_->InvalidateIntrinsicSize();
}
double Label::GetLineSpacing() const { return pimpl_->line_spacing; }
void Label::SetTracking(double tracking) {
  if (!std::isfinite(tracking) || pimpl_->tracking == tracking) return;
  pimpl_->tracking = tracking;
  pimpl_->ApplyNativeLabelTypography(pimpl_->line_spacing);
  pimpl_->InvalidateIntrinsicSize();
}
double Label::GetTracking() const { return pimpl_->tracking; }

Button::~Button() = default;
void Button::SetFontSize(double size) { pimpl_->SetControlFontSize(size); }
double Button::GetFontSize() const { return pimpl_->font_size; }
void Button::SetFontFamily(const std::optional<std::string>& family) { pimpl_->SetControlFontFamily(family); }
std::optional<std::string> Button::GetFontFamily() const { return pimpl_->font_family; }
void Button::SetFontWeight(int weight) { pimpl_->SetControlFontWeight(weight); }
int Button::GetFontWeight() const { return pimpl_->font_weight; }

TextField::~TextField() = default;
void TextField::SetTextColor(Color color) { pimpl_->SetControlTextColor(color); }
Color TextField::GetTextColor() const { return pimpl_->text_color; }
void TextField::SetFontSize(double size) { pimpl_->SetControlFontSize(size); }
double TextField::GetFontSize() const { return pimpl_->font_size; }
void TextField::SetFontFamily(const std::optional<std::string>& family) { pimpl_->SetControlFontFamily(family); }
std::optional<std::string> TextField::GetFontFamily() const { return pimpl_->font_family; }
void TextField::SetFontWeight(int weight) { pimpl_->SetControlFontWeight(weight); }
int TextField::GetFontWeight() const { return pimpl_->font_weight; }
void TextField::SetTextAlignment(TextAlignment alignment) { pimpl_->SetControlTextAlignment(alignment); }
TextAlignment TextField::GetTextAlignment() const { return pimpl_->text_alignment; }
std::optional<std::string> TextField::GetPlaceholder() const { return pimpl_->placeholder; }
bool TextField::IsEditable() const { return pimpl_->editable; }
bool TextField::IsSecure() const { return pimpl_->secure; }
bool TextField::IsMultiline() const { return pimpl_->multiline; }
bool TextField::IsBordered() const { return pimpl_->bordered; }

ImageView::~ImageView() = default;
std::shared_ptr<Image> ImageView::GetImage() const { return pimpl_->image; }

void TextEditor::ReportHeight() {
  if (!measure || !impl->listening_events) return;
  double height = measure();
  if (std::abs(height - last_height) < 0.01) return;
  last_height = height;
  impl->Emit(TextViewContentHeightChangedEvent(impl->id, height));
}

void TextEditor::Refresh() {
  if (apply) apply();
  ReportHeight();
}

void TextEditor::Changed() {
  auto lifetime = impl->owner->weak_from_this().lock();
  ReportHeight();
  if (impl->listening_events) impl->Emit(TextViewChangedEvent(impl->id, read()));
}

bool TextEditor::Submit(bool command, bool shift) {
  if (!editable || shift || IsComposing() ||
      submit_mode != (command ? TextViewSubmitMode::CommandReturn : TextViewSubmitMode::Return))
    return false;
  impl->Emit(TextViewSubmittedEvent(impl->id));
  return true;
}

bool TextEditor::InterceptPaste() {
  if (pasting || !impl->listening_events) return false;
  if (!editable) return true;
  auto weak = weak_from_this();
  auto request = detail::EventRequestDispatch::Create(true, [weak](bool accepted) {
    if (!accepted) return;
    auto resume = [weak] {
      auto editor = weak.lock();
      if (!editor || !editor->editable || !editor->paste) return;
      auto lifetime = editor->impl->owner->weak_from_this().lock();
      editor->pasting = true;
      editor->paste();
      editor->pasting = false;
    };
    if (IsMainThread()) resume();
    else RunOnMainThread(std::move(resume));
  });
  if (!request) return true;
  impl->Emit(TextViewPasteRequestedEvent(impl->id, request));
  detail::EventRequestDispatch::Finish(request);
  return true;
}

TextView::~TextView() {
  ShutdownEmitter();
  if (pimpl_->editor->detach) pimpl_->editor->detach();
  pimpl_->editor.reset();
}

void TextView::SetText(const std::string& text) {
  auto editor = pimpl_->editor;
  if (editor->write) editor->write(text);
  editor->ReportHeight();
}
std::string TextView::GetText() const {
  auto& read = pimpl_->editor->read;
  return read ? read() : std::string{};
}
void TextView::SetEditable(bool value) {
  auto editor = pimpl_->editor;
  editor->editable = value;
  editor->Refresh();
}
bool TextView::IsEditable() const { return pimpl_->editor->editable; }
void TextView::SetSelectable(bool value) {
  auto editor = pimpl_->editor;
  editor->selectable = value;
  editor->Refresh();
}
bool TextView::IsSelectable() const { return pimpl_->editor->selectable; }
void TextView::SetFontSize(double value) {
  if (!std::isfinite(value) || value <= 0) return;
  auto editor = pimpl_->editor;
  editor->font_size = value;
  editor->Refresh();
}
double TextView::GetFontSize() const { return pimpl_->editor->font_size; }
void TextView::SetLineHeight(double value) {
  if (!std::isfinite(value) || value < 0) return;
  auto editor = pimpl_->editor;
  editor->line_height = value;
  editor->Refresh();
}
double TextView::GetLineHeight() const { return pimpl_->editor->line_height; }
void TextView::SetSelectionColor(Color value) {
  auto editor = pimpl_->editor;
  editor->selection_color = value;
  editor->Refresh();
}
Color TextView::GetSelectionColor() const { return pimpl_->editor->selection_color; }
void TextView::SetPlaceholder(const std::optional<std::string>& value) {
  auto editor = pimpl_->editor;
  editor->placeholder = value;
  editor->Refresh();
}
std::optional<std::string> TextView::GetPlaceholder() const { return pimpl_->editor->placeholder; }
void TextView::SetPlaceholderColor(Color value) {
  auto editor = pimpl_->editor;
  editor->placeholder_color = value;
  editor->Refresh();
}
Color TextView::GetPlaceholderColor() const { return pimpl_->editor->placeholder_color; }
void TextView::SetPlaceholderWrapped(bool value) {
  auto editor = pimpl_->editor;
  editor->placeholder_wrapped = value;
  editor->Refresh();
}
bool TextView::IsPlaceholderWrapped() const { return pimpl_->editor->placeholder_wrapped; }
void TextView::SetSubmitMode(TextViewSubmitMode value) {
  auto editor = pimpl_->editor;
  editor->submit_mode = value;
}
TextViewSubmitMode TextView::GetSubmitMode() const { return pimpl_->editor->submit_mode; }
void TextView::SetAccessibilityIdentifier(const std::optional<std::string>& value) {
  auto editor = pimpl_->editor;
  editor->accessibility_identifier = value;
  editor->Refresh();
}
std::optional<std::string> TextView::GetAccessibilityIdentifier() const { return pimpl_->editor->accessibility_identifier; }
bool TextView::IsComposing() const { return pimpl_->editor->IsComposing(); }
void TextView::SelectAll() {
  auto& editor = *pimpl_->editor;
  if (editor.selectable && editor.select_all) editor.select_all();
}
double TextView::GetContentHeight() const {
  auto& measure = pimpl_->editor->measure;
  return measure ? measure() : 0;
}

}  // namespace nativeapi
