#include "view_controls.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "view_impl.h"

namespace nativeapi {

namespace detail {

// Platform seam implemented in platform/<os>/view_controls_ext_<os>.{cpp,mm}.
ViewInternal::NativeControl CreateNativeToggle(bool is_checked);
void ApplyNativeToggleChecked(ViewInternal::Impl& impl, bool is_checked);
void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change);

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked);
void ApplyNativeCheckboxText(ViewInternal::Impl& impl, const std::string& text);
void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked);
void HookNativeCheckbox(ViewInternal::Impl& impl, std::function<void(bool)> on_change);

ViewInternal::NativeControl CreateNativeSlider(double min_value, double max_value, double value);
void ApplyNativeSliderRange(ViewInternal::Impl& impl, double min_value, double max_value);
void ApplyNativeSliderValue(ViewInternal::Impl& impl, double value);
void ApplyNativeSliderStep(ViewInternal::Impl& impl,
                           double step,
                           double min_value,
                           double max_value);
void HookNativeSlider(ViewInternal::Impl& impl, std::function<void(double)> on_change);

ViewInternal::NativeControl CreateNativePicker();
void ApplyNativePickerItems(ViewInternal::Impl& impl,
                            const std::vector<std::string>& items,
                            int selected_index);
void ApplyNativePickerSelectedIndex(ViewInternal::Impl& impl, int selected_index);
void HookNativePicker(ViewInternal::Impl& impl, std::function<void(int)> on_change);

ViewInternal::NativeControl CreateNativeProgressBar(double value);
void ApplyNativeProgressBarValue(ViewInternal::Impl& impl, double value);
void ApplyNativeProgressBarIndeterminate(ViewInternal::Impl& impl, bool is_indeterminate);

ViewInternal::NativeControl CreateNativeSeparator(SeparatorOrientation orientation);
void ApplyNativeSeparatorOrientation(ViewInternal::Impl& impl, SeparatorOrientation orientation);

}  // namespace detail

namespace {

double SanitizeFinite(double value, double fallback = 0.0) {
  return std::isfinite(value) ? value : fallback;
}

double SnapAndClampSlider(double value, double min_value, double max_value, double step) {
  double clamped = std::clamp(SanitizeFinite(value, min_value), min_value, max_value);
  if (step > 0.0 && max_value > min_value) {
    const double steps = std::round((clamped - min_value) / step);
    clamped = std::clamp(min_value + steps * step, min_value, max_value);
  }
  return clamped;
}

}  // namespace

// ---------------------------------------------------------------------------
// Toggle
// ---------------------------------------------------------------------------

struct Toggle::ControlState {
  bool checked = false;
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(bool)> handler;

  void UpdateHook(Toggle& owner) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) {
      return;
    }
    hooked = want;
    if (want) {
      detail::HookNativeToggle(ViewInternal::Of(owner), [this, &owner](bool next) {
        if (suppress_events) {
          return;
        }
        checked = next;
        auto keep_alive = owner.weak_from_this().lock();
        auto cb = handler;
        if (listening) {
          ViewInternal::Of(owner).Emit(ToggleChangedEvent(owner.GetId(), next));
        }
        if (cb) {
          cb(next);
        }
      });
    } else {
      detail::HookNativeToggle(ViewInternal::Of(owner), {});
    }
  }
};

Toggle::Toggle(bool is_checked)
    : View(detail::CreateNativeToggle(is_checked)),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->checked = is_checked;
}

Toggle::~Toggle() {
  if (control_state_ && control_state_->hooked) {
    control_state_->hooked = false;
    detail::HookNativeToggle(ViewInternal::Of(*this), {});
  }
}

void Toggle::SetChecked(bool is_checked) {
  control_state_->checked = is_checked;
  control_state_->suppress_events = true;
  detail::ApplyNativeToggleChecked(ViewInternal::Of(*this), is_checked);
  control_state_->suppress_events = false;
}

bool Toggle::IsChecked() const {
  return control_state_->checked;
}

void Toggle::SetChangedHandler(std::optional<std::function<void(bool)>> handler) {
  control_state_->handler = handler ? std::move(*handler) : std::function<void(bool)>{};
  control_state_->UpdateHook(*this);
}

