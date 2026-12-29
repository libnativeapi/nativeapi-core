#include "../../biometric_auth.h"
#include "../../biometric_auth_request_table.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <napi/native_api.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

// @ohos.userIAM.userAuth constants.
constexpr int32_t kUserAuthTypePin = 1;
constexpr int32_t kUserAuthTypeFace = 2;
constexpr int32_t kUserAuthTypeFingerprint = 4;

constexpr int32_t kAuthTrustLevel3 = 30000;

constexpr int32_t kResultSuccess = 12500000;
constexpr int32_t kResultFail = 12500001;
constexpr int32_t kResultGeneralError = 12500002;
constexpr int32_t kResultCanceled = 12500003;
constexpr int32_t kResultTimeout = 12500004;
constexpr int32_t kResultTypeNotSupport = 12500005;
constexpr int32_t kResultTrustLevelNotSupport = 12500006;
constexpr int32_t kResultBusy = 12500007;
constexpr int32_t kResultLocked = 12500009;
constexpr int32_t kResultNotEnrolled = 12500010;
constexpr int32_t kResultCanceledFromWidget = 12500011;
constexpr int32_t kErrPermissionDenied = 201;
constexpr int32_t kErrCapabilityNotSupported = 801;

struct AvailabilityProbe {
  bool available = false;
  int32_t error_code = 0;
  std::string error_message;
};

AvailabilityProbe QueryStatusInEnv(napi_env env, int32_t auth_type) {
  AvailabilityProbe probe;
  napi_value module = nullptr;
  napi_value method = nullptr;
  if (!ohos::js::Module(env, "@ohos.userIAM.userAuth", module) ||
      !ohos::js::Property(env, module, "getAvailableStatus", method)) {
    probe.error_code = kErrCapabilityNotSupported;
    probe.error_message = "@ohos.userIAM.userAuth is unavailable.";
    return probe;
  }

  napi_value arg_type = nullptr;
  napi_value arg_atl = nullptr;
  if (napi_create_int32(env, auth_type, &arg_type) != napi_ok ||
      napi_create_int32(env, kAuthTrustLevel3, &arg_atl) != napi_ok) {
    ohos::js::ClearException(env);
    probe.error_code = kResultGeneralError;
    return probe;
  }

  napi_value args[2] = {arg_type, arg_atl};
  napi_value ignored = nullptr;
  if (napi_call_function(env, module, method, 2, args, &ignored) == napi_ok) {
    probe.available = true;
    return probe;
  }

  bool pending = false;
  napi_value exception = nullptr;
  if (napi_is_exception_pending(env, &pending) == napi_ok && pending &&
      napi_get_and_clear_last_exception(env, &exception) == napi_ok && exception) {
    ohos::js::ErrorCode(env, exception, probe.error_code);
    probe.error_message = ohos::js::ErrorMessage(env, exception);
  } else {
    ohos::js::ClearException(env);
    probe.error_code = kResultGeneralError;
  }
  return probe;
}

BiometricAvailability MapProbeError(int32_t code) {
  switch (code) {
    case kResultNotEnrolled:
      return BiometricAvailability::NotEnrolled;
    case kResultLocked:
    case kResultBusy:
    case kErrPermissionDenied:
      return BiometricAvailability::HardwareUnavailable;
    case kResultTypeNotSupport:
    case kResultTrustLevelNotSupport:
    case kErrCapabilityNotSupported:
      return BiometricAvailability::NoHardware;
    default:
      return BiometricAvailability::Unknown;
  }
}

BiometricAuthStatus MapAuthResultCode(int32_t code) {
  switch (code) {
    case kResultSuccess:
      return BiometricAuthStatus::Authenticated;
    case kResultCanceled:
      return BiometricAuthStatus::UserCanceled;
    case kResultCanceledFromWidget:
      return BiometricAuthStatus::FallbackRequested;
    case kResultTimeout:
      return BiometricAuthStatus::SystemCanceled;
    case kResultLocked:
      return BiometricAuthStatus::Lockout;
    case kResultNotEnrolled:
      return BiometricAuthStatus::NotEnrolled;
    case kResultTypeNotSupport:
    case kResultTrustLevelNotSupport:
    case kErrPermissionDenied:
    case kErrCapabilityNotSupported:
      return BiometricAuthStatus::NotAvailable;
    case kResultFail:
    case kResultGeneralError:
    default:
      return BiometricAuthStatus::Failed;
  }
}

