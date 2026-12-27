#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include "../../biometric_auth.h"
#include "../../biometric_auth_request_table.h"
#include "../../foundation/log.h"
#include <windows.h>
#include <roapi.h>
#include <UserConsentVerifierInterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Security.Credentials.UI.h>
#include "winrt_wait_windows.h"
// clang-format on

#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

namespace CredentialsUI = winrt::Windows::Security::Credentials::UI;
using VerificationOp =
    winrt::Windows::Foundation::IAsyncOperation<CredentialsUI::UserConsentVerificationResult>;

class ScopedRoInit {
 public:
  ScopedRoInit() {
    static std::once_flag mta_once;
    std::call_once(mta_once, [] {
      CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
      (void)CoIncrementMTAUsage(&mta_cookie);
    });
    const HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    initialized_ = (hr == S_OK || hr == S_FALSE);
  }
  ~ScopedRoInit() {
    if (initialized_) {
      RoUninitialize();
    }
  }
  ScopedRoInit(const ScopedRoInit&) = delete;
  ScopedRoInit& operator=(const ScopedRoInit&) = delete;

 private:
  bool initialized_ = false;
};

HWND FindProcessWindow() {
  const DWORD self_pid = GetCurrentProcessId();
  auto belongs_to_self = [self_pid](HWND hwnd) -> bool {
    if (!hwnd || !IsWindow(hwnd)) {
      return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid == self_pid;
  };

  if (HWND active = GetActiveWindow(); belongs_to_self(active)) {
    HWND root = GetAncestor(active, GA_ROOT);
    return root ? root : active;
  }
  if (HWND fg = GetForegroundWindow(); belongs_to_self(fg)) {
    HWND root = GetAncestor(fg, GA_ROOT);
    return root ? root : fg;
  }

  struct Search {
    DWORD pid;
    HWND found = nullptr;
  } search{self_pid, nullptr};

  EnumWindows(
      [](HWND hwnd, LPARAM lparam) -> BOOL {
        auto* s = reinterpret_cast<Search*>(lparam);
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == s->pid && IsWindowVisible(hwnd)) {
          s->found = hwnd;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search));
  return search.found;
}

BiometricAvailability MapAvailability(CredentialsUI::UserConsentVerifierAvailability value) {
  switch (value) {
    case CredentialsUI::UserConsentVerifierAvailability::Available:
      return BiometricAvailability::Available;
    case CredentialsUI::UserConsentVerifierAvailability::DeviceNotPresent:
      return BiometricAvailability::NoHardware;
    case CredentialsUI::UserConsentVerifierAvailability::NotConfiguredForUser:
      return BiometricAvailability::NotEnrolled;
    case CredentialsUI::UserConsentVerifierAvailability::DisabledByPolicy:
    case CredentialsUI::UserConsentVerifierAvailability::DeviceBusy:
      return BiometricAvailability::HardwareUnavailable;
    default:
      return BiometricAvailability::Unknown;
  }
}

BiometricAuthStatus MapVerificationResult(CredentialsUI::UserConsentVerificationResult value) {
  switch (value) {
    case CredentialsUI::UserConsentVerificationResult::Verified:
      return BiometricAuthStatus::Authenticated;
    case CredentialsUI::UserConsentVerificationResult::Canceled:
      return BiometricAuthStatus::UserCanceled;
    case CredentialsUI::UserConsentVerificationResult::DeviceNotPresent:
    case CredentialsUI::UserConsentVerificationResult::DisabledByPolicy:
    case CredentialsUI::UserConsentVerificationResult::DeviceBusy:
      return BiometricAuthStatus::NotAvailable;
    case CredentialsUI::UserConsentVerificationResult::NotConfiguredForUser:
      return BiometricAuthStatus::NotEnrolled;
    case CredentialsUI::UserConsentVerificationResult::RetriesExhausted:
      return BiometricAuthStatus::Lockout;
    default:
      return BiometricAuthStatus::Failed;
  }
}

std::string DescribeVerificationResult(CredentialsUI::UserConsentVerificationResult value) {
  switch (value) {
    case CredentialsUI::UserConsentVerificationResult::Verified:
      return {};
    case CredentialsUI::UserConsentVerificationResult::Canceled:
      return "User canceled Windows Hello verification.";
    case CredentialsUI::UserConsentVerificationResult::DeviceNotPresent:
      return "Windows Hello biometric device is not present.";
    case CredentialsUI::UserConsentVerificationResult::NotConfiguredForUser:
      return "Windows Hello is not configured for the current user.";
    case CredentialsUI::UserConsentVerificationResult::DisabledByPolicy:
      return "Windows Hello is disabled by group policy.";
    case CredentialsUI::UserConsentVerificationResult::DeviceBusy:
      return "Windows Hello biometric device is busy.";
    case CredentialsUI::UserConsentVerificationResult::RetriesExhausted:
      return "Too many failed Windows Hello verification attempts.";
    default:
      return "Windows Hello verification failed.";
  }
}

// Dynamically probes winbio.dll for installed biometric unit modalities without
// adding a hard link dependency on winbio.lib.
void AppendWinBioModalities(std::vector<BiometricType>& out) {
  HMODULE winbio = LoadLibraryW(L"winbio.dll");
  if (!winbio) {
    return;
  }
  using EnumUnitsFn = HRESULT(WINAPI*)(uint32_t, void**, size_t*);
  using FreeFn = HRESULT(WINAPI*)(void*);
  auto enum_units = reinterpret_cast<EnumUnitsFn>(GetProcAddress(winbio, "WinBioEnumBiometricUnits"));
  auto bio_free = reinterpret_cast<FreeFn>(GetProcAddress(winbio, "WinBioFree"));

  if (enum_units && bio_free) {
    struct ModalityProbe {
      uint32_t factor;
      BiometricType type;
    };
    // WINBIO_TYPE_FINGERPRINT (0x08), WINBIO_TYPE_FACIAL_FEATURES (0x02), WINBIO_TYPE_IRIS (0x10).
    constexpr ModalityProbe kProbes[] = {
        {0x00000008u, BiometricType::Fingerprint},
        {0x00000002u, BiometricType::Face},
        {0x00000010u, BiometricType::Iris},
    };
    for (const auto& probe : kProbes) {
      void* schema_array = nullptr;
      size_t count = 0;
      if (SUCCEEDED(enum_units(probe.factor, &schema_array, &count))) {
        if (count > 0) {
          out.push_back(probe.type);
        }
        if (schema_array) {
          bio_free(schema_array);
        }
      }
    }
  }
  FreeLibrary(winbio);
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
  try {
    ScopedRoInit ro;
    auto op = CredentialsUI::UserConsentVerifier::CheckAvailabilityAsync();
    WaitForWinRT(op);
    return MapAvailability(op.GetResults());
  } catch (const winrt::hresult_error& e) {
    NATIVEAPI_LOG_WARN("BiometricAuth",
                       "CheckAvailabilityAsync failed: " << winrt::to_string(e.message()));
    return BiometricAvailability::Unknown;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_WARN("BiometricAuth", "CheckAvailabilityAsync failed: " << e.what());
    return BiometricAvailability::Unknown;
  } catch (...) {
    return BiometricAvailability::Unknown;
  }
}

bool BiometricAuth::IsDeviceCredentialAvailable() const {
  return GetAvailability() == BiometricAvailability::Available;
}

std::vector<BiometricType> BiometricAuth::GetAvailableTypes() const {
  std::vector<BiometricType> types;
  if (GetAvailability() == BiometricAvailability::NoHardware) {
    return types;
  }
  AppendWinBioModalities(types);
  return types;
}

BiometricAuthRequestId BiometricAuth::Authenticate(
    const std::string& reason,
    const BiometricAuthOptions& options,
    std::function<void(const BiometricAuthResult&)> callback) {
  try {
    ScopedRoInit ro;

    std::string prompt_text = reason;
    if (prompt_text.empty() && options.title.has_value() && !options.title->empty()) {
      prompt_text = *options.title;
    }
    if (prompt_text.empty()) {
      prompt_text = "Authenticate";
    }
    winrt::hstring message = winrt::to_hstring(prompt_text);

    VerificationOp op{nullptr};
    HWND hwnd = FindProcessWindow();
    if (hwnd) {
      auto interop = winrt::get_activation_factory<CredentialsUI::UserConsentVerifier,
                                                   IUserConsentVerifierInterop>();
      winrt::check_hresult(interop->RequestVerificationForWindowAsync(
          hwnd, static_cast<HSTRING>(winrt::get_abi(message)), winrt::guid_of<VerificationOp>(),
          winrt::put_abi(op)));
    } else {
      op = CredentialsUI::UserConsentVerifier::RequestVerificationAsync(message);
    }

    if (!op) {
      BiometricAuthResult result;
      result.status = BiometricAuthStatus::NotAvailable;
      result.is_authenticated = false;
      result.error_message = "Windows Hello verification operation could not be created.";
      detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
      return 0;
    }

    auto requests = pimpl_->requests;
    auto op_holder = std::make_shared<VerificationOp>(op);
    const BiometricAuthRequestId request_id =
        requests->Register(std::move(callback), [op_holder]() {
          try {
            if (*op_holder) {
              op_holder->Cancel();
            }
          } catch (...) {
          }
        });

    op.Completed([requests, request_id](VerificationOp const& completed,
                                        winrt::Windows::Foundation::AsyncStatus async_status) {
      BiometricAuthResult result;
      if (async_status == winrt::Windows::Foundation::AsyncStatus::Completed) {
        try {
          const auto value = completed.GetResults();
          result.status = MapVerificationResult(value);
          result.is_authenticated = (result.status == BiometricAuthStatus::Authenticated);
          result.error_message = DescribeVerificationResult(value);
        } catch (const winrt::hresult_error& e) {
          result.status = BiometricAuthStatus::Failed;
          result.is_authenticated = false;
          result.error_message = winrt::to_string(e.message());
        } catch (...) {
          result.status = BiometricAuthStatus::Failed;
          result.is_authenticated = false;
          result.error_message = "Failed to read Windows Hello verification result.";
        }
      } else if (async_status == winrt::Windows::Foundation::AsyncStatus::Canceled) {
        result.status = BiometricAuthStatus::UserCanceled;
        result.is_authenticated = false;
        result.error_message = "Authentication canceled.";
      } else {
        result.status = BiometricAuthStatus::Failed;
        result.is_authenticated = false;
        result.error_message = "Windows Hello verification failed.";
      }
      requests->Complete(request_id, std::move(result));
    });

    return request_id;
  } catch (const winrt::hresult_error& e) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::NotAvailable;
    result.is_authenticated = false;
    result.error_message = winrt::to_string(e.message());
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  } catch (const std::exception& e) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::Failed;
    result.is_authenticated = false;
    result.error_message = e.what();
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  } catch (...) {
    BiometricAuthResult result;
    result.status = BiometricAuthStatus::Failed;
    result.is_authenticated = false;
    result.error_message = "Unexpected error starting Windows Hello verification.";
    detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
    return 0;
  }
}

bool BiometricAuth::CancelAuthentication(BiometricAuthRequestId request_id) {
  return pimpl_->requests->Cancel(request_id);
}

bool BiometricAuth::IsAuthenticationPending(BiometricAuthRequestId request_id) const {
  return pimpl_->requests->IsPending(request_id);
}

}  // namespace nativeapi
