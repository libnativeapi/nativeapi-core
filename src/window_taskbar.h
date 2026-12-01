#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/id_allocator.h"

namespace nativeapi {

class Image;
class Window;
class WindowTaskbar;

/**
 * @typedef TaskbarThumbnailButtonId
 * @brief Unique identifier for a taskbar thumbnail toolbar button.
 */
typedef IdAllocator::IdType TaskbarThumbnailButtonId;

/**
 * @brief Progress indicator state shown on a window's taskbar button.
 * @see WindowTaskbar::SetProgressState() for platform availability.
 */
enum class TaskbarProgressState {
  /** No progress indicator is shown. */
  None,
  /** Busy / marquee progress indicator without a determinate value. */
  Indeterminate,
  /** Normal progress indicator (green on Windows). */
  Normal,
  /** Paused progress indicator (yellow on Windows). */
  Paused,
  /** Error progress indicator (red on Windows). */
  Error
};

/**
 * @brief Visual target to flash when requesting user attention.
 * @see WindowTaskbar::StartFlashing() for platform availability.
 */
enum class TaskbarFlashTarget {
  /** Flash both the window caption (title bar) and the taskbar button. */
  All,
  /** Flash only the window caption (title bar). */
  Caption,
  /** Flash only the taskbar button. */
  Taskbar
};

/**
 * @brief Configuration for WindowTaskbar::StartFlashing().
 *
 * Defaults flash both the window caption and taskbar button continuously at the
 * system blink rate until the window comes to the foreground.
 */
struct TaskbarFlashOptions {
  /** Which parts of the window to flash. */
  TaskbarFlashTarget target = TaskbarFlashTarget::All;
  /** Number of flashes; 0 flashes continuously until stopped or focused. */
  int count = 0;
  /** Flash interval in milliseconds; 0 uses the system default blink rate. */
  int timeout_ms = 0;
  /** Automatically stop flashing when the window comes to the foreground. */
  bool stop_on_foreground = true;
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

/**
 * @brief Base class for all window taskbar events.
 */
class TaskbarEvent : public Event {
 public:
  virtual ~TaskbarEvent() = default;
  std::string GetTypeName() const override { return "TaskbarEvent"; }
};

/**
 * @brief Event emitted when a taskbar thumbnail toolbar button is clicked.
 *
 * Emitted asynchronously on the UI thread to both the clicked
 * TaskbarThumbnailButton and its owning WindowTaskbar.
 */
class TaskbarThumbnailButtonClickedEvent : public TaskbarEvent {
 public:
  explicit TaskbarThumbnailButtonClickedEvent(TaskbarThumbnailButtonId button_id)
      : button_id_(button_id) {}

  /**
   * @brief Gets the ID of the thumbnail toolbar button that was clicked.
   * @return The clicked button's unique TaskbarThumbnailButtonId.
   */
  TaskbarThumbnailButtonId GetButtonId() const { return button_id_; }

  std::string GetTypeName() const override {
    return "TaskbarThumbnailButtonClickedEvent";
  }

 private:
  TaskbarThumbnailButtonId button_id_;
};

// ---------------------------------------------------------------------------
// TaskbarThumbnailButton
// ---------------------------------------------------------------------------

/**
 * @brief An interactive button shown in a window's taskbar thumbnail preview.
 *
 * Mirrors MenuItem in lifecycle and event handling: create a button, configure
 * its icon, tooltip, and behavior flags, subscribe to
 * TaskbarThumbnailButtonClickedEvent, and add it to a WindowTaskbar (up to 7
 * buttons per window on Windows). Mutating properties while attached
 * immediately updates the native thumbnail toolbar.
 *
 * A button can be attached to at most one WindowTaskbar at a time.
 *
 * @code
 * auto play = std::make_shared<TaskbarThumbnailButton>(
 *     Image::FromFile("play.png"), "Play");
 * play->AddListener<TaskbarThumbnailButtonClickedEvent>(
 *     [](const TaskbarThumbnailButtonClickedEvent&) {
 *       // Handle click
 *     });
 * if (auto taskbar = window->GetTaskbar()) {
 *   taskbar->AddThumbnailButton(play);
 * }
 * @endcode
 */
class TaskbarThumbnailButton : public EventEmitter<TaskbarEvent> {
 public:
  /**
   * @brief Creates a thumbnail toolbar button.
   * @param icon Button icon, or nullptr for no icon.
   * @param tooltip Hover tooltip text (truncated to 259 UTF-16 code units on Windows).
   */
  explicit TaskbarThumbnailButton(std::shared_ptr<Image> icon = nullptr,
                                  const std::string& tooltip = "");
  virtual ~TaskbarThumbnailButton();

