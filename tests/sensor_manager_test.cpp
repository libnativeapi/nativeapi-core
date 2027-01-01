#include "../src/capi/sensor_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/sensor_manager.h"
#include "../src/sensor_manager_helpers.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace nativeapi;

int g_checks = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

bool Approx(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
}

class FakeMainThread {
 public:
  FakeMainThread() : main_id_(std::this_thread::get_id()) {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(mutex_);
          queue_.push_back(std::move(fn));
          return true;
        },
        [this]() { return std::this_thread::get_id() == main_id_; });
  }

  ~FakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  size_t Drain() {
    size_t ran = 0;
    while (true) {
      std::deque<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
          break;
        }
        batch.swap(queue_);
      }
      for (auto& fn : batch) {
        if (fn) {
          fn();
          ++ran;
        }
      }
    }
    return ran;
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

void TestUnitNormalization() {
  // Flat face-up on table: Apple CMAccelerometerData reads (0, 0, -1.0 G).
  // Must normalize to (0, 0, +9.80665 m/s^2) matching Android & OpenHarmony!
  const auto flat_ios = detail::NormalizeAppleAccelerationToMetersPerSecondSq(0.0, 0.0, -1.0);
  Check(Approx(flat_ios.x, 0.0), "iOS flat X is 0.0 m/s^2");
  Check(Approx(flat_ios.y, 0.0), "iOS flat Y is 0.0 m/s^2");
  Check(Approx(flat_ios.z, 9.80665), "iOS flat face-up Z normalizes -1G -> +9.80665 m/s^2");

  // Tilted portrait upright: Apple reads (0, -1.0 G, 0) -> (0, +9.80665, 0).
  const auto upright_ios = detail::NormalizeAppleAccelerationToMetersPerSecondSq(0.5, -1.0, 0.25);
  Check(Approx(upright_ios.x, -4.903325), "iOS X sign flipped and scaled by g");
  Check(Approx(upright_ios.y, 9.80665), "iOS Y sign flipped and scaled by g");
  Check(Approx(upright_ios.z, -2.4516625), "iOS Z sign flipped and scaled by g");

  // Windows WinRT Accelerometer uses the same G sign convention as Apple.
  const auto flat_win = detail::NormalizeWindowsAccelerationToMetersPerSecondSq(0.0, 0.0, -1.0);
  Check(Approx(flat_win.z, 9.80665), "Windows flat face-up Z normalizes -1G -> +9.80665 m/s^2");

  // Apple CMAltitudeData pressure in kPa -> hPa (* 10.0).
  Check(Approx(detail::NormalizeKpaToHpa(101.325), 1013.25),
        "Apple CMAltimeter 101.325 kPa -> 1013.25 hPa");
  Check(Approx(detail::NormalizeKpaToHpa(0.0), 0.0), "0 kPa -> 0 hPa");

  // Windows Gyrometer deg/s -> rad/s.
  const auto gyro_rad = detail::NormalizeDegreesPerSecToRadPerSec(180.0, -90.0, 360.0);
  Check(Approx(gyro_rad.x, 3.14159265358979323846, 1e-9), "180 deg/s -> pi rad/s");
  Check(Approx(gyro_rad.y, -1.57079632679489661923, 1e-9), "-90 deg/s -> -pi/2 rad/s");
  Check(Approx(gyro_rad.z, 6.28318530717958647692, 1e-9), "360 deg/s -> 2*pi rad/s");

  // Proximity distance normalization (Android).
  Check(detail::NormalizeProximityNear(0.0, 5.0), "0.0 cm with maxRange 5.0 cm is near");
  Check(!detail::NormalizeProximityNear(5.0, 5.0), "5.0 cm with maxRange 5.0 cm is far");
  Check(detail::NormalizeProximityNear(2.5, 10.0), "2.5 cm with maxRange 10.0 cm is near (<5cm)");
  Check(!detail::NormalizeProximityNear(6.0, 10.0), "6.0 cm with maxRange 10.0 cm is far (>=5cm)");
  Check(detail::NormalizeProximityNear(1.0, 3.0), "1.0 cm with maxRange 3.0 cm is near");
  Check(!detail::NormalizeProximityNear(3.0, 3.0), "3.0 cm with maxRange 3.0 cm is far");
  Check(!detail::NormalizeProximityNear(-1.0, 5.0), "negative distance is not near");

  // OpenHarmony proximity state normalization (0 = near, positive = far, negative/non-finite rejected).
  bool ohos_near = false;
  Check(detail::TryNormalizeOhosProximityNear(0.0, ohos_near) && ohos_near,
        "OHOS proximity state 0.0 is near");
  ohos_near = true;
  Check(detail::TryNormalizeOhosProximityNear(1.0, ohos_near) && !ohos_near,
        "OHOS proximity state 1.0 is far");
  ohos_near = true;
  Check(detail::TryNormalizeOhosProximityNear(5.0, ohos_near) && !ohos_near,
        "OHOS proximity state 5.0 is far");
  ohos_near = true;
  Check(detail::TryNormalizeOhosProximityNear(0.5, ohos_near) && !ohos_near,
        "OHOS proximity state 0.5 (positive) is far");
  Check(!detail::TryNormalizeOhosProximityNear(-1.0, ohos_near),
        "OHOS proximity negative state is rejected");
  Check(!detail::TryNormalizeOhosProximityNear(std::numeric_limits<double>::quiet_NaN(), ohos_near),
        "OHOS proximity NaN state is rejected");
  Check(!detail::TryNormalizeOhosProximityNear(std::numeric_limits<double>::infinity(), ohos_near),
        "OHOS proximity +inf state is rejected");
  Check(!detail::TryNormalizeOhosProximityNear(-std::numeric_limits<double>::infinity(), ohos_near),
        "OHOS proximity -inf state is rejected");
}

