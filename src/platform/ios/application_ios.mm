#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <string>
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
  // On iOS, application lifecycle is managed by UIApplication
  // This is typically handled in the AppDelegate
  return 0;
}

int Application::Run(std::shared_ptr<Window> window) {
  // iOS manages app lifecycle through UIApplication
  return 0;
}

void Application::Quit(int exit_code) {
  // On iOS, apps don't exit programmatically
  // The system manages app lifecycle
}

void Application::PerformQuit(int exit_code) {
  Quit(exit_code);
}

bool Application::IsRunning() const {
  UIApplication* app = [UIApplication sharedApplication];
  return app != nil;
}

bool Application::IsSingleInstance() const {
  return true;  // iOS apps are always single instance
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
  // iOS app icons are set in Info.plist
  return false;
}

bool Application::SetTerminateAfterLastWindowClosed(bool) { return false; }
bool Application::ShouldTerminateAfterLastWindowClosed() const { return false; }
bool Application::IsActive() const { return false; }
bool Application::Deactivate() { return false; }

bool Application::SetDockIconVisible(bool visible) {
  // Not applicable to iOS
  return false;
}

bool Application::SetProgressBar(double progress) {
  // Not applicable to iOS
  return false;
}

bool Application::SetBadgeLabel(const std::string& label) {
  // Not applicable to iOS
  return false;
}

bool Application::SetBrightness(Brightness brightness) {
  // Not applicable to iOS
  return false;
}

Brightness Application::GetSystemBrightness() const {
  if (@available(iOS 13.0, *)) {
    UIUserInterfaceStyle style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
    if (style == UIUserInterfaceStyleDark) {
      return Brightness::Dark;
    }
    if (style == UIUserInterfaceStyleLight) {
      return Brightness::Light;
    }
  }
  return Brightness::System;
}

bool Application::SetMenuBar(std::shared_ptr<Menu> menu) {
  // iOS doesn't have a menu bar
  return false;
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return nullptr;
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  // iOS manages primary window through UIApplication
}

std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  auto& window_manager = WindowManager::GetInstance();
  return window_manager.GetAll();
}

void Application::StartEventListening() {}

void Application::StopEventListening() {}

}  // namespace nativeapi
