#import <AuthenticationServices/AuthenticationServices.h>
#import <Cocoa/Cocoa.h>

#include <memory>

#include "../../window.h"

namespace {

API_AVAILABLE(macos(10.15))
ASPresentationAnchor ResolveWebAuthPresentationAnchor(
    std::shared_ptr<nativeapi::Window> preferred_window) {
  if (preferred_window) {
    void* raw = preferred_window->GetNativeObject();
    NSWindow* win = (__bridge NSWindow*)raw;
    if (win && [win isKindOfClass:[NSWindow class]]) {
      return win;
    }
  }
  if (!NSApp) {
    return nil;
  }
  NSWindow* key = [NSApp keyWindow];
  if (key && [key isVisible]) {
    return key;
  }
  NSWindow* main = [NSApp mainWindow];
  if (main && [main isVisible]) {
    return main;
  }
  for (NSWindow* win in [NSApp windows]) {
    if ([win isVisible] && ![win isMiniaturized]) {
      return win;
    }
  }
  return key ? key : main;
}

}  // namespace

#include "../shared/web_auth_session_apple.inl"
