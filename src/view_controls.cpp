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
bool TryReadNativeToggleChecked(const ViewInternal::Impl& impl, bool* out_checked);
void HookNativeToggle(ViewInternal::Impl& impl, std::function<void(bool)> on_change);

ViewInternal::NativeControl CreateNativeCheckbox(const std::string& text, bool is_checked);
void ApplyNativeCheckboxText(ViewInternal::Impl& impl, const std::string& text);
void ApplyNativeCheckboxChecked(ViewInternal::Impl& impl, bool is_checked);
bool TryReadNativeCheckboxChecked(const ViewInternal::Impl& impl, bool* out_checked);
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
bool TryReadNativePickerSelectedIndex(const ViewInternal::Impl& impl, int* out_index);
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

template <typename Owner,
          typename Value,
          typename Event,
          void (*HookFn)(ViewInternal::Impl&, std::function<void(Value)>)>
struct ControlHook {
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(Value)> handler;

  template <typename ApplyFn>
  void Sync(Owner& owner, ApplyFn&& apply_fn) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) return;
    hooked = want;
    if (want) {
      HookFn(ViewInternal::Of(owner),
             [this, &owner, apply = std::forward<ApplyFn>(apply_fn)](Value raw) {
               if (suppress_events) return;
               const Value next = apply(raw);
               auto keep_alive = owner.weak_from_this().lock();
               auto cb = handler;
               if (listening) {
                 ViewInternal::Of(owner).Emit(Event(owner.GetId(), next));
                 ViewInternal::Of(owner).NotifyInteractionStateChanged();
               }
               if (cb) cb(next);
             });
    } else {
      HookFn(ViewInternal::Of(owner), {});
    }
  }

  void Unhook(Owner& owner) {
    if (!hooked) return;
    hooked = false;
    HookFn(ViewInternal::Of(owner), {});
  }

  template <typename Fn>
  void Suppress(Fn&& fn) {
    suppress_events = true;
    fn();
    suppress_events = false;
  }
};

}  // namespace

// ---------------------------------------------------------------------------
// Toggle
// ---------------------------------------------------------------------------

struct Toggle::ControlState
    : ControlHook<Toggle, bool, ToggleChangedEvent, detail::HookNativeToggle> {
  bool checked = false;
  void UpdateHook(Toggle& owner) {
    Sync(owner, [this](bool next) { return checked = next; });
  }
};

Toggle::Toggle(bool is_checked)
    : View(detail::CreateNativeToggle(is_checked)),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->checked = is_checked;
}

Toggle::~Toggle() {
  if (control_state_) control_state_->Unhook(*this);
}

void Toggle::SetChecked(bool is_checked) {
  control_state_->checked = is_checked;
  control_state_->Suppress([&] {
    detail::ApplyNativeToggleChecked(ViewInternal::Of(*this), is_checked);
  });
  ViewInternal::Of(*this).NotifyInteractionStateChanged();
}

