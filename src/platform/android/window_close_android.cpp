#include "window_close_android.h"

#include <mutex>
#include <unordered_map>

#include "../../window_close_dispatch.h"
#include "android_runtime.h"

namespace nativeapi::android {
namespace {
struct CloseStateMap {
  std::mutex mutex;
  std::unordered_map<WindowId, std::shared_ptr<nativeapi::detail::WindowCloseState>> states;
};

CloseStateMap& States() {
  static auto* map = new CloseStateMap;
  return *map;
}
}  // namespace

void InvalidateWindowCloseState(WindowId id) {
  if (id == IdAllocator::kInvalidId)
    return;
  std::shared_ptr<nativeapi::detail::WindowCloseState> removed;
  {
    auto& map = States();
    std::lock_guard<std::mutex> lock(map.mutex);
    auto it = map.states.find(id);
    if (it != map.states.end()) {
      removed = std::move(it->second);
      map.states.erase(it);
    }
  }
  if (removed) {
    removed->Invalidate();
  }
}
}  // namespace nativeapi::android

namespace nativeapi::detail {

std::shared_ptr<WindowCloseState> GetNativeWindowCloseState(void*, WindowId id) {
  if (id == IdAllocator::kInvalidId)
    return nullptr;
  auto& map = nativeapi::android::States();
  std::lock_guard<std::mutex> lock(map.mutex);
  auto it = map.states.find(id);
  if (it != map.states.end() && it->second && it->second->IsAlive())
    return it->second;
  auto state = WindowCloseState::Create(
      id,
      [](std::function<void()> task) {
        if (!nativeapi::android::IsInitialized() || nativeapi::android::IsMainLooperThread()) {
          task();
          return true;
        }
        return nativeapi::android::Post(std::move(task));
      },
      [] { return true; });
  map.states[id] = state;
  return state;
}

bool RequestNativeWindowClose(void*, WindowId) {
  return false;
}

bool IsNativeWindowCloseSupported() {
  return false;
}

}  // namespace nativeapi::detail

namespace nativeapi {

bool Window::DispatchWindowTask(std::function<void()> task) {
  if (!task)
    return true;
  if (!android::IsInitialized() || android::IsMainLooperThread()) {
    task();
    return true;
  }
  return android::Post(std::move(task));
}

}  // namespace nativeapi