void Toggle::StartEventListening() {
  View::StartEventListening();
  control_state_->listening = true;
  control_state_->UpdateHook(*this);
}

void Toggle::StopEventListening() {
  control_state_->listening = false;
  control_state_->UpdateHook(*this);
  View::StopEventListening();
}

// ---------------------------------------------------------------------------
// Checkbox
// ---------------------------------------------------------------------------

struct Checkbox::ControlState {
  std::string text;
  bool checked = false;
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(bool)> handler;

  void UpdateHook(Checkbox& owner) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) {
      return;
    }
    hooked = want;
    if (want) {
      detail::HookNativeCheckbox(ViewInternal::Of(owner), [this, &owner](bool next) {
        if (suppress_events) {
          return;
        }
        checked = next;
        auto keep_alive = owner.weak_from_this().lock();
        auto cb = handler;
        if (listening) {
          ViewInternal::Of(owner).Emit(CheckboxChangedEvent(owner.GetId(), next));
        }
        if (cb) {
          cb(next);
        }
      });
    } else {
      detail::HookNativeCheckbox(ViewInternal::Of(owner), {});
    }
  }
};

Checkbox::Checkbox(const std::string& text, bool is_checked)
    : View(detail::CreateNativeCheckbox(text, is_checked)),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->text = text;
  control_state_->checked = is_checked;
}

Checkbox::~Checkbox() {
  if (control_state_ && control_state_->hooked) {
    control_state_->hooked = false;
    detail::HookNativeCheckbox(ViewInternal::Of(*this), {});
  }
}

void Checkbox::SetText(const std::string& text) {
  if (control_state_->text == text) {
    return;
  }
  control_state_->text = text;
  detail::ApplyNativeCheckboxText(ViewInternal::Of(*this), text);
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
}

std::string Checkbox::GetText() const {
  return control_state_->text;
}

void Checkbox::SetChecked(bool is_checked) {
  control_state_->checked = is_checked;
  control_state_->suppress_events = true;
  detail::ApplyNativeCheckboxChecked(ViewInternal::Of(*this), is_checked);
  control_state_->suppress_events = false;
}

bool Checkbox::IsChecked() const {
  return control_state_->checked;
}

void Checkbox::SetChangedHandler(std::optional<std::function<void(bool)>> handler) {
  control_state_->handler = handler ? std::move(*handler) : std::function<void(bool)>{};
  control_state_->UpdateHook(*this);
}

void Checkbox::StartEventListening() {
  View::StartEventListening();
  control_state_->listening = true;
  control_state_->UpdateHook(*this);
}

void Checkbox::StopEventListening() {
  control_state_->listening = false;
  control_state_->UpdateHook(*this);
  View::StopEventListening();
}

// ---------------------------------------------------------------------------
// Slider
// ---------------------------------------------------------------------------

struct Slider::ControlState {
  double min_value = 0.0;
  double max_value = 1.0;
  double value = 0.0;
  double step = 0.0;
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(double)> handler;

  void UpdateHook(Slider& owner) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) {
      return;
    }
    hooked = want;
    if (want) {
      detail::HookNativeSlider(ViewInternal::Of(owner), [this, &owner](double raw_next) {
        if (suppress_events) {
          return;
        }
        const double next = SnapAndClampSlider(raw_next, min_value, max_value, step);
        value = next;
        auto keep_alive = owner.weak_from_this().lock();
        auto cb = handler;
        if (listening) {
          ViewInternal::Of(owner).Emit(SliderValueChangedEvent(owner.GetId(), next));
        }
        if (cb) {
          cb(next);
        }
      });
    } else {
      detail::HookNativeSlider(ViewInternal::Of(owner), {});
    }
  }
};

