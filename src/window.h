#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include "foundation/color.h"
#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/geometry.h"
#include "foundation/id_allocator.h"
#include "foundation/native_object_provider.h"

namespace nativeapi {

class EventRequest;
namespace detail { struct WindowEventSubscription; struct WindowPropertyDispatch; }

class Image;
class View;
class WindowShape;
class WindowShadow;
class WindowTaskbar;

/**
 * @typedef WindowId
 * @brief Unique identifier for a window instance.
 *
 * This type is used to uniquely identify window instances across the system.
 * Each window gets assigned a unique ID when created.
 */
typedef IdAllocator::IdType WindowId;

/**
 * @typedef WindowFocusId
 * @brief Opaque token identifying a saved control-focus snapshot within a window.
 *
 * Returned by Window::SaveFocus() and consumed by Window::RestoreFocus() or
 * Window::DiscardSavedFocus(). Zero (IdAllocator::kInvalidId) indicates that no
 * focusable control was saved.
 */
typedef IdAllocator::IdType WindowFocusId;

/**
 * Base class for all window-related events
 *
 * This class provides common functionality for window events,
 * including access to the window ID that triggered the event.
 *
 * WindowManager reports observed changes for every process window. Window
 * subscriptions receive those observations for their native identity, and
 * Window itself produces cancellable close requests before its native action.
 */
class WindowEvent : public Event {
 public:
  /**
   * Constructor for WindowEvent
   * @param window_id The window ID associated with this event
   */
  explicit WindowEvent(WindowId window_id) : window_id_(window_id) {}

  /**
   * Virtual destructor
   */
  virtual ~WindowEvent() = default;

  /**
   * Get the window ID associated with this event
   * @return The window ID
   */
  WindowId GetWindowId() const { return window_id_; }

  /**
   * Get a string representation of the event type (for debugging)
   * Default implementation returns "WindowEvent"
   */
  std::string GetTypeName() const override { return "WindowEvent"; }

 private:
  WindowId window_id_;
};

/**
 * @brief Light or dark appearance for the application or an individual window.
 *
 * Passed to Application::SetBrightness() and Window::SetBrightness() to
 * override the appearance the operating system would otherwise apply, and
 * returned by Application::GetSystemBrightness() and Window::GetBrightness().
 */
enum class Brightness {
  /** Follow the inherited or operating system appearance setting, or unknown. */
  System,
  /** Always use the light appearance. */
  Light,
  /** Always use the dark appearance. */
  Dark
};

/**
 * @brief Title bar style options for windows.
 *
 * Defines how a window's title bar should be displayed. This affects the
 * appearance and visibility of the standard window title bar including the
 * title text and window control buttons (minimize, maximize, close).
 *
 * @note Platform behavior may vary:
 * - Windows: Hidden style removes the title bar; the desktop compositor's frame (border,
 *   shadow, rounded corners) stays. Without a shadow, or with a custom shadow or a shape,
 *   the window has no frame at all and its edges resize from inside the content
 * - macOS: Hidden style creates a borderless window with transparent title bar
 * - Linux: Hidden style removes window decorations entirely
 */
enum class TitleBarStyle {
  /**
   * Standard title bar with default platform appearance.
   * Shows title text and standard window control buttons.
   */
  Normal,

  /**
   * No title bar and no window control buttons: the window is bare on every
   * platform, for an application that draws its own chrome.
   *
   * The content owns the area where the title bar was: dragging there does
   * not move the window. Move it from custom chrome with
   * Window::StartDragging() (or a WindowDragSession). Handle a double-click
   * in that custom chrome with Window::PerformTitleBarDoubleClick(). On macOS,
   * empty backgrounds in the original title-bar band automatically perform that
   * action; controls, custom mouse handlers and host window dispatchers keep it.
   * - macOS: the content extends under a title bar that is transparent and
   *   empty; the window buttons are hidden. The system is kept from moving
   *   the window, even while IsMovable() is true. To keep the buttons over
   *   the content, use Normal with SetContentUnderTitleBar() instead,
   *   or turn them back on with SetWindowControlButtonsVisible() after
   *   setting this style.
   * - Windows: the content reaches the top edge of the window; the resize
   *   border stays on the other sides. A band as thick as that border along
   *   the top of the content still resizes the window, also over child
   *   windows of the same thread (such as a Flutter view), so content there
   *   does not receive the mouse.
   * - Linux: the window's header bar is hidden, which takes its buttons with
   *   it.
   *
   * Switching between styles keeps the window's frame (position and outer
   * size); the content area grows or shrinks by the title bar instead, and
   * the window control buttons go back to what the style implies - set
   * SetWindowControlButtonsVisible() afterwards to override that.
   */
  Hidden,

  /**
   * Compact transparent title bar with integrated toolbar styling.
   *
   * - macOS: configures a transparent, title-hidden full-size content window
   *   with `NSWindowToolbarStyleUnifiedCompact`, `NSTitlebarSeparatorStyleNone`,
   *   a borderless `NSToolbar` (`showsBaselineSeparator = NO`), visible window
   *   control buttons by default, and full-screen presentation options including
   *   `NSApplicationPresentationAutoHideToolbar`.
   * - Windows / Linux / OpenHarmony / WASI: behaves like Hidden (content
   *   reaches the top edge for custom chrome) while preserving Compact from
   *   GetTitleBarStyle().
   */
  Compact
};

/**
 * @brief Screen edge reserved by a window docked as a desktop toolbar.
 * @see Window::Dock() for platform availability.
 */
enum class WindowDockSide {
  /** No desktop space is reserved. */
  None,
  /** Reserve space at the left edge of the window's monitor. */
  Left,
  /** Reserve space at the right edge of the window's monitor. */
  Right
};

/**
 * @brief Preferred rounding of the corners drawn by the window compositor.
 * @see Window::SetCornerPreference() for platform availability.
 */
enum class WindowCornerPreference {
  /** Let the system choose its normal corner style. */
  Default,
  /** Ask the system to leave the corners square. */
  DoNotRound,
  /** Ask the system to round the corners. */
  Round,
  /** Ask the system to use a smaller corner radius. */
  RoundSmall
};

/**
 * @brief Stacking level of a top-level window relative to system chrome.
 * @see Window::SetLevel() for platform availability.
 */
enum class WindowLevel {
  /** Normal application window stacking order. */
  Normal,
  /** Above normal windows; equivalent to SetAlwaysOnTop(true). */
  Floating,
  /** Above the menu bar / taskbar, e.g. status overlays. */
  Status,
  /** Above everything normally visible, including the Dock. */
  ScreenSaver
};

/**
 * @brief Settings applied by Window::SetPopupWindow().
 *
 * They are the composition every anchored popup, menu, tooltip and floating
 * panel needs; each field maps onto one existing Window setter, so the preset
 * is only a shorthand and the setters can still be called afterwards.
 */
struct PopupWindowOptions {
  /** Do not activate the application or take keyboard focus when shown (SetNonActivating). */
  bool non_activating = true;
  /** Hide the system title bar and frame (SetFrameless). */
  bool frameless = true;
  /** Keep the popup out of the taskbar and window switcher (SetVisibleInTaskbar). */
  bool visible_in_taskbar = false;
  /** Emit WindowDismissRequestedEvent on outside clicks and Escape (SetLightDismiss). */
  bool light_dismiss = true;
  /** Draw the system shadow around the frameless popup (SetHasShadow). */
  bool has_shadow = true;
  /**
   * Stacking level relative to other windows (SetLevel). Normal is enough to
   * stay above the parent on every desktop platform; Floating or Status also
   * keep the popup above other applications' windows.
   */
  WindowLevel level = WindowLevel::Normal;
};

/** Native window-server number; distinct from nativeapi's WindowId. */
using WindowNumber = int64_t;

/**
 * @brief A window property reported by WindowPropertyChangedEvent.
 *
 * Each value names a getter on Window; read it there for the new value.
 */
enum class WindowProperty {
  /** Window::GetTitle() */
  Title,
  /** Window::IsResizable() */
  Resizable,
  /** Window::IsMovable() */
  Movable,
  /** Window::IsMinimizable() */
  Minimizable,
  /** Window::IsMaximizable() */
  Maximizable,
  /** Window::IsFullScreenable() */
  FullScreenable,
  /** Window::IsClosable() */
  Closable,
  /** Window::IsWindowControlButtonsVisible() */
  WindowControlButtonsVisible,
  /** Window::IsAlwaysOnTop() */
  AlwaysOnTop,
  /** Window::IsAlwaysOnBottom() */
  AlwaysOnBottom,
  /** Window::GetTitleBarStyle() */
  TitleBarStyle,
  /** Window::IsFrameless() */
  Frameless
};

/**
 * @brief Whether any part of a window can be seen.
 * @see Window::GetOcclusionState() for platform availability.
 */
enum class WindowOcclusionState {
  /** The platform cannot tell. */
  Unknown,
  /** Some part of the window is on screen and not covered. */
  Visible,
  /** Nothing of the window can be seen: hidden, minimized, on another
      workspace, off screen or covered by other windows. */
  Occluded
};

/**
 * @brief Translucent materials that can replace a window's background.
 *
 * A visual effect blurs or samples whatever is behind the window and draws the
 * result where the background color would be. The window's content has to leave
 * that area unpainted for the material to show.
 *
 * The values are named after the platform that defines the material. Each of
 * them is accepted on every platform that has visual effects at all; where the
 * exact material does not exist, the closest one is used, as listed per value.
 * Linux, Android, iOS and OpenHarmony have no visual effects.
 *
 * @see Window::SetVisualEffect() for platform availability.
 */
enum class VisualEffect {
  /** No visual effect: the window shows its background color. */
  None,

  /**
   * A plain blur of what is behind the window, the most see-through material.
   * - Windows: the acrylic system backdrop on Windows 11 22H2 and later, the
   *   nearest material that covers the whole window there; the plain blur behind
   *   on Windows 10, which stops at the title bar
   * - macOS: NSVisualEffectMaterialSidebar
   */
  Blur,

  /**
   * A heavier, tinted blur.
   * - Windows: Acrylic - the system backdrop on Windows 11 22H2 and later, the
   *   acrylic blur-behind on Windows 10 1803 and later
   * - macOS: NSVisualEffectMaterialUnderWindowBackground
   */
  Acrylic,

  /**
   * A nearly opaque material tinted by the desktop wallpaper.
   * - Windows: Mica (Windows 11 22H2 and later)
   * - macOS: NSVisualEffectMaterialWindowBackground
   */
  Mica,

  /**
   * Mica with a stronger tint, meant for windows with tabs in the title bar.
   * - Windows: Mica Alt (Windows 11 22H2 and later)
   * - macOS: NSVisualEffectMaterialTitlebar
   */
  MicaAlt,

  /**
   * The dark material of heads-up panels.
   * - Windows: same as Acrylic
   * - macOS: NSVisualEffectMaterialHUDWindow
   */
  Hud,

  /**
   * The material of popovers.
   * - Windows: same as Acrylic
   * - macOS: NSVisualEffectMaterialPopover
   */
  Popover,

