#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/geometry.h"
#include "window.h"

namespace nativeapi {

namespace detail { struct WindowDockDispatch; }

/**
 * @brief WindowManager is a singleton that manages all windows in the application
 *
 * The WindowManager provides a centralized interface for creating, managing, and
 * monitoring windows across the entire application. It follows the singleton pattern
 * to ensure there's only one instance managing all windows, and provides event
 * notifications for various window state changes.
 *
 * Key features:
 * - Singleton pattern ensures single point of window management
 * - Event-driven architecture for window state notifications
 * - Cross-platform window creation and management
 * - Thread-safe access to the singleton instance
 * - Automatic cleanup of resources on destruction
 *
 * @note OpenHarmony manages only windows attached by its ArkTS host. GetCurrent()
 *       prefers the focused attached window, falling back to the main window.
 *       Native destruction removes the window from enumeration and lookup.
 *
 * @note This class is thread-safe for singleton access, but individual operations
 *       may require additional synchronization depending on the platform implementation.
 */
class WindowManager : public EventEmitter<WindowEvent> {
  friend struct detail::WindowEventSubscription;
  friend struct detail::WindowPropertyDispatch;
  friend struct detail::WindowDockDispatch;
 public:
  /**
   * @brief Get the singleton instance of WindowManager
   *
   * This method provides access to the unique instance of WindowManager using
   * the Meyer's singleton pattern. The instance is created on first call and
   * remains alive for the duration of the application. This method is thread-safe
   * and guarantees that only one instance will be created even in multi-threaded
   * environments.
   *
   * @return Reference to the singleton WindowManager instance
   * @thread_safety This method is thread-safe
   *
   * @code
   * // Usage example:
   * auto& manager = WindowManager::GetInstance();
   * auto window = manager.GetCurrent();
   * @endcode
   */
  static WindowManager& GetInstance();

  /**
   * @brief Destructor
   *
   * Cleans up all resources, closes remaining windows, and stops event monitoring.
   * This is automatically called when the application terminates.
   */
  virtual ~WindowManager();

  /**
   * @brief Get a window by its unique ID
   *
   * Retrieves a window instance from the internal registry using its ID.
   * This method is useful for accessing windows when you have their ID
   * from events or other sources.
   *
   * @param id The unique identifier of the window to retrieve
   * @return Shared pointer to the Window instance, or nullptr if window not found
   *
   * @code
   * WindowId window_id = some_event.GetWindowId();
   * auto window = WindowManager::GetInstance().Get(window_id);
   * if (window) {
   *     window->Show();
   * }
   * @endcode
   */
  std::shared_ptr<Window> Get(WindowId id);

  /**
   * @brief Get all managed windows
   *
   * Returns a vector containing all currently managed window instances.
   * The returned vector is a snapshot of the current state and modifications
   * to it won't affect the internal window registry.
   *
   * @return Vector of shared pointers to all Window instances
   *
   * @code
   * auto all_windows = WindowManager::GetInstance().GetAll();
   * for (auto& window : all_windows) {
   *     window->Hide();  // Hide all windows
   * }
   * @endcode
   */
  std::vector<std::shared_ptr<Window>> GetAll();

  /**
   * @brief Get the currently active/focused window of this application
   *
   * Selects the application's active/focused window when one exists, and on
   * desktop platforms falls back to another application window when the app is
   * unfocused or before the first window is shown.
   *
   * Platform selection rules:
   * - macOS: Returns the application's main `NSWindow`, falling back to the
   *   first window in `NSApplication.windows` when no window is main (such as
   *   when the app is unfocused). Returns nullptr if the app has no windows.
   * - Windows: Prefers the thread's active window, then the process's
   *   foreground root window, then the last focused window tracked by this
   *   process; otherwise falls back to the first visible and then first hidden
   *   top-level application window (ignoring tool and no-activate windows).
   *   Returns nullptr if no matching top-level window exists.
   * - Linux (GTK3/GTK4): Prefers the active top-level `GtkWindow`, falling
   *   back to the first visible and then first hidden realized top-level
   *   window. Returns nullptr if no GDK display or realized top-level window
   *   exists.
   * - iOS: Returns the first focused (key) window in the registry, or nullptr
   *   when no window is focused.
   * - Android: Returns the first registered window, or nullptr if none is
   *   registered.
   * - OpenHarmony: Prefers the focused attached window, falling back to the
   *   main window, or nullptr if no window is attached.
   *
   * In multi-window applications, the returned window changes as focus moves
   * and may fall back to an arbitrary window when unfocused. Obtain and pass a
   * specific Window handle explicitly when targeting a known window.
   *
   * @return Shared pointer to the selected Window instance, or nullptr if no
   *         eligible window is available
   *
   * @code
   * auto current = WindowManager::GetInstance().GetCurrent();
   * if (current) {
   *     std::cout << "Active window: " << current->GetTitle() << std::endl;
   * }
   * @endcode
   */
  std::shared_ptr<Window> GetCurrent();

