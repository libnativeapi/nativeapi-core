// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "application_c.h"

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
#include "../foundation/event_request.h"
#include "event_request_c.h"
#include "../window.h"
#include "window_c.h"
#include "../menu.h"
#include "menu_c.h"
#include "../application.h"

int native_application_run(void) {
  try {
    return nativeapi::Application::GetInstance().Run();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_run: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_run: unexpected exception");
    return 0;
  }
}

int native_application_run_with_window(native_window_t window) {
  try {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::Application::GetInstance().Run(window_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_run_with_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_run_with_window: unexpected exception");
    return 0;
  }
}

void native_application_quit(int exit_code) {
  try {
    nativeapi::Application::GetInstance().Quit(exit_code);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_quit: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_quit: unexpected exception");
    return;
  }
}

bool native_application_is_running(void) {
  try {
    return nativeapi::Application::GetInstance().IsRunning();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_running: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_running: unexpected exception");
    return false;
  }
}

bool native_application_is_single_instance(void) {
  try {
    return nativeapi::Application::GetInstance().IsSingleInstance();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_single_instance: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_single_instance: unexpected exception");
    return false;
  }
}

bool native_application_request_single_instance_lock(const char* identifier, native_string_list_t arguments) {
  try {
    std::vector<std::string> arguments_cpp;
    for (long i = 0; i < arguments.count; ++i) {
      arguments_cpp.emplace_back(arguments.items[i] ? arguments.items[i] : "");
    }
    return nativeapi::Application::GetInstance().RequestSingleInstanceLock(std::string(identifier ? identifier : ""), arguments_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_request_single_instance_lock: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_request_single_instance_lock: unexpected exception");
    return false;
  }
}

bool native_application_has_single_instance_lock(void) {
  try {
    return nativeapi::Application::GetInstance().HasSingleInstanceLock();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_has_single_instance_lock: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_has_single_instance_lock: unexpected exception");
    return false;
  }
}

void native_application_release_single_instance_lock(void) {
  try {
    nativeapi::Application::GetInstance().ReleaseSingleInstanceLock();
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_release_single_instance_lock: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_release_single_instance_lock: unexpected exception");
    return;
  }
}

bool native_application_show(void) {
  try {
    return nativeapi::Application::GetInstance().Show();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_show: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_show: unexpected exception");
    return false;
  }
}

bool native_application_hide(void) {
  try {
    return nativeapi::Application::GetInstance().Hide();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_hide: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_hide: unexpected exception");
    return false;
  }
}

bool native_application_is_visible(void) {
  try {
    return nativeapi::Application::GetInstance().IsVisible();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_visible: unexpected exception");
    return false;
  }
}

bool native_application_set_icon(const char* icon_path) {
  try {
    return nativeapi::Application::GetInstance().SetIcon(std::string(icon_path ? icon_path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_icon: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_icon: unexpected exception");
    return false;
  }
}

bool native_application_set_terminate_after_last_window_closed(bool is_enabled) {
  try {
    return nativeapi::Application::GetInstance().SetTerminateAfterLastWindowClosed(is_enabled);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_terminate_after_last_window_closed: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_terminate_after_last_window_closed: unexpected exception");
    return false;
  }
}

bool native_application_should_terminate_after_last_window_closed(void) {
  try {
    return nativeapi::Application::GetInstance().ShouldTerminateAfterLastWindowClosed();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_should_terminate_after_last_window_closed: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_should_terminate_after_last_window_closed: unexpected exception");
    return false;
  }
}

bool native_application_is_active(void) {
  try {
    return nativeapi::Application::GetInstance().IsActive();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_active: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_is_active: unexpected exception");
    return false;
  }
}

bool native_application_deactivate(void) {
  try {
    return nativeapi::Application::GetInstance().Deactivate();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_deactivate: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_deactivate: unexpected exception");
    return false;
  }
}

bool native_application_set_dock_icon_visible(bool visible) {
  try {
    return nativeapi::Application::GetInstance().SetDockIconVisible(visible);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_dock_icon_visible: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_dock_icon_visible: unexpected exception");
    return false;
  }
}

bool native_application_set_progress_bar(double progress) {
  try {
    return nativeapi::Application::GetInstance().SetProgressBar(progress);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_progress_bar: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_progress_bar: unexpected exception");
    return false;
  }
}

bool native_application_set_badge_label(const char* label) {
  try {
    return nativeapi::Application::GetInstance().SetBadgeLabel(std::string(label ? label : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_badge_label: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_badge_label: unexpected exception");
    return false;
  }
}

bool native_application_set_brightness(native_brightness_t brightness) {
  try {
    return nativeapi::Application::GetInstance().SetBrightness(to_cpp_brightness(brightness));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_brightness: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_brightness: unexpected exception");
    return false;
  }
}

native_brightness_t native_application_get_system_brightness(void) {
  try {
    return to_c_brightness(nativeapi::Application::GetInstance().GetSystemBrightness());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_system_brightness: unexpected exception: " << e.what());
    return (native_brightness_t)0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_system_brightness: unexpected exception");
    return (native_brightness_t)0;
  }
}

bool native_application_set_menu_bar(native_menu_t menu) {
  try {
    auto menu_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
    return nativeapi::Application::GetInstance().SetMenuBar(menu_cpp);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_menu_bar: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_menu_bar: unexpected exception");
    return false;
  }
}

native_window_t native_application_get_primary_window(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::Application::GetInstance().GetPrimaryWindow());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_primary_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_primary_window: unexpected exception");
    return 0;
  }
}

void native_application_set_primary_window(native_window_t window) {
  try {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    nativeapi::Application::GetInstance().SetPrimaryWindow(window_cpp);
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_primary_window: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_primary_window: unexpected exception");
    return;
  }
}

native_window_list_t native_application_get_all_windows(void) {
  try {
    const auto items = nativeapi::Application::GetInstance().GetAllWindows();
    native_window_list_t list = {};
    if (items.empty()) {
      return list;
    }
    list.windows = new (std::nothrow) native_window_t[items.size()]();
    if (!list.windows) {
      return list;
    }
    size_t inserted = 0;
    try {
      for (size_t i = 0; i < items.size(); ++i) {
        list.windows[i] = nativeapi::HandleTable::GetInstance().Insert(items[i]);
        ++inserted;
      }
    } catch (...) {
      for (size_t i = 0; i < inserted; ++i) {
        nativeapi::HandleTable::GetInstance().Release(list.windows[i]);
      }
      delete[] list.windows;
      list.windows = nullptr;
      list.count = 0;
      throw;
    }
    list.count = static_cast<long>(items.size());
    return list;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_all_windows: unexpected exception: " << e.what());
    native_window_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_all_windows: unexpected exception");
    native_window_list_t empty = {};
    return empty;
  }
}

void native_application_set_log_level(native_log_level_t level) {
  try {
    nativeapi::Application::GetInstance().SetLogLevel(to_cpp_log_level(level));
    return;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_log_level: unexpected exception: " << e.what());
    return;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_log_level: unexpected exception");
    return;
  }
}

native_log_level_t native_application_get_log_level(void) {
  try {
    return to_c_log_level(nativeapi::Application::GetInstance().GetLogLevel());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_log_level: unexpected exception: " << e.what());
    return (native_log_level_t)NATIVE_LOG_LEVEL_OFF;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_log_level: unexpected exception");
    return (native_log_level_t)NATIVE_LOG_LEVEL_OFF;
  }
}

bool native_application_set_log_file(const char* path) {
  try {
    return nativeapi::Application::GetInstance().SetLogFile(std::string(path ? path : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_log_file: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_set_log_file: unexpected exception");
    return false;
  }
}

char* native_application_get_log_file(void) {
  try {
    return to_c_str(nativeapi::Application::GetInstance().GetLogFile());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_log_file: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_application_get_log_file: unexpected exception");
    return nullptr;
  }
}

native_listener_id_t native_application_add_listener(native_application_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) {
    return 0;
  }
  try {
    return static_cast<native_listener_id_t>(nativeapi::Application::GetInstance().AddListener<nativeapi::ApplicationEvent>(
        [callback, holder](const nativeapi::ApplicationEvent& event) {
          if (holder->revoked()) return;
          native_application_event_t c_event = {};
          struct EventGuard {
            native_application_event_t* value;
            ~EventGuard() { free_c_application_event(value); }
          } guard{&c_event};
          if (!to_c_application_event(event, &c_event)) {
            return;
          }
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

native_listener_id_t native_application_add_listener_async(native_application_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<nativeapi::capi::EventDeliveryRegistration>(holder);
    return static_cast<native_listener_id_t>(nativeapi::detail::EventListenerDispatch::AddListener<nativeapi::ApplicationEvent>(nativeapi::Application::GetInstance(),
        [callback, registration](const nativeapi::ApplicationEvent& event) {
          if (registration->context->holder->revoked()) return;
          std::shared_ptr<nativeapi::EventRequest> request;
          if (const auto* typed = dynamic_cast<const nativeapi::ApplicationQuitRequestedEvent*>(&event)) request = typed->GetRequest();
          auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
          native_event_delivery_t delivery = 0;
          try {
            auto payload = std::shared_ptr<native_application_event_t>(new native_application_event_t{}, [](native_application_event_t* value) { free_c_application_event(value); delete value; });
            if (!to_c_application_event(event, payload.get())) { if (request) request->Cancel(); return; }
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

bool native_application_remove_listener(native_listener_id_t listener_id) {
  try {
    return nativeapi::Application::GetInstance().RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

bool to_c_application_event(const nativeapi::ApplicationEvent& event, native_application_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_application_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationStartedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_STARTED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationExitingEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_EXITING;
    out->data.exiting.exit_code = typed->GetExitCode();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationActivatedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_ACTIVATED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationDeactivatedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_DEACTIVATED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationQuitRequestedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_QUIT_REQUESTED;
    out->data.quit_requested.request = nativeapi::HandleTable::GetInstance().Insert(typed->GetRequest());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationSystemBrightnessChangedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_BRIGHTNESS_CHANGED;
    out->data.system_brightness_changed.brightness = to_c_brightness(typed->GetBrightness());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationSecondInstanceEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_SECOND_INSTANCE;
    out->data.second_instance.arguments = to_c_string_list(typed->GetArguments());
    out->data.second_instance.working_directory = to_c_str(typed->GetWorkingDirectory());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationReopenedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_REOPENED;
    out->data.reopened.has_visible_windows = typed->GetHasVisibleWindows();
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationSystemShutdownEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_SHUTDOWN;
    out->data.system_shutdown.shutdown_reason = to_c_system_shutdown_reason(typed->GetShutdownReason());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationSystemSessionChangedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_SYSTEM_SESSION_CHANGED;
    out->data.system_session_changed.session_change_reason = to_c_system_session_change_reason(typed->GetSessionChangeReason());
    out->data.system_session_changed.session_id = typed->GetSessionId();
    return true;
  }
  return false;
}

void free_c_application_event(native_application_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_APPLICATION_EVENT_TYPE_QUIT_REQUESTED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.quit_requested.request);
    value->data.quit_requested.request = 0;
  }
  if (value->type == NATIVE_APPLICATION_EVENT_TYPE_SECOND_INSTANCE) {
    native_string_list_free(&value->data.second_instance.arguments);
    free_c_str(value->data.second_instance.working_directory);
    value->data.second_instance.working_directory = nullptr;
  }
}

