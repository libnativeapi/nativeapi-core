#include "url_opener.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <memory>
#include <string_view>
#include <utility>

#include "foundation/dispatcher.h"
#include "foundation/log.h"

namespace nativeapi {
namespace {

std::string Trim(const std::string& value) {
  constexpr char whitespace[] = " \t\n\r\f\v";
  const size_t start = value.find_first_not_of(whitespace);
  if (start == std::string::npos) {
    return {};
  }
  return value.substr(start, value.find_last_not_of(whitespace) - start + 1);
}

// RFC 3986 scheme characters are ASCII, independent of the process locale.
bool IsValidScheme(std::string_view scheme) {
  auto is_alpha = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
  if (scheme.empty() || !is_alpha(scheme.front())) {
    return false;
  }
  for (char c : scheme.substr(1)) {
    if (!is_alpha(c) && !(c >= '0' && c <= '9') && c != '+' && c != '-' && c != '.') {
      return false;
    }
  }
  return true;
}

UrlOpenResult ValidateUrl(const std::string& url) {
  if (url.empty()) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlEmpty;
    result.error_message = "URL is empty.";
    return result;
  }

  if (url.find('\0') != std::string::npos) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlUnsupportedScheme;
    result.error_message = "URL contains an embedded NUL byte.";
    return result;
  }

  const size_t scheme_separator = url.find(':');
  if (scheme_separator == std::string::npos || scheme_separator == 0) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlMissingScheme;
    result.error_message = "URL must include an explicit scheme.";
    return result;
  }

  if (!IsValidScheme(std::string_view(url).substr(0, scheme_separator))) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlUnsupportedScheme;
    result.error_message = "URL scheme is invalid.";
    return result;
  }

  UrlOpenResult ok;
  ok.success = true;
  ok.error_code = UrlOpenErrorCode::kNone;
  return ok;
}

void InvokeOpenCallbackSafely(const std::function<void(const UrlOpenResult&)>& callback,
                              const UrlOpenResult& result) {
  if (!callback) {
    return;
  }
  try {
    callback(result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw: " << e.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync callback threw an unknown exception");
  }
}

void DispatchOpenResultOnMainThread(std::function<void(const UrlOpenResult&)> callback,
                                    UrlOpenResult result) {
  if (!callback) {
    return;
  }
  auto shared_cb =
      std::make_shared<std::function<void(const UrlOpenResult&)>>(std::move(callback));
  auto shared_result = std::make_shared<UrlOpenResult>(std::move(result));
  if (!RunOnMainThread([shared_cb, shared_result] {
        InvokeOpenCallbackSafely(*shared_cb, *shared_result);
      })) {
    InvokeOpenCallbackSafely(*shared_cb, *shared_result);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// UrlOpener::Impl
// ---------------------------------------------------------------------------

bool UrlOpener::Impl::CanOpen(const std::string& url) const {
  (void)url;
  return IsSupported();
}

void UrlOpener::Impl::OpenAsync(const std::string& url,
                                std::function<void(const UrlOpenResult&)> callback) const {
  UrlOpenResult result;
  try {
    result = Open(url);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync threw: " << e.what());
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvocationFailed;
    result.error_message = "Unexpected URL dispatch failure.";
  } catch (...) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync threw an unknown exception");
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvocationFailed;
    result.error_message = "Unexpected URL dispatch failure.";
  }
  DispatchOpenResultOnMainThread(std::move(callback), std::move(result));
}

// ---------------------------------------------------------------------------
// UrlOpener
// ---------------------------------------------------------------------------

UrlOpener& UrlOpener::GetInstance() {
  static UrlOpener instance;
  return instance;
}

bool UrlOpener::CanOpen(const std::string& url) const {
  const std::string trimmed = Trim(url);
  if (!ValidateUrl(trimmed).success) {
    return false;
  }
  return pimpl_->CanOpen(trimmed);
}

UrlOpenResult UrlOpener::Open(const std::string& url) const {
  const std::string trimmed = Trim(url);
  UrlOpenResult result = ValidateUrl(trimmed);
  if (!result.success) {
    return result;
  }
  return pimpl_->Open(trimmed);
}

void UrlOpener::OpenAsync(const std::string& url,
                          std::function<void(const UrlOpenResult&)> callback) const {
  const std::string trimmed = Trim(url);
  UrlOpenResult result = ValidateUrl(trimmed);
  if (!result.success) {
    DispatchOpenResultOnMainThread(std::move(callback), std::move(result));
    return;
  }
  try {
    pimpl_->OpenAsync(trimmed, std::move(callback));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync failed: " << e.what());
    UrlOpenResult failure;
    failure.success = false;
    failure.error_code = UrlOpenErrorCode::kInvocationFailed;
    failure.error_message = "Unexpected URL dispatch failure.";
    DispatchOpenResultOnMainThread(std::move(callback), std::move(failure));
  } catch (...) {
    NATIVEAPI_LOG_ERROR("UrlOpener", "OpenAsync failed with unknown exception");
    UrlOpenResult failure;
    failure.success = false;
    failure.error_code = UrlOpenErrorCode::kInvocationFailed;
    failure.error_message = "Unexpected URL dispatch failure.";
    DispatchOpenResultOnMainThread(std::move(callback), std::move(failure));
  }
}

bool UrlOpener::IsSupported() const {
  return pimpl_->IsSupported();
}

}  // namespace nativeapi