Slider::Slider(double min_value, double max_value, double value)
    : View(detail::CreateNativeSlider(
          SanitizeFinite(min_value, 0.0),
          std::max(SanitizeFinite(min_value, 0.0), SanitizeFinite(max_value, 1.0)),
          std::clamp(SanitizeFinite(value, SanitizeFinite(min_value, 0.0)),
                     SanitizeFinite(min_value, 0.0),
                     std::max(SanitizeFinite(min_value, 0.0), SanitizeFinite(max_value, 1.0))))),
      control_state_(std::make_unique<ControlState>()) {
  const double safe_min = SanitizeFinite(min_value, 0.0);
  const double safe_max = std::max(safe_min, SanitizeFinite(max_value, 1.0));
  control_state_->min_value = safe_min;
  control_state_->max_value = safe_max;
  control_state_->value = std::clamp(SanitizeFinite(value, safe_min), safe_min, safe_max);
}

Slider::~Slider() {
  if (control_state_ && control_state_->hooked) {
    control_state_->hooked = false;
    detail::HookNativeSlider(ViewInternal::Of(*this), {});
  }
}

void Slider::SetValue(double value) {
  const double next = SnapAndClampSlider(value, control_state_->min_value,
                                         control_state_->max_value, control_state_->step);
  control_state_->value = next;
  control_state_->suppress_events = true;
  detail::ApplyNativeSliderValue(ViewInternal::Of(*this), next);
  control_state_->suppress_events = false;
}

double Slider::GetValue() const {
  return control_state_->value;
}

void Slider::SetRange(double min_value, double max_value) {
  const double safe_min = SanitizeFinite(min_value, 0.0);
  const double safe_max = std::max(safe_min, SanitizeFinite(max_value, safe_min));
  control_state_->min_value = safe_min;
  control_state_->max_value = safe_max;
  control_state_->value =
      SnapAndClampSlider(control_state_->value, safe_min, safe_max, control_state_->step);
  control_state_->suppress_events = true;
  detail::ApplyNativeSliderRange(ViewInternal::Of(*this), safe_min, safe_max);
  detail::ApplyNativeSliderStep(ViewInternal::Of(*this), control_state_->step, safe_min, safe_max);
  detail::ApplyNativeSliderValue(ViewInternal::Of(*this), control_state_->value);
  control_state_->suppress_events = false;
}

double Slider::GetMinimumValue() const {
  return control_state_->min_value;
}

double Slider::GetMaximumValue() const {
  return control_state_->max_value;
}

void Slider::SetStep(double step) {
  const double safe_step = (std::isfinite(step) && step > 0.0) ? step : 0.0;
  control_state_->step = safe_step;
  control_state_->value = SnapAndClampSlider(control_state_->value, control_state_->min_value,
                                             control_state_->max_value, safe_step);
  control_state_->suppress_events = true;
  detail::ApplyNativeSliderStep(ViewInternal::Of(*this), safe_step, control_state_->min_value,
                                control_state_->max_value);
  detail::ApplyNativeSliderValue(ViewInternal::Of(*this), control_state_->value);
  control_state_->suppress_events = false;
}

double Slider::GetStep() const {
  return control_state_->step;
}

void Slider::SetValueChangedHandler(std::optional<std::function<void(double)>> handler) {
  control_state_->handler = handler ? std::move(*handler) : std::function<void(double)>{};
  control_state_->UpdateHook(*this);
}

void Slider::StartEventListening() {
  View::StartEventListening();
  control_state_->listening = true;
  control_state_->UpdateHook(*this);
}

void Slider::StopEventListening() {
  control_state_->listening = false;
  control_state_->UpdateHook(*this);
  View::StopEventListening();
}

// ---------------------------------------------------------------------------
// Picker
// ---------------------------------------------------------------------------

struct Picker::ControlState {
  std::vector<std::string> items;
  int selected_index = -1;
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(int)> handler;

  void UpdateHook(Picker& owner) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) {
      return;
    }
    hooked = want;
    if (want) {
      detail::HookNativePicker(ViewInternal::Of(owner), [this, &owner](int next) {
        if (suppress_events) {
          return;
        }
        const int clamped =
            (next >= 0 && next < static_cast<int>(items.size())) ? next : -1;
        selected_index = clamped;
        auto keep_alive = owner.weak_from_this().lock();
        auto cb = handler;
        if (listening) {
          ViewInternal::Of(owner).Emit(PickerSelectionChangedEvent(owner.GetId(), clamped));
        }
        if (cb) {
          cb(clamped);
        }
      });
    } else {
      detail::HookNativePicker(ViewInternal::Of(owner), {});
    }
  }
};

