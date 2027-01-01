#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#ifndef NATIVEAPI_APPLE_PERMISSION_SENSORS
#define NATIVEAPI_APPLE_PERMISSION_SENSORS 1
#endif

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
#import <CoreMotion/CoreMotion.h>
#endif

#include <dispatch/dispatch.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "../../application.h"
#include "../../foundation/log.h"
#include "../../sensor_manager.h"
#include "../../sensor_manager_helpers.h"

namespace nativeapi {
namespace {

#if !__has_feature(objc_arc)
template <typename T>
T ObjcRetain(T obj) {
  return [obj retain];
}

template <typename T>
void ObjcRelease(T obj) {
  [obj release];
}
#else
template <typename T>
T ObjcRetain(T obj) {
  return obj;
}

template <typename T>
void ObjcRelease(T) {}
#endif

void RunOnMainSync(void (^block)(void)) {
  if (!block) {
    return;
  }
  if ([NSThread isMainThread]) {
    block();
  } else {
    dispatch_sync(dispatch_get_main_queue(), block);
  }
}

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
bool HasMotionUsageDescription() {
  @autoreleasepool {
    id value = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSMotionUsageDescription"];
    return [value isKindOfClass:[NSString class]] && [(NSString*)value length] > 0;
  }
}

detail::MotionAuthorizationStatus QueryMotionAuthorizationStatus(SensorType type) {
#if defined(__IPHONE_11_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= 110000
  if (@available(iOS 11.0, *)) {
    @autoreleasepool {
      CMAuthorizationStatus status = CMAuthorizationStatusNotDetermined;
      if (type == SensorType::StepCounter) {
        status = [CMPedometer authorizationStatus];
      } else if (type == SensorType::Barometer) {
        status = [CMAltimeter authorizationStatus];
      } else {
        return detail::MotionAuthorizationStatus::NotDetermined;
      }
      switch (status) {
        case CMAuthorizationStatusNotDetermined:
          return detail::MotionAuthorizationStatus::NotDetermined;
        case CMAuthorizationStatusRestricted:
          return detail::MotionAuthorizationStatus::Restricted;
        case CMAuthorizationStatusDenied:
          return detail::MotionAuthorizationStatus::Denied;
        case CMAuthorizationStatusAuthorized:
          return detail::MotionAuthorizationStatus::Authorized;
      }
      return detail::MotionAuthorizationStatus::Denied;
    }
  }
#else
  (void)type;
#endif
  return detail::MotionAuthorizationStatus::NotDetermined;
}

bool CanStartMotionSensor(SensorType type) {
  if (!detail::RequiresIosMotionAuthorization(type)) {
    return true;
  }
  const bool has_usage_description = HasMotionUsageDescription();
  if (!has_usage_description) {
    NATIVEAPI_LOG_ERROR(
        "SensorManager",
        "iOS TCC guard blocked sensor start: missing NSMotionUsageDescription in Info.plist");
    return false;
  }
  const detail::MotionAuthorizationStatus auth_status = QueryMotionAuthorizationStatus(type);
  if (!detail::CanStartIosMotionSensor(type, has_usage_description, auth_status)) {
    NATIVEAPI_LOG_WARN("SensorManager",
                       "iOS motion authorization blocked sensor start (denied or restricted)");
    return false;
  }
  return true;
}

int64_t MotionTimestampToNs(NSTimeInterval timestamp_seconds) {
  if (timestamp_seconds > 0.0) {
    return static_cast<int64_t>(timestamp_seconds * 1e9);
  }
  return detail::SteadyClockNowNs();
}
#endif

bool ProbeProximityHardwareAvailable() {
  static std::atomic<int> cached{-1};
  int val = cached.load(std::memory_order_acquire);
  if (val >= 0) {
    return val == 1;
  }
  __block BOOL supported = NO;
  RunOnMainSync(^{
    @autoreleasepool {
      UIDevice* device = [UIDevice currentDevice];
      if (device.proximityMonitoringEnabled) {
        supported = YES;
      } else {
        device.proximityMonitoringEnabled = YES;
        supported = device.proximityMonitoringEnabled;
        device.proximityMonitoringEnabled = NO;
      }
    }
  });
  cached.store(supported ? 1 : 0, std::memory_order_release);
  return supported == YES;
}

bool ApplyUiDeviceProximityMonitoring(bool want_enabled) {
  __block BOOL actual = NO;
  RunOnMainSync(^{
    @autoreleasepool {
      UIDevice* device = [UIDevice currentDevice];
      device.proximityMonitoringEnabled = want_enabled ? YES : NO;
      actual = device.proximityMonitoringEnabled;
    }
  });
  return actual == YES;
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
    bool proximity_sensor_hardware_active = false;
    bool proximity_screen_off_enabled = false;
    size_t lifecycle_listener_id = 0;

    // Protected by hardware_mutex (always acquired outside `mutex`, or strictly
    // in order: hardware_mutex -> mutex).
    std::mutex hardware_mutex;
    NSOperationQueue* motion_queue = nil;
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
    CMMotionManager* motion_manager = nil;
    CMAltimeter* altimeter = nil;
    CMPedometer* pedometer = nil;
#endif
    id proximity_observer = nil;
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
    SetProximityScreenOffEnabled(false);

    std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
    @autoreleasepool {
      if (state_->proximity_observer) {
        [[NSNotificationCenter defaultCenter] removeObserver:state_->proximity_observer];
        ObjcRelease(state_->proximity_observer);
        state_->proximity_observer = nil;
      }
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
      if (state_->motion_manager) {
        ObjcRelease(state_->motion_manager);
        state_->motion_manager = nil;
      }
      if (state_->altimeter) {
        ObjcRelease(state_->altimeter);
        state_->altimeter = nil;
      }
      if (state_->pedometer) {
        ObjcRelease(state_->pedometer);
        state_->pedometer = nil;
      }
#endif
      if (state_->motion_queue) {
        [state_->motion_queue cancelAllOperations];
        ObjcRelease(state_->motion_queue);
        state_->motion_queue = nil;
      }
    }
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

  static void EmitProximity(const std::shared_ptr<State>& state,
                            bool is_near,
                            int64_t timestamp_ns) {
    if (!state || !state->alive.load(std::memory_order_acquire)) {
      return;
    }
    SensorManager* owner = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->lifecycle.IsHardwareActive(SensorType::Proximity)) {
        return;
      }
      owner = state->owner;
    }
    if (owner) {
      owner->EmitAsync<SensorProximityEvent>(is_near, -1.0, timestamp_ns);
    }
  }