  /**
   * The material of menus, which suits a window shown from a tray icon.
   * - Windows: same as Acrylic
   * - macOS: NSVisualEffectMaterialMenu
   */
  Menu
};

/**
 * @brief Window edges and corners that a user-driven resize can start from.
 *
 * Passed to Window::StartResizing() to select which edge or corner follows
 * the mouse. Edges are named from the user's point of view, so Top is the
 * edge nearest the title bar on every platform.
 */
enum class ResizeEdge {
  /** The top edge; dragging changes the height while the bottom edge stays. */
  Top,
  /** The left edge; dragging changes the width while the right edge stays. */
  Left,
  /** The right edge; dragging changes the width while the left edge stays. */
  Right,
  /** The bottom edge; dragging changes the height while the top edge stays. */
  Bottom,
  /** The top-left corner; both width and height change. */
  TopLeft,
  /** The top-right corner; both width and height change. */
  TopRight,
  /** The bottom-left corner; both width and height change. */
  BottomLeft,
  /** The bottom-right corner; both width and height change. */
  BottomRight
};

/**
 * @brief Preferred orientation policy for a top-level window or scene.
 *
 * Distinct from the read-only DisplayOrientation reported by Display.
 * @see Window::SetPreferredOrientation() for platform availability.
 */
enum class WindowOrientation {
  /** Follow the system or application default orientation policy. */
  Unspecified,
  /** Lock to upright portrait orientation. */
  Portrait,
  /** Lock to primary landscape orientation. */
  Landscape,
  /** Lock to upside-down portrait orientation. */
  PortraitInverted,
  /** Lock to secondary (180-degree rotated) landscape orientation. */
  LandscapeInverted,
  /** Allow any orientation driven by the device sensor. */
  Sensor,
  /** Allow either landscape orientation driven by the device sensor. */
  SensorLandscape,
  /** Lock to the user's current orientation. */
  UserLocked
};

/**
 * @class Window
 * @brief Cross-platform window abstraction class.
 *
 * This class provides a unified interface for creating and managing windows
 * across different operating systems. It encapsulates all window-related
 * functionality including size, position, visibility, focus, and appearance.
 *
 * The Window class uses the PIMPL idiom to hide platform-specific implementation
 * details and provide a clean, consistent API across all supported platforms.
 *
 * @note OpenHarmony: the ArkTS host must attach its WindowStage or existing
 *       windows through platform/ohos/ohos_window.h. The host owns creation,
 *       content and Ability lifecycle. Geometry is in logical units, converted
 *       with the current display density. Asynchronous native operations take
 *       effect later; getters read the actual native state. Unsupported device
 *       or window operations leave that state unchanged. GetTitle() and policy
 *       getters without an SDK query remember only successful nativeapi changes.
 *
 * @note This class is not thread-safe. All window operations should be performed
 *       on the main UI thread.
 */
class Window : public EventEmitter<WindowEvent>, public NativeObjectProvider,
               public std::enable_shared_from_this<Window> {
 public:
  /**
   * @brief Default constructor creates a new window with default settings.
   *
   * Creates a new window with platform-default size, position, and properties.
   * The window is initially hidden and must be explicitly shown.
   * The window is automatically registered in the WindowRegistry.
   * @note OpenHarmony: creation is asynchronous and belongs to WindowStage.
   *       Use the platform host's CreateSubWindow completion instead. This
   *       constructor leaves an unattached, invalid wrapper on OpenHarmony.
   */
  Window();

  /**
   * @brief Wraps an existing platform-specific native window handle.
   *
   * Creates a Window wrapper around an already-existing native window rather
   * than creating a new OS window. Wrapping reuses the WindowId already
   * attached to the native window (or allocates and attaches one on first
   * wrap), so the resulting wrapper compares equal by ID to windows returned
   * by WindowManager.
   *
   * Accepted handle types by platform:
   * - macOS: `NSWindow*`
   * - Windows: `HWND`
   * - Linux: `GtkWindow*` (`GtkWidget*`); GTK 3 and GTK 4 also accept the
   *   toplevel `GdkWindow*` / `GdkSurface*` of a `GtkWindow`. A bare X11
   *   `Window` XID or a `wl_surface*` cannot be wrapped: the Linux backend is
   *   a `GtkWindow` wrapper, and an integer XID would not survive GTK's pointer
   *   type checks. On GTK 4 a surface without a `GtkWindow` owner yields an
   *   invalid window (GetNativeObject() returns nullptr).
   * - iOS: `UIWindow*`
   * - Android: `ANativeWindow*`
   * - OpenHarmony: borrowed opaque token returned by an attached Window's
   *   GetNativeObject(), not an `OHNativeWindow` surface or a `napi_value`
   *
   * @param native_window Pointer to an existing platform-specific window handle.
   * @note Ownership and lifecycle: The caller or host (for example, a Flutter
   *       runner or window controller) retains ownership of the underlying
   *       native window. Destroying or disposing the wrapper releases only the
   *       wrapper handle, its event listeners, and per-wrapper hooks (on macOS,
   *       dropping the wrapper's retain on the `NSWindow`); it does not close
   *       or destroy the native window. Call Close() to request closing it.
   */
  Window(void* native_window);

  /**
   * @brief Virtual destructor releases the wrapper and its event listeners.
   *
   * Shuts down the wrapper's event emitter and unregisters per-wrapper hooks
   * without closing or destroying the underlying native window.
   */
  virtual ~Window();
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;
  Window(Window&&) = delete;
  Window& operator=(Window&&) = delete;

  /**
   * @brief Whether cancellable close requests are supported on this platform.
   * @return True on desktop platforms and an initialized OpenHarmony host.
   *         OpenHarmony accepts requests only for attached child windows;
   *         Ability-owned main windows cannot be destroyed with Close().
   */
  static bool IsCloseSupported();

  /**
   * @brief Requests closing this native window, subject to confirmation.
   *
   * Emits WindowCloseRequestedEvent on this window's subscribed wrappers. A
   * listener may cancel, or keep an owned EventDecision while awaiting work.
   * All approvals continue the host's original close handling on the UI thread;
   * a host can still refuse. Repeated calls share the pending request. Native
   * destruction invalidates its decisions, even if a handle still exists.
   * Close requests are object-level events, not WindowManager notifications.
   *
   * @return True if the request was submitted (not proof the window closed),
   *         false for unsupported platforms, immediate invalidity or dispatch failure.
   * @note May queue a lifetime-guarded request to the target UI loop. Successful
   *       submission does not prove native validity; it is rechecked on UI.
   *       Host close handling may also exit the app.
   * @note Platform availability:
   * - macOS: ✅ Supported - Continues performClose and the host delegate.
   * - Windows: ✅ Supported - Continues the host WM_CLOSE handler.
   * - Linux: ✅ Supported - Continues GTK delete-event handling, X11 or Wayland.
   * - Android: ❌ Unsupported - Returns false.
   * - iOS: ❌ Unsupported - Returns false.
   * - OpenHarmony: ⚠️ Close() accepts attached child windows only; main windows
   *   return false. Public SDK title-button closes on attached main/child windows
   *   also emit this object's cancellable/deferred request. Approval resumes the
   *   original SDK close; nativeapi does not terminate the Ability itself.
   */
  bool Close();

  /**
   * @brief Gets the unique identifier for this window.
   *
   * @return WindowId The unique identifier assigned to this window
   */
  WindowId GetId() const;

  /**
   * @brief Gets the native window-server number for platform interoperability.
   *
   * This number is assigned by the OS and can change with the native window's
   * lifetime. Continue using GetId() for nativeapi lookups and events.
   * Native pointers/handles are exposed through GetNativeObject().
   *
   * @return The native number, or 0 when unsupported. On macOS -1 indicates
   *         that AppKit has not assigned a window-server number.
   * @note Platform availability:
   * - macOS: ✅ NSWindow windowNumber (CGWindowID when assigned).
   * - Windows: ❌ Returns 0; use GetNativeObject() for the HWND.
   * - Linux: ❌ Returns 0.
   * - Android: ❌ Returns 0.
   * - iOS: ❌ Returns 0.
   * - OpenHarmony: ❌ Returns 0.
   */
  WindowNumber GetNativeNumber() const;

  // === Content view ===

  /**
   * @brief Gets the view filling the window's content area.
   *
   * Created on first call and cached: the same instance is returned for the
   * life of the window. It wraps the window's existing content view (a Flutter
   * or GPUI view when a host framework owns the window), so subviews added to
   * it sit on top of that content. Its frame follows the content area;
   * View::SetFrame() on it is ignored.
   *
   * On OpenHarmony, the host attaches a native ContentSlot first. The root
   * fills that slot, is cached across slot reattachment and leaves surrounding
   * ArkTS content alone. Without a slot this method returns nullptr.
   *
   * @return The root view, or nullptr when View::IsSupported() is false or
   *         the native window is gone.
   */
  std::shared_ptr<View> GetContentView() const;

  /**
   * @brief Captures a bitmap snapshot of this window's currently rendered content area.
   *
   * Renders the window's content area directly into an independent SDR `Image`
   * without prompting for OS screen-recording permission and without capturing
   * overlapping external windows.
   *
   * Returns `nullptr` when the window is closed or destroyed, its content area
   * is empty (zero width or height), capture fails, or the platform does not
   * support direct window content snapshots.
   *
   * @return A shared pointer to the captured content Image, or nullptr if
   *         capture failed, the window/content area is invalid or empty, or
   *         the platform is unsupported.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Renders `NSWindow.contentView` via AppKit
   *   `bitmapImageRepForCachingDisplayInRect:` / `cacheDisplayInRect:toBitmapImageRep:`
   *   (laying out the subtree if needed), falling back to CoreAnimation
   *   `CALayer renderInContext:` at the window's backing scale factor. Works
   *   for both on-screen and offscreen windows without Screen Recording permission.
   * - Windows: ✅ Fully supported - Captures the client area via `PrintWindow`
   *   (`PW_CLIENTONLY | PW_RENDERFULLCONTENT`, falling back to `PW_CLIENTONLY`)
   *   into a top-down 32-bit BGRA DIB section at the window's physical client
   *   dimensions for both classic Win32 and WinUI 3 windows.
   * - Linux: ✅ Fully supported - On GTK 4 renders the window's content widget
   *   via `GtkWidgetPaintable` + `GskCairoRenderer` at `gtk_widget_get_scale_factor`;
   *   on GTK 3 draws the content widget via `gtk_widget_draw` onto a Cairo ARGB32
   *   surface.
   * - Android: ❌ Not applicable - Always returns nullptr.
   * - iOS: ❌ Not applicable - Always returns nullptr.
   * - OpenHarmony: ❌ Not applicable - Always returns nullptr.
   */
  std::shared_ptr<Image> CaptureContentImage() const;

  // === Focus Management ===

  /**
   * @brief Brings the window to the front and gives it keyboard focus.
   *
   * Makes this window the active window and brings it to the foreground,
   * restoring it first when minimized. Does nothing while IsFocusable() is
   * false. The window that had the focus before is remembered for Blur(); so
   * is it by Show(). The request is asynchronous on every platform: check
   * IsFocused() after the platform reports the change (WindowFocusedEvent).
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - Activates the application unless IsNonActivating().
   *   macOS 14+ activation is cooperative, so the system can still decline it.
   * - Windows: ⚠️ Best effort - When the foreground lock refuses the request it
   *   is retried with the foreground thread's input state attached; the
   *   system may still only flash the taskbar button.
   * - Linux: ⚠️ Best effort - Presents with the current event or X server time;
   *   the window manager or compositor (Wayland: activation tokens) decides.
   * - Android: ❌ Not applicable - Focus follows the Activity lifecycle
   * - iOS: ⚠️ Partial - Makes the window the key window
   * - OpenHarmony: ⚠️ Attached main/child windows only; asynchronous focus transfer within the application.
   */
  void Focus();

  /**
   * @brief Removes keyboard focus from the window and returns it to where it
   *        was before.
   *
   * The window stays visible and in place. The focus goes to the window that
   * had it before the last Focus() or Show() of this window, if that one can
   * still take it: another window of this application, or another
   * application (the launcher case: hide a search bar and type into the
   * previous app again). Otherwise the platform picks the next window. Does
   * nothing when the window does not have the focus.
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - Another app is activated after yielding activation
   *   to it; with no target, the app this one last took the focus from.
   * - Windows: ✅ Supported - Without a usable target, the next window down the
   *   Z order gets the foreground.
   * - Linux: ⚠️ Partial - X11 asks the window manager to activate the previous
   *   window, else the next one down its stacking order. Wayland can only
   *   return focus to another window of this application; otherwise the
   *   window is lowered and the compositor decides.
   * - Android: ❌ Not applicable - Focus follows the Activity lifecycle
   * - iOS: ⚠️ Partial - Resigns the key window
   * - OpenHarmony: ⚠️ Returns focus to a visible attached window of the same application.
   */
  void Blur();

  /**
   * @brief Checks whether this window currently has keyboard input focus.
   *
   * This is a strictly read-only query that never activates the application or
   * steals focus. Focus is modeled across four distinct concepts:
   * - Application activation: `Application::IsActive()`
   * - Window focus: `Window::IsFocused()` / `WindowManager::GetFocused()`
   * - Native key / main window roles (where natively defined):
   *   `Window::IsKeyWindow()`, `Window::IsMainWindow()`
   * - Child control focus inside a window: `View::IsFocused()`
   *
   * Once native focus transitions settle, `IsFocused()` agrees with
   * `WindowFocusedEvent` and `WindowBlurredEvent`.
   *
   * @return true if this window currently receives keyboard input focus;
   *         false if unfocused, closed, or unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps to `NSWindow.isKeyWindow` (false when
   *   closed). A non-activating panel can be focused/key while
   *   `Application::IsActive()` is false and another document window remains
   *   the main window (`IsMainWindow()`).
   * - Windows: ✅ Fully supported - True when this top-level HWND is the
   *   foreground window and thread keyboard focus resides on it or one of its
   *   descendants (for both Classic Win32 and WinUI 3 windows).
   * - Linux: ✅ Fully supported - Maps to `gtk_window_is_active()` (GTK 3/4).
   * - Android: ⚠️ Partial - True when the wrapped Activity window currently
   *   has window focus (`hasWindowFocus()`).
   * - iOS: ✅ Fully supported - Maps to `UIWindow.isKeyWindow`.
   * - OpenHarmony: ✅ Supported - True when the attached native window reports
   *   focused state from the host SDK.
   */
  bool IsFocused() const;

  /**
   * @brief Checks whether this window is natively the application's key window.
   *
   * A key window is the native window receiving keyboard input on platforms
   * that explicitly define a key-window role (AppKit `NSWindow.isKeyWindow` on
   * macOS and UIKit `UIWindow.isKeyWindow` on iOS). On platforms without an
   * independent key-window concept, this method does not fabricate or alias
   * `IsFocused()`: check `IsKeyWindowSupported()` and use `IsFocused()` /
   * `WindowManager::GetFocused()` instead.
   *
   * This is a strictly read-only query that never activates the application or
   * steals focus. Once transitions settle on supported platforms, it agrees
   * with `WindowBecameKeyEvent` and `WindowResignedKeyEvent`.
   *
   * @return true if the platform supports key windows and this window is
   *         currently the native key window; false otherwise (including on all
   *         platforms where `IsKeyWindowSupported()` is false).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads `NSWindow.isKeyWindow` (false when closed).
   * - Windows: ❌ Not supported - No independent key-window concept; always returns false.
   * - Linux: ❌ Not supported - No independent key-window concept; always returns false.
   * - Android: ❌ Not supported - Always returns false.
   * - iOS: ✅ Fully supported - Reads `UIWindow.isKeyWindow`.
   * - OpenHarmony: ❌ Not supported - Always returns false.
   */
  bool IsKeyWindow() const;

  /**
   * @brief Checks whether this platform natively defines a key-window role.
   *
   * @return true on macOS and iOS; false on Windows, Linux, Android, and OpenHarmony.
   * @see IsKeyWindow() for semantics and event pairing.
   */
  static bool IsKeyWindowSupported();

  /**
   * @brief Checks whether this window is natively the application's main window.
   *
   * On macOS, AppKit distinguishes the **main window** (`NSWindow.isMainWindow`,
   * the primary document/content window of the active application that drives
   * main-menu commands) from the **key window** (`NSWindow.isKeyWindow`, which
   * may temporarily be an auxiliary panel, inspector, or non-activating popup
   * while the document window remains main). This is distinct from
   * `Application::GetPrimaryWindow()` (a static application-configured window
   * reference) and from `Window::IsFocused()`.
   *
   * On platforms without a native main-window role, this method does not
   * fabricate or alias `IsFocused()` or `Application::GetPrimaryWindow()`:
   * check `IsMainWindowSupported()` first.
   *
   * This is a strictly read-only query that never activates the application or
   * steals focus. Once transitions settle on macOS, it agrees with
   * `WindowBecameMainEvent` and `WindowResignedMainEvent`.
   *
   * @return true if the platform supports native main windows and this window
   *         is currently the native main window; false otherwise (including on
   *         all platforms where `IsMainWindowSupported()` is false).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads `NSWindow.isMainWindow` (false when closed).
   * - Windows: ❌ Not supported - No independent main-window concept; always returns false.
   * - Linux: ❌ Not supported - No independent main-window concept; always returns false.
   * - Android: ❌ Not supported - Always returns false.
   * - iOS: ❌ Not supported - Always returns false.
   * - OpenHarmony: ❌ Not supported - Always returns false.
   */
  bool IsMainWindow() const;

  /**
   * @brief Checks whether this platform natively defines a main-window role.
   *
   * @return true on macOS; false on Windows, Linux, Android, iOS, and OpenHarmony.
   * @see IsMainWindow() for semantics and event pairing.
   */
  static bool IsMainWindowSupported();

  /**
   * @brief Gets the modifier key bitmask for the current input event.
   *
   * Returns a bitmask of ModifierKey flags captured from the input event
   * currently being dispatched (such as Shift, Ctrl, Alt, or Meta held at the
   * moment of a click even if released before the handler completes), falling
   * back to the live modifier state when no input event is active.
   *
   * Does not require global keyboard monitoring permissions.
   *
   * @return Bitmask of active ModifierKey flags (0 when none or unsupported)
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads `[NSApp currentEvent].modifierFlags`,
   *   falling back to `[NSEvent modifierFlags]`.
   * - Windows: ✅ Fully supported - Reads `GetKeyState` for the current
   *   message queue state (Shift, Ctrl, Alt, Win, Caps Lock, Num Lock, Scroll Lock).
   * - Linux: ✅ Fully supported - GTK 3 reads `gtk_get_current_event_state()`
   *   falling back to `GdkKeymap`; GTK 4 reads the default seat keyboard device.
   * - Android: ❌ Not applicable - Always returns 0.
   * - iOS: ❌ Not applicable - Always returns 0.
   * - OpenHarmony: ❌ Not applicable - Always returns 0.
   */
  uint32_t GetCurrentModifiers() const;

  /**
   * @brief Checks if Caps Lock is currently active.
   *
   * Reads the live Caps Lock toggle state without requiring global keyboard
   * monitoring permissions. Subscribe to WindowModifiersChangedEvent on this
   * window to observe subsequent Caps Lock changes and focus-return refreshes.
   *
   * @return true if Caps Lock is currently on, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads `NSEventModifierFlagCapsLock` from
   *   `[NSEvent modifierFlags]`.
   * - Windows: ✅ Fully supported - Reads the toggle bit of `GetKeyState(VK_CAPITAL)`.
   * - Linux: ✅ Fully supported - Reads `gdk_device_get_caps_lock_state()` (GTK 4)
   *   or `gdk_keymap_get_caps_lock_state()` (GTK 3).
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool IsCapsLockOn() const;

  /**
   * @brief Saves a weak reference to the currently focused control within this window.
   *
   * Captures the native control or host editor (such as a SwiftUI TextField or
   * TextEditor) that currently holds keyboard focus inside this window so it
   * can be restored later with RestoreFocus(). Multiple snapshots may be saved
   * for nested modal dialogs; each call returns a distinct WindowFocusId.
   *
   * The snapshot holds only a weak reference and never extends the lifetime of
   * the control or the window.
   *
   * @return A non-zero WindowFocusId token, or 0 if the window is closed, has
   *         no focused child control, or the platform is unsupported
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Weakly captures `NSWindow.firstResponder`
   *   (unwrapping a shared field editor to its owning delegate view).
   * - Windows: ✅ Fully supported - Captures the focused child `HWND` belonging
   *   to this window.
   * - Linux: ✅ Fully supported - Weakly captures `gtk_window_get_focus()`.
   * - Android: ❌ Not applicable - Always returns 0.
   * - iOS: ❌ Not applicable - Always returns 0.
   * - OpenHarmony: ❌ Not applicable - Always returns 0.
   */
  WindowFocusId SaveFocus();

  /**
   * @brief Clears keyboard focus from the currently focused control within this window.
   *
   * Removes input focus from any active editor or control inside this window
   * without blurring or hiding the window itself.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Resigns first responder via
   *   `makeFirstResponder:nil`.
   * - Windows: ✅ Fully supported - Moves thread keyboard focus from a focused
   *   child control back to this top-level window (preserving `Window::IsFocused()`
   *   when focusable), or clears it if the window is non-focusable.
   * - Linux: ✅ Fully supported - Calls `gtk_window_set_focus(window, nullptr)`.
   * - Android: ❌ Not applicable - Always ignored.
   * - iOS: ❌ Not applicable - Always ignored.
   * - OpenHarmony: ❌ Not applicable - Always ignored.
   */
  void ClearFocus();

  /**
   * @brief Restores keyboard focus to a previously saved control snapshot.
   *
   * Consumes the snapshot identified by @p focus_id and restores keyboard focus
   * to the saved control if it is still alive, attached to this window,
   * visible, and enabled. The snapshot entry is always removed regardless of
   * whether restoration succeeds.
   *
   * @param focus_id Token previously returned by SaveFocus().
   * @return true if focus was restored to the saved control, false if
   *         @p focus_id is invalid or unknown, the window was closed, or the
   *         control was removed, hidden, disabled, or refused focus
   *
   * @see SaveFocus() for platform availability.
   */
  bool RestoreFocus(WindowFocusId focus_id);

  /**
   * @brief Discards a previously saved focus snapshot without restoring focus.
   *
   * @param focus_id Token previously returned by SaveFocus().
   * @return true if the snapshot existed and was removed, false otherwise
   *
   * @see SaveFocus() for platform availability.
   */
  bool DiscardSavedFocus(WindowFocusId focus_id);

  /**
   * @brief Checks if the window's currently focused text input has active IME composition.
   *
   * Inspects the native control or host editor that currently holds keyboard
   * focus within this window and reports whether an input method editor (IME)
   * has active uncommitted marked text. Call this synchronously inside a key
   * or submit handler to distinguish confirming an IME candidate from
   * submitting the editor's content.
   *
   * Returns false when the window has no focused text editor, when the focused
   * control does not participate in IME composition, or after composition is
   * committed or cancelled.
   *
   * @return true if the window's focused text input is currently composing,
   *         false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Queries `hasMarkedText` on the window's
   *   `firstResponder` (or its active field editor) when it conforms to
   *   `NSTextInputClient`.
   * - Windows: ✅ Fully supported - Queries `ImmGetCompositionStringW`
   *   (`GCS_COMPSTR`) on the focused child `HWND` belonging to this window.
   * - Linux: ⚠️ Partial - GTK 3 compares the focused `GtkEntry` layout text
   *   against its committed text; GTK 4 returns false because arbitrary host
   *   widgets do not expose preedit state publicly.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool IsTextComposing() const;

  // === Visibility Management ===

  /**
   * @brief Shows the window and brings it to the front.
   *
   * Makes the window visible and typically gives it focus. If the window
   * was minimized, it will be restored to its previous state.
   * @note OpenHarmony also restores the owning Ability's SDK application-hidden
   * window group for an activating show. A non-activating show keeps the SDK's
   * focusOnShow=false behavior; restoration from application hiding may require
   * an explicit Application::Show().
   */
  void Show();

  /**
   * @brief Shows the window without giving it focus.
   *
   * Makes the window visible but does not change the currently focused window.
   * Useful for showing auxiliary windows or notifications.
   */
  void ShowInactive();

  /**
   * @brief Hides the window from view.
   *
   * Makes the window invisible but does not destroy it. The window can
   * be shown again later with Show() or ShowInactive().
   */
  void Hide();

  /**
   * @brief Checks if the window is currently visible.
   *
   * @return true if the window is visible, false if hidden or minimized
   * @note OpenHarmony includes successful SDK application hiding for the owning
   * stage's main window and registered descendants. The SDK's per-window showing
   * flag alone remains true while the Ability's whole window group is hidden.
   */
  bool IsVisible() const;

  /**
   * @brief Tells whether any part of the window can be seen.
   *
   * Unlike IsVisible(), which only says the window is shown, this accounts for
   * minimizing, other workspaces and other windows on top of it. Useful to
   * pause rendering or video nobody can see. WindowOcclusionChangedEvent
   * reports changes.
   *
   * @return The current state, or WindowOcclusionState::Unknown where the
   *         platform cannot tell.
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - NSWindow.occlusionState, as the system computes it.
   * - Windows: ⚠️ Approximated - Hidden, minimized and cloaked (another
   *   virtual desktop) windows are occluded; otherwise the window is occluded
   *   when the opaque windows above it in the Z order, clipped to the screens,
   *   cover it entirely. Click-through and translucent layered windows do not
   *   count as covering.
   * - Linux: ⚠️ Partial - Hidden and minimized windows are occluded; whether
   *   other windows cover a shown one is not known, so it is Unknown (X11
   *   visibility is meaningless under a compositing manager, and Wayland
   *   does not tell).
   * - Android: ❌ Not applicable - Always Unknown
   * - iOS: ❌ Not applicable - Always Unknown
   * - OpenHarmony: ✅ Supported on an initialized Window.SessionManager host.
   *   Public SDK occlusionStateChanged (or windowVisibilityChange fallback)
   *   observations distinguish a visible portion from full occlusion. Before the
   *   first observation a shown window is Unknown; hidden windows are Occluded.
   *   Partial/absent occlusion both mean Visible. SDK rules for transparent,
   *   animated and masked windows apply; no screen-geometry approximation is used.
   *   Closed/foreign windows return Unknown. Workers marshal queries to UI.
   */
  WindowOcclusionState GetOcclusionState() const;

  /**
   * @brief Whether GetOcclusionState() can report anything but Unknown here.
   * @see GetOcclusionState() for platform availability.
   */
  static bool IsOcclusionStateSupported();
  // === Window State Management ===

  /**
   * @brief Maximizes the window to fill the available screen space.
   *
   * Expands the window to occupy the maximum available area on the screen,
   * typically excluding taskbars and docks. A window that is not shown yet
   * stays hidden and appears maximized when it is shown, also when its host
   * shows it as a restored window (a Flutter runner on its first frame);
   * IsMaximized() already reports true, and Unmaximize() takes it back.
   */
  void Maximize();

  /**
   * @brief Sets whether the window fills its monitor's work area vertically.
   * @param is_maximized_vertically true to stretch vertically, false to restore.
   * @return true if applied; false if unsupported, invalid, minimized, fully
   *         maximized, full screen, docked, or rejected by the window system.
   *
   * Preserves horizontal position and width. Disabling restores the vertical
   * position and height saved by the first successful enable. Native resizing
   * away from that geometry ends this state. The state belongs to the native
   * window and is shared by wrappers. This is not full maximization and emits
   * ordinary move/resize events, not WindowMaximizedEvent.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Returns false
   * - Windows: ✅ Supported - Uses the nearest monitor's work area
   * - Linux: ❌ Not supported - Returns false
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not supported - Returns false
   */
  bool SetMaximizedVertically(bool is_maximized_vertically);

  /**
   * @brief Checks if this window is vertically maximized by this library.
   * @return true while the applied geometry remains; false otherwise.
   * @see SetMaximizedVertically() for platform availability.
   */
  bool IsMaximizedVertically() const;

  /**
   * @brief Checks if vertical maximization is available on this platform.
   * @return true on Windows, false elsewhere.
   */
  static bool IsVerticalMaximizeSupported();

  /**
   * @brief Docks the window as a desktop toolbar, reserving screen space.
   * @param side Left or Right; None is invalid (use Undock()).
   * @param width Desired outer width in logical pixels, finite and positive.
   * @return true if registered and positioned; false if unsupported, invalid,
   *         minimized, maximized, full screen, too wide, or rejected by the shell.
   *
   * Uses the nearest monitor and the space left by other desktop toolbars.
   * Repeated calls update the same reservation. Changes to other toolbars or
   * display geometry reposition it. Undock() restores the original bounds;
   * native destruction releases the reservation. All wrappers share the state.
   * Successful changes emit WindowDockedEvent; Undock() emits WindowUndockedEvent.
   * This is a desktop toolbar reservation, not Windows Snap Layouts.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Returns false
   * - Windows: ✅ Supported - Shell application desktop toolbar (appbar)
   * - Linux: ❌ Not supported - Returns false
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not supported - Returns false
   */
  bool Dock(WindowDockSide side, double width);

  /**
   * @brief Removes this window's desktop space reservation and restores its bounds.
   * @return true if undocked or already undocked on a supported platform;
   *         false if unsupported, invalid, or the shell rejects removal.
   * @see Dock() for platform availability.
   */
  bool Undock();

  /**
   * @brief Gets the screen edge this window reserves through Dock().
   * @return The reserved edge, or None when undocked, unsupported or invalid.
   * @see Dock() for platform availability.
   */
  WindowDockSide GetDockSide() const;

  /**
   * @brief Checks if desktop toolbar docking is available on this platform.
   * @return true on Windows with a running shell, false elsewhere.
   */
  static bool IsDockingSupported();


  /**
   * @brief Restores the window from maximized state to its previous size.
   *
   * Returns the window to the size and position it had before being maximized.
   */
  void Unmaximize();

  /**
   * @brief Checks if the window is currently maximized.
   *
   * @return true if the window is maximized, false otherwise
   */
  bool IsMaximized() const;

  /**
   * @brief Minimizes the window, hiding it from the desktop.
   *
   * Reduces the window to an icon in the taskbar or dock. The window
   * remains open but is not visible on the desktop.
   */
  void Minimize();

  /**
   * @brief Restores a minimized window: the opposite of Minimize().
   *
   * The window comes back in the state it was minimized from, maximized
   * included. A window that is not minimized is left as it is; Unmaximize()
   * is the opposite of Maximize().
   */
  void Restore();

  /**
   * @brief Checks if the window is currently minimized.
   *
   * @return true if the window is minimized, false otherwise
   */
  bool IsMinimized() const;

  /**
   * @brief Sets the window's fullscreen state.
   *
   * @param is_full_screen true to enter fullscreen mode, false to exit
   *
   * In fullscreen mode, the window occupies the entire screen with no
   * window decorations (title bar, borders) visible. The change is reported by
   * WindowEnteredFullScreenEvent and WindowExitedFullScreenEvent; on macOS and
   * Linux it completes asynchronously, so IsFullScreen() may still return the old
   * state right after this call.
   *
   * @note Platform availability:
   * - macOS: ✅ Native fullscreen, completed asynchronously.
   * - Windows: ✅ Borderless screen-sized window.
   * - Linux: ⚠️ Window-manager controlled; completion is asynchronous.
   * - Android: ❌ The current backend does not change fullscreen state.
   * - iOS: ⚠️ Sets the root controller's modal presentation style; it does not
   *   present or dismiss the controller.
   * - OpenHarmony: ⚠️ Supported freeform main/child windows use public SDK
   *   immersive maximize and recover, restoring a previous maximized state.
   *   The SDK may reject unsupported children or supported-mode restrictions.
   *   Outside a freeform workspace, content layout/system-bar requests retain
   *   their SDK restrictions. A phone child's SDK fullscreen flag can be true
   *   while its floating frame is unchanged. Calls submit asynchronously;
   *   queries and events report confirmed SDK state, not request submission.
   */
  void SetFullScreen(bool is_full_screen);

  /**
   * @brief Checks if the window is currently in fullscreen mode.
   *
   * @return true if the window is fullscreen, false otherwise
   * @see SetFullScreen() for platform availability and confirmed-state semantics.
   */
  bool IsFullScreen() const;
  // === Size and Bounds Management ===

  // void SetBackgroundColor(Color color);
  // Color GetBackgroundColor() const;

  /**
   * @brief Sets the window's position and size simultaneously.
   *
   * @param bounds Rectangle containing the desired position and size
   *
   * This method sets both the window's position and size in a single operation,
   * which can be more efficient than separate calls to SetPosition() and SetSize().
   */
  void SetBounds(Rectangle bounds);

  /**
   * @brief Animates the window to the supplied outer bounds.
   * @param bounds Outer bounds in logical screen coordinates, with a top-left
   *        origin and finite positive width and height.
   * @return true if the native animation was submitted; false if unsupported,
   *         invalid or full screen. False leaves the window unchanged.
   *
   * Completion is asynchronous. Observe move/resize events or GetBounds() for
   * the result. For an immediate fallback after false, call SetBounds().
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - Uses the NSWindow frame animator
   * - Windows: ❌ Not supported - Returns false
   * - Linux: ❌ Not supported - Returns false
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not supported - Returns false
   */
  bool AnimateBounds(Rectangle bounds);

  /**
   * @brief Checks if native window frame animations are available.
   * @return true on macOS, false elsewhere.
   */
  static bool IsBoundsAnimationSupported();

  /**
   * @brief Gets the window's current position and size.
   *
   * @return Rectangle containing the current position and size of the window
   *
   * The returned rectangle includes the window frame and decorations.
   */
  Rectangle GetBounds() const;

  /**
   * @brief Sets the position and size of the window's content area.
   *
   * @param bounds Rectangle containing the desired position and size of the content area
   *
   * This method sets both the content area's position and size in a single operation,
   * which can be more efficient than separate calls to SetPosition() and SetContentSize().
   * The content area excludes window decorations like title bar and borders.
   */
  void SetContentBounds(Rectangle bounds);

  /**
   * @brief Gets the position and size of the window's content area.
   *
   * @return Rectangle containing the current position and size of the content area
   *
   * The returned rectangle excludes window decorations and represents the drawable
   * content area of the window.
   */
  Rectangle GetContentBounds() const;

  /**
   * @brief Converts a point from content-area coordinates to screen coordinates.
   *
   * @param client_point Point in logical points relative to the top-left corner
   *        of the window's content area (y downward, matching View coordinates).
   * @return Point in virtual-desktop logical screen coordinates (primary display
   *         top-left origin, y downward), or {0, 0} if the native window is
   *         unavailable or destroyed.
   *
   * Accounts for the title bar, window borders, and the current display scale
   * factor. Multi-monitor desktops may produce negative coordinates on displays
   * positioned left of or above the primary display.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Converts from content-area logical points and
   *   flips the AppKit screen y axis.
   * - Windows: ✅ Fully supported - Scales by the window's Per-Monitor V2 DPI
   *   and maps through the unified logical desktop coordinate space.
   * - Linux: ⚠️ Partial - X11 returns desktop logical coordinates including the
   *   content offset; Wayland cannot report global window position, so results
   *   are relative to the window origin.
   * - Android: ⚠️ Partial - Returns client_point when attached (window origin is
   *   {0, 0}), or {0, 0} when unavailable.
   * - iOS: ✅ Fully supported - Offsets by the UIWindow frame origin in logical
   *   points.
   * - OpenHarmony: ✅ Fully supported - Offsets by the attached window's logical
   *   content origin.
   */
  Point ClientToScreen(Point client_point) const;

  /**
   * @brief Converts a point from screen coordinates to content-area coordinates.
   *
   * @param screen_point Point in virtual-desktop logical screen coordinates
   *        (primary display top-left origin, y downward).
   * @return Point in logical points relative to the top-left corner of the
   *         window's content area (y downward), or {0, 0} if the native window
   *         is unavailable or destroyed.
   *
   * Inverse of ClientToScreen().
   *
   * @see ClientToScreen() for platform availability.
   */
  Point ScreenToClient(Point screen_point) const;

  /**
   * @brief Converts a rectangle from content-area coordinates to screen coordinates.
   *
   * @param client_rect Rectangle in logical points relative to the top-left corner
   *        of the window's content area (y downward, matching View coordinates).
   * @return Rectangle in virtual-desktop logical screen coordinates (primary
   *         display top-left origin, y downward) with its origin converted via
   *         ClientToScreen() and its logical width and height preserved exactly
   *         (including fractional and negative coordinates). If the native window
   *         is unavailable or destroyed, the origin falls back to {0, 0} while
   *         preserving client_rect.width and client_rect.height.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Converts origin via ClientToScreen() and
   *   preserves logical width and height.
   * - Windows: ✅ Fully supported - Converts origin via ClientToScreen() through
   *   the unified logical desktop coordinate space and preserves logical width
   *   and height.
   * - Linux: ⚠️ Partial - X11 returns desktop logical coordinates including the
   *   content offset; Wayland cannot report global window position, so results
   *   are relative to the window origin.
   * - Android: ⚠️ Partial - Preserves client_rect when attached (window origin is
   *   {0, 0}), or falls back to origin {0, 0} when unavailable.
   * - iOS: ✅ Fully supported - Offsets origin by the UIWindow frame origin in
   *   logical points and preserves logical width and height.
   * - OpenHarmony: ✅ Fully supported - Offsets origin by the attached window's
   *   logical content origin and preserves logical width and height.
   *
   * @see ClientToScreen(), ScreenRectToClient()
   */
  Rectangle ClientRectToScreen(Rectangle client_rect) const {
    const Point origin = ClientToScreen(Point{client_rect.x, client_rect.y});
    return Rectangle{origin.x, origin.y, client_rect.width, client_rect.height};
  }

  /**
   * @brief Converts a rectangle from screen coordinates to content-area coordinates.
   *
   * @param screen_rect Rectangle in virtual-desktop logical screen coordinates
   *        (primary display top-left origin, y downward).
   * @return Rectangle in logical points relative to the top-left corner of the
   *         window's content area (y downward) with its origin converted via
   *         ScreenToClient() and its logical width and height preserved exactly
   *         (including fractional and negative coordinates). If the native window
   *         is unavailable or destroyed, the origin falls back to {0, 0} while
   *         preserving screen_rect.width and screen_rect.height.
   *
   * Inverse of ClientRectToScreen().
   *
   * @see ClientRectToScreen() for platform availability.
   */
  Rectangle ScreenRectToClient(Rectangle screen_rect) const {
    const Point origin = ScreenToClient(Point{screen_rect.x, screen_rect.y});
    return Rectangle{origin.x, origin.y, screen_rect.width, screen_rect.height};
  }

  /**
   * @brief Gets the non-client frame insets around the window's content area.
   *
   * @return Top, right, bottom, and left distances in logical points from the
   *         outer window bounds (GetBounds()) to the content area
   *         (GetContentBounds()), including the title bar and system borders.
   *         Returns {0, 0, 0, 0} when frameless or when the native window is
   *         unavailable or destroyed.
   *
   * Reflects the current effective frame insets, including when the window is
   * frameless or when content extends under the title bar.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Derived from the NSWindow frame and content
   *   rect (zero when frameless or IsContentUnderTitleBar() is true).
   * - Windows: ✅ Fully supported - Derived from GetWindowRect(), GetClientRect(),
   *   and client origin scaled by the window's Per-Monitor V2 DPI.
   * - Linux: ⚠️ Partial - Reports GTK client-side header bar / decoration insets
   *   or X11 frame extents once mapped; zero before mapping or when undecorated.
   * - Android: ❌ Not applicable - Always returns {0, 0, 0, 0}.
   * - iOS: ❌ Not applicable - Always returns {0, 0, 0, 0}.
   * - OpenHarmony: ✅ Fully supported - Derived from the attached window's
   *   windowRect and drawableRect in logical points.
   */
  EdgeInsets GetFrameInsets() const;

  /**
   * @brief Gets the window's effective backing pixel scale factor.
   *
   * Returns the ratio of physical backing pixels to logical points for this
   * window's current display (for example, `1.0` at 96 DPI / 100%, `1.25` at
   * 125%, `1.5` at 150%, `1.75` at 175%, and `2.0` at 200% / Retina).
   *
   * This value is distinct from accessibility text scaling
   * (SystemTypographySnapshot::text_scale_factor): `GetScaleFactor()` maps
   * logical coordinates to physical backing pixels, whereas text scaling
   * adjusts font sizes in logical points. Subscribe to
   * WindowScaleFactorChangedEvent to observe cross-display or system DPI
   * transitions.
   *
   * When nativeapi quantizes logical coordinates or rectangles to integer
   * backing pixels, coordinates use consistent half-up rounding
   * (`floor(logical * scale + 0.5 + 1e-8)`) across both positive and negative
   * values, and rectangle boundaries snap each edge (`left = snap(x)`,
   * `right = snap(x + width)`) so adjacent rectangles share exact physical
   * boundaries without 1-pixel gaps or overlaps.
   *
   * @return A finite positive scale factor, or `1.0` if the native window is
   *         unavailable or destroyed.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Queries `NSWindow.backingScaleFactor`
   *   (falling back to the window's `NSScreen.backingScaleFactor`).
   * - Windows: ✅ Fully supported - Queries Per-Monitor V2 DPI via
   *   `GetDpiForWindow` / `GetDpiForMonitor` divided by 96.0 (shared by both
   *   classic Win32 and WinUI 3 windows).
   * - Linux: ✅ Fully supported - On GTK 4.12+ queries `gdk_surface_get_scale`
   *   for fractional Wayland/compositor scale factors when realized, falling
   *   back to `gtk_widget_get_scale_factor`; on GTK 3 queries
   *   `gtk_widget_get_scale_factor` / `gdk_window_get_scale_factor`.
   * - Android: ✅ Fully supported - Queries `DisplayMetrics.density` for the
   *   attached activity window.
   * - iOS: ✅ Fully supported - Queries `UIWindow.screen.scale` (falling back
   *   to `UIScreen.mainScreen.scale`).
   * - OpenHarmony: ✅ Fully supported - Queries the attached window's display
   *   density scale factor.
   */
  double GetScaleFactor() const;

  /**
   * @brief Sets the window's size with optional animation.
   *
   * @param size The new size for the window
   * @param animate Whether to animate the size change
   *
   * Changes the window's outer size including frame and decorations.
   * If animate is true, the resize will be smoothly animated on supported platforms.
   */
  void SetSize(Size size, bool animate);

  /**
   * @brief Gets the window's current outer size.
   *
   * @return Size The current size of the window including frame and decorations
   */
  Size GetSize() const;

  /**
   * @brief Sets the size of the window's content area.
   *
   * @param size The desired size of the content area
   *
   * This sets the size of the drawable content area, excluding window
   * decorations like title bar and borders. The actual window size will
   * be larger to accommodate the frame.
   */
  void SetContentSize(Size size);

  /**
   * @brief Gets the size of the window's content area.
   *
   * @return Size The current size of the content area excluding decorations
   */
  Size GetContentSize() const;

  /**
   * @brief Sets the minimum size the window can be resized to.
   *
   * @param size The minimum allowed size
   *
   * Prevents the user from resizing the window smaller than the specified size.
   * This applies to the outer window size including decorations.
   */
  void SetMinimumSize(Size size);

  /**
   * @brief Gets the current minimum size constraint.
   *
   * @return Size The minimum size the window can be resized to
   */
  Size GetMinimumSize() const;

  /**
   * @brief Sets the maximum size the window can be resized to.
   *
   * @param size The maximum allowed size
   *
   * Prevents the user from resizing the window larger than the specified size.
   * This applies to the outer window size including decorations.
   */
  void SetMaximumSize(Size size);

  /**
   * @brief Gets the current maximum size constraint.
   *
   * @return Size The maximum size the window can be resized to
   */
  Size GetMaximumSize() const;

  /**
   * @brief Constrains user-driven resizing to a fixed width/height ratio.
   *
   * @param aspect_ratio Desired width divided by height, e.g. 16.0 / 9.0.
   *        Values of 0 or less remove the constraint.
   *
   * The ratio applies to the content area (the title bar and borders are not
   * counted) while the user drags a window edge. It does not change the current
   * size and is not enforced by SetSize(), SetContentSize() or SetBounds().
   * Minimum and maximum sizes still apply on top of the ratio.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported
   * - Windows: ✅ Fully supported
   * - Linux: ⚠️ Partial - Applied via GDK aspect geometry hints, which the
   *   window manager may honor loosely. GTK also applies them to programmatic
   *   resizes, so SetSize(), SetContentSize() and SetBounds() are adjusted to
   *   the ratio while one is set. With client-side decorations the content
   *   ratio can be off by a pixel after a resize.
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ⚠️ API 21+ uses a nonpersistent content-ratio constraint on
   *   supported main windows, effective during floating-window edge drags.
   *   SDK rejection leaves the last successful constraint unchanged. UI calls
   *   submit without blocking; workers wait for SDK completion. Nonfinite inputs
   *   are ignored. Programmatic resizing remains unconstrained.
   *   Clearing uses resetAspectRatio(), which also clears a saved SDK ratio.
   */
  void SetAspectRatio(double aspect_ratio);

  /**
   * @brief Gets the aspect ratio constraint set by SetAspectRatio().
   *
   * On OpenHarmony this is the last successfully applied nativeapi constraint,
   * shared by aliases of the same live window. The SDK exposes no ratio getter;
   * changes made directly by the ArkTS host are not reflected here.
   *
   * @return Width divided by height, or 0 when no constraint is set.
   */
  double GetAspectRatio() const;
  // === Window Behavior Properties ===

  /**
   * @brief Sets whether the window can be resized by the user.
   *
   * @param is_resizable true to allow resizing, false to disable
   *
   * When disabled, the user cannot resize the window by dragging its edges
   * or corners. Programmatic resizing via SetSize() is still possible.
   */
  void SetResizable(bool is_resizable);

  /**
   * @brief Checks if the window can be resized by the user.
   *
   * @return true if user can resize the window, false otherwise
   */
  bool IsResizable() const;

  /**
   * @brief Sets whether the window can be moved by the user.
   *
   * @param is_movable true to allow moving, false to disable
   *
   * When disabled, the user cannot move the window by dragging its title bar.
   * Programmatic positioning via SetPosition() is still possible.
   *
   * With TitleBarStyle::Hidden the system does not move the window on its
   * own regardless; this setting is kept and applies again once the title
   * bar is shown.
   */
  void SetMovable(bool is_movable);

  /**
   * @brief Checks if the window can be moved by the user.
   *
   * @return true if user can move the window, false otherwise
   */
  bool IsMovable() const;

  /**
   * @brief Sets whether the window can be minimized by the user.
   *
   * @param is_minimizable true to allow minimizing, false to disable
   *
   * Controls the availability of minimize functionality in the window's
   * title bar and system menu. Programmatic minimizing is still possible.
   *
   * @note Platform availability:
   * - macOS: ✅ Native caption policy
   * - Windows: ✅ Native caption policy
   * - Linux: ⚠️ GTK controls and window-manager policy hints
   * - Android: ❌ Setter ignored
   * - iOS: ❌ Setter ignored
   * - OpenHarmony: ⚠️ Public SDK caption buttons on supported decorated windows.
   *   These are caption-only policies; other system gestures are unaffected.
   *   Independent policies survive collective button hiding and title-bar style
   *   changes; programmatic Minimize/Maximize remain available, while Close()
   *   retains its documented child-only restriction. SDK refusal preserves the
   *   last applied policies. Desktop main windows start with enabled policies;
   *   other window profiles return false until a button request succeeds. Native
   *   destruction returns false. There is no individual SDK getter; external
   *   button edits do not rewrite these independent policies.
   */
  void SetMinimizable(bool is_minimizable);

  /**
   * @brief Checks if the window can be minimized by the user.
   *
   * @return true if user can minimize the window, false otherwise
   * @see SetMinimizable() for platform availability and policy semantics.
   */
  bool IsMinimizable() const;

  /**
   * @brief Sets whether the window can be maximized by the user.
   *
   * @param is_maximizable true to allow maximizing, false to disable
   *
   * Controls the availability of maximize functionality in the window's
   * title bar and system menu. Programmatic maximizing is still possible.
   *
   * @note Platform availability:
   * - macOS: ✅ Independent zoom policy; does not change resizability or fullscreen.
   *   Native zoom actions obey it; explicit Maximize()/Unmaximize() remain available.
   * - Windows: ✅ Native caption policy
   * - Linux: ⚠️ GTK controls and window-manager policy hints
   * - Android: ❌ Setter ignored
   * - iOS: ❌ Setter ignored
   * - OpenHarmony: ⚠️ Public SDK caption buttons on supported decorated windows.
   *   These are caption-only policies; native title-bar double-click
   *   still maximizes even when the maximize button is hidden.
   *   Independent policies survive collective button hiding and title-bar style
   *   changes; programmatic Minimize/Maximize remain available, while Close()
   *   retains its documented child-only restriction. SDK refusal preserves the
   *   last applied policies. Desktop main windows start with enabled policies;
   *   other window profiles return false until a button request succeeds. Native
   *   destruction returns false. There is no individual SDK getter; external
   *   button edits do not rewrite these independent policies.
   */
  void SetMaximizable(bool is_maximizable);

  /**
   * @brief Checks if the window can be maximized by the user.
   *
   * @return true if user can maximize the window, false otherwise
   * @see SetMaximizable() for platform availability and policy semantics.
   */
  bool IsMaximizable() const;

  /**
   * @brief Sets whether the window can enter fullscreen mode.
   *
   * @param is_full_screenable true to allow fullscreen, false to disable
   *
   * Controls whether the window supports fullscreen mode. On some platforms,
   * this affects the availability of fullscreen controls in the UI.
   *
   * @note Platform availability:
   * - macOS: ❌ The current setter is not implemented.
   * - Windows: ❌ Setter ignored; live native windows can enter borderless fullscreen.
   * - Linux: ❌ The current setter is not implemented.
   * - Android: ❌ Setter ignored.
   * - iOS: ❌ Setter ignored.
   * - OpenHarmony: ⚠️ Changes the public supported-mode mask (Window API 26+,
   *   or the primary WindowStage API 15+ fallback). The SDK couples fullscreen
   *   and nonimmersive maximize, so disabling this mode blocks both. Other mode
   *   bits are preserved. Main windows start from the attached Ability's declared
   *   modes; a floating child can establish its floating baseline. Hosts must
   *   publish known higher-priority StartOptions/direct-SDK overrides through the
   *   OHOS host seam, since there is no public live mask getter. Requests that
   *   would leave an invalid/empty mode set are ignored. UI requests are queued
   *   asynchronously; workers wait for their own SDK completion. SDK refusal
   *   preserves the preceding policy, and destruction cancels pending requests.
   *   This policy does not control phone content-layout/system-bar flags.
   */
  void SetFullScreenable(bool is_full_screenable);

  /**
   * @brief Checks if the window supports fullscreen mode.
   *
   * @return true if fullscreen is supported, false otherwise
   * @see SetFullScreenable() for platform policy semantics. On OpenHarmony the
   *   getter reports a host-published/successfully applied mask or the declared
   *   primary baseline; an unknown child baseline and destroyed windows return
   *   false. Unreported host SDK changes are not reflected.
   */
  bool IsFullScreenable() const;

  /**
   * @brief Sets whether the window can be closed by the user.
   *
   * @param is_closable true to allow closing, false to disable
   *
   * When disabled, the close button in the title bar is hidden or disabled.
   * The window can still be closed programmatically.
   *
   * @note Platform availability:
   * - macOS: ✅ Native caption policy
   * - Windows: ✅ Native caption policy
   * - Linux: ⚠️ GTK controls and window-manager policy hints
   * - Android: ❌ Setter ignored
   * - iOS: ❌ Setter ignored
   * - OpenHarmony: ⚠️ Public SDK caption buttons on supported decorated windows.
   *   These are caption-only policies; other system gestures are unaffected.
   *   Independent policies survive collective button hiding and title-bar style
   *   changes; programmatic Minimize/Maximize remain available, while Close()
   *   retains its documented child-only restriction. SDK refusal preserves the
   *   last applied policies. Desktop main windows start with enabled policies;
   *   other window profiles return false until a button request succeeds. Native
   *   destruction returns false. There is no individual SDK getter; external
   *   button edits do not rewrite these independent policies.
   */
  void SetClosable(bool is_closable);

  /**
   * @brief Checks if the window can be closed by the user.
   *
   * @return true if user can close the window, false otherwise
   * @see SetClosable() for platform availability and policy semantics.
   */
  bool IsClosable() const;

  /**
   * @brief Sets the visibility of window control buttons.
   *
   * @param is_visible true to show window control buttons, false to hide them
   *
   * Controls the visibility of window control buttons (minimize, maximize, close)
   * in the title bar. When hidden, the buttons are not visible but the window
   * can still be controlled programmatically. Independent minimize, maximize
   * and close policies survive hiding/showing the group. Changing the title-bar
   * style resets group visibility to the style's default. A hidden title bar
   * on Windows or Linux cannot display native buttons; restore Normal first.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Hides/shows the traffic light buttons (red, yellow, green)
   * - Windows: ✅ Native caption styles. The close policy disables SC_CLOSE
   *   independently, preserving minimize/maximize buttons.
   * - Linux: ⚠️ GTK standard header controls; X11 server-side decoration hints
   *   depend on the window manager. Application-drawn buttons are unaffected.
   * - Android: ❌ Not applicable - Mobile apps don't have window control buttons
   * - iOS: ❌ Not applicable - Mobile apps don't have window control buttons
   * - OpenHarmony: ⚠️ Uses public SDK title-button visibility on supported decorated
   *   windows (normally a freeform main window). Unsupported phone/child requests
   *   are ignored. The getter reads the live SDK button-area size,
   *   so an externally configured nonempty subset also counts as visible. Layout
   *   updates and full-screen hover behavior are managed by the system.
   */
  void SetWindowControlButtonsVisible(bool is_visible);

  /**
   * @brief Checks if the window control buttons are visible.
   *
   * @return true if window control buttons are visible, false if hidden
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns actual visibility state
   * - Windows: ✅ Reads native caption styles; false with a hidden title bar,
   *   in fullscreen or after native destruction.
   * - Linux: ⚠️ Reads the GTK header control-group flag; for server-side
   *   decorations reads the requested policy. False with a hidden title bar,
   *   in fullscreen or after native destruction.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ⚠️ Reads the live SDK title-button area, including controls
   *   explicitly shown over a hidden title bar. False for unavailable/closed
   *   windows, empty areas or SDK errors.
   *   @see SetWindowControlButtonsVisible() for details.
   */
  bool IsWindowControlButtonsVisible() const;

  /**
   * @brief Sets whether the window stays on top of other windows.
   *
   * @param is_always_on_top true to keep on top, false for normal behavior
   *
   * When enabled, the window will remain visible above other windows
   * even when it doesn't have focus.
   */
  void SetAlwaysOnTop(bool is_always_on_top);

  /**
   * @brief Checks if the window is set to always stay on top.
   *
   * @return true if window stays on top, false otherwise
   */
  bool IsAlwaysOnTop() const;

  /**
   * @brief Sets the stacking level of the window relative to system chrome.
   *
   * Higher levels keep the window above the menu bar, Dock, or taskbar.
   * On macOS, levels at or above WindowLevel::Status also allow SetBounds()
   * to span the full display without being constrained below the menu bar.
   * Setting Floating, Status, or ScreenSaver implies always-on-top; setting
   * Normal clears it.
   *
   * @param level The desired stacking level
   * @return true if the level was applied, false if unsupported or invalid
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps to NSWindow levels (Normal, Floating,
   *   Status, ScreenSaver) and skips AppKit frame clamping at Status and above.
   * - Windows: ✅ Supported - Normal uses HWND_NOTOPMOST; Floating, Status and
   *   ScreenSaver use HWND_TOPMOST (a borderless topmost window covers the taskbar).
   * - Linux: ⚠️ Supported on X11 via _NET_WM_STATE_ABOVE; compositor-dependent on Wayland.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool SetLevel(WindowLevel level);

  /**
   * @brief Gets the current stacking level of the window.
   *
   * @return The current WindowLevel, or WindowLevel::Normal when unavailable.
   * @see SetLevel() for platform availability.
   */
  WindowLevel GetLevel() const;

  /**
   * @brief Sets whether the window stays beneath all other normal windows.
   *
   * @param is_always_on_bottom true to keep the window at the bottom of the
   *        stacking order, false for normal behavior
   *
   * When enabled the window stays behind every other application window,
   * even while it has focus, but remains above the desktop. Use this for
   * desktop widgets or wallpaper-like windows. Enabling this clears any
   * SetAlwaysOnTop() setting and vice versa.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - The window level is lowered below the normal
   *   window level.
   * - Windows: ✅ Fully supported - The window is pinned to the bottom of the
   *   Z order and stays there when activated.
   * - Linux: ✅ Fully supported - Uses the _NET_WM_STATE_BELOW hint; honored by
   *   most window managers.
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ❌ Not applicable - Always ignored
   */
  void SetAlwaysOnBottom(bool is_always_on_bottom);

  /**
   * @brief Checks if the window is set to always stay at the bottom.
   *
   * @return true if the window stays beneath other windows, false otherwise
   */
  bool IsAlwaysOnBottom() const;

  /**
   * @brief Sets the window this window belongs to, making it a child window.
   *
   * A child window always stays above its parent and is hidden while the parent
   * is minimized. Tool palettes, floating toolbars and inspectors are child
   * windows. The relationship does not keep either window alive, and a window
   * has at most one parent.
   *
   * What else follows from the relationship is decided by the platform, see
   * below. For behaviour that must be the same everywhere — a child that
   * follows its parent — listen to the parent's WindowMovedEvent and
   * WindowResizedEvent; closing the children before their parent avoids the
   * difference in what closing the parent does to them.
   *
   * @param parent The new parent window, or nullptr to make this window
   *        independent again
   * @return false if the relationship was not established: parent is this
   *         window or one of its descendants, either native window is gone, or
   *         the platform has no child windows
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - The child also moves with its parent. A hidden
   *   child is attached when it is shown, because AppKit shows a window that is
   *   attached to a visible parent.
   * - Windows: ⚠️ Owned window - Stays above its parent and is hidden with it,
   *   but does not move with it, and is destroyed when its parent is.
   * - Linux: ⚠️ Transient window - Stays above its parent; does not move with
   *   it, and minimizing with the parent is up to the window manager. On Wayland
   *   nothing an application does can make it follow: a client neither places
   *   its toplevels nor learns where they are.
   * - Android: ❌ Not applicable - Always ignored, returns false
   * - iOS: ❌ Not applicable - Always ignored, returns false
   * - OpenHarmony: ⚠️ API 19+ public SDK reparenting for attached application
   *   subwindows and parents in the same UI environment, subject to device/freeform
   *   window support. nullptr, main-window receivers and overlapping requests are
   *   rejected. UI callers receive submission status; workers wait for SDK completion.
   */
  bool SetParentWindow(std::shared_ptr<Window> parent);

  /**
   * @brief Gets the window this window belongs to.
   *
   * Read from the native window, so it also reports a parent the embedding
   * framework has set. On OpenHarmony only attached parents can be returned;
   * API 19+ reads the live SDK relationship, while older SDKs use the creation
   * relationship. SDK query failure returns nullptr.
   *
   * @return The parent window, or nullptr if this window has none
   * @see SetParentWindow() for platform availability.
   */
  std::shared_ptr<Window> GetParentWindow() const;

  /**
   * @brief Sets whether showing or focusing the window activates the application.
   *
   * @param is_non_activating true to make the window non-activating, false for
   *        normal behavior
   *
   * A non-activating window can be shown and clicked without activating its
   * application. On macOS it can also receive keyboard input. The
   * previously active application keeps its activation state, and hiding the
   * window does not bring the application's other windows forward. Use this
   * for floating helper windows (quick-input palettes, pop-up translators,
   * pickers) that should sit above a foreign app while the user keeps working
   * in it.
   *
   * The window level is not changed by this call; combine it with
   * SetAlwaysOnTop() to keep the window above other applications' windows.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - The window becomes a non-activating NSPanel
   *   that can become key but never main.
   * - Windows: ✅ Supported - Uses WS_EX_NOACTIVATE and declines mouse activation;
   *   Show() and Focus() do not take keyboard focus while this flag is set.
   * - Linux: ⚠️ Window-manager dependent - Sets GTK/GDK accept-focus and
   *   focus-on-map hints; Show() and Focus() do not request activation. X11
   *   window managers normally honor these hints; Wayland compositors may ignore them.
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ✅ Show and Focus honor the non-activating policy for attached windows.
   */
  void SetNonActivating(bool is_non_activating);

  /**
   * @brief Checks if the window is non-activating.
   *
   * @return true if the non-activating policy is enabled, false otherwise.
   *         See SetNonActivating() for window-manager restrictions.
   *
   * @see SetNonActivating() for platform availability.
   */
  bool IsNonActivating() const;

  /**
   * @brief Enables or disables automatic light-dismiss detection for this window.
   *
   * @param is_light_dismiss true to monitor for outside clicks and Escape key
   *        presses, false to disable light-dismiss monitoring.
   * @return true if the policy was applied; false if unsupported or the native
   *         window is unavailable or destroyed.
   *
   * When enabled and the window is visible, clicking outside the window (and
   * outside any owned child popup windows descending from it) or pressing the
   * Escape key emits WindowDismissRequestedEvent on this window. The policy
   * does not automatically hide or close the window, allowing the listener to
   * hide, animate out, or tear down a nested popup stack. The policy belongs to
   * the native window and is shared across wrappers.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Installs local event monitors for outside
   *   mouse-down events and Escape key presses while visible; clicks inside
   *   owned child windows do not dismiss their ancestor.
   * - Windows: ✅ Fully supported - Detects Escape key presses, outside clicks,
   *   and deactivation not targeting an owned descendant window.
   * - Linux: ⚠️ Partial - Detects Escape key presses and focus loss / outside
   *   clicks not targeting an owned transient descendant (Wayland compositors
   *   may limit global outside-click visibility to focus loss).
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not supported - Always returns false.
   */
  bool SetLightDismiss(bool is_light_dismiss);

  /**
   * @brief Checks if light-dismiss detection is enabled for this window.
   *
   * @return true if light-dismiss is enabled on the native window, false
   *         otherwise.
   * @see SetLightDismiss() for platform availability.
   */
  bool IsLightDismiss() const;

  /**
   * @brief Turns this window into an owned popup of `parent`.
   *
   * Applies the PopupWindowOptions preset through the corresponding setters:
   * parent, frameless, non-activating, hidden from the taskbar, light dismiss,
   * shadow and stacking level. When the parent later closes, the popup is
   * closed as well, so a popup never outlives its owner; the cascade runs
   * after the parent's WindowClosedEvent and requests Close() on the popup,
   * which still honours its own close listeners.
   *
   * Call it before Show(). Calling it again replaces the preset and the
   * owner; pass `parent` as nullptr to make the window a plain window again
   * (the options are still applied, the cascade is removed).
   *
   * @param parent The owning window, or nullptr to detach.
   * @param options The preset to apply.
   * @return false if a non-null parent could not be established (see
   *         SetParentWindow()); the other settings are then still applied.
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Child window of the parent; closes with it.
   * - Windows: ✅ Fully supported - Owned window; closes with its owner.
   * - Linux: ⚠️ Transient window - Owned by the window manager's transient
   *   hint; closes with its parent through the WindowClosedEvent cascade.
   * - Android: ❌ Not applicable - The setters are ignored and SetParentWindow()
   *   returns false; no cascade.
   * - iOS: ❌ Not applicable - The setters are ignored and SetParentWindow()
   *   returns false; no cascade.
   * - OpenHarmony: ⚠️ Only attached application subwindows - See
   *   SetParentWindow(); the cascade applies when a parent was established.
   */
  bool SetPopupWindow(std::shared_ptr<Window> parent, const PopupWindowOptions& options);

  /** @brief Checks if this window was configured as an owned popup with SetPopupWindow(). */
  bool IsPopupWindow() const;

  /** @brief Returns the preset last applied by SetPopupWindow(); default-constructed if none. */
  PopupWindowOptions GetPopupWindowOptions() const;

  // === Position and Title ===

  /**
   * @brief Sets the window's position on the screen.
   *
   * @param point The new position for the window's top-left corner
   *
   * Coordinates are relative to the screen's origin (typically top-left).
   */
  void SetPosition(Point point);

  /**
   * @brief Gets the window's current position on the screen.
   *
   * @return Point The position of the window's top-left corner
   */
  Point GetPosition() const;

  /**
   * @brief Checks whether top-level windows can be positioned at arbitrary global
   * screen coordinates via SetPosition() / SetBounds().
   *
   * On Linux Wayland sessions, the display protocol does not allow regular
   * top-level windows to choose their own global screen coordinates; callers can
   * check this capability to fall back to anchored or in-window UI without
   * importing platform-specific toolkit headers.
   *
   * @return true if programmatic global top-level window positioning is supported
   *         in the current display session; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns true
   * - Windows: ✅ Fully supported - Returns true
   * - Linux: ⚠️ Session-dependent - Returns true on X11/XWayland, false on native Wayland
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not applicable - Returns false
   */
  static bool IsPositioningSupported();

  /**
   * @brief Centers the window on the screen.
   *
   * Moves the window to the center of the primary display. The window
   * will be positioned so that its center point aligns with the center
   * of the screen.
   */
  void Center();

  /**
   * @brief Centers the window within the work area of the active display.
   *
   * Resolves the display containing the current mouse cursor via
   * DisplayManager::GetDisplayAtCursor() (falling back to the primary display)
   * and positions this window centered inside that display's work area.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported
   * - Windows: ✅ Fully supported
   * - Linux: ✅ Fully supported
   * - Android: ❌ Not applicable - No-op
   * - iOS: ❌ Not applicable - No-op
   * - OpenHarmony: ✅ Supported on desktop displays
   */
  void CenterOnActiveDisplay();

  /**
   * @brief Sets the text displayed in the window's title bar.
   *
   * @param title The new title text for the window
   */
  void SetTitle(std::string title);

  /**
   * @brief Gets the current title text of the window.
   *
   * @return std::string The current title displayed in the title bar
   */
  std::string GetTitle() const;

  /** Customize caption and caption-button colors. Windows WinUI3 backend only.
   * Operates on the existing window; does not replace the host's content.
   * Returns false when unsupported or the native window has been destroyed.
   */
  bool SetTitleBarColors(const Color& background, const Color& foreground);

  /** Resets custom caption and caption-button colors to the system defaults.
   * Windows WinUI3 backend only.
   * Returns false when unsupported or the native window has been destroyed.
   */
  bool ResetTitleBarColors();

  /**
   * @brief Removes the native title bar and frame around the content.
   *
   * Enabling this mode also selects Hidden title-bar style and hides native
   * caption buttons. Unlike Hidden alone, it gives the entire frame area to
   * the content. Shadows and independent button policies are preserved.
   * Disabling restores Normal title-bar style. Explicitly setting either
   * title-bar style exits frameless mode; shapes remain independent.
   *
   * @param is_frameless true for a frameless window, false for a normal frame
   * @return true when accepted (including an unchanged policy); false for an
   *         unsupported backend, invalid native window or native refusal.
   * @note Platform availability:
   * - macOS: ✅ Hides the native title-bar container with full-size content.
   * - Windows: ✅ Full client frame with resize hit testing and core shadows.
   * - Linux: ⚠️ Removes GTK decorations; server-side hints depend on the WM.
   * - Android: ❌ No-op.
   * - iOS: ❌ No-op.
   * - OpenHarmony: ❌ No distinct frameless policy; no-op.
   */
  bool SetFrameless(bool is_frameless);

  /**
   * @brief Gets the explicit frameless policy set through SetFrameless().
   *
   * This does not infer the policy from host-side decoration or shape changes.
   * @return true when frameless mode is requested, false otherwise
   * @see SetFrameless() for platform availability and reset semantics.
   */
  bool IsFrameless() const;

  /**
   * @brief Sets the style of the window's title bar.
   *
   * TitleBarStyle::Hidden leaves the window without a title bar and without
   * window control buttons; the application draws its own chrome and moves the
   * window with StartDragging(). It also resets the button visibility to what
   * the style implies, so a SetWindowControlButtonsVisible() that is meant to
   * override that goes after this call.
   *
   * @param style The desired title bar style
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported
   * - Windows: ✅ Fully supported
   * - Linux: ✅ Fully supported - Hides the window's header bar
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ⚠️ Changes native decorations where the device and window type support them.
   */
  void SetTitleBarStyle(TitleBarStyle style);

  /**
   * @brief Gets the current title bar style of the window.
   *
   * @return TitleBarStyle The current title bar style
   *
   * @see SetTitleBarStyle() for platform availability.
   */
  TitleBarStyle GetTitleBarStyle() const;

  /**
   * @brief Sets the preferred style of the compositor's window corners.
   * @param preference The desired corner style; Default restores system policy.
   * @return true if the native compositor accepted the preference; false if
   *         unsupported, invalid, or the native window no longer exists. A
   *         failed call leaves the previous preference unchanged.
   *
   * This leaves the title bar, border, shadow and content geometry in place.
   * It is a preference, not a guarantee of a particular radius: Windows does
   * not round maximized or snapped windows, and may ignore rounding for a
   * custom region, per-pixel transparency or a frame it does not draw.
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - Configures the window content view's layer corner radius
   *   with continuous corner curve (`kCACornerCurveContinuous`) and masks-to-bounds
   *   (Default resets to system corners, DoNotRound sets 0, RoundSmall sets 6 pt,
   *   Round sets 10 pt) and invalidates the window shadow.
   * - Windows: ✅ Supported on Windows 11 build 22000 and later - DWM corner preference
   * - Linux: ❌ Not supported - Always returns false
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ⚠️ Child windows use public SDK corner radii: square 0,
   *   RoundSmall 4 vp and Round 8 vp. Default restores the radius read before
   *   this library's first request; it does not re-enter changing system policy.
   *   Main windows and invalid/dead wrappers return false. UI calls report
   *   submission; workers wait for SDK success. The shared preference record
   *   changes only on successful completion. An overlapping request returns false.
   */
  bool SetCornerPreference(WindowCornerPreference preference);

  /**
   * @brief Gets the last corner preference successfully applied by this library.
   * @return The shared native window's preference, or Default when unset,
   *         unsupported or the native window no longer exists.
   *
   * This reads the library's successful preference record on the native window,
   * not a live radius or changes made directly through another native API.
   * @see SetCornerPreference() for platform availability.
   */
  WindowCornerPreference GetCornerPreference() const;

  /**
   * @brief Checks if this platform supports window corner preferences.
   * @return true on macOS, supported Windows versions, or an initialized
   *         OpenHarmony Window.SessionManager host; false elsewhere.
   * @see SetCornerPreference() for platform availability.
   */
  static bool IsCornerPreferenceSupported();

  /**
   * @brief Sets an explicit corner radius for the window in logical points.
   *
   * Pass `0.0` to remove explicit corner rounding. Negative or non-finite
   * values are rejected and return `false`.
   *
   * @param radius Corner radius in logical points (>= 0.0).
   * @return true if the corner radius was applied; false if unsupported, the
   *         native window no longer exists, or @p radius is negative or
   *         non-finite.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Applies layer corner radius with continuous
   *   corner curve and masks-to-bounds on the window's content view and
   *   invalidates the window shadow.
   * - Windows: ❌ Not supported - Always returns false; use SetCornerPreference().
   * - Linux: ❌ Not supported - Always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not supported - Always returns false; use SetCornerPreference().
   */
  bool SetCornerRadius(double radius);

  /**
   * @brief Gets the explicit corner radius applied to this window in logical points.
   *
   * @return Corner radius in logical points, or 0.0 when unset or unsupported.
   * @see SetCornerRadius() for platform availability.
   */
  double GetCornerRadius() const;

  /**
   * @brief Checks whether this window currently has an attached modal sheet.
   *
   * Useful for floating or non-activating panels to avoid auto-hiding on blur
   * while a file dialog or modal sheet is attached to the window.
   *
   * @return true if an attached sheet is currently open on this window;
   *         false otherwise or on unsupported platforms.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads `NSWindow.attachedSheet != nil`.
   * - Windows: ❌ Not applicable - Always returns false.
   * - Linux: ❌ Not applicable - Always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool HasAttachedSheet() const;

  /**
   * @brief Sets the accessibility title exposed for this window to assistive
   *        technologies and UI automation tools.
   *
   * @param title The accessibility title string (UTF-8).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Calls `NSWindow.setAccessibilityTitle:`.
   * - Windows: ⚠️ Stored only - Recorded for GetAccessibilityTitle(); Win32
   *   windows expose their window title to UI Automation.
   * - Linux: ✅ Supported - Updates GTK 4 `GTK_ACCESSIBLE_PROPERTY_LABEL` or
   *   GTK 3 `atk_object_set_name`.
   * - Android: ❌ Not applicable - Always ignored.
   * - iOS: ❌ Not applicable - Always ignored.
   * - OpenHarmony: ❌ Not applicable - Always ignored.
   */
  void SetAccessibilityTitle(const std::string& title);

  /**
   * @brief Gets the accessibility title of this window.
   *
   * @return The accessibility title, or an empty string when unset or unsupported.
   * @see SetAccessibilityTitle() for platform availability.
   */
  std::string GetAccessibilityTitle() const;

  /**
   * @brief Sets the accessibility identifier of the window's standard close button.
   *
   * @param identifier The accessibility identifier string (UTF-8).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Sets `accessibilityIdentifier` on
   *   `[NSWindow standardWindowButton:NSWindowCloseButton]`.
   * - Windows: ❌ Not applicable - Always ignored.
   * - Linux: ❌ Not applicable - Always ignored.
   * - Android: ❌ Not applicable - Always ignored.
   * - iOS: ❌ Not applicable - Always ignored.
   * - OpenHarmony: ❌ Not applicable - Always ignored.
   */
  void SetCloseButtonAccessibilityIdentifier(const std::string& identifier);

  /**
   * @brief Gets the accessibility identifier of the window's standard close button.
   *
   * @return The close button accessibility identifier, or an empty string when
   *         unset or unsupported.
   * @see SetCloseButtonAccessibilityIdentifier() for platform availability.
   */
  std::string GetCloseButtonAccessibilityIdentifier() const;

  /**
   * @brief Lets the content area take in the title bar, which becomes a
   *        transparent overlay above it.
   *
   * The title bar keeps its window control buttons and its height, but stops
   * drawing a background of its own, and the content reaches the top edge of
   * the window behind it. Use it for a window whose background - a colour or a
   * visual effect - should run unbroken to the top edge while the system
   * buttons stay. An application that wants no buttons and no title bar at all
   * wants TitleBarStyle::Hidden instead.
   *
   * The window's frame (position and outer size) is kept; the content area
   * grows or shrinks by the title bar instead. With TitleBarStyle::Hidden the
   * flag is recorded but changes nothing, the content already covering the
   * window.
   *
   * @param is_content_under_title_bar true to take the title bar into the
   *        content area, false to give it back
   * @return true if the window is now in that state, false where the platform
   *         cannot do it; the window is then left as it was
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSWindowStyleMaskFullSizeContentView with a
   *   transparent title bar; the traffic lights stay over the content.
   * - Windows: ❌ Not supported - Always returns false. The client area can be
   *   given the caption band, but the caption buttons DWM draws there stop
   *   hit-testing (they answer HTCLIENT), so they would have to be drawn and
   *   hit-tested by hand. Use TitleBarStyle::Hidden and draw the chrome.
   * - Linux: ❌ Not supported - Always returns false. A GTK header bar is a
   *   sibling above the content, not an overlay over it.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ⚠️ Uses public immersive content layout, including phone
   *   system-bar insets. UI calls report asynchronous submission; workers wait
   *   for SDK completion and confirm the actual layout flag. SDK no-op success
   *   is false on a worker when the live flag does not match the request. A pending
   *   layout request, invalid/destroyed window or SDK invocation failure returns
   *   false. Observe
   *   IsContentUnderTitleBar() for the actual layout; this does not change the
   *   native window mode or frame. On the tested API 26 computer, floating-main
   *   requests leave the live layout flag unchanged; child flags can change
   *   while the decorated content inset remains. This is not a transparent native-caption overlay.
   *   Native destruction cancels pending requests, and late completions do not
   *   publish fullscreen events.
   */
  bool SetContentUnderTitleBar(bool is_content_under_title_bar);

  /**
   * @brief Tells whether the content area has taken in the title bar.
   *
   * @return true if the title bar is an overlay above the content; false where
   *         there are no such title bars
   *
   * @see SetContentUnderTitleBar() for platform availability.
   */
  bool IsContentUnderTitleBar() const;

  /**
   * @brief Tells whether SetContentUnderTitleBar() can do anything here.
   *
   * @return true if this platform has a title bar the content can take in
   *
   * @see SetContentUnderTitleBar() for platform availability.
   */
  static bool IsContentUnderTitleBarSupported();

  /**
   * @brief Sets the native window's screen capture protection policy.
   * @param is_content_protected true to request protection, false to remove it
   * @return true if the native policy was applied; false when unsupported, the
   *         window is invalid, or the operating system rejects the request.
   *
   * This is a capture API policy, not a security boundary. Capture software may
   * ignore it. IsContentProtected() reads the policy, not whether a particular
   * screen recorder honours it. Other wrappers of this window share the policy.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Sets NSWindowSharingNone, or NSWindowSharingReadOnly when disabled.
   *   Recent ScreenCaptureKit capture ignores this legacy sharing policy.
   * - Windows: ✅ Uses WDA_EXCLUDEFROMCAPTURE on Windows 10 version 2004 and later;
   *   older systems use WDA_MONITOR (blank content). Requires DWM composition
   *   and a top-level window belonging to this process.
   * - Linux: ❌ Not supported - Always returns false
   * - Android: ❌ Not supported - Always returns false
   * - iOS: ❌ Not supported - Always returns false
   * - OpenHarmony: ⚠️ Native privacy mode requires ohos.permission.PRIVACY_WINDOW; false on denial.
   */
  bool SetContentProtection(bool is_content_protected);

  /**
   * @brief Checks if the native window's capture protection policy is enabled.
   * @return true if enabled; false when unset, unsupported, or unavailable.
   * @see SetContentProtection() for platform availability and capture limitations.
   */
  bool IsContentProtected() const;

  /**
   * @brief Checks if this platform exposes a native capture protection policy.
   * @return true on macOS, or Windows with DWM composition enabled; false elsewhere.
   *         A supported platform may still reject a particular window.
   * @see SetContentProtection() for capture limitations.
   */
  static bool IsContentProtectionSupported();

  // === Appearance and Advanced Behavior ===

  /**
   * @brief Sets whether the window displays a shadow.
   *
   * @param has_shadow true to show shadow, false to hide it
   *
   * Controls the drop shadow effect around the window. On some platforms,
   * this may affect window compositing and visual effects.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Drops the shadow of any window
   * - Windows: ⚠️ Hidden-title-bar windows keep the desktop compositor's shadow, or use a
   *   core-managed click-through shadow once a custom shadow or a shape is applied.
   *   Without a shadow a hidden-title-bar window has no frame; its content stays in
   *   place. System-decorated windows retain the desktop compositor's restrictions.
   * - Linux: ⚠️ Hidden-title-bar GtkWindows use a core-rendered shadow with an
   *   internal non-interactive margin; content coordinates and sizes exclude it.
   *   SetInputShape() supplies its contour, or nullptr restores a rectangle.
   *   Native X11 visual regions still clip the shadow; use independent input
   *   shaping and transparent renderer clipping for a soft exterior shadow.
   *   Decorated GTK windows use their theme shadow; server-side X11 decorations
   *   remain controlled by the window manager.
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ⚠️ Child windows use public setWindowShadowRadius: zero
   *   disables, 18 logical pixels enables. Main windows use the permission-gated
   *   setWindowShadowEnabled SDK, requiring the normal system_grant permission
   *   ohos.permission.SET_WINDOW_TRANSPARENT on PCs/tablets; rejection preserves
   *   the last applied record.
   *   HasShadow reports this library's last successful request (false until
   *   configured); the SDK has no public getter for existing shadow state.
   *   Native color/offset/blur defaults remain system-controlled.
   */
  void SetHasShadow(bool has_shadow);

  /**
   * @brief Checks if the window currently displays a shadow.
   *
   * @return true if shadow is enabled, false otherwise
   *
   * @see SetHasShadow() for platform availability.
   */
  bool HasShadow() const;

  /**
   * @brief Applies a copied custom shadow, or restores the default with nullptr.
   * @return False if the window or its decoration mode does not support custom shadows.
   *
   * SetHasShadow() remains the visibility switch and preserves this configuration.
   * Custom shadows are rendered by core and do not receive pointer input.
   * Content dimensions and shape coordinates exclude the shadow's internal margin.
   *
   * @note Platform availability:
   * - macOS: ✅ Hidden-title-bar windows; core draws a non-interactive child window
   * - Windows: ✅ Hidden-title-bar windows; core draws a layered helper window
   * - Linux: ✅ Hidden-title-bar GtkWindows; core draws in the same surface
   * - Android: ❌ Unsupported, returns false
   * - iOS: ❌ Unsupported, returns false
   * - OpenHarmony: ⚠️ Attached hidden-title-bar windows with the optional
   *   NativeWindowShadowHost Stage companion and a registered transparent surface
   *   page. Core rasterizes the clipped contour on a worker; a private public-SDK
   *   helper is non-focusable and passes all pointer input through. UI calls
   *   report submission; workers wait for SDK completion. Overlapping configuration
   *   changes return false; visibility changes are serialized. Main-window native
   *   shadow suppression also needs SET_WINDOW_TRANSPARENT on supported devices.
   */
  bool SetCustomShadow(std::shared_ptr<WindowShadow> shadow);

  /** @brief Returns an independent copy of the custom shadow, or nullptr for default. */
  std::shared_ptr<WindowShadow> GetCustomShadow() const;

  /**
   * @brief Sets the window's opacity (transparency level).
   *
   * @param opacity Opacity value between 0.0 (fully transparent) and 1.0 (fully opaque)
   *
   * Controls the transparency of the entire window including its content.
   * Values outside the 0.0-1.0 range will be clamped to valid values.
   */
  void SetOpacity(float opacity);

  /**
   * @brief Gets the window's current opacity level.
   *
   * @return float Current opacity value between 0.0 and 1.0
   */
  float GetOpacity() const;

  /**
   * @brief Replaces the window's background with a translucent material.
   *
   * While an effect is active it stands in for the background color: the color
   * set with SetBackgroundColor() is kept but not shown, and comes back with
   * VisualEffect::None. The material only shows where the window's content
   * leaves the background unpainted. A Flutter view is made to do so for as
   * long as the effect is active; what Flutter itself paints on top (an opaque
   * Scaffold, for one) is the application's to make transparent.
   *
   * @param effect The material to use, or VisualEffect::None to remove it
   * @return true if the effect is now in force, false if the platform or this
   *         version of it does not have it; the previous effect then stays
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - An NSVisualEffectView behind the content view,
   *   blending with what is behind the window. It stays active while the window
   *   is in the background.
   * - Windows: ⚠️ Depends on the version - Blur needs Windows 10, Acrylic
   *   Windows 10 1803, Mica and MicaAlt Windows 11 22H2. Windows 11 22H2 draws
   *   every effect as a system backdrop, which covers the title bar as well;
   *   before that they are blur-behind kinds, which reach the client area only and
   *   make the window lag while it is dragged. A system backdrop falls back to a
   *   solid color while the window is inactive; that is the system's doing.
   * - Linux: ❌ Not supported - Always returns false. Blur behind a window is up
   *   to the compositor there, and GNOME has none.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool SetVisualEffect(VisualEffect effect);

  /**
   * @brief Gets the visual effect that is in force on the window.
   *
   * This is the last effect SetVisualEffect() returned true for. It belongs to
   * the native window, not to this object.
   *
   * @return VisualEffect The active effect; VisualEffect::None where there are
   *         no visual effects
   *
   * @see SetVisualEffect() for platform availability.
   */
  VisualEffect GetVisualEffect() const;

  /**
   * @brief Tells whether SetVisualEffect() can apply an effect here.
   *
   * @param effect The effect to ask about
   * @return true if this platform, in the version that is running, has the
   *         effect. VisualEffect::None is supported everywhere.
   *
   * @see SetVisualEffect() for platform availability.
   */
  static bool IsVisualEffectSupported(VisualEffect effect);

  /**
   * @brief Sets or clears a per-window light or dark appearance override.
   *
   * Overrides take precedence in the following order:
   * 1. Per-window override (Window::SetBrightness() set to Light or Dark)
   * 2. Application-level override (Application::SetBrightness() set to Light or Dark)
   * 3. Operating system appearance (when both window and application are Brightness::System)
   *
   * Passing Brightness::System clears any per-window override so the window
   * resumes following the application-level override or the operating system
   * appearance, including subsequent system theme changes.
   *
   * @param brightness Brightness::Light or Brightness::Dark to force that
   *                   appearance on this window, or Brightness::System to clear
   *                   the per-window override.
   * @return true if the appearance override was applied or cleared; false if
   *         per-window brightness is unsupported, the window is invalid or
   *         closed, or the window is an OS status-bar host window
   *         (IsStatusBarWindow() == true).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Sets NSWindow.appearance (Aqua, DarkAqua, or nil to inherit); rejects NSStatusBarWindow hosts
   * - Windows: ✅ Fully supported - Applies DWMWA_USE_IMMERSIVE_DARK_MODE per HWND and preserves overrides across Application::SetBrightness() and system theme changes
   * - Linux: ⚠️ Partial - Records per-window override and toggles nativeapi-brightness-dark / nativeapi-brightness-light CSS classes on the GTK window; compositor chrome may still follow desktop theme
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool SetBrightness(Brightness brightness);

  /**
   * @brief Gets this window's per-window light or dark appearance override.
   * @return Brightness::Light or Brightness::Dark when a per-window override is
   *         active, or Brightness::System when inheriting from the application
   *         and system appearance (or when the window is invalid/closed).
   * @see SetBrightness() for platform availability.
   */
  Brightness GetBrightness() const;

  /**
   * @brief Checks whether per-window light/dark appearance overrides are
   * supported on this platform.
   * @return true if SetBrightness() is supported on the current platform; false
   *         otherwise.
   * @see SetBrightness() for platform availability.
   */
  static bool IsBrightnessSupported();

  /**
   * @brief Checks if this window is an OS-managed status-bar host window.
   *
   * On macOS, menu-bar status items (tray icons) are backed by internal
   * NSStatusBarWindow instances that appear in WindowManager::GetAll(). Callers
   * batch-applying window themes or policies can check this predicate to skip
   * status-bar hosts so menu-bar icons keep following the system appearance.
   *
   * @return true if this window backs an OS status-bar item; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns true for AppKit NSStatusBarWindow instances
   * - Windows: ❌ Not applicable - Tray icons do not appear as top-level windows; always returns false
   * - Linux: ❌ Not applicable - Status items do not appear as top-level windows; always returns false
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool IsStatusBarWindow() const;

  /**
   * @brief Sets a polygonal visible region, or restores the rectangle with nullptr.
   * @param shape Polygon in content-local logical pixels; at least three vertices.
   * @return False if unsupported, invalid, or the native operation fails.
   *
   * Hide the title bar before applying a shape. Points are copied when applied;
   * editing the builder does not change the window. Reapply after resizing or a
   * display scale change. A shape does not change the window's rectangular bounds.
   * The caller supplies its own drag and close controls. Clear before restoring
   * decorations. On macOS use a transparent background and no visual effect;
   * transparent pixels participate in AppKit's normal alpha-based hit testing.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Content-layer mask; requires a transparent background and hidden title bar
   * - Windows: ✅ Native window region clips rendering and mouse input; the window drops
   *   its frame, keeping its content in place
   * - Linux: ⚠️ GDK visual and input regions, only on backends supporting both (X11)
   * - Android: ❌ Unsupported, returns false
   * - iOS: ❌ Unsupported, returns false
   * - OpenHarmony: ⚠️ API 24+ child-window compositor mask with hidden decorations.
   *   Maximum 16 Mi physical pixels with the API 26 alpha-mask method, or 1 Mi with
   *   the API 24/25 nested-array method; each dimension is at most 16384 pixels.
   *   Main windows are rejected. UI calls report submission; worker calls wait for
   *   SDK completion. IsShaped() records the last successful library request;
   *   external SDK mask changes are not tracked. A failed request keeps that state.
   *   Clearing a window with no SDK mask may fail. Wait for the new rectangle
   *   after resizing before reapplying; a resize promise alone may precede it.
   */
  bool SetShape(std::shared_ptr<WindowShape> shape);

  /** @brief Checks if a window shape is active. @see SetShape() for availability. */
  bool IsShaped() const;

  /** @brief Checks if the current platform/backend supports SetShape(). */
  static bool IsShapeSupported();

  /**
   * @brief Sets a polygonal pointer/touch input region without clipping drawing.
   * @param shape Polygon in content-local logical pixels, with at least three
   *        vertices; nullptr restores the default input region.
   * @return False if unsupported, invalid, or the native window is unavailable.
   *
   * Hide the title bar first. Points are copied; reapply after resizing or display
   * scale changes. Outside the region, pointer/touch events go to windows beneath.
   * Keyboard focus is unchanged. The renderer must paint outside the polygon
   * transparent when using this to implement a shaped window on Wayland.
   * On Linux, SetShape() also replaces this input region; clearing either API
   * restores default input handling. SetInputShape() never clips content drawing;
   * when the core-managed shadow is enabled, it also updates the shadow contour.
   * The internal shadow margin remains non-interactive even after clearing.
   *
   * @note Platform availability:
   * - macOS: ❌ Unsupported, returns false; use SetShape() for a content mask
   * - Windows: ❌ Unsupported, returns false; use SetShape() for a native region
   * - Linux: ✅ GDK input regions, including X11 and Wayland
   * - Android: ❌ Unsupported, returns false
   * - iOS: ❌ Unsupported, returns false
   * - OpenHarmony: ❌ Unsupported for ordinary applications without restricted
   *   SET_WINDOW_TOUCH_AREAS permission (system_basic, PCs/API 26+). The SDK
   *   accepts at most ten rectangles, not a general independent polygon mask.
   */
  bool SetInputShape(std::shared_ptr<WindowShape> shape);

  /**
   * @brief Checks if an explicit input polygon was applied through this API or SetShape().
   * @return False if no polygon is active, unsupported, or the window is unavailable.
   * @see SetInputShape() for platform availability.
   */
  bool IsInputShaped() const;

  /** @brief Checks if the current platform/backend supports SetInputShape(). */
  static bool IsInputShapeSupported();

  /**
   * @brief Sets the background color of the window.
   *
   * Sets a solid color for the window background. This color will be visible
   * if the window content does not fully cover the window area. While a visual
   * effect is active the color is kept but not shown, see SetVisualEffect().
   *
   * @param color The background color to apply
   *
   * @note Platform behavior may vary:
   * - Windows: Sets the window background brush color. A color with alpha is
   *   drawn by the desktop compositor instead, behind whatever the window and
   *   its children leave transparent, which makes the window see-through (a
   *   Flutter view clears to transparent, so it needs nothing else).
   * - macOS: Sets the window backgroundColor property. A color with alpha also
   *   makes the window non-opaque, so that it really is see-through, and is
   *   handed to a content view controller that paints a backing of its own
   *   (a Flutter view is opaque black otherwise).
   * - Linux: Sets the window background color via GTK CSS, and hands the color
   *   to a Flutter view in the window, which paints an opaque black backing of
   *   its own otherwise. A color with alpha is see-through where the desktop
   *   composites windows (always on Wayland).
   */
  void SetBackgroundColor(const Color& color);

  /**
   * @brief Gets the current background color of the window.
   *
   * @return Color The current background color
   */
  Color GetBackgroundColor() const;

  /**
   * @brief Sets whether the window appears on all virtual desktops/workspaces.
   *
   * @param is_visible_on_all_workspaces true to appear on all workspaces, false for current only
   *
   * When enabled, the window will be visible regardless of which virtual
   * desktop or workspace the user switches to. Platform support may vary.
   */
  void SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces);