void TestSamplingRatesAndThrottling() {
  // Sampling rate intervals and 100 Hz hard cap (10 ms = 10,000,000 ns).
  Check(detail::SamplingRateToIntervalNs(SensorSamplingRate::Normal) == 200'000'000,
        "Normal rate is 200ms (~5 Hz)");
  Check(detail::SamplingRateToIntervalNs(SensorSamplingRate::Ui) == 60'000'000,
        "Ui rate is 60ms (~16.7 Hz)");
  Check(detail::SamplingRateToIntervalNs(SensorSamplingRate::Game) == 20'000'000,
        "Game rate is 20ms (50 Hz)");
  Check(detail::SamplingRateToIntervalNs(SensorSamplingRate::Fastest) == 10'000'000,
        "Fastest rate is hard-capped at 10ms (100 Hz)");

  // Android microsecond period must stay >= 10,000 us (well below Android 12+ 200Hz gate).
  Check(detail::SamplingRateToIntervalUs(SensorSamplingRate::Fastest) == 10'000,
        "Fastest microsecond interval is 10,000 us");
  Check(detail::SamplingRateToIntervalMs(SensorSamplingRate::Fastest) == 10u,
        "Fastest millisecond interval is 10 ms");
  Check(Approx(detail::SamplingRateToSeconds(SensorSamplingRate::Fastest), 0.01),
        "Fastest second interval is 0.01 s");

  // Throttle table enforces 100 Hz cap for continuous sensors even under 400 Hz burst.
  detail::SensorThrottleTable throttle;
  int emitted = 0;
  for (int i = 0; i < 40; ++i) {
    // 400 Hz = every 2.5 ms over 100 ms total
    const int64_t ts_ns = static_cast<int64_t>(i) * 2'500'000;
    if (throttle.ShouldEmit(SensorType::Accelerometer, SensorSamplingRate::Fastest, ts_ns)) {
      ++emitted;
    }
  }
  Check(emitted == 10, "400 Hz burst over 100 ms throttled to exactly 10 samples (100 Hz)");

  // Game rate (50 Hz = 20 ms): 400 Hz burst over 100 ms -> 5 samples.
  throttle.Reset(SensorType::Accelerometer);
  int game_emitted = 0;
  for (int i = 0; i < 40; ++i) {
    const int64_t ts_ns = static_cast<int64_t>(i) * 2'500'000;
    if (throttle.ShouldEmit(SensorType::Accelerometer, SensorSamplingRate::Game, ts_ns)) {
      ++game_emitted;
    }
  }
  Check(game_emitted == 5, "400 Hz burst at Game rate (50 Hz) emits 5 samples in 100 ms");

  // Discrete sensors (Proximity, StepCounter) are never dropped by continuous throttling.
  int prox_emitted = 0;
  for (int i = 0; i < 5; ++i) {
    if (throttle.ShouldEmit(SensorType::Proximity, SensorSamplingRate::Normal,
                            static_cast<int64_t>(i) * 1'000'000)) {
      ++prox_emitted;
    }
  }
  Check(prox_emitted == 5, "Proximity events bypass continuous throttle");

  // Clock reset / backwards timestamp is handled gracefully without wedging the throttle.
  throttle.Reset(SensorType::Gyroscope);
  Check(throttle.ShouldEmit(SensorType::Gyroscope, SensorSamplingRate::Fastest, 50'000'000),
        "Initial gyro sample emits");
  Check(!throttle.ShouldEmit(SensorType::Gyroscope, SensorSamplingRate::Fastest, 55'000'000),
        "Sample 5ms later is throttled");
  Check(throttle.ShouldEmit(SensorType::Gyroscope, SensorSamplingRate::Fastest, 10'000'000),
        "Backwards clock reset recovers immediately");
  Check(!throttle.ShouldEmit(SensorType::Gyroscope, SensorSamplingRate::Fastest, 15'000'000),
        "Throttle applies again after clock reset");
  Check(throttle.ShouldEmit(SensorType::Gyroscope, SensorSamplingRate::Fastest, 20'000'000),
        "Sample 10ms after reset emits");
}

