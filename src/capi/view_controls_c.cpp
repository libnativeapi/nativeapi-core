// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "view_controls_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "../foundation/handle_table.h"
#include "../view.h"
#include "view_c.h"
#include "../view_controls.h"

native_toggle_t native_toggle_create(bool is_checked) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Toggle>(is_checked));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_create: unexpected exception");
    return 0;
  }
}

void native_toggle_set_checked(native_toggle_t toggle, bool is_checked) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Toggle>(toggle);
  if (!self) {
    return;
  }
  try {
    self->SetChecked(is_checked);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_set_checked: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_set_checked: unexpected exception");
    return;
  }
}

bool native_toggle_is_checked(native_toggle_t toggle) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Toggle>(toggle);
  if (!self) {
    return false;
  }
  try {
    return self->IsChecked();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_is_checked: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_is_checked: unexpected exception");
    return false;
  }
}

void native_toggle_set_changed_handler(native_toggle_t toggle, native_toggle_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Toggle>(toggle);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(bool)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](bool arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetChangedHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_set_changed_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_toggle_set_changed_handler: unexpected exception");
    return;
  }
}

void native_toggle_free(native_toggle_t toggle) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(toggle);
}

native_checkbox_t native_checkbox_create(const char* text, bool is_checked) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Checkbox>(std::string(text ? text : ""), is_checked));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_create: unexpected exception");
    return 0;
  }
}

void native_checkbox_set_text(native_checkbox_t checkbox, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Checkbox>(checkbox);
  if (!self) {
    return;
  }
  try {
    self->SetText(std::string(text ? text : ""));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_text: unexpected exception");
    return;
  }
}

char* native_checkbox_get_text(native_checkbox_t checkbox) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Checkbox>(checkbox);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetText());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_get_text: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_get_text: unexpected exception");
    return nullptr;
  }
}

void native_checkbox_set_checked(native_checkbox_t checkbox, bool is_checked) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Checkbox>(checkbox);
  if (!self) {
    return;
  }
  try {
    self->SetChecked(is_checked);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_checked: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_checked: unexpected exception");
    return;
  }
}

bool native_checkbox_is_checked(native_checkbox_t checkbox) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Checkbox>(checkbox);
  if (!self) {
    return false;
  }
  try {
    return self->IsChecked();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_is_checked: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_is_checked: unexpected exception");
    return false;
  }
}

void native_checkbox_set_changed_handler(native_checkbox_t checkbox, native_checkbox_set_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Checkbox>(checkbox);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(bool)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](bool arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetChangedHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_changed_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_checkbox_set_changed_handler: unexpected exception");
    return;
  }
}

void native_checkbox_free(native_checkbox_t checkbox) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(checkbox);
}

native_slider_t native_slider_create(double min_value, double max_value, double value) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Slider>(min_value, max_value, value));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_create: unexpected exception");
    return 0;
  }
}

void native_slider_set_value(native_slider_t slider, double value) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return;
  }
  try {
    self->SetValue(value);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_value: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_value: unexpected exception");
    return;
  }
}

double native_slider_get_value(native_slider_t slider) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return 0;
  }
  try {
    return self->GetValue();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_value: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_value: unexpected exception");
    return 0;
  }
}

void native_slider_set_range(native_slider_t slider, double min_value, double max_value) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return;
  }
  try {
    self->SetRange(min_value, max_value);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_range: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_range: unexpected exception");
    return;
  }
}

double native_slider_get_minimum_value(native_slider_t slider) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return 0;
  }
  try {
    return self->GetMinimumValue();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_minimum_value: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_minimum_value: unexpected exception");
    return 0;
  }
}

double native_slider_get_maximum_value(native_slider_t slider) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return 0;
  }
  try {
    return self->GetMaximumValue();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_maximum_value: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_maximum_value: unexpected exception");
    return 0;
  }
}

void native_slider_set_step(native_slider_t slider, double step) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return;
  }
  try {
    self->SetStep(step);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_step: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_step: unexpected exception");
    return;
  }
}

double native_slider_get_step(native_slider_t slider) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return 0;
  }
  try {
    return self->GetStep();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_step: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_get_step: unexpected exception");
    return 0;
  }
}

void native_slider_set_value_changed_handler(native_slider_t slider, native_slider_set_value_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Slider>(slider);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(double)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](double arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetValueChangedHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_value_changed_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_slider_set_value_changed_handler: unexpected exception");
    return;
  }
}

void native_slider_free(native_slider_t slider) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(slider);
}

native_picker_t native_picker_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Picker>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_create: unexpected exception");
    return 0;
  }
}

