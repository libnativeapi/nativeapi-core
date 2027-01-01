#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "../foundation/log.h"

namespace nativeapi::detail::in_app_review {

inline std::string TrimWhitespace(const std::string& value) {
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

inline bool HasControlOrNul(const std::string& value) {
  return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
    return ch < 0x20 || ch == 0x7f;
  });
}

// Normalizes an Apple App Store numeric app ID (accepts optional leading "id"
// prefix, e.g. "123456789" or "id123456789"). Returns empty string if invalid.
inline std::string NormalizeAppleAppId(const std::string& raw_app_id) {
  std::string trimmed = TrimWhitespace(raw_app_id);
  if (trimmed.size() > 2 && (trimmed[0] == 'i' || trimmed[0] == 'I') &&
      (trimmed[1] == 'd' || trimmed[1] == 'D')) {
    trimmed.erase(0, 2);
  }
  if (trimmed.empty() || HasControlOrNul(trimmed)) {
    return {};
  }
  for (unsigned char ch : trimmed) {
    if (!std::isdigit(ch)) {
      return {};
    }
  }
  return trimmed;
}

// Builds the App Store review listing URL for iOS/macOS. Returns empty string
// if `raw_app_id` is empty or not a valid numeric Apple App Store ID.
inline std::string BuildAppleStoreListingUrl(const std::string& raw_app_id) {
  const std::string id = NormalizeAppleAppId(raw_app_id);
  if (id.empty()) {
    return {};
  }
  return "itms-apps://itunes.apple.com/app/id" + id + "?action=write-review";
}

// Validates an Android applicationId / package name (e.g. "com.example.app").
inline bool IsValidAndroidPackageId(const std::string& package_id) {
  if (package_id.empty() || package_id.size() > 256 || HasControlOrNul(package_id)) {
    return false;
  }
  for (unsigned char ch : package_id) {
    if (!std::isalnum(ch) && ch != '.' && ch != '_' && ch != '-') {
      return false;
    }
  }
  return package_id.front() != '.' && package_id.back() != '.';
}

inline std::string BuildAndroidMarketUrl(const std::string& raw_package_id) {
  const std::string pkg = TrimWhitespace(raw_package_id);
  if (!IsValidAndroidPackageId(pkg)) {
    return {};
  }
  return "market://details?id=" + pkg;
}

inline std::string BuildAndroidWebStoreUrl(const std::string& raw_package_id) {
  const std::string pkg = TrimWhitespace(raw_package_id);
  if (!IsValidAndroidPackageId(pkg)) {
    return {};
  }
  return "https://play.google.com/store/apps/details?id=" + pkg;
}

// Validates an OpenHarmony bundleName or AppGallery app ID (e.g. "com.example.app"
// or "C100123456").
inline bool IsValidOhosStoreId(const std::string& store_id) {
  if (store_id.empty() || store_id.size() > 256 || HasControlOrNul(store_id)) {
    return false;
  }
  for (unsigned char ch : store_id) {
    if (!std::isalnum(ch) && ch != '.' && ch != '_' && ch != '-') {
      return false;
    }
  }
  return store_id.front() != '.' && store_id.back() != '.';
}

inline std::string BuildOhosStoreListingUrl(const std::string& raw_store_id) {
  const std::string id = TrimWhitespace(raw_store_id);
  if (!IsValidOhosStoreId(id)) {
    return {};
  }
  return "store://appgallery.huawei.com/app/detail?id=" + id;
}

// Validates a Microsoft Store ProductId (alphanumeric, e.g. "9WZDNCRFJ3TJ").
inline bool IsValidWindowsStoreId(const std::string& product_id) {
  if (product_id.empty() || product_id.size() > 64 || HasControlOrNul(product_id)) {
    return false;
  }
  for (unsigned char ch : product_id) {
    if (!std::isalnum(ch) && ch != '_' && ch != '-') {
      return false;
    }
  }
  return true;
}

inline std::string BuildWindowsStoreListingUrl(const std::string& raw_product_id) {
  const std::string id = TrimWhitespace(raw_product_id);
  if (!IsValidWindowsStoreId(id)) {
    return {};
  }
  return "ms-windows-store://review/?ProductId=" + id;
}

inline void InvokeCallback(std::function<void(bool)> callback, bool success) {
  if (!callback) {
    return;
  }
  try {
    callback(success);
  } catch (const std::exception& error) {
    NATIVEAPI_LOG_ERROR("InAppReview", "Callback threw: " << error.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("InAppReview", "Callback threw an unknown exception");
  }
}

// Thread-safe single-shot wrapper ensuring an async completion callback is
// invoked at most once and released immediately afterwards.
class OnceCallback {
 public:
  explicit OnceCallback(std::function<void(bool)> callback)
      : callback_(std::move(callback)) {}

  void Resolve(bool success) {
    if (invoked_.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(callback_);
    callback_ = nullptr;
    InvokeCallback(std::move(cb), success);
  }

 private:
  std::atomic<bool> invoked_{false};
  std::function<void(bool)> callback_;
};

}  // namespace nativeapi::detail::in_app_review
