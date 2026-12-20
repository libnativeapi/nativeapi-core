#pragma once

#include <array>
#include <memory>
#include <mutex>
#include <vector>

#include "system_typography.h"

namespace nativeapi {

constexpr size_t kControlSizeCount = 5;

inline size_t ControlSizeToIndex(ControlSize size) {
  switch (size) {
    case ControlSize::Regular:
      return 0;
    case ControlSize::Mini:
      return 1;
    case ControlSize::Small:
      return 2;
    case ControlSize::Large:
      return 3;
    case ControlSize::ExtraLarge:
      return 4;
  }
  return 0;
}

struct NativeTypographyData {
  SystemTypographySnapshot snapshot;
  std::array<ControlSizingMetrics, kControlSizeCount> control_sizing;
  std::vector<ControlSize> supported_control_sizes;
};

class SystemTypography::Impl {
 public:
  explicit Impl(SystemTypography* owner);
  ~Impl();

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  // Shared logic (system_typography.cpp)
  void EnsureInitialized();
  SystemTypographySnapshot GetSnapshot();
  ControlSizingMetrics GetControlSizing(ControlSize size);
  std::vector<ControlSize> GetSupportedControlSizes();
  bool Refresh(bool emit_if_changed);
  void NotifyPlatformChanged();
  void StartListening();
  void StopListening();

  // Platform seam (platform/<os>/system_typography_<os>.{mm,cpp})
  static bool IsNativeSupported();
  static bool QueryNativeTypography(NativeTypographyData& out_data);
  void StartNativeListening();
  void StopNativeListening();

  struct Platform;

  SystemTypography* owner;
  mutable std::mutex mutex;
  bool initialized = false;
  bool listening = false;
  NativeTypographyData data;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