  /**
   * @brief Checks if the window appears on all workspaces.
   *
   * @return true if visible on all workspaces, false if only on current workspace
   */
  bool IsVisibleOnAllWorkspaces() const;

  /**
   * @brief Sets whether this window may join another window's full-screen space.
   * @param is_visible_on_full_screen true to allow joining, false to disable.
   * @return true if applied; false if unsupported or the window is invalid.
   *
   * Independent of SetVisibleOnAllWorkspaces() and this window's own full-screen
   * state. Both setters preserve unrelated native collection-behavior flags.
   * On macOS, conflicting flags in the same collection-behavior group are
   * displaced while enabled and restored when disabled by any wrapper.
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - NSWindowCollectionBehaviorFullScreenAuxiliary
   * - Windows: ❌ Not supported - Returns false
   * - Linux: ❌ Not supported - Returns false
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not supported - Returns false
   */
  bool SetVisibleOnFullScreen(bool is_visible_on_full_screen);

  /**
   * @brief Checks if this window may join full-screen spaces.
   * @return true if enabled; false if unset, unsupported or invalid.
   * @see SetVisibleOnFullScreen() for platform availability.
   */
  bool IsVisibleOnFullScreen() const;

  /**
   * @brief Checks if joining full-screen spaces is available.
   * @return true on macOS, false elsewhere.
   */
  static bool IsVisibleOnFullScreenSupported();