void native_picker_set_items(native_picker_t picker, native_string_list_t items) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Picker>(picker);
  if (!self) {
    return;
  }
  try {
    std::vector<std::string> items_cpp;
    for (long i = 0; i < items.count; ++i) {
      items_cpp.emplace_back(items.items[i] ? items.items[i] : "");
    }
    self->SetItems(items_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_items: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_items: unexpected exception");
    return;
  }
}

native_string_list_t native_picker_get_items(native_picker_t picker) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Picker>(picker);
  if (!self) {
    native_string_list_t empty = {};
    return empty;
  }
  try {
    return to_c_string_list(self->GetItems());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_get_items: unexpected exception: " << e.what());
    native_string_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_get_items: unexpected exception");
    native_string_list_t empty = {};
    return empty;
  }
}

void native_picker_set_selected_index(native_picker_t picker, int index) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Picker>(picker);
  if (!self) {
    return;
  }
  try {
    self->SetSelectedIndex(index);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_selected_index: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_selected_index: unexpected exception");
    return;
  }
}

int native_picker_get_selected_index(native_picker_t picker) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Picker>(picker);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSelectedIndex();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_get_selected_index: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_get_selected_index: unexpected exception");
    return 0;
  }
}

void native_picker_set_selection_changed_handler(native_picker_t picker, native_picker_set_selection_changed_handler_callback_t handler, void* handler_user_data, native_release_user_data_t handler_release_user_data) {
  auto handler_holder = nativeapi::capi::UserData::Make(handler_user_data, handler_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Picker>(picker);
  if (!self) {
    return;
  }
  try {
    std::optional<std::function<void(int)>> handler_cpp;
    if (handler) {
      handler_cpp = [handler, handler_holder](int arg0) { if (!handler_holder->revoked()) handler(arg0, handler_holder->get()); };
    }
    self->SetSelectionChangedHandler(handler_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_selection_changed_handler: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_picker_set_selection_changed_handler: unexpected exception");
    return;
  }
}

void native_picker_free(native_picker_t picker) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(picker);
}

native_progress_bar_t native_progress_bar_create(double value) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::ProgressBar>(value));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_create: unexpected exception");
    return 0;
  }
}

void native_progress_bar_set_value(native_progress_bar_t progress_bar, double value) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ProgressBar>(progress_bar);
  if (!self) {
    return;
  }
  try {
    self->SetValue(value);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_set_value: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_set_value: unexpected exception");
    return;
  }
}

double native_progress_bar_get_value(native_progress_bar_t progress_bar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ProgressBar>(progress_bar);
  if (!self) {
    return 0;
  }
  try {
    return self->GetValue();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_get_value: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_get_value: unexpected exception");
    return 0;
  }
}

void native_progress_bar_set_indeterminate(native_progress_bar_t progress_bar, bool is_indeterminate) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ProgressBar>(progress_bar);
  if (!self) {
    return;
  }
  try {
    self->SetIndeterminate(is_indeterminate);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_set_indeterminate: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_set_indeterminate: unexpected exception");
    return;
  }
}

bool native_progress_bar_is_indeterminate(native_progress_bar_t progress_bar) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ProgressBar>(progress_bar);
  if (!self) {
    return false;
  }
  try {
    return self->IsIndeterminate();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_is_indeterminate: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_progress_bar_is_indeterminate: unexpected exception");
    return false;
  }
}

void native_progress_bar_free(native_progress_bar_t progress_bar) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(progress_bar);
}

native_separator_t native_separator_create(native_separator_orientation_t orientation) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Separator>(to_cpp_separator_orientation(orientation)));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_create: unexpected exception");
    return 0;
  }
}

void native_separator_set_orientation(native_separator_t separator, native_separator_orientation_t orientation) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Separator>(separator);
  if (!self) {
    return;
  }
  try {
    self->SetOrientation(to_cpp_separator_orientation(orientation));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_set_orientation: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_set_orientation: unexpected exception");
    return;
  }
}

native_separator_orientation_t native_separator_get_orientation(native_separator_t separator) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Separator>(separator);
  if (!self) {
    return (native_separator_orientation_t)NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL;
  }
  try {
    return to_c_separator_orientation(self->GetOrientation());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_get_orientation: unexpected exception: " << e.what());
    return (native_separator_orientation_t)NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_separator_get_orientation: unexpected exception");
    return (native_separator_orientation_t)NATIVE_SEPARATOR_ORIENTATION_HORIZONTAL;
  }
}

void native_separator_free(native_separator_t separator) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(separator);
}

