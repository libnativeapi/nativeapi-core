#include <functional>
#include <mutex>

#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_manager.h"
#include "../../window_registry.h"
#include "android_runtime.h"

namespace nativeapi::android {
std::shared_ptr<Window> GetOrCreateActivityWindow();

namespace {
struct AndroidWindowEventHub {
  std::mutex mutex;
  std::function<void(const WindowEvent&)> sink;
};

AndroidWindowEventHub& EventHub() {
  static auto* hub = new AndroidWindowEventHub;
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
    nativeapi::detail::EmitObservedWindowEvent(event);
  }
}
}  // namespace nativeapi::android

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
  auto all = WindowRegistry::GetInstance().GetAll();
  if (!all.empty()) {
    return all.front();
  }
  return android::GetOrCreateActivityWindow();
}

std::shared_ptr<Window> WindowManager::GetFocused() const {
  for (const auto& window : WindowRegistry::GetInstance().GetAll()) {
    if (window && window->IsFocused()) {
      return window;
    }
  }
  auto activity_window = android::GetOrCreateActivityWindow();
  return (activity_window && activity_window->IsFocused()) ? activity_window : nullptr;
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
  android::SetWindowEventSink(
      CreateGuardedCallback<const WindowEvent&>(std::function<void(const WindowEvent&)>(
          [this](const WindowEvent& event) { DispatchWindowEvent(event); })));
}

void WindowManager::StopEventListening() {
  android::SetWindowEventSink({});
}

#define NATIVEAPI_WINDOW_MANAGER_CUSTOM_CORE
#include "../shared/stubs/window_manager_noop.inl"

}  // namespace nativeapi
