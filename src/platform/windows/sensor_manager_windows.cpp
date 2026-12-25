#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include <windows.h>
#include <combaseapi.h>
#include <roapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Devices.Sensors.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Metadata.h>
// clang-format on

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "../../application.h"
#include "../../foundation/log.h"
#include "../../sensor_manager.h"
#include "../../sensor_manager_helpers.h"

namespace nativeapi {
namespace {

using winrt::Windows::Devices::Sensors::Accelerometer;
using winrt::Windows::Devices::Sensors::AccelerometerReadingChangedEventArgs;
using winrt::Windows::Devices::Sensors::AccelerometerReadingType;
using winrt::Windows::Devices::Sensors::Barometer;
using winrt::Windows::Devices::Sensors::BarometerReadingChangedEventArgs;
using winrt::Windows::Devices::Sensors::Gyrometer;
using winrt::Windows::Devices::Sensors::GyrometerReadingChangedEventArgs;
using winrt::Windows::Devices::Sensors::LightSensor;
using winrt::Windows::Devices::Sensors::LightSensorReadingChangedEventArgs;
using winrt::Windows::Devices::Sensors::Magnetometer;
using winrt::Windows::Devices::Sensors::MagnetometerReadingChangedEventArgs;
using winrt::Windows::Devices::Sensors::Pedometer;
using winrt::Windows::Devices::Sensors::PedometerReadingChangedEventArgs;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::IAsyncOperation;
using winrt::Windows::Foundation::Metadata::ApiInformation;

struct WinRtApartment {
  HRESULT result;
  explicit WinRtApartment(RO_INIT_TYPE type = RO_INIT_MULTITHREADED) : result(E_FAIL) {
    static std::once_flag mta_once;
    static CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
    std::call_once(mta_once, [] { (void)CoIncrementMTAUsage(&mta_cookie); });
    result = RoInitialize(type);
  }
  ~WinRtApartment() {
    if (SUCCEEDED(result)) {
      RoUninitialize();
    }
  }
};

template <typename Sensor>
void ApplyClampedReportInterval(const Sensor& sensor, SensorSamplingRate rate) {
  const uint32_t desired_ms = detail::SamplingRateToIntervalMs(rate);
  const uint32_t min_ms = sensor.MinimumReportInterval();
  sensor.ReportInterval(std::max(desired_ms, min_ms));
}

bool ProbePedometerAvailable() {
  static std::atomic<int> cached{-1};
  int val = cached.load(std::memory_order_acquire);
  if (val >= 0) {
    return val == 1;
  }

  // Never call .get() on an STA thread: probe on a short-lived MTA worker thread.
  std::atomic<bool> found{false};
  try {
    std::thread probe([&found]() {
      try {
        WinRtApartment apartment(RO_INIT_MULTITHREADED);
        if (!ApiInformation::IsTypePresent(L"Windows.Devices.Sensors.Pedometer")) {
          return;
        }
        auto pedometer = Pedometer::GetDefaultAsync().get();
        found.store(pedometer != nullptr, std::memory_order_release);
      } catch (...) {
        found.store(false, std::memory_order_release);
      }
    });
    probe.join();
  } catch (...) {
    found.store(false, std::memory_order_release);
  }

  const bool available = found.load(std::memory_order_acquire);
  cached.store(available ? 1 : 0, std::memory_order_release);
  return available;
}

}  // namespace

class SensorManager::Impl {
 public:
  struct State {
    SensorManager* owner = nullptr;
    std::atomic<bool> alive{true};
    mutable std::mutex mutex;
    detail::SensorLifecycleController lifecycle;
    detail::SensorThrottleTable throttle;
    size_t lifecycle_listener_id = 0;

    std::mutex hardware_mutex;
    Accelerometer accelerometer{nullptr};
    winrt::event_token accelerometer_token{};
    bool accelerometer_subscribed = false;

    Accelerometer linear_accelerometer{nullptr};
    winrt::event_token linear_accelerometer_token{};
    bool linear_accelerometer_subscribed = false;

    Gyrometer gyrometer{nullptr};
    winrt::event_token gyrometer_token{};
    bool gyrometer_subscribed = false;

    Magnetometer magnetometer{nullptr};
    winrt::event_token magnetometer_token{};
    bool magnetometer_subscribed = false;

    LightSensor light_sensor{nullptr};
    winrt::event_token light_sensor_token{};
    bool light_sensor_subscribed = false;

