// Shared WindowManager no-op hook & registry methods. Include inside
// `namespace nativeapi { ... }` after `../../window_close_dispatch.h`,
// `../../window_manager.h`, and `../../window_registry.h`.
// Define `NATIVEAPI_WINDOW_MANAGER_CUSTOM_CORE` if the platform provides its
// own Impl, Get/GetAll/GetWindowAtPoint, and Start/StopEventListening.

#ifndef NATIVEAPI_WINDOW_MANAGER_CUSTOM_CORE
class WindowManager::Impl {};
WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>()) { StartEventListening(); }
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
// Windows here do not overlap other applications' windows on a shared
// screen, so a bounds check over this application's windows is enough.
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
void WindowManager::StartEventListening() {}
void WindowManager::StopEventListening() {}
#endif

#ifndef NATIVEAPI_WINDOW_MANAGER_CUSTOM_KEY_MAIN
std::shared_ptr<Window> WindowManager::GetKeyWindow() const { return nullptr; }
std::shared_ptr<Window> WindowManager::GetMainWindow() const { return nullptr; }
#endif

void WindowManager::SetWillShowHook(std::optional<WindowWillShowHook>) {}
void WindowManager::SetWillHideHook(std::optional<WindowWillHideHook>) {}
bool WindowManager::HasWillShowHook() const { return false; }
bool WindowManager::HasWillHideHook() const { return false; }
void WindowManager::HandleWillShow(WindowId) {}
void WindowManager::HandleWillHide(WindowId) {}
bool WindowManager::CallOriginalShow(WindowId) { return false; }
bool WindowManager::CallOriginalHide(WindowId) { return false; }
void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}
