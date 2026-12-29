#include "url_opener.h"

#include <string_view>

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

}  // namespace

// ---------------------------------------------------------------------------
// UrlOpener::Impl
// ---------------------------------------------------------------------------

bool UrlOpener::Impl::CanOpen(const std::string& url) const {
  (void)url;
  return IsSupported();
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

bool UrlOpener::IsSupported() const {
  return pimpl_->IsSupported();
}

}  // namespace nativeapi
