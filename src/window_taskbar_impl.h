#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "image.h"
#include "window_taskbar.h"

namespace nativeapi {

struct TaskbarThumbnailButtonSnapshot {
  TaskbarThumbnailButtonId id = 0;
  std::shared_ptr<Image> icon;
  std::string tooltip;
  bool enabled = true;
  bool visible = true;
  bool interactive = true;
  bool has_background = true;
  bool dismiss_on_click = false;
};

class TaskbarThumbnailButton::Impl {
 public:
  Impl(std::shared_ptr<Image> icon_value, std::string tooltip_value)
      : id(IdAllocator::Allocate<TaskbarThumbnailButton>()),
        icon(std::move(icon_value)),
        tooltip(std::move(tooltip_value)) {}

  TaskbarThumbnailButtonSnapshot Snapshot() const {
    std::lock_guard<std::mutex> lock(mutex);
    return TaskbarThumbnailButtonSnapshot{
        id, icon, tooltip, enabled, visible, interactive, has_background, dismiss_on_click,
    };
  }

  bool TryAttach(void* owner, std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(mutex);
    if (attached_owner != nullptr) {
      return false;
    }
    attached_owner = owner;
    on_changed = std::move(callback);
    return true;
  }

  void Detach(void* owner) {
    std::lock_guard<std::mutex> lock(mutex);
    if (attached_owner == owner) {
      attached_owner = nullptr;
      on_changed = nullptr;
    }
  }

  void NotifyChanged() {
    std::function<void()> callback;
    {
      std::lock_guard<std::mutex> lock(mutex);
      callback = on_changed;
    }
    if (callback) {
      callback();
    }
  }

  const TaskbarThumbnailButtonId id;
  mutable std::mutex mutex;
  std::shared_ptr<Image> icon;
  std::string tooltip;
  bool enabled = true;
  bool visible = true;
  bool interactive = true;
  bool has_background = true;
  bool dismiss_on_click = false;
  void* attached_owner = nullptr;
  std::function<void()> on_changed;
};

class WindowTaskbar::Impl {
 public:
  explicit Impl(void* native_window_handle);
  ~Impl();

  static bool IsPlatformSupported();
  static size_t GetPlatformMaxThumbnailButtonCount();
  static bool IsNativeWindowValid(void* native_window_handle);

  void RegisterWrapper(const std::shared_ptr<WindowTaskbar>& wrapper);

  bool SetProgressState(TaskbarProgressState state);
  TaskbarProgressState GetProgressState() const;
  bool SetProgressValue(double progress);
  double GetProgressValue() const;

  bool SetOverlayIcon(std::shared_ptr<Image> icon, const std::string& description);
  std::shared_ptr<Image> GetOverlayIcon() const;
  std::string GetOverlayIconDescription() const;

  bool SetThumbnail(std::shared_ptr<Image> thumbnail);
  std::shared_ptr<Image> GetThumbnail() const;
  bool ResetThumbnail();

  bool AddThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button);
  bool InsertThumbnailButton(size_t index, std::shared_ptr<TaskbarThumbnailButton> button);
  bool RemoveThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button);
  bool RemoveThumbnailButtonById(TaskbarThumbnailButtonId button_id);
  bool RemoveThumbnailButtonAt(size_t index);
  void ClearThumbnailButtons();
  size_t GetThumbnailButtonCount() const;
  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonAt(size_t index) const;
  std::shared_ptr<TaskbarThumbnailButton> GetThumbnailButtonById(
      TaskbarThumbnailButtonId button_id) const;
  std::vector<std::shared_ptr<TaskbarThumbnailButton>> GetAllThumbnailButtons() const;

  bool StartFlashing(const TaskbarFlashOptions& options);
  bool StopFlashing();

  static TaskbarThumbnailButton::Impl* GetButtonImpl(TaskbarThumbnailButton& button) {
    return button.pimpl_.get();
  }

  static void EmitButtonClicked(const std::shared_ptr<TaskbarThumbnailButton>& button,
                                TaskbarThumbnailButtonId button_id) {
    if (button) {
      button->EmitAsync<TaskbarThumbnailButtonClickedEvent>(button_id);
    }
  }

  static void EmitTaskbarClicked(const std::shared_ptr<WindowTaskbar>& taskbar,
                                 TaskbarThumbnailButtonId button_id) {
    if (taskbar) {
      taskbar->EmitAsync<TaskbarThumbnailButtonClickedEvent>(button_id);
    }
  }

  void* native_window = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
