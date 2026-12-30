#include "../../window_manager.h"
#include "../../window_registry.h"
#include "window_wasi.h"

namespace nativeapi {
class WindowManager::Impl {};
WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>()) {}
WindowManager::~WindowManager() {
  ShutdownEmitter();
}
std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  return WindowRegistry::GetInstance().Get(id);
}
std::shared_ptr<Window> WindowManager::GetCurrent() {
  return Get(wasi::Host().focused);
}
std::shared_ptr<Window> WindowManager::GetFocused() const {
  return WindowRegistry::GetInstance().Get(wasi::Host().focused);
}
std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  std::vector<std::shared_ptr<Window>> result;
  for (const auto& state : wasi::Host().stack)
    if (auto window = Get(state->id))
      result.push_back(window);
  return result;
}
std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded) {
  const auto& stack = wasi::Host().stack;
  for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
    const auto& state = **it;
    if (!state.visible || state.id == excluded)
      continue;
    auto b = state.bounds;
    if (point.x >= b.x && point.y >= b.y && point.x < b.x + b.width && point.y < b.y + b.height)
      return Get(state.id);
  }
  return nullptr;
}
void WindowManager::StartEventListening() {
  wasi::Host().sink =
      CreateGuardedCallback<const WindowEvent&>(std::function<void(const WindowEvent&)>(
          [this](const WindowEvent& event) { DispatchWindowEvent(event); }));
}
void WindowManager::StopEventListening() {
  wasi::Host().sink = {};
}
#define NATIVEAPI_WINDOW_MANAGER_CUSTOM_CORE
#include "../shared/stubs/window_manager_noop.inl"
}  // namespace nativeapi
