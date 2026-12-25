// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "nfc_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../nfc.h"

void native_nfc_ndef_record_free(native_nfc_ndef_record_t* value) {
  if (!value) return;
  free_c_str(value->type_base64);
  value->type_base64 = nullptr;
  free_c_str(value->id_base64);
  value->id_base64 = nullptr;
  free_c_str(value->payload_base64);
  value->payload_base64 = nullptr;
  free_c_str(value->decoded_text_or_uri);
  value->decoded_text_or_uri = nullptr;
}

char* native_nfc_tag_get_identifier_hex(native_nfc_tag_t nfc_tag) {
  return nativeapi::capi::WithHandle<nativeapi::NfcTag, char*>(nfc_tag, "native_nfc_tag_get_identifier_hex", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetIdentifierHex()); });
}

bool native_nfc_tag_is_writable(native_nfc_tag_t nfc_tag) {
  return nativeapi::capi::WithHandle<nativeapi::NfcTag, bool>(nfc_tag, "native_nfc_tag_is_writable", false, [&](const auto& self) -> bool { return self->IsWritable(); });
}

int native_nfc_tag_get_max_capacity_bytes(native_nfc_tag_t nfc_tag) {
  return nativeapi::capi::WithHandle<nativeapi::NfcTag, int>(nfc_tag, "native_nfc_tag_get_max_capacity_bytes", 0, [&](const auto& self) -> int { return self->GetMaxCapacityBytes(); });
}

unsigned long native_nfc_tag_get_record_count(native_nfc_tag_t nfc_tag) {
  return nativeapi::capi::WithHandle<nativeapi::NfcTag, unsigned long>(nfc_tag, "native_nfc_tag_get_record_count", 0, [&](const auto& self) -> unsigned long { return self->GetRecordCount(); });
}

native_nfc_ndef_record_t native_nfc_tag_get_record_at(native_nfc_tag_t nfc_tag, unsigned long index) {
  return nativeapi::capi::WithHandle<nativeapi::NfcTag, native_nfc_ndef_record_t>(nfc_tag, "native_nfc_tag_get_record_at", native_nfc_ndef_record_t{}, [&](const auto& self) -> native_nfc_ndef_record_t { return to_c_nfc_ndef_record(self->GetRecordAt(index)); });
}

void native_nfc_tag_write_ndef(native_nfc_tag_t nfc_tag, const native_nfc_ndef_record_t* records, size_t records_count, native_nfc_tag_write_ndef_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::NfcTag>(nfc_tag, "native_nfc_tag_write_ndef", [&](const auto& self) {
    if (records_count > 0 && !records) {
        return;
    }
    std::vector<nativeapi::NfcNdefRecord> records_cpp;
    records_cpp.reserve(records_count);
    for (size_t i = 0; i < records_count; ++i) {
      records_cpp.emplace_back();
      if (!try_to_cpp_nfc_ndef_record(records[i], records_cpp.back())) {
          return;
      }
    }
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    self->WriteNdef(records_cpp, callback_cpp);
  });
}

void native_nfc_tag_free(native_nfc_tag_t nfc_tag) { nativeapi::capi::Release(nfc_tag); }

bool native_nfc_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_nfc_manager_is_supported", false, [&]() -> bool { return nativeapi::NfcManager::GetInstance().IsSupported(); });
}

bool native_nfc_manager_is_ndef_write_supported(void) {
  return nativeapi::capi::Call<bool>("native_nfc_manager_is_ndef_write_supported", false, [&]() -> bool { return nativeapi::NfcManager::GetInstance().IsNdefWriteSupported(); });
}

bool native_nfc_manager_is_enabled(void) {
  return nativeapi::capi::Call<bool>("native_nfc_manager_is_enabled", false, [&]() -> bool { return nativeapi::NfcManager::GetInstance().IsEnabled(); });
}

bool native_nfc_manager_start_tag_session(const char* alert_message, bool invalidate_after_first_read) {
  return nativeapi::capi::Call<bool>("native_nfc_manager_start_tag_session", false, [&]() -> bool { return nativeapi::NfcManager::GetInstance().StartTagSession(std::string(alert_message ? alert_message : ""), invalidate_after_first_read); });
}

void native_nfc_manager_set_session_alert_message(const char* alert_message) {
  nativeapi::capi::CallVoid("native_nfc_manager_set_session_alert_message", [&]() { nativeapi::NfcManager::GetInstance().SetSessionAlertMessage(std::string(alert_message ? alert_message : "")); });
}

void native_nfc_manager_stop_tag_session(void) {
  nativeapi::capi::CallVoid("native_nfc_manager_stop_tag_session", [&]() { nativeapi::NfcManager::GetInstance().StopTagSession(); });
}

bool native_nfc_manager_is_session_active(void) {
  return nativeapi::capi::Call<bool>("native_nfc_manager_is_session_active", false, [&]() -> bool { return nativeapi::NfcManager::GetInstance().IsSessionActive(); });
}

native_listener_id_t native_nfc_manager_add_listener(native_nfc_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::NfcEvent, native_nfc_event_t, to_c_nfc_event, free_c_nfc_event>(nativeapi::NfcManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_nfc_manager_add_listener_async(native_nfc_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::NfcEvent, native_nfc_event_t, to_c_nfc_event, free_c_nfc_event>(nativeapi::NfcManager::GetInstance(), callback, std::move(holder), [](const nativeapi::NfcEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_nfc_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::NfcManager::GetInstance(), listener_id);
}

bool to_c_nfc_event(const nativeapi::NfcEvent& event, native_nfc_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_nfc_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::NfcTagDiscoveredEvent*>(&event)) {
    out->type = NATIVE_NFC_EVENT_TYPE_TAG_DISCOVERED;
    out->data.tag_discovered.tag = nativeapi::HandleTable::GetInstance().Insert(typed->GetTag());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::NfcSessionStoppedEvent*>(&event)) {
    out->type = NATIVE_NFC_EVENT_TYPE_SESSION_STOPPED;
    out->data.session_stopped.reason = to_c_nfc_session_stop_reason(typed->GetReason());
    out->data.session_stopped.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_nfc_event(native_nfc_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_NFC_EVENT_TYPE_TAG_DISCOVERED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.tag_discovered.tag);
    value->data.tag_discovered.tag = 0;
  }
  if (value->type == NATIVE_NFC_EVENT_TYPE_SESSION_STOPPED) {
    free_c_str(value->data.session_stopped.message);
    value->data.session_stopped.message = nullptr;
  }
}

