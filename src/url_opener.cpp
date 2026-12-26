#include "url_opener.h"

#include <algorithm>
#include <cctype>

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

}  // namespace

// ---------------------------------------------------------------------------
// UrlOpener::Impl
// ---------------------------------------------------------------------------

bool UrlOpener::Impl::CanOpen(const std::string& url) const {
  (void)url;
  return true;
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
