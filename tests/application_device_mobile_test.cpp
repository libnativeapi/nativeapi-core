#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "../src/application.h"
#include "../src/capi/application_c.h"
#include "../src/capi/device_info_c.h"
#include "../src/device_info.h"
#include "../src/platform/shared/application_mobile_utils.h"
#include "../src/platform/shared/device_info_utils.h"
#include "../src/platform/shared/system_typography_mobile_utils.h"

namespace {

void TestNormalizeBcp47Locale() {
  using nativeapi::detail::NormalizeBcp47Locale;
  assert(NormalizeBcp47Locale("en_US.UTF-8") == "en-US");
  assert(NormalizeBcp47Locale("zh_Hans_CN") == "zh-Hans-CN");
  assert(NormalizeBcp47Locale("zh_CN_#Hans") == "zh-Hans-CN");
  assert(NormalizeBcp47Locale("zh_TW_#Hant") == "zh-Hant-TW");
  assert(NormalizeBcp47Locale("sr_RS_#Latn") == "sr-Latn-RS");
  assert(NormalizeBcp47Locale("en-us") == "en-US");
  assert(NormalizeBcp47Locale("es_419") == "es-419");
  assert(NormalizeBcp47Locale("fr_FR@euro") == "fr-FR");
  assert(NormalizeBcp47Locale("  ja-JP  ") == "ja-JP");
  assert(NormalizeBcp47Locale("C") == "");
  assert(NormalizeBcp47Locale("POSIX") == "");
  assert(NormalizeBcp47Locale("C.UTF-8") == "");
  assert(NormalizeBcp47Locale("") == "");
}

void TestMemoryPressureMapping() {
  using nativeapi::MemoryPressureLevel;
  using nativeapi::detail::AndroidTrimMemoryToPressureLevel;
  using nativeapi::detail::OhosMemoryLevelToPressureLevel;

  // Android ComponentCallbacks2 levels
  assert(AndroidTrimMemoryToPressureLevel(5) == MemoryPressureLevel::Moderate);
  assert(AndroidTrimMemoryToPressureLevel(10) == MemoryPressureLevel::Low);
  assert(AndroidTrimMemoryToPressureLevel(15) == MemoryPressureLevel::Critical);
  assert(!AndroidTrimMemoryToPressureLevel(20).has_value());  // TRIM_MEMORY_UI_HIDDEN
  assert(AndroidTrimMemoryToPressureLevel(40) == MemoryPressureLevel::Moderate);
  assert(AndroidTrimMemoryToPressureLevel(60) == MemoryPressureLevel::Low);
  assert(AndroidTrimMemoryToPressureLevel(80) == MemoryPressureLevel::Critical);
  assert(!AndroidTrimMemoryToPressureLevel(0).has_value());

  // OpenHarmony AbilityConstant.MemoryLevel
  assert(OhosMemoryLevelToPressureLevel(0) == MemoryPressureLevel::Moderate);
  assert(OhosMemoryLevelToPressureLevel(1) == MemoryPressureLevel::Low);
  assert(OhosMemoryLevelToPressureLevel(2) == MemoryPressureLevel::Critical);
  assert(!OhosMemoryLevelToPressureLevel(-1).has_value());
  assert(!OhosMemoryLevelToPressureLevel(99).has_value());
}

void TestAndroidLifecyclePhaseMachine() {
  using nativeapi::ApplicationLifecyclePhase;
  using Machine = nativeapi::detail::AndroidLifecyclePhaseMachine;
  using Step = Machine::Step;

  Machine m;
  std::vector<ApplicationLifecyclePhase> recorded;
  auto apply = [&](Step s) {
    auto tr = m.Apply(s);
    for (auto p : tr.phases) {
      recorded.push_back(p);
    }
    return tr;
  };

  // Launch: Created -> Started -> Resumed => Active
  assert(apply(Step::Created).phases.empty());
  assert(apply(Step::Started).phases.empty());
  auto tr_resume = apply(Step::Resumed);
  assert(tr_resume.emit_activated);
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Active);

  // Move to background and return to foreground:
  // Active -> Inactive (Paused) -> Background (Stopped) -> Active (Started + Resumed)
  auto tr_pause = apply(Step::Paused);
  assert(tr_pause.emit_deactivated);
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Inactive);

  auto tr_stop = apply(Step::Stopped);
  assert(!tr_stop.emit_deactivated);
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Background);

  // Returning: Started does not emit Inactive; Resumed emits Active directly.
  assert(apply(Step::Started).phases.empty());
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Background);
  auto tr_fg = apply(Step::Resumed);
  assert(tr_fg.emit_activated);
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Active);

  assert(recorded.size() == 4);
  assert(recorded[0] == ApplicationLifecyclePhase::Active);
  assert(recorded[1] == ApplicationLifecyclePhase::Inactive);
  assert(recorded[2] == ApplicationLifecyclePhase::Background);
  assert(recorded[3] == ApplicationLifecyclePhase::Active);

  // Activity A -> Activity B navigation (must NOT emit Background)
  recorded.clear();
  apply(Step::Paused);     // A paused -> Inactive
  apply(Step::Created);    // B created
  apply(Step::Started);    // B started (started_count = 2)
  apply(Step::Resumed);    // B resumed -> Active
  apply(Step::Stopped);    // A stopped (started_count = 1, still > 0!)
  apply(Step::Destroyed);  // A destroyed
  assert(m.CurrentPhase() == ApplicationLifecyclePhase::Active);
  assert(recorded.size() == 2);
  assert(recorded[0] == ApplicationLifecyclePhase::Inactive);
  assert(recorded[1] == ApplicationLifecyclePhase::Active);
}

