// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "haptics_c.h"
#include "capi_helpers.h"
#include "../haptics.h"

bool native_haptics_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_haptics_is_supported", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().IsSupported(); });
}

bool native_haptics_is_custom_vibration_supported(void) {
  return nativeapi::capi::Call<bool>("native_haptics_is_custom_vibration_supported", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().IsCustomVibrationSupported(); });
}

void native_haptics_prepare(void) {
  nativeapi::capi::CallVoid("native_haptics_prepare", [&]() { nativeapi::Haptics::GetInstance().Prepare(); });
}

bool native_haptics_impact(native_haptic_impact_style_t style) {
  return nativeapi::capi::Call<bool>("native_haptics_impact", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().Impact(to_cpp_haptic_impact_style(style)); });
}

bool native_haptics_notify(native_haptic_notification_type_t type) {
  return nativeapi::capi::Call<bool>("native_haptics_notify", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().Notify(to_cpp_haptic_notification_type(type)); });
}

bool native_haptics_selection_changed(void) {
  return nativeapi::capi::Call<bool>("native_haptics_selection_changed", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().SelectionChanged(); });
}

bool native_haptics_vibrate(long long duration_ms, double intensity) {
  return nativeapi::capi::Call<bool>("native_haptics_vibrate", false, [&]() -> bool { return nativeapi::Haptics::GetInstance().Vibrate(duration_ms, intensity); });
}

void native_haptics_cancel(void) {
  nativeapi::capi::CallVoid("native_haptics_cancel", [&]() { nativeapi::Haptics::GetInstance().Cancel(); });
}

