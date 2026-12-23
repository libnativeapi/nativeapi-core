// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "view_controls_c.h"
#include "capi_helpers.h"
#include "../view.h"
#include "view_c.h"
#include "../view_controls.h"

native_toggle_t native_toggle_create(bool is_checked) {
  return nativeapi::capi::Call<native_toggle_t>("native_toggle_create", 0, [&]() -> native_toggle_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Toggle>(is_checked)); });
}

void native_toggle_set_checked(native_toggle_t toggle, bool is_checked) {
  nativeapi::capi::WithHandleVoid<nativeapi::Toggle>(toggle, "native_toggle_set_checked", [&](const auto& self) { self->SetChecked(is_checked); });
}

bool native_toggle_is_checked(native_toggle_t toggle) {
  return nativeapi::capi::WithHandle<nativeapi::Toggle, bool>(toggle, "native_toggle_is_checked", false, [&](const auto& self) -> bool { return self->IsChecked(); });
}

void native_toggle_set_changed_handler(native_toggle_t toggle, native_toggle_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::Toggle>(toggle, "native_toggle_set_changed_handler", [&](const auto& self) {
    std::optional<std::function<void(bool)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](bool arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetChangedHandler(handler_cpp);
  });
}

void native_toggle_free(native_toggle_t toggle) { nativeapi::capi::Release(toggle); }

native_checkbox_t native_checkbox_create(const char* text, bool is_checked) {
  return nativeapi::capi::Call<native_checkbox_t>("native_checkbox_create", 0, [&]() -> native_checkbox_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Checkbox>(std::string(text ? text : ""), is_checked)); });
}

void native_checkbox_set_text(native_checkbox_t checkbox, const char* text) {
  nativeapi::capi::WithHandleVoid<nativeapi::Checkbox>(checkbox, "native_checkbox_set_text", [&](const auto& self) { self->SetText(std::string(text ? text : "")); });
}

char* native_checkbox_get_text(native_checkbox_t checkbox) {
  return nativeapi::capi::WithHandle<nativeapi::Checkbox, char*>(checkbox, "native_checkbox_get_text", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetText()); });
}

void native_checkbox_set_checked(native_checkbox_t checkbox, bool is_checked) {
  nativeapi::capi::WithHandleVoid<nativeapi::Checkbox>(checkbox, "native_checkbox_set_checked", [&](const auto& self) { self->SetChecked(is_checked); });
}

bool native_checkbox_is_checked(native_checkbox_t checkbox) {
  return nativeapi::capi::WithHandle<nativeapi::Checkbox, bool>(checkbox, "native_checkbox_is_checked", false, [&](const auto& self) -> bool { return self->IsChecked(); });
}

void native_checkbox_set_changed_handler(native_checkbox_t checkbox, native_checkbox_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::Checkbox>(checkbox, "native_checkbox_set_changed_handler", [&](const auto& self) {
    std::optional<std::function<void(bool)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](bool arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetChangedHandler(handler_cpp);
  });
}

void native_checkbox_free(native_checkbox_t checkbox) { nativeapi::capi::Release(checkbox); }

native_slider_t native_slider_create(double min_value, double max_value, double value) {
  return nativeapi::capi::Call<native_slider_t>("native_slider_create", 0, [&]() -> native_slider_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Slider>(min_value, max_value, value)); });
}

void native_slider_set_value(native_slider_t slider, double value) {
  nativeapi::capi::WithHandleVoid<nativeapi::Slider>(slider, "native_slider_set_value", [&](const auto& self) { self->SetValue(value); });
}

double native_slider_get_value(native_slider_t slider) {
  return nativeapi::capi::WithHandle<nativeapi::Slider, double>(slider, "native_slider_get_value", 0, [&](const auto& self) -> double { return self->GetValue(); });
}

void native_slider_set_range(native_slider_t slider, double min_value, double max_value) {
  nativeapi::capi::WithHandleVoid<nativeapi::Slider>(slider, "native_slider_set_range", [&](const auto& self) { self->SetRange(min_value, max_value); });
}

double native_slider_get_minimum_value(native_slider_t slider) {
  return nativeapi::capi::WithHandle<nativeapi::Slider, double>(slider, "native_slider_get_minimum_value", 0, [&](const auto& self) -> double { return self->GetMinimumValue(); });
}

double native_slider_get_maximum_value(native_slider_t slider) {
  return nativeapi::capi::WithHandle<nativeapi::Slider, double>(slider, "native_slider_get_maximum_value", 0, [&](const auto& self) -> double { return self->GetMaximumValue(); });
}

void native_slider_set_step(native_slider_t slider, double step) {
  nativeapi::capi::WithHandleVoid<nativeapi::Slider>(slider, "native_slider_set_step", [&](const auto& self) { self->SetStep(step); });
}