  /**
   * @brief Grabs the keyboard exclusively for this window until released or hidden.
   * @return true if acquired or already held by this window; false if unsupported,
   *         not viewable, invalid, or another client/window holds a grab.
   *
   * Grabs only the keyboard, leaving pointer input unchanged. The native window
   * owns the grab; wrappers share it. Hiding or destroying the native surface
   * releases it. UngrabKeyboard() never releases another window's grab.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Returns false
   * - Windows: ❌ Not supported - Returns false
   * - Linux: ⚠️ X11 only - Uses the GDK seat keyboard grab; Wayland returns false
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ❌ Not supported - Returns false
   */
  bool GrabKeyboard();

  /**
   * @brief Releases the keyboard grab belonging to this native window.
   * @return true if released or already released on a supported platform;
   *         false if unsupported or invalid.
   * @see GrabKeyboard() for platform availability.
   */
  bool UngrabKeyboard();

  /**
   * @brief Checks if this native window still holds its keyboard grab.
   * @return true if held; false if released, hidden, destroyed or unsupported.
   * @see GrabKeyboard() for platform availability.
   */
  bool IsKeyboardGrabbed() const;

  /**
   * @brief Checks if the current display supports exclusive keyboard grabs.
   * @return true on Linux X11, false on Wayland and other platforms.
   */
  static bool IsKeyboardGrabSupported();


