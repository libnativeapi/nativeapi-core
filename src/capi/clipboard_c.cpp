// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "clipboard_c.h"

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
#include "event_delivery.h"
#include "../foundation/handle_table.h"
#include "../image.h"
#include "image_c.h"
#include "../clipboard.h"

void native_clipboard_data_free(native_clipboard_data_t* value) {
  if (!value) {
    return;
  }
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
  try {
    return nativeapi::Clipboard::GetInstance().IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_supported: unexpected exception");
    return false;
  }
}

bool native_clipboard_is_change_monitoring_supported(void) {
  try {
    return nativeapi::Clipboard::GetInstance().IsChangeMonitoringSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_change_monitoring_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_change_monitoring_supported: unexpected exception");
    return false;
  }
}

void native_clipboard_read(native_clipboard_read_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read: unexpected exception");
    return;
  }
}

void native_clipboard_read_text(native_clipboard_read_text_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_text: unexpected exception");
    return;
  }
}

void native_clipboard_read_html(native_clipboard_read_html_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_html: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_html: unexpected exception");
    return;
  }
}

void native_clipboard_read_rtf(native_clipboard_read_rtf_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_rtf: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_rtf: unexpected exception");
    return;
  }
}

void native_clipboard_read_image(native_clipboard_read_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_image: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_image: unexpected exception");
    return;
  }
}

void native_clipboard_read_file_paths(native_clipboard_read_file_paths_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_file_paths: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_file_paths: unexpected exception");
    return;
  }
}

void native_clipboard_read_format_base64(const char* format, native_clipboard_read_format_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_format_base64: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_read_format_base64: unexpected exception");
    return;
  }
}

bool native_clipboard_write(native_clipboard_data_t data) {
  try {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return false;
    }
    return nativeapi::Clipboard::GetInstance().Write(data_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write: unexpected exception");
    return false;
  }
}