double native_slider_get_step(native_slider_t slider) {
  return nativeapi::capi::WithHandle<nativeapi::Slider, double>(slider, "native_slider_get_step", 0, [&](const auto& self) -> double { return self->GetStep(); });
}

void native_slider_set_value_changed_handler(native_slider_t slider, native_slider_set_value_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::Slider>(slider, "native_slider_set_value_changed_handler", [&](const auto& self) {
    std::optional<std::function<void(double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetValueChangedHandler(handler_cpp);
  });
}

void native_slider_free(native_slider_t slider) { nativeapi::capi::Release(slider); }

native_picker_t native_picker_create(void) {
  return nativeapi::capi::Call<native_picker_t>("native_picker_create", 0, [&]() -> native_picker_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Picker>()); });
}

void native_picker_set_items(native_picker_t picker, native_string_list_t items) {
  nativeapi::capi::WithHandleVoid<nativeapi::Picker>(picker, "native_picker_set_items", [&](const auto& self) {
    std::vector<std::string> items_cpp;
    for (long i = 0; i < items.count; ++i) {
      items_cpp.emplace_back(items.items[i] ? items.items[i] : "");
    }
    self->SetItems(items_cpp);
  });
}

native_string_list_t native_picker_get_items(native_picker_t picker) {
  return nativeapi::capi::WithHandle<nativeapi::Picker, native_string_list_t>(picker, "native_picker_get_items", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetItems()); });
}

void native_picker_set_selected_index(native_picker_t picker, int index) {
  nativeapi::capi::WithHandleVoid<nativeapi::Picker>(picker, "native_picker_set_selected_index", [&](const auto& self) { self->SetSelectedIndex(index); });
}

int native_picker_get_selected_index(native_picker_t picker) {
  return nativeapi::capi::WithHandle<nativeapi::Picker, int>(picker, "native_picker_get_selected_index", 0, [&](const auto& self) -> int { return self->GetSelectedIndex(); });
}

void native_picker_set_selection_changed_handler(native_picker_t picker, native_picker_set_selection_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::Picker>(picker, "native_picker_set_selection_changed_handler", [&](const auto& self) {
    std::optional<std::function<void(int)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](int arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetSelectionChangedHandler(handler_cpp);
  });
}

void native_picker_free(native_picker_t picker) { nativeapi::capi::Release(picker); }

native_progress_bar_t native_progress_bar_create(double value) {
  return nativeapi::capi::Call<native_progress_bar_t>("native_progress_bar_create", 0, [&]() -> native_progress_bar_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::ProgressBar>(value)); });
}

void native_progress_bar_set_value(native_progress_bar_t progress_bar, double value) {
  nativeapi::capi::WithHandleVoid<nativeapi::ProgressBar>(progress_bar, "native_progress_bar_set_value", [&](const auto& self) { self->SetValue(value); });
}

double native_progress_bar_get_value(native_progress_bar_t progress_bar) {
  return nativeapi::capi::WithHandle<nativeapi::ProgressBar, double>(progress_bar, "native_progress_bar_get_value", 0, [&](const auto& self) -> double { return self->GetValue(); });
}

void native_progress_bar_set_indeterminate(native_progress_bar_t progress_bar, bool is_indeterminate) {
  nativeapi::capi::WithHandleVoid<nativeapi::ProgressBar>(progress_bar, "native_progress_bar_set_indeterminate", [&](const auto& self) { self->SetIndeterminate(is_indeterminate); });
}

bool native_progress_bar_is_indeterminate(native_progress_bar_t progress_bar) {
  return nativeapi::capi::WithHandle<nativeapi::ProgressBar, bool>(progress_bar, "native_progress_bar_is_indeterminate", false, [&](const auto& self) -> bool { return self->IsIndeterminate(); });
}

void native_progress_bar_free(native_progress_bar_t progress_bar) { nativeapi::capi::Release(progress_bar); }

native_separator_t native_separator_create(native_separator_orientation_t orientation) {
  return nativeapi::capi::Call<native_separator_t>("native_separator_create", 0, [&]() -> native_separator_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Separator>(to_cpp_separator_orientation(orientation))); });
}

void native_separator_set_orientation(native_separator_t separator, native_separator_orientation_t orientation) {
  nativeapi::capi::WithHandleVoid<nativeapi::Separator>(separator, "native_separator_set_orientation", [&](const auto& self) { self->SetOrientation(to_cpp_separator_orientation(orientation)); });
}

native_separator_orientation_t native_separator_get_orientation(native_separator_t separator) {
  return nativeapi::capi::WithHandle<nativeapi::Separator, native_separator_orientation_t>(separator, "native_separator_get_orientation", static_cast<native_separator_orientation_t>(NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL), [&](const auto& self) -> native_separator_orientation_t { return to_c_separator_orientation(self->GetOrientation()); });
}

void native_separator_free(native_separator_t separator) { nativeapi::capi::Release(separator); }