  bool IsSensorAvailable(SensorType type) const {
    @autoreleasepool {
      switch (type) {
        case SensorType::Proximity:
          return ProbeProximityHardwareAvailable();
        case SensorType::AmbientLight:
          // iOS exposes no public ambient-light sensor API.
          return false;
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
        case SensorType::Accelerometer: {
          std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
          CMMotionManager* mgr = EnsureMotionManagerLocked(state_);
          return mgr && mgr.accelerometerAvailable;
        }
        case SensorType::UserAccelerometer: {
          std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
          CMMotionManager* mgr = EnsureMotionManagerLocked(state_);
          return mgr && mgr.deviceMotionAvailable;
        }
        case SensorType::Gyroscope: {
          std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
          CMMotionManager* mgr = EnsureMotionManagerLocked(state_);
          return mgr && mgr.gyroAvailable;
        }
        case SensorType::Magnetometer: {
          std::lock_guard<std::mutex> hw_lock(state_->hardware_mutex);
          CMMotionManager* mgr = EnsureMotionManagerLocked(state_);
          return mgr && mgr.magnetometerAvailable;
        }
        case SensorType::Barometer:
          return [CMAltimeter isRelativeAltitudeAvailable] == YES;
        case SensorType::StepCounter:
          return [CMPedometer isStepCountingAvailable] == YES;
#endif
        case SensorType::Unknown:
        default:
          return false;
      }
    }
  }

  bool StartSensor(SensorType type, SensorSamplingRate rate) {
    if (!IsSensorAvailable(type)) {
      return false;
    }
#if NATIVEAPI_APPLE_PERMISSION_SENSORS
    if (!CanStartMotionSensor(type)) {
      return false;
    }
#endif

    detail::SensorLifecycleController::StartDecision decision;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      decision = state_->lifecycle.BeginStart(type, rate);
      state_->throttle.Reset(type);
    }

    if (!decision.should_start_hardware) {
      // App is currently backgrounded; hardware will start automatically on Active.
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

  bool SetProximityScreenOffEnabled(bool is_enabled) {
    if (is_enabled && !ProbeProximityHardwareAvailable()) {
      return false;
    }

    bool want_monitoring = false;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->proximity_screen_off_enabled = is_enabled;
      want_monitoring =
          state_->proximity_screen_off_enabled || state_->proximity_sensor_hardware_active;
    }

    const bool actual = ApplyUiDeviceProximityMonitoring(want_monitoring);
    if (is_enabled && !actual) {
      std::lock_guard<std::mutex> lock(state_->mutex);
      state_->proximity_screen_off_enabled = false;
      return false;
    }
    return true;
  }