bool native_clipboard_write_text(const char* text) {
  try {
    return nativeapi::Clipboard::GetInstance().WriteText(std::string(text ? text : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_text: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_text: unexpected exception");
    return false;
  }
}

void native_clipboard_write_async(native_clipboard_data_t data, native_clipboard_write_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return;
    }
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::Clipboard::GetInstance().WriteAsync(data_cpp, callback_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_async: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_async: unexpected exception");
    return;
  }
}

void native_clipboard_write_text_async(const char* text, native_clipboard_write_text_async_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  try {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::Clipboard::GetInstance().WriteTextAsync(std::string(text ? text : ""), callback_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_text_async: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_text_async: unexpected exception");
    return;
  }
}

bool native_clipboard_write_html(const char* html) {
  try {
    return nativeapi::Clipboard::GetInstance().WriteHtml(std::string(html ? html : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_html: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_html: unexpected exception");
    return false;
  }
}

bool native_clipboard_write_rtf(const char* rtf) {
  try {
    return nativeapi::Clipboard::GetInstance().WriteRtf(std::string(rtf ? rtf : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_rtf: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_rtf: unexpected exception");
    return false;
  }
}

bool native_clipboard_write_image(native_image_t image) {
  try {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    if (image && !image_cpp) {
        return false;
    }
    return nativeapi::Clipboard::GetInstance().WriteImage(image_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_image: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_image: unexpected exception");
    return false;
  }
}

bool native_clipboard_write_file_paths(native_string_list_t file_paths) {
  try {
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
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_file_paths: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_file_paths: unexpected exception");
    return false;
  }
}

bool native_clipboard_write_format_base64(const char* format, const char* base64_data) {
  try {
    return nativeapi::Clipboard::GetInstance().WriteFormatBase64(std::string(format ? format : ""), std::string(base64_data ? base64_data : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_format_base64: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_write_format_base64: unexpected exception");
    return false;
  }
}

bool native_clipboard_clear(void) {
  try {
    return nativeapi::Clipboard::GetInstance().Clear();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_clear: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_clear: unexpected exception");
    return false;
  }
}

long long native_clipboard_get_change_count(void) {
  try {
    return nativeapi::Clipboard::GetInstance().GetChangeCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_get_change_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_get_change_count: unexpected exception");
    return 0;
  }
}

bool native_clipboard_is_concealed(void) {
  try {
    return nativeapi::Clipboard::GetInstance().IsConcealed();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_concealed: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_concealed: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_text(void) {
  try {
    return nativeapi::Clipboard::GetInstance().HasText();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_text: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_text: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_html(void) {
  try {
    return nativeapi::Clipboard::GetInstance().HasHtml();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_html: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_html: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_rtf(void) {
  try {
    return nativeapi::Clipboard::GetInstance().HasRtf();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_rtf: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_rtf: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_image(void) {
  try {
    return nativeapi::Clipboard::GetInstance().HasImage();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_image: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_image: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_file_paths(void) {
  try {
    return nativeapi::Clipboard::GetInstance().HasFilePaths();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_file_paths: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_file_paths: unexpected exception");
    return false;
  }
}

bool native_clipboard_has_format(const char* format) {
  try {
    return nativeapi::Clipboard::GetInstance().HasFormat(std::string(format ? format : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_format: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_has_format: unexpected exception");
    return false;
  }
}

bool native_clipboard_is_monitoring(void) {
  try {
    return nativeapi::Clipboard::GetInstance().IsMonitoring();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_monitoring: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_is_monitoring: unexpected exception");
    return false;
  }
}

native_listener_id_t native_clipboard_add_listener(native_clipboard_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::Clipboard::GetInstance().AddListener<nativeapi::ClipboardEvent>(
        [callback, holder](const nativeapi::ClipboardEvent& event) {
          if (holder->revoked()) return;
          native_clipboard_event_t c_event = {};
          struct EventGuard {
            native_clipboard_event_t* value;
            ~EventGuard() { free_c_clipboard_event(value); }
          } guard{&c_event};
          if (!to_c_clipboard_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_clipboard_add_listener_async(native_clipboard_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::ClipboardEvent>(nativeapi::Clipboard::GetInstance(),
        [callback, registration](const nativeapi::ClipboardEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_clipboard_event_t>(new native_clipboard_event_t{}, [](native_clipboard_event_t* value) { free_c_clipboard_event(value); delete value; });
            if (!to_c_clipboard_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_clipboard_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::Clipboard::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool native_clipboard_scope_is_supported(void) {
  try {
    return nativeapi::ClipboardScope::IsSupported();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_supported: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_supported: unexpected exception");
    return false;
  }
}

native_clipboard_scope_t native_clipboard_scope_create_unique(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::ClipboardScope::CreateUnique());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_create_unique: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_create_unique: unexpected exception");
    return 0;
  }
}

native_clipboard_scope_t native_clipboard_scope_from_name(const char* name) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::ClipboardScope::FromName(std::string(name ? name : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_from_name: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_from_name: unexpected exception");
    return 0;
  }
}

char* native_clipboard_scope_get_name(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_get_name: unexpected exception");
    return nullptr;
  }
}

bool native_clipboard_scope_is_unique(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->IsUnique();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_unique: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_unique: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_is_released(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->IsReleased();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_released: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_released: unexpected exception");
    return false;
  }
}

void native_clipboard_scope_release(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
    self->Release();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_release: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_release: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_text(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_text_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_text: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_text: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_html(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_html_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_html: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_html: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_rtf(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_rtf_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_rtf: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_rtf: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_image(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_image_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_image: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_image: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_file_paths(native_clipboard_scope_t clipboard_scope, native_clipboard_scope_read_file_paths_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_file_paths: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_file_paths: unexpected exception");
    return;
  }
}

void native_clipboard_scope_read_format_base64(native_clipboard_scope_t clipboard_scope, const char* format, native_clipboard_scope_read_format_base64_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return;
  }
  try {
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
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_format_base64: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_read_format_base64: unexpected exception");
    return;
  }
}

bool native_clipboard_scope_write(native_clipboard_scope_t clipboard_scope, native_clipboard_data_t data) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    nativeapi::ClipboardData data_cpp = {};
    if (!try_to_cpp_clipboard_data(data, data_cpp)) {
        return false;
    }
    return self->Write(data_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_text(native_clipboard_scope_t clipboard_scope, const char* text) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->WriteText(std::string(text ? text : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_text: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_text: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_html(native_clipboard_scope_t clipboard_scope, const char* html) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->WriteHtml(std::string(html ? html : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_html: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_html: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_rtf(native_clipboard_scope_t clipboard_scope, const char* rtf) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->WriteRtf(std::string(rtf ? rtf : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_rtf: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_rtf: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_image(native_clipboard_scope_t clipboard_scope, native_image_t image) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    if (image && !image_cpp) {
        return false;
    }
    return self->WriteImage(image_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_image: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_image: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_file_paths(native_clipboard_scope_t clipboard_scope, native_string_list_t file_paths) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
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
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_file_paths: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_file_paths: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_write_format_base64(native_clipboard_scope_t clipboard_scope, const char* format, const char* base64_data) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->WriteFormatBase64(std::string(format ? format : ""), std::string(base64_data ? base64_data : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_format_base64: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_write_format_base64: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_clear(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->Clear();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_clear: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_clear: unexpected exception");
    return false;
  }
}

long long native_clipboard_scope_get_change_count(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return 0;
  }
  try {
    return self->GetChangeCount();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_get_change_count: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_get_change_count: unexpected exception");
    return 0;
  }
}

bool native_clipboard_scope_is_concealed(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->IsConcealed();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_concealed: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_concealed: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_text(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasText();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_text: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_text: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_html(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasHtml();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_html: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_html: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_rtf(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasRtf();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_rtf: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_rtf: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_image(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasImage();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_image: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_image: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_file_paths(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasFilePaths();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_file_paths: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_file_paths: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_has_format(native_clipboard_scope_t clipboard_scope, const char* format) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->HasFormat(std::string(format ? format : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_format: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_has_format: unexpected exception");
    return false;
  }
}

bool native_clipboard_scope_is_monitoring(native_clipboard_scope_t clipboard_scope) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->IsMonitoring();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_monitoring: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_clipboard_scope_is_monitoring: unexpected exception");
    return false;
  }
}

void native_clipboard_scope_free(native_clipboard_scope_t clipboard_scope) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(clipboard_scope);
}

native_listener_id_t native_clipboard_scope_add_listener(native_clipboard_scope_t clipboard_scope, native_clipboard_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(self->AddListener<nativeapi::ClipboardEvent>(
        [callback, holder](const nativeapi::ClipboardEvent& event) {
          if (holder->revoked()) return;
          native_clipboard_event_t c_event = {};
          struct EventGuard {
            native_clipboard_event_t* value;
            ~EventGuard() { free_c_clipboard_event(value); }
          } guard{&c_event};
          if (!to_c_clipboard_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_clipboard_scope_add_listener_async(native_clipboard_scope_t clipboard_scope, native_clipboard_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return 0;
  }
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::ClipboardEvent>(*self,
        [callback, registration](const nativeapi::ClipboardEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_clipboard_event_t>(new native_clipboard_event_t{}, [](native_clipboard_event_t* value) { free_c_clipboard_event(value); delete value; });
            if (!to_c_clipboard_event(event, payload.get())) { if (request) request->Cancel(); return; }
            auto* event_pointer = payload.get();
            auto lease = std::make_shared<nativeapi::capi::EventDelivery>(registration->context, std::move(payload), std::move(vote));
            delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
            callback(event_pointer, delivery, registration->context->holder->get());
          } catch (...) {
            if (request) request->Cancel();
            if (delivery) native_event_delivery_complete(delivery, false);
          }
        }, registration->context->active));
  } catch (...) {
    return 0;
  }
}

bool native_clipboard_scope_remove_listener(native_clipboard_scope_t clipboard_scope, native_listener_id_t listener_id) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::ClipboardScope>(clipboard_scope);
  if (!self) {
    return false;
  }
  try {
    return self->RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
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

