// Shared Application no-op methods for platforms where desktop lifecycle
// controls are unsupported. Include inside `namespace nativeapi { ... }` after
// `../../application.h` and `../../window_manager.h`.

#ifndef NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE
class Application::Impl {};
Application::Application() : pimpl_(std::make_unique<Impl>()) {}
Application::~Application() {
  ShutdownEmitter();
  InvalidateQuitRequest();
}
int Application::Run() { return 0; }
int Application::Run(std::shared_ptr<Window>) { return 0; }
void Application::Quit(int) {}
void Application::PerformQuit(int exit_code) { Quit(exit_code); }
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_RUNNING
bool Application::IsRunning() const {
#if defined(__wasi__)
  return false;
#else
  return true;
#endif
}
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_SINGLE_INSTANCE
bool Application::IsSingleInstance() const { return false; }
#endif

bool Application::RequestSingleInstanceLock(const std::string&, const std::vector<std::string>&) {
  return false;
}
bool Application::HasSingleInstanceLock() const { return false; }
void Application::ReleaseSingleInstanceLock() {}

#ifndef NATIVEAPI_APPLICATION_CUSTOM_IDENTIFIER
bool Application::SetIdentifier(const std::string&) { return false; }
std::string Application::GetIdentifier() const { return ""; }
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_VISIBILITY
bool Application::Show() { return false; }
bool Application::Hide() { return false; }
bool Application::IsVisible() const {
#if defined(__wasi__)
  return false;
#else
  return true;
#endif
}
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_ICON
bool Application::SetIcon(const std::string&) { return false; }
bool Application::SetIconImage(std::shared_ptr<Image>) { return false; }
bool Application::ResetIcon() { return false; }
#endif

bool Application::SetTerminateAfterLastWindowClosed(bool) { return false; }
bool Application::ShouldTerminateAfterLastWindowClosed() const { return false; }
#ifndef NATIVEAPI_APPLICATION_CUSTOM_ACTIVE
bool Application::IsActive() const { return false; }
#endif
#ifndef NATIVEAPI_APPLICATION_CUSTOM_LIFECYCLE_PHASE
ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  return IsActive() ? ApplicationLifecyclePhase::Active : ApplicationLifecyclePhase::Inactive;
}
#endif
bool Application::Deactivate() { return false; }
bool Application::SetDockIconVisible(bool) { return false; }
bool Application::SetProgressBar(double) { return false; }

#ifndef NATIVEAPI_APPLICATION_CUSTOM_BADGE
bool Application::SetBadgeLabel(const std::string&) { return false; }
std::string Application::GetBadgeLabel() const { return ""; }
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_BRIGHTNESS
bool Application::SetBrightness(Brightness) { return false; }
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
Brightness Application::GetSystemBrightness() const { return Brightness::System; }
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_LOCALE
std::string Application::GetSystemLocale() const { return ""; }
std::vector<std::string> Application::GetPreferredLanguages() const {
  const std::string locale = GetSystemLocale();
  if (locale.empty()) {
    return {};
  }
  return {locale};
}
#endif

bool Application::SetMenuBar(std::shared_ptr<Menu>) { return false; }

#ifndef NATIVEAPI_APPLICATION_CUSTOM_PRIMARY_WINDOW
std::shared_ptr<Window> Application::GetPrimaryWindow() const { return nullptr; }
void Application::SetPrimaryWindow(std::shared_ptr<Window>) {}
#endif

#ifndef NATIVEAPI_APPLICATION_CUSTOM_ALL_WINDOWS
std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  return WindowManager::GetInstance().GetAll();
}
#endif

FrontmostApplication Application::GetFrontmostApplication() const { return {}; }
std::vector<std::shared_ptr<RunningApplication>> Application::GetRunningApplications() const {
  return {};
}
ApplicationMetadata Application::ResolveAppMetadata(const std::string&) const { return {}; }

#ifndef NATIVEAPI_APPLICATION_CUSTOM_EVENTS
void Application::StartEventListening() {}
void Application::StopEventListening() {}
#endif
