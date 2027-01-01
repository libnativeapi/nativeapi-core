#pragma once

// Internal shared unit-normalization, sampling-rate throttling, and
// background auto-pause state machine for SensorManager.
// Not part of API_HEADERS or the public C ABI.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "application.h"
#include "sensor_manager.h"

namespace nativeapi::detail {

// Standard Earth gravity (m/s^2), matching Android ASENSOR_STANDARD_GRAVITY.
inline constexpr double kStandardGravity = 9.80665;

// Degrees to radians factor (pi / 180).
inline constexpr double kDegToRad = 0.01745329251994329576923690768489;

// Hard 100 Hz cap (10 ms = 10,000,000 ns) enforced in C++ for continuous sensors.
inline constexpr int64_t kMinDispatchIntervalNs = 10'000'000;
inline constexpr int32_t kMinDispatchIntervalUs = 10'000;
inline constexpr uint32_t kMinDispatchIntervalMs = 10;

// Default proximity near threshold in centimeters when max range is unknown or >= 5 cm.
inline constexpr double kDefaultProximityNearThresholdCm = 5.0;

struct SensorVector3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

inline bool IsValidSensorType(SensorType type) {
  switch (type) {
    case SensorType::Accelerometer:
    case SensorType::UserAccelerometer:
    case SensorType::Gyroscope:
    case SensorType::Magnetometer:
    case SensorType::Proximity:
    case SensorType::AmbientLight:
    case SensorType::Barometer:
    case SensorType::StepCounter:
      return true;
    case SensorType::Unknown:
    default:
      return false;
  }
}

inline size_t SensorTypeIndex(SensorType type) {
  return static_cast<size_t>(type);
}

inline constexpr size_t kSensorTypeCount =
    static_cast<size_t>(SensorType::StepCounter) + 1;

// Apple CoreMotion reports acceleration (and userAcceleration) in G units with
// opposite axis sign relative to Android/OpenHarmony: flat face-up on a table
// reads (0, 0, -1.0 G) on iOS and (0, 0, +9.80665 m/s^2) on Android/OHOS.
// Multiplying by -9.80665 normalizes both magnitude and coordinate convention.
inline SensorVector3 NormalizeAppleAccelerationToMetersPerSecondSq(double gx,
                                                                   double gy,
                                                                   double gz) {
  return SensorVector3{-gx * kStandardGravity,
                       -gy * kStandardGravity,
                       -gz * kStandardGravity};
}

// Windows WinRT AccelerometerReading reports G units using the same axis sign
// convention as Apple (flat face-up Z ≈ -1.0 G).
inline SensorVector3 NormalizeWindowsAccelerationToMetersPerSecondSq(double gx,
                                                                     double gy,
                                                                     double gz) {
  return NormalizeAppleAccelerationToMetersPerSecondSq(gx, gy, gz);
}

// Windows WinRT GyrometerReading reports angular velocity in degrees/second.
inline SensorVector3 NormalizeDegreesPerSecToRadPerSec(double dx,
                                                       double dy,
                                                       double dz) {
  return SensorVector3{dx * kDegToRad, dy * kDegToRad, dz * kDegToRad};
}

// Apple CMAltitudeData reports atmospheric pressure in kilopascals (kPa).
// Normalize to hectopascals (hPa / mbar), matching Android/OHOS/Windows.
inline double NormalizeKpaToHpa(double pressure_kpa) {
  return pressure_kpa * 10.0;
}

// Evaluates whether a distance reading in centimeters represents a "near"
// ear/object detection. Uses min(5.0 cm, max_range_cm) when max_range_cm > 0,
// matching standard Android proximity sensor semantics.
inline bool NormalizeProximityNear(double distance_cm, double max_range_cm = -1.0) {
  if (!std::isfinite(distance_cm) || distance_cm < 0.0) {
    return false;
  }
  double threshold = kDefaultProximityNearThresholdCm;
  if (std::isfinite(max_range_cm) && max_range_cm > 0.0 && max_range_cm < threshold) {
    threshold = max_range_cm;
  }
  return distance_cm < threshold;
}

// Evaluates an OpenHarmony OH_SensorEvent_GetData proximity state value.
// Per OH_SensorEvent_GetData semantics, data[0] is a proximity state rather
// than a distance in centimeters: 0.0 indicates "near" and any positive finite
// value indicates "far". Negative or non-finite values are invalid and rejected.
inline bool TryNormalizeOhosProximityNear(double state_value, bool& is_near) {
  if (!std::isfinite(state_value) || state_value < 0.0) {
    return false;
  }
  is_near = (state_value == 0.0);
  return true;
}

inline int64_t SamplingRateToIntervalNs(SensorSamplingRate rate) {
  switch (rate) {
    case SensorSamplingRate::Normal:
      return 200'000'000;  // ~5 Hz
    case SensorSamplingRate::Ui:
      return 60'000'000;   // ~16.7 Hz
    case SensorSamplingRate::Game:
      return 20'000'000;   // 50 Hz
    case SensorSamplingRate::Fastest:
      return kMinDispatchIntervalNs;  // Hard-capped at 100 Hz (10 ms)
  }
  return 60'000'000;
}

inline int32_t SamplingRateToIntervalUs(SensorSamplingRate rate) {
  const int64_t us = SamplingRateToIntervalNs(rate) / 1'000;
  return static_cast<int32_t>(std::max<int64_t>(us, kMinDispatchIntervalUs));
}

inline uint32_t SamplingRateToIntervalMs(SensorSamplingRate rate) {
  const int64_t ms = SamplingRateToIntervalNs(rate) / 1'000'000;
  return static_cast<uint32_t>(std::max<int64_t>(ms, kMinDispatchIntervalMs));
}

inline double SamplingRateToSeconds(SensorSamplingRate rate) {
  return static_cast<double>(SamplingRateToIntervalNs(rate)) / 1e9;
}

// Continuous sensors are throttled by the sampling interval (and capped at 100 Hz).
// Discrete/on-change sensors (Proximity, StepCounter) are never dropped so
// rapid ear-near/ear-far transitions and step increments are preserved.
inline bool IsContinuousThrottledSensor(SensorType type) {
  switch (type) {
    case SensorType::Accelerometer:
    case SensorType::UserAccelerometer:
    case SensorType::Gyroscope:
    case SensorType::Magnetometer:
    case SensorType::AmbientLight:
    case SensorType::Barometer:
      return true;
    case SensorType::Proximity:
    case SensorType::StepCounter:
    case SensorType::Unknown:
    default:
      return false;
  }
}

// All active sensor streams are automatically paused when the application moves
// to Background and resumed when it returns to Active to prevent background
// battery drain and store review rejection.
inline bool IsAutoPausedInBackground(SensorType type) {
  return IsValidSensorType(type);
}

enum class MotionAuthorizationStatus {
  NotDetermined,
  Restricted,
  Denied,
  Authorized,
};

inline bool RequiresIosMotionAuthorization(SensorType type) {
  return type == SensorType::StepCounter || type == SensorType::Barometer;
}

inline bool IsMotionAuthorizationAllowedForStart(MotionAuthorizationStatus status) {
  return status == MotionAuthorizationStatus::NotDetermined ||
         status == MotionAuthorizationStatus::Authorized;
}

inline bool CanStartIosMotionSensor(SensorType type,
                                    bool has_motion_usage_description,
                                    MotionAuthorizationStatus auth_status) {
  if (!RequiresIosMotionAuthorization(type)) {
    return true;
  }
  if (!has_motion_usage_description) {
    return false;
  }
  return IsMotionAuthorizationAllowedForStart(auth_status);
}

inline int64_t SteadyClockNowNs() {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

// Per-sensor dispatch rate limiter enforcing >= max(rate interval, 10 ms)
// for continuous sensors while passing discrete sensors immediately.
class SensorThrottleTable {
 public:
  void Reset(SensorType type) {
    if (!IsValidSensorType(type)) {
      return;
    }
    const size_t idx = SensorTypeIndex(type);
    has_last_[idx] = false;
    last_timestamp_ns_[idx] = 0;
  }

  void ResetAll() {
    has_last_.fill(false);
    last_timestamp_ns_.fill(0);
  }

  // Returns true if an event at `timestamp_ns` for `type` at `rate` should be emitted.
  bool ShouldEmit(SensorType type, SensorSamplingRate rate, int64_t timestamp_ns) {
    if (!IsValidSensorType(type)) {
      return false;
    }
    if (!IsContinuousThrottledSensor(type)) {
      return true;
    }
    const size_t idx = SensorTypeIndex(type);
    const int64_t min_interval_ns =
        std::max(SamplingRateToIntervalNs(rate), kMinDispatchIntervalNs);
    if (!has_last_[idx]) {
      has_last_[idx] = true;
      last_timestamp_ns_[idx] = timestamp_ns;
      return true;
    }
    const int64_t delta = timestamp_ns - last_timestamp_ns_[idx];
    // Allow if clock moved backwards (hardware/source reset) or enough time elapsed.
    if (delta < 0 || delta >= min_interval_ns) {
      last_timestamp_ns_[idx] = timestamp_ns;
      return true;
    }
    return false;
  }

 private:
  std::array<bool, kSensorTypeCount> has_last_{};
  std::array<int64_t, kSensorTypeCount> last_timestamp_ns_{};
};

// Pure state machine coordinating requested sensors, sampling rates, and
// automatic background pause / foreground resume transitions.
class SensorLifecycleController {
 public:
  struct StartDecision {
    bool should_start_hardware = false;
    bool already_requested = false;
    SensorSamplingRate previous_rate = SensorSamplingRate::Ui;
    bool previous_hardware_active = false;
  };

  struct StopDecision {
    bool was_requested = false;
    bool should_stop_hardware = false;
  };

  struct LifecycleTransition {
    std::vector<SensorType> to_pause;
    std::vector<std::pair<SensorType, SensorSamplingRate>> to_resume;
  };

  void SetInitialBackgrounded(bool is_backgrounded) {
    backgrounded_ = is_backgrounded;
  }

  bool IsBackgrounded() const { return backgrounded_; }

  StartDecision BeginStart(SensorType type, SensorSamplingRate rate) {
    StartDecision decision;
    if (!IsValidSensorType(type)) {
      return decision;
    }
    const int key = static_cast<int>(type);
    auto it = active_.find(key);
    if (it != active_.end()) {
      decision.already_requested = true;
      decision.previous_rate = it->second.rate;
      decision.previous_hardware_active = it->second.hardware_active;
      it->second.rate = rate;
      if (backgrounded_ && IsAutoPausedInBackground(type)) {
        it->second.hardware_active = false;
        decision.should_start_hardware = false;
      } else {
        it->second.hardware_active = true;
        decision.should_start_hardware = true;
      }
      return decision;
    }

    SensorEntry entry;
    entry.rate = rate;
    if (backgrounded_ && IsAutoPausedInBackground(type)) {
      entry.hardware_active = false;
      decision.should_start_hardware = false;
    } else {
      entry.hardware_active = true;
      decision.should_start_hardware = true;
    }
    active_.emplace(key, entry);
    return decision;
  }

  void RollbackStart(SensorType type, const StartDecision& decision) {
    if (!IsValidSensorType(type)) {
      return;
    }
    const int key = static_cast<int>(type);
    if (!decision.already_requested) {
      active_.erase(key);
      return;
    }
    auto it = active_.find(key);
    if (it != active_.end()) {
      it->second.rate = decision.previous_rate;
      it->second.hardware_active = decision.previous_hardware_active;
    }
  }

  StopDecision BeginStop(SensorType type) {
    StopDecision decision;
    if (!IsValidSensorType(type)) {
      return decision;
    }
    const int key = static_cast<int>(type);
    auto it = active_.find(key);
    if (it == active_.end()) {
      return decision;
    }
    decision.was_requested = true;
    decision.should_stop_hardware = it->second.hardware_active;
    active_.erase(it);
    return decision;
  }

  std::vector<SensorType> BeginStopAll() {
    std::vector<SensorType> to_stop;
    to_stop.reserve(active_.size());
    for (const auto& kv : active_) {
      if (kv.second.hardware_active) {
        to_stop.push_back(static_cast<SensorType>(kv.first));
      }
    }
    active_.clear();
    return to_stop;
  }

  LifecycleTransition OnLifecyclePhaseChanged(ApplicationLifecyclePhase phase) {
    LifecycleTransition transition;
    if (phase == ApplicationLifecyclePhase::Background) {
      if (backgrounded_) {
        return transition;
      }
      backgrounded_ = true;
      for (auto& kv : active_) {
        const auto type = static_cast<SensorType>(kv.first);
        if (kv.second.hardware_active && IsAutoPausedInBackground(type)) {
          kv.second.hardware_active = false;
          transition.to_pause.push_back(type);
        }
      }
    } else if (phase == ApplicationLifecyclePhase::Active) {
      if (!backgrounded_) {
        return transition;
      }
      backgrounded_ = false;
      for (auto& kv : active_) {
        const auto type = static_cast<SensorType>(kv.first);
        if (!kv.second.hardware_active) {
          kv.second.hardware_active = true;
          transition.to_resume.emplace_back(type, kv.second.rate);
        }
      }
    }
    // ApplicationLifecyclePhase::Inactive preserves current hardware state.
    return transition;
  }

  void MarkResumeFailed(SensorType type) {
    const int key = static_cast<int>(type);
    auto it = active_.find(key);
    if (it != active_.end()) {
      it->second.hardware_active = false;
    }
  }

  bool IsRequested(SensorType type) const {
    if (!IsValidSensorType(type)) {
      return false;
    }
    return active_.find(static_cast<int>(type)) != active_.end();
  }

  bool IsHardwareActive(SensorType type) const {
    if (!IsValidSensorType(type)) {
      return false;
    }
    auto it = active_.find(static_cast<int>(type));
    return it != active_.end() && it->second.hardware_active;
  }

  bool TryGetRate(SensorType type, SensorSamplingRate& out_rate) const {
    if (!IsValidSensorType(type)) {
      return false;
    }
    auto it = active_.find(static_cast<int>(type));
    if (it == active_.end()) {
      return false;
    }
    out_rate = it->second.rate;
    return true;
  }

  size_t RequestedCount() const { return active_.size(); }

 private:
  struct SensorEntry {
    SensorSamplingRate rate = SensorSamplingRate::Ui;
    bool hardware_active = false;
  };

  bool backgrounded_ = false;
  std::unordered_map<int, SensorEntry> active_;
};

}  // namespace nativeapi::detail