void TestOhosLifecyclePhaseMachine() {
  using nativeapi::ApplicationLifecyclePhase;
  using nativeapi::detail::OhosLifecyclePhaseMachine;

  OhosLifecyclePhaseMachine m;
  m.Reset(ApplicationLifecyclePhase::Inactive);

  std::vector<ApplicationLifecyclePhase> recorded;
  auto push = [&](const OhosLifecyclePhaseMachine::Transition& tr) {
    for (auto p : tr.phases) {
      recorded.push_back(p);
    }
  };

  auto fg1 = m.OnForeground();
  assert(fg1.emit_activated);
  push(fg1);
  // Duplicate foreground is idempotent.
  assert(m.OnForeground().phases.empty());

  auto bg = m.OnBackground();
  assert(bg.emit_deactivated);
  push(bg);
  // Duplicate background is idempotent.
  assert(m.OnBackground().phases.empty());

  auto fg2 = m.OnForeground();
  assert(fg2.emit_activated);
  push(fg2);

  // Exact Active -> Inactive -> Background -> Active order
  assert(recorded.size() == 4);
  assert(recorded[0] == ApplicationLifecyclePhase::Active);
  assert(recorded[1] == ApplicationLifecyclePhase::Inactive);
  assert(recorded[2] == ApplicationLifecyclePhase::Background);
  assert(recorded[3] == ApplicationLifecyclePhase::Active);
}

void TestFormFactorClassification() {
  using nativeapi::DeviceFormFactor;
  using nativeapi::detail::ClassifyAndroidFormFactor;
  using nativeapi::detail::ClassifyOhosFormFactor;
  using nativeapi::detail::ParseMajorVersionNumber;

  assert(ClassifyAndroidFormFactor(true, false, false, false, 200, "", true) ==
         DeviceFormFactor::Wearable);
  assert(ClassifyAndroidFormFactor(false, true, false, false, 960, "", true) ==
         DeviceFormFactor::Tv);
  assert(ClassifyAndroidFormFactor(false, false, true, false, 600, "", true) ==
         DeviceFormFactor::Foldable);
  assert(ClassifyAndroidFormFactor(false, false, false, true, 1024, "", true) ==
         DeviceFormFactor::Desktop);
  assert(ClassifyAndroidFormFactor(false, false, false, false, 600, "", true) ==
         DeviceFormFactor::Tablet);
  assert(ClassifyAndroidFormFactor(false, false, false, false, 411, "", true) ==
         DeviceFormFactor::Phone);
  assert(ClassifyAndroidFormFactor(false, false, false, false, 0, "tablet,nosdcard", false) ==
         DeviceFormFactor::Tablet);
  assert(ClassifyAndroidFormFactor(false, false, false, false, 0, "", false) ==
         DeviceFormFactor::Unknown);

  assert(ClassifyOhosFormFactor("2in1", false) == DeviceFormFactor::Desktop);
  assert(ClassifyOhosFormFactor("phone", true) == DeviceFormFactor::Foldable);
  assert(ClassifyOhosFormFactor("phone", false) == DeviceFormFactor::Phone);
  assert(ClassifyOhosFormFactor("tablet", false) == DeviceFormFactor::Tablet);
  assert(ClassifyOhosFormFactor("wearable", false) == DeviceFormFactor::Wearable);
  assert(ClassifyOhosFormFactor("tv", false) == DeviceFormFactor::Tv);
  assert(ClassifyOhosFormFactor("", false) == DeviceFormFactor::Unknown);

  assert(ParseMajorVersionNumber("24.04") == 24);
  assert(ParseMajorVersionNumber("14.5.1") == 14);
  assert(ParseMajorVersionNumber("") == 0);
}

void TestMobileControlSizing() {
  nativeapi::NativeTypographyData data{};
  nativeapi::detail::PopulateMobileControlSizing(data, 17.0, 44.0, 36.0);
  assert(data.supported_control_sizes.size() == 1);
  assert(data.supported_control_sizes[0] == nativeapi::ControlSize::Regular);
  const auto& mini = data.control_sizing[nativeapi::ControlSizeToIndex(nativeapi::ControlSize::Mini)];
  const auto& reg =
      data.control_sizing[nativeapi::ControlSizeToIndex(nativeapi::ControlSize::Regular)];
  const auto& xl =
      data.control_sizing[nativeapi::ControlSizeToIndex(nativeapi::ControlSize::ExtraLarge)];
  assert(!mini.is_native_tier);
  assert(reg.is_native_tier);
  assert(!xl.is_native_tier);
  assert(mini.font_size < reg.font_size && reg.font_size < xl.font_size);
  assert(mini.standard_height < reg.standard_height && reg.standard_height < xl.standard_height);
}

