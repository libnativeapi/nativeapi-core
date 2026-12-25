#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>

#include "haptics.h"

namespace nativeapi {

namespace haptics_internal {

inline double ClampIntensity(double intensity) {
  if (std::isnan(intensity) || intensity <= 0.0) {
    return 0.0;
  }
  if (intensity >= 1.0) {
    return 1.0;
  }
  return intensity;
}

inline int32_t IntensityToAndroidAmplitude(double intensity) {
  const double clamped = ClampIntensity(intensity);
  const int32_t amplitude = static_cast<int32_t>(std::lround(clamped * 255.0));
  return std::clamp(amplitude, 1, 255);
}

}  // namespace haptics_internal

class Haptics::Impl {
 public:
  Impl();
  ~Impl();

  void Prepare();
  bool Impact(HapticImpactStyle style);
  bool Notify(HapticNotificationType type);
  bool SelectionChanged();
  bool Vibrate(int64_t duration_ms, double intensity);
  void Cancel();

 private:
  struct Platform;
  std::unique_ptr<Platform> platform_;
};

}  // namespace nativeapi
