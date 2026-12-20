#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "view.h"

namespace nativeapi {

/**
 * @brief Orientation of a visual Separator line.
 */
enum class SeparatorOrientation {
  Horizontal,  ///< Horizontal divider line (default).
  Vertical     ///< Vertical divider line.
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

/**
 * @brief Emitted when a Toggle's checked state changes through user input.
 */
class ToggleChangedEvent : public ViewEvent {
 public:
  ToggleChangedEvent(ViewId view_id, bool checked) : ViewEvent(view_id), checked_(checked) {}

  /** @brief Gets the new checked state. */
  bool GetChecked() const { return checked_; }

  std::string GetTypeName() const override { return "ToggleChangedEvent"; }

 private:
  bool checked_;
};

/**
 * @brief Emitted when a Checkbox's checked state changes through user input.
 */
class CheckboxChangedEvent : public ViewEvent {
 public:
  CheckboxChangedEvent(ViewId view_id, bool checked) : ViewEvent(view_id), checked_(checked) {}

  /** @brief Gets the new checked state. */
  bool GetChecked() const { return checked_; }

  std::string GetTypeName() const override { return "CheckboxChangedEvent"; }

 private:
  bool checked_;
};

/**
 * @brief Emitted when a Slider's value changes through user input.
 */
class SliderValueChangedEvent : public ViewEvent {
 public:
  SliderValueChangedEvent(ViewId view_id, double value) : ViewEvent(view_id), value_(value) {}

  /** @brief Gets the new slider value. */
  double GetValue() const { return value_; }

  std::string GetTypeName() const override { return "SliderValueChangedEvent"; }

 private:
  double value_;
};

/**
 * @brief Emitted when a Picker's selected index changes through user input.
 */
class PickerSelectionChangedEvent : public ViewEvent {
 public:
  PickerSelectionChangedEvent(ViewId view_id, int selected_index)
      : ViewEvent(view_id), selected_index_(selected_index) {}

  /** @brief Gets the newly selected zero-based index, or -1 if none. */
  int GetSelectedIndex() const { return selected_index_; }

  std::string GetTypeName() const override { return "PickerSelectionChangedEvent"; }

 private:
  int selected_index_;
};

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------

/**
 * @class Toggle
 * @brief On/off switch control.
 *
 * Emits ToggleChangedEvent (and invokes SetChangedHandler() if installed) when
 * toggled by the user. Programmatic SetChecked() updates the state without
 * emitting an event.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSSwitch
 * - Windows: ✅ Fully supported - WinUI 3 ToggleSwitch or Win32 auto-checkbox fallback
 * - Linux: ✅ Fully supported - GTK GtkSwitch
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class Toggle : public View {
 public:
  /**
   * @brief Creates a toggle switch.
   * @param is_checked Initial checked state (false by default).
   */
  explicit Toggle(bool is_checked = false);
  virtual ~Toggle();

  /**
   * @brief Sets the toggle's checked state.
   * @param is_checked true for on, false for off.
   */
  void SetChecked(bool is_checked);

  /**
   * @brief Checks if the toggle is currently on.
   * @return true when on, false when off.
   */
  bool IsChecked() const;

  /**
   * @brief Sets a callback invoked when the user toggles the switch.
   * @param handler Callback receiving the new checked state, or std::nullopt to clear.
   */
  void SetChangedHandler(std::optional<std::function<void(bool)>> handler);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

/**
 * @class Checkbox
 * @brief Checkable button with a text label.
 *
 * Emits CheckboxChangedEvent (and invokes SetChangedHandler() if installed)
 * when toggled by the user. Programmatic SetChecked() updates the state
 * without emitting an event.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSButton (NSButtonTypeSwitch)
 * - Windows: ✅ Fully supported - WinUI 3 CheckBox or Win32 BS_AUTOCHECKBOX
 * - Linux: ✅ Fully supported - GTK GtkCheckButton
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class Checkbox : public View {
 public:
  /**
   * @brief Creates a checkbox.
   * @param text Label text next to the checkbox.
   * @param is_checked Initial checked state (false by default).
   */
  explicit Checkbox(const std::string& text = "", bool is_checked = false);
  virtual ~Checkbox();

  /**
   * @brief Sets the checkbox label text.
   * @param text UTF-8 label text.
   */
  void SetText(const std::string& text);

  /**
   * @brief Gets the checkbox label text.
   * @return The current label text.
   */
  std::string GetText() const;

  /**
   * @brief Sets the checkbox's checked state.
   * @param is_checked true for checked, false for unchecked.
   */
  void SetChecked(bool is_checked);

  /**
   * @brief Checks if the checkbox is currently checked.
   * @return true when checked, false when unchecked.
   */
  bool IsChecked() const;

  /**
   * @brief Sets a callback invoked when the user toggles the checkbox.
   * @param handler Callback receiving the new checked state, or std::nullopt to clear.
   */
  void SetChangedHandler(std::optional<std::function<void(bool)>> handler);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

/**
 * @class Slider
 * @brief Continuous or stepped numeric range slider.
 *
 * Emits SliderValueChangedEvent (and invokes SetValueChangedHandler() if
 * installed) when adjusted by the user. Programmatic SetValue() clamps to
 * [GetMinimumValue(), GetMaximumValue()] without emitting an event.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSSlider
 * - Windows: ✅ Fully supported - WinUI 3 Slider or Win32 trackbar control
 * - Linux: ✅ Fully supported - GTK GtkScale
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class Slider : public View {
 public:
  /**
   * @brief Creates a slider.
   * @param min_value Minimum range value (0.0 by default).
   * @param max_value Maximum range value (1.0 by default).
   * @param value Initial value clamped into [min_value, max_value].
   */
  Slider(double min_value = 0.0, double max_value = 1.0, double value = 0.0);
  virtual ~Slider();

