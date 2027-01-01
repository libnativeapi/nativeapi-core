#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <functional>
#include <mutex>

#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_registry.h"
#include "ios_runtime.h"

namespace nativeapi::ios {
namespace {
struct IosWindowEventHub {
  std::mutex mutex;
  std::function<void(const WindowEvent&)> sink;
};

IosWindowEventHub& EventHub() {
  static auto* hub = new IosWindowEventHub;
  return *hub;
}
}  // namespace

void SetWindowEventSink(std::function<void(const WindowEvent&)> sink) {
  std::lock_guard<std::mutex> lock(EventHub().mutex);
  EventHub().sink = std::move(sink);
}

void EmitWindowEvent(const WindowEvent& event) {
  std::function<void(const WindowEvent&)> sink;
  {
    std::lock_guard<std::mutex> lock(EventHub().mutex);
    sink = EventHub().sink;
  }
  if (sink) {
    sink(event);
  } else {
    detail::EmitObservedWindowEvent(event);
  }
}
}  // namespace nativeapi::ios

namespace nativeapi {

class WindowManager::Impl {};

WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>()) {}

WindowManager::~WindowManager() {
  ShutdownEmitter();
  StopEventListening();
}

std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  return WindowRegistry::GetInstance().Get(id);
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  return WindowRegistry::GetInstance().GetAll();
}

std::shared_ptr<Window> WindowManager::GetCurrent() {
  for (const auto& window : WindowRegistry::GetInstance().GetAll()) {
    if (window->IsFocused())
      return window;
  }
  __block UIWindow* active = nil;
  if ([NSThread isMainThread]) {
    active = ios::GetActiveKeyWindow();
  } else {
    dispatch_sync(dispatch_get_main_queue(), ^{
      active = ios::GetActiveKeyWindow();
    });
  }
  if (!active)
    return nullptr;
  auto wrapped = std::make_shared<Window>((__bridge void*)active);
  const WindowId id = wrapped->GetId();
  if (id != IdAllocator::kInvalidId) {
    if (auto existing = WindowRegistry::GetInstance().Get(id)) {
      return existing;
    }
    WindowRegistry::GetInstance().Add(id, wrapped);
  }
  return wrapped;
}

std::shared_ptr<Window> WindowManager::GetFocused() const {
  return GetKeyWindow();
}

std::shared_ptr<Window> WindowManager::GetKeyWindow() const {
  for (const auto& window : WindowRegistry::GetInstance().GetAll()) {
    if (window && window->IsKeyWindow())
      return window;
  }
  __block UIWindow* active = nil;
  auto resolve = ^{
    UIWindow* candidate = ios::GetActiveKeyWindow();
    if (candidate && [candidate isKeyWindow]) {
      active = candidate;
    }
  };
  if ([NSThread isMainThread]) {
    resolve();
  } else {
    dispatch_sync(dispatch_get_main_queue(), resolve);
  }
  if (!active)
    return nullptr;
  auto wrapped = std::make_shared<Window>((__bridge void*)active);
  const WindowId id = wrapped->GetId();
  if (id != IdAllocator::kInvalidId) {
    if (auto existing = WindowRegistry::GetInstance().Get(id)) {
      return existing;
    }
    WindowRegistry::GetInstance().Add(id, wrapped);
  }
  return wrapped;
}

std::shared_ptr<Window> WindowManager::GetMainWindow() const {
  return nullptr;
}

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
  for (const auto& window : GetAll()) {
    if (!window || window->GetId() == excluded_window_id || !window->IsVisible())
      continue;
    Rectangle bounds = window->GetBounds();
    if (point.x >= bounds.x && point.y >= bounds.y && point.x < bounds.x + bounds.width &&
        point.y < bounds.y + bounds.height)
      return window;
  }
  return nullptr;
}

void WindowManager::StartEventListening() {
  ios::SetWindowEventSink(
      CreateGuardedCallback<const WindowEvent&>(std::function<void(const WindowEvent&)>(
          [this](const WindowEvent& event) { DispatchWindowEvent(event); })));
}

void WindowManager::StopEventListening() {
  ios::SetWindowEventSink({});
}

#define NATIVEAPI_WINDOW_MANAGER_CUSTOM_CORE
#define NATIVEAPI_WINDOW_MANAGER_CUSTOM_KEY_MAIN
#include "../shared/stubs/window_manager_noop.inl"

}  // namespace nativeapi