  /**
   * @brief Sets whether the window is listed in the taskbar.
   *
   * @param is_visible_in_taskbar true to list the window, false to hide it from the
   *        taskbar
   *
   * A window hidden from the taskbar keeps its own appearance and behavior; only the
   * shell's list of open windows drops it. Useful for overlays, tool palettes and
   * windows an app shows from its tray icon. The window stays reachable through
   * Alt+Tab on the platforms noted below.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Window menu only - The Dock lists applications, not windows, so the
   *   window is only dropped from the application's Window menu
   * - Windows: ✅ Fully supported - Adds or removes the window's taskbar button
   * - Linux: ✅ Fully supported - Sets the window manager's skip-taskbar hint
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ❌ Not applicable - Always ignored
   */
  void SetVisibleInTaskbar(bool is_visible_in_taskbar);

  /**
   * @brief Checks if the window is listed in the taskbar.
   *
   * @return true if the window has a taskbar entry, false if it is hidden from it
   *
   * @see SetVisibleInTaskbar() for platform availability.
   */
  bool IsVisibleInTaskbar() const;

  /**
   * @brief Gets the taskbar controller for this window.
   *
   * Created on first call and cached: the same instance is returned for the
   * life of this Window wrapper. Native taskbar state belongs to the native
   * window and is shared across all wrappers referring to it.
   *
   * @return The window's taskbar controller, or nullptr if the native window
   *         is no longer valid.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Returns a controller whose operations are no-ops and return
   *   false; see WindowTaskbar::IsSupported() and Application::SetProgressBar().
   * - Windows: ✅ Fully supported - ITaskbarList3 and FlashWindowEx.
   * - Linux: ⚠️ Returns a controller whose operations are no-ops and return
   *   false; see WindowTaskbar::IsSupported() and Application::SetProgressBar().
   * - Android: ❌ Not applicable - operations return false.
   * - iOS: ❌ Not applicable - operations return false.
   * - OpenHarmony: ❌ Not applicable - operations return false.
   */
  std::shared_ptr<WindowTaskbar> GetTaskbar() const;

