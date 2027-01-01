#pragma once

// The WinUI 3 half of a Windows view. Declared for every Windows build so the
// Win32 files can hold one; defined in view_winui3_windows.cpp, which is
// compiled only with NATIVEAPI_ENABLE_WINUI3 (view_windows.cpp carries inert
// stand-ins otherwise). No WinRT type appears here.

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../image.h"
#include "../../screen_capturer.h"
#include "../../view_impl.h"

namespace nativeapi {

enum class ViewKind;

/// Resolved WinUI 3 view geometry and owning HWND metadata for view capture.
struct WinUI3ViewCaptureInfo {
  void* owning_hwnd = nullptr;
  Rectangle local_region = {0.0, 0.0, 0.0, 0.0};
  Rectangle effective_content_rect = {0.0, 0.0, 0.0, 0.0};
  Point element_origin_in_root = {0.0, 0.0};
  Point element_center_in_root = {0.0, 0.0};
  double scale_factor = 1.0;
  double element_width = 0.0;
  double element_height = 0.0;
  double opacity = 1.0;
  bool has_transform = false;
  double scale_x = 1.0;
  double scale_y = 1.0;
  double rotation_degrees = 0.0;
};

/**
 * A view drawn by WinUI 3: its XAML element and, for a window's root view, the
 * XAML Island that hosts the tree.
 *
 * - A root view wraps the window's HWND (still its native object) and puts a
 *   DesktopWindowXamlSource over the whole client area, with a Canvas inside.
 * - A container is a Canvas; subviews are its children, placed with
 *   Canvas.Left / Canvas.Top and sized with Width / Height, in effective pixels
 *   (the logical points the shared layout works in).
 * - Label is a Border around a TextBlock, Button a Button, TextField a Grid
 *   holding a TextBox and a PasswordBox (the secure one is shown), ImageView an
 *   Image. The native object of each is that element, as an IInspectable*.
 *
 * Every method must be called on the thread the view was created on, which is
 * the thread whose XAML runtime it belongs to. None throws.
 */
class XamlView {
 public:
  /// Whether views created on this thread right now use WinUI 3: the default
  /// backend is WinUI3 and the Windows App Runtime started here. The runtime is
  /// started on the first call; a failure is written to stderr once and
  /// remembered for the thread, which then creates Native views.
  static bool IsActive();

  /// True only after this thread has fallen back to Win32 controls.
  /// Querying text metrics alone must not initialize the XAML runtime.
  static bool HasStartupFailed();

  /// Thread-local WinUI 3 runtime state: 0 = not attempted yet, 1 = active,
  /// -1 = failed (fell back to Win32) or unavailable in this build.
  static int GetRuntimeState();

  /// Evaluates WinUI 3 backend-level support without starting the runtime.
  static ViewFeatureSupport QueryBackendFeatureSupport(ViewFeature feature);

  /// Coalesced visual/layout flush for every loaded root XAML Island on this
  /// thread. Called at the end of a view update transaction so mutations made
  /// outside WinUI 3's DispatcherQueue (e.g. Win32 WM_TIMER / libdispatch
  /// callbacks) commit a DComp frame immediately without waiting for input.
  static void FlushRoots();

  /// Synchronizes an attached root XAML Island's backdrop transparency when
  /// `Window::SetBackgroundColor` is called after the island has been created.
  static void SyncWindowBackground(void* window, Color color);

  /// Synchronizes an attached root XAML Island's RequestedTheme when
  /// `Window::SetBrightness` is called for that window.
  static void SyncWindowBrightness(void* window);

  /// Synchronizes RequestedTheme on every attached root XAML Island after
  /// `Application::SetBrightness` or a system theme change, preserving
  /// per-window overrides.
  static void SyncAllWindowBrightnesses();