bool Toggle::IsChecked() const {
  bool native_checked = false;
  if (detail::TryReadNativeToggleChecked(ViewInternal::Of(*const_cast<Toggle*>(this)),
                                         &native_checked)) {
    return native_checked;
  }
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

struct Checkbox::ControlState
    : ControlHook<Checkbox, bool, CheckboxChangedEvent, detail::HookNativeCheckbox> {
  std::string text;
  bool checked = false;
  void UpdateHook(Checkbox& owner) {
    Sync(owner, [this](bool next) { return checked = next; });
  }
};

Checkbox::Checkbox(const std::string& text, bool is_checked)
    : View(detail::CreateNativeCheckbox(text, is_checked)),
      control_state_(std::make_unique<ControlState>()) {
  control_state_->text = text;
  control_state_->checked = is_checked;
}

Checkbox::~Checkbox() {
  if (control_state_) control_state_->Unhook(*this);
}

void Checkbox::SetText(const std::string& text) {
  if (control_state_->text == text) return;
  control_state_->text = text;
  detail::ApplyNativeCheckboxText(ViewInternal::Of(*this), text);
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
}

std::string Checkbox::GetText() const { return control_state_->text; }

void Checkbox::SetChecked(bool is_checked) {
  control_state_->checked = is_checked;
  control_state_->Suppress([&] {
    detail::ApplyNativeCheckboxChecked(ViewInternal::Of(*this), is_checked);
  });
  ViewInternal::Of(*this).NotifyInteractionStateChanged();
}

bool Checkbox::IsChecked() const {
  bool native_checked = false;
  if (detail::TryReadNativeCheckboxChecked(ViewInternal::Of(*const_cast<Checkbox*>(this)),
                                           &native_checked)) {
    return native_checked;
  }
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

struct Slider::ControlState
    : ControlHook<Slider, double, SliderValueChangedEvent, detail::HookNativeSlider> {
  double min_value = 0.0;
  double max_value = 1.0;
  double value = 0.0;
  double step = 0.0;
  void UpdateHook(Slider& owner) {
    Sync(owner, [this](double raw) {
      return value = SnapAndClampSlider(raw, min_value, max_value, step);
    });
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
  if (control_state_) control_state_->Unhook(*this);
}

void Slider::SetValue(double value) {
  const double next = SnapAndClampSlider(value, control_state_->min_value,
                                         control_state_->max_value, control_state_->step);
  control_state_->value = next;
  control_state_->Suppress([&] {
    detail::ApplyNativeSliderValue(ViewInternal::Of(*this), next);
  });
}

double Slider::GetValue() const { return control_state_->value; }

void Slider::SetRange(double min_value, double max_value) {
  const double safe_min = SanitizeFinite(min_value, 0.0);
  const double safe_max = std::max(safe_min, SanitizeFinite(max_value, safe_min));
  control_state_->min_value = safe_min;
  control_state_->max_value = safe_max;
  control_state_->value =
      SnapAndClampSlider(control_state_->value, safe_min, safe_max, control_state_->step);
  control_state_->Suppress([&] {
    detail::ApplyNativeSliderRange(ViewInternal::Of(*this), safe_min, safe_max);
    detail::ApplyNativeSliderStep(ViewInternal::Of(*this), control_state_->step, safe_min, safe_max);
    detail::ApplyNativeSliderValue(ViewInternal::Of(*this), control_state_->value);
  });
}

double Slider::GetMinimumValue() const { return control_state_->min_value; }
double Slider::GetMaximumValue() const { return control_state_->max_value; }

void Slider::SetStep(double step) {
  const double safe_step = (std::isfinite(step) && step > 0.0) ? step : 0.0;
  control_state_->step = safe_step;
  control_state_->value = SnapAndClampSlider(control_state_->value, control_state_->min_value,
                                             control_state_->max_value, safe_step);
  control_state_->Suppress([&] {
    detail::ApplyNativeSliderStep(ViewInternal::Of(*this), safe_step, control_state_->min_value,
                                  control_state_->max_value);
    detail::ApplyNativeSliderValue(ViewInternal::Of(*this), control_state_->value);
  });
}

double Slider::GetStep() const { return control_state_->step; }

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

struct Picker::ControlState
    : ControlHook<Picker, int, PickerSelectionChangedEvent, detail::HookNativePicker> {
  std::vector<std::string> items;
  int selected_index = -1;
  void UpdateHook(Picker& owner) {
    Sync(owner, [this](int next) {
      return selected_index = (next >= 0 && next < static_cast<int>(items.size())) ? next : -1;
    });
  }
};

Picker::Picker()
    : View(detail::CreateNativePicker()), control_state_(std::make_unique<ControlState>()) {}

Picker::~Picker() {
  if (control_state_) control_state_->Unhook(*this);
}

void Picker::SetItems(const std::vector<std::string>& items) {
  control_state_->items = items;
  if (control_state_->selected_index >= static_cast<int>(items.size())) {
    control_state_->selected_index = items.empty() ? -1 : static_cast<int>(items.size()) - 1;
  }
  control_state_->Suppress([&] {
    detail::ApplyNativePickerItems(ViewInternal::Of(*this), control_state_->items,
                                   control_state_->selected_index);
  });
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
  ViewInternal::Of(*this).NotifyInteractionStateChanged();
}

std::vector<std::string> Picker::GetItems() const { return control_state_->items; }

void Picker::SetSelectedIndex(int index) {
  const int count = static_cast<int>(control_state_->items.size());
  const int next = (index >= 0 && index < count) ? index : -1;
  control_state_->selected_index = next;
  control_state_->Suppress([&] {
    detail::ApplyNativePickerSelectedIndex(ViewInternal::Of(*this), next);
  });
  ViewInternal::Of(*this).NotifyInteractionStateChanged();
}

int Picker::GetSelectedIndex() const {
  int native_index = -1;
  if (detail::TryReadNativePickerSelectedIndex(ViewInternal::Of(*const_cast<Picker*>(this)),
                                               &native_index)) {
    const int count = static_cast<int>(control_state_->items.size());
    return (native_index >= 0 && native_index < count) ? native_index : -1;
  }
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

double ProgressBar::GetValue() const { return control_state_->value; }

void ProgressBar::SetIndeterminate(bool is_indeterminate) {
  control_state_->indeterminate = is_indeterminate;
  detail::ApplyNativeProgressBarIndeterminate(ViewInternal::Of(*this), is_indeterminate);
}

bool ProgressBar::IsIndeterminate() const { return control_state_->indeterminate; }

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
  if (control_state_->orientation == orientation) return;
  control_state_->orientation = orientation;
  detail::ApplyNativeSeparatorOrientation(ViewInternal::Of(*this), orientation);
  ViewInternal::Of(*this).InvalidateIntrinsicSize();
}

SeparatorOrientation Separator::GetOrientation() const { return control_state_->orientation; }

}  // namespace nativeapi