Picker::Picker()
    : View(detail::CreateNativePicker()), control_state_(std::make_unique<ControlState>()) {}

Picker::~Picker() {
  if (control_state_ && control_state_->hooked) {
    control_state_->hooked = false;
    detail::HookNativePicker(ViewInternal::Of(*this), {});
  }
}

void Picker::SetItems(const std::vector<std::string>& items) {
  control_state_->items = items;
  if (control_state_->selected_index >= static_cast<int>(items.size())) {
    control_state_->selected_index = items.empty() ? -1 : static_cast<int>(items.size()) - 1;
  }
  control_state_->suppress_events = true;
  detail::ApplyNativePickerItems(ViewInternal::Of(*this), control_state_->items,
                                 control_state_->selected_index);
  control_state_->suppress_events = false;
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
}

std::vector<std::string> Picker::GetItems() const {
  return control_state_->items;
}

void Picker::SetSelectedIndex(int index) {
  const int count = static_cast<int>(control_state_->items.size());
  const int next = (index >= 0 && index < count) ? index : -1;
  control_state_->selected_index = next;
  control_state_->suppress_events = true;
  detail::ApplyNativePickerSelectedIndex(ViewInternal::Of(*this), next);
  control_state_->suppress_events = false;
}

int Picker::GetSelectedIndex() const {
  return control_state_->selected_index;
}

void Picker::SetSelectionChangedHandler(std::optional<std::function<void(int)>> handler) {
  control_state_->handler = handler ? std::move(*handler) : std::function<void(int)>{};
  control_state_->UpdateHook(*this);
}

void Picker::StartEventListening() {
  View::StartEventListening();
  control_state_->listening = true;
  control_state_->UpdateHook(*this);
}

void Picker::StopEventListening() {
  control_state_->listening = false;
  control_state_->UpdateHook(*this);
  View::StopEventListening();
}

// ---------------------------------------------------------------------------
// ProgressBar
// ---------------------------------------------------------------------------

struct ProgressBar::ControlState {
  double value = 0.0;
  bool indeterminate = false;
};

ProgressBar::ProgressBar(double value)
    : View(detail::CreateNativeProgressBar(std::clamp(SanitizeFinite(value, 0.0), 0.0, 1.0))),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->value = std::clamp(SanitizeFinite(value, 0.0), 0.0, 1.0);
}

ProgressBar::~ProgressBar() = default;

void ProgressBar::SetValue(double value) {
  const double clamped = std::clamp(SanitizeFinite(value, 0.0), 0.0, 1.0);
  control_state_->value = clamped;
  detail::ApplyNativeProgressBarValue(ViewInternal::Of(*this), clamped);
}

double ProgressBar::GetValue() const {
  return control_state_->value;
}

void ProgressBar::SetIndeterminate(bool is_indeterminate) {
  control_state_->indeterminate = is_indeterminate;
  detail::ApplyNativeProgressBarIndeterminate(ViewInternal::Of(*this), is_indeterminate);
}

bool ProgressBar::IsIndeterminate() const {
  return control_state_->indeterminate;
}

// ---------------------------------------------------------------------------
// Separator
// ---------------------------------------------------------------------------

struct Separator::ControlState {
  SeparatorOrientation orientation = SeparatorOrientation::Horizontal;
};

Separator::Separator(SeparatorOrientation orientation)
    : View(detail::CreateNativeSeparator(orientation)),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->orientation = orientation;
}

Separator::~Separator() = default;

void Separator::SetOrientation(SeparatorOrientation orientation) {
  if (control_state_->orientation == orientation) {
    return;
  }
  control_state_->orientation = orientation;
  detail::ApplyNativeSeparatorOrientation(ViewInternal::Of(*this), orientation);
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
}

SeparatorOrientation Separator::GetOrientation() const {
  return control_state_->orientation;
}

}  // namespace nativeapi
