#include "url_opener.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <memory>
#include <utility>

#include "foundation/dispatcher.h"
#include "foundation/log.h"

namespace nativeapi {
namespace {

std::string Trim(const std::string& value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) {
    ++start;
  }

  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }

  return value.substr(start, end - start);
}

std::string ToLower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

UrlOpenResult ValidateUrl(const std::string& raw_url) {
  const std::string url = Trim(raw_url);
  if (url.empty()) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlEmpty;
    result.error_message = "URL is empty.";
    return result;
  }

  const size_t scheme_separator = url.find(':');
  if (scheme_separator == std::string::npos || scheme_separator == 0) {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kInvalidUrlMissingScheme;
    result.error_message = "URL must include an explicit scheme (http or https).";
    return result;
  }

  const std::string scheme = ToLower(url.substr(0, scheme_separator));
  auto is_valid_scheme = [](const std::string& s) {
    if (s.empty() || !std::isalpha(static_cast<unsigned char>(s[0]))) {
      return false;
    }
    for (size_t i = 1; i < s.size(); ++i) {
      const unsigned char ch = static_cast<unsigned char>(s[i]);
      if (!std::isalnum(ch) && ch != '+' && ch != '-' && ch != '.') {
        return false;
      }
    }
    return true;
  };
  if (!is_valid_scheme(scheme)) {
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
  return true;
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
  if (!ValidateUrl(url).success) {
    return false;
  }
  return pimpl_->CanOpen(url);
}

UrlOpenResult UrlOpener::Open(const std::string& url) const {
  UrlOpenResult result = ValidateUrl(url);
  if (!result.success) {
    return result;
  }
  return pimpl_->Open(url);
}

void UrlOpener::OpenAsync(const std::string& url,
                          std::function<void(const UrlOpenResult&)> callback) const {
  UrlOpenResult result = ValidateUrl(url);
  if (!result.success) {
    DispatchOpenResultOnMainThread(std::move(callback), std::move(result));
    return;
  }
  try {
    pimpl_->OpenAsync(url, std::move(callback));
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
