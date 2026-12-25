#include <napi/native_api.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../contact_picker_impl.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace {

using namespace nativeapi;

bool HasSelectContactsFunction(napi_env env, napi_value obj) {
  if (!obj) {
    return false;
  }
  napi_value fn = nullptr;
  napi_valuetype type = napi_undefined;
  return ohos::js::Property(env, obj, "selectContacts", fn) && fn &&
         napi_typeof(env, fn, &type) == napi_ok && type == napi_function;
}

bool LoadContactModule(napi_env env, napi_value& contact_module) {
  contact_module = nullptr;

  // HarmonyOS NEXT `@kit.ContactsKit`'s `contact` namespace maps to `@ohos.contact`
  // in the N-API runtime; also support direct `@kit.ContactsKit` module loading.
  napi_value candidate = nullptr;
  if (ohos::js::Module(env, "@ohos.contact", candidate) &&
      HasSelectContactsFunction(env, candidate)) {
    contact_module = candidate;
    return true;
  }

  napi_value kit = nullptr;
  if (ohos::js::Module(env, "@kit.ContactsKit", kit) && kit) {
    if (HasSelectContactsFunction(env, kit)) {
      contact_module = kit;
      return true;
    }
    napi_value nested = nullptr;
    if (ohos::js::Property(env, kit, "contact", nested) &&
        HasSelectContactsFunction(env, nested)) {
      contact_module = nested;
      return true;
    }
  }
  return false;
}

std::shared_ptr<PickedContact> ParseOhosContact(napi_env env, napi_value contact_obj) {
  if (!contact_obj) {
    return nullptr;
  }
  napi_valuetype type = napi_undefined;
  if (napi_typeof(env, contact_obj, &type) != napi_ok || type != napi_object) {
    ohos::js::ClearException(env);
    return nullptr;
  }

  std::string identifier = ohos::js::StringProperty(env, contact_obj, "key");
  if (identifier.empty()) {
    int32_t id = 0;
    if (ohos::js::Int32Property(env, contact_obj, "id", id) && id > 0) {
      identifier = std::to_string(id);
    }
  }

  std::string display_name;
  napi_value name_obj = nullptr;
  if (ohos::js::Property(env, contact_obj, "name", name_obj) && name_obj) {
    napi_valuetype name_type = napi_undefined;
    if (napi_typeof(env, name_obj, &name_type) == napi_ok && name_type == napi_object) {
      display_name = ohos::js::StringProperty(env, name_obj, "fullName");
      if (display_name.empty()) {
        std::string given = ohos::js::StringProperty(env, name_obj, "givenName");
        std::string family = ohos::js::StringProperty(env, name_obj, "familyName");
        if (!given.empty() && !family.empty()) {
          display_name = given + " " + family;
        } else if (!given.empty()) {
          display_name = std::move(given);
        } else {
          display_name = std::move(family);
        }
      }
    } else {
      ohos::js::ClearException(env);
    }
  }

  std::vector<std::string> phone_numbers;
  napi_value phones_arr = nullptr;
  if (ohos::js::Property(env, contact_obj, "phoneNumbers", phones_arr) && phones_arr) {
    bool is_array = false;
    uint32_t length = 0;
    if (napi_is_array(env, phones_arr, &is_array) == napi_ok && is_array &&
        napi_get_array_length(env, phones_arr, &length) == napi_ok) {
      for (uint32_t i = 0; i < length; ++i) {
        napi_value item = nullptr;
        if (napi_get_element(env, phones_arr, i, &item) != napi_ok || !item) {
          ohos::js::ClearException(env);
          continue;
        }
        detail::AppendUniqueNonEmpty(phone_numbers,
                                     ohos::js::StringProperty(env, item, "phoneNumber"));
      }
    } else {
      ohos::js::ClearException(env);
    }
  }

  std::vector<std::string> emails;
  napi_value emails_arr = nullptr;
  if (ohos::js::Property(env, contact_obj, "emails", emails_arr) && emails_arr) {
    bool is_array = false;
    uint32_t length = 0;
    if (napi_is_array(env, emails_arr, &is_array) == napi_ok && is_array &&
        napi_get_array_length(env, emails_arr, &length) == napi_ok) {
      for (uint32_t i = 0; i < length; ++i) {
        napi_value item = nullptr;
        if (napi_get_element(env, emails_arr, i, &item) != napi_ok || !item) {
          ohos::js::ClearException(env);
          continue;
        }
        detail::AppendUniqueNonEmpty(emails, ohos::js::StringProperty(env, item, "email"));
      }
    } else {
      ohos::js::ClearException(env);
    }
  }

  return detail::ContactPickerAccess::MakeContact(std::move(identifier), std::move(display_name),
                                                  std::move(phone_numbers), std::move(emails));
}

}  // namespace

namespace nativeapi {

class ContactPicker::Impl {
 public:
  std::atomic<bool> in_flight{false};
};

ContactPicker::ContactPicker() : pimpl_(std::make_unique<Impl>()) {}

ContactPicker::~ContactPicker() = default;

bool ContactPicker::IsSupported() {
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value contact_module = nullptr;
    supported = LoadContactModule(env, contact_module);
  });
  return supported;
}

