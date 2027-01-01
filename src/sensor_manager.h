#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

/**
 * @brief Hardware sensor categories exposed by SensorManager.
 */
enum class SensorType {
  /** Neutral default / unrecognized sensor type. */
  Unknown,
  /** 3-axis accelerometer including gravity, normalized to m/s^2. */
  Accelerometer,
  /** 3-axis linear acceleration excluding gravity, normalized to m/s^2. */
  UserAccelerometer,
  /** 3-axis gyroscope measuring angular velocity in rad/s. */
  Gyroscope,
  /** 3-axis magnetometer measuring geomagnetic field in microtesla (uT). */
  Magnetometer,
  /** Ear/object proximity sensor reporting near/far state and optional distance in cm. */
  Proximity,
  /** Ambient light sensor measuring illuminance in lux (unsupported on iOS). */
  AmbientLight,
  /** Barometric pressure sensor measuring atmospheric pressure in hPa. */
  Barometer,
  /** Cumulative step counter since boot/session (may require Permission::Sensors). */
  StepCounter
};

/**
 * @brief Requested sampling rate tier for continuous sensors.
 *
 * The C++ sampling layer enforces a hard 100 Hz (10 ms minimum interval) cap
 * even for @ref SensorSamplingRate::Fastest to avoid Android 12+
 * `HIGH_SAMPLING_RATE_SENSORS` security exceptions and prevent cross-FFI
 * main-thread queue flooding.
 */
enum class SensorSamplingRate {
  /** Low-rate sampling (~5 Hz / 200 ms interval). */
  Normal,
  /** UI-oriented sampling (~16 Hz / 60 ms interval). */
  Ui,
  /** Game-oriented sampling (~50 Hz / 20 ms interval). */
  Game,
  /** Fastest permitted sampling, hard-capped at 100 Hz (10 ms interval) in C++. */
  Fastest
};

/**
 * @brief Base class for all hardware sensor reading events emitted by SensorManager.
 */
class SensorEvent : public Event {
 public:
  /**
   * @brief Constructs a sensor event with its source sensor type and monotonic timestamp.
   * @param type Hardware sensor type that produced the reading.
   * @param timestamp_ns Monotonic sensor timestamp in nanoseconds.
   */
  SensorEvent(SensorType type, int64_t timestamp_ns)
      : sensor_type_(type), timestamp_ns_(timestamp_ns) {}

  ~SensorEvent() override = default;

  /** @brief Returns the sensor type that produced this event. */
  SensorType GetSensorType() const { return sensor_type_; }

  /** @brief Returns the monotonic hardware timestamp in nanoseconds. */
  int64_t GetSensorTimestampNs() const { return timestamp_ns_; }

  std::string GetTypeName() const override { return "SensorEvent"; }

 private:
  SensorType sensor_type_;
  int64_t timestamp_ns_;
};

/**
 * @brief 3-axis vector reading for Accelerometer, UserAccelerometer, Gyroscope, or Magnetometer.
 *
 * All platforms normalize units consistently before dispatch:
 * - Accelerometer / UserAccelerometer: SI m/s^2 (flat face-up Z ≈ +9.80665 m/s^2)
 * - Gyroscope: rad/s
 * - Magnetometer: microtesla (uT)
 */
class SensorVectorEvent : public SensorEvent {
 public:
  /**
   * @brief Constructs a 3-axis sensor vector event.
   * @param type Sensor type producing the vector reading.
   * @param x X-axis value in normalized SI units.
   * @param y Y-axis value in normalized SI units.
   * @param z Z-axis value in normalized SI units.
   * @param timestamp_ns Monotonic sensor timestamp in nanoseconds.
   */
  SensorVectorEvent(SensorType type, double x, double y, double z, int64_t timestamp_ns)
      : SensorEvent(type, timestamp_ns), x_(x), y_(y), z_(z) {}

  /** @brief Returns the X-axis component in normalized units. */
  double GetX() const { return x_; }

