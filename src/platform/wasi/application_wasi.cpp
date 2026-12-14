#include "../../application.h"
#include "../../window_manager.h"
#include "window_wasi.h"
namespace nativeapi {
class Application::Impl {};
Application::Application() : pimpl_(std::make_unique<Impl>()) {}
Application::~Application() {
  ShutdownEmitter();
  InvalidateQuitRequest();
}
// The WASI host owns the process lifecycle; never block or terminate it.
int Application::Run() {
  return 0;
}
int Application::Run(std::shared_ptr<Window>) {
  return 0;
}
void Application::Quit(int) {}
void Application::PerformQuit(int) {}
bool Application::IsRunning() const {
  return false;
}
bool Application::IsSingleInstance() const {
  return false;
}
bool Application::RequestSingleInstanceLock(const std::string&, const std::vector<std::string>&) {
  return false;
}
bool Application::HasSingleInstanceLock() const {
  return false;
}
void Application::ReleaseSingleInstanceLock() {}
bool Application::Show() {
  return false;
}
bool Application::Hide() {
  return false;
}
bool Application::IsVisible() const {
  return false;
}
bool Application::SetIcon(const std::string&) {
  return false;
}
bool Application::SetTerminateAfterLastWindowClosed(bool) { return false; }
bool Application::ShouldTerminateAfterLastWindowClosed() const { return false; }
bool Application::IsActive() const { return false; }
bool Application::Deactivate() { return false; }

bool Application::SetDockIconVisible(bool) {
  return false;
}
bool Application::SetProgressBar(double) {
  return false;
}
bool Application::SetBadgeLabel(const std::string&) {
  return false;
}
bool Application::SetBrightness(Brightness) {
  return false;
}
Brightness Application::GetSystemBrightness() const {
  return Brightness::System;
}
bool Application::SetMenuBar(std::shared_ptr<Menu>) {
  return false;
}
std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return WindowManager::GetInstance().Get(wasi::Host().primary);
}
void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  if (!window || window->GetId())
    wasi::Host().primary = window ? window->GetId() : 0;
}
std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  return WindowManager::GetInstance().GetAll();
}
void Application::StartEventListening() {}
void Application::StopEventListening() {}
}  // namespace nativeapi
