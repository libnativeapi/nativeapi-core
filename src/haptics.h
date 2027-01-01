#pragma once

#include <cstdint>
#include <memory>

namespace nativeapi {

/**
 * @brief Semantic intensity styles for impact haptic feedback.
 */
enum class HapticImpactStyle {
  /** Balanced default impact suitable for standard UI collisions and snaps. */
  Medium,
  /** Light, subtle tap suitable for small controls and delicate interactions. */
  Light,
  /** Strong, pronounced impact suitable for heavy objects or decisive actions. */
  Heavy,
  /** Cushioned, lower-sharpness impact suitable for flexible or soft surfaces. */
  Soft,
  /** Crisp, high-sharpness impact suitable for rigid or mechanical detents. */
  Rigid
};

/**
 * @brief Semantic outcomes for notification haptic feedback.
 */
enum class HapticNotificationType {
  /** Indicates that a task or operation succeeded. */
  Success,
  /** Indicates a cautionary state or attention-worthy event. */
  Warning,
  /** Indicates that a task or operation failed. */
  Error
};

/**
 * @brief Triggers graded semantic haptic feedback and custom linear-actuator vibrations.
 *
 * Provides cross-platform access to native haptic engines: UIKit feedback generators
 * and CoreHaptics on iOS, NSHapticFeedbackManager on macOS Force Touch trackpads,
 * Vibrator / VibrationEffect (with zero-permission View fallback) on Android, and
 * Sensor Service Kit vibrator / @ohos.vibrator presets on OpenHarmony.
 *
 * Calls are safe from any thread; platform backends marshal UI-bound calls to the
 * host main thread when required.
 *
 * @note Platform availability:
 * - macOS: ⚠️ Semantic only - NSHapticFeedbackManager on Force Touch trackpads;
 *   custom vibration is unsupported
 * - Windows: ❌ Not applicable - IsSupported() returns false
 * - Linux: ❌ Not applicable - IsSupported() returns false
 * - Android: ✅ Fully supported - Dual-channel adaptive: VibrationEffect /
 *   VibrationAttributes when android.permission.VIBRATE is declared, otherwise
 *   zero-permission DecorView haptic feedback for semantic methods
 * - iOS: ✅ Fully supported - Cached UIFeedbackGenerators and CoreHaptics
 *   (with AudioToolbox fallback on older devices)
 * - OpenHarmony: ✅ Fully supported - Preset effects via @ohos.vibrator and
 *   custom duration via OH_Vibrator_PlayVibration (requires ohos.permission.VIBRATE)
 *
 * @code
 * auto& haptics = Haptics::GetInstance();
 * if (Haptics::IsSupported()) {
 *   haptics.Prepare();
 *   haptics.Impact(HapticImpactStyle::Medium);
 *   haptics.SelectionChanged();
 *   haptics.Notify(HapticNotificationType::Success);
 * }
 * if (Haptics::IsCustomVibrationSupported()) {
 *   haptics.Vibrate(120, 0.75);
 * }
 * @endcode
 */
class Haptics {
 public:
  /**
   * @brief Gets the process-wide haptics service; callers do not own it.
   * @return Reference to the singleton Haptics instance.
   */
  static Haptics& GetInstance();

  /**
   * @brief Checks if semantic haptic feedback is supported on the current platform/device.
   * @return true if semantic haptics can be triggered; false on unsupported platforms
   * or when the platform runtime/hardware is unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns true (AppKit NSHapticFeedbackManager)
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Returns true when Android runtime is initialized
   *   and either vibrator hardware or an active Activity is available
   * - iOS: ✅ Fully supported - Returns true
   * - OpenHarmony: ✅ Fully supported - Returns true when vibrator capability is available
   */
  static bool IsSupported();

  /**
   * @brief Checks if custom-duration continuous vibration via Vibrate() is supported.
   * @return true if Vibrate() can drive the actuator; false on platforms without
   * custom vibration support or when required host permissions are absent.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Returns true when android.permission.VIBRATE is
   *   granted and vibrator hardware is present
   * - iOS: ✅ Fully supported - Returns true (CoreHaptics / AudioToolbox fallback)
   * - OpenHarmony: ✅ Fully supported - Returns true when vibrator capability is available
   */
  static bool IsCustomVibrationSupported();

  virtual ~Haptics();
  Haptics(const Haptics&) = delete;
  Haptics& operator=(const Haptics&) = delete;
  Haptics(Haptics&&) = delete;
  Haptics& operator=(Haptics&&) = delete;