  TaskbarThumbnailButton(const TaskbarThumbnailButton&) = delete;
  TaskbarThumbnailButton& operator=(const TaskbarThumbnailButton&) = delete;
  TaskbarThumbnailButton(TaskbarThumbnailButton&&) = delete;
  TaskbarThumbnailButton& operator=(TaskbarThumbnailButton&&) = delete;

  /**
   * @brief Gets the unique identifier for this button.
   * @return The button's TaskbarThumbnailButtonId.
   */
  TaskbarThumbnailButtonId GetId() const;

  /**
   * @brief Sets the button icon, or nullptr to clear it.
   * @param icon Image to display, or nullptr.
   */
  void SetIcon(std::shared_ptr<Image> icon);

  /**
   * @brief Gets the current button icon, or nullptr if unset.
   * @return The button's icon image, or nullptr.
   */
  std::shared_ptr<Image> GetIcon() const;

  /**
   * @brief Sets the tooltip displayed when hovering over this button.
   * @param tooltip Tooltip text (UTF-8).
   */
  void SetTooltip(const std::string& tooltip);

  /**
   * @brief Gets the button's tooltip text.
   * @return The current tooltip text.
   */
  std::string GetTooltip() const;

  /**
   * @brief Sets whether the button is enabled and clickable.
   * @param is_enabled true to enable, false to disable (THBF_DISABLED). Default: true.
   */
  void SetEnabled(bool is_enabled);

  /**
   * @brief Checks if the button is enabled.
   * @return true if enabled, false if disabled.
   */
  bool IsEnabled() const;

  /**
   * @brief Sets whether the button is visible in the thumbnail toolbar.
   * @param is_visible true to show, false to hide (THBF_HIDDEN). Default: true.
   */
  void SetVisible(bool is_visible);

  /**
   * @brief Checks if the button is visible.
   * @return true if visible, false if hidden.
   */
  bool IsVisible() const;

  /**
   * @brief Sets whether the button responds to clicks and hover highlights.
   * @param is_interactive true for normal buttons, false for static status
   *        indicators (THBF_NONINTERACTIVE). Default: true.
   */
  void SetInteractive(bool is_interactive);

  /**
   * @brief Checks if the button is interactive.
   * @return true if interactive, false otherwise.
   */
  bool IsInteractive() const;

  /**
   * @brief Sets whether the system draws the default button border/background.
   * @param has_background true for default chrome, false for icon-only
   *        (THBF_NOBACKGROUND). Default: true.
   */
  void SetHasBackground(bool has_background);

  /**
   * @brief Checks if the button draws a background border.
   * @return true if the button draws a background border, false otherwise.
   */
  bool HasBackground() const;

  /**
   * @brief Sets whether clicking this button dismisses the thumbnail preview.
   * @param is_dismiss_on_click true to dismiss the preview on click
   *        (THBF_DISMISSONCLICK), false to keep it open. Default: false.
   */
  void SetDismissOnClick(bool is_dismiss_on_click);

  /**
   * @brief Checks if clicking this button dismisses the thumbnail preview.
   * @return true if clicking dismisses the preview, false otherwise.
   */
  bool IsDismissOnClick() const;

 protected:
  using EventEmitter<TaskbarEvent>::Emit;
  using EventEmitter<TaskbarEvent>::EmitAsync;

 private:
  friend class WindowTaskbar;
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

// ---------------------------------------------------------------------------
// WindowTaskbar
// ---------------------------------------------------------------------------

/**
 * @brief Controls a window's representation on the operating system taskbar.
 *
 * Obtained via Window::GetTaskbar(). On Windows, wraps ITaskbarList3 and
 * FlashWindowEx for the owning top-level HWND and automatically replays
 * configured state when the taskbar button is created, recreated after hiding,
 * or restored after Explorer restarts.
 *
 * @code
 * if (WindowTaskbar::IsSupported()) {
 *   auto taskbar = window->GetTaskbar();
 *   taskbar->SetProgressState(TaskbarProgressState::Normal);
 *   taskbar->SetProgressValue(0.5);
 * }
 * @endcode
 */
class WindowTaskbar : public EventEmitter<TaskbarEvent> {
 public:
  /**
   * @brief Checks whether per-window taskbar customization is supported here.
   * @return true on Windows with a running taskbar shell, false elsewhere.
   */
  static bool IsSupported();

  /**
   * @brief Gets the maximum number of thumbnail toolbar buttons supported.
   * @return 7 on Windows, 0 on unsupported platforms.
   */
  static size_t GetMaxThumbnailButtonCount();

  virtual ~WindowTaskbar();

  WindowTaskbar(const WindowTaskbar&) = delete;
  WindowTaskbar& operator=(const WindowTaskbar&) = delete;
  WindowTaskbar(WindowTaskbar&&) = delete;
  WindowTaskbar& operator=(WindowTaskbar&&) = delete;

