#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <mutex>
#include <string>
#include <vector>

#include "../../display_manager.h"

#if __has_feature(objc_arc)
#define NATIVEAPI_IOS_RETAIN(obj) (obj)
#define NATIVEAPI_IOS_RELEASE(obj) ((void)(obj))
#else
#define NATIVEAPI_IOS_RETAIN(obj) [(obj) retain]
#define NATIVEAPI_IOS_RELEASE(obj) [(obj) release]
#endif

namespace nativeapi {
namespace {

struct IosDisplayListenerState {
  std::mutex mutex;
  std::vector<id> observers;
};

IosDisplayListenerState& DisplayListeners() {
  static IosDisplayListenerState state;
  return state;
}

}  // namespace

DisplayManager::DisplayManager() {
  // Prime the instance cache so the first change notification diffs against
  // the displays present at startup.
  GetAll();
}

DisplayManager::~DisplayManager() {
  ShutdownEmitter();
  StopEventListening();
}

bool DisplayManager::EnumerateNativeDisplays(std::vector<NativeDisplayInfo>& natives) {
  natives.clear();

  @autoreleasepool {
    UIScreen* mainScreen = [UIScreen mainScreen];
    NSArray<UIScreen*>* screens = [UIScreen screens];
    for (UIScreen* screen in screens) {
      // A UIScreen object is stable for as long as the screen stays connected,
      // so its address serves as the identity key.
      natives.push_back({std::to_string(reinterpret_cast<uintptr_t>((__bridge void*)screen)),
                         (__bridge void*)screen, screen == mainScreen});
    }

    if (natives.empty() && mainScreen) {
      natives.push_back({std::to_string(reinterpret_cast<uintptr_t>((__bridge void*)mainScreen)),
                         (__bridge void*)mainScreen, true});
    }
  }

  return true;
}

Point DisplayManager::GetCursorPosition() {
  return Point{0, 0};
}

void DisplayManager::StartEventListening() {
  auto& state = DisplayListeners();
  std::lock_guard<std::mutex> lock(state.mutex);
  if (!state.observers.empty()) {
    return;
  }

  auto on_topology = CreateGuardedCallback<>(std::function<void()>([this]() {
    HandleDisplaysChanged();
  }));
  auto on_mode_changed = CreateGuardedCallback<void*>(std::function<void(void*)>([this](void* raw) {
    std::vector<NativeDisplayInfo> natives;
    if (!EnumerateNativeDisplays(natives)) {
      return;
    }
    auto displays = Reconcile(natives, nullptr, nullptr);
    const std::string key = std::to_string(reinterpret_cast<uintptr_t>(raw));
    for (size_t i = 0; i < natives.size(); ++i) {
      if (natives[i].key == key) {
        Emit<DisplayChangedEvent>(displays[i]);
        return;
      }
    }
    if (auto primary = GetPrimary()) {
      Emit<DisplayChangedEvent>(primary);
    }
  }));

  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  NSOperationQueue* main_queue = [NSOperationQueue mainQueue];

  auto add = [&](NSNotificationName name, void (^block)(NSNotification*)) {
    id token = [center addObserverForName:name object:nil queue:main_queue usingBlock:block];
    if (token) {
      state.observers.push_back(NATIVEAPI_IOS_RETAIN(token));
    }
  };

  add(UIScreenDidConnectNotification, ^(NSNotification*) { on_topology(); });
  add(UIScreenDidDisconnectNotification, ^(NSNotification*) { on_topology(); });
  add(UIScreenModeDidChangeNotification, ^(NSNotification* note) {
    void* raw = (__bridge void*)note.object;
    on_mode_changed(raw);
  });
}

void DisplayManager::StopEventListening() {
  std::vector<id> to_remove;
  {
    auto& state = DisplayListeners();
    std::lock_guard<std::mutex> lock(state.mutex);
    to_remove.swap(state.observers);
  }
  if (to_remove.empty()) {
    return;
  }
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  for (id token : to_remove) {
    [center removeObserver:token];
    NATIVEAPI_IOS_RELEASE(token);
  }
}

}  // namespace nativeapi