  /**
   * @brief Gets the window of this application that currently holds keyboard focus.
   *
   * Unlike GetCurrent(), this query never falls back to an unfocused, last-active,
   * or primary window: it returns `nullptr` whenever no window of this application
   * currently has keyboard focus (`Window::IsFocused() == true`). This query is
   * strictly read-only and never activates the application or steals focus.
   *
   * @return Shared pointer to the currently focused Window, or `nullptr` if no
   *         window of this application is focused.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns the non-closed AppKit `keyWindow`, or
   *   `nullptr` when no window of this app is key.
   * - Windows: ✅ Fully supported - Returns this process's foreground top-level
   *   window when it holds focus (for both Classic Win32 and WinUI 3 windows),
   *   or `nullptr` otherwise.
   * - Linux: ✅ Fully supported - Returns the top-level `GtkWindow` reporting
   *   `gtk_window_is_active()`, or `nullptr` when none is active.
   * - Android: ⚠️ Partial - Returns the registered window reporting
   *   `IsFocused() == true`, or `nullptr`.
   * - iOS: ✅ Fully supported - Returns the key `UIWindow` (`isKeyWindow == YES`),
   *   or `nullptr` when none is key.
   * - OpenHarmony: ✅ Supported - Returns the focused attached window, or
   *   `nullptr` (without falling back to the primary window).
   */
  std::shared_ptr<Window> GetFocused() const;

  /**
   * @brief Gets the application's native key window on platforms that define one.
   *
   * On platforms where `Window::IsKeyWindowSupported()` is false, this method
   * always returns `nullptr` rather than aliasing `GetFocused()` or `GetCurrent()`.
   * This query is strictly read-only and never activates the application or
   * steals focus.
   *
   * @return Shared pointer to the native key Window, or `nullptr` when no window
   *         is key or when key windows are unsupported on this platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns the non-closed AppKit `keyWindow`, or `nullptr`.
   * - Windows: ❌ Not supported - Always returns `nullptr`.
   * - Linux: ❌ Not supported - Always returns `nullptr`.
   * - Android: ❌ Not supported - Always returns `nullptr`.
   * - iOS: ✅ Fully supported - Returns the key `UIWindow` (`isKeyWindow == YES`), or `nullptr`.
   * - OpenHarmony: ❌ Not supported - Always returns `nullptr`.
   */
  std::shared_ptr<Window> GetKeyWindow() const;

  /**
   * @brief Gets the application's native main window on platforms that define one.
   *
   * On macOS, returns the AppKit `mainWindow` (which remains the document window
   * even while a floating/non-activating panel holds key focus). Distinct from
   * `Application::GetPrimaryWindow()` and `GetFocused()`. On platforms where
   * `Window::IsMainWindowSupported()` is false, always returns `nullptr` rather
   * than fabricating a fallback. This query is strictly read-only and never
   * activates the application or steals focus.
   *
   * @return Shared pointer to the native main Window, or `nullptr` when no window
   *         is main or when main windows are unsupported on this platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns the non-closed AppKit `mainWindow`, or `nullptr`.
   * - Windows: ❌ Not supported - Always returns `nullptr`.
   * - Linux: ❌ Not supported - Always returns `nullptr`.
   * - Android: ❌ Not supported - Always returns `nullptr`.
   * - iOS: ❌ Not supported - Always returns `nullptr`.
   * - OpenHarmony: ❌ Not supported - Always returns `nullptr`.
   */
  std::shared_ptr<Window> GetMainWindow() const;

  /**
   * @brief Get this application's topmost window at a screen point
   *
   * Hit-tests the window stack from front to back and returns the first
   * visible window that contains @p point. If the frontmost window there
   * belongs to another application, the point is considered covered and
   * nullptr is returned. This is the query a drag-and-drop or tear-off
   * gesture needs to find the window under the cursor, typically with the
   * window being dragged excluded.
   *
   * @param point Screen coordinates, as returned by Window::GetPosition().
   * @param excluded_window_id A window to look through, such as the window
   *        being dragged; pass 0 to exclude nothing.
   * @return The window, or nullptr if no window of this application is
   *         frontmost at @p point.
   *
   * @note On Wayland other applications' windows are not visible to the
   *       process, and the stacking order of this application's own windows
   *       is approximated with the focused window first.
   *       OHOS sees only attached process windows. Workers wait for the public
   *       SDK's current visible-window stack. UI callers submit a nonblocking
   *       refresh and use the last completed stack; before the first successful
   *       result, observed show/focus order is used. SDK failure retains the last
   *       completed order (or that initial fallback). Other applications are not
   *       tested. Unattached SDK windows are not in this host's lookup registry.
   *
   * @code
   * auto session_window = session.GetWindowId();
   * auto target = WindowManager::GetInstance().GetWindowAtPoint(cursor, session_window);
   * if (target && target->GetId() == main_window_id) {
   *     // highlight the drop zone
   * }
   * @endcode
   */
  std::shared_ptr<Window> GetWindowAtPoint(Point point, WindowId excluded_window_id);