  bool IsProximityScreenOffEnabled() const {
    std::lock_guard<std::mutex> lock(state_->mutex);
    return state_->proximity_screen_off_enabled;
  }

 private:
  static NSOperationQueue* EnsureMotionQueueLocked(const std::shared_ptr<State>& state) {
    if (!state->motion_queue) {
      NSOperationQueue* queue = [[NSOperationQueue alloc] init];
      queue.name = @"dev.nativeapi.sensor_manager";
      queue.maxConcurrentOperationCount = 1;
      state->motion_queue = queue;
    }
    return state->motion_queue;
  }

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
  static CMMotionManager* EnsureMotionManagerLocked(const std::shared_ptr<State>& state) {
    if (!state->motion_manager) {
      state->motion_manager = [[CMMotionManager alloc] init];
    }
    return state->motion_manager;
  }
#endif

  static bool StartHardwareSensor(const std::shared_ptr<State>& state,
                                  SensorType type,
                                  SensorSamplingRate rate) {
    if (type == SensorType::Proximity) {
      {
        std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
        @autoreleasepool {
          if (!state->proximity_observer) {
            std::shared_ptr<State> captured = state;
            id observer = [[NSNotificationCenter defaultCenter]
                addObserverForName:UIDeviceProximityStateDidChangeNotification
                            object:nil
                             queue:[NSOperationQueue mainQueue]
                        usingBlock:^(NSNotification* /*note*/) {
                          const BOOL near = [UIDevice currentDevice].proximityState;
                          EmitProximity(captured, near == YES, detail::SteadyClockNowNs());
                        }];
            state->proximity_observer = ObjcRetain(observer);
          }
        }
      }
      {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->proximity_sensor_hardware_active = true;
      }
      if (!ApplyUiDeviceProximityMonitoring(true)) {
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->proximity_sensor_hardware_active = false;
        }
        std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
        @autoreleasepool {
          if (state->proximity_observer) {
            [[NSNotificationCenter defaultCenter] removeObserver:state->proximity_observer];
            ObjcRelease(state->proximity_observer);
            state->proximity_observer = nil;
          }
        }
        return false;
      }
      return true;
    }

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    @autoreleasepool {
      NSOperationQueue* queue = EnsureMotionQueueLocked(state);
      const NSTimeInterval interval = detail::SamplingRateToSeconds(rate);
      std::shared_ptr<State> captured = state;

      switch (type) {
        case SensorType::Accelerometer: {
          CMMotionManager* mgr = EnsureMotionManagerLocked(state);
          if (!mgr || !mgr.accelerometerAvailable) {
            return false;
          }
          mgr.accelerometerUpdateInterval = interval;
          if (!mgr.accelerometerActive) {
            [mgr startAccelerometerUpdatesToQueue:queue
                                      withHandler:^(CMAccelerometerData* data, NSError* error) {
                                        if (error || !data) {
                                          return;
                                        }
                                        const auto v =
                                            detail::NormalizeAppleAccelerationToMetersPerSecondSq(
                                                data.acceleration.x, data.acceleration.y,
                                                data.acceleration.z);
                                        EmitVector(captured, SensorType::Accelerometer, v.x, v.y,
                                                   v.z, MotionTimestampToNs(data.timestamp));
                                      }];
          }
          return true;
        }
        case SensorType::UserAccelerometer: {
          CMMotionManager* mgr = EnsureMotionManagerLocked(state);
          if (!mgr || !mgr.deviceMotionAvailable) {
            return false;
          }
          mgr.deviceMotionUpdateInterval = interval;
          if (!mgr.deviceMotionActive) {
            [mgr startDeviceMotionUpdatesToQueue:queue
                                     withHandler:^(CMDeviceMotion* motion, NSError* error) {
                                       if (error || !motion) {
                                         return;
                                       }
                                       const auto v =
                                           detail::NormalizeAppleAccelerationToMetersPerSecondSq(
                                               motion.userAcceleration.x, motion.userAcceleration.y,
                                               motion.userAcceleration.z);
                                       EmitVector(captured, SensorType::UserAccelerometer, v.x, v.y,
                                                  v.z, MotionTimestampToNs(motion.timestamp));
                                     }];
          }
          return true;
        }
        case SensorType::Gyroscope: {
          CMMotionManager* mgr = EnsureMotionManagerLocked(state);
          if (!mgr || !mgr.gyroAvailable) {
            return false;
          }
          mgr.gyroUpdateInterval = interval;
          if (!mgr.gyroActive) {
            [mgr startGyroUpdatesToQueue:queue
                             withHandler:^(CMGyroData* data, NSError* error) {
                               if (error || !data) {
                                 return;
                               }
                               EmitVector(captured, SensorType::Gyroscope, data.rotationRate.x,
                                          data.rotationRate.y, data.rotationRate.z,
                                          MotionTimestampToNs(data.timestamp));
                             }];
          }
          return true;
        }
        case SensorType::Magnetometer: {
          CMMotionManager* mgr = EnsureMotionManagerLocked(state);
          if (!mgr || !mgr.magnetometerAvailable) {
            return false;
          }
          mgr.magnetometerUpdateInterval = interval;
          if (!mgr.magnetometerActive) {
            [mgr startMagnetometerUpdatesToQueue:queue
                                     withHandler:^(CMMagnetometerData* data, NSError* error) {
                                       if (error || !data) {
                                         return;
                                       }
                                       EmitVector(captured, SensorType::Magnetometer,
                                                  data.magneticField.x, data.magneticField.y,
                                                  data.magneticField.z,
                                                  MotionTimestampToNs(data.timestamp));
                                     }];
          }
          return true;
        }
        case SensorType::Barometer: {
          if (![CMAltimeter isRelativeAltitudeAvailable] ||
              !CanStartMotionSensor(SensorType::Barometer)) {
            return false;
          }
          if (!state->altimeter) {
            state->altimeter = [[CMAltimeter alloc] init];
          }
          [state->altimeter stopRelativeAltitudeUpdates];
          [state->altimeter
              startRelativeAltitudeUpdatesToQueue:queue
                                      withHandler:^(CMAltitudeData* data, NSError* error) {
                                        if (error || !data || !data.pressure) {
                                          return;
                                        }
                                        const double hpa =
                                            detail::NormalizeKpaToHpa([data.pressure doubleValue]);
                                        EmitScalar(captured, SensorType::Barometer, hpa,
                                                   MotionTimestampToNs(data.timestamp));
                                      }];
          return true;
        }
        case SensorType::StepCounter: {
          if (![CMPedometer isStepCountingAvailable] ||
              !CanStartMotionSensor(SensorType::StepCounter)) {
            return false;
          }
          if (!state->pedometer) {
            state->pedometer = [[CMPedometer alloc] init];
          }
          [state->pedometer stopPedometerUpdates];
          [state->pedometer
              startPedometerUpdatesFromDate:[NSDate date]
                                withHandler:^(CMPedometerData* data, NSError* error) {
                                  if (error || !data || !data.numberOfSteps) {
                                    return;
                                  }
                                  EmitScalar(captured, SensorType::StepCounter,
                                             [data.numberOfSteps doubleValue],
                                             detail::SteadyClockNowNs());
                                }];
          return true;
        }
        default:
          return false;
      }
    }
#else
    (void)rate;
    return false;
#endif
  }

  static void StopHardwareSensor(const std::shared_ptr<State>& state, SensorType type) {
    if (type == SensorType::Proximity) {
      bool want_monitoring = false;
      {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->proximity_sensor_hardware_active = false;
        want_monitoring = state->proximity_screen_off_enabled;
      }
      {
        std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
        @autoreleasepool {
          if (state->proximity_observer) {
            [[NSNotificationCenter defaultCenter] removeObserver:state->proximity_observer];
            ObjcRelease(state->proximity_observer);
            state->proximity_observer = nil;
          }
        }
      }
      ApplyUiDeviceProximityMonitoring(want_monitoring);
      return;
    }

#if NATIVEAPI_APPLE_PERMISSION_SENSORS
    std::lock_guard<std::mutex> hw_lock(state->hardware_mutex);
    @autoreleasepool {
      switch (type) {
        case SensorType::Accelerometer:
          if (state->motion_manager && state->motion_manager.accelerometerActive) {
            [state->motion_manager stopAccelerometerUpdates];
          }
          break;
        case SensorType::UserAccelerometer:
          if (state->motion_manager && state->motion_manager.deviceMotionActive) {
            [state->motion_manager stopDeviceMotionUpdates];
          }
          break;
        case SensorType::Gyroscope:
          if (state->motion_manager && state->motion_manager.gyroActive) {
            [state->motion_manager stopGyroUpdates];
          }
          break;
        case SensorType::Magnetometer:
          if (state->motion_manager && state->motion_manager.magnetometerActive) {
            [state->motion_manager stopMagnetometerUpdates];
          }
          break;
        case SensorType::Barometer:
          if (state->altimeter) {
            [state->altimeter stopRelativeAltitudeUpdates];
          }
          break;
        case SensorType::StepCounter:
          if (state->pedometer) {
            [state->pedometer stopPedometerUpdates];
          }
          break;
        default:
          break;
      }
    }
#endif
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