napi_value CreateRandomChallenge(napi_env env) {
  constexpr size_t kChallengeBytes = 16;
  void* raw_data = nullptr;
  napi_value array_buffer = nullptr;
  if (napi_create_arraybuffer(env, kChallengeBytes, &raw_data, &array_buffer) != napi_ok ||
      !raw_data || !array_buffer) {
    ohos::js::ClearException(env);
    return nullptr;
  }

  std::random_device rd;
  uint8_t* bytes = static_cast<uint8_t*>(raw_data);
  for (size_t i = 0; i < kChallengeBytes; ++i) {
    bytes[i] = static_cast<uint8_t>(rd() & 0xFFu);
  }

  napi_value typed_array = nullptr;
  if (napi_create_typedarray(env, napi_uint8_array, kChallengeBytes, array_buffer, 0,
                             &typed_array) != napi_ok) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  return typed_array;
}

struct OhosAuthSession : std::enable_shared_from_this<OhosAuthSession> {
  std::shared_ptr<detail::BiometricAuthRequestTable> requests;
  BiometricAuthRequestId request_id = 0;
  uint64_t env_generation = 0;

  std::mutex mutex;
  napi_env env = nullptr;
  napi_ref instance_ref = nullptr;
  uint64_t cleanup_token = 0;
  bool disposed = false;

  void DisposeOnUiThread(napi_env current_env, bool invoke_cancel) {
    napi_ref ref_to_delete = nullptr;
    uint64_t token_to_remove = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (disposed) {
        return;
      }
      disposed = true;
      ref_to_delete = instance_ref;
      instance_ref = nullptr;
      token_to_remove = cleanup_token;
      cleanup_token = 0;
      env = nullptr;
    }

    if (token_to_remove != 0) {
      ohos::RemoveEnvironmentCleanup(token_to_remove);
    }

    if (current_env && ref_to_delete) {
      napi_value instance = nullptr;
      if (napi_get_reference_value(current_env, ref_to_delete, &instance) == napi_ok && instance) {
        if (invoke_cancel) {
          napi_value ignored = nullptr;
          ohos::js::Call(current_env, instance, "cancel", {}, ignored);
        }
        napi_value event_name = ohos::js::CreateString(current_env, "result");
        if (event_name) {
          napi_value ignored = nullptr;
          ohos::js::Call(current_env, instance, "off", {event_name}, ignored);
        }
      }
      napi_delete_reference(current_env, ref_to_delete);
      ohos::js::ClearException(current_env);
    }
  }

  void OnEnvironmentCleanup() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (disposed) {
        return;
      }
      disposed = true;
      // N-API environment is tearing down; do not dereference napi_ref.
      instance_ref = nullptr;
      cleanup_token = 0;
      env = nullptr;
    }
    requests->Complete(
        request_id,
        BiometricAuthResult{BiometricAuthStatus::SystemCanceled, false,
                            "OpenHarmony UI environment was destroyed."});
  }

  static napi_value OnResult(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value arg = nullptr;
    void* data = nullptr;
    napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);

    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    if (!data) {
      return undefined;
    }

    auto session = *static_cast<std::shared_ptr<OhosAuthSession>*>(data);
    int32_t result_code = kResultGeneralError;
    if (argc >= 1 && arg) {
      ohos::js::Int32Property(env, arg, "result", result_code);
    }

    session->DisposeOnUiThread(env, /*invoke_cancel=*/false);

    BiometricAuthResult result;
    result.status = MapAuthResultCode(result_code);
    result.is_authenticated = (result.status == BiometricAuthStatus::Authenticated);
    if (!result.is_authenticated) {
      result.error_message = "OpenHarmony userAuth result code: " + std::to_string(result_code);
    }
    session->requests->Complete(session->request_id, std::move(result));
    return undefined;
  }
};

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
  if (!ohos::IsInitialized()) {
    return false;
  }
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value module = nullptr;
    napi_value fn = nullptr;
    napi_valuetype type = napi_undefined;
    supported = ohos::js::Module(env, "@ohos.userIAM.userAuth", module) &&
                ohos::js::Property(env, module, "getUserAuthInstance", fn) &&
                napi_typeof(env, fn, &type) == napi_ok && type == napi_function;
  });
  return supported;
}

