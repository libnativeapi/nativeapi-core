#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "view.h"
#include "view_layout.h"
#include "window.h"

namespace nativeapi {

inline bool SameInteractionState(const ViewInteractionState& a, const ViewInteractionState& b) {
  return a.hovered == b.hovered && a.pressed == b.pressed && a.disabled == b.disabled &&
         a.focused == b.focused && a.window_focused == b.window_focused &&
         a.checked == b.checked && a.selected == b.selected;
}

/// Token for the protected View(NativeControl) constructor: a native control
/// a subclass created and the view now owns.
struct View::NativeControl {
  void* native;
};

struct ViewFrameSyncState;

/// Lets the platform files name the protected types without being members.
struct ViewInternal {
  using Impl = View::Impl;
  using NativeControl = View::NativeControl;
  /// The shared state of `view`, for library code outside the View classes.
  static Impl& Of(View& view) { return *view.pimpl_; }
  static const Impl& Of(const View& view) { return *view.pimpl_; }
};

// Editor callbacks are installed by the native TextView constructor. Only
// multiline editors allocate this state. Platform objects own no strong back
// references and deferred paste decisions use a weak token.
struct TextEditor : std::enable_shared_from_this<TextEditor> {
  explicit TextEditor(ViewInternal::Impl* impl) : impl(impl) {}
  ViewInternal::Impl* impl;
  bool editable = true;
  bool selectable = true;
  double font_size = 14;
  double line_height = 0;
  Color selection_color = {70, 130, 240, 100};
  std::optional<std::string> placeholder = {};
  Color placeholder_color = {128, 128, 128, 255};
  bool placeholder_wrapped = true;
  TextViewSubmitMode submit_mode = TextViewSubmitMode::Newline;
  std::optional<std::string> accessibility_identifier = {};
  bool composing = false;
  bool pasting = false;
  bool suppress_return = false;
  double last_height = -1;
  std::function<void()> apply, select_all, paste, detach;
  std::function<void(const std::string&)> write;
  std::function<std::string()> read;
  std::function<double()> measure;
  std::function<bool()> marked;

  void Refresh();
  void ReportHeight();
  void Changed();
  bool Submit(bool command, bool shift);
  bool InterceptPaste();
  bool IsComposing() const { return marked ? marked() : composing; }
};

/**
 * Shared state of every View (view.cpp). The platform file defines Platform,
 * the constructor / destructor pair and the `Native*` seam below; everything
 * else — the subview tree, layout, ids — is written once.
 *
 * Frames are logical points, origin at the parent's top-left, y down. The
 * platform converts to its own coordinate system inside the seam.
 */
class View::Impl {
 public:
  /**
   * @param owner The view this belongs to.
   * @param native The native view to wrap; nullptr creates a new container.
   * @param owned Whether the native view is destroyed with this Impl. Always
   *        true for a view this library created, false for a wrapped one.
   */
  Impl(View* owner, void* native, bool owned);
  ~Impl();

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  // ---- shared (view.cpp) ----

