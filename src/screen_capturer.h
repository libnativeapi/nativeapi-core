#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "capture_source.h"
#include "foundation/geometry.h"
#include "view.h"

namespace nativeapi {
class Image;
class Window;

/**
 * @brief Opaque identifier for an in-flight view capture request.
 *
 * Non-zero values identify a pending asynchronous capture started by
 * ScreenCapturer::CaptureView() that can be queried with
 * ScreenCapturer::IsViewCapturePending() or cancelled with
 * ScreenCapturer::CancelViewCapture(). Zero indicates the call did not start
 * a pending request (empty callback or synchronous settlement without a
 * main-thread dispatcher).
 */
typedef uint64_t ViewCaptureRequestId;

/**
 * @brief Strategy used to capture a single View into an independent SDR image.
 *
 * Separates offscreen direct rendering of a view subtree from cropping an
 * OS-authorized window capture. Backends never silently switch from an
 * explicitly requested method to another, never bypass platform screen
 * recording authorization, and never silently widen the capture scope beyond
 * the view.
 */
enum class ViewCaptureMethod {
  /**
   * Automatically choose the backend's preferred supported direct capture
   * method without prompting for OS screen-recording permission. Currently
   * resolves to DirectSnapshot on platforms that support view rendering.
   */
  Auto,
  /**
   * Directly render the view's visual subtree offscreen without capturing
   * other windows or requiring OS screen-recording authorization. Immune to
   * occlusion by overlapping external windows.
   */
  DirectSnapshot,
  /**
   * Capture the owning window through the authorized window capture pipeline
   * (ScreenCaptureKit on macOS 14+, Windows.Graphics.Capture on Windows 10
   * 2004+, or GTK 4 window snapshot on Linux) and crop strictly to the view's
   * rounded physical-pixel bounds inside that window. Obeys ScreenCapturer
   * authorization and source exclusivity rules and never silently falls back
   * to DirectSnapshot.
   */
  WindowCrop,
};

/**
 * @brief Pixel channel layout and alpha association of a captured view image.
 */
enum class ViewCapturePixelFormat {
  /** Pixel format is unavailable (for example, when capture did not succeed). */
  Unknown,
  /** 8-bit per channel BGRA with premultiplied alpha (32 bits per pixel). */
  Bgra8Premultiplied,
  /** 8-bit per channel BGRA with straight (unassociated) alpha (32 bits per pixel). */
  Bgra8Straight,
  /** 8-bit per channel RGBA with premultiplied alpha (32 bits per pixel). */
  Rgba8Premultiplied,
  /** 8-bit per channel RGBA with straight (unassociated) alpha (32 bits per pixel). */
  Rgba8Straight,
};

/**
 * @brief Color space of the SDR pixels returned by a view capture.
 */
enum class ViewCaptureColorSpace {
  /** Color space is unavailable (for example, when capture did not succeed). */
  Unknown,
  /** Standard IEC 61966-2-1 sRGB SDR color space. */
  Srgb,
};

/**
 * @brief Occlusion semantics of the capture method that produced a view image.
 */
enum class ViewCaptureOcclusionBehavior {
  /** Occlusion semantics are unavailable (for example, when capture did not succeed). */
  Unknown,
  /**
   * Overlapping external windows are excluded from the captured image because
   * the view or its owning window surface is captured independently of other
   * desktop windows.
   */
  Excluded,
  /**
   * Overlapping external windows or desktop surfaces may occlude the captured
   * pixels.
   */
  MayOcclude,
};

/**
 * @brief Machine-readable outcome of a single view capture request.
 */
enum class ViewCaptureStatus {
  /** No outcome yet (neutral default). */
  None,
  /** Capture succeeded and ViewCaptureResult::image holds an independent SDR image. */
  Succeeded,
  /** Target view was null or is not mounted in a live window. */
  NotMounted,
  /** Target view, an ancestor view, or the owning window is hidden or minimized. */
  Hidden,
  /** Target view or requested sub-region resolved to an empty pixel area after clipping. */
  EmptyRegion,
  /** Requested sub-region or option values are invalid (non-finite, negative, or out of view bounds). */
  InvalidRegion,
  /** Platform screen or window capture authorization was denied or not granted. */
  PermissionDenied,
  /** The owning window was closed or destroyed while the asynchronous capture was in flight. */
  WindowDestroyed,
  /** The capture was cancelled via ScreenCapturer::CancelViewCapture() before settlement. */
  Cancelled,
  /** The requested capture method, view backend, or option combination is unsupported. */
  Unsupported,
  /** Capture failed due to an unexpected platform rendering, cropping, source-mismatch, or runtime error. */
  Failed,
};

/**
 * @brief Configuration for capturing a single View with ScreenCapturer::CaptureView().
 *
 * Logical coordinates in @c region use the view-local coordinate system:
 * origin at the view's top-left corner, y growing downwards, measured in
 * logical points (DIPs).
 *
 * Capture semantics:
 * - Subviews: child views are included in z-order.
 * - Parent clipping & scroll viewports: when @c clip_to_ancestors is true, the
 *   effective capture rectangle is intersected with every clipping ancestor
 *   (View::SetClipToBounds(true)), enclosing ScrollView viewport, and the
 *   owning window's content area. If the intersection is empty, the request
 *   fails with ViewCaptureStatus::EmptyRegion.
 * - Transforms: 2D scale and rotation transforms (View::SetTransform()) expand
 *   the effective axis-aligned bounding box in owning-window content coordinates
 *   on backends that natively apply transforms (macOS CALayer, Windows WinUI 3
 *   CompositeTransform, Linux GTK 4 CSS transform); classic Win32 and GTK 3
 *   store transforms without applying them natively.
 * - Logical-to-pixel rounding: given effective logical bounds
 *   `{x, y, width, height}` and actual scale factor `s > 0`, pixel boundaries
 *   are rounded outward with epsilon guarding:
 *   `left = floor(x * s + 1e-9)`, `top = floor(y * s + 1e-9)`,
 *   `right = ceil((x + width) * s - 1e-9)`,
 *   `bottom = ceil((y + height) * s - 1e-9)`, and clamped to the capture
 *   surface bounds when clipping applies.
 */
struct ViewCaptureOptions {
  /**
   * Capture strategy to use. Auto prefers DirectSnapshot where supported
   * without prompting for OS screen-recording permission.
   */
  ViewCaptureMethod method = ViewCaptureMethod::Auto;
  /**
   * Optional authorized window capture source to reuse when @c method is
   * ViewCaptureMethod::WindowCrop. Must refer to the target view's owning
   * window; mismatched, non-window, unidentifiable, or busy sources fail
   * cleanly without expanding capture scope. Passing a non-null source with
   * ViewCaptureMethod::DirectSnapshot fails with ViewCaptureStatus::Unsupported.
   */
  std::shared_ptr<CaptureSource> window_source;
  /**
   * Clip the captured bounds to clipping ancestors, ScrollView viewports, and
   * the owning window's content area. Setting false requests unclipped
   * view-local rendering and fails with ViewCaptureStatus::Unsupported on
   * methods/backends that cannot render outside ancestor or window clips
   * (including WindowCrop and classic Win32 DirectSnapshot).
   */
  bool clip_to_ancestors = true;
  /**
   * Require transparent backgrounds to be preserved with per-pixel alpha.
   * When true, backends or methods that flatten transparent backgrounds onto
   * an opaque window surface (such as Windows.Graphics.Capture WindowCrop,
   * classic Win32 GDI DirectSnapshot, or opaque macOS windows under WindowCrop)
   * fail explicitly with ViewCaptureStatus::Unsupported instead of silently
   * returning an opaque image. When false, transparent backgrounds are
   * preserved whenever the chosen backend natively supports it, as reported by
   * ViewCaptureResult::preserves_transparency.
   */
  bool preserve_transparency = false;
  /**
   * Include the hardware pointer in the captured pixels when using WindowCrop.
   * Always fails with ViewCaptureStatus::Unsupported when used with
   * DirectSnapshot.
   */
  bool include_cursor = false;
  /**
   * Capture only the view-local sub-rectangle @c region instead of the full
   * view bounds. When false, @c region is ignored.
   */
  bool region_enabled = false;
  /**
   * Sub-rectangle in view-local logical points (top-left origin, y downwards).
   * Must have finite components with x >= 0, y >= 0, width > 0, height > 0,
   * and lie within the view's logical bounds when @c region_enabled is true.
   */
  Rectangle region = {0, 0, 0, 0};
};

/**
 * @brief Result and metadata delivered once when ScreenCapturer::CaptureView() settles.
 *
 * When @c status is ViewCaptureStatus::Succeeded, @c image is a non-null
 * independent SDR image whose dimensions equal @c pixel_size (and
 * @c pixel_bounds.width x @c pixel_bounds.height). On any non-success status,
 * @c image is nullptr and @c error_message provides a human-readable diagnostic.
 */
struct ViewCaptureResult {
  /** Machine-readable outcome status. */
  ViewCaptureStatus status = ViewCaptureStatus::None;
  /** Actual capture method executed (DirectSnapshot or WindowCrop on success). */
  ViewCaptureMethod method = ViewCaptureMethod::Auto;
  /** Actual UI toolkit backend of the target view (Native vs WinUI3). */
  ViewBackend view_backend = ViewBackend::Native;
  /** Independent captured SDR image, or nullptr when status != Succeeded. */
  std::shared_ptr<Image> image;
  /** Captured image dimensions in physical pixels, matching image->GetSize(). */
  Size pixel_size = {0, 0};
  /** Actual backing pixel-to-logical scale factor (> 0 on success, 0 on failure). */
  double scale_factor = 0.0;
  /** Pixel channel layout and alpha association of @c image. */
  ViewCapturePixelFormat pixel_format = ViewCapturePixelFormat::Unknown;
  /** Color space of @c image (ViewCaptureColorSpace::Srgb on success). */
  ViewCaptureColorSpace color_space = ViewCaptureColorSpace::Unknown;
  /** Occlusion semantics of the capture path that produced @c image. */
  ViewCaptureOcclusionBehavior occlusion_behavior = ViewCaptureOcclusionBehavior::Unknown;
  /**
   * Effective captured rectangle in owning-window content logical points
   * (top-left origin, y downwards) after optional @c region selection and
   * ancestor/viewport clipping.
   */
  Rectangle logical_bounds = {0, 0, 0, 0};
  /**
   * Rounded integer physical-pixel rectangle corresponding to @c logical_bounds
   * (in window-surface pixels for WindowCrop or content-aligned pixels for
   * DirectSnapshot), using floor(min * scale + 1e-9) and ceil(max * scale - 1e-9).
   */
  Rectangle pixel_bounds = {0, 0, 0, 0};
  /**
   * True when the captured image preserves transparent backgrounds with alpha
   * rather than flattening against an opaque window backdrop.
   */
  bool preserves_transparency = false;
  /** Human-readable diagnostic message on failure; empty on success. */
  std::string error_message;
};

/** @brief Allowed source types and the owner of the system selection UI. */
struct CaptureSourceSelectionOptions {
  /** Allow a display; at least one source type must be allowed. */
  bool allow_displays = true;
  /** Allow a window, including other applications' windows. */
  bool allow_windows = true;
  /** Owner of the picker, not the captured window; nullptr uses the current window. */
  std::shared_ptr<Window> parent_window;
};

/** @brief Shared screenshot and recording configuration, copied when submitted. */
struct ScreenCaptureOptions {
  /** Include the pointer in the captured pixels; unsupported modes fail. */
  bool include_cursor = false;
  /** Exclude this application's own windows from display captures when supported. */
  bool exclude_own_windows = false;
  /** Apply crop; when false the rectangle is ignored. */
  bool crop_enabled = false;
  /** Source-local physical pixels, top-left origin, not global logical coordinates.
   * All components must be finite integers, x/y >= 0, width/height > 0, in bounds. */
  Rectangle crop = {0, 0, 0, 0};
};

/**
 * @brief Asynchronously selects capture targets and obtains independent SDR images.
 *
 * Calls use the host UI thread and require a running event loop. Completions run
 * on a later UI-loop turn exactly once. Without a dispatcher, failure is delivered
 * synchronously on the caller thread. An empty callback does nothing. Runtime
 * shutdown can revoke pending deliveries. Queries never prompt for permission.
 *
 * @note Platform availability:
 * - macOS: ⚠️ ScreenCaptureKit on macOS 14+; selection uses the system sharing picker
 * - Windows: ⚠️ Windows 10 2004+; picker needs an owner window and both source types
 *   enabled; system-selected sources have type Unknown
 * - Linux: ❌ Not implemented - Queries return false and operations fail
 * - Android: ❌ Not implemented - Queries return false and operations fail
 * - iOS: ❌ Not implemented - Queries return false and operations fail
 * - OpenHarmony: ❌ Not implemented - Queries return false and operations fail
 *
 * @code
 * auto source = CaptureSource::FromDisplay(DisplayManager::GetInstance().GetPrimary());
 * ScreenCapturer::Capture(source, {}, [](bool ok, std::shared_ptr<Image> image) {
 *   if (ok) image->SaveToFile("/tmp/screenshot.png");
 * });
 * @endcode
 */
class ScreenCapturer {
 public:
  /** @brief Checks for a usable capture backend, not permission or target validity. */
  static bool IsSupported();

