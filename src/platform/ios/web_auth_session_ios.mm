#import <AuthenticationServices/AuthenticationServices.h>
#import <UIKit/UIKit.h>

#include <memory>

#include "../../window.h"
#include "ios_runtime.h"

namespace {

API_AVAILABLE(ios(13.0))
ASPresentationAnchor ResolveWebAuthPresentationAnchor(
    std::shared_ptr<nativeapi::Window> preferred_window) {
  return nativeapi::ios::GetActiveKeyWindow(std::move(preferred_window));
}

}  // namespace

#include "../shared/web_auth_session_apple.inl"