void TestLiveHostApi() {
  auto& app = nativeapi::Application::GetInstance();
  const auto phase = app.GetLifecyclePhase();
  assert(phase == nativeapi::ApplicationLifecyclePhase::Active ||
         phase == nativeapi::ApplicationLifecyclePhase::Inactive ||
         phase == nativeapi::ApplicationLifecyclePhase::Background);

  const std::string locale = app.GetSystemLocale();
  assert(locale.find('_') == std::string::npos);
  assert(locale.find('.') == std::string::npos);

#if defined(__APPLE__) && !defined(TARGET_OS_IPHONE)
  assert(!locale.empty());
  assert(app.SetBadgeLabel("7"));
  assert(app.GetBadgeLabel() == "7");
  assert(app.SetBadgeLabel(""));
  assert(app.GetBadgeLabel().empty());
#endif

  nativeapi::ApplicationLifecyclePhaseChangedEvent phase_ev(
      nativeapi::ApplicationLifecyclePhase::Background);
  assert(phase_ev.GetPhase() == nativeapi::ApplicationLifecyclePhase::Background);
  assert(phase_ev.GetTypeName() == "ApplicationLifecyclePhaseChangedEvent");

  nativeapi::ApplicationMemoryWarningEvent mem_ev(nativeapi::MemoryPressureLevel::Critical);
  assert(mem_ev.GetLevel() == nativeapi::MemoryPressureLevel::Critical);
  assert(mem_ev.GetTypeName() == "ApplicationMemoryWarningEvent");

  nativeapi::ApplicationLocaleChangedEvent loc_ev("zh-Hans-CN");
  assert(loc_ev.GetLocale() == "zh-Hans-CN");
  assert(loc_ev.GetTypeName() == "ApplicationLocaleChangedEvent");

  auto& info = nativeapi::DeviceInfo::GetInstance();
  assert(app.GetEnvironmentValue("PATH").has_value());
  assert(!app.GetEnvironmentValue("NATIVEAPI_MISSING_ENVIRONMENT_VARIABLE_246"));
  assert(!app.GetEnvironmentValue(""));
  assert(!app.GetEnvironmentValue("A=B"));
  assert(!app.GetEnvironmentValue(std::string("PATH\0extra", 10)));
  char* path = native_application_get_environment_value("PATH");
  assert(path && std::string(path) == *app.GetEnvironmentValue("PATH"));
  free_c_str(path);
  assert(!native_application_get_environment_value("NATIVEAPI_MISSING_ENVIRONMENT_VARIABLE_246"));
  const bool supported = nativeapi::DeviceInfo::IsTouchInputDetectionSupported();
  assert(native_device_info_is_touch_input_detection_supported() == supported);
  assert(native_device_info_has_touch_input() == info.HasTouchInput());
  assert(supported || !info.HasTouchInput());
#if defined(__APPLE__)
  assert(supported && !info.HasTouchInput());
#endif
  assert(info.GetOsApiLevel() > 0);
  assert(info.GetFormFactor() == nativeapi::DeviceFormFactor::Desktop);

  // C ABI smoke checks
  const native_application_lifecycle_phase_t c_phase = native_application_get_lifecycle_phase();
  assert(c_phase == NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE ||
         c_phase == NATIVE_APPLICATION_LIFECYCLE_PHASE_INACTIVE ||
         c_phase == NATIVE_APPLICATION_LIFECYCLE_PHASE_BACKGROUND);

  char* c_locale = native_application_get_system_locale();
  if (locale.empty()) {
    assert(c_locale == nullptr || std::string(c_locale).empty());
  } else {
    assert(c_locale != nullptr);
    assert(std::string(c_locale) == locale);
  }
  free_c_str(c_locale);

#if defined(__APPLE__) && !defined(TARGET_OS_IPHONE)
  assert(native_application_set_badge_label("9"));
  char* c_badge = native_application_get_badge_label();
  assert(c_badge != nullptr);
  assert(std::string(c_badge) == "9");
  free_c_str(c_badge);
  assert(native_application_set_badge_label(""));
  char* c_badge_cleared = native_application_get_badge_label();
  assert(c_badge_cleared == nullptr || std::string(c_badge_cleared).empty());
  free_c_str(c_badge_cleared);
#else
  char* c_badge = native_application_get_badge_label();
  free_c_str(c_badge);
#endif

  assert(native_device_info_get_os_api_level() == info.GetOsApiLevel());
  assert(native_device_info_get_form_factor() == NATIVE_DEVICE_FORM_FACTOR_DESKTOP);
}

}  // namespace

int main() {
  TestNormalizeBcp47Locale();
  TestMemoryPressureMapping();
  TestAndroidLifecyclePhaseMachine();
  TestOhosLifecyclePhaseMachine();
  TestFormFactorClassification();
  TestMobileControlSizing();
  TestLiveHostApi();
  std::cout << "application_device_mobile_test PASSED\n";
  return 0;
}