  /**
   * Hooks invoked before native window show/hide operations (e.g., via swizzling).
   * These are declarations only; platform implementations can register and invoke them.
   */
  using WindowWillShowHook = std::function<void(WindowId)>;
  using WindowWillHideHook = std::function<void(WindowId)>;

  /**
   * @brief Sets or clears the hook invoked before a native window is shown.
   * @param hook Callback receiving the target WindowId, or std::nullopt to clear.
   */
  void SetWillShowHook(std::optional<WindowWillShowHook> hook);

  /**
   * @brief Sets or clears the hook invoked before a native window is hidden.
   * @param hook Callback receiving the target WindowId, or std::nullopt to clear.
   */
  void SetWillHideHook(std::optional<WindowWillHideHook> hook);

  /**
   * @brief Checks whether a will-show hook is currently registered.
   * @return true if a will-show hook is set, false otherwise.
   */
  bool HasWillShowHook() const;

  /**
   * @brief Checks whether a will-hide hook is currently registered.
   * @return true if a will-hide hook is set, false otherwise.
   */
  bool HasWillHideHook() const;

  /**
   * @brief Invokes the registered will-show hook for a window, if any.
   *
   * Called by the platform layer before the native show operation runs.
   * @param id The WindowId of the window about to be shown.
   */
  void HandleWillShow(WindowId id);

  /**
   * @brief Invokes the registered will-hide hook for a window, if any.
   *
   * Called by the platform layer before the native hide operation runs.
   * @param id The WindowId of the window about to be hidden.
   */
  void HandleWillHide(WindowId id);

  /**
   * @brief Calls the platform's original show implementation for a window,
   *        bypassing swizzled hook paths.
   * @param id The WindowId of the window to show.
   * @return true if successfully invoked, false on unsupported platforms or failure.
   */
  bool CallOriginalShow(WindowId id);

  /**
   * @brief Calls the platform's original hide implementation for a window,
   *        bypassing swizzled hook paths.
   * @param id The WindowId of the window to hide.
   * @return true if successfully invoked, false on unsupported platforms or failure.
   */
  bool CallOriginalHide(WindowId id);

 protected:
  /**
   * @brief Called when the first listener is added.
   *
   * Subclasses can override this to start platform-specific event monitoring.
   * This is called automatically by the EventEmitter when transitioning from
   * 0 to 1+ listeners.
   */
  void StartEventListening() override;

  /**
   * @brief Called when the last listener is removed.
   *
   * Subclasses can override this to stop platform-specific event monitoring.
   * This is called automatically by the EventEmitter when transitioning from
   * 1+ to 0 listeners.
   */
  void StopEventListening() override;

 private:
  /**
   * @brief Private constructor to enforce singleton pattern
   *
   * Initializes the WindowManager instance, sets up platform-specific
   * event monitoring, and prepares the internal data structures.
   * This constructor is private to prevent direct instantiation.
   */
  WindowManager();

  // Prevent copy construction and assignment to maintain singleton property
  WindowManager(const WindowManager&) = delete;
  WindowManager& operator=(const WindowManager&) = delete;
  WindowManager(WindowManager&&) = delete;
  WindowManager& operator=(WindowManager&&) = delete;

  /**
   * @brief Platform-specific implementation details
   *
   * Uses the PIMPL (Pointer to Implementation) idiom to hide platform-specific
   * details and reduce compilation dependencies.
   */
  class Impl;
  std::unique_ptr<Impl> pimpl_;

  // Window instances are tracked by WindowRegistry (see window_registry.h)

  /**
   * @brief Internal method to dispatch window events
   *
   * Processes window events received from the platform and dispatches them
   * to registered event listeners. This method is called by the platform-specific
   * event monitoring system.
   *
   * @param event The window event to dispatch
   */
  void DispatchWindowEvent(const WindowEvent& event);
};

}  // namespace nativeapi