  /**
   * @brief Sets whether the window ignores mouse input events.
   *
   * @param is_ignore_mouse_events true to ignore mouse events, false to receive them
   * @param forward true to keep delivering mouse movement to this window's content
   *        while clicks and scrolling pass through. Ignored when disabling pass-through.
   * @return true if the policy was applied; false for an invalid window, an
   *         unsupported forward request, or native failure. Failure preserves the policy.
   *
   * When enabled, mouse events (clicks, hovers, etc.) pass through the window
   * to whatever is behind it. Useful for overlay or heads-up display windows.
   * Movement forwarding lets content detect hover over interactive regions and
   * turn pass-through off. Forwarded movement is sampled on the UI event loop;
   * it does not forward button or wheel events or activate the window.
   * Disabling pass-through also disables forwarding. The policy belongs to the
   * native window and is shared by wrappers, including after a wrapper is freed.
   *
   * @note Platform availability:
   * - macOS: ✅ Pass-through and movement forwarding
   * - Windows: ✅ Pass-through and movement forwarding to child content HWNDs
   * - Linux: ✅ Input-region pass-through; movement forwarding on X11 only.
   *   Wayland cannot report global pointer movement outside the input region.
   *   Disabling pass-through restores the latest explicit input shape.
   * - Android, iOS: ❌ Always returns false
   * - OpenHarmony: ✅ Native touchability; forwarding is unsupported and returns false without changing the window.
   */
  bool SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward = false);

  /**
   * @brief Checks if the window ignores mouse events.
   *
   * @return true if mouse events are ignored, false if they are received
   */
  bool IsIgnoreMouseEvents() const;

  /** @brief Checks whether mouse movement is currently forwarded while ignoring input. */
  bool IsMouseMoveForwardingEnabled() const;

  /** @brief Checks whether the active platform can forward movement during pass-through.
   *  @return true on macOS, Windows and X11; false on Wayland and mobile platforms.
   */
  static bool IsMouseMoveForwardingSupported();

  /**
   * @brief Sets whether the window can receive keyboard focus.
   *
   * @param is_focusable true to allow focus, false to prevent it
   *
   * When disabled, the window cannot receive keyboard focus and will not
   * respond to keyboard input. Useful for utility or informational windows.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Overrides the window's ability to become key
   * - Windows: ✅ Supported - Declines mouse activation without disabling clicks
   * - Linux: ⚠️ Window-manager dependent - Sets GTK/GDK focus hints; Wayland
   *   compositors may ignore them
   * - Android: ❌ Not applicable - Focus is managed by the system
   * - iOS: ❌ Not applicable - Focus is managed by the system
   * - OpenHarmony: ✅ Updates native window focusability for attached windows.
   *
   * On Windows and Linux, SetNonActivating(true) also suppresses keyboard focus.
   * Turning it off restores the last SetFocusable() policy. Focus() does nothing
   * while focus is suppressed, and Show() shows the window without activating it.
   */
  void SetFocusable(bool is_focusable);

  /**
   * @brief Checks if the window can receive keyboard focus.
   *
   * @return true if the effective native focus policy permits focus, false otherwise.
   *         On Linux this reports the GTK/GDK hint; the window manager may ignore it.
   */
  bool IsFocusable() const;

  // === User Interaction ===

  /**
   * @brief Shows the native window menu at a content-relative position.
   * @param position Logical pixels from the top-left of the content area.
   *        The operating system may reposition the menu to fit the display.
   * @return true if the menu was displayed or the window manager accepted the
   *         request, including cancellation; false if unsupported or rejected.
   *
   * Use this from a secondary click in a custom title bar: on Windows from the
   * button's release, as a native title bar does, and on Linux from its press
   * (see below). Windows runs a nested native menu loop until selection or
   * cancellation, which takes the mouse messages meanwhile: called from the
   * press, the release goes to the menu and the content never sees it (Flutter
   * then ignores the next secondary click). Selected items are delivered as
   * system window commands. Linux asks the window manager to show its own menu.
   * Its contents and actions remain the manager's choice.
   *
   * @note Platform availability:
   * - macOS: ❌ No equivalent - Always returns false
   * - Windows: ✅ Native system menu with current restore/move/size/minimize/
   *   maximize states. Requires a visible top-level window with a system menu.
   * - Linux: ⚠️ X11 requires the _GTK_SHOW_WINDOW_MENU window-manager hint;
   *   Wayland requires an active pointer button press in this window, and the
   *   compositor may ignore the request. No GTK fallback menu is substituted.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool ShowSystemMenu(Point position);

  /**
   * @brief Checks if the active platform can request a native window menu.
   * @return true on Windows, supported X11 managers, or Wayland; false elsewhere.
   *         A particular window or input gesture may still be rejected.
   * @see ShowSystemMenu() for platform availability.
   */
  static bool IsSystemMenuSupported();

  /**
   * @brief Tells the window where the app draws its own maximize button.
   *
   * A hidden title bar takes the system's caption buttons with it, and on
   * Windows 11 the snap layouts that open when the pointer rests on the
   * maximize button. Report the rectangle of the app's own button and the
   * window answers the system's hit test there as its maximize button, so
   * resting on it opens the snap layouts again. The button keeps receiving
   * the pointer: moves, presses and releases over it are passed on to the
   * content, so it still draws its hover and pressed states and handles the
   * click (maximize or restore) itself.
   *
   * Update it whenever the button moves or changes size; an empty rectangle
   * removes it. The window's resize borders still win where they overlap.
   *
   * @param bounds The button, in logical coordinates relative to the content
   *               area's top-left corner (the space ShowSystemMenu() uses).
   * @return true if the platform uses it; false where unsupported, or for a
   *         rectangle that is not finite.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false; the zoom button has no
   *   snap layouts to bring back.
   * - Windows: ✅ Supported - Snap layouts on Windows 11; Windows 10 shows the
   *   maximize tooltip only. Not with NATIVEAPI_ENABLE_WINUI3.
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool SetMaximizeButtonBounds(Rectangle bounds);

  /**
   * @brief The rectangle last given to SetMaximizeButtonBounds().
   * @return It, or an empty rectangle when none is set or it is unsupported.
   * @see SetMaximizeButtonBounds() for platform availability.
   */
  Rectangle GetMaximizeButtonBounds() const;

  /**
   * @brief Whether SetMaximizeButtonBounds() can take effect here.
   * @see SetMaximizeButtonBounds() for platform availability.
   */
  static bool IsMaximizeButtonBoundsSupported();

  /**
   * @brief Performs the double-click action for a custom title bar.
   * @return true if an action was requested, or the macOS preference explicitly
   *         disables it; false if unsupported, unavailable or rejected.
   *
   * Call from your custom title bar's double-click handler. Hidden title bars
   * leave hit testing to the application. On macOS, empty backgrounds within the
   * original title-bar band also invoke this action automatically; controls and
   * custom mouse handlers and host window event dispatchers are excluded.
   * The macOS preference is read on each call, so changes take effect immediately.
   * A successful request does not guarantee the window manager applies it.
   *
   * @note Platform availability:
   * - macOS: ✅ Uses the user's AppleActionOnDoubleClick preference: Maximize
   *   (or unset) zooms, Minimize miniaturizes, None deliberately does nothing.
   *   Legacy Zoom is also accepted. Fill requests the OS native Fill action when
   *   available; this currently requires a runtime-checked private AppKit action.
   *   Unsupported or unknown actions return false.
   * - Windows: ✅ Toggles maximize/restore using the native system command.
   * - Linux: ⚠️ Requests maximize/unmaximize; the window manager may ignore it.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ⚠️ Public SDK maximize in floating mode; recover in
   *   maximized or split-screen mode. A live API 22+ free-window query must
   *   confirm support; only older SDKs without that query use a 2in1 fallback.
   *   An applied disabled maximize caption policy rejects this action; missing
   *   individual caption-button support does not disable otherwise valid SDK
   *   actions. Fullscreen, minimized, unknown, destroyed and pending windows
   *   reject requests. UI callers report SDK promise submission without blocking;
   *   workers wait for its result. The SDK may reject an unsupported window
   *   asynchronously after a UI caller returns. Hosts forward their custom
   *   title-bar gesture explicitly; the native system gesture is unchanged.
   *
   * Full-screen and minimized windows reject state changes. Disabled maximize or
   * minimize controls reject their corresponding action.
   */
  bool PerformTitleBarDoubleClick();

  /**
   * @brief Initiates a user drag operation for moving the window.
   *
   * Allows the user to drag the window by clicking and dragging anywhere
   * within the window's content area, not just the title bar. This is
   * commonly used for frameless windows or custom title bars.
   *
   * Call it from a mouse-down handler: the window then moves as if the user had
   * grabbed its title bar, and the move ends when the button is released.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Hands the drag to the window server.
   * - Windows: ✅ Fully supported - Hands the drag to the system frame.
   * - Linux: ✅ Fully supported - Starts a window-manager move drag (X11 and Wayland).
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ⚠️ Calls public startMoving from an active ArkTS onTouch down
   *   or move handler. Supports child/floating windows and freeform main windows;
   *   full-screen phone main windows are rejected by the SDK.
   */
  void StartDragging();

  /**
   * @brief Initiates a user resize operation from the given edge or corner.
   *
   * @param edge The window edge or corner that follows the mouse
   *
   * Call this from a mouse-down handler in a custom resize grip: the window
   * then resizes as if the user had grabbed the native frame at the given
   * edge, and the operation ends when the mouse button is released. Minimum
   * and maximum sizes and any aspect ratio constraint are respected. This is
   * intended for frameless windows or custom chrome.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Tracks the mouse until the button is released.
   * - Windows: ✅ Fully supported - Hands the drag to the system frame.
   * - Linux: ✅ Fully supported - Starts a window-manager resize drag.
   * - Android: ❌ Not applicable - Always ignored
   * - iOS: ❌ Not applicable - Always ignored
   * - OpenHarmony: ❌ Not applicable - Always ignored
   */
  void StartResizing(ResizeEdge edge);

  // === Safe Area, Keyboard Insets, and Mobile Window Policies ===

  /**
   * @brief Gets the window's system safe-area insets in logical points.
   *
   * Reports the unobscured margins needed to avoid system bars, display cutouts
   * (notches and camera holes), and bottom navigation/gesture indicators.
   * Subscribe to WindowSafeAreaInsetsChangedEvent to observe updates.
   *
   * @return Safe-area insets (top, right, bottom, left) in logical points, or
   *         all zeros when the window is invalid or has no safe-area insets.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Partial - Returns `NSScreen.safeAreaInsets` in full screen
   *   (e.g. notch top inset) on macOS 12+, otherwise all zeros.
   * - Windows: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - Linux: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - Android: ✅ Fully supported - Queries `WindowInsets` (`systemBars | displayCutout`)
   *   converted to logical dp using display density.
   * - iOS: ✅ Fully supported - Reads `UIWindow.safeAreaInsets` in logical points.
   * - OpenHarmony: ✅ Fully supported - Merges `getWindowAvoidArea` (`TYPE_SYSTEM`,
   *   `TYPE_CUTOUT`, and `TYPE_NAVIGATION_INDICATOR`) converted to logical vp.
   */
  EdgeInsets GetSafeAreaInsets() const;

  /**
   * @brief Gets the window's on-screen software keyboard occlusion insets in logical points.
   *
   * Subscribe to WindowSafeAreaInsetsChangedEvent to observe keyboard show,
   * resize, and hide transitions in real time.
   *
   * @return Keyboard occlusion insets (top, right, bottom, left) in logical points,
   *         or all zeros when the software keyboard is hidden or unsupported.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - Windows: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - Linux: ❌ Not applicable - Always returns `{0, 0, 0, 0}`.
   * - Android: ✅ Fully supported - Queries `WindowInsets` IME insets converted to logical dp.
   * - iOS: ✅ Fully supported - Computes the bottom intersection of the keyboard frame
   *   from `UIKeyboardWillChangeFrameNotification` with this window.
   * - OpenHarmony: ✅ Fully supported - Reads `getWindowAvoidArea(TYPE_KEYBOARD)`
   *   and `keyboardHeightChange` converted to logical vp.
   */
  EdgeInsets GetKeyboardInsets() const;

  /**
   * @brief Enables or disables immersive edge-to-edge layout behind system bars.
   *
   * When enabled, window content extends behind the status bar and bottom
   * navigation/gesture bar; pair with GetSafeAreaInsets() to pad interactive
   * controls appropriately.
   *
   * @param is_edge_to_edge true to draw edge-to-edge behind system bars, false
   *        to restore system-managed bar fitting.
   * @return true if the request was applied or submitted, false if unsupported
   *         or the native window is unavailable.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false.
   * - Windows: ❌ Not applicable - Always returns false.
   * - Linux: ❌ Not applicable - Always returns false.
   * - Android: ✅ Fully supported - Calls `Window.setDecorFitsSystemWindows`
   *   (API 30+) or legacy layout flags with transparent system bars.
   * - iOS: ⚠️ Partial - iOS windows are edge-to-edge by default; updates root
   *   view controller extended layout and status bar appearance.
   * - OpenHarmony: ✅ Fully supported - Calls `setWindowLayoutFullScreen(is_edge_to_edge)`.
   */
  bool SetEdgeToEdge(bool is_edge_to_edge);

  /**
   * @brief Checks if edge-to-edge layout is currently enabled for this window.
   * @return true if edge-to-edge layout is active, false otherwise.
   * @see SetEdgeToEdge() for platform availability.
   */
  bool IsEdgeToEdge() const;

  /**
   * @brief Sets the preferred foreground content brightness of system bars over this window.
   *
   * `Brightness::Light` requests light status/navigation bar text and icons
   * (for dark window backgrounds); `Brightness::Dark` requests dark text and
   * icons (for light backgrounds); `Brightness::System` follows the system theme.
   *
   * @param brightness Desired system bar content brightness.
   * @return true if applied or submitted, false if unsupported, invalid, or the
   *         native window is unavailable.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false.
   * - Windows: ❌ Not applicable - Always returns false.
   * - Linux: ❌ Not applicable - Always returns false.
   * - Android: ✅ Fully supported - Uses `WindowInsetsController.setSystemBarsAppearance`
   *   (API 30+) or legacy `SYSTEM_UI_FLAG_LIGHT_STATUS_BAR` / `LIGHT_NAVIGATION_BAR`.
   * - iOS: ⚠️ Partial - Records preferred `UIStatusBarStyle` and calls
   *   `setNeedsStatusBarAppearanceUpdate` on the root view controller.
   * - OpenHarmony: ✅ Fully supported - Calls `setWindowSystemBarProperties`
   *   with matching `statusBarContentColor` and `navigationBarContentColor`.
   */
  bool SetSystemBarContentBrightness(Brightness brightness);

  /**
   * @brief Gets the preferred system bar content brightness for this window.
   * @return The active system bar content brightness, or `Brightness::System`
   *         when unset or unsupported.
   * @see SetSystemBarContentBrightness() for platform availability.
   */
  Brightness GetSystemBarContentBrightness() const;

  /**
   * @brief Sets whether this window prevents the display from idling to sleep while visible.
   *
   * Uses permission-free window-scoped keep-awake mechanisms. Hiding, closing,
   * or destroying the window automatically releases its keep-awake hold so the
   * system resumes normal display sleep timing with no leaked wake locks.
   *
   * @param is_keep_screen_on true to keep the display awake while this window is
   *        visible, false to release this window's hold.
   * @return true if applied or submitted, false if unsupported, unavailable, or
   *         rejected by the platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reference-counted `IOPMAssertionCreateWithName`
   *   (`kIOPMAssertionTypePreventUserIdleDisplaySleep`) across visible windows.
   * - Windows: ✅ Fully supported - Reference-counted `SetThreadExecutionState`
   *   (`ES_CONTINUOUS | ES_DISPLAY_REQUIRED`) across visible windows.
   * - Linux: ✅ Fully supported - Uses `gtk_application_inhibit(GTK_APPLICATION_INHIBIT_IDLE)`
   *   and releases the inhibit cookie on hide or window destruction.
   * - Android: ✅ Fully supported - Sets or clears `WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON`
   *   (zero permissions).
   * - iOS: ✅ Fully supported - Reference-counted `UIApplication.sharedApplication.idleTimerDisabled`
   *   across visible windows.
   * - OpenHarmony: ✅ Fully supported - Calls `setWindowKeepScreenOn` (zero permissions).
   */
  bool SetKeepScreenOn(bool is_keep_screen_on);

  /**
   * @brief Checks if this window currently requests keeping the display awake.
   * @return true if keep-screen-on is enabled for this window, false otherwise.
   * @see SetKeepScreenOn() for platform availability.
   */
  bool IsKeepScreenOn() const;

  /**
   * @brief Sets the preferred orientation policy for this window.
   *
   * @param orientation Desired orientation policy.
   * @return true if applied or submitted, false if unsupported, invalid, or the
   *         native window is unavailable.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false.
   * - Windows: ❌ Not applicable - Always returns false.
   * - Linux: ❌ Not applicable - Always returns false.
   * - Android: ✅ Fully supported - Maps to `Activity.setRequestedOrientation`
   *   (`ActivityInfo.SCREEN_ORIENTATION_*`).
   * - iOS: ✅ Fully supported - Uses `UIWindowScene.requestGeometryUpdateWithPreferences:`
   *   (iOS 16+) and updates supported interface orientations.
   * - OpenHarmony: ✅ Fully supported - Calls `setPreferredOrientation`.
   */
  bool SetPreferredOrientation(WindowOrientation orientation);

  /**
   * @brief Gets the preferred orientation policy for this window.
   * @return The active orientation policy, or `WindowOrientation::Unspecified`
   *         when unset or unsupported.
   * @see SetPreferredOrientation() for platform availability.
   */
  WindowOrientation GetPreferredOrientation() const;

  /**
   * @brief Overrides window screen backlight luminance in `[0.0, 1.0]`.
   *
   * Values less than `0.0` restore system automatic brightness. Non-finite
   * values (`NaN` / `Inf`) are rejected and return `false`. Values greater than
   * `1.0` are clamped to `1.0`.
   *
   * @param luminance Desired backlight luminance in `[0.0, 1.0]`, or a negative
   *        value (such as `-1.0`) to restore system auto-brightness.
   * @return true if applied or submitted, false if unsupported, non-finite, or
   *         the native window is unavailable.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false.
   * - Windows: ❌ Not applicable - Always returns false.
   * - Linux: ❌ Not applicable - Always returns false.
   * - Android: ✅ Fully supported - Sets `WindowManager.LayoutParams.screenBrightness`
   *   (`-1.0f` restores system auto-brightness).
   * - iOS: ✅ Fully supported - Sets `UIScreen.brightness` and restores saved
   *   system luminance when given a negative value.
   * - OpenHarmony: ✅ Fully supported - Calls `setWindowBrightness` (`-1` restores
   *   system brightness).
   */
  bool SetScreenLuminance(double luminance);

  /**
   * @brief Returns active window luminance override in `[0.0, 1.0]`, or current
   *        system luminance / `-1.0` if unavailable.
   *
   * @return Luminance in `[0.0, 1.0]`, or `-1.0` when unavailable or unsupported.
   * @see SetScreenLuminance() for platform availability.
   */
  double GetScreenLuminance() const;

 protected:
  using EventEmitter<WindowEvent>::Emit;
  using EventEmitter<WindowEvent>::EmitAsync;
  void StartEventListening() override;
  void StopEventListening() override;

  /**
   * @brief Internal method to get the platform-specific native window object.
   *
   * This method must be implemented by platform-specific code to return
   * the underlying native window object.
   *
   * @return Pointer to the native window object
   */
  void* GetNativeObjectInternal() const override;

 private:
  /**
   * @brief Forward declaration of platform-specific implementation class.
   *
   * This class uses the PIMPL (Pointer to Implementation) idiom to hide
   * platform-specific details and reduce compilation dependencies.
   */
  class Impl;

  /** @brief Pointer to the platform-specific implementation */
  std::unique_ptr<Impl> pimpl_;

  // Shared by every platform's GetContentView(): wraps the native content view
  // once and hands the same View back afterwards (view.cpp).
  std::shared_ptr<View> ContentViewFor(void* native_content_view) const;
  mutable std::shared_ptr<View> content_view_;
  mutable std::shared_ptr<WindowTaskbar> taskbar_;
  std::shared_ptr<detail::WindowEventSubscription> event_subscription_;
  // Owned-popup preset and the parent-close cascade (window_popup.cpp).
  struct PopupBinding;
  std::shared_ptr<PopupBinding> popup_binding_;
  void InvalidatePopupBindingIfParentChanged(const std::shared_ptr<Window>& parent);
  bool DispatchWindowTask(std::function<void()> task);
  void StartModifierObservation();
  void StopModifierObservation();
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