  /// Lays out this view's subviews per `layout`, then recurses.
  void Relayout();
  /// Lays the whole tree out again, from the root down. Called after any
  /// change that can move or resize something.
  void RelayoutTree();
  /// Coalesced subtree layout for explicit frame changes in Absolute parents.
  void RequestLayout();
  /// The top of this view's tree (itself when detached).
  View* Root() const;
  /// Immediate logical parent: `parent` if set, otherwise `scroll_host`
  /// (for a ScrollView's content canvas or a VirtualList slot view).
  View* LogicalParent() const;
  /// Top of the logical ancestor chain (traversing ScrollView/VirtualList hosts).
  View* LogicalRoot() const;
  /// Owning Window resolved through LogicalRoot().
  std::shared_ptr<Window> OwningWindow() const;
  static Rectangle IntersectRectangles(Rectangle a, Rectangle b);
  static bool IsRectClippedBy(Rectangle original, Rectangle clip_rect, double eps = 0.5);
  void FillSharedDiagnosticsBase(ViewDiagnostics& out) const;
  void FinalizeDiagnostics(ViewDiagnostics& out) const;
  /// Called by the platform when the native frame of an observed view changed.
  void OnNativeResized();
  /// Called by the platform on a root view when the owning window's backing
  /// scale factor changed (e.g. moving across monitors or changing display
  /// DPI). Invalidates cached intrinsic measurements across the subtree and
  /// re-applies stored logical frames at the new scale without drift.
  void OnNativeScaleChanged();
  /// Clears cached intrinsic measurements and editor heights across the subtree.
  void InvalidateTreeForScaleChange();
  /// Re-applies stored logical frames across Absolute subtrees and relays out
  /// stack containers after a backing scale factor change.
  void ReapplyFramesForScaleChange();
  /// Notifies multiline TextEditors in the subtree to re-measure their height.
  void RefreshTextEditorHeightsRecursive();
  /// Emits ViewResizedEvent when event listening is active and size changed.
  void EmitResizedIfNeeded();
  bool PostUpdate();
  bool DeliverUpdate(uint64_t generation);
  /// Called by the platform seam on the owning main/UI thread when an active
  /// native frame fence completes or fails.
  void CompleteNativeFrameFence(uint64_t fence_token,
                                ViewFrameStage reached_stage,
                                ViewFrameNotificationStatus status);
  /// Called by platform window-lifecycle hooks (hide/minimize/close) to abort
  /// every pending frame notification on this root asynchronously on the UI thread.
  void AbortNativeFrameFence(ViewFrameNotificationStatus status);
  /// Silently cancels every pending frame notification requested on this view.
  void CancelOwnFrameNotifications();
  /// Terminates pending frame notifications on this view and its descendants
  /// with ViewDetached when removed from a window tree.
  void DetachSubtreeFrameNotifications();
  /// Marks `view` as a window's root: it wraps the window's content view,
  /// follows its size and answers GetWindow(). Called by Window::GetContentView.
  static void InitializeRoot(const std::shared_ptr<View>& view, std::weak_ptr<Window> window);
  /// Called by a control after a change that alters its intrinsic size.
  void InvalidateIntrinsicSize();
  /// What GetIntrinsicSize() reports: the control's own size, or for a Row or
  /// Column container with subviews the size its content needs.
  Size IntrinsicSize() const;
  /// What a Row or Column parent needs to know about this view.
  LayoutChild AsLayoutChild() const;
  /// Deterministic cross-platform text measurement fallback when no native
  /// text engine is available (Android, iOS, WASI, or uninitialized OHOS).
  static Size MeasureTextFallback(const std::string& text, const TextMeasureOptions& options);
  /// Normalizes TextMetrics and derives `ink_overhang`, `clipped_ink_bounds`,
  /// and `safety_margin` from `layout_bounds`, `ink_bounds`, and the active
  /// backend's control protection cushion.
  static void FinalizeTextMetrics(TextMetrics& metrics, EdgeInsets backend_cushion);
  /// Accumulates native frames along the parent chain up to `root`. Used as a
  /// fallback when a native widget is not yet realized or has pending moves.
  Rectangle AccumulateBoundsInRoot(const Impl& root) const;
  /// Walks from this view up through ancestors to find the first non-Inherit cursor.
  ViewCursor EffectiveCursor() const;
  /// Queries the current native interaction state snapshot without mutating the control.
  ViewInteractionState QueryInteractionState() const;
  /// Re-queries native state and emits ViewInteractionStateChangedEvent if any
  /// field changed while listeners are active.
  void NotifyInteractionStateChanged();
  /// Clears transient hover/pressed state on this view and its subtree.
  void ResetTransientInteractionStateRecursive(bool notify);
  /// Re-syncs window activation observers on this view and its subtree.
  void SyncWindowObservationRecursive(bool notify);
  /// Called by a platform that replaced the native view: keeps `native` and
  /// the tree's z-order bookkeeping consistent.
  void NativeReplaced(void* replacement) { native = replacement; }
  /// Emits `event` from the owner. For the platform callbacks.
  template <typename E>
  void Emit(const E& event) {
    owner->EventEmitter<ViewEvent>::Emit(event);
  }
  /// Emits a ViewKeyEvent with an EventRequest and returns true when a
  /// synchronous listener cancelled (consumed) it.
  bool EmitKeyEvent(int key_code,
                    bool is_key_down,
                    int modifiers,
                    std::string characters,
                    bool cancelable);
  void SetControlTextColor(Color color);
  void SetControlFontSize(double size);
  void SetControlFontFamily(const std::optional<std::string>& family);
  void SetControlFontWeight(int weight);
  void SetControlTextAlignment(TextAlignment alignment);

  std::shared_ptr<TextEditor> editor;
  View* owner;
  /// The native view. A platform that swaps the control for another one
  /// (a text field turning secure) must point this at the replacement.
  void* native = nullptr;
  bool owned = false;
  bool is_root = false;
  bool is_canvas = false;
  /// Set by the platform in the constructor; views of one tree share it.
  ViewBackend backend = ViewBackend::Native;
  /// Default backend active when this view was constructed (before any fallback).
  ViewBackend requested_backend = ViewBackend::Native;
  ViewId id = IdAllocator::kInvalidId;
  std::weak_ptr<View> parent;
  /// Non-owning link from a ScrollView content canvas or VirtualList slot view
  /// back to its enclosing scroll container (cleared on detach/destruction).
  View* scroll_host = nullptr;
  bool is_scroll_viewport = false;
  Size scroll_content_size{0.0, 0.0};
  std::weak_ptr<Window> window;  // root views only
  /// Set by a host other than a window (a tray icon) on the detached root it
  /// shows: called at the start of every layout pass of the tree, so the host
  /// can size the root before its subviews are laid out.
  std::function<void()> host_layout;
  std::vector<std::shared_ptr<View>> subviews;

