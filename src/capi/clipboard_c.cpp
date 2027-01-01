// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "clipboard_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../image.h"
#include "image_c.h"
#include "../clipboard.h"

void native_clipboard_data_free(native_clipboard_data_t* value) {
  if (!value) return;
  free_c_str(value->text);
  value->text = nullptr;
  free_c_str(value->html);
  value->html = nullptr;
  free_c_str(value->rtf);
  value->rtf = nullptr;
  nativeapi::HandleTable::GetInstance().Release(value->image); value->image = 0;
  native_string_list_free(&value->file_paths);
}

bool native_clipboard_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_is_supported", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().IsSupported(); });
}

bool native_clipboard_is_change_monitoring_supported(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_is_change_monitoring_supported", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().IsChangeMonitoringSupported(); });
}

void native_clipboard_read(native_clipboard_read_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read", [&]() {
    std::function<void(bool, nativeapi::ClipboardData)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, nativeapi::ClipboardData arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_clipboard_data_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_clipboard_data_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_clipboard_data(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().Read(callback_cpp);
  });
}

void native_clipboard_read_text(native_clipboard_read_text_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_text", [&]() {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadText(callback_cpp);
  });
}

void native_clipboard_read_html(native_clipboard_read_html_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_html", [&]() {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadHtml(callback_cpp);
  });
}

void native_clipboard_read_rtf(native_clipboard_read_rtf_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_rtf", [&]() {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadRtf(callback_cpp);
  });
}

void native_clipboard_read_image(native_clipboard_read_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_image", [&]() {
    std::function<void(bool, std::shared_ptr<nativeapi::Image>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::shared_ptr<nativeapi::Image> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_image_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg1); value->arg1 = 0;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = nativeapi::HandleTable::GetInstance().Insert(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadImage(callback_cpp);
  });
}

void native_clipboard_read_file_paths(native_clipboard_read_file_paths_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_file_paths", [&]() {
    std::function<void(bool, std::vector<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::vector<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_string_list_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_string_list_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_string_list(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadFilePaths(callback_cpp);
  });
}

void native_clipboard_read_format_base64(const char* format, native_clipboard_read_format_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_read_format_base64", [&]() {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::Clipboard::GetInstance().ReadFormatBase64(std::string(format ? format : ""), callback_cpp);
  });
}

bool native_clipboard_write(native_clipboard_data_t data) {
  return nativeapi::capi::Call<bool>("native_clipboard_write", false, [&]() -> bool {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return false;
    }
    return nativeapi::Clipboard::GetInstance().Write(data_cpp);
  });
}

bool native_clipboard_write_text(const char* text) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_text", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().WriteText(std::string(text ? text : "")); });
}

void native_clipboard_write_async(native_clipboard_data_t data, native_clipboard_write_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_write_async", [&]() {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return;
    }
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::Clipboard::GetInstance().WriteAsync(data_cpp, callback_cpp);
  });
}

void native_clipboard_write_text_async(const char* text, native_clipboard_write_text_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_clipboard_write_text_async", [&]() {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::Clipboard::GetInstance().WriteTextAsync(std::string(text ? text : ""), callback_cpp);
  });
}

bool native_clipboard_write_html(const char* html) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_html", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().WriteHtml(std::string(html ? html : "")); });
}

bool native_clipboard_write_rtf(const char* rtf) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_rtf", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().WriteRtf(std::string(rtf ? rtf : "")); });
}

bool native_clipboard_write_image(native_image_t image) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_image", false, [&]() -> bool {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    if (image && !image_cpp) {
        return false;
    }
    return nativeapi::Clipboard::GetInstance().WriteImage(image_cpp);
  });
}

bool native_clipboard_write_file_paths(native_string_list_t file_paths) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_file_paths", false, [&]() -> bool {
    if (file_paths.count < 0 || (file_paths.count > 0 && !file_paths.items)) {
        return false;
    }
    for (long i = 0; i < file_paths.count; ++i) {
      if (!file_paths.items[i]) {
          return false;
      }
    }
    std::vector<std::string> file_paths_cpp;
    for (long i = 0; i < file_paths.count; ++i) {
      file_paths_cpp.emplace_back(file_paths.items[i] ? file_paths.items[i] : "");
    }
    return nativeapi::Clipboard::GetInstance().WriteFilePaths(file_paths_cpp);
  });
}

bool native_clipboard_write_format_base64(const char* format, const char* base64_data) {
  return nativeapi::capi::Call<bool>("native_clipboard_write_format_base64", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().WriteFormatBase64(std::string(format ? format : ""), std::string(base64_data ? base64_data : "")); });
}

bool native_clipboard_clear(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_clear", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().Clear(); });
}

long long native_clipboard_get_change_count(void) {
  return nativeapi::capi::Call<long long>("native_clipboard_get_change_count", 0, [&]() -> long long { return nativeapi::Clipboard::GetInstance().GetChangeCount(); });
}

bool native_clipboard_is_concealed(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_is_concealed", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().IsConcealed(); });
}

bool native_clipboard_has_text(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_text", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasText(); });
}

bool native_clipboard_has_html(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_html", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasHtml(); });
}

