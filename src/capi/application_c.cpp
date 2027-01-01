// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "application_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../foundation/event_request.h"
#include "event_request_c.h"
#include "../image.h"
#include "image_c.h"
#include "../window.h"
#include "window_c.h"
#include "../menu.h"
#include "menu_c.h"
#include "../application.h"

void native_application_metadata_free(native_application_metadata_t* value) {
  if (!value) return;
  free_c_str(value->identifier);
  value->identifier = nullptr;
  free_c_str(value->name);
  value->name = nullptr;
  nativeapi::HandleTable::GetInstance().Release(value->icon); value->icon = 0;
}

void native_frontmost_application_free(native_frontmost_application_t* value) {
  if (!value) return;
  free_c_str(value->identifier);
  value->identifier = nullptr;
  free_c_str(value->name);
  value->name = nullptr;
}

unsigned long native_running_application_get_process_id(native_running_application_t running_application) {
  return nativeapi::capi::WithHandle<nativeapi::RunningApplication, unsigned long>(running_application, "native_running_application_get_process_id", 0, [&](const auto& self) -> unsigned long { return self->GetProcessId(); });
}

char* native_running_application_get_identifier(native_running_application_t running_application) {
  return nativeapi::capi::WithHandle<nativeapi::RunningApplication, char*>(running_application, "native_running_application_get_identifier", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetIdentifier()); });
}

char* native_running_application_get_name(native_running_application_t running_application) {
  return nativeapi::capi::WithHandle<nativeapi::RunningApplication, char*>(running_application, "native_running_application_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

native_image_t native_running_application_get_icon(native_running_application_t running_application) {
  return nativeapi::capi::WithHandle<nativeapi::RunningApplication, native_image_t>(running_application, "native_running_application_get_icon", 0, [&](const auto& self) -> native_image_t { return nativeapi::capi::Insert(self->GetIcon()); });
}

bool native_running_application_is_frontmost(native_running_application_t running_application) {
  return nativeapi::capi::WithHandle<nativeapi::RunningApplication, bool>(running_application, "native_running_application_is_frontmost", false, [&](const auto& self) -> bool { return self->IsFrontmost(); });
}

void native_running_application_free(native_running_application_t running_application) { nativeapi::capi::Release(running_application); }
void native_running_application_list_free(native_running_application_list_t* list) { nativeapi::capi::FreeHandleList<native_running_application_list_t, native_running_application_t, &native_running_application_list_t::running_applications>(list); }
void native_running_application_list_release(native_running_application_list_t* list) { nativeapi::capi::ReleaseHandleList<native_running_application_list_t, native_running_application_t, &native_running_application_list_t::running_applications>(list); }

char* native_application_get_environment_value(const char* name) {
  return nativeapi::capi::Call<char*>("native_application_get_environment_value", nullptr, [&]() -> char* { return nativeapi::capi::OptionalToCStr(nativeapi::Application::GetInstance().GetEnvironmentValue(std::string(name ? name : ""))); });
}

bool native_application_set_identifier(const char* identifier) {
  return nativeapi::capi::Call<bool>("native_application_set_identifier", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetIdentifier(std::string(identifier ? identifier : "")); });
}

char* native_application_get_identifier(void) {
  return nativeapi::capi::Call<char*>("native_application_get_identifier", nullptr, [&]() -> char* { return to_c_str(nativeapi::Application::GetInstance().GetIdentifier()); });
}

int native_application_run(void) {
  return nativeapi::capi::Call<int>("native_application_run", 0, [&]() -> int { return nativeapi::Application::GetInstance().Run(); });
}

int native_application_run_with_window(native_window_t window) {
  return nativeapi::capi::Call<int>("native_application_run_with_window", 0, [&]() -> int {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::Application::GetInstance().Run(window_cpp);
  });
}

void native_application_quit(int exit_code) {
  nativeapi::capi::CallVoid("native_application_quit", [&]() { nativeapi::Application::GetInstance().Quit(exit_code); });
}

bool native_application_is_running(void) {
  return nativeapi::capi::Call<bool>("native_application_is_running", false, [&]() -> bool { return nativeapi::Application::GetInstance().IsRunning(); });
}

bool native_application_is_single_instance(void) {
  return nativeapi::capi::Call<bool>("native_application_is_single_instance", false, [&]() -> bool { return nativeapi::Application::GetInstance().IsSingleInstance(); });
}

bool native_application_request_single_instance_lock(const char* identifier, native_string_list_t arguments) {
  return nativeapi::capi::Call<bool>("native_application_request_single_instance_lock", false, [&]() -> bool {
    std::vector<std::string> arguments_cpp;
    for (long i = 0; i < arguments.count; ++i) {
      arguments_cpp.emplace_back(arguments.items[i] ? arguments.items[i] : "");
    }
    return nativeapi::Application::GetInstance().RequestSingleInstanceLock(std::string(identifier ? identifier : ""), arguments_cpp);
  });
}

bool native_application_has_single_instance_lock(void) {
  return nativeapi::capi::Call<bool>("native_application_has_single_instance_lock", false, [&]() -> bool { return nativeapi::Application::GetInstance().HasSingleInstanceLock(); });
}

void native_application_release_single_instance_lock(void) {
  nativeapi::capi::CallVoid("native_application_release_single_instance_lock", [&]() { nativeapi::Application::GetInstance().ReleaseSingleInstanceLock(); });
}

bool native_application_show(void) {
  return nativeapi::capi::Call<bool>("native_application_show", false, [&]() -> bool { return nativeapi::Application::GetInstance().Show(); });
}

bool native_application_hide(void) {
  return nativeapi::capi::Call<bool>("native_application_hide", false, [&]() -> bool { return nativeapi::Application::GetInstance().Hide(); });
}

bool native_application_is_visible(void) {
  return nativeapi::capi::Call<bool>("native_application_is_visible", false, [&]() -> bool { return nativeapi::Application::GetInstance().IsVisible(); });
}

bool native_application_set_icon(const char* icon_path) {
  return nativeapi::capi::Call<bool>("native_application_set_icon", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetIcon(std::string(icon_path ? icon_path : "")); });
}

