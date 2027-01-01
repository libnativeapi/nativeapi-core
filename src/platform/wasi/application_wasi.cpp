#include "application_wasi.h"

#include <functional>
#include "../../application.h"
#include "../../window_manager.h"
#include "window_wasi.h"

namespace nativeapi {
namespace {

struct WasiApplicationState {
  wasi::ApplicationHost host;
  bool watching = false;
  bool has_last_brightness = false;
  Brightness last_brightness = Brightness::System;
  std::function<void(Brightness)> emit_brightness;
};

WasiApplicationState& State() {
  static WasiApplicationState state;
  return state;
}

Brightness MapBrightness(int32_t value) {
  if (value == 1)
    return Brightness::Light;
  if (value == 2)
    return Brightness::Dark;
  return Brightness::System;
}

}  // namespace

namespace wasi {

ApplicationHost& GetApplicationHost() {
  return State().host;
}

bool AttachApplicationHost(int32_t (*get_system_brightness)(),
                           void (*set_brightness_watching)(bool watching)) {
  if (!get_system_brightness)
    return false;
  auto& state = State();
  if (state.host.get_system_brightness)
    return false;
  state.host.get_system_brightness = get_system_brightness;
  state.host.set_brightness_watching = set_brightness_watching;
  const Brightness initial = MapBrightness(get_system_brightness());
  state.last_brightness = initial;
  state.has_last_brightness = (initial != Brightness::System);
  if (state.watching && state.host.set_brightness_watching) {
    state.host.set_brightness_watching(true);
  }
  return true;
}

void DetachApplicationHost() {
  auto& state = State();
  if (state.watching && state.host.set_brightness_watching) {
    state.host.set_brightness_watching(false);
  }
  state.host.get_system_brightness = nullptr;
  state.host.set_brightness_watching = nullptr;
  state.has_last_brightness = false;
  state.last_brightness = Brightness::System;
}

void NotifySystemBrightnessChanged(Brightness brightness) {
  if (brightness != Brightness::Light && brightness != Brightness::Dark)
    return;
  auto& state = State();
  if (state.has_last_brightness && state.last_brightness == brightness)
    return;
  state.last_brightness = brightness;
  state.has_last_brightness = true;
  auto emit = state.emit_brightness;
  if (emit) {
    emit(brightness);
  }
}

}  // namespace wasi

class Application::Impl {};

std::optional<std::string> Application::GetEnvironmentValue(const std::string& name) const {
  if (name.empty() || name.find_first_of("=\0", 0, 2) != std::string::npos) return std::nullopt;
  return std::nullopt;
}

Application::Application() : pimpl_(std::make_unique<Impl>()) {
  State().emit_brightness =
      CreateGuardedCallback<Brightness>(std::function<void(Brightness)>([this](Brightness mode) {
        Emit<ApplicationSystemBrightnessChangedEvent>(mode);
      }));
}

Application::~Application() {
  State().emit_brightness = {};
  ShutdownEmitter();
  InvalidateQuitRequest();
}

int Application::Run() {
  return 0;
}

int Application::Run(std::shared_ptr<Window>) {
  return 0;
}

void Application::Quit(int) {}

void Application::PerformQuit(int exit_code) {
  Quit(exit_code);
}

Brightness Application::GetSystemBrightness() const {
  auto& state = State();
  if (!state.host.get_system_brightness)
    return Brightness::System;
  return MapBrightness(state.host.get_system_brightness());
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return WindowManager::GetInstance().Get(wasi::Host().primary);
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  if (!window || window->GetId())
    wasi::Host().primary = window ? window->GetId() : 0;
}

void Application::StartEventListening() {
  auto& state = State();
  if (state.watching)
    return;
  state.watching = true;
  if (state.host.set_brightness_watching) {
    state.host.set_brightness_watching(true);
  }
}

void Application::StopEventListening() {
  auto& state = State();
  if (!state.watching)
    return;
  state.watching = false;
  if (state.host.set_brightness_watching) {
    state.host.set_brightness_watching(false);
  }
}

#define NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE
#define NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
#define NATIVEAPI_APPLICATION_CUSTOM_PRIMARY_WINDOW
#define NATIVEAPI_APPLICATION_CUSTOM_EVENTS
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
