// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "contact_picker_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../contact_picker.h"

char* native_picked_contact_get_identifier(native_picked_contact_t picked_contact) {
  return nativeapi::capi::WithHandle<nativeapi::PickedContact, char*>(picked_contact, "native_picked_contact_get_identifier", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetIdentifier()); });
}

char* native_picked_contact_get_display_name(native_picked_contact_t picked_contact) {
  return nativeapi::capi::WithHandle<nativeapi::PickedContact, char*>(picked_contact, "native_picked_contact_get_display_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetDisplayName()); });
}

native_string_list_t native_picked_contact_get_phone_numbers(native_picked_contact_t picked_contact) {
  return nativeapi::capi::WithHandle<nativeapi::PickedContact, native_string_list_t>(picked_contact, "native_picked_contact_get_phone_numbers", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetPhoneNumbers()); });
}

native_string_list_t native_picked_contact_get_emails(native_picked_contact_t picked_contact) {
  return nativeapi::capi::WithHandle<nativeapi::PickedContact, native_string_list_t>(picked_contact, "native_picked_contact_get_emails", native_string_list_t{}, [&](const auto& self) -> native_string_list_t { return to_c_string_list(self->GetEmails()); });
}

void native_picked_contact_free(native_picked_contact_t picked_contact) { nativeapi::capi::Release(picked_contact); }
void native_picked_contact_list_free(native_picked_contact_list_t* list) { nativeapi::capi::FreeHandleList<native_picked_contact_list_t, native_picked_contact_t, &native_picked_contact_list_t::picked_contacts>(list); }
void native_picked_contact_list_release(native_picked_contact_list_t* list) { nativeapi::capi::ReleaseHandleList<native_picked_contact_list_t, native_picked_contact_t, &native_picked_contact_list_t::picked_contacts>(list); }

native_contact_pick_status_t native_contact_pick_session_get_status(native_contact_pick_session_t contact_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::ContactPickSession, native_contact_pick_status_t>(contact_pick_session, "native_contact_pick_session_get_status", static_cast<native_contact_pick_status_t>(NATIVE_CONTACT_PICK_STATUS_OK), [&](const auto& self) -> native_contact_pick_status_t { return to_c_contact_pick_status(self->GetStatus()); });
}

char* native_contact_pick_session_get_error_message(native_contact_pick_session_t contact_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::ContactPickSession, char*>(contact_pick_session, "native_contact_pick_session_get_error_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetErrorMessage()); });
}

native_picked_contact_list_t native_contact_pick_session_get_contacts(native_contact_pick_session_t contact_pick_session) {
  return nativeapi::capi::WithHandle<nativeapi::ContactPickSession, native_picked_contact_list_t>(contact_pick_session, "native_contact_pick_session_get_contacts", native_picked_contact_list_t{}, [&](const auto& self) -> native_picked_contact_list_t { return nativeapi::capi::MakeSharedHandleList<native_picked_contact_list_t, native_picked_contact_t, &native_picked_contact_list_t::picked_contacts>(self->GetContacts()); });
}

void native_contact_pick_session_free(native_contact_pick_session_t contact_pick_session) { nativeapi::capi::Release(contact_pick_session); }

bool native_contact_picker_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_contact_picker_is_supported", false, [&]() -> bool { return nativeapi::ContactPicker::GetInstance().IsSupported(); });
}

void native_contact_picker_pick_contacts(bool allow_multiple, native_contact_picker_pick_contacts_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_contact_picker_pick_contacts", [&]() {
    std::function<void(std::shared_ptr<nativeapi::ContactPickSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::ContactPickSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_contact_pick_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::ContactPicker::GetInstance().PickContacts(allow_multiple, callback_cpp);
  });
}