void TestBackgroundAutoPauseStateMachine() {
  detail::SensorLifecycleController ctrl;
  Check(!ctrl.IsBackgrounded(), "Initially foregrounded");

  // Start Accelerometer (Game) and Barometer (Normal) in foreground.
  auto start_acc = ctrl.BeginStart(SensorType::Accelerometer, SensorSamplingRate::Game);
  Check(start_acc.should_start_hardware && !start_acc.already_requested,
        "Foreground Accelerometer starts hardware immediately");
  auto start_baro = ctrl.BeginStart(SensorType::Barometer, SensorSamplingRate::Normal);
  Check(start_baro.should_start_hardware, "Foreground Barometer starts hardware immediately");
  Check(ctrl.IsRequested(SensorType::Accelerometer) && ctrl.IsHardwareActive(SensorType::Accelerometer),
        "Accelerometer is requested and hardware-active");

  // Transition Active -> Inactive does NOT pause sensors.
  auto inactive_tr = ctrl.OnLifecyclePhaseChanged(ApplicationLifecyclePhase::Inactive);
  Check(inactive_tr.to_pause.empty() && inactive_tr.to_resume.empty(),
        "Inactive transition does not pause sensors");
  Check(ctrl.IsHardwareActive(SensorType::Accelerometer), "Hardware remains active in Inactive");

  // Transition -> Background auto-pauses both active sensors.
  auto bg_tr = ctrl.OnLifecyclePhaseChanged(ApplicationLifecyclePhase::Background);
  Check(ctrl.IsBackgrounded(), "Controller is backgrounded");
  Check(bg_tr.to_pause.size() == 2 && bg_tr.to_resume.empty(),
        "Background transition pauses both hardware sensors");
  Check(ctrl.IsRequested(SensorType::Accelerometer) && !ctrl.IsHardwareActive(SensorType::Accelerometer),
        "Accelerometer remains logically requested while hardware-paused in Background");

  // Starting Gyroscope while backgrounded queues it without starting hardware yet.
  auto start_gyro = ctrl.BeginStart(SensorType::Gyroscope, SensorSamplingRate::Fastest);
  Check(!start_gyro.should_start_hardware, "StartSensor in Background defers hardware activation");
  Check(ctrl.IsRequested(SensorType::Gyroscope) && !ctrl.IsHardwareActive(SensorType::Gyroscope),
        "Gyroscope is logically requested but hardware-paused in Background");

  // Stopping Barometer while backgrounded removes it without needing hardware stop.
  auto stop_baro = ctrl.BeginStop(SensorType::Barometer);
  Check(stop_baro.was_requested && !stop_baro.should_stop_hardware,
        "StopSensor in Background unregisters without redundant hardware stop");
  Check(!ctrl.IsRequested(SensorType::Barometer), "Barometer no longer requested");

  // Returning to Active resumes Accelerometer (Game) and starts Gyroscope (Fastest), NOT Barometer.
  auto fg_tr = ctrl.OnLifecyclePhaseChanged(ApplicationLifecyclePhase::Active);
  Check(!ctrl.IsBackgrounded(), "Controller returned to foreground");
  Check(fg_tr.to_pause.empty() && fg_tr.to_resume.size() == 2,
        "Active transition resumes exactly Accelerometer and Gyroscope");
  Check(ctrl.IsHardwareActive(SensorType::Accelerometer) &&
            ctrl.IsHardwareActive(SensorType::Gyroscope) &&
            !ctrl.IsHardwareActive(SensorType::Barometer),
        "Hardware active states match post-resume subscriptions");

  SensorSamplingRate rate = SensorSamplingRate::Normal;
  Check(ctrl.TryGetRate(SensorType::Accelerometer, rate) && rate == SensorSamplingRate::Game,
        "Accelerometer sampling rate preserved across background pause/resume");
  Check(ctrl.TryGetRate(SensorType::Gyroscope, rate) && rate == SensorSamplingRate::Fastest,
        "Gyroscope sampling rate preserved for deferred foreground start");

  // RollbackStart restores previous state cleanly if hardware start fails.
  auto update_acc = ctrl.BeginStart(SensorType::Accelerometer, SensorSamplingRate::Normal);
  Check(update_acc.already_requested && update_acc.previous_rate == SensorSamplingRate::Game,
        "Rate update records previous rate for rollback");
  ctrl.RollbackStart(SensorType::Accelerometer, update_acc);
  Check(ctrl.TryGetRate(SensorType::Accelerometer, rate) && rate == SensorSamplingRate::Game,
        "RollbackStart restores previous rate on existing sensor");

  auto new_mag = ctrl.BeginStart(SensorType::Magnetometer, SensorSamplingRate::Ui);
  ctrl.RollbackStart(SensorType::Magnetometer, new_mag);
  Check(!ctrl.IsRequested(SensorType::Magnetometer),
        "RollbackStart removes newly added sensor on failure");

  // StopAll stops all hardware-active sensors and clears subscriptions.
  auto stopped = ctrl.BeginStopAll();
  Check(stopped.size() == 2 && ctrl.RequestedCount() == 0,
        "BeginStopAll returns all hardware-active sensors and clears state");

  // Foreground resume failure (e.g. motion permission revoked in background)
  // marks hardware inactive while preserving consistent lifecycle state.
  ctrl.BeginStart(SensorType::StepCounter, SensorSamplingRate::Ui);
  ctrl.BeginStart(SensorType::Barometer, SensorSamplingRate::Normal);
  auto bg2 = ctrl.OnLifecyclePhaseChanged(ApplicationLifecyclePhase::Background);
  Check(bg2.to_pause.size() == 2, "StepCounter and Barometer pause in background");
  auto fg2 = ctrl.OnLifecyclePhaseChanged(ApplicationLifecyclePhase::Active);
  Check(fg2.to_resume.size() == 2, "StepCounter and Barometer scheduled for foreground resume");
  ctrl.MarkResumeFailed(SensorType::StepCounter);
  Check(ctrl.IsRequested(SensorType::StepCounter) &&
            !ctrl.IsHardwareActive(SensorType::StepCounter),
        "Failed foreground resume leaves StepCounter hardware inactive");
  Check(ctrl.IsHardwareActive(SensorType::Barometer),
        "Unaffected Barometer remains hardware active");
  auto stop_step = ctrl.BeginStop(SensorType::StepCounter);
  Check(stop_step.was_requested && !stop_step.should_stop_hardware,
        "Stopping failed-resume StepCounter does not issue redundant hardware stop");
  ctrl.BeginStopAll();
}

