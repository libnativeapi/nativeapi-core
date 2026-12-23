#include <android/native_window.h>
#include <iostream>
#include "../../foundation/log.h"
#include "../../window.h"
#include "../../window_manager.h"

namespace nativeapi {

class Window::Impl {
 public:
  explicit Impl(ANativeWindow* window) : native_window_(window) {}
  ANativeWindow* native_window_;
};

Window::Window() : pimpl_(std::make_unique<Impl>(nullptr)) {}

Window::Window(void* window)
    : pimpl_(std::make_unique<Impl>(static_cast<ANativeWindow*>(window))) {}

Window::~Window() {
  ShutdownEmitter();
}

WindowId Window::GetId() const {
  if (!pimpl_->native_window_)
    return IdAllocator::kInvalidId;

  static std::unordered_map<ANativeWindow*, WindowId> window_id_map;
  static std::mutex map_mutex;

  std::lock_guard<std::mutex> lock(map_mutex);
  auto it = window_id_map.find(pimpl_->native_window_);
  if (it != window_id_map.end())
    return it->second;

  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId)
    window_id_map[pimpl_->native_window_] = new_id;
  return new_id;
}

void Window::Focus() {}
void Window::Blur() {}
bool Window::IsFocused() const { return pimpl_->native_window_ != nullptr; }

void Window::Show() {}
void Window::ShowInactive() {
  if (pimpl_->native_window_)
    Show();
}
void Window::Hide() {}
bool Window::IsVisible() const { return pimpl_->native_window_ != nullptr; }

void Window::Minimize() {}
void Window::Restore() {}
bool Window::IsMinimized() const { return false; }

void Window::SetFullScreen(bool) {}
bool Window::IsFullScreen() const { return false; }

void Window::SetBounds(Rectangle) {}

Rectangle Window::GetBounds() const {
  Size size = GetSize();
  return Rectangle{0.0, 0.0, size.width, size.height};
}

void Window::SetSize(Size, bool) {}

Size Window::GetSize() const {
  if (!pimpl_->native_window_)
    return Size{0.0, 0.0};

  int32_t width = ANativeWindow_getWidth(pimpl_->native_window_);
  int32_t height = ANativeWindow_getHeight(pimpl_->native_window_);
  if (width < 0 || height < 0) {
    NATIVEAPI_LOG_WARN("Window", "ANativeWindow_getWidth/Height failed: width="
                                     << width << " height=" << height);
  }
  return Size{static_cast<double>(width), static_cast<double>(height)};
}

Point Window::ClientToScreen(Point client_point) const {
  return pimpl_->native_window_ ? client_point : Point{0.0, 0.0};
}

Point Window::ScreenToClient(Point screen_point) const {
  return pimpl_->native_window_ ? screen_point : Point{0.0, 0.0};
}

void Window::SetPosition(Point) {}
Point Window::GetPosition() const { return Point{0, 0}; }
void Window::Center() {}

void Window::SetTitle(std::string) {}
std::string Window::GetTitle() const { return ""; }

void* Window::GetNativeObjectInternal() const {
  return static_cast<void*>(pimpl_->native_window_);
}

#include "../shared/stubs/window_desktop_noop.inl"

}  // namespace nativeapi