  /// Same-source text measurement using a reusable WinUI 3 TextBlock on the
  /// active XAML UI thread so composite font fallback (XamlAutoFontFamily) and
  /// synthetic weight advances match live TextBlock layout exactly. Returns
  /// false if WinUI 3 is not active on this thread so the caller falls back to
  /// DirectWrite.
  static bool MeasureText(const std::string& text,
                          const TextMeasureOptions& options,
                          Size* out_size);

  /// Measures plain text layout metrics using WinUI 3 TextBlock and DirectWrite.
  static bool MeasureTextLayout(const std::string& text,
                                const TextLayoutOptions& options,
                                TextLayoutMetrics* out_metrics);

  /// Measures rich TextRun layout metrics using WinUI 3 TextBlock.Inlines() and
  /// DirectWrite per-run layout.
  static bool MeasureTextRunsLayout(const std::vector<TextRun>& runs,
                                    const TextLayoutOptions& options,
                                    TextLayoutMetrics* out_metrics);
  /// Measures a reusable WinUI 3 TextBlock's unrounded layout box, rounded
  /// MeasureText() size, baseline offset (when available), and truncation flag
  /// independently from Win32/GDI.
  static bool MeasureTextLayout(const std::string& text,
                                const TextMeasureOptions& options,
                                Size* out_layout_size,
                                Size* out_measured_size,
                                double* out_first_baseline,
                                bool* out_is_truncated);
  /// Returns true when `window` (an HWND) already hosts a live WinUI 3 root
  /// XAML Island on this thread, without creating or mutating any view.
  static bool HasRootForWindow(void* window);

  /// Measures a native WinUI 3 Button, Checkbox, or Picker inside a private
  /// hidden offscreen DesktopWindowXamlSource without mutating `window`,
  /// existing controls, focus, or window visibility.
  static bool MeasureControl(void* window,
                             const ControlMeasureOptions& options,
                             const std::vector<std::string>& items,
                             ControlMeasureResult* out_result);

  /// Releases the private offscreen DesktopWindowXamlSource and probe controls
  /// retained by MeasureControl() on this thread.
  static void ReleaseControlMeasureResources();

  /// A new XAML control of `kind` showing `text` (ignored for ImageView), as an
  /// IInspectable* carrying one reference for View(NativeControl) to take over.
  /// nullptr if it could not be created.
  static void* CreateControl(ViewKind kind, const std::string& text);

  /// Takes over `native`: an element from CreateControl() (`owned`), nullptr
  /// for a new container (`owned`), or a window's HWND for its root view (not
  /// owned). Points `impl.native` at the element, except for a root.
  XamlView(ViewInternal::Impl& impl, void* native, bool owned);
  ~XamlView();

  XamlView(const XamlView&) = delete;
  XamlView& operator=(const XamlView&) = delete;

  // The View::Impl platform seam.
  void SetFrame(Rectangle frame);
  Rectangle GetFrame() const;
  Rectangle GetBoundsInRoot(const XamlView* root) const;
  ViewDiagnostics GetDiagnostics() const;
  Size GetIntrinsicSize() const;
  void AddSubview(XamlView* child, size_t index);
  void RemoveSubview(XamlView* child);
  void SetVisible(bool is_visible);
  void SetEnabled(bool is_enabled);
  bool IsEnabled() const;
  void SetBackgroundColor(Color color);
  void SetBorder(Color color, double width);
  void SetCornerRadius(double radius);
  void SetOpacity(double opacity);
  void SetClipToBounds(bool is_clip_to_bounds);
  void SetHitTestVisible(bool is_hit_test_visible);
  void SetCursor(ViewCursor cursor);
  void SetShadow(bool has_shadow, Color color, double radius, double offset_x, double offset_y);
  void SetTransform(double scale_x, double scale_y, double rotation_degrees);
  void SetTooltip(const std::optional<std::string>& tooltip);
  void SetAccessibilityLabel(const std::optional<std::string>& label);
  void Focus();
  void Blur();
  bool IsFocused() const;
  ViewInteractionState GetInteractionState() const;
  void ResetTransientInteractionState();
  void SyncWindowObservation();
  void StartListening();
  void StopListening();
  void ObserveResize(bool observe);
  ViewFrameStage GetGuaranteedFrameStage() const;
  ViewFrameNotificationStatus QueryFrameWindowState() const;
  void BeginFrameFence(uint64_t fence_token, ViewFrameStage requested_stage);
  void CancelFrameFence();

