// Shared unsupported-platform stub implementation.

#include "../../../view_controls.h"

#ifndef NATIVEAPI_EXCLUDE_VIEW_CONTROLS

#include <functional>
#include <string>
#include <vector>

#include "../../../view_impl.h"

namespace nativeapi {
namespace detail {

ViewInternal::NativeControl CreateNativeToggle(bool) { return ViewInternal::NativeControl{nullptr}; }
void ApplyNativeToggleChecked(ViewInternal::Impl&, bool) {}
bool TryReadNativeToggleChecked(const ViewInternal::Impl&, bool*) { return false; }
void HookNativeToggle(ViewInternal::Impl&, std::function<void(bool)>) {}

ViewInternal::NativeControl CreateNativeCheckbox(const std::string&, bool) {
  return ViewInternal::NativeControl{nullptr};
}
void ApplyNativeCheckboxText(ViewInternal::Impl&, const std::string&) {}
void ApplyNativeCheckboxChecked(ViewInternal::Impl&, bool) {}
bool TryReadNativeCheckboxChecked(const ViewInternal::Impl&, bool*) { return false; }
void HookNativeCheckbox(ViewInternal::Impl&, std::function<void(bool)>) {}

ViewInternal::NativeControl CreateNativeSlider(double, double, double) {
  return ViewInternal::NativeControl{nullptr};
}
void ApplyNativeSliderRange(ViewInternal::Impl&, double, double) {}
void ApplyNativeSliderValue(ViewInternal::Impl&, double) {}
void ApplyNativeSliderStep(ViewInternal::Impl&, double, double, double) {}
void HookNativeSlider(ViewInternal::Impl&, std::function<void(double)>) {}

ViewInternal::NativeControl CreateNativePicker() { return ViewInternal::NativeControl{nullptr}; }
void ApplyNativePickerItems(ViewInternal::Impl&, const std::vector<std::string>&, int) {}
void ApplyNativePickerSelectedIndex(ViewInternal::Impl&, int) {}
bool TryReadNativePickerSelectedIndex(const ViewInternal::Impl&, int*) { return false; }
void HookNativePicker(ViewInternal::Impl&, std::function<void(int)>) {}

ViewInternal::NativeControl CreateNativeProgressBar(double) {
  return ViewInternal::NativeControl{nullptr};
}
void ApplyNativeProgressBarValue(ViewInternal::Impl&, double) {}
void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl&, bool) {}

ViewInternal::NativeControl CreateNativeSeparator(SeparatorOrientation) {
  return ViewInternal::NativeControl{nullptr};
}
void ApplyNativeSeparatorOrientation(ViewInternal::Impl&, SeparatorOrientation) {}

}  // namespace detail
}  // namespace nativeapi

#endif  // NATIVEAPI_EXCLUDE_VIEW_CONTROLS