bool native_application_set_icon_image(native_image_t image) {
  return nativeapi::capi::Call<bool>("native_application_set_icon_image", false, [&]() -> bool {
    auto image_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Image>(image);
    return nativeapi::Application::GetInstance().SetIconImage(image_cpp);
  });
}

bool native_application_reset_icon(void) {
  return nativeapi::capi::Call<bool>("native_application_reset_icon", false, [&]() -> bool { return nativeapi::Application::GetInstance().ResetIcon(); });
}

bool native_application_set_terminate_after_last_window_closed(bool is_enabled) {
  return nativeapi::capi::Call<bool>("native_application_set_terminate_after_last_window_closed", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetTerminateAfterLastWindowClosed(is_enabled); });
}

bool native_application_should_terminate_after_last_window_closed(void) {
  return nativeapi::capi::Call<bool>("native_application_should_terminate_after_last_window_closed", false, [&]() -> bool { return nativeapi::Application::GetInstance().ShouldTerminateAfterLastWindowClosed(); });
}

bool native_application_is_active(void) {
  return nativeapi::capi::Call<bool>("native_application_is_active", false, [&]() -> bool { return nativeapi::Application::GetInstance().IsActive(); });
}

native_application_lifecycle_phase_t native_application_get_lifecycle_phase(void) {
  return nativeapi::capi::Call<native_application_lifecycle_phase_t>("native_application_get_lifecycle_phase", static_cast<native_application_lifecycle_phase_t>(NATIVE_APPLICATION_LIFECYCLE_PHASE_ACTIVE), [&]() -> native_application_lifecycle_phase_t { return to_c_application_lifecycle_phase(nativeapi::Application::GetInstance().GetLifecyclePhase()); });
}