  // The controls. Each applies to the kinds that have the property and is
  // ignored by the others.
  void SetText(const std::string& text);
  std::string GetText() const;
  void SetTextColor(Color color);
  void SetFontSize(double size);
  void SetFontFamily(const std::optional<std::string>& family);
  void SetFontWeight(int weight);
  void SetTextAlignment(TextAlignment alignment);
  void SetTextVerticalAlignment(TextVerticalAlignment alignment);
  TextLayoutMetrics GetLabelTextLayoutMetrics() const;
  void SetLineLimit(int limit);
  void SetTruncationMode(TextTruncationMode mode);
  void SetLineHeight(double height);
  /// Internal inspection helpers for tests: returns the visible TextBlock.Text(),
  /// AutomationProperties.Name, and TextTrimming enum value.
  std::string GetDisplayedLabelText() const;
  std::string GetLabelAccessibleName() const;
  int GetLabelNativeTextTrimming() const;
  void SetLineSpacing(double spacing);
  void SetTracking(double tracking);
  void SetTextRuns(const std::vector<TextRun>& runs);
  void ClearTextRuns();
  void SetPlaceholder(const std::optional<std::string>& placeholder);
  void SetEditable(bool is_editable);
  void SetSecure(bool is_secure);
  void SetMultiline(bool is_multiline);
  void InstallEditor(TextEditor& editor);
  void SetBordered(bool is_bordered);
  void SetSelection(TextRange range);
  TextRange GetSelection() const;
  bool IsComposing() const;
  void SetImage(const std::shared_ptr<Image>& image);
  ViewFeatureSupport QueryFeatureSupport(ViewFeature feature) const;

  // Independent WinUI 3 view-capture seam (used by screen_capture_windows.cpp).
  bool IsMountedForCapture() const;
  ViewCaptureStatus ResolveCaptureInfo(const ViewCaptureOptions& options,
                                       bool was_mounted,
                                       WinUI3ViewCaptureInfo& out_info,
                                       std::string& out_error) const;
  void CaptureDirectSnapshot(
      const ViewCaptureOptions& options,
      bool was_mounted,
      std::shared_ptr<std::atomic<bool>> cancel,
      std::function<void(std::function<void()>)> set_cancel_hook,
      std::function<void(ViewCaptureResult)> finish);

  struct State;

 private:
  std::unique_ptr<State> state_;
};

#ifdef NATIVEAPI_ENABLE_WINUI3
/// Flushes any WinUI 3 CanvasView repaints coalesced during a View::BeginUpdates()
/// transaction. Called from View::Impl::EndNativeUpdates() before FlushRoots().
void FlushPendingWinUI3Canvases();
/// Re-rasterizes any loaded WinUI 3 CanvasView whose XamlRoot.RasterizationScale
/// changed (e.g. after moving across monitors with different DPIs).
void RefreshWinUI3CanvasesForScale();
/// Releases cached WinUI 3 CanvasView brushes when the last root XAML Island
/// closes, before COM/XAML runtime teardown.
void ClearWinUI3CanvasBrushCache();
#endif

}  // namespace nativeapi

// Forwards a View::Impl seam call to the view's XamlView when it has one.
// `impl` is a View::Impl; `call` a member call on XamlView. Used at the top of
// the Win32 implementations, which then only ever see Native views.
#ifdef NATIVEAPI_ENABLE_WINUI3
#define NATIVEAPI_VIEW_XAML(impl, call)           \
  if ((impl).platform && (impl).platform->xaml) { \
    return (impl).platform->xaml->call;           \
  }
#else
#define NATIVEAPI_VIEW_XAML(impl, call)
#endif