    Barometer barometer{nullptr};
    winrt::event_token barometer_token{};
    bool barometer_subscribed = false;

    Pedometer pedometer{nullptr};
    winrt::event_token pedometer_token{};
    bool pedometer_subscribed = false;
    uint64_t pedometer_gen = 0;
  };

  explicit Impl(SensorManager* owner) : state_(std::make_shared<State>()) {
    state_->owner = owner;
    auto& app = Application::GetInstance();
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->lifecycle.SetInitialBackgrounded(
          app.GetLifecyclePhase() == ApplicationLifecyclePhase::Background);
    }

    std::weak_ptr<State> weak_state = state_;
    state_->lifecycle_listener_id = app.AddListener<ApplicationLifecyclePhaseChangedEvent>(
        [weak_state](const ApplicationLifecyclePhaseChangedEvent& event) {
          auto state = weak_state.lock();
          if (!state || !state->alive.load(std::memory_order_acquire)) {
            return;
          }
          HandleLifecyclePhaseChanged(state, event.GetPhase());
        });
  }

  ~Impl() {
    state_->alive.store(false, std::memory_order_release);
    if (state_->lifecycle_listener_id != 0) {
      Application::GetInstance().RemoveListener(state_->lifecycle_listener_id);
      state_->lifecycle_listener_id = 0;
    }
    StopAllSensors();
  }