void TestIosMotionAuthorizationHelpers() {
  // Only StepCounter and Barometer require iOS motion authorization.
  Check(detail::RequiresIosMotionAuthorization(SensorType::StepCounter),
        "StepCounter requires iOS motion authorization");
  Check(detail::RequiresIosMotionAuthorization(SensorType::Barometer),
        "Barometer requires iOS motion authorization");
  Check(!detail::RequiresIosMotionAuthorization(SensorType::Accelerometer),
        "Accelerometer does not require iOS motion authorization");
  Check(!detail::RequiresIosMotionAuthorization(SensorType::Proximity),
        "Proximity does not require iOS motion authorization");

  // Allowed authorization statuses for start: NotDetermined (allows system prompt) & Authorized.
  Check(detail::IsMotionAuthorizationAllowedForStart(
            detail::MotionAuthorizationStatus::NotDetermined),
        "NotDetermined is allowed to trigger system prompt");
  Check(detail::IsMotionAuthorizationAllowedForStart(
            detail::MotionAuthorizationStatus::Authorized),
        "Authorized is allowed to start");
  Check(!detail::IsMotionAuthorizationAllowedForStart(
            detail::MotionAuthorizationStatus::Denied),
        "Denied is rejected");
  Check(!detail::IsMotionAuthorizationAllowedForStart(
            detail::MotionAuthorizationStatus::Restricted),
        "Restricted is rejected");

  // Combined start policy for StepCounter and Barometer.
  for (SensorType type : {SensorType::StepCounter, SensorType::Barometer}) {
    Check(!detail::CanStartIosMotionSensor(type, false,
                                           detail::MotionAuthorizationStatus::Authorized),
          "Missing NSMotionUsageDescription blocks motion sensor even when Authorized");
    Check(!detail::CanStartIosMotionSensor(type, false,
                                           detail::MotionAuthorizationStatus::NotDetermined),
          "Missing NSMotionUsageDescription blocks motion sensor when NotDetermined");
    Check(detail::CanStartIosMotionSensor(type, true,
                                          detail::MotionAuthorizationStatus::NotDetermined),
          "Present NSMotionUsageDescription + NotDetermined allows motion sensor start");
    Check(detail::CanStartIosMotionSensor(type, true,
                                          detail::MotionAuthorizationStatus::Authorized),
          "Present NSMotionUsageDescription + Authorized allows motion sensor start");
    Check(!detail::CanStartIosMotionSensor(type, true,
                                           detail::MotionAuthorizationStatus::Denied),
          "Denied blocks motion sensor start even with NSMotionUsageDescription");
    Check(!detail::CanStartIosMotionSensor(type, true,
                                           detail::MotionAuthorizationStatus::Restricted),
          "Restricted blocks motion sensor start even with NSMotionUsageDescription");
  }

  // Non-motion sensors are unaffected by motion usage description or authorization status.
  Check(detail::CanStartIosMotionSensor(SensorType::Accelerometer, false,
                                        detail::MotionAuthorizationStatus::Denied),
        "Accelerometer ignores motion authorization status");
}