  /**
   * @brief Checks screen and system audio capture access without prompting.
   * @return false for denied, undetermined or unavailable permission.
   *
   * @note Platform availability:
   * - macOS: ✅ Screen Recording preflight, independent of Accessibility.
   * - Windows: ⚠️ No shared grant. Returns false, check backend support separately.
   * - Linux: ⚠️ No shared grant. Returns false, portal grants are per session.
   * - Android: ❌ Unsupported.
   * - iOS: ❌ Unsupported.
   * - OpenHarmony: ❌ Unsupported.
   */
  static bool HasPermission();
  /**
   * @brief Requests system capture permission from the UI thread.
   * @return false when not granted or no shared permission exists.
   * @see HasPermission() for platform availability.
   */
  static bool RequestPermission();
  /**
   * @brief Opens the system recording privacy settings.
   * @return false when no corresponding page exists or opening it failed.
   * @see HasPermission() for platform availability.
   */
  static bool OpenPermissionSettings();
  /** @brief Checks for an available interactive source selection backend. */
  static bool IsSourceSelectionSupported();
  /** @brief Checks whether a target kind can be specified without the picker.
   * @param type Kind to test; None always returns false. */
  static bool IsDirectCaptureSupported(CaptureSourceType type);

  /** @brief Selects exactly one source in system UI; only one picker may be pending.
   * @param options Allowed types and picker owner.
   * @param callback (true, source) on selection, (true, nullptr) on user cancellation,
   * (false, nullptr) on invalid input, denial, unsupported operation or failure. */
  static void SelectSource(
      const CaptureSourceSelectionOptions& options,
      std::function<void(bool, std::shared_ptr<CaptureSource>)> callback);

