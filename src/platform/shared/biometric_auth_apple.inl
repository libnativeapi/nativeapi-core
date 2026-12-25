#import <Foundation/Foundation.h>
#import <LocalAuthentication/LocalAuthentication.h>
#include <TargetConditionals.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../biometric_auth.h"
#include "../../biometric_auth_request_table.h"
#include "../../foundation/log.h"

asm(".linker_option \"-framework\", \"LocalAuthentication\"");

namespace nativeapi {
namespace {

// ARC- and MRC-safe owning wrapper around LAContext.
class RetainedLAContext {
 public:
  RetainedLAContext() = default;

  explicit RetainedLAContext(LAContext* context) {
    if (context) {
#if __has_feature(objc_arc)
      raw_ = (__bridge_retained void*)context;
#else
      raw_ = [context retain];
#endif
    }
  }

  ~RetainedLAContext() { Reset(); }

  RetainedLAContext(const RetainedLAContext&) = delete;
  RetainedLAContext& operator=(const RetainedLAContext&) = delete;

  LAContext* Get() const {
#if __has_feature(objc_arc)
    return (__bridge LAContext*)raw_;
#else
    return static_cast<LAContext*>(raw_);
#endif
  }

  void Reset() {
    if (raw_) {
#if __has_feature(objc_arc)
      LAContext* ctx = (__bridge_transfer LAContext*)raw_;
      (void)ctx;
#else
      [static_cast<LAContext*>(raw_) release];
#endif
      raw_ = nullptr;
    }
  }