bool native_clipboard_has_rtf(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_rtf", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasRtf(); });
}

bool native_clipboard_has_image(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_image", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasImage(); });
}

bool native_clipboard_has_file_paths(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_file_paths", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasFilePaths(); });
}

bool native_clipboard_has_image_file(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_image_file", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasImageFile(); });
}

bool native_clipboard_has_format(const char* format) {
  return nativeapi::capi::Call<bool>("native_clipboard_has_format", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().HasFormat(std::string(format ? format : "")); });
}

bool native_clipboard_is_monitoring(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_is_monitoring", false, [&]() -> bool { return nativeapi::Clipboard::GetInstance().IsMonitoring(); });
}

native_listener_id_t native_clipboard_add_listener(native_clipboard_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::ClipboardEvent, native_clipboard_event_t, to_c_clipboard_event, free_c_clipboard_event>(nativeapi::Clipboard::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_clipboard_add_listener_async(native_clipboard_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::ClipboardEvent, native_clipboard_event_t, to_c_clipboard_event, free_c_clipboard_event>(nativeapi::Clipboard::GetInstance(), callback, std::move(holder), [](const nativeapi::ClipboardEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_clipboard_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::Clipboard::GetInstance(), listener_id);
}

bool native_clipboard_scope_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_clipboard_scope_is_supported", false, [&]() -> bool { return nativeapi::ClipboardScope::IsSupported(); });
}

native_clipboard_scope_t native_clipboard_scope_create_unique(void) {
  return nativeapi::capi::Call<native_clipboard_scope_t>("native_clipboard_scope_create_unique", 0, [&]() -> native_clipboard_scope_t { return nativeapi::capi::Insert(nativeapi::ClipboardScope::CreateUnique()); });
}

native_clipboard_scope_t native_clipboard_scope_from_name(const char* name) {
  return nativeapi::capi::Call<native_clipboard_scope_t>("native_clipboard_scope_from_name", 0, [&]() -> native_clipboard_scope_t { return nativeapi::capi::Insert(nativeapi::ClipboardScope::FromName(std::string(name ? name : ""))); });
}

char* native_clipboard_scope_get_name(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, char*>(clipboard_scope, "native_clipboard_scope_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

bool native_clipboard_scope_is_unique(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_is_unique", false, [&](const auto& self) -> bool { return self->IsUnique(); });
}

bool native_clipboard_scope_is_released(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_is_released", false, [&](const auto& self) -> bool { return self->IsReleased(); });
}

void native_clipboard_scope_release(native_clipboard_scope_t clipboard_scope) {
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_release", [&](const auto& self) { self->Release(); });
}

void native_clipboard_scope_read(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read", [&](const auto& self) {
    std::function<void(bool, nativeapi::ClipboardData)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, nativeapi::ClipboardData arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_clipboard_data_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_clipboard_data_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_clipboard_data(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->Read(callback_cpp);
  });
}

void native_clipboard_scope_read_text(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_text_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_text", [&](const auto& self) {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadText(callback_cpp);
  });
}

void native_clipboard_scope_read_html(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_html_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_html", [&](const auto& self) {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadHtml(callback_cpp);
  });
}

void native_clipboard_scope_read_rtf(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_rtf_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_rtf", [&](const auto& self) {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadRtf(callback_cpp);
  });
}

void native_clipboard_scope_read_image(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_image", [&](const auto& self) {
    std::function<void(bool, std::shared_ptr<nativeapi::Image>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::shared_ptr<nativeapi::Image> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_image_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg1); value->arg1 = 0;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = nativeapi::HandleTable::GetInstance().Insert(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadImage(callback_cpp);
  });
}

void native_clipboard_scope_read_file_paths(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_file_paths_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_file_paths", [&](const auto& self) {
    std::function<void(bool, std::vector<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::vector<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            native_string_list_t arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_string_list_free(&value->arg1);
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = to_c_string_list(arg1);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, &payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadFilePaths(callback_cpp);
  });
}

void native_clipboard_scope_read_format_base64(native_clipboard_scope_t clipboard_scope, const char* format, native_clipboard_scope_read_format_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::WithHandleVoid<nativeapi::ClipboardScope>(clipboard_scope, "native_clipboard_scope_read_format_base64", [&](const auto& self) {
    std::function<void(bool, std::optional<std::string>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](bool arg0, std::optional<std::string> arg1) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            bool arg0{};
            char* arg1{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            free_c_str(value->arg1);
            value->arg1 = nullptr;
            delete value;
          });
          payload->arg0 = arg0;
          payload->arg1 = arg1 ? (arg1->empty() ? new char[1]{0} : to_c_str(*arg1)) : nullptr;
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, payload->arg1, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    self->ReadFormatBase64(std::string(format ? format : ""), callback_cpp);
  });
}

bool native_clipboard_scope_write(native_clipboard_scope_t clipboard_scope, native_clipboard_data_t data) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write", false, [&](const auto& self) -> bool {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return false;
    }
    return self->Write(data_cpp);
  });
}