void TestHostBehaviorAndCAbi() {
  FakeMainThread fake_main;
  auto& sm = SensorManager::GetInstance();

#if defined(_WIN32)
  Check(SensorManager::IsSupported(), "IsSupported() is true on Windows");
  Check(native_sensor_manager_is_supported(), "C ABI is_supported matches C++ on Windows");
#else
  Check(!SensorManager::IsSupported(), "IsSupported() is false on desktop macOS/Linux/WASI");
  Check(!native_sensor_manager_is_supported(), "C ABI is_supported is false on desktop macOS/Linux");
  Check(!sm.IsSensorAvailable(SensorType::Accelerometer),
        "Accelerometer unavailable on desktop macOS/Linux");
  Check(!sm.StartSensor(SensorType::Accelerometer, SensorSamplingRate::Ui),
        "StartSensor returns false on unsupported desktop host");
  Check(!sm.StopSensor(SensorType::Accelerometer), "StopSensor returns false when inactive");
  Check(!sm.IsSensorActive(SensorType::Accelerometer), "IsSensorActive is false");
  Check(!sm.SetProximityScreenOffEnabled(true),
        "SetProximityScreenOffEnabled returns false on desktop host");
  Check(!sm.IsProximityScreenOffEnabled(), "IsProximityScreenOffEnabled is false");
#endif

  Check(!sm.IsSensorAvailable(SensorType::Unknown), "Unknown sensor is never available");
  Check(!sm.StartSensor(SensorType::Unknown), "Unknown sensor cannot be started");
  Check(!native_sensor_manager_is_sensor_available(NATIVE_SENSOR_TYPE_UNKNOWN),
        "C ABI unknown sensor is never available");

  // Exercise C++ event hierarchy & C ABI event conversion + listener registration/cleanup.
  struct CListenerState {
    int vector_count = 0;
    int prox_count = 0;
    int scalar_count = 0;
    int released = 0;
    double last_z = 0.0;
    bool last_near = false;
    double last_distance = 0.0;
    double last_value = 0.0;
    int64_t last_ts = 0;
    native_sensor_type_t last_type = NATIVE_SENSOR_TYPE_UNKNOWN;
  } cstate;

  const native_listener_id_t lid = native_sensor_manager_add_listener(
      [](const native_sensor_event_t* ev, void* ud) {
        auto* st = static_cast<CListenerState*>(ud);
        st->last_type = ev->sensor_type;
        st->last_ts = ev->sensor_timestamp_ns;
        if (ev->type == NATIVE_SENSOR_EVENT_TYPE_VECTOR) {
          ++st->vector_count;
          st->last_z = ev->data.vector.z;
        } else if (ev->type == NATIVE_SENSOR_EVENT_TYPE_PROXIMITY) {
          ++st->prox_count;
          st->last_near = ev->data.proximity.is_near;
          st->last_distance = ev->data.proximity.distance_cm;
        } else if (ev->type == NATIVE_SENSOR_EVENT_TYPE_SCALAR) {
          ++st->scalar_count;
          st->last_value = ev->data.scalar.value;
        }
      },
      &cstate, [](void* ud) { ++static_cast<CListenerState*>(ud)->released; });
  Check(lid != NATIVE_INVALID_LISTENER_ID, "C ABI sensor listener registered");

  // Emit synthetic events directly through the emitter to verify C ABI marshaling
  // of common SensorEvent fields + all 3 concrete event variants.
  sm.Emit(SensorVectorEvent(SensorType::Accelerometer, 0.1, -0.2, 9.80665, 123456789LL));
  Check(cstate.vector_count == 1 && cstate.last_type == NATIVE_SENSOR_TYPE_ACCELEROMETER &&
            cstate.last_ts == 123456789LL && Approx(cstate.last_z, 9.80665),
        "C ABI dispatches SensorVectorEvent with common type/timestamp and xyz");

  sm.Emit(SensorProximityEvent(true, -1.0, 222222222LL));
  Check(cstate.prox_count == 1 && cstate.last_type == NATIVE_SENSOR_TYPE_PROXIMITY &&
            cstate.last_ts == 222222222LL && cstate.last_near && Approx(cstate.last_distance, -1.0),
        "C ABI dispatches SensorProximityEvent with is_near and distance_cm");

  sm.Emit(SensorScalarEvent(SensorType::Barometer, 1013.25, 333333333LL));
  Check(cstate.scalar_count == 1 && cstate.last_type == NATIVE_SENSOR_TYPE_BAROMETER &&
            cstate.last_ts == 333333333LL && Approx(cstate.last_value, 1013.25),
        "C ABI dispatches SensorScalarEvent with value");

  Check(native_sensor_manager_remove_listener(lid), "C ABI sensor listener removed");
  fake_main.Drain();
  Check(cstate.released == 1, "C ABI listener user_data released exactly once");
  Check(!native_sensor_manager_remove_listener(lid),
        "Removing already-removed listener returns false");

  // Async C ABI listener + delivery acknowledgement + user_data cleanup.
  struct AsyncState {
    int calls = 0;
    int released = 0;
    double last_val = 0.0;
  } astate;
  const native_listener_id_t alid = native_sensor_manager_add_listener_async(
      [](const native_sensor_event_t* ev, native_event_delivery_t delivery, void* ud) {
        auto* st = static_cast<AsyncState*>(ud);
        ++st->calls;
        if (ev->type == NATIVE_SENSOR_EVENT_TYPE_SCALAR) {
          st->last_val = ev->data.scalar.value;
        }
        native_event_delivery_complete(delivery, false);
      },
      &astate, [](void* ud) { ++static_cast<AsyncState*>(ud)->released; });
  Check(alid != NATIVE_INVALID_LISTENER_ID, "C ABI async sensor listener registered");
  sm.Emit(SensorScalarEvent(SensorType::StepCounter, 42.0, 444444444LL));
  Check(astate.calls == 1 && Approx(astate.last_val, 42.0),
        "C ABI async listener delivered StepCounter event");
  Check(native_sensor_manager_remove_listener(alid), "C ABI async listener removed");
  fake_main.Drain();
  Check(astate.released == 1, "C ABI async listener user_data released exactly once");
}

}  // namespace

int main() {
  TestUnitNormalization();
  TestSamplingRatesAndThrottling();
  TestBackgroundAutoPauseStateMachine();
  TestIosMotionAuthorizationHelpers();
  TestHostBehaviorAndCAbi();
  std::cout << "sensor_manager_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