 private:
  void* raw_ = nullptr;
};

LAContext* CreateContext() {
#if __has_feature(objc_arc)
  return [[LAContext alloc] init];
#else
  return [[[LAContext alloc] init] autorelease];
#endif
}

NSString* ToNSString(const std::string& value) {
  NSString* result = [NSString stringWithUTF8String:value.c_str()];
  return result ? result : @"";
}

std::string FromNSString(NSString* value) {
  if (!value) {
    return {};
  }
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

BiometricType MapBiometryType(LABiometryType type) {
  if (type == LABiometryTypeTouchID) {
    return BiometricType::Fingerprint;
  }
  if (type == LABiometryTypeFaceID) {
    return BiometricType::Face;
  }
  // LABiometryTypeOpticID has enum value 4 on iOS 17+ / visionOS 1+ / macOS 14+.
#if (defined(__IPHONE_17_0) && __IPHONE_OS_VERSION_MAX_ALLOWED >= __IPHONE_17_0) || \
    (defined(__MAC_14_0) && __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_14_0)
  if (@available(iOS 17.0, macOS 14.0, *)) {
    if (type == LABiometryTypeOpticID) {
      return BiometricType::Optic;
    }
  }
#endif
  return BiometricType::None;
}

BiometricAvailability MapAvailabilityError(NSError* error, LAContext* context) {
  if (!error) {
    return BiometricAvailability::Unknown;
  }
  switch (error.code) {
    case LAErrorBiometryNotEnrolled:
      return BiometricAvailability::NotEnrolled;
    case LAErrorPasscodeNotSet:
      return BiometricAvailability::PasscodeNotSet;
    case LAErrorBiometryLockout:
      return BiometricAvailability::HardwareUnavailable;
    case LAErrorBiometryNotAvailable:
      if (context && context.biometryType == LABiometryTypeNone) {
        return BiometricAvailability::NoHardware;
      }
      return BiometricAvailability::HardwareUnavailable;
    default:
      return BiometricAvailability::Unknown;
  }
}

BiometricAuthStatus MapAuthError(NSError* error) {
  if (!error) {
    return BiometricAuthStatus::Failed;
  }
  switch (error.code) {
    case LAErrorUserCancel:
    case LAErrorAppCancel:
      return BiometricAuthStatus::UserCanceled;
    case LAErrorSystemCancel:
      return BiometricAuthStatus::SystemCanceled;
    case LAErrorUserFallback:
      return BiometricAuthStatus::FallbackRequested;
    case LAErrorBiometryNotAvailable:
      return BiometricAuthStatus::NotAvailable;
    case LAErrorBiometryNotEnrolled:
      return BiometricAuthStatus::NotEnrolled;
    case LAErrorPasscodeNotSet:
      return BiometricAuthStatus::PasscodeNotSet;
    case LAErrorBiometryLockout:
      return BiometricAuthStatus::Lockout;
    case LAErrorInvalidContext:
      return BiometricAuthStatus::UserCanceled;
    case LAErrorAuthenticationFailed:
    default:
      return BiometricAuthStatus::Failed;
  }
}

}  // namespace

class BiometricAuth::Impl {
 public:
  std::shared_ptr<detail::BiometricAuthRequestTable> requests =
      std::make_shared<detail::BiometricAuthRequestTable>();
};

BiometricAuth::BiometricAuth() : pimpl_(std::make_unique<Impl>()) {}

BiometricAuth::~BiometricAuth() {
  if (pimpl_ && pimpl_->requests) {
    pimpl_->requests->CancelAll();
  }
}

BiometricAuth& BiometricAuth::GetInstance() {
  static BiometricAuth instance;
  return instance;
}

bool BiometricAuth::IsSupported() {
  return true;
}

BiometricAvailability BiometricAuth::GetAvailability() const {
  @autoreleasepool {
    LAContext* context = CreateContext();
    if (!context) {
      return BiometricAvailability::Unknown;
    }
    NSError* error = nil;
    if ([context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&error]) {
      return BiometricAvailability::Available;
    }
    return MapAvailabilityError(error, context);
  }
}

bool BiometricAuth::IsDeviceCredentialAvailable() const {
  @autoreleasepool {
    LAContext* context = CreateContext();
    if (!context) {
      return false;
    }
    NSError* error = nil;
    return [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:&error] ? true : false;
  }
}

std::vector<BiometricType> BiometricAuth::GetAvailableTypes() const {
  @autoreleasepool {
    LAContext* context = CreateContext();
    if (!context) {
      return {};
    }
    NSError* error = nil;
    const BOOL can_evaluate =
        [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&error];
    if (!can_evaluate && error && error.code == LAErrorBiometryNotAvailable) {
      return {};
    }
    const BiometricType mapped = MapBiometryType(context.biometryType);
    if (mapped == BiometricType::None) {
      return {};
    }
    return {mapped};
  }
}

BiometricAuthRequestId BiometricAuth::Authenticate(
    const std::string& reason,
    const BiometricAuthOptions& options,
    std::function<void(const BiometricAuthResult&)> callback) {
  @autoreleasepool {
    LAContext* context = CreateContext();
    if (!context) {
      BiometricAuthResult result;
      result.status = BiometricAuthStatus::NotAvailable;
      result.is_authenticated = false;
      result.error_message = "Failed to allocate LAContext.";
      detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
      return 0;
    }

#if TARGET_OS_IOS
    // Compliance guard: iOS terminates the process with a TCC privacy crash if
    // Face ID is evaluated without NSFaceIDUsageDescription in Info.plist.
    NSError* biometry_probe_error = nil;
    [context canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
                         error:&biometry_probe_error];
    if (context.biometryType == LABiometryTypeFaceID) {
      id usage_desc = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSFaceIDUsageDescription"];
      if (![usage_desc isKindOfClass:[NSString class]] || [(NSString*)usage_desc length] == 0) {
        NATIVEAPI_LOG_ERROR(
            "BiometricAuth",
            "Missing NSFaceIDUsageDescription in Info.plist; refusing Face ID evaluation on iOS.");
        BiometricAuthResult result;
        result.status = BiometricAuthStatus::NotAvailable;
        result.is_authenticated = false;
        result.error_message = "Missing NSFaceIDUsageDescription in Info.plist.";
        detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
        return 0;
      }
    }
#endif

    const LAPolicy policy = options.allow_device_credential
                                ? LAPolicyDeviceOwnerAuthentication
                                : LAPolicyDeviceOwnerAuthenticationWithBiometrics;

    if (!options.allow_device_credential) {
      if (options.fallback_button_title.has_value()) {
        context.localizedFallbackTitle = ToNSString(*options.fallback_button_title);
      } else {
        // Hide the default "Enter Password" fallback button when device
        // credential fallback is explicitly disabled and no custom fallback
        // label was provided.
        context.localizedFallbackTitle = @"";
      }
    }

    NSError* can_error = nil;
    if (![context canEvaluatePolicy:policy error:&can_error]) {
      BiometricAuthResult result;
      result.status = MapAuthError(can_error);
      result.is_authenticated = false;
      result.error_message = can_error ? FromNSString(can_error.localizedDescription)
                                       : "Biometric authentication policy cannot be evaluated.";
      detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
      return 0;
    }

    std::string effective_reason = reason;
    if (effective_reason.empty() && options.title.has_value() && !options.title->empty()) {
      effective_reason = *options.title;
    }
    if (effective_reason.empty()) {
      effective_reason = "Authenticate";
    }
    NSString* ns_reason = ToNSString(effective_reason);

    auto retained_context = std::make_shared<RetainedLAContext>(context);
    auto requests = pimpl_->requests;

    const BiometricAuthRequestId request_id = requests->Register(
        std::move(callback), [retained_context]() {
          @autoreleasepool {
            if (LAContext* ctx = retained_context->Get()) {
              [ctx invalidate];
            }
            retained_context->Reset();
          }
        });

    [context evaluatePolicy:policy
            localizedReason:ns_reason
                      reply:^(BOOL success, NSError* error) {
                        @autoreleasepool {
                          BiometricAuthResult result;
                          if (success) {
                            result.status = BiometricAuthStatus::Authenticated;
                            result.is_authenticated = true;
                          } else {
                            result.status = MapAuthError(error);
                            result.is_authenticated = false;
                            result.error_message =
                                error ? FromNSString(error.localizedDescription)
                                      : "Authentication failed.";
                          }
                          requests->Complete(request_id, std::move(result));
                        }
                      }];

    return request_id;
  }
}

bool BiometricAuth::CancelAuthentication(BiometricAuthRequestId request_id) {
  return pimpl_->requests->Cancel(request_id);
}

bool BiometricAuth::IsAuthenticationPending(BiometricAuthRequestId request_id) const {
  return pimpl_->requests->IsPending(request_id);
}

}  // namespace nativeapi
