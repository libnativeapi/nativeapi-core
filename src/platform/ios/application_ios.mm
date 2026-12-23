#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#include <string>
#include "../../application.h"
#include "../../window_manager.h"

namespace nativeapi {

bool Application::IsRunning() const {
  return [UIApplication sharedApplication] != nil;
}

bool Application::IsSingleInstance() const {
  return true;  // iOS apps are always single instance
}

Brightness Application::GetSystemBrightness() const {
  if (@available(iOS 13.0, *)) {
    UIUserInterfaceStyle style = UIScreen.mainScreen.traitCollection.userInterfaceStyle;
    if (style == UIUserInterfaceStyleDark)
      return Brightness::Dark;
    if (style == UIUserInterfaceStyleLight)
      return Brightness::Light;
  }
  return Brightness::System;
}

#define NATIVEAPI_APPLICATION_CUSTOM_RUNNING
#define NATIVEAPI_APPLICATION_CUSTOM_SINGLE_INSTANCE
#define NATIVEAPI_APPLICATION_CUSTOM_SYSTEM_BRIGHTNESS
#include "../shared/stubs/application_noop.inl"

}  // namespace nativeapi
