#pragma once

#include <memory>
#include <mutex>
#include <unordered_map>

#include "system_colors.h"

namespace nativeapi {

struct SystemColorsInternal {
  using Impl = SystemColors::Impl;
};

namespace detail {

// Internal notifications invoked by Window::SetBrightness() and
// Application::SetBrightness() so observed windows refresh immediately when
// overrides are applied or cleared.
void NotifySystemColorsWindowAppearanceChanged(WindowId window_id);
void NotifySystemColorsApplicationAppearanceChanged();

}  // namespace detail

class SystemColors::Impl {
 public:
  explicit Impl(SystemColors* owner);
  ~Impl();

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  // Shared logic (system_colors.cpp)
  SystemColorsSnapshot GetSystemSnapshot(SystemColorBackend backend);
  SystemColorsSnapshot GetWindowSnapshot(const std::shared_ptr<Window>& window,
                                         SystemColorBackend backend);
  bool ObserveWindow(const std::shared_ptr<Window>& window, SystemColorBackend backend);
  bool UnobserveWindow(WindowId window_id);
  bool IsObservingWindow(WindowId window_id) const;
  bool Refresh(SystemColorChangeReason reason, bool emit_if_changed);
  bool RefreshWindow(const std::shared_ptr<Window>& window,
                     SystemColorBackend backend,
                     SystemColorChangeReason reason,
                     bool emit_if_changed);
  void NotifyPlatformSystemChanged(SystemColorChangeReason reason);
  void NotifyPlatformWindowChanged(WindowId window_id, SystemColorChangeReason reason);
  void NotifyPlatformWindowDestroyed(WindowId window_id);
  void StartListening();
  void StopListening();
  void ShutdownAll();

  // Platform seam (platform/<os>/system_colors_<os>.{mm,cpp})
  static bool IsNativeSupported();
  static bool IsNativeBackendSupported(SystemColorBackend backend);
  static bool IsNativePerWindowAppearanceSupported(SystemColorBackend backend);
  static bool QueryNativeSystemSnapshot(SystemColorBackend backend,
                                        SystemColorsSnapshot& out_snapshot);
  static bool QueryNativeWindowSnapshot(const std::shared_ptr<Window>& window,
                                        SystemColorBackend backend,
                                        SystemColorsSnapshot& out_snapshot);
  void StartNativeSystemListening();
  void StopNativeSystemListening();
  void StartNativeWindowListening(WindowId window_id, const std::shared_ptr<Window>& window);
  void StopNativeWindowListening(WindowId window_id);
  void StopAllNativeWindowListening();

  struct Platform;

  struct ObservedWindow {
    WindowId id = IdAllocator::kInvalidId;
    std::weak_ptr<Window> window;
    SystemColorBackend backend = SystemColorBackend::Auto;
    SystemColorsSnapshot last_snapshot;
    bool has_snapshot = false;
  };

  SystemColors* owner;
  mutable std::mutex mutex;
  bool listening = false;
  bool has_system_snapshot = false;
  SystemColorsSnapshot last_system_snapshot;
  std::unordered_map<WindowId, ObservedWindow> observed_windows;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