BiometricAvailability BiometricAuth::GetAvailability() const {
  if (!ohos::IsInitialized()) {
    return BiometricAvailability::Unknown;
  }
  BiometricAvailability availability = BiometricAvailability::Unknown;
  ohos::WithEnvironment([&](napi_env env) {
    const AvailabilityProbe face = QueryStatusInEnv(env, kUserAuthTypeFace);
    const AvailabilityProbe fp = QueryStatusInEnv(env, kUserAuthTypeFingerprint);
    if (face.available || fp.available) {
      availability = BiometricAvailability::Available;
      return;
    }
    // Prefer the most informative error (NotEnrolled / HardwareUnavailable over NoHardware).
    const BiometricAvailability face_avail = MapProbeError(face.error_code);
    const BiometricAvailability fp_avail = MapProbeError(fp.error_code);
    if (face_avail == BiometricAvailability::NotEnrolled ||
        fp_avail == BiometricAvailability::NotEnrolled) {
      availability = BiometricAvailability::NotEnrolled;
    } else if (face_avail == BiometricAvailability::HardwareUnavailable ||
               fp_avail == BiometricAvailability::HardwareUnavailable) {
      availability = BiometricAvailability::HardwareUnavailable;
    } else if (face_avail == BiometricAvailability::NoHardware &&
               fp_avail == BiometricAvailability::NoHardware) {
      availability = BiometricAvailability::NoHardware;
    } else {
      availability = (face_avail != BiometricAvailability::Unknown) ? face_avail : fp_avail;
    }
  });
  return availability;
}

bool BiometricAuth::IsDeviceCredentialAvailable() const {
  if (!ohos::IsInitialized()) {
    return false;
  }
  bool available = false;
  ohos::WithEnvironment([&](napi_env env) {
    available = QueryStatusInEnv(env, kUserAuthTypePin).available;
  });
  return available;
}

std::vector<BiometricType> BiometricAuth::GetAvailableTypes() const {
  std::vector<BiometricType> types;
  if (!ohos::IsInitialized()) {
    return types;
  }
  ohos::WithEnvironment([&](napi_env env) {
    if (QueryStatusInEnv(env, kUserAuthTypeFace).available) {
      types.push_back(BiometricType::Face);
    }
    if (QueryStatusInEnv(env, kUserAuthTypeFingerprint).available) {
      types.push_back(BiometricType::Fingerprint);
    }
  });
  return types;
}