  /**
   * @brief Sets the current slider value, clamped to the active range.
   * @param value Desired numeric value.
   */
  void SetValue(double value);

  /**
   * @brief Gets the current slider value.
   * @return Current numeric value within [GetMinimumValue(), GetMaximumValue()].
   */
  double GetValue() const;

  /**
   * @brief Sets the slider's minimum and maximum values.
   * @param min_value Lower bound of the range.
   * @param max_value Upper bound of the range (if < min_value, clamped to min_value).
   */
  void SetRange(double min_value, double max_value);

  /**
   * @brief Gets the minimum slider value.
   * @return Lower bound set by SetRange().
   */
  double GetMinimumValue() const;

  /**
   * @brief Gets the maximum slider value.
   * @return Upper bound set by SetRange().
   */
  double GetMaximumValue() const;

  /**
   * @brief Sets the step increment for discrete snapping.
   * @param step Step size; values <= 0 disable snapping (continuous).
   */
  void SetStep(double step);

  /**
   * @brief Gets the current step increment (0.0 when continuous).
   * @return Step size >= 0.0.
   */
  double GetStep() const;

  /**
   * @brief Sets a callback invoked when the user moves the slider.
   * @param handler Callback receiving the new value, or std::nullopt to clear.
   */
  void SetValueChangedHandler(std::optional<std::function<void(double)>> handler);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

/**
 * @class Picker
 * @brief Single-selection dropdown picker control.
 *
 * Emits PickerSelectionChangedEvent (and invokes SetSelectionChangedHandler()
 * if installed) when the user picks an item. Programmatic SetSelectedIndex()
 * updates selection without emitting an event.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSPopUpButton
 * - Windows: ✅ Fully supported - WinUI 3 ComboBox or Win32 CBS_DROPDOWNLIST
 * - Linux: ✅ Fully supported - GTK 4 GtkDropDown / GTK 3 GtkComboBoxText
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class Picker : public View {
 public:
  /** @brief Creates an empty picker with no selection (-1). */
  Picker();
  virtual ~Picker();

  /**
   * @brief Replaces the list of selectable item titles.
   * @param items Ordered UTF-8 item labels.
   */
  void SetItems(const std::vector<std::string>& items);

  /**
   * @brief Gets the current item titles.
   * @return Ordered list of item labels.
   */
  std::vector<std::string> GetItems() const;

  /**
   * @brief Selects an item by zero-based index, or -1 to clear selection.
   * @param index Item index in [0, item_count - 1], or -1 for no selection.
   */
  void SetSelectedIndex(int index);

  /**
   * @brief Gets the currently selected zero-based index.
   * @return Selected index, or -1 if no item is selected.
   */
  int GetSelectedIndex() const;

  /**
   * @brief Sets a callback invoked when the user selects a different item.
   * @param handler Callback receiving the selected index, or std::nullopt to clear.
   */
  void SetSelectionChangedHandler(std::optional<std::function<void(int)>> handler);

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

/**
 * @class ProgressBar
 * @brief Determinate or indeterminate linear progress indicator.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSProgressIndicator (bar style)
 * - Windows: ✅ Fully supported - WinUI 3 ProgressBar or Win32 PROGRESS_CLASSW
 * - Linux: ✅ Fully supported - GTK GtkProgressBar
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class ProgressBar : public View {
 public:
  /**
   * @brief Creates a linear progress bar.
   * @param value Initial progress fraction clamped to [0.0, 1.0].
   */
  explicit ProgressBar(double value = 0.0);
  virtual ~ProgressBar();

  /**
   * @brief Sets the progress fraction, clamped to [0.0, 1.0].
   * @param value Progress in [0.0, 1.0].
   */
  void SetValue(double value);

  /**
   * @brief Gets the current progress fraction in [0.0, 1.0].
   * @return Progress value.
   */
  double GetValue() const;

  /**
   * @brief Sets whether the progress bar animates in indeterminate mode.
   * @param is_indeterminate true for indeterminate, false for determinate.
   */
  void SetIndeterminate(bool is_indeterminate);

  /**
   * @brief Checks if the progress bar is in indeterminate mode.
   * @return true when indeterminate, false when determinate.
   */
  bool IsIndeterminate() const;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

/**
 * @class Separator
 * @brief Visual divider line separating adjacent content sections.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - AppKit NSBox (NSBoxSeparator)
 * - Windows: ✅ Fully supported - WinUI 3 Border hairline or Win32 STATIC (SS_ETCHEDHORZ /
 *   SS_ETCHEDVERT)
 * - Linux: ✅ Fully supported - GTK GtkSeparator
 * - Android: ❌ Not applicable - Stores state only
 * - iOS: ❌ Not applicable - Stores state only
 * - OpenHarmony: ❌ Not supported - Stores state only
 */
class Separator : public View {
 public:
  /**
   * @brief Creates a separator line.
   * @param orientation Horizontal or vertical orientation (Horizontal by default).
   */
  explicit Separator(SeparatorOrientation orientation = SeparatorOrientation::Horizontal);
  virtual ~Separator();

  /**
   * @brief Sets the separator's orientation.
   * @param orientation Horizontal or vertical orientation.
   */
  void SetOrientation(SeparatorOrientation orientation);

  /**
   * @brief Gets the separator's current orientation.
   * @return Current orientation.
   */
  SeparatorOrientation GetOrientation() const;

 private:
  struct ControlState;
  std::unique_ptr<ControlState> control_state_;
};

}  // namespace nativeapi