  ViewLayout layout = ViewLayout::Absolute;
  double spacing = 0.0;
  EdgeInsets padding{0.0, 0.0, 0.0, 0.0};
  double flex = 0.0;
  ViewAlignment alignment = ViewAlignment::Stretch;
  Size preferred_size{0.0, 0.0};
  /// The frame last requested through SetFrame(); what an Absolute parent uses.
  Rectangle frame{0.0, 0.0, 0.0, 0.0};
  bool has_frame = false;
  /// The frame last requested via SetFrame() or computed by a Row/Column parent.
  Rectangle requested_frame{0.0, 0.0, 0.0, 0.0};
  bool has_requested_frame = false;
  /// The frame an Absolute parent gives this view: `frame` once SetFrame() was
  /// called, otherwise the intrinsic size at the origin.
  Rectangle AbsoluteFrame() const;
  bool visible = true;
  bool update_pending = false;
  uint64_t update_generation = 0;
  /// Per-root frame-notification coordinator (created lazily on root views).
  std::shared_ptr<ViewFrameSyncState> frame_sync;
  /// Pending frame notification IDs requested on this view -> owning root sync.
  std::unordered_map<uint64_t, std::weak_ptr<ViewFrameSyncState>> pending_frame_waiters;
  /// IntrinsicSize() of the layout pass numbered `measured_pass` (view.cpp).
  mutable Size measured{0.0, 0.0};
  mutable uint64_t measured_pass = 0;
  Color background_color{0, 0, 0, 0};
  Color border_color{0, 0, 0, 0};
  double border_width = 0.0;
  double corner_radius = 0.0;
  double opacity = 1.0;
  bool clip_to_bounds = false;
  bool hit_test_visible = true;
  bool inactive_hover_enabled = false;
  bool has_shadow = false;
  Color shadow_color{0, 0, 0, 0};
  double shadow_radius = 0.0;
  double shadow_offset_x = 0.0;
  double shadow_offset_y = 0.0;
  double scale_x = 1.0;
  double scale_y = 1.0;
  double rotation_degrees = 0.0;
  std::optional<std::string> tooltip;
  ViewCursor cursor = ViewCursor::Inherit;
  std::optional<std::string> accessibility_label;
  bool listening_events = false;
  bool destroying = false;
  bool has_last_interaction_state = false;
  ViewInteractionState last_interaction_state{};
  Size last_emitted_size{-1.0, -1.0};

  // Shared control state (Label / Button / TextField / ImageView).
  Color text_color{0, 0, 0, 0};
  double font_size = 0.0;
  std::optional<std::string> font_family;
  int font_weight = 0;
  int line_limit = 0;
  TextTruncationMode truncation_mode = TextTruncationMode::Tail;
  double line_height = 0.0;
  double line_spacing = 0.0;
  double tracking = 0.0;
  std::vector<TextRun> text_runs;
  TextAlignment text_alignment = TextAlignment::Start;
  TextVerticalAlignment text_vertical_alignment = TextVerticalAlignment::Top;
  std::optional<std::string> placeholder;
  bool editable = true;
  bool secure = false;
  bool multiline = false;
  bool bordered = true;
  std::shared_ptr<Image> image;

  // ---- platform seam ----