  /**
   * @brief Wakes the Taptic Engine / linear actuator ahead of an imminent gesture threshold.
   *
   * Calling this shortly before Impact(), Notify(), or SelectionChanged() minimizes
   * latency on hardware with a warm-up period. Safe no-op on platforms that do not
   * require preparation.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - No-op
   * - Windows: ❌ Not applicable - No-op
   * - Linux: ❌ Not applicable - No-op
   * - Android: ❌ Not applicable - No-op
   * - iOS: ✅ Fully supported - Calls prepare on cached UIFeedbackGenerators and warms
   *   CHHapticEngine when available
   * - OpenHarmony: ❌ Not applicable - No-op
   */
  void Prepare();

  /**
   * @brief Triggers a semantic impact haptic pulse.
   *
   * @param style Impact intensity and sharpness preset. Defaults to HapticImpactStyle::Medium.
   * @return true if the haptic request was dispatched to the platform backend;
   * false if haptics are unsupported or the platform rejected the request.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps styles to NSHapticFeedbackPattern Alignment,
   *   Generic, and LevelChange
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Uses VibrationEffect predefined/composition with
   *   USAGE_TOUCH when VIBRATE is granted, else DecorView.performHapticFeedback
   * - iOS: ✅ Fully supported - Cached UIImpactFeedbackGenerator per style
   * - OpenHarmony: ✅ Fully supported - Maps to haptic.effect.soft/hard/sharp presets
   *   with C NDK fallback; returns false when ohos.permission.VIBRATE is missing
   */
  bool Impact(HapticImpactStyle style = HapticImpactStyle::Medium);

  /**
   * @brief Triggers a semantic notification haptic pattern indicating an outcome.
   *
   * @param type Outcome category (Success, Warning, or Error).
   * @return true if the haptic request was dispatched to the platform backend;
   * false if haptics are unsupported or the platform rejected the request.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps to NSHapticFeedbackPattern Alignment,
   *   Generic, and LevelChange
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - Uses VibrationEffect Composition / predefined when
   *   VIBRATE is granted, else DecorView.performHapticFeedback (CONFIRM / REJECT)
   * - iOS: ✅ Fully supported - Cached UINotificationFeedbackGenerator
   * - OpenHarmony: ✅ Fully supported - Maps to haptic.notice.success/warning/fail
   *   with C NDK fallback; returns false when ohos.permission.VIBRATE is missing
   */
  bool Notify(HapticNotificationType type);

  /**
   * @brief Triggers a light selection-tick haptic for picker detents and discrete changes.
   *
   * @return true if the haptic request was dispatched to the platform backend;
   * false if haptics are unsupported or the platform rejected the request.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSHapticFeedbackPatternAlignment
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - PRIMITIVE_TICK / EFFECT_TICK when VIBRATE is granted,
   *   else DecorView.performHapticFeedback(CLOCK_TICK)
   * - iOS: ✅ Fully supported - Cached UISelectionFeedbackGenerator
   * - OpenHarmony: ✅ Fully supported - haptic.clock.timer preset with C NDK fallback
   */
  bool SelectionChanged();

  /**
   * @brief Plays a custom continuous vibration.
   *
   * Values of @p duration_ms less than or equal to 0 are rejected and return false.
   * @p intensity is automatically clamped to the inclusive range [0.0, 1.0] (NaN is
   * treated as 0.0).
   *
   * @param duration_ms Positive duration in milliseconds.
   * @param intensity Normalized amplitude in [0.0, 1.0]. Defaults to 1.0.
   * @return true if the custom vibration was started; false if @p duration_ms <= 0,
   * custom vibration is unsupported, required permissions are missing, or playback failed.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Fully supported - VibrationEffect.createOneShot with amplitude
   *   clamped to [1, 255] (or DEFAULT_AMPLITUDE without amplitude control); returns
   *   false when android.permission.VIBRATE is not granted
   * - iOS: ✅ Fully supported - CoreHaptics CHHapticEngine continuous event modulating
   *   CHHapticEventParameterIDHapticIntensity; falls back to
   *   AudioServicesPlaySystemSound(kSystemSoundID_Vibrate) on non-CoreHaptics devices
   * - OpenHarmony: ⚠️ Partially supported - OH_Vibrator_PlayVibration with
   *   VIBRATOR_USAGE_TOUCH (intensity parameter is ignored by the C NDK API);
   *   returns false when ohos.permission.VIBRATE is missing
   */
  bool Vibrate(int64_t duration_ms, double intensity = 1.0);

  /**
   * @brief Stops any ongoing custom vibration started by Vibrate().
   *
   * Safe no-op when nothing is vibrating or when unsupported.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - No-op
   * - Windows: ❌ Not applicable - No-op
   * - Linux: ❌ Not applicable - No-op
   * - Android: ✅ Fully supported - Calls Vibrator.cancel() when VIBRATE is granted
   * - iOS: ✅ Fully supported - Stops active CoreHaptics pattern player
   * - OpenHarmony: ✅ Fully supported - Calls OH_Vibrator_Cancel()
   */
  void Cancel();

 private:
  Haptics();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