/**
 * @brief Event emitted when a window gains keyboard focus.
 *
 * Subscribe on the Window instance or on WindowManager. Once focus transitions
 * settle, `Window::IsFocused()` returns true and `WindowManager::GetFocused()`
 * returns this window. On macOS, a non-activating panel emits this event (along
 * with `WindowBecameKeyEvent`) without activating the application or changing
 * the main window.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidBecomeKeyNotification`.
 * - Windows: ✅ Fully supported - Emitted when foreground activation moves to
 *   this top-level window (both Classic Win32 and WinUI 3 windows).
 * - Linux: ✅ Fully supported - Emitted when `gtk_window_is_active()` becomes true.
 * - Android: ❌ Not implemented - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIWindowDidBecomeKeyNotification`.
 * - OpenHarmony: ✅ Supported - Emitted when the attached native window gains focus.
 */
class WindowFocusedEvent : public WindowEvent {
 public:
  explicit WindowFocusedEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowFocusedEvent"; }

  /**
   * Get the static type index for this event type
   */
};

/**
 * @brief Event emitted when a window loses keyboard focus.
 *
 * Subscribe on the Window instance or on WindowManager. Once focus transitions
 * settle, `Window::IsFocused()` returns false.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidResignKeyNotification`.
 * - Windows: ✅ Fully supported - Emitted when foreground activation leaves
 *   this top-level window or when a focused window is destroyed (both Classic
 *   Win32 and WinUI 3 windows).
 * - Linux: ✅ Fully supported - Emitted when `gtk_window_is_active()` becomes false.
 * - Android: ❌ Not implemented - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIWindowDidResignKeyNotification`.
 * - OpenHarmony: ✅ Supported - Emitted when the attached native window loses focus.
 */
class WindowBlurredEvent : public WindowEvent {
 public:
  explicit WindowBlurredEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowBlurredEvent"; }

  /**
   * Get the static type index for this event type
   */
};

/**
 * Event class for window minimized
 *
 * This event is emitted when a window is minimized to the taskbar or dock.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ⚠️ X11 only - A Wayland compositor does not tell a client that it was minimized.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Native window mode changes; hiding a child does not imply minimization.
 */
class WindowMinimizedEvent : public WindowEvent {
 public:
  explicit WindowMinimizedEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowMinimizedEvent"; }

  /**
   * Get the static type index for this event type
   */
};

/**
 * Event class for window maximized
 *
 * This event is emitted when a window is maximized to fill the entire screen.
 * Entering full screen is not maximizing and does not emit it.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - A zoom counts as maximizing; emitted while the zoom animation
 *   is still settling.
 * - Windows: ✅ Fully supported
 * - Linux: ✅ Fully supported
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Native window mode changes where the device supports maximization.
 */
