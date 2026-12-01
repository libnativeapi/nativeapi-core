#include "window_taskbar.h"

#include <cmath>
#include <utility>

#include "window.h"
#include "window_taskbar_impl.h"

namespace nativeapi {

namespace {

bool IsValidProgressState(TaskbarProgressState state) {
  switch (state) {
    case TaskbarProgressState::None:
    case TaskbarProgressState::Indeterminate:
    case TaskbarProgressState::Normal:
    case TaskbarProgressState::Paused:
    case TaskbarProgressState::Error:
      return true;
  }
  return false;
}

bool IsValidFlashTarget(TaskbarFlashTarget target) {
  switch (target) {
    case TaskbarFlashTarget::All:
    case TaskbarFlashTarget::Caption:
    case TaskbarFlashTarget::Taskbar:
      return true;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// TaskbarThumbnailButton
// ---------------------------------------------------------------------------

TaskbarThumbnailButton::TaskbarThumbnailButton(std::shared_ptr<Image> icon,
                                               const std::string& tooltip)
    : pimpl_(std::make_unique<Impl>(std::move(icon), tooltip)) {}

TaskbarThumbnailButton::~TaskbarThumbnailButton() {
  ShutdownEmitter();
}

TaskbarThumbnailButtonId TaskbarThumbnailButton::GetId() const {
  return pimpl_->id;
}

void TaskbarThumbnailButton::SetIcon(std::shared_ptr<Image> icon) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    pimpl_->icon = std::move(icon);
  }
  pimpl_->NotifyChanged();
}

std::shared_ptr<Image> TaskbarThumbnailButton::GetIcon() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->icon;
}

void TaskbarThumbnailButton::SetTooltip(const std::string& tooltip) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    pimpl_->tooltip = tooltip;
  }
  pimpl_->NotifyChanged();
}

std::string TaskbarThumbnailButton::GetTooltip() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->tooltip;
}

void TaskbarThumbnailButton::SetEnabled(bool is_enabled) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (pimpl_->enabled == is_enabled) {
      return;
    }
    pimpl_->enabled = is_enabled;
  }
  pimpl_->NotifyChanged();
}

bool TaskbarThumbnailButton::IsEnabled() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->enabled;
}

void TaskbarThumbnailButton::SetVisible(bool is_visible) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (pimpl_->visible == is_visible) {
      return;
    }
    pimpl_->visible = is_visible;
  }
  pimpl_->NotifyChanged();
}

bool TaskbarThumbnailButton::IsVisible() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->visible;
}

void TaskbarThumbnailButton::SetInteractive(bool is_interactive) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (pimpl_->interactive == is_interactive) {
      return;
    }
    pimpl_->interactive = is_interactive;
  }
  pimpl_->NotifyChanged();
}

bool TaskbarThumbnailButton::IsInteractive() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->interactive;
}

void TaskbarThumbnailButton::SetHasBackground(bool has_background) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (pimpl_->has_background == has_background) {
      return;
    }
    pimpl_->has_background = has_background;
  }
  pimpl_->NotifyChanged();
}

bool TaskbarThumbnailButton::HasBackground() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->has_background;
}

void TaskbarThumbnailButton::SetDismissOnClick(bool is_dismiss_on_click) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (pimpl_->dismiss_on_click == is_dismiss_on_click) {
      return;
    }
    pimpl_->dismiss_on_click = is_dismiss_on_click;
  }
  pimpl_->NotifyChanged();
}

bool TaskbarThumbnailButton::IsDismissOnClick() const {
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->dismiss_on_click;
}

// ---------------------------------------------------------------------------
// WindowTaskbar
// ---------------------------------------------------------------------------

bool WindowTaskbar::IsSupported() {
  return Impl::IsPlatformSupported();
}

size_t WindowTaskbar::GetMaxThumbnailButtonCount() {
  return Impl::GetPlatformMaxThumbnailButtonCount();
}

WindowTaskbar::WindowTaskbar(void* native_window)
    : pimpl_(std::make_unique<Impl>(native_window)) {}

WindowTaskbar::~WindowTaskbar() {
  ShutdownEmitter();
}

void WindowTaskbar::RegisterSelf(const std::shared_ptr<WindowTaskbar>& self) {
  pimpl_->RegisterWrapper(self);
}