bool native_application_deactivate(void) {
  return nativeapi::capi::Call<bool>("native_application_deactivate", false, [&]() -> bool { return nativeapi::Application::GetInstance().Deactivate(); });
}

bool native_application_set_dock_icon_visible(bool visible) {
  return nativeapi::capi::Call<bool>("native_application_set_dock_icon_visible", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetDockIconVisible(visible); });
}

bool native_application_set_progress_bar(double progress) {
  return nativeapi::capi::Call<bool>("native_application_set_progress_bar", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetProgressBar(progress); });
}

bool native_application_set_badge_label(const char* label) {
  return nativeapi::capi::Call<bool>("native_application_set_badge_label", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetBadgeLabel(std::string(label ? label : "")); });
}

char* native_application_get_badge_label(void) {
  return nativeapi::capi::Call<char*>("native_application_get_badge_label", nullptr, [&]() -> char* { return to_c_str(nativeapi::Application::GetInstance().GetBadgeLabel()); });
}

bool native_application_set_brightness(native_brightness_t brightness) {
  return nativeapi::capi::Call<bool>("native_application_set_brightness", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetBrightness(to_cpp_brightness(brightness)); });
}

native_brightness_t native_application_get_system_brightness(void) {
  return nativeapi::capi::Call<native_brightness_t>("native_application_get_system_brightness", static_cast<native_brightness_t>(0), [&]() -> native_brightness_t { return to_c_brightness(nativeapi::Application::GetInstance().GetSystemBrightness()); });
}

char* native_application_get_system_locale(void) {
  return nativeapi::capi::Call<char*>("native_application_get_system_locale", nullptr, [&]() -> char* { return to_c_str(nativeapi::Application::GetInstance().GetSystemLocale()); });
}

native_string_list_t native_application_get_preferred_languages(void) {
  return nativeapi::capi::Call<native_string_list_t>("native_application_get_preferred_languages", native_string_list_t{}, [&]() -> native_string_list_t { return to_c_string_list(nativeapi::Application::GetInstance().GetPreferredLanguages()); });
}

bool native_application_set_menu_bar(native_menu_t menu) {
  return nativeapi::capi::Call<bool>("native_application_set_menu_bar", false, [&]() -> bool {
    auto menu_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Menu>(menu);
    return nativeapi::Application::GetInstance().SetMenuBar(menu_cpp);
  });
}

native_window_t native_application_get_primary_window(void) {
  return nativeapi::capi::Call<native_window_t>("native_application_get_primary_window", 0, [&]() -> native_window_t { return nativeapi::capi::Insert(nativeapi::Application::GetInstance().GetPrimaryWindow()); });
}

void native_application_set_primary_window(native_window_t window) {
  nativeapi::capi::CallVoid("native_application_set_primary_window", [&]() {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    nativeapi::Application::GetInstance().SetPrimaryWindow(window_cpp);
  });
}

native_window_list_t native_application_get_all_windows(void) {
  return nativeapi::capi::Call<native_window_list_t>("native_application_get_all_windows", native_window_list_t{}, [&]() -> native_window_list_t { return nativeapi::capi::MakeSharedHandleList<native_window_list_t, native_window_t, &native_window_list_t::windows>(nativeapi::Application::GetInstance().GetAllWindows()); });
}

native_frontmost_application_t native_application_get_frontmost_application(void) {
  return nativeapi::capi::Call<native_frontmost_application_t>("native_application_get_frontmost_application", native_frontmost_application_t{}, [&]() -> native_frontmost_application_t { return to_c_frontmost_application(nativeapi::Application::GetInstance().GetFrontmostApplication()); });
}

native_running_application_list_t native_application_get_running_applications(void) {
  return nativeapi::capi::Call<native_running_application_list_t>("native_application_get_running_applications", native_running_application_list_t{}, [&]() -> native_running_application_list_t { return nativeapi::capi::MakeSharedHandleList<native_running_application_list_t, native_running_application_t, &native_running_application_list_t::running_applications>(nativeapi::Application::GetInstance().GetRunningApplications()); });
}

