#include "window_wasi.h"

namespace nativeapi::detail {
std::shared_ptr<WindowCloseState> GetNativeWindowCloseState(void* token, WindowId id) {
  if (reinterpret_cast<uintptr_t>(token) != id)
    return nullptr;
  auto state = wasi::Find(id);
  return state ? state->close : nullptr;
}
bool RequestNativeWindowClose(void* token, WindowId id) {
  auto close = GetNativeWindowCloseState(token, id);
  return close && close->Request([id] { wasi::Destroy(id); });
}
bool IsNativeWindowCloseSupported() {
  return wasi::Host().present != nullptr;
}
}  // namespace nativeapi::detail

namespace nativeapi {
bool Window::DispatchWindowTask(std::function<void()> task) {
  if (!task || !GetId())
    return false;
  task();
  return true;
}
}  // namespace nativeapi