  // === Progress ===

  /**
   * @brief Sets the taskbar progress indicator state.
   *
   * Switching between Normal, Paused, and Error preserves the last progress
   * value set via SetProgressValue(). On Windows, this shares the primary
   * window's taskbar progress indicator with Application::SetProgressBar();
   * the most recent call wins.
   *
   * @param state Desired progress state; TaskbarProgressState::None hides it.
   * @return true if applied or recorded for taskbar creation; false if
   *         unsupported, invalid enum value, or the native window is gone.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false (use Application::SetProgressBar).
   * - Windows: ✅ Fully supported - ITaskbarList3::SetProgressState.
   * - Linux: ❌ Not supported - Always returns false (use Application::SetProgressBar).
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool SetProgressState(TaskbarProgressState state);

  /**
   * @brief Gets the current taskbar progress state.
   * @return The active state, or TaskbarProgressState::None when unset,
   *         unsupported, or the native window is gone.
   * @see SetProgressState() for platform availability.
   */
  TaskbarProgressState GetProgressState() const;

  /**
   * @brief Sets the determinate progress fraction in the range 0.0 to 1.0.
   *
   * If the current state is None or Indeterminate, promotes the state to
   * Normal. If the current state is Paused or Error, updates the value while
   * preserving that state.
   *
   * @param progress Finite value in the range 0.0 to 1.0. Non-finite or
   *        out-of-range values return false without changing state.
   * @return true if applied; false if invalid, unsupported, or the native
   *         window is gone.
   * @see SetProgressState() for platform availability.
   */
  bool SetProgressValue(double progress);

  /**
   * @brief Gets the last progress fraction set via SetProgressValue().
   * @return Value in the range 0.0 to 1.0, or 0.0 when unset, unsupported, or
   *         the native window is gone.
   * @see SetProgressState() for platform availability.
   */
  double GetProgressValue() const;

  // === Overlay Icon ===

  /**
   * @brief Sets a small overlay badge icon over the window's taskbar button.
   *
   * On Windows, this shares the primary window's overlay slot with
   * Application::SetBadgeLabel(); the most recent call wins. Windows does not
   * display overlay icons when small taskbar buttons are enabled in OS
   * settings, though the call still succeeds.
   *
   * @param icon Image to display (recommended 16x16 at 96 DPI), or nullptr to
   *        remove the overlay icon.
   * @param description Accessibility description read by screen readers.
   *        Ignored when @p icon is nullptr.
   * @return true if applied; false if unsupported, image conversion failed, or
   *         the native window is gone.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false (use Application::SetBadgeLabel).
   * - Windows: ✅ Fully supported - ITaskbarList3::SetOverlayIcon.
   * - Linux: ❌ Not supported - Always returns false (use Application::SetBadgeLabel).
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool SetOverlayIcon(std::shared_ptr<Image> icon,
                      const std::string& description = "");

  /**
   * @brief Gets the current overlay icon, or nullptr if none is set.
   * @return Shared pointer to the overlay Image, or nullptr if unset,
   *         unsupported, or the native window is gone.
   * @see SetOverlayIcon() for platform availability.
   */
  std::shared_ptr<Image> GetOverlayIcon() const;

  /**
   * @brief Gets the accessibility description of the current overlay icon.
   * @return The description text, or empty string if unset or unsupported.
   * @see SetOverlayIcon() for platform availability.
   */
  std::string GetOverlayIconDescription() const;

  // === Thumbnail Preview ===

  /**
   * @brief Sets a custom taskbar thumbnail image, or restores the system default.
   *
   * On Windows, enables DWM iconic thumbnail representation so hovering over
   * the taskbar button displays @p thumbnail (aspect-ratio preserved) while
   * retaining Aero Peek live preview: hovering over the thumbnail captures the
   * live window content when visible, or composites a centered preview from
   * @p thumbnail when minimized. Passing nullptr restores the default system
   * thumbnail and live preview.
   *
   * @param thumbnail Image to display as the taskbar thumbnail, or nullptr to
   *        restore the system default.
   * @return true if applied; false if unsupported, the image cannot be
   *         converted, or the native window is gone.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false.
   * - Windows: ✅ Fully supported - DwmSetIconicThumbnail & DwmSetIconicLivePreviewBitmap.
   * - Linux: ❌ Not supported - Always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool SetThumbnail(std::shared_ptr<Image> thumbnail);

  /**
   * @brief Gets the current custom taskbar thumbnail image, or nullptr if using
   *        the system default.
   * @return Shared pointer to the custom thumbnail Image, or nullptr if unset,
   *         unsupported, or the native window is gone.
   * @see SetThumbnail() for platform availability.
   */
  std::shared_ptr<Image> GetThumbnail() const;