  /** @brief Returns the Y-axis component in normalized units. */
  double GetY() const { return y_; }

  /** @brief Returns the Z-axis component in normalized units. */
  double GetZ() const { return z_; }

  std::string GetTypeName() const override { return "SensorVectorEvent"; }

 private:
  double x_;
  double y_;
  double z_;
};

/**
 * @brief Proximity reading emitted when an object (such as the user's ear) approaches or leaves.
 */
class SensorProximityEvent : public SensorEvent {
 public:
  /**
   * @brief Constructs a proximity sensor event.
   * @param is_near True when an object is close to the proximity sensor.
   * @param distance_cm Measured distance in centimeters, or -1.0 when hardware reports boolean only.
   * @param timestamp_ns Monotonic sensor timestamp in nanoseconds.
   */
  SensorProximityEvent(bool is_near, double distance_cm, int64_t timestamp_ns)
      : SensorEvent(SensorType::Proximity, timestamp_ns),
        is_near_(is_near),
        distance_cm_(distance_cm) {}

  /** @brief Checks if an object is currently near the sensor. */
  bool GetIsNear() const { return is_near_; }

  /** @brief Returns measured distance in centimeters, or -1.0 when boolean-only. */
  double GetDistanceCm() const { return distance_cm_; }

  std::string GetTypeName() const override { return "SensorProximityEvent"; }

 private:
  bool is_near_;
  double distance_cm_;
};

/**
 * @brief Single-value scalar reading for AmbientLight (lux), Barometer (hPa), or StepCounter (steps).
 */
class SensorScalarEvent : public SensorEvent {
 public:
  /**
   * @brief Constructs a scalar sensor event.
   * @param type Sensor type producing the scalar reading.
   * @param value Reading in normalized units (lux, hPa, or cumulative steps).
   * @param timestamp_ns Monotonic sensor timestamp in nanoseconds.
   */
  SensorScalarEvent(SensorType type, double value, int64_t timestamp_ns)
      : SensorEvent(type, timestamp_ns), value_(value) {}

  /** @brief Returns the scalar measurement in normalized units. */
  double GetValue() const { return value_; }

  std::string GetTypeName() const override { return "SensorScalarEvent"; }

 private:
  double value_;
};

/**
 * @brief Unified cross-platform hardware sensor manager and ear-proximity screen-off controller.
 *
 * Streams normalized hardware sensor readings from iOS CoreMotion / UIDevice,
 * Android NDK ASensorManager / PowerManager, OpenHarmony C NDK `<sensors/oh_sensor.h>`
 * / `@ohos.runningLock`, and Windows WinRT `Windows.Devices.Sensors`.
 *
 * Features enforced in the C++ core layer:
 * - Physical unit normalization across all platforms (including Apple/Windows G -> m/s^2
 *   and Apple kPa -> hPa, with consistent face-up +Z gravity convention).
 * - Hard 100 Hz (10 ms) dispatch throttling cap for continuous sensors.
 * - Automatic hardware pause when Application enters Background and automatic resume
 *   when Application returns to Active.
 *
 * @code
 * auto& sm = nativeapi::SensorManager::GetInstance();
 * if (nativeapi::SensorManager::IsSupported() &&
 *     sm.IsSensorAvailable(nativeapi::SensorType::Accelerometer)) {
 *   sm.AddListener<nativeapi::SensorVectorEvent>([](const nativeapi::SensorVectorEvent& e) {
 *     (void)e.GetZ();
 *   });
 *   sm.StartSensor(nativeapi::SensorType::Accelerometer, nativeapi::SensorSamplingRate::Game);
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ❌ Not supported - Returns false for IsSupported() and all sensor queries
 * - Windows: ⚠️ Partial - WinRT Windows.Devices.Sensors (Accelerometer, UserAccelerometer, Gyroscope, Magnetometer, AmbientLight, Barometer, StepCounter); proximity screen-off is unsupported
 * - Linux: ❌ Not supported - Returns false for IsSupported() and all sensor queries
 * - Android: ✅ Fully supported - NDK ASensorManager (<android/sensor.h>) and PowerManager PROXIMITY_SCREEN_OFF_WAKE_LOCK
 * - iOS: ✅ Fully supported - CoreMotion (CMMotionManager, CMAltimeter, CMPedometer) and UIDevice proximity monitoring; AmbientLight is unavailable on iOS
 * - OpenHarmony: ✅ Fully supported - C NDK <sensors/oh_sensor.h> and @ohos.runningLock PROXIMITY_SCREEN_CONTROL
 */