  static void EmitVector(const std::shared_ptr<State>& state,
                         SensorType type,
                         double x,
                         double y,
                         double z,
                         int64_t timestamp_ns) {
    if (!state || !state->alive.load(std::memory_order_acquire)) {
      return;
    }
    SensorManager* owner = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      SensorSamplingRate rate = SensorSamplingRate::Ui;
      if (!state->lifecycle.IsHardwareActive(type) || !state->lifecycle.TryGetRate(type, rate)) {
        return;
      }
      if (!state->throttle.ShouldEmit(type, rate, timestamp_ns)) {
        return;
      }
      owner = state->owner;
    }
    if (owner) {
      owner->EmitAsync<SensorVectorEvent>(type, x, y, z, timestamp_ns);
    }
  }

  static void EmitScalar(const std::shared_ptr<State>& state,
                         SensorType type,
                         double value,
                         int64_t timestamp_ns) {
    if (!state || !state->alive.load(std::memory_order_acquire)) {
      return;
    }
    SensorManager* owner = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      SensorSamplingRate rate = SensorSamplingRate::Ui;
      if (!state->lifecycle.IsHardwareActive(type) || !state->lifecycle.TryGetRate(type, rate)) {
        return;
      }
      if (!state->throttle.ShouldEmit(type, rate, timestamp_ns)) {
        return;
      }
      owner = state->owner;
    }
    if (owner) {
      owner->EmitAsync<SensorScalarEvent>(type, value, timestamp_ns);
    }
  }

  bool IsSensorAvailable(SensorType type) const {
    try {
      WinRtApartment apartment;
      switch (type) {
        case SensorType::Accelerometer:
          return Accelerometer::GetDefault() != nullptr;
        case SensorType::UserAccelerometer:
          return Accelerometer::GetDefault(AccelerometerReadingType::Linear) != nullptr;
        case SensorType::Gyroscope:
          return Gyrometer::GetDefault() != nullptr;
        case SensorType::Magnetometer:
          return Magnetometer::GetDefault() != nullptr;
        case SensorType::AmbientLight:
          return LightSensor::GetDefault() != nullptr;
        case SensorType::Barometer:
          return Barometer::GetDefault() != nullptr;
        case SensorType::StepCounter:
          return ProbePedometerAvailable();
        case SensorType::Proximity:
        case SensorType::Unknown:
        default:
          return false;
      }
    } catch (const winrt::hresult_error& e) {
      NATIVEAPI_LOG_WARN("SensorManager",
                         "WinRT sensor probe failed: " << winrt::to_string(e.message()));
      return false;
    } catch (...) {
      return false;
    }
  }

  bool StartSensor(SensorType type, SensorSamplingRate rate) {
    if (!IsSensorAvailable(type)) {
      return false;
    }

    detail::SensorLifecycleController::StartDecision decision;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      decision = state_->lifecycle.BeginStart(type, rate);
      state_->throttle.Reset(type);
    }

    if (!decision.should_start_hardware) {
      return true;
    }

    if (!StartHardwareSensor(state_, type, rate)) {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->lifecycle.RollbackStart(type, decision);
      return false;
    }
    return true;
  }

  bool StopSensor(SensorType type) {
    detail::SensorLifecycleController::StopDecision decision;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      decision = state_->lifecycle.BeginStop(type);
      state_->throttle.Reset(type);
    }
    if (!decision.was_requested) {
      return false;
    }
    if (decision.should_stop_hardware) {
      StopHardwareSensor(state_, type);
    }
    return true;
  }

  void StopAllSensors() {
    std::vector<SensorType> to_stop;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      to_stop = state_->lifecycle.BeginStopAll();
      state_->throttle.ResetAll();
    }
    for (SensorType type : to_stop) {
      StopHardwareSensor(state_, type);
    }
  }

  bool IsSensorActive(SensorType type) const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->lifecycle.IsRequested(type);
  }

  bool SetProximityScreenOffEnabled(bool /*is_enabled*/) { return false; }

  bool IsProximityScreenOffEnabled() const { return false; }

 private:
  static bool StartHardwareSensor(const std::shared_ptr<State>& state,
                                  SensorType type,
                                  SensorSamplingRate rate) {
    try {
      WinRtApartment apartment;
      std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
      std::weak_ptr<State> weak_state = state;

      switch (type) {
        case SensorType::Accelerometer: {
          if (!state->accelerometer) {
            state->accelerometer = Accelerometer::GetDefault();
          }
          if (!state->accelerometer) {
            return false;
          }
          ApplyClampedReportInterval(state->accelerometer, rate);
          if (!state->accelerometer_subscribed) {
            state->accelerometer_token = state->accelerometer.ReadingChanged(
                [weak_state](const Accelerometer&, const AccelerometerReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  const auto v = detail::NormalizeWindowsAccelerationToMetersPerSecondSq(
                      reading.AccelerationX(), reading.AccelerationY(), reading.AccelerationZ());
                  EmitVector(locked, SensorType::Accelerometer, v.x, v.y, v.z,
                             detail::SteadyClockNowNs());
                });
            state->accelerometer_subscribed = true;
          }
          return true;
        }
        case SensorType::UserAccelerometer: {
          if (!state->linear_accelerometer) {
            state->linear_accelerometer =
                Accelerometer::GetDefault(AccelerometerReadingType::Linear);
          }
          if (!state->linear_accelerometer) {
            return false;
          }
          ApplyClampedReportInterval(state->linear_accelerometer, rate);
          if (!state->linear_accelerometer_subscribed) {
            state->linear_accelerometer_token = state->linear_accelerometer.ReadingChanged(
                [weak_state](const Accelerometer&, const AccelerometerReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  const auto v = detail::NormalizeWindowsAccelerationToMetersPerSecondSq(
                      reading.AccelerationX(), reading.AccelerationY(), reading.AccelerationZ());
                  EmitVector(locked, SensorType::UserAccelerometer, v.x, v.y, v.z,
                             detail::SteadyClockNowNs());
                });
            state->linear_accelerometer_subscribed = true;
          }
          return true;
        }
        case SensorType::Gyroscope: {
          if (!state->gyrometer) {
            state->gyrometer = Gyrometer::GetDefault();
          }
          if (!state->gyrometer) {
            return false;
          }
          ApplyClampedReportInterval(state->gyrometer, rate);
          if (!state->gyrometer_subscribed) {
            state->gyrometer_token = state->gyrometer.ReadingChanged(
                [weak_state](const Gyrometer&, const GyrometerReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  const auto v = detail::NormalizeDegreesPerSecToRadPerSec(
                      reading.AngularVelocityX(), reading.AngularVelocityY(),
                      reading.AngularVelocityZ());
                  EmitVector(locked, SensorType::Gyroscope, v.x, v.y, v.z,
                             detail::SteadyClockNowNs());
                });
            state->gyrometer_subscribed = true;
          }
          return true;
        }
        case SensorType::Magnetometer: {
          if (!state->magnetometer) {
            state->magnetometer = Magnetometer::GetDefault();
          }
          if (!state->magnetometer) {
            return false;
          }
          ApplyClampedReportInterval(state->magnetometer, rate);
          if (!state->magnetometer_subscribed) {
            state->magnetometer_token = state->magnetometer.ReadingChanged(
                [weak_state](const Magnetometer&, const MagnetometerReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  EmitVector(locked, SensorType::Magnetometer, reading.MagneticFieldX(),
                             reading.MagneticFieldY(), reading.MagneticFieldZ(),
                             detail::SteadyClockNowNs());
                });
            state->magnetometer_subscribed = true;
          }
          return true;
        }
        case SensorType::AmbientLight: {
          if (!state->light_sensor) {
            state->light_sensor = LightSensor::GetDefault();
          }
          if (!state->light_sensor) {
            return false;
          }
          ApplyClampedReportInterval(state->light_sensor, rate);
          if (!state->light_sensor_subscribed) {
            state->light_sensor_token = state->light_sensor.ReadingChanged(
                [weak_state](const LightSensor&, const LightSensorReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  EmitScalar(locked, SensorType::AmbientLight,
                             static_cast<double>(reading.IlluminanceInLux()),
                             detail::SteadyClockNowNs());
                });
            state->light_sensor_subscribed = true;
          }
          return true;
        }
        case SensorType::Barometer: {
          if (!state->barometer) {
            state->barometer = Barometer::GetDefault();
          }
          if (!state->barometer) {
            return false;
          }
          ApplyClampedReportInterval(state->barometer, rate);
          if (!state->barometer_subscribed) {
            state->barometer_token = state->barometer.ReadingChanged(
                [weak_state](const Barometer&, const BarometerReadingChangedEventArgs& args) {
                  auto locked = weak_state.lock();
                  if (!locked) {
                    return;
                  }
                  auto reading = args.Reading();
                  if (!reading) {
                    return;
                  }
                  EmitScalar(locked, SensorType::Barometer, reading.StationPressureInHectopascals(),
                             detail::SteadyClockNowNs());
                });
            state->barometer_subscribed = true;
          }
          return true;
        }
        case SensorType::StepCounter: {
          if (!ApiInformation::IsTypePresent(L"Windows.Devices.Sensors.Pedometer")) {
            return false;
          }
          const uint64_t gen = ++state->pedometer_gen;
          if (state->pedometer) {
            ApplyClampedReportInterval(state->pedometer, rate);
            if (!state->pedometer_subscribed) {
              state->pedometer_token = state->pedometer.ReadingChanged(
                  [weak_state](const Pedometer&, const PedometerReadingChangedEventArgs& args) {
                    auto locked = weak_state.lock();
                    if (!locked) {
                      return;
                    }
                    auto reading = args.Reading();
                    if (!reading) {
                      return;
                    }
                    EmitScalar(locked, SensorType::StepCounter,
                               static_cast<double>(reading.CumulativeSteps()),
                               detail::SteadyClockNowNs());
                  });
              state->pedometer_subscribed = true;
            }
            return true;
          }

          // Non-blocking WinRT async completion: never call .get() on STA.
          auto async_op = Pedometer::GetDefaultAsync();
          async_op.Completed(
              [weak_state, gen, rate](const IAsyncOperation<Pedometer>& op, AsyncStatus status) {
                if (status != AsyncStatus::Completed) {
                  return;
                }
                auto locked = weak_state.lock();
                if (!locked || !locked->alive.load(std::memory_order_acquire)) {
                  return;
                }
                try {
                  auto pedometer = op.GetResults();
                  if (!pedometer) {
                    return;
                  }
                  std::lock_guard<std::mutex> hw_lock(locked->hardware_mutex);
                  if (locked->pedometer_gen != gen) {
                    return;
                  }
                  bool active = false;
                  {
                    std::lock_guard<std::mutex> lock(locked->mutex);
                    active = locked->lifecycle.IsHardwareActive(SensorType::StepCounter);
                  }
                  if (!active) {
                    return;
                  }
                  locked->pedometer = pedometer;
                  ApplyClampedReportInterval(locked->pedometer, rate);
                  if (!locked->pedometer_subscribed) {
                    locked->pedometer_token = locked->pedometer.ReadingChanged(
                        [weak_state](const Pedometer&,
                                     const PedometerReadingChangedEventArgs& args) {
                          auto inner = weak_state.lock();
                          if (!inner) {
                            return;
                          }
                          auto reading = args.Reading();
                          if (!reading) {
                            return;
                          }
                          EmitScalar(inner, SensorType::StepCounter,
                                     static_cast<double>(reading.CumulativeSteps()),
                                     detail::SteadyClockNowNs());
                        });
                    locked->pedometer_subscribed = true;
                  }
                } catch (...) {
                }
              });
          return true;
        }
        case SensorType::Proximity:
        case SensorType::Unknown:
        default:
          return false;
      }
    } catch (const winrt::hresult_error& e) {
      NATIVEAPI_LOG_WARN("SensorManager",
                         "WinRT sensor start failed: " << winrt::to_string(e.message()));
      return false;
    } catch (...) {
      return false;
    }
  }

  static void StopHardwareSensor(const std::shared_ptr<State>& state, SensorType type) {
    try {
      WinRtApartment apartment;
      std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
      switch (type) {
        case SensorType::Accelerometer:
          if (state->accelerometer && state->accelerometer_subscribed) {
            state->accelerometer.ReadingChanged(state->accelerometer_token);
            state->accelerometer.ReportInterval(0);
            state->accelerometer_subscribed = false;
          }
          break;
        case SensorType::UserAccelerometer:
          if (state->linear_accelerometer && state->linear_accelerometer_subscribed) {
            state->linear_accelerometer.ReadingChanged(state->linear_accelerometer_token);
            state->linear_accelerometer.ReportInterval(0);
            state->linear_accelerometer_subscribed = false;
          }
          break;
        case SensorType::Gyroscope:
          if (state->gyrometer && state->gyrometer_subscribed) {
            state->gyrometer.ReadingChanged(state->gyrometer_token);
            state->gyrometer.ReportInterval(0);
            state->gyrometer_subscribed = false;
          }
          break;
        case SensorType::Magnetometer:
          if (state->magnetometer && state->magnetometer_subscribed) {
            state->magnetometer.ReadingChanged(state->magnetometer_token);
            state->magnetometer.ReportInterval(0);
            state->magnetometer_subscribed = false;
          }
          break;
        case SensorType::AmbientLight:
          if (state->light_sensor && state->light_sensor_subscribed) {
            state->light_sensor.ReadingChanged(state->light_sensor_token);
            state->light_sensor.ReportInterval(0);
            state->light_sensor_subscribed = false;
          }
          break;
        case SensorType::Barometer:
          if (state->barometer && state->barometer_subscribed) {
            state->barometer.ReadingChanged(state->barometer_token);
            state->barometer.ReportInterval(0);
            state->barometer_subscribed = false;
          }
          break;
        case SensorType::StepCounter:
          ++state->pedometer_gen;
          if (state->pedometer && state->pedometer_subscribed) {
            state->pedometer.ReadingChanged(state->pedometer_token);
            state->pedometer.ReportInterval(0);
            state->pedometer_subscribed = false;
          }
          break;
        default:
          break;
      }
    } catch (...) {
    }
  }

  static void HandleLifecyclePhaseChanged(const std::shared_ptr<State>& state,
                                          ApplicationLifecyclePhase phase) {
    detail::SensorLifecycleController::LifecycleTransition transition;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      transition = state->lifecycle.OnLifecyclePhaseChanged(phase);
      if (phase == ApplicationLifecyclePhase::Active) {
        state->throttle.ResetAll();
      }
    }

    for (SensorType type : transition.to_pause) {
      StopHardwareSensor(state, type);
    }
    for (const auto& entry : transition.to_resume) {
      if (!StartHardwareSensor(state, entry.first, entry.second)) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->lifecycle.MarkResumeFailed(entry.first);
      }
    }
  }

  std::shared_ptr<State> state_;
};