  /**
   * @brief Resets the taskbar thumbnail back to the system default preview.
   *
   * Equivalent to calling SetThumbnail(nullptr).
   *
   * @return true if reset (including when already using the default) on a
   *         supported platform; false if unsupported or the native window is gone.
   * @see SetThumbnail() for platform availability.
   */
  bool ResetThumbnail();

  // === Thumbnail Toolbar ===

  /**
   * @brief Appends a button to the window's thumbnail toolbar.
   *
   * @param button Button to add; must be non-null and not already attached to a
   *        WindowTaskbar.
   * @return true if added; false if null, already attached, at the platform
   *         button limit (7 on Windows), unsupported, or the native window is gone.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false.
   * - Windows: ✅ Fully supported - ITaskbarList3 thumbnail toolbar (max 7).
   * - Linux: ❌ Not supported - Always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool AddThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button);

  /**
   * @brief Inserts a button at the given zero-based index.
   *
   * @param index Insertion position in [0, GetThumbnailButtonCount()].
   * @param button Button to insert; must be non-null and not already attached.
   * @return true if inserted; false if index is out of range, button is null or
   *         already attached, at the platform limit, unsupported, or the native
   *         window is gone.
   * @see AddThumbnailButton() for platform availability.
   */
  bool InsertThumbnailButton(size_t index,
                             std::shared_ptr<TaskbarThumbnailButton> button);

  /**
   * @brief Removes the specified button from the thumbnail toolbar.
   * @param button Button to remove.
   * @return true if the button was found and removed, false otherwise.
   * @see AddThumbnailButton() for platform availability.
   */
  bool RemoveThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button);

  /**
   * @brief Removes the thumbnail button with the given ID.
   * @param button_id Identifier of the button to remove.
   * @return true if a matching button was found and removed, false otherwise.
   * @see AddThumbnailButton() for platform availability.
   */
  bool RemoveThumbnailButtonById(TaskbarThumbnailButtonId button_id);

  /**
   * @brief Removes the thumbnail button at the given zero-based index.
   * @param index Position of the button to remove.
   * @return true if index was valid and the button was removed, false otherwise.
   * @see AddThumbnailButton() for platform availability.
   */
  bool RemoveThumbnailButtonAt(size_t index);

  /**
   * @brief Removes all buttons from the thumbnail toolbar.
   * @see AddThumbnailButton() for platform availability.
   */
  void ClearThumbnailButtons();

  /**
   * @brief Gets the number of buttons currently in the thumbnail toolbar.
   * @return Button count, or 0 when empty, unsupported, or window is gone.
   * @see AddThumbnailButton() for platform availability.
   */
  size_t GetThumbnailButtonCount() const;

  /**
   * @brief Gets the thumbnail button at the given zero-based index.
   * @param index Position in the toolbar.
   * @return Shared pointer to the button, or nullptr if index is out of range.
   * @see AddThumbnailButton() for platform availability.
   */
  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonAt(
      size_t index) const;

  /**
   * @brief Gets the thumbnail button with the given ID.
   * @param button_id Identifier to look up.
   * @return Shared pointer to the button, or nullptr if not found.
   * @see AddThumbnailButton() for platform availability.
   */
  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonById(
      TaskbarThumbnailButtonId button_id) const;

  /**
   * @brief Gets all buttons currently in the thumbnail toolbar in display order.
   * @return Vector of shared pointers to the attached buttons.
   * @see AddThumbnailButton() for platform availability.
   */
  std::vector<std::shared_ptr<TaskbarThumbnailButton>>
  GetAllThumbnailButtons() const;

  // === Attention / Flashing ===

  /**
   * @brief Flashes the window caption and/or taskbar button to draw attention.
   *
   * @param options Flash target, count, interval, and foreground auto-stop policy.
   *        Negative count or timeout_ms, or an invalid target enum, returns false.
   * @return true if the flash request was accepted; false if unsupported,
   *         invalid options, or the native window is gone.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Always returns false.
   * - Windows: ✅ Fully supported - FlashWindowEx.
   * - Linux: ❌ Not supported - Always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   */
  bool StartFlashing(const TaskbarFlashOptions& options);

  /**
   * @brief Stops any ongoing flashing started on this window.
   * @return true if stopped (including when not flashing) on a supported
   *         platform; false if unsupported or the native window is gone.
   * @see StartFlashing() for platform availability.
   */
  bool StopFlashing();

 protected:
  using EventEmitter<TaskbarEvent>::Emit;
  using EventEmitter<TaskbarEvent>::EmitAsync;

 private:
  friend class Window;
  friend class TaskbarThumbnailButton;
  explicit WindowTaskbar(void* native_window);
  void RegisterSelf(const std::shared_ptr<WindowTaskbar>& self);
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