bool WindowTaskbar::SetProgressState(TaskbarProgressState state) {
  if (!IsValidProgressState(state)) {
    return false;
  }
  return pimpl_->SetProgressState(state);
}

TaskbarProgressState WindowTaskbar::GetProgressState() const {
  return pimpl_->GetProgressState();
}

bool WindowTaskbar::SetProgressValue(double progress) {
  if (!std::isfinite(progress) || progress < 0.0 || progress > 1.0) {
    return false;
  }
  return pimpl_->SetProgressValue(progress);
}

double WindowTaskbar::GetProgressValue() const {
  return pimpl_->GetProgressValue();
}

bool WindowTaskbar::SetOverlayIcon(std::shared_ptr<Image> icon, const std::string& description) {
  return pimpl_->SetOverlayIcon(std::move(icon), description);
}

std::shared_ptr<Image> WindowTaskbar::GetOverlayIcon() const {
  return pimpl_->GetOverlayIcon();
}

std::string WindowTaskbar::GetOverlayIconDescription() const {
  return pimpl_->GetOverlayIconDescription();
}

bool WindowTaskbar::SetThumbnail(std::shared_ptr<Image> thumbnail) {
  return pimpl_->SetThumbnail(std::move(thumbnail));
}

std::shared_ptr<Image> WindowTaskbar::GetThumbnail() const {
  return pimpl_->GetThumbnail();
}

bool WindowTaskbar::ResetThumbnail() {
  return pimpl_->ResetThumbnail();
}

bool WindowTaskbar::AddThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button) {
  if (!button) {
    return false;
  }
  return pimpl_->AddThumbnailButton(std::move(button));
}

bool WindowTaskbar::InsertThumbnailButton(size_t index,
                                          std::shared_ptr<TaskbarThumbnailButton> button) {
  if (!button) {
    return false;
  }
  return pimpl_->InsertThumbnailButton(index, std::move(button));
}

bool WindowTaskbar::RemoveThumbnailButton(std::shared_ptr<TaskbarThumbnailButton> button) {
  if (!button) {
    return false;
  }
  return pimpl_->RemoveThumbnailButton(std::move(button));
}

bool WindowTaskbar::RemoveThumbnailButtonById(TaskbarThumbnailButtonId button_id) {
  return pimpl_->RemoveThumbnailButtonById(button_id);
}

bool WindowTaskbar::RemoveThumbnailButtonAt(size_t index) {
  return pimpl_->RemoveThumbnailButtonAt(index);
}

void WindowTaskbar::ClearThumbnailButtons() {
  pimpl_->ClearThumbnailButtons();
}

size_t WindowTaskbar::GetThumbnailButtonCount() const {
  return pimpl_->GetThumbnailButtonCount();
}

std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::GetThumbnailButtonAt(size_t index) const {
  return pimpl_->GetThumbnailButtonAt(index);
}

std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::GetThumbnailButtonById(
    TaskbarThumbnailButtonId button_id) const {
  return pimpl_->GetThumbnailButtonById(button_id);
}

std::vector<std::shared_ptr<TaskbarThumbnailButton>> WindowTaskbar::GetAllThumbnailButtons()
    const {
  return pimpl_->GetAllThumbnailButtons();
}

bool WindowTaskbar::StartFlashing(const TaskbarFlashOptions& options) {
  if (!IsValidFlashTarget(options.target) || options.count < 0 || options.timeout_ms < 0) {
    return false;
  }
  return pimpl_->StartFlashing(options);
}

bool WindowTaskbar::StopFlashing() {
  return pimpl_->StopFlashing();
}

// ---------------------------------------------------------------------------
// Window::GetTaskbar
// ---------------------------------------------------------------------------

std::shared_ptr<WindowTaskbar> Window::GetTaskbar() const {
  void* native_window = GetNativeObject();
  if (!native_window || !WindowTaskbar::Impl::IsNativeWindowValid(native_window)) {
    taskbar_.reset();
    return nullptr;
  }
  if (!taskbar_ || taskbar_->pimpl_->native_window != native_window) {
    auto created = std::shared_ptr<WindowTaskbar>(new WindowTaskbar(native_window));
    created->RegisterSelf(created);
    taskbar_ = created;
  }
  return taskbar_;
}

}  // namespace nativeapi