SensorManager::SensorManager() : pimpl_(std::make_unique<Impl>(this)) {}

SensorManager::~SensorManager() {
  ShutdownEmitter();
  pimpl_.reset();
}

SensorManager& SensorManager::GetInstance() {
  static SensorManager instance;
  return instance;
}

bool SensorManager::IsSupported() {
  return true;
}

bool SensorManager::IsSensorAvailable(SensorType type) const {
  return pimpl_->IsSensorAvailable(type);
}

bool SensorManager::StartSensor(SensorType type, SensorSamplingRate rate) {
  return pimpl_->StartSensor(type, rate);
}

bool SensorManager::StopSensor(SensorType type) {
  return pimpl_->StopSensor(type);
}

void SensorManager::StopAllSensors() {
  pimpl_->StopAllSensors();
}

bool SensorManager::IsSensorActive(SensorType type) const {
  return pimpl_->IsSensorActive(type);
}

bool SensorManager::SetProximityScreenOffEnabled(bool is_enabled) {
  return pimpl_->SetProximityScreenOffEnabled(is_enabled);
}

bool SensorManager::IsProximityScreenOffEnabled() const {
  return pimpl_->IsProximityScreenOffEnabled();
}

void SensorManager::StartEventListening() {}

void SensorManager::StopEventListening() {}

}  // namespace nativeapi
