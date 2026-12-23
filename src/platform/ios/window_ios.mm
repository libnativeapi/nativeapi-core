#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <string>
#include "../../window.h"
#include "../../window_manager.h"

namespace nativeapi {

class Window::Impl {
 public:
  explicit Impl(UIWindow* window) : ui_window_(window) {}
  UIWindow* ui_window_;
};

Window::Window() : pimpl_(std::make_unique<Impl>(nil)) {}

Window::Window(void* window) : pimpl_(std::make_unique<Impl>((__bridge UIWindow*)window)) {}

Window::~Window() {
  ShutdownEmitter();
}

WindowId Window::GetId() const {
  if (!pimpl_->ui_window_)
    return IdAllocator::kInvalidId;

  // Use void* as the key to avoid hashing issues for ObjC pointers with libc++ on iOS.
  static std::unordered_map<void*, WindowId> window_id_map;
  static std::mutex map_mutex;

  std::lock_guard<std::mutex> lock(map_mutex);
  void* key = (__bridge void*)pimpl_->ui_window_;
  auto it = window_id_map.find(key);
  if (it != window_id_map.end())
    return it->second;

  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId)
    window_id_map[key] = new_id;
  return new_id;
}

void Window::Focus() {
  if (pimpl_->ui_window_)
    [pimpl_->ui_window_ makeKeyWindow];
}

void Window::Blur() {
  if (pimpl_->ui_window_)
    [pimpl_->ui_window_ resignKeyWindow];
}

bool Window::IsFocused() const {
  return pimpl_->ui_window_ && [pimpl_->ui_window_ isKeyWindow];
}

void Window::Show() {
  if (pimpl_->ui_window_) {
    pimpl_->ui_window_.hidden = NO;
    [pimpl_->ui_window_ makeKeyAndVisible];
  }
}

void Window::ShowInactive() {
  if (pimpl_->ui_window_)
    Show();
}

void Window::Hide() {
  if (pimpl_->ui_window_)
    pimpl_->ui_window_.hidden = YES;
}

bool Window::IsVisible() const {
  return pimpl_->ui_window_ && !pimpl_->ui_window_.hidden;
}

void Window::Minimize() {}

void Window::Restore() {
  if (pimpl_->ui_window_)
    [pimpl_->ui_window_ makeKeyAndVisible];
}

bool Window::IsMinimized() const { return false; }

void Window::SetFullScreen(bool is_full_screen) {
  if (pimpl_->ui_window_) {
    if (UIViewController* rootVC = pimpl_->ui_window_.rootViewController) {
      rootVC.modalPresentationStyle =
          is_full_screen ? UIModalPresentationFullScreen : UIModalPresentationPageSheet;
    }
  }
}

bool Window::IsFullScreen() const {
  if (!pimpl_->ui_window_)
    return false;
  UIViewController* rootVC = pimpl_->ui_window_.rootViewController;
  return rootVC && rootVC.modalPresentationStyle == UIModalPresentationFullScreen;
}

void Window::SetBounds(Rectangle bounds) {
  if (pimpl_->ui_window_)
    pimpl_->ui_window_.frame = CGRectMake(bounds.x, bounds.y, bounds.width, bounds.height);
}

Rectangle Window::GetBounds() const {
  if (!pimpl_->ui_window_)
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return Rectangle{static_cast<double>(frame.origin.x), static_cast<double>(frame.origin.y),
                   static_cast<double>(frame.size.width), static_cast<double>(frame.size.height)};
}

void Window::SetSize(Size size, bool animate) {
  if (!pimpl_->ui_window_)
    return;
  CGRect frame = pimpl_->ui_window_.frame;
  frame.size.width = size.width;
  frame.size.height = size.height;
  if (animate) {
    [UIView animateWithDuration:0.3
                     animations:^{
                       pimpl_->ui_window_.frame = frame;
                     }];
  } else {
    pimpl_->ui_window_.frame = frame;
  }
}

Size Window::GetSize() const {
  if (!pimpl_->ui_window_)
    return Size{0.0, 0.0};
  CGSize size = pimpl_->ui_window_.frame.size;
  return Size{static_cast<double>(size.width), static_cast<double>(size.height)};
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->ui_window_)
    return {0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return {static_cast<double>(frame.origin.x) + client_point.x,
          static_cast<double>(frame.origin.y) + client_point.y};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->ui_window_)
    return {0.0, 0.0};
  CGRect frame = pimpl_->ui_window_.frame;
  return {screen_point.x - static_cast<double>(frame.origin.x),
          screen_point.y - static_cast<double>(frame.origin.y)};
}

void Window::SetPosition(Point point) {
  if (!pimpl_->ui_window_)
    return;
  CGRect frame = pimpl_->ui_window_.frame;
  frame.origin.x = point.x;
  frame.origin.y = point.y;
  pimpl_->ui_window_.frame = frame;
}

Point Window::GetPosition() const {
  if (!pimpl_->ui_window_)
    return Point{0, 0};
  CGPoint origin = pimpl_->ui_window_.frame.origin;
  return Point{static_cast<double>(origin.x), static_cast<double>(origin.y)};
}

void Window::Center() {
  if (!pimpl_->ui_window_)
    return;
  UIScreen* screen = pimpl_->ui_window_.screen ?: [UIScreen mainScreen];
  CGRect screenBounds = screen.bounds;
  CGRect windowFrame = pimpl_->ui_window_.frame;
  windowFrame.origin.x = (screenBounds.size.width - windowFrame.size.width) / 2.0;
  windowFrame.origin.y = (screenBounds.size.height - windowFrame.size.height) / 2.0;
  pimpl_->ui_window_.frame = windowFrame;
}

void Window::SetTitle(std::string title) {
  if (pimpl_->ui_window_) {
    if (UIViewController* rootVC = pimpl_->ui_window_.rootViewController)
      rootVC.title = [NSString stringWithUTF8String:title.c_str()];
  }
}

std::string Window::GetTitle() const {
  if (!pimpl_->ui_window_)
    return "";
  UIViewController* rootVC = pimpl_->ui_window_.rootViewController;
  return (rootVC && rootVC.title) ? std::string([rootVC.title UTF8String]) : "";
}

void Window::SetOpacity(float opacity) {
  if (pimpl_->ui_window_)
    pimpl_->ui_window_.alpha = opacity;
}

float Window::GetOpacity() const {
  return pimpl_->ui_window_ ? pimpl_->ui_window_.alpha : 1.0f;
}

void* Window::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ui_window_;
}

#define NATIVEAPI_WINDOW_HAS_SHADOW_DEFAULT true
#define NATIVEAPI_WINDOW_CUSTOM_OPACITY
#include "../shared/stubs/window_desktop_noop.inl"

}  // namespace nativeapi