  /** @brief Captures a new frame, optionally cropping it, without saving a file.
   * @param source Target retained until completion; null or busy sources fail.
   * @param options Physical-pixel crop and cursor policy.
   * @param callback (true, independent image) on success, (false, nullptr) on failure.
   * A returned image remains usable after the source and native frame are released. */
  static void Capture(std::shared_ptr<CaptureSource> source,
                      const ScreenCaptureOptions& options,
                      std::function<void(bool, std::shared_ptr<Image>)> callback);

  /**
   * @brief Checks whether single-view capture is supported for the default view backend.
   *
   * Equivalent to IsViewCaptureSupportedForBackend(View::GetDefaultBackend(), method).
   * Never prompts for permission, never creates UI, and does not guarantee runtime
   * permission or target validity.
   *
   * @param method Capture strategy to query (Auto, DirectSnapshot, or WindowCrop).
   * @return true if the current platform and default view backend support @p method;
   *         false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ DirectSnapshot supported via AppKit/CoreAnimation on all supported
   *   macOS versions; ⚠️ WindowCrop requires macOS 14+ ScreenCaptureKit and Screen
   *   Recording permission.
   * - Windows: ✅ DirectSnapshot supported independently on both classic Win32
   *   (PrintWindow/GDI, opaque surface) and WinUI 3 (RenderTargetBitmap, preserves
   *   per-pixel transparency when compiled with NATIVEAPI_ENABLE_WINUI3); ⚠️
   *   WindowCrop requires Windows 10 2004+ Windows.Graphics.Capture in an
   *   interactive desktop session.
   * - Linux: ✅ DirectSnapshot supported on GTK 4 (GtkWidgetPaintable/GSK) and
   *   GTK 3 (Cairo surface draw); ⚠️ WindowCrop supported on GTK 4 only (❌ on GTK 3).
   * - Android: ❌ Not implemented - Always returns false.
   * - iOS: ❌ Not implemented - Always returns false.
   * - OpenHarmony: ❌ Not implemented - Always returns false.
   */
  static bool IsViewCaptureSupported(ViewCaptureMethod method);