class WindowMaximizedEvent : public WindowEvent {
 public:
  explicit WindowMaximizedEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowMaximizedEvent"; }

  /**
   * Get the static type index for this event type
   */
};

/**
 * Event class for window restored
 *
 * This event is emitted when a window leaves the minimized or the maximized state. A
 * maximized window that was minimized and comes back is restored (to maximized) once.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ⚠️ Leaving the maximized state everywhere; leaving the minimized state on X11 only.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Native transitions out of maximized/minimized mode.
 */
class WindowRestoredEvent : public WindowEvent {
 public:
  explicit WindowRestoredEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowRestoredEvent"; }

  /**
   * Get the static type index for this event type
   */
};

/**
 * Event class for window moved
 *
 * This event is emitted when a window is moved to a new position on the screen,
 * repeatedly while the user drags it. A resize from the top or left edge moves the
 * window as well and emits both events.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ⚠️ X11 only - A Wayland client never learns where its window is.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ✅ Native rectangle-change notifications on attached windows, in logical coordinates.
 */
class WindowMovedEvent : public WindowEvent {
 public:
  WindowMovedEvent(WindowId window_id, Point new_position)
      : WindowEvent(window_id), new_position_(new_position) {}

  /**
   * Get the new position of the window
   * @return The position Window::GetPosition() reported when the event was emitted
   */
  Point GetNewPosition() const { return new_position_; }

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowMovedEvent"; }

  /**
   * Get the static type index for this event type
   */

 private:
  Point new_position_;
};

/**
 * Event class for window resized
 *
 * This event is emitted when a window is resized to a new size, repeatedly while the
 * user drags an edge and for every step of an animated resize. Maximizing and
 * restoring resize the window too.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ✅ Fully supported
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ✅ Native rectangle-change notifications on attached windows, in logical coordinates.
 */
class WindowResizedEvent : public WindowEvent {
 public:
  WindowResizedEvent(WindowId window_id, Size new_size)
      : WindowEvent(window_id), new_size_(new_size) {}

  /**
   * Get the new size of the window
   * @return The size Window::GetSize() reported when the event was emitted
   */
  Size GetNewSize() const { return new_size_; }

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowResizedEvent"; }

  /**
   * Get the static type index for this event type
   */

 private:
  Size new_size_;
};

/**
 * Event class for a window appearing
 *
 * This event is emitted the first time a window is shown — not when the native
 * window object is allocated, which no platform reports for windows the library
 * did not create. A window that is created and never shown emits nothing; hiding
 * and showing it again does not emit a second event.
 *
 * Windows that were already on screen when the first listener was added emit no
 * WindowCreatedEvent, but still emit WindowClosedEvent.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ✅ Fully supported
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ✅ Emitted once when the host attaches the native window.
 */
class WindowCreatedEvent : public WindowEvent {
 public:
  explicit WindowCreatedEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowCreatedEvent"; }
};

/**
 * Event class for a window going away for good
 *
 * This event is emitted when a window is closed and its native window is being
 * torn down, whoever closed it. Hiding a window does not emit it, and neither
 * does closing a window that was never shown. By the time
 * the event arrives WindowManager::Get() may no longer return the window: use
 * the ID to drop whatever was kept for it. Events the close itself causes, such
 * as WindowBlurredEvent, may still follow it.
 *
 * It cannot veto the close; that is what a close-requested event is for.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported
 * - Windows: ✅ Fully supported
 * - Linux: ✅ Fully supported
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ✅ Native destruction invalidates all wrappers and removes the registry entry.
 */
class WindowClosedEvent : public WindowEvent {
 public:
  explicit WindowClosedEvent(WindowId window_id) : WindowEvent(window_id) {}

  /**
   * Get a string representation of the event type
   */
  std::string GetTypeName() const override { return "WindowClosedEvent"; }
};

/**
 * Event class for a window entering full screen
 *
 * This event is emitted once a window is full screen, whoever made it so: SetFullScreen(),
 * or the user through the system's own controls where there are any. IsFullScreen()
 * already returns true. The new size is reported by WindowResizedEvent.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - The green button, the View menu and SetFullScreen() alike;
 *   emitted once the full-screen animation has finished.
 * - Windows: ⚠️ SetFullScreen() only - Windows has no full-screen window state, so a window
 *   another component makes borderless and monitor-sized is not reported.
 * - Linux: ✅ Fully supported - Whatever the window manager reports, SetFullScreen() and
 *   its own shortcuts (F11 in many) alike; emitted when the window manager confirms it.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Confirmed SDK fullscreen changes. Freeform windows use native
 *   window mode; phone/non-freeform windows use the SDK fullscreen property,
 *   which can change with content layout without enlarging a child frame.
 */
class WindowEnteredFullScreenEvent : public WindowEvent {
 public:
  explicit WindowEnteredFullScreenEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowEnteredFullScreenEvent"; }
};

/**
 * Event class for a window leaving full screen
 *
 * This event is emitted once a window is no longer full screen, whoever ended it.
 * IsFullScreen() already returns false.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted once the animation back has finished.
 * - Windows: ⚠️ SetFullScreen() only - See WindowEnteredFullScreenEvent.
 * - Linux: ✅ Fully supported - Emitted when the window manager confirms it.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Confirmed SDK fullscreen exits; see WindowEnteredFullScreenEvent
 *   for freeform mode versus phone content-layout semantics.
 */
class WindowExitedFullScreenEvent : public WindowEvent {
 public:
  explicit WindowExitedFullScreenEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowExitedFullScreenEvent"; }
};

/**
 * A close-button / native close gesture or Window::Close request. Each native
 * window has one shared request across all subscribed wrappers. Bare forced
 * close and system shutdown requests have IsCancelable() == false and cannot
 * be held by an observer. WindowManager continues reporting WindowClosedEvent
 * after the native window actually closes; it does not produce this request.
 */
class WindowCloseRequestedEvent : public WindowEvent {
 public:
  WindowCloseRequestedEvent(WindowId window_id, std::shared_ptr<EventRequest> request)
      : WindowEvent(window_id), request_(std::move(request)) {}
  /**
   * Returns the shared close request, which observers can cancel or hold when
   * cancelable.
   */
  std::shared_ptr<EventRequest> GetRequest() const { return request_; }
  std::string GetTypeName() const override { return "WindowCloseRequestedEvent"; }
 private:
  std::shared_ptr<EventRequest> request_;
};

/**
 * Event class for a change of one of the window's properties
 *
 * Emitted once per property whose value changed, whoever changed it: a Window
 * setter on any wrapper of the native window, or another component or the
 * system changing the native window directly where the platform reports that.
 * Setting a property to the value it already has emits nothing. Read the new
 * value through the getter WindowProperty names; it already returns it.
 *
 * Listen on the Window to follow one window, or on WindowManager for all.
 *
 * @note Platform availability:
 * - macOS: ✅ Supported - Setters, and direct changes to the NSWindow's title,
 *   style mask (resizable, minimizable, closable, title bar) and level.
 * - Windows: ✅ Supported - Setters, and direct changes to the window text,
 *   styles and topmost state.
 * - Linux: ✅ Supported - Setters, and direct changes to the GtkWindow's title,
 *   resizable and deletable properties and the window manager's above/below
 *   state.
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ⚠️ Successful nativeapi property changes; external title/policy changes have no public SDK query.
 */
class WindowPropertyChangedEvent : public WindowEvent {
 public:
  WindowPropertyChangedEvent(WindowId window_id, WindowProperty property)
      : WindowEvent(window_id), property_(property) {}

  /**
   * @return The property whose value changed
   */
  WindowProperty GetProperty() const { return property_; }

  std::string GetTypeName() const override { return "WindowPropertyChangedEvent"; }

 private:
  WindowProperty property_;
};

/**
 * Event class for a change of whether a window can be seen
 *
 * Emitted when Window::GetOcclusionState() changes for a window that was
 * already seen once, whoever caused it: showing, hiding, minimizing, moving
 * it or other windows. GetOcclusionState() on the event is the new state.
 *
 * @see Window::GetOcclusionState() for platform availability. On Windows the
 * state is recomputed shortly after windows change, so a brief covering may
 * not be reported.
 */
class WindowOcclusionChangedEvent : public WindowEvent {
 public:
  WindowOcclusionChangedEvent(WindowId window_id, WindowOcclusionState occlusion_state)
      : WindowEvent(window_id), occlusion_state_(occlusion_state) {}

  /**
   * @return The new state
   */
  WindowOcclusionState GetOcclusionState() const { return occlusion_state_; }

  std::string GetTypeName() const override { return "WindowOcclusionChangedEvent"; }

 private:
  WindowOcclusionState occlusion_state_;
};

/**
 * @brief Emitted after a desktop toolbar reservation is created or changed.
 * @see Window::Dock() for platform availability.
 */
class WindowDockedEvent : public WindowEvent {
 public:
  WindowDockedEvent(WindowId window_id, WindowDockSide side)
      : WindowEvent(window_id), side_(side) {}
  /** @brief Gets the reserved screen edge. @return Left or Right. */
  WindowDockSide GetSide() const { return side_; }
  std::string GetTypeName() const override { return "WindowDockedEvent"; }

 private:
  WindowDockSide side_;
};

/**
 * @brief Emitted after this window's desktop toolbar reservation is removed.
 * @see Window::Undock() for platform availability.
 */
class WindowUndockedEvent : public WindowEvent {
 public:
  explicit WindowUndockedEvent(WindowId window_id) : WindowEvent(window_id) {}
  std::string GetTypeName() const override { return "WindowUndockedEvent"; }
};

/**
 * Event class for a change of the window's backing pixel scale factor.
 *
 * Emitted when the window moves to a display with a different DPI or when the
 * operating system changes the display scale factor of the window's screen.
 * By the time this event is delivered, Window::GetScaleFactor() reflects the
 * new backing scale factor. This event tracks backing pixel scale rather than
 * accessibility text scaling (SystemTypographySnapshot::text_scale_factor).
 *
 * @note Platform availability:
 * - macOS: ✅ Supported - NSWindowDidChangeBackingPropertiesNotification
 * - Windows: ✅ Supported - WM_DPICHANGED and per-window DPI changes (both
 *   classic Win32 and WinUI 3 windows)
 * - Linux: ✅ Supported - GTK 4.12+ `GdkSurface::notify::scale` (fractional)
 *   and `GtkWidget::notify::scale-factor` notifications
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ✅ Supported - Window density and geometry notifications
 */
class WindowScaleFactorChangedEvent : public WindowEvent {
 public:
  WindowScaleFactorChangedEvent(WindowId window_id, double scale_factor)
      : WindowEvent(window_id), scale_factor_(scale_factor) {}

  /**
   * @brief Gets the window's new backing scale factor (1.0 at standard DPI).
   * @return The new scale factor.
   */
  double GetScaleFactor() const { return scale_factor_; }

  std::string GetTypeName() const override { return "WindowScaleFactorChangedEvent"; }

 private:
  double scale_factor_;
};

/**
 * @brief Event class emitted when a light-dismiss window should dismiss.
 *
 * Emitted on a window with SetLightDismiss(true) when the user clicks outside
 * the window (and its owned child popup stack) or presses Escape while the
 * window is visible. Subscribe on the Window instance via
 * Window::AddListener<WindowDismissRequestedEvent>().
 *
 * @see Window::SetLightDismiss() for platform availability.
 */
class WindowDismissRequestedEvent : public WindowEvent {
 public:
  explicit WindowDismissRequestedEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowDismissRequestedEvent"; }
};

/**
 * @brief Event class emitted when keyboard modifier state changes for a window.
 *
 * Emitted on a Window when modifier keys (including Shift, Ctrl, Alt, Meta,
 * Fn, Caps Lock, Num Lock, and Scroll Lock) change while the window is active,
 * or when the window regains or loses focus after modifier state changed.
 * Observation is scoped to the window's listeners, stops immediately when all
 * listeners are removed, and does not require global keyboard permissions.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Uses an app-local `NSEventMaskFlagsChanged`
 *   monitor scoped to this window plus key-window notifications.
 * - Windows: ✅ Fully supported - Observes modifier key and activation messages
 *   on this window's message dispatcher.
 * - Linux: ✅ Fully supported - Observes GTK 4 keyboard device modifier/Caps Lock
 *   notifications or GTK 3 `GdkKeymap` `state-changed` plus window activation.
 * - Android: ❌ Not applicable - Never emitted.
 * - iOS: ❌ Not applicable - Never emitted.
 * - OpenHarmony: ❌ Not applicable - Never emitted.
 */
class WindowModifiersChangedEvent : public WindowEvent {
 public:
  WindowModifiersChangedEvent(WindowId window_id, uint32_t modifiers)
      : WindowEvent(window_id), modifiers_(modifiers) {}

  /**
   * @brief Gets the current modifier key bitmask (matching ModifierKey values).
   * @return Bitmask of active ModifierKey flags.
   */
  uint32_t GetModifiers() const { return modifiers_; }

  std::string GetTypeName() const override { return "WindowModifiersChangedEvent"; }

 private:
  uint32_t modifiers_;
};

/**
 * @brief Emitted when a window's system safe-area insets or on-screen software
 *        keyboard insets change.
 *
 * Subscribe on the Window instance via
 * Window::AddListener<WindowSafeAreaInsetsChangedEvent>() or on WindowManager
 * to observe safe-area and software keyboard geometry changes.
 *
 * @see Window::GetSafeAreaInsets() and Window::GetKeyboardInsets() for platform
 *      availability and logical pixel units.
 */
class WindowSafeAreaInsetsChangedEvent : public WindowEvent {
 public:
  WindowSafeAreaInsetsChangedEvent(WindowId window_id,
                                   EdgeInsets safe_area_insets,
                                   EdgeInsets keyboard_insets)
      : WindowEvent(window_id),
        safe_area_insets_(safe_area_insets),
        keyboard_insets_(keyboard_insets) {}

  /**
   * @brief Gets the window's updated system safe-area insets in logical points.
   * @return Safe-area insets (top, right, bottom, left).
   */
  EdgeInsets GetSafeAreaInsets() const { return safe_area_insets_; }

  /**
   * @brief Gets the window's updated software keyboard occlusion insets in logical points.
   * @return Keyboard occlusion insets (top, right, bottom, left).
   */
  EdgeInsets GetKeyboardInsets() const { return keyboard_insets_; }

  std::string GetTypeName() const override { return "WindowSafeAreaInsetsChangedEvent"; }

 private:
  EdgeInsets safe_area_insets_;
  EdgeInsets keyboard_insets_;
};

/**
 * @brief Event emitted when a window becomes the platform's native key window.
 *
 * Subscribe on the Window instance or on WindowManager. Only emitted on
 * platforms where `Window::IsKeyWindowSupported()` is true; never synthesized
 * on platforms without a native key-window role. Once transitions settle,
 * `Window::IsKeyWindow()` returns true and `WindowManager::GetKeyWindow()`
 * returns this window.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidBecomeKeyNotification`.
 * - Windows: ❌ Not supported - Never emitted.
 * - Linux: ❌ Not supported - Never emitted.
 * - Android: ❌ Not supported - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIWindowDidBecomeKeyNotification`.
 * - OpenHarmony: ❌ Not supported - Never emitted.
 */
class WindowBecameKeyEvent : public WindowEvent {
 public:
  explicit WindowBecameKeyEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowBecameKeyEvent"; }
};

/**
 * @brief Event emitted when a window resigns native key-window status.
 *
 * Subscribe on the Window instance or on WindowManager. Only emitted on
 * platforms where `Window::IsKeyWindowSupported()` is true. Once transitions
 * settle, `Window::IsKeyWindow()` returns false.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidResignKeyNotification`.
 * - Windows: ❌ Not supported - Never emitted.
 * - Linux: ❌ Not supported - Never emitted.
 * - Android: ❌ Not supported - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIWindowDidResignKeyNotification`.
 * - OpenHarmony: ❌ Not supported - Never emitted.
 */
class WindowResignedKeyEvent : public WindowEvent {
 public:
  explicit WindowResignedKeyEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowResignedKeyEvent"; }
};

/**
 * @brief Event emitted when a window becomes the platform's native main window.
 *
 * Subscribe on the Window instance or on WindowManager. Only emitted on
 * platforms where `Window::IsMainWindowSupported()` is true; never synthesized
 * on platforms without a native main-window role. Once transitions settle,
 * `Window::IsMainWindow()` returns true and `WindowManager::GetMainWindow()`
 * returns this window.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidBecomeMainNotification`.
 * - Windows: ❌ Not supported - Never emitted.
 * - Linux: ❌ Not supported - Never emitted.
 * - Android: ❌ Not supported - Never emitted.
 * - iOS: ❌ Not supported - Never emitted.
 * - OpenHarmony: ❌ Not supported - Never emitted.
 */
class WindowBecameMainEvent : public WindowEvent {
 public:
  explicit WindowBecameMainEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowBecameMainEvent"; }
};

/**
 * @brief Event emitted when a window resigns native main-window status.
 *
 * Subscribe on the Window instance or on WindowManager. Only emitted on
 * platforms where `Window::IsMainWindowSupported()` is true. Once transitions
 * settle, `Window::IsMainWindow()` returns false.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWindowDidResignMainNotification`.
 * - Windows: ❌ Not supported - Never emitted.
 * - Linux: ❌ Not supported - Never emitted.
 * - Android: ❌ Not supported - Never emitted.
 * - iOS: ❌ Not supported - Never emitted.
 * - OpenHarmony: ❌ Not supported - Never emitted.
 */
class WindowResignedMainEvent : public WindowEvent {
 public:
  explicit WindowResignedMainEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowResignedMainEvent"; }
};

/**
 * @brief Event emitted when the user invokes the system paste shortcut
 *        (Cmd+V on macOS, Ctrl+V on Windows and Linux) while this window is
 *        focused and keyboard focus is not inside an editable text input.
 *
 * Allows application layers to handle pasting clipboard images or structured
 * payloads when no text editor has focus. Subscribe on the Window instance via
 * Window::AddListener<WindowPasteRequestedEvent>().
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on Cmd+V key-down when this window is
 *   key and firstResponder is not an active text input (`NSText` / editable
 *   `NSTextField`).
 * - Windows: ✅ Fully supported - Emitted on Ctrl+V `WM_KEYDOWN` when keyboard
 *   focus is not inside an `EDIT` / `RichEdit` control.
 * - Linux: ✅ Fully supported - Emitted on Ctrl+V key-press when window focus
 *   is not inside a `GtkEditable` or `GtkTextView`.
 * - Android: ❌ Not applicable - Never emitted.
 * - iOS: ❌ Not applicable - Never emitted.
 * - OpenHarmony: ❌ Not applicable - Never emitted.
 */
class WindowPasteRequestedEvent : public WindowEvent {
 public:
  explicit WindowPasteRequestedEvent(WindowId window_id) : WindowEvent(window_id) {}

  std::string GetTypeName() const override { return "WindowPasteRequestedEvent"; }
};

}  // namespace nativeapi