native_application_metadata_t native_application_resolve_app_metadata(const char* identifier_or_path) {
  return nativeapi::capi::Call<native_application_metadata_t>("native_application_resolve_app_metadata", native_application_metadata_t{}, [&]() -> native_application_metadata_t { return to_c_application_metadata(nativeapi::Application::GetInstance().ResolveAppMetadata(std::string(identifier_or_path ? identifier_or_path : ""))); });
}

void native_application_set_log_level(native_log_level_t level) {
  nativeapi::capi::CallVoid("native_application_set_log_level", [&]() { nativeapi::Application::GetInstance().SetLogLevel(to_cpp_log_level(level)); });
}

native_log_level_t native_application_get_log_level(void) {
  return nativeapi::capi::Call<native_log_level_t>("native_application_get_log_level", static_cast<native_log_level_t>(NATIVE_LOG_LEVEL_OFF), [&]() -> native_log_level_t { return to_c_log_level(nativeapi::Application::GetInstance().GetLogLevel()); });
}

bool native_application_set_log_file(const char* path) {
  return nativeapi::capi::Call<bool>("native_application_set_log_file", false, [&]() -> bool { return nativeapi::Application::GetInstance().SetLogFile(std::string(path ? path : "")); });
}

char* native_application_get_log_file(void) {
  return nativeapi::capi::Call<char*>("native_application_get_log_file", nullptr, [&]() -> char* { return to_c_str(nativeapi::Application::GetInstance().GetLogFile()); });
}

native_listener_id_t native_application_add_listener(native_application_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::ApplicationEvent, native_application_event_t, to_c_application_event, free_c_application_event>(nativeapi::Application::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_application_add_listener_async(native_application_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::ApplicationEvent, native_application_event_t, to_c_application_event, free_c_application_event>(nativeapi::Application::GetInstance(), callback, std::move(holder), [](const nativeapi::ApplicationEvent& event) -> std::shared_ptr<nativeapi::EventRequest> {
    std::shared_ptr<nativeapi::EventRequest> request;
    if (const auto* typed = dynamic_cast<const nativeapi::ApplicationQuitRequestedEvent*>(&event)) request = typed->GetRequest();
    return request;
  });
}

bool native_application_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::Application::GetInstance(), listener_id);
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
  if (const auto* typed = dynamic_cast<const nativeapi::RunningApplicationLaunchedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_LAUNCHED;
    out->data.running_application_launched.application = nativeapi::HandleTable::GetInstance().Insert(typed->GetApplication());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::RunningApplicationTerminatedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_TERMINATED;
    out->data.running_application_terminated.application = nativeapi::HandleTable::GetInstance().Insert(typed->GetApplication());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationLifecyclePhaseChangedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_LIFECYCLE_PHASE_CHANGED;
    out->data.lifecycle_phase_changed.phase = to_c_application_lifecycle_phase(typed->GetPhase());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationMemoryWarningEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_MEMORY_WARNING;
    out->data.memory_warning.level = to_c_memory_pressure_level(typed->GetLevel());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::ApplicationLocaleChangedEvent*>(&event)) {
    out->type = NATIVE_APPLICATION_EVENT_TYPE_LOCALE_CHANGED;
    out->data.locale_changed.locale = to_c_str(typed->GetLocale());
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
  if (value->type == NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_LAUNCHED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.running_application_launched.application);
    value->data.running_application_launched.application = 0;
  }
  if (value->type == NATIVE_APPLICATION_EVENT_TYPE_RUNNING_APPLICATION_TERMINATED) {
    nativeapi::HandleTable::GetInstance().Release(value->data.running_application_terminated.application);
    value->data.running_application_terminated.application = 0;
  }
  if (value->type == NATIVE_APPLICATION_EVENT_TYPE_LOCALE_CHANGED) {
    free_c_str(value->data.locale_changed.locale);
    value->data.locale_changed.locale = nullptr;
  }
}

