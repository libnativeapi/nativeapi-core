#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif

// clang-format off
#include "../../in_app_review.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../in_app_review_utils.h"
#include "string_utils_windows.h"

#include <windows.h>
#undef GetCurrentTime
#include <roapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#if __has_include(<winrt/Windows.Services.Store.h>)
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Services.Store.h>
#define NATIVEAPI_HAS_WINRT_STORE 1
#else
#define NATIVEAPI_HAS_WINRT_STORE 0
#endif
// clang-format on

#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace nativeapi {
namespace {

struct OwnerWindowSearch {
  DWORD pid = 0;
  HWND result = nullptr;
};

BOOL CALLBACK FindProcessWindowProc(HWND hwnd, LPARAM lparam) {
  auto* search = reinterpret_cast<OwnerWindowSearch*>(lparam);
  if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr) {
    return TRUE;
  }
  DWORD window_pid = 0;
  GetWindowThreadProcessId(hwnd, &window_pid);
  if (window_pid == search->pid) {
    search->result = hwnd;
    return FALSE;
  }
  return TRUE;
}

HWND FindOwnerWindow() {
  if (HWND active = GetActiveWindow()) {
    return active;
  }
  const DWORD current_pid = GetCurrentProcessId();
  if (HWND foreground = GetForegroundWindow()) {
    DWORD fg_pid = 0;
    GetWindowThreadProcessId(foreground, &fg_pid);
    if (fg_pid == current_pid) {
      return foreground;
    }
  }
  OwnerWindowSearch search{current_pid, nullptr};
  EnumWindows(FindProcessWindowProc, reinterpret_cast<LPARAM>(&search));
  if (search.result) {
    return search.result;
  }
  return GetConsoleWindow();
}

void RunOnUiThreadOrInline(std::function<void()> work) {
  if (IsMainThread()) {
    work();
    return;
  }
  auto shared_work = std::make_shared<std::function<void()>>(std::move(work));
  if (!RunOnMainThread([shared_work]() { (*shared_work)(); })) {
    (*shared_work)();
  }
}

#if NATIVEAPI_HAS_WINRT_STORE
struct ScopedWinRtApartment {
  HRESULT hr = E_FAIL;

  ScopedWinRtApartment() {
    static std::once_flag mta_once;
    std::call_once(mta_once, [] {
      CO_MTA_USAGE_COOKIE cookie = nullptr;
      (void)CoIncrementMTAUsage(&cookie);
    });
    hr = RoInitialize(RO_INIT_SINGLETHREADED);
  }

  ~ScopedWinRtApartment() {
    if (hr == S_OK || hr == S_FALSE) {
      RoUninitialize();
    }
  }

  ScopedWinRtApartment(const ScopedWinRtApartment&) = delete;
  ScopedWinRtApartment& operator=(const ScopedWinRtApartment&) = delete;
};
#endif

}  // namespace

class InAppReview::Impl {
 public:
  void RequestReview(std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
#if NATIVEAPI_HAS_WINRT_STORE
    RunOnUiThreadOrInline([once]() {
      try {
        ScopedWinRtApartment apartment;
        if (FAILED(apartment.hr) && apartment.hr != RPC_E_CHANGED_MODE) {
          winrt::check_hresult(apartment.hr);
        }

        namespace Store = winrt::Windows::Services::Store;
        auto store_context = Store::StoreContext::GetDefault();
        if (!store_context) {
          NATIVEAPI_LOG_WARN("InAppReview", "StoreContext::GetDefault() returned null");
          once->Resolve(false);
          return;
        }

        if (HWND owner = FindOwnerWindow()) {
          if (auto init_window = store_context.try_as<IInitializeWithWindow>()) {
            winrt::check_hresult(init_window->Initialize(owner));
          }
        }

        auto operation = store_context.RequestRateAndReviewAppAsync();
        operation.Completed(
            [once](const winrt::Windows::Foundation::IAsyncOperation<
                       Store::StoreRateAndReviewResult>& async_op,
                   winrt::Windows::Foundation::AsyncStatus status) {
              bool succeeded = false;
              if (status == winrt::Windows::Foundation::AsyncStatus::Completed) {
                try {
                  const auto result = async_op.GetResults();
                  const auto review_status = result.Status();
                  succeeded = (review_status == Store::StoreRateAndReviewStatus::Succeeded ||
                               review_status == Store::StoreRateAndReviewStatus::CanceledByUser);
                } catch (const winrt::hresult_error& e) {
                  NATIVEAPI_LOG_WARN("InAppReview",
                                     "RequestRateAndReviewAppAsync result error: "
                                         << winrt::to_string(e.message()));
                } catch (...) {
                  succeeded = false;
                }
              }
              RunOnUiThreadOrInline([once, succeeded]() { once->Resolve(succeeded); });
            });
      } catch (const winrt::hresult_error& e) {
        NATIVEAPI_LOG_WARN("InAppReview",
                           "RequestRateAndReviewAppAsync failed: "
                               << winrt::to_string(e.message()));
        once->Resolve(false);
      } catch (...) {
        NATIVEAPI_LOG_WARN("InAppReview", "RequestRateAndReviewAppAsync failed unexpectedly");
        once->Resolve(false);
      }
    });
#else
    NATIVEAPI_LOG_WARN("InAppReview",
                       "Windows.Services.Store WinRT headers unavailable in this SDK");
    once->Resolve(false);
#endif
  }

  void OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
    const std::string url = detail::in_app_review::BuildWindowsStoreListingUrl(app_id);
    if (url.empty()) {
      NATIVEAPI_LOG_WARN("InAppReview", "Invalid Microsoft Store ProductId");
      detail::in_app_review::InvokeCallback(std::move(callback), false);
      return;
    }

    const std::wstring wide_url = StringToWString(url);
    if (wide_url.empty()) {
      detail::in_app_review::InvokeCallback(std::move(callback), false);
      return;
    }

    HINSTANCE launch_result =
        ShellExecuteW(nullptr, L"open", wide_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    const bool opened = reinterpret_cast<intptr_t>(launch_result) > 32;
    if (!opened) {
      NATIVEAPI_LOG_WARN("InAppReview",
                         "ShellExecuteW failed for Microsoft Store URI, code="
                             << reinterpret_cast<intptr_t>(launch_result));
    }
    detail::in_app_review::InvokeCallback(std::move(callback), opened);
  }
};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  return true;
}

void InAppReview::RequestReview(std::function<void(bool)> callback) {
  pimpl_->RequestReview(std::move(callback));
}

void InAppReview::OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
  pimpl_->OpenStoreListing(app_id, std::move(callback));
}

}  // namespace nativeapi