bool native_clipboard_scope_write_text(native_clipboard_scope_t clipboard_scope, const char* text) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_text", false, [&](const auto& self) -> bool { return self->WriteText(std::string(text ? text : "")); });
}

bool native_clipboard_scope_write_html(native_clipboard_scope_t clipboard_scope, const char* html) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_html", false, [&](const auto& self) -> bool { return self->WriteHtml(std::string(html ? html : "")); });
}

bool native_clipboard_scope_write_rtf(native_clipboard_scope_t clipboard_scope, const char* rtf) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_rtf", false, [&](const auto& self) -> bool { return self->WriteRtf(std::string(rtf ? rtf : "")); });
}

bool native_clipboard_scope_write_image(native_clipboard_scope_t clipboard_scope, native_image_t image) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_image", false, [&](const auto& self) -> bool {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    if (image && !image_cpp) {
        return false;
    }
    return self->WriteImage(image_cpp);
  });
}

bool native_clipboard_scope_write_file_paths(native_clipboard_scope_t clipboard_scope, native_string_list_t file_paths) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_file_paths", false, [&](const auto& self) -> bool {
    if (file_paths.count < 0 || (file_paths.count > 0 && !file_paths.items)) {
        return false;
    }
    for (long i = 0; i < file_paths.count; ++i) {
      if (!file_paths.items[i]) {
          return false;
      }
    }
    std::vector<std::string> file_paths_cpp;
    for (long i = 0; i < file_paths.count; ++i) {
      file_paths_cpp.emplace_back(file_paths.items[i] ? file_paths.items[i] : "");
    }
    return self->WriteFilePaths(file_paths_cpp);
  });
}

bool native_clipboard_scope_write_format_base64(native_clipboard_scope_t clipboard_scope, const char* format, const char* base64_data) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_write_format_base64", false, [&](const auto& self) -> bool { return self->WriteFormatBase64(std::string(format ? format : ""), std::string(base64_data ? base64_data : "")); });
}

bool native_clipboard_scope_clear(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_clear", false, [&](const auto& self) -> bool { return self->Clear(); });
}

long long native_clipboard_scope_get_change_count(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, long long>(clipboard_scope, "native_clipboard_scope_get_change_count", 0, [&](const auto& self) -> long long { return self->GetChangeCount(); });
}

bool native_clipboard_scope_is_concealed(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_is_concealed", false, [&](const auto& self) -> bool { return self->IsConcealed(); });
}

bool native_clipboard_scope_has_text(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_text", false, [&](const auto& self) -> bool { return self->HasText(); });
}

bool native_clipboard_scope_has_html(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_html", false, [&](const auto& self) -> bool { return self->HasHtml(); });
}

bool native_clipboard_scope_has_rtf(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_rtf", false, [&](const auto& self) -> bool { return self->HasRtf(); });
}

bool native_clipboard_scope_has_image(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_image", false, [&](const auto& self) -> bool { return self->HasImage(); });
}

bool native_clipboard_scope_has_file_paths(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_file_paths", false, [&](const auto& self) -> bool { return self->HasFilePaths(); });
}

bool native_clipboard_scope_has_image_file(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_image_file", false, [&](const auto& self) -> bool { return self->HasImageFile(); });
}

bool native_clipboard_scope_has_format(native_clipboard_scope_t clipboard_scope, const char* format) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_has_format", false, [&](const auto& self) -> bool { return self->HasFormat(std::string(format ? format : "")); });
}

bool native_clipboard_scope_is_monitoring(native_clipboard_scope_t clipboard_scope) {
  return nativeapi::capi::WithHandle<nativeapi::ClipboardScope, bool>(clipboard_scope, "native_clipboard_scope_is_monitoring", false, [&](const auto& self) -> bool { return self->IsMonitoring(); });
}

void native_clipboard_scope_free(native_clipboard_scope_t clipboard_scope) { nativeapi::capi::Release(clipboard_scope); }

native_listener_id_t native_clipboard_scope_add_listener(native_clipboard_scope_t clipboard_scope, native_clipboard_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  return self ? nativeapi::capi::AddSyncListener<nativeapi::ClipboardEvent, native_clipboard_event_t, to_c_clipboard_event, free_c_clipboard_event>(*self, callback, std::move(holder)) : 0;
}

native_listener_id_t native_clipboard_scope_add_listener_async(native_clipboard_scope_t clipboard_scope, native_clipboard_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  return self ? nativeapi::capi::AddAsyncListener<nativeapi::ClipboardEvent, native_clipboard_event_t, to_c_clipboard_event, free_c_clipboard_event>(*self, callback, std::move(holder), [](const nativeapi::ClipboardEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; }) : 0;
}

bool native_clipboard_scope_remove_listener(native_clipboard_scope_t clipboard_scope, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  return self ? nativeapi::capi::RemoveListener(*self, listener_id) : false;
}

bool to_c_clipboard_event(const nativeapi::ClipboardEvent& event, native_clipboard_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_clipboard_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::ClipboardChangedEvent*>(&event)) {
    out->type = NATIVE_CLIPBOARD_EVENT_TYPE_CHANGED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_clipboard_event(native_clipboard_event_t* value) {
  if (!value) {
    return;
  }
}