void ContactPicker::PickContacts(
    bool allow_multiple,
    std::function<void(std::shared_ptr<ContactPickSession>)> callback) {
  if (!callback) {
    return;
  }

  if (!ohos::IsInitialized()) {
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(ContactPickStatus::Failed,
                                                 "OpenHarmony runtime is not initialized"));
    return;
  }

  auto* impl = pimpl_.get();
  if (impl->in_flight.exchange(true)) {
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(
            ContactPickStatus::Failed, "A contact picker session is already in progress"));
    return;
  }

  auto once = std::make_shared<std::atomic<bool>>(false);
  auto finish = [impl, once, callback = std::move(callback)](
                    ContactPickStatus status, std::string error_message,
                    std::vector<std::shared_ptr<PickedContact>> contacts) mutable {
    if (once->exchange(true)) {
      return;
    }
    impl->in_flight.store(false);
    detail::DeliverContactPickSession(
        std::move(callback),
        detail::ContactPickerAccess::MakeSession(status, std::move(error_message),
                                                 std::move(contacts)));
  };

  if (!ohos::Post([allow_multiple, finish]() mutable {
        bool started = false;
        std::string failure_reason;

        const bool ran = ohos::WithEnvironment([&](napi_env env) {
          napi_value contact_module = nullptr;
          if (!LoadContactModule(env, contact_module)) {
            failure_reason = "ContactsKit contact.selectContacts is unavailable";
            return;
          }

          napi_value options = nullptr;
          napi_value multi_flag = nullptr;
          if (napi_create_object(env, &options) != napi_ok ||
              napi_get_boolean(env, allow_multiple, &multi_flag) != napi_ok ||
              napi_set_named_property(env, options, "isMultiSelect", multi_flag) != napi_ok) {
            ohos::js::ClearException(env);
            failure_reason = "Failed to construct ContactSelectionOptions";
            return;
          }

          napi_value promise = nullptr;
          if (!ohos::js::Call(env, contact_module, "selectContacts", {options}, promise) ||
              !ohos::js::IsPromise(env, promise)) {
            failure_reason = "contact.selectContacts did not return a Promise";
            return;
          }

          auto on_resolve = [finish](napi_env resolve_env, napi_value result) mutable {
            bool is_array = false;
            uint32_t length = 0;
            if (!result || napi_is_array(resolve_env, result, &is_array) != napi_ok || !is_array ||
                napi_get_array_length(resolve_env, result, &length) != napi_ok) {
              ohos::js::ClearException(resolve_env);
              finish(ContactPickStatus::Failed, "contact.selectContacts returned invalid result",
                     {});
              return;
            }
            if (length == 0) {
              finish(ContactPickStatus::Cancelled, {}, {});
              return;
            }
            std::vector<std::shared_ptr<PickedContact>> contacts;
            contacts.reserve(length);
            for (uint32_t i = 0; i < length; ++i) {
              napi_value item = nullptr;
              if (napi_get_element(resolve_env, result, i, &item) != napi_ok || !item) {
                ohos::js::ClearException(resolve_env);
                continue;
              }
              if (auto parsed = ParseOhosContact(resolve_env, item)) {
                contacts.push_back(std::move(parsed));
              }
            }
            if (contacts.empty()) {
              finish(ContactPickStatus::Cancelled, {}, {});
            } else {
              finish(ContactPickStatus::Ok, {}, std::move(contacts));
            }
          };

          auto on_reject = [finish](napi_env reject_env, napi_value error) mutable {
            int32_t code = 0;
            const bool has_code = ohos::js::ErrorCode(reject_env, error, code);
            const std::string msg = ohos::js::ErrorMessage(reject_env, error);
            std::string detail = "contact.selectContacts failed";
            if (has_code) {
              detail += " (" + std::to_string(code) + ")";
            }
            if (!msg.empty()) {
              detail += ": " + msg;
            }
            NATIVEAPI_LOG_WARN("ContactPicker", detail);
            finish(ContactPickStatus::Failed, std::move(detail), {});
          };

          auto on_cancel = [finish]() mutable {
            finish(ContactPickStatus::Cancelled, {}, {});
          };

          if (!ohos::AttachPromiseCallbacks(env, promise, std::move(on_resolve),
                                            std::move(on_reject), std::move(on_cancel))) {
            failure_reason = "Failed to attach Promise callbacks to contact.selectContacts";
            return;
          }
          started = true;
        });

        if (!ran) {
          finish(ContactPickStatus::Failed, "OpenHarmony UI environment is unavailable", {});
        } else if (!started) {
          finish(ContactPickStatus::Failed,
                 failure_reason.empty() ? "Failed to invoke contact.selectContacts"
                                        : std::move(failure_reason),
                 {});
        }
      })) {
    finish(ContactPickStatus::Failed,
           "Failed to post contact picker request to OpenHarmony UI thread", {});
  }
}

}  // namespace nativeapi
