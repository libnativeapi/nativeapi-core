#pragma once

// The WinUI 3 half of a Windows view. Declared for every Windows build so the
// Win32 files can hold one; defined in view_winui3_windows.cpp, which is
// compiled only with NATIVEAPI_ENABLE_WINUI3 (view_windows.cpp carries inert
// stand-ins otherwise). No WinRT type appears here.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../image.h"
#include "../../view_impl.h"

namespace nativeapi {

enum class ViewKind;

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

  /// Coalesced visual/layout flush for every loaded root XAML Island on this
  /// thread. Called at the end of a view update transaction so mutations made
  /// outside WinUI 3's DispatcherQueue (e.g. Win32 WM_TIMER / libdispatch
  /// callbacks) commit a DComp frame immediately without waiting for input.
  static void FlushRoots();

  /// Synchronizes an attached root XAML Island's backdrop transparency when
  /// `Window::SetBackgroundColor` is called after the island has been created.
  static void SyncWindowBackground(void* window, Color color);

  /// Same-source text measurement using a reusable WinUI 3 TextBlock on the
  /// active XAML UI thread so composite font fallback (XamlAutoFontFamily) and
  /// synthetic weight advances match live TextBlock layout exactly. Returns
  /// false if WinUI 3 is not active on this thread so the caller falls back to
  /// DirectWrite.
  static bool MeasureText(const std::string& text,
                          const TextMeasureOptions& options,
                          Size* out_size);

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
  void StartListening();
  void StopListening();
  void ObserveResize(bool observe);

  // The controls. Each applies to the kinds that have the property and is
  // ignored by the others.
  void SetText(const std::string& text);
  std::string GetText() const;
  void SetTextColor(Color color);
  void SetFontSize(double size);
  void SetFontFamily(const std::optional<std::string>& family);
  void SetFontWeight(int weight);
  void SetTextAlignment(TextAlignment alignment);
  void SetLineLimit(int limit);
  void SetLineHeight(double height);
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

  struct State;

 private:
  std::unique_ptr<State> state_;
};

#ifdef NATIVEAPI_ENABLE_WINUI3
/// Flushes any WinUI 3 CanvasView repaints coalesced during a View::BeginUpdates()
/// transaction. Called from View::Impl::EndNativeUpdates() before FlushRoots().
void FlushPendingWinUI3Canvases();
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