  static void BeginNativeUpdates();
  static void EndNativeUpdates(bool redraw);
  bool RequestNativeUpdate();
  /// Highest rendering stage this view's actual backend can natively guarantee.
  ViewFrameStage GetGuaranteedNativeFrameStage() const;
  /// Checks whether this root view's owning native window is currently alive,
  /// visible, and not minimized. Returns Completed when displayable, otherwise
  /// WindowHidden, WindowMinimized, WindowClosed, ViewDetached, or Unsupported.
  ViewFrameNotificationStatus QueryNativeFrameWindowState() const;
  /// Starts a one-shot native paint/presentation fence on this root view.
  /// Must eventually invoke CompleteNativeFrameFence() or AbortNativeFrameFence()
  /// on the owning UI thread unless cancelled by CancelNativeFrameFence().
  void BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage requested_stage);
  /// Cancels any active native frame fence and releases its native observers.
  void CancelNativeFrameFence();
  /// Measures formatted UTF-8 text with the platform's native text engine.
  static Size MeasureNativeText(const std::string& text, const TextMeasureOptions& options);
  static TextMetrics MeasureNativeTextMetrics(const std::string& text,
                                              const TextMeasureOptions& options);
  static FontMetrics MeasureNativeFontMetrics(const FontMetricsOptions& options);
  static TextLayoutMetrics MeasureNativeTextLayout(const std::string& text,
                                                   const TextLayoutOptions& options);
  static TextLayoutMetrics MeasureNativeTextRunsLayout(const std::vector<TextRun>& runs,
                                                       const TextLayoutOptions& options);
  TextLayoutMetrics GetNativeLabelTextLayoutMetrics() const;
  /// Returns a token encoding live host/runtime state for backend capability
  /// queries; a token change automatically invalidates cached entries.
  static uint64_t GetNativeFeatureContextToken(ViewBackend backend);
  /// Evaluates backend-level support without mutating global backend state or
  /// starting WinUI 3 lazily.
  static ViewFeatureSupport QueryNativeBackendFeatureSupport(ViewBackend backend,
                                                             ViewFeature feature);
  /// Evaluates instance-level support on this live view/control.
  ViewFeatureSupport QueryNativeFeatureSupport(ViewFeature feature) const;
  static ControlMeasureResult MeasureNativeControl(const ControlMeasureOptions& options,
                                                   const std::vector<std::string>& items,
                                                   const std::shared_ptr<Window>& window);
  static void ReleaseNativeControlMeasureResources();

  /// Creates the native container for a plain View.
  static void* CreateNativeContainer();
  /// The platform must never destroy a subview's native object when this one
  /// goes away: a subview the caller still holds stays usable (view.cpp resets
  /// its parent pointer; the platform detaches or parks the native child).
  void SetNativeFrame(Rectangle frame);
  Rectangle GetNativeFrame() const;
  /// Measures this view's actual bounds relative to `root`'s top-left corner
  /// in logical points.
  Rectangle GetNativeBoundsInRoot(const Impl& root) const;
  /// Captures a read-only runtime diagnostics snapshot from the native view.
  ViewDiagnostics GetNativeDiagnostics() const;
  /// The size the native control wants; zero for a container, whose size
  /// comes from its content instead (IntrinsicSize()).
  Size GetNativeIntrinsicSize() const;
  /// Reparents `child`'s native view under this one at z-index `index`.
  /// Called after `subviews` already holds the child at `index`, so the
  /// siblings around it can be looked up there.
  void AddNativeSubview(Impl& child, size_t index);
  void RemoveNativeSubview(Impl& child);
  /// No-ops on a root view: hiding or disabling the window is Window's job.
  void SetNativeVisible(bool is_visible);
  void SetNativeEnabled(bool is_enabled);
  bool IsNativeEnabled() const;
  void SetNativeBackgroundColor(Color color);
  void SetNativeBorder(Color color, double width);
  void SetNativeCornerRadius(double radius);
  void SetNativeOpacity(double opacity);
  void SetNativeClipToBounds(bool is_clip_to_bounds);
  void SetNativeHitTestVisible(bool is_hit_test_visible);
  void SetNativeInactiveHoverEnabled(bool is_inactive_hover_enabled);
  void SetNativeShadow(bool has_shadow, Color color, double radius, double offset_x,
                       double offset_y);
  void SetNativeTransform(double scale_x, double scale_y, double rotation_degrees);
  void SetNativeTooltip(const std::optional<std::string>& tooltip);
  void SetNativeCursor(ViewCursor cursor);
  void SetNativeAccessibilityLabel(const std::optional<std::string>& label);
  void NativeFocus();
  void NativeBlur();
  bool IsNativeFocused() const;
  /// Reads the platform's live interaction state without synthesizing input.
  ViewInteractionState GetNativeInteractionState() const;
  /// Clears any platform-tracked transient hover/pressed flags.
  void ResetNativeTransientInteractionState();
  /// Updates native window-activation observation after reparent/detach/listen changes.
  void SyncNativeWindowObservation();
  /// Hooks up / tears down the native callbacks that produce ViewEvents.
  void StartNativeListening();
  void StopNativeListening();
  /// Root views only: start / stop watching the native frame for changes.
  void ObserveNativeResize(bool observe);
  /// Shared control typography/alignment sync hooks.
  void ApplyNativeTextColor();
  void ApplyNativeFont();
  void ApplyNativeTextAlignment();
  void ApplyNativeTextVerticalAlignment();
  void ApplyNativeLabelTypography(double prev_line_spacing);

  struct Platform;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
