#include "../../application.h"
#include "../../window_manager.h"


namespace nativeapi {

class Application::Impl {
 public:
  Impl() {}
};

Application::Application() : pimpl_(std::make_unique<Impl>()) {}
Application::~Application() {
  ShutdownEmitter();
  InvalidateQuitRequest();
}

int Application::Run() {
  return 0;
}

int Application::Run(std::shared_ptr<Window> window) {
  return 0;
}

void Application::Quit(int exit_code) {
}

void Application::PerformQuit(int exit_code) {
  Quit(exit_code);
}

bool Application::IsRunning() const {
  return true;
}

bool Application::IsSingleInstance() const {
  return false;
}

bool Application::RequestSingleInstanceLock(const std::string&,
                                            const std::vector<std::string>&) {
  return false;
}

bool Application::HasSingleInstanceLock() const {
  return false;
}

void Application::ReleaseSingleInstanceLock() {}

// No application-level hiding here; see Application::Hide().
bool Application::Show() {
  return false;
}

bool Application::Hide() {
  return false;
}

bool Application::IsVisible() const {
  return true;
}

bool Application::SetIcon(const std::string& icon_path) {
  return false;
}

bool Application::SetTerminateAfterLastWindowClosed(bool) { return false; }
bool Application::ShouldTerminateAfterLastWindowClosed() const { return false; }
bool Application::IsActive() const { return false; }
bool Application::Deactivate() { return false; }

bool Application::SetDockIconVisible(bool visible) {
  return false;
}

bool Application::SetProgressBar(double progress) {
  return false;
}

bool Application::SetBadgeLabel(const std::string& label) {
  return false;
}

bool Application::SetBrightness(Brightness brightness) {
  return false;
}

Brightness Application::GetSystemBrightness() const {
  return Brightness::System;
}

bool Application::SetMenuBar(std::shared_ptr<Menu> menu) {
  return false;
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return nullptr;
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
}

std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  auto& window_manager = WindowManager::GetInstance();
  return window_manager.GetAll();
}

void Application::StartEventListening() {}

void Application::StopEventListening() {}

}  // namespace nativeapi
