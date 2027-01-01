// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "font_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../font_manager.h"

void native_font_family_info_free(native_font_family_info_t* value) {
  if (!value) return;
  free_c_str(value->name);
  value->name = nullptr;
  free_c_str(value->display_name);
  value->display_name = nullptr;
}

void native_font_match_options_free(native_font_match_options_t* value) {
  if (!value) return;
  free_c_str(value->font_family);
  value->font_family = nullptr;
  free_c_str(value->sample_text);
  value->sample_text = nullptr;
}

void native_font_match_result_free(native_font_match_result_t* value) {
  if (!value) return;
  free_c_str(value->backend);
  value->backend = nullptr;
  free_c_str(value->requested_family);
  value->requested_family = nullptr;
  free_c_str(value->resolved_family);
  value->resolved_family = nullptr;
  free_c_str(value->resolved_face);
  value->resolved_face = nullptr;
  free_c_str(value->postscript_name);
  value->postscript_name = nullptr;
  native_string_list_free(&value->glyph_fallback_families);
}

void native_font_face_info_free(native_font_face_info_t* value) {
  if (!value) return;
  free_c_str(value->family_name);
  value->family_name = nullptr;
  free_c_str(value->face_name);
  value->face_name = nullptr;
  free_c_str(value->postscript_name);
  value->postscript_name = nullptr;
}

void native_font_family_capabilities_free(native_font_family_capabilities_t* value) {
  if (!value) return;
  free_c_str(value->backend);
  value->backend = nullptr;
  free_c_str(value->requested_family);
  value->requested_family = nullptr;
  free_c_str(value->resolved_family);
  value->resolved_family = nullptr;
  native_string_list_free(&value->face_names);
}

bool native_font_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_font_manager_is_supported", false, [&]() -> bool { return nativeapi::FontManager::GetInstance().IsSupported(); });
}

bool native_font_manager_is_font_matching_supported(void) {
  return nativeapi::capi::Call<bool>("native_font_manager_is_font_matching_supported", false, [&]() -> bool { return nativeapi::FontManager::GetInstance().IsFontMatchingSupported(); });
}

native_string_list_t native_font_manager_get_families(void) {
  return nativeapi::capi::Call<native_string_list_t>("native_font_manager_get_families", native_string_list_t{}, [&]() -> native_string_list_t { return to_c_string_list(nativeapi::FontManager::GetInstance().GetFamilies()); });
}

native_string_map_t native_font_manager_get_family_display_names(void) {
  return nativeapi::capi::Call<native_string_map_t>("native_font_manager_get_family_display_names", native_string_map_t{}, [&]() -> native_string_map_t { return to_c_string_map(nativeapi::FontManager::GetInstance().GetFamilyDisplayNames()); });
}

native_font_family_info_t native_font_manager_get_family_info(const char* family_name) {
  return nativeapi::capi::Call<native_font_family_info_t>("native_font_manager_get_family_info", native_font_family_info_t{}, [&]() -> native_font_family_info_t { return to_c_font_family_info(nativeapi::FontManager::GetInstance().GetFamilyInfo(std::string(family_name ? family_name : ""))); });
}

bool native_font_manager_has_family(const char* family_name) {
  return nativeapi::capi::Call<bool>("native_font_manager_has_family", false, [&]() -> bool { return nativeapi::FontManager::GetInstance().HasFamily(std::string(family_name ? family_name : "")); });
}

native_font_match_result_t native_font_manager_resolve_font(native_font_match_options_t options) {
  return nativeapi::capi::Call<native_font_match_result_t>("native_font_manager_resolve_font", native_font_match_result_t{}, [&]() -> native_font_match_result_t {
    nativeapi::FontMatchOptions options_cpp = {};
    if (!try_to_cpp_font_match_options(options, options_cpp)) {
        return native_font_match_result_t{};
    }
    return to_c_font_match_result(nativeapi::FontManager::GetInstance().ResolveFont(options_cpp));
  });
}

native_font_family_capabilities_t native_font_manager_get_family_capabilities(const char* family_name) {
  return nativeapi::capi::Call<native_font_family_capabilities_t>("native_font_manager_get_family_capabilities", native_font_family_capabilities_t{}, [&]() -> native_font_family_capabilities_t { return to_c_font_family_capabilities(nativeapi::FontManager::GetInstance().GetFamilyCapabilities(std::string(family_name ? family_name : ""))); });
}

native_font_face_info_t native_font_manager_get_family_face_at(const char* family_name, unsigned long index) {
  return nativeapi::capi::Call<native_font_face_info_t>("native_font_manager_get_family_face_at", native_font_face_info_t{}, [&]() -> native_font_face_info_t { return to_c_font_face_info(nativeapi::FontManager::GetInstance().GetFamilyFaceAt(std::string(family_name ? family_name : ""), index)); });
}

bool native_font_manager_refresh(void) {
  return nativeapi::capi::Call<bool>("native_font_manager_refresh", false, [&]() -> bool { return nativeapi::FontManager::GetInstance().Refresh(); });
}

native_listener_id_t native_font_manager_add_listener(native_font_manager_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::FontManagerEvent, native_font_manager_event_t, to_c_font_manager_event, free_c_font_manager_event>(nativeapi::FontManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_font_manager_add_listener_async(native_font_manager_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::FontManagerEvent, native_font_manager_event_t, to_c_font_manager_event, free_c_font_manager_event>(nativeapi::FontManager::GetInstance(), callback, std::move(holder), [](const nativeapi::FontManagerEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_font_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::FontManager::GetInstance(), listener_id);
}

bool to_c_font_manager_event(const nativeapi::FontManagerEvent& event, native_font_manager_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_font_manager_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::FontListChangedEvent*>(&event)) {
    out->type = NATIVE_FONT_MANAGER_EVENT_TYPE_FONT_LIST_CHANGED;
    out->data.font_list_changed.added_families = to_c_string_list(typed->GetAddedFamilies());
    out->data.font_list_changed.removed_families = to_c_string_list(typed->GetRemovedFamilies());
    return true;
  }
  return false;
}

void free_c_font_manager_event(native_font_manager_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_FONT_MANAGER_EVENT_TYPE_FONT_LIST_CHANGED) {
    native_string_list_free(&value->data.font_list_changed.added_families);
    native_string_list_free(&value->data.font_list_changed.removed_families);
  }
}