class SensorManager : public EventEmitter<SensorEvent> {
 public:
  /** @brief Returns the process-wide SensorManager singleton. */
  static SensorManager& GetInstance();

  /**
   * @brief Checks whether hardware sensor access is supported on this platform.
   * @return true on iOS, Android, OpenHarmony, and Windows; false on macOS, Linux, and WASI.
   */
  static bool IsSupported();

  ~SensorManager() override;
  SensorManager(const SensorManager&) = delete;
  SensorManager& operator=(const SensorManager&) = delete;
  SensorManager(SensorManager&&) = delete;
  SensorManager& operator=(SensorManager&&) = delete;

  /**
   * @brief Checks whether the requested sensor hardware is present and accessible.
   * @param type Sensor type to probe.
   * @return true if @p type is supported and available on this device; false otherwise.
   */
  bool IsSensorAvailable(SensorType type) const;

  /**
   * @brief Starts sampling the specified sensor at the requested rate tier.
   *
   * Calling StartSensor() on an already-active sensor updates its sampling rate.
   * If the application is currently in the Background lifecycle phase, the sensor
   * subscription is recorded and hardware sampling begins automatically upon
   * returning to the Active phase.
   *
   * @param type Sensor type to start.
   * @param rate Desired sampling rate tier (default: SensorSamplingRate::Ui).
   * @return true if the sensor was started (or scheduled for foreground resume);
   *         false if unsupported, unavailable, or rejected by platform permissions/policy.
   */
  bool StartSensor(SensorType type, SensorSamplingRate rate = SensorSamplingRate::Ui);

  /**
   * @brief Stops sampling the specified sensor.
   * @param type Sensor type to stop.
   * @return true if @p type was active and has been stopped; false if it was not active.
   */
  bool StopSensor(SensorType type);

  /** @brief Stops all currently active sensors and clears pending background resumes. */
  void StopAllSensors();

  /**
   * @brief Checks whether the specified sensor is currently active (started and not stopped).
   * @param type Sensor type to query.
   * @return true if @p type has an active subscription (including while auto-paused in background);
   *         false otherwise.
   */
  bool IsSensorActive(SensorType type) const;

  /**
   * @brief Enables or disables automatic ear-proximity screen-off behavior.
   *
   * Intended for voice-message playback and VoIP calls so holding the phone to the
   * user's ear turns off the display and prevents accidental cheek touches.
   *
   * @param is_enabled True to enable proximity screen-off; false to disable and release locks.
   * @return true if the requested state was applied; false if unsupported or lock acquisition failed.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Holds PowerManager.PROXIMITY_SCREEN_OFF_WAKE_LOCK (requires WAKE_LOCK permission)
   * - iOS: ✅ Fully supported - Enables UIDevice.currentDevice.proximityMonitoringEnabled
   * - OpenHarmony: ✅ Fully supported - Holds @ohos.runningLock RunningLockType.PROXIMITY_SCREEN_CONTROL (requires ohos.permission.RUNNING_LOCK)
   */
  bool SetProximityScreenOffEnabled(bool is_enabled);

  /**
   * @brief Checks whether automatic ear-proximity screen-off is currently enabled.
   * @return true if proximity screen-off is enabled; false otherwise.
   * @see SetProximityScreenOffEnabled() for platform availability.
   */
  bool IsProximityScreenOffEnabled() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  SensorManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
