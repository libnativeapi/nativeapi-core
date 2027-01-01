#include <cmath>
#include <iostream>
#include <limits>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include "../src/capi/haptics_c.h"
#include "../src/haptics.h"
#include "../src/haptics_impl.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  using namespace nativeapi;

  // 1. Singleton identity.
  Haptics& a = Haptics::GetInstance();
  Haptics& b = Haptics::GetInstance();
  Check(&a == &b, "Haptics::GetInstance() must return the same singleton instance");

  // 2. Pure intensity clamping and Android amplitude conversion invariants.
  Check(haptics_internal::ClampIntensity(-1.5) == 0.0, "Negative intensity clamps to 0.0");
  Check(haptics_internal::ClampIntensity(0.0) == 0.0, "Zero intensity stays 0.0");
  Check(haptics_internal::ClampIntensity(0.5) == 0.5, "Mid-range intensity preserved");
  Check(haptics_internal::ClampIntensity(1.0) == 1.0, "Unit intensity stays 1.0");
  Check(haptics_internal::ClampIntensity(2.5) == 1.0, "Intensity > 1.0 clamps to 1.0");
  Check(haptics_internal::ClampIntensity(std::numeric_limits<double>::quiet_NaN()) == 0.0,
        "NaN intensity clamps safely to 0.0");
  Check(haptics_internal::ClampIntensity(-std::numeric_limits<double>::infinity()) == 0.0,
        "-Inf intensity clamps to 0.0");
  Check(haptics_internal::ClampIntensity(std::numeric_limits<double>::infinity()) == 1.0,
        "+Inf intensity clamps to 1.0");

  Check(haptics_internal::IntensityToAndroidAmplitude(-1.0) == 1,
        "Android amplitude for negative intensity clamps to 1");
  Check(haptics_internal::IntensityToAndroidAmplitude(0.0) == 1,
        "Android amplitude for 0.0 clamps to 1 (never 0)");
  Check(haptics_internal::IntensityToAndroidAmplitude(std::numeric_limits<double>::quiet_NaN()) == 1,
        "Android amplitude for NaN clamps to 1");
  Check(haptics_internal::IntensityToAndroidAmplitude(0.5) == 128,
        "Android amplitude for 0.5 rounds to 128");
  Check(haptics_internal::IntensityToAndroidAmplitude(1.0) == 255,
        "Android amplitude for 1.0 maps to 255");
  Check(haptics_internal::IntensityToAndroidAmplitude(3.0) == 255,
        "Android amplitude for >1.0 clamps to 255");

  // 3. Platform capability expectations and C++/C ABI parity.
  const bool supported = Haptics::IsSupported();
  const bool custom_supported = Haptics::IsCustomVibrationSupported();
  Check(native_haptics_is_supported() == supported,
        "C ABI native_haptics_is_supported matches C++ Haptics::IsSupported");
  Check(native_haptics_is_custom_vibration_supported() == custom_supported,
        "C ABI native_haptics_is_custom_vibration_supported matches C++");

#if defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
  Check(supported, "iOS Haptics::IsSupported() must be true");
  Check(custom_supported, "iOS Haptics::IsCustomVibrationSupported() must be true");
#else
  Check(supported, "macOS Haptics::IsSupported() must be true");
  Check(!custom_supported, "macOS Haptics::IsCustomVibrationSupported() must be false");
#endif
#elif defined(_WIN32) || defined(__linux__) || defined(__wasi__)
#if !defined(__ANDROID__) && !defined(__OHOS__)
  Check(!supported, "Unsupported platform Haptics::IsSupported() must be false");
  Check(!custom_supported, "Unsupported platform Haptics::IsCustomVibrationSupported() must be false");
#endif
#endif

  // 4. Parameter boundary defense for Vibrate(): duration_ms <= 0 must always return false.
  Check(!a.Vibrate(0, 1.0), "Vibrate(0, 1.0) must return false");
  Check(!a.Vibrate(-1, 1.0), "Vibrate(-1, 1.0) must return false");
  Check(!a.Vibrate(-1000, 0.5), "Vibrate(-1000, 0.5) must return false");
  Check(!a.Vibrate(std::numeric_limits<int64_t>::min(), 1.0),
        "Vibrate(INT64_MIN, 1.0) must return false");
  Check(!native_haptics_vibrate(0, 1.0), "C ABI native_haptics_vibrate(0, 1.0) must return false");
  Check(!native_haptics_vibrate(-50, 0.5),
        "C ABI native_haptics_vibrate(-50, 0.5) must return false");

  // Out-of-range intensity values must never crash or throw.
  const bool v_neg = a.Vibrate(20, -2.0);
  const bool v_over = a.Vibrate(20, 5.0);
  const bool v_nan = a.Vibrate(20, std::numeric_limits<double>::quiet_NaN());
  if (!custom_supported) {
    Check(!v_neg && !v_over && !v_nan,
          "Vibrate must return false when custom vibration is unsupported");
  }

  // 5. Semantic haptics & lifecycle calls (C++ and C ABI).
  a.Prepare();
  native_haptics_prepare();

  const bool imp_default = a.Impact();
  const bool imp_medium = a.Impact(HapticImpactStyle::Medium);
  const bool imp_light = a.Impact(HapticImpactStyle::Light);
  const bool imp_heavy = a.Impact(HapticImpactStyle::Heavy);
  const bool imp_soft = a.Impact(HapticImpactStyle::Soft);
  const bool imp_rigid = a.Impact(HapticImpactStyle::Rigid);
  const bool c_imp = native_haptics_impact(NATIVE_HAPTIC_IMPACT_STYLE_MEDIUM);

  const bool not_success = a.Notify(HapticNotificationType::Success);
  const bool not_warning = a.Notify(HapticNotificationType::Warning);
  const bool not_error = a.Notify(HapticNotificationType::Error);
  const bool c_not = native_haptics_notify(NATIVE_HAPTIC_NOTIFICATION_TYPE_SUCCESS);

  const bool sel = a.SelectionChanged();
  const bool c_sel = native_haptics_selection_changed();

  if (supported) {
    Check(imp_default && imp_medium && imp_light && imp_heavy && imp_soft && imp_rigid,
          "All 5 Impact styles should succeed when Haptics::IsSupported() is true");
    Check(c_imp, "C ABI native_haptics_impact should succeed when supported");
    Check(not_success && not_warning && not_error,
          "All 3 Notify types should succeed when Haptics::IsSupported() is true");
    Check(c_not, "C ABI native_haptics_notify should succeed when supported");
    Check(sel && c_sel, "SelectionChanged should succeed when supported");
  } else {
    Check(!imp_default && !imp_medium && !imp_light && !imp_heavy && !imp_soft && !imp_rigid &&
              !c_imp,
          "Impact must return false when unsupported");
    Check(!not_success && !not_warning && !not_error && !c_not,
          "Notify must return false when unsupported");
    Check(!sel && !c_sel, "SelectionChanged must return false when unsupported");
  }

  a.Cancel();
  native_haptics_cancel();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed.\n";
    return 1;
  }
  return 0;
}
