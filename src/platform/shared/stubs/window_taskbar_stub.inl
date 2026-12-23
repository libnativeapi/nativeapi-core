#include "../../../window_taskbar_impl.h"

namespace nativeapi {

struct WindowTaskbar::Impl::Platform {};

WindowTaskbar::Impl::Impl(void* native_window_handle) : native_window(native_window_handle) {}
WindowTaskbar::Impl::~Impl() = default;

bool WindowTaskbar::Impl::IsPlatformSupported() { return false; }
size_t WindowTaskbar::Impl::GetPlatformMaxThumbnailButtonCount() { return 0; }
bool WindowTaskbar::Impl::IsNativeWindowValid(void* native_window_handle) {
  return native_window_handle != nullptr;
}
void WindowTaskbar::Impl::RegisterWrapper(const std::shared_ptr<WindowTaskbar>&) {}

bool WindowTaskbar::Impl::SetProgressState(TaskbarProgressState) { return false; }
TaskbarProgressState WindowTaskbar::Impl::GetProgressState() const {
  return TaskbarProgressState::None;
}
bool WindowTaskbar::Impl::SetProgressValue(double) { return false; }
double WindowTaskbar::Impl::GetProgressValue() const { return 0.0; }

bool WindowTaskbar::Impl::SetOverlayIcon(std::shared_ptr<Image>, const std::string&) {
  return false;
}
std::shared_ptr<Image> WindowTaskbar::Impl::GetOverlayIcon() const { return nullptr; }
std::string WindowTaskbar::Impl::GetOverlayIconDescription() const { return {}; }

bool WindowTaskbar::Impl::SetThumbnail(std::shared_ptr<Image>) { return false; }
std::shared_ptr<Image> WindowTaskbar::Impl::GetThumbnail() const { return nullptr; }
bool WindowTaskbar::Impl::ResetThumbnail() { return false; }

bool WindowTaskbar::Impl::AddThumbnailButton(std::shared_ptr<TaskbarThumbnailButton>) {
  return false;
}
bool WindowTaskbar::Impl::InsertThumbnailButton(size_t, std::shared_ptr<TaskbarThumbnailButton>) {
  return false;
}
bool WindowTaskbar::Impl::RemoveThumbnailButton(std::shared_ptr<TaskbarThumbnailButton>) {
  return false;
}
bool WindowTaskbar::Impl::RemoveThumbnailButtonById(TaskbarThumbnailButtonId) { return false; }
bool WindowTaskbar::Impl::RemoveThumbnailButtonAt(size_t) { return false; }
void WindowTaskbar::Impl::ClearThumbnailButtons() {}
size_t WindowTaskbar::Impl::GetThumbnailButtonCount() const { return 0; }
std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::Impl::GetThumbnailButtonAt(size_t) const {
  return nullptr;
}
std::shared_ptr<TaskbarThumbnailButton> WindowTaskbar::Impl::GetThumbnailButtonById(
    TaskbarThumbnailButtonId) const {
  return nullptr;
}
std::vector<std::shared_ptr<TaskbarThumbnailButton>>
WindowTaskbar::Impl::GetAllThumbnailButtons() const {
  return {};
}

bool WindowTaskbar::Impl::StartFlashing(const TaskbarFlashOptions&) { return false; }
bool WindowTaskbar::Impl::StopFlashing() { return false; }

}  // namespace nativeapi