  /**
   * @brief Checks whether single-view capture is supported for a specific ViewBackend.
   *
   * Allows callers on Windows to query classic Win32 (ViewBackend::Native) and
   * WinUI 3 (ViewBackend::WinUI3) capture capabilities independently without
   * confusing the capture API with the view toolkit backend.
   *
   * @param backend View toolkit backend to test.
   * @param method Capture strategy to test.
   * @return true if @p backend is available in this build and supports @p method;
   *         false otherwise.
   * @see IsViewCaptureSupported() for platform availability.
   */
  static bool IsViewCaptureSupportedForBackend(ViewBackend backend, ViewCaptureMethod method);

  /**
   * @brief Asynchronously captures a single View (or sub-region) into an independent SDR image.
   *
   * Calls use the host UI thread and require a running event loop. When the main-thread
   * dispatcher is active, @p callback is invoked on a later UI-loop turn exactly once
   * (never synchronously re-entrant on the caller stack), and IsViewCapturePending()
   * returns false by the time @p callback runs. Without a dispatcher, @p callback is
   * invoked synchronously on the caller thread with ViewCaptureStatus::Failed and 0 is
   * returned. An empty @p callback does nothing and returns 0. Runtime shutdown may
   * revoke pending deliveries.
   *
   * Failure and lifecycle guarantees:
   * - Null or detached view -> ViewCaptureStatus::NotMounted.
   * - Hidden view, hidden ancestor, hidden window, or minimized window -> ViewCaptureStatus::Hidden.
   * - Zero-size view or region clipped to empty -> ViewCaptureStatus::EmptyRegion.
   * - Non-finite, negative, zero-area, or out-of-view @c region -> ViewCaptureStatus::InvalidRegion.
   * - Unauthorized WindowCrop -> ViewCaptureStatus::PermissionDenied (never bypasses
   *   platform authorization or falls back to DirectSnapshot).
   * - Owning window closed/destroyed while in flight -> ViewCaptureStatus::WindowDestroyed.
   * - Cancelled via CancelViewCapture() -> ViewCaptureStatus::Cancelled.
   * - Unsupported backend, method, or option combination (e.g., include_cursor with
   *   DirectSnapshot, clip_to_ancestors == false with WindowCrop/Win32, or
   *   preserve_transparency == true on opaque backends) -> ViewCaptureStatus::Unsupported.
   *
   * @param view Target view to capture; retained weakly/safely so destruction is detected.
   * @param options Method, clipping, transparency, cursor, optional window source, and
   *        view-local logical sub-region configuration (copied when submitted).
   * @param callback Completion callback invoked once with the image and full capture metadata.
   * @return Non-zero request identifier for querying or cancelling the in-flight capture,
   *         or 0 if @p callback is empty or settled synchronously without a dispatcher.
   *
   * @note Platform availability:
   * - macOS: ✅ ViewBackend::Native DirectSnapshot renders the NSView/CALayer subtree
   *   into an sRGB Bgra8Premultiplied bitmap at NSWindow.backingScaleFactor, preserving
   *   transparent backgrounds, nested semi-transparent subviews, parent masksToBounds,
   *   NSScrollView viewport clipping, and CALayer transforms, immune to external window
   *   occlusion. WindowCrop (macOS 14+) captures via ScreenCaptureKit with
   *   initWithDesktopIndependentWindow: (occlusion excluded, requires Screen Recording
   *   permission, preserves alpha only when NSWindow.opaque is false).
   * - Windows (Classic Win32 / ViewBackend::Native): ✅ DirectSnapshot renders the
   *   owning window client surface via PrintWindow (PW_CLIENTONLY | PW_RENDERFULLCONTENT)
   *   at Per-Monitor V2 DPI and crops to the view's clipped HWND bounds (Bgra8Straight,
   *   sRGB, occlusion excluded; flattens transparent backgrounds to opaque so
   *   preserve_transparency == true and clip_to_ancestors == false report Unsupported;
   *   child HWND transforms are stored only). WindowCrop uses Windows.Graphics.Capture
   *   (Bgra8Straight, sRGB, occlusion excluded, opaque).
   * - Windows (WinUI 3 / ViewBackend::WinUI3): ✅ DirectSnapshot renders the XAML
   *   UIElement via RenderTargetBitmap at XamlRoot.RasterizationScale (unpremultiplied
   *   to Bgra8Straight, sRGB, occlusion excluded, preserves per-pixel transparent
   *   backgrounds, nested semi-transparent controls, ScrollViewer clipping, Clip, and
   *   CompositeTransform; supports both clip_to_ancestors true and false). WindowCrop
   *   uses Windows.Graphics.Capture cropped to TransformToVisual bounds (Bgra8Straight,
   *   sRGB, occlusion excluded, opaque).
   * - Linux: ✅ ViewBackend::Native DirectSnapshot uses GtkWidgetPaintable + GSK Cairo
   *   renderer on GTK 4 or gtk_widget_draw to a Cairo ARGB32 surface on GTK 3 at
   *   gtk_widget_get_scale_factor (Rgba8Straight, sRGB, occlusion excluded, preserves
   *   transparent backgrounds, ScrollView/overflow clipping, and GTK 4 CSS transforms).
   *   WindowCrop is supported on GTK 4 (GtkWindow paintable crop) and unsupported on GTK 3.
   * - Android: ❌ Not implemented - Completes with ViewCaptureStatus::Unsupported.
   * - iOS: ❌ Not implemented - Completes with ViewCaptureStatus::Unsupported.
   * - OpenHarmony: ❌ Not implemented - Completes with ViewCaptureStatus::Unsupported.
   */
  static ViewCaptureRequestId CaptureView(
      std::shared_ptr<View> view,
      const ViewCaptureOptions& options,
      std::function<void(const ViewCaptureResult&)> callback);

  /**
   * @brief Cancels an in-flight asynchronous view capture request.
   *
   * When @p request_id refers to a pending request, aborts underlying native capture
   * work where possible and delivers ViewCaptureStatus::Cancelled exactly once to the
   * request's callback on the main thread. Safe to call multiple times or after
   * settlement.
   *
   * @param request_id Identifier returned by CaptureView().
   * @return true if the request was pending and cancellation was accepted; false if
   *         @p request_id is 0, unknown, or already settled.
   */
  static bool CancelViewCapture(ViewCaptureRequestId request_id);

  /**
   * @brief Checks whether a view capture request is still in flight.
   *
   * @param request_id Identifier returned by CaptureView().
   * @return true while the request has not yet settled or been cancelled; false otherwise.
   */
  static bool IsViewCapturePending(ViewCaptureRequestId request_id);

 private:
  ScreenCapturer() = delete;
};
}  // namespace nativeapi