BiometricAuthRequestId BiometricAuth::Authenticate(
    const std::string& reason,
    const BiometricAuthOptions& options,
    std::function<void(const BiometricAuthResult&)> callback) {
  if (!ohos::IsInitialized()) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::NotAvailable;
    result.is_authenticated = false;
    result.error_message = "OpenHarmony runtime is not initialized.";
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  }

  auto requests = pimpl_->requests;
  const BiometricAuthRequestId request_id = requests->Register(std::move(callback));

  auto start_on_ui = [requests, request_id, reason, options]() {
    if (!requests->IsPending(request_id)) {
      return;
    }
    const bool ran = ohos::WithEnvironment([&](napi_env env) {
      napi_value module = nullptr;
      napi_value get_instance = nullptr;
      if (!ohos::js::Module(env, "@ohos.userIAM.userAuth", module) ||
          !ohos::js::Property(env, module, "getUserAuthInstance", get_instance)) {
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                                "@ohos.userIAM.userAuth module is unavailable."});
        return;
      }

      // Build authType array from available modalities; fall back to requested
      // modalities so the OS returns a precise error code if none are ready.
      std::vector<int32_t> auth_types;
      if (QueryStatusInEnv(env, kUserAuthTypeFace).available) {
        auth_types.push_back(kUserAuthTypeFace);
      }
      if (QueryStatusInEnv(env, kUserAuthTypeFingerprint).available) {
        auth_types.push_back(kUserAuthTypeFingerprint);
      }
      if (options.allow_device_credential && QueryStatusInEnv(env, kUserAuthTypePin).available) {
        auth_types.push_back(kUserAuthTypePin);
      }
      if (auth_types.empty()) {
        auth_types.push_back(kUserAuthTypeFace);
        auth_types.push_back(kUserAuthTypeFingerprint);
        if (options.allow_device_credential) {
          auth_types.push_back(kUserAuthTypePin);
        }
      }

      napi_value auth_param = nullptr;
      napi_value widget_param = nullptr;
      napi_value types_array = nullptr;
      napi_value atl_value = nullptr;
      napi_value challenge = CreateRandomChallenge(env);
      if (napi_create_object(env, &auth_param) != napi_ok ||
          napi_create_object(env, &widget_param) != napi_ok ||
          napi_create_array_with_length(env, auth_types.size(), &types_array) != napi_ok ||
          napi_create_int32(env, kAuthTrustLevel3, &atl_value) != napi_ok || !challenge) {
        ohos::js::ClearException(env);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to build OpenHarmony AuthParam."});
        return;
      }

      for (size_t i = 0; i < auth_types.size(); ++i) {
        napi_value elem = nullptr;
        napi_create_int32(env, auth_types[i], &elem);
        napi_set_element(env, types_array, static_cast<uint32_t>(i), elem);
      }

      napi_set_named_property(env, auth_param, "challenge", challenge);
      napi_set_named_property(env, auth_param, "authType", types_array);
      napi_set_named_property(env, auth_param, "authTrustLevel", atl_value);

      std::string prompt_title = options.title.has_value() && !options.title->empty()
                                     ? *options.title
                                     : (!reason.empty() ? reason : "Authenticate");
      napi_value title_val = ohos::js::CreateString(env, prompt_title);
      if (!title_val || napi_set_named_property(env, widget_param, "title", title_val) != napi_ok) {
        ohos::js::ClearException(env);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to build OpenHarmony WidgetParam."});
        return;
      }
      if (!options.allow_device_credential && options.fallback_button_title.has_value() &&
          !options.fallback_button_title->empty()) {
        napi_value nav_text = ohos::js::CreateString(env, *options.fallback_button_title);
        if (nav_text) {
          napi_set_named_property(env, widget_param, "navigationButtonText", nav_text);
        }
      }

      napi_value ctor_args[2] = {auth_param, widget_param};
      napi_value instance = nullptr;
      if (napi_call_function(env, module, get_instance, 2, ctor_args, &instance) != napi_ok ||
          !instance) {
        int32_t err_code = kResultGeneralError;
        std::string err_msg = "getUserAuthInstance failed.";
        bool pending = false;
        napi_value exception = nullptr;
        if (napi_is_exception_pending(env, &pending) == napi_ok && pending &&
            napi_get_and_clear_last_exception(env, &exception) == napi_ok && exception) {
          ohos::js::ErrorCode(env, exception, err_code);
          const std::string detail = ohos::js::ErrorMessage(env, exception);
          if (!detail.empty()) {
            err_msg = detail;
          }
        } else {
          ohos::js::ClearException(env);
        }
        requests->Complete(
            request_id, BiometricAuthResult{MapAuthResultCode(err_code), false, err_msg});
        return;
      }

      auto session = std::make_shared<OhosAuthSession>();
      session->requests = requests;
      session->request_id = request_id;
      session->env_generation = ohos::EnvironmentGeneration();
      session->env = env;

      if (napi_create_reference(env, instance, 1, &session->instance_ref) != napi_ok ||
          !session->instance_ref) {
        ohos::js::ClearException(env);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to retain OpenHarmony UserAuthInstance."});
        return;
      }

      session->cleanup_token = ohos::AddEnvironmentCleanup(
          session->env_generation, [session]() { session->OnEnvironmentCleanup(); });

      // Subscribe via instance.on("result", { onResult: fn }).
      napi_value callback_obj = nullptr;
      napi_value on_result_fn = nullptr;
      auto* holder = new std::shared_ptr<OhosAuthSession>(session);
      if (napi_create_object(env, &callback_obj) != napi_ok ||
          napi_create_function(env, "onResult", NAPI_AUTO_LENGTH, OhosAuthSession::OnResult,
                               holder, &on_result_fn) != napi_ok) {
        delete holder;
        ohos::js::ClearException(env);
        session->DisposeOnUiThread(env, /*invoke_cancel=*/false);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to create OpenHarmony result callback."});
        return;
      }
      if (napi_add_finalizer(
              env, on_result_fn, holder,
              [](napi_env, void* data, void*) {
                delete static_cast<std::shared_ptr<OhosAuthSession>*>(data);
              },
              nullptr, nullptr) != napi_ok) {
        delete holder;
        ohos::js::ClearException(env);
        session->DisposeOnUiThread(env, /*invoke_cancel=*/false);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to attach finalizer for OpenHarmony callback."});
        return;
      }

      napi_set_named_property(env, callback_obj, "onResult", on_result_fn);
      napi_value event_name = ohos::js::CreateString(env, "result");
      napi_value ignored = nullptr;
      if (!event_name ||
          !ohos::js::Call(env, instance, "on", {event_name, callback_obj}, ignored)) {
        session->DisposeOnUiThread(env, /*invoke_cancel=*/false);
        requests->Complete(
            request_id,
            BiometricAuthResult{BiometricAuthStatus::Failed, false,
                                "Failed to subscribe to OpenHarmony userAuth result event."});
        return;
      }

      const bool attached = requests->SetCancelAction(request_id, [session]() {
        ohos::Post([session]() {
          ohos::WithEnvironment([&](napi_env cancel_env) {
            if (ohos::EnvironmentGeneration() == session->env_generation) {
              session->DisposeOnUiThread(cancel_env, /*invoke_cancel=*/true);
            }
          });
        });
      });
      if (!attached) {
        return;
      }

      napi_value start_fn = nullptr;
      if (!ohos::js::Property(env, instance, "start", start_fn) ||
          napi_call_function(env, instance, start_fn, 0, nullptr, &ignored) != napi_ok) {
        int32_t err_code = kResultGeneralError;
        std::string err_msg = "userAuthInstance.start() failed.";
        bool pending = false;
        napi_value exception = nullptr;
        if (napi_is_exception_pending(env, &pending) == napi_ok && pending &&
            napi_get_and_clear_last_exception(env, &exception) == napi_ok && exception) {
          ohos::js::ErrorCode(env, exception, err_code);
          const std::string detail = ohos::js::ErrorMessage(env, exception);
          if (!detail.empty()) {
            err_msg = detail;
          }
        } else {
          ohos::js::ClearException(env);
        }
        session->DisposeOnUiThread(env, /*invoke_cancel=*/false);
        requests->Complete(
            request_id, BiometricAuthResult{MapAuthResultCode(err_code), false, err_msg});
      }
    });

    if (!ran) {
      requests->Complete(
          request_id,
          BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                              "OpenHarmony UI environment is unavailable."});
    }
  };

  if (!ohos::Post(std::move(start_on_ui))) {
    requests->Complete(
        request_id,
        BiometricAuthResult{BiometricAuthStatus::NotAvailable, false,
                            "Failed to post biometric authentication to OpenHarmony UI thread."});
    return 0;
  }

  return request_id;
}

bool BiometricAuth::CancelAuthentication(BiometricAuthRequestId request_id) {
  return pimpl_->requests->Cancel(request_id);
}

bool BiometricAuth::IsAuthenticationPending(BiometricAuthRequestId request_id) const {
  return pimpl_->requests->IsPending(request_id);
}

}  // namespace nativeapi
