// Shared Apple Keychain Services implementation for macOS and iOS.
// Uses pure CoreFoundation APIs so this file compiles cleanly under both ARC and MRC.

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "secure_storage_common.h"

namespace nativeapi {
namespace {

template <typename T>
class ScopedCFRef {
 public:
  ScopedCFRef() = default;
  explicit ScopedCFRef(T ref) : ref_(ref) {}
  ~ScopedCFRef() { Reset(); }

  ScopedCFRef(const ScopedCFRef&) = delete;
  ScopedCFRef& operator=(const ScopedCFRef&) = delete;

  ScopedCFRef(ScopedCFRef&& other) noexcept : ref_(other.ref_) { other.ref_ = nullptr; }
  ScopedCFRef& operator=(ScopedCFRef&& other) noexcept {
    if (this != &other) {
      Reset();
      ref_ = other.ref_;
      other.ref_ = nullptr;
    }
    return *this;
  }

  T get() const { return ref_; }
  explicit operator bool() const { return ref_ != nullptr; }

  void Reset(T ref = nullptr) {
    if (ref_) {
      CFRelease(ref_);
    }
    ref_ = ref;
  }

 private:
  T ref_ = nullptr;
};

ScopedCFRef<CFStringRef> CreateCFString(const std::string& utf8) {
  return ScopedCFRef<CFStringRef>(
      CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(utf8.data()),
                              static_cast<CFIndex>(utf8.size()), kCFStringEncodingUTF8, false));
}

bool CFStringToStdString(CFStringRef str, std::string& out) {
  if (!str) {
    return false;
  }
  const CFIndex len = CFStringGetLength(str);
  if (len == 0) {
    out.clear();
    return true;
  }
  const CFIndex max_bytes =
      CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
  std::string buffer(static_cast<size_t>(max_bytes), '\0');
  if (!CFStringGetCString(str, buffer.data(), max_bytes, kCFStringEncodingUTF8)) {
    return false;
  }
  out.assign(buffer.c_str());
  return true;
}

ScopedCFRef<CFMutableDictionaryRef> CreateMutableDict() {
  return ScopedCFRef<CFMutableDictionaryRef>(CFDictionaryCreateMutable(
      kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
}

CFTypeRef AccessibilityToKeychainAttr(SecureStorageAccessibility accessibility) {
  switch (accessibility) {
    case SecureStorageAccessibility::AfterFirstUnlock:
      return kSecAttrAccessibleAfterFirstUnlock;
    case SecureStorageAccessibility::WhenUnlocked:
      return kSecAttrAccessibleWhenUnlocked;
    case SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly:
      return kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
    case SecureStorageAccessibility::WhenUnlockedThisDeviceOnly:
      return kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
  }
  return kSecAttrAccessibleAfterFirstUnlock;
}

SecureStorageStatus MapOsStatus(OSStatus status) {
  switch (status) {
    case errSecSuccess:
      return SecureStorageStatus::Ok;
    case errSecItemNotFound:
      return SecureStorageStatus::NotFound;
    case errSecInteractionNotAllowed:
      return SecureStorageStatus::DeviceLocked;
    case errSecAuthFailed:
    case errSecUserCanceled:
    case errSecDecode:
    case errSecMissingEntitlement:
      return SecureStorageStatus::AccessDenied;
    case errSecParam:
      return SecureStorageStatus::InvalidArgument;
    case errSecUnimplemented:
    case errSecNotAvailable:
      return SecureStorageStatus::Unsupported;
    default:
      return SecureStorageStatus::IoError;
  }
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {}

  ~Impl() = default;

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    std::lock_guard<std::mutex> lock(mutex_);
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return accessibility_;
  }

  bool Set(const std::string& key, const std::string& value) {
    if (!secure_storage_detail::IsValidScope(scope_) ||
        !secure_storage_detail::IsValidKey(key) ||
        !secure_storage_detail::IsValidValueSize(value.size())) {
      return false;
    }

    auto service = CreateCFString(scope_);
    auto account = CreateCFString(key);
    if (!service || !account) {
      return false;
    }

    ScopedCFRef<CFDataRef> data(CFDataCreate(
        kCFAllocatorDefault,
        value.empty() ? nullptr : reinterpret_cast<const UInt8*>(value.data()),
        static_cast<CFIndex>(value.size())));
    if (!data) {
      return false;
    }

    const CFTypeRef accessible = AccessibilityToKeychainAttr(GetAccessibility());

    auto query = CreateMutableDict();
    auto update_attrs = CreateMutableDict();
    if (!query || !update_attrs) {
      return false;
    }
    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());
    CFDictionarySetValue(query.get(), kSecAttrAccount, account.get());

    CFDictionarySetValue(update_attrs.get(), kSecValueData, data.get());
    CFDictionarySetValue(update_attrs.get(), kSecAttrAccessible, accessible);

    OSStatus status = SecItemUpdate(query.get(), update_attrs.get());
    if (status == errSecItemNotFound) {
      auto add_attrs = CreateMutableDict();
      if (!add_attrs) {
        return false;
      }
      CFDictionarySetValue(add_attrs.get(), kSecClass, kSecClassGenericPassword);
      CFDictionarySetValue(add_attrs.get(), kSecAttrService, service.get());
      CFDictionarySetValue(add_attrs.get(), kSecAttrAccount, account.get());
      CFDictionarySetValue(add_attrs.get(), kSecValueData, data.get());
      CFDictionarySetValue(add_attrs.get(), kSecAttrAccessible, accessible);

      status = SecItemAdd(add_attrs.get(), nullptr);
      if (status == errSecDuplicateItem) {
        status = SecItemUpdate(query.get(), update_attrs.get());
      }
    }

    if (status != errSecSuccess) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain write failed, OSStatus=" << status);
      return false;
    }
    return true;
  }

  SecureReadResult Read(const std::string& key) const {
    if (!secure_storage_detail::IsValidScope(scope_) ||
        !secure_storage_detail::IsValidKey(key)) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }

    auto service = CreateCFString(scope_);
    auto account = CreateCFString(key);
    if (!service || !account) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }

    auto query = CreateMutableDict();
    if (!query) {
      return {SecureStorageStatus::IoError, {}};
    }
    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());
    CFDictionarySetValue(query.get(), kSecAttrAccount, account.get());
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query.get(), kSecReturnData, kCFBooleanTrue);

    CFTypeRef raw_result = nullptr;
    const OSStatus status = SecItemCopyMatching(query.get(), &raw_result);
    ScopedCFRef<CFTypeRef> result_guard(raw_result);

    if (status != errSecSuccess) {
      if (status != errSecItemNotFound) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain read failed, OSStatus=" << status);
      }
      return {MapOsStatus(status), {}};
    }
    if (!raw_result || CFGetTypeID(raw_result) != CFDataGetTypeID()) {
      return {SecureStorageStatus::IoError, {}};
    }
    auto data = static_cast<CFDataRef>(raw_result);
    const CFIndex length = CFDataGetLength(data);
    if (length <= 0) {
      return {SecureStorageStatus::Ok, {}};
    }
    const UInt8* ptr = CFDataGetBytePtr(data);
    if (!ptr) {
      return {SecureStorageStatus::IoError, {}};
    }
    return {SecureStorageStatus::Ok,
            std::string(reinterpret_cast<const char*>(ptr), static_cast<size_t>(length))};
  }

  bool Remove(const std::string& key) {
    if (!secure_storage_detail::IsValidScope(scope_) ||
        !secure_storage_detail::IsValidKey(key)) {
      return false;
    }

    auto service = CreateCFString(scope_);
    auto account = CreateCFString(key);
    auto query = CreateMutableDict();
    if (!service || !account || !query) {
      return false;
    }

    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());
    CFDictionarySetValue(query.get(), kSecAttrAccount, account.get());

    const OSStatus status = SecItemDelete(query.get());
    if (status != errSecSuccess && status != errSecItemNotFound) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain delete failed, OSStatus=" << status);
    }
    return status == errSecSuccess;
  }

  bool Clear() {
    if (!secure_storage_detail::IsValidScope(scope_)) {
      return false;
    }
    auto service = CreateCFString(scope_);
    auto query = CreateMutableDict();
    if (!service || !query) {
      return false;
    }

    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());

    // On iOS, SecItemDelete removes all matching entries in a single call.
    // On macOS file-based keychains, SecItemDelete removes one matching entry
    // per call, so loop until errSecItemNotFound.
    OSStatus status = errSecSuccess;
    while (true) {
      status = SecItemDelete(query.get());
      if (status == errSecItemNotFound) {
        return true;
      }
      if (status != errSecSuccess) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain clear failed, OSStatus=" << status);
        return false;
      }
    }
  }

  bool Contains(const std::string& key) const {
    if (!secure_storage_detail::IsValidScope(scope_) ||
        !secure_storage_detail::IsValidKey(key)) {
      return false;
    }
    auto service = CreateCFString(scope_);
    auto account = CreateCFString(key);
    auto query = CreateMutableDict();
    if (!service || !account || !query) {
      return false;
    }
    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());
    CFDictionarySetValue(query.get(), kSecAttrAccount, account.get());
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query.get(), kSecReturnAttributes, kCFBooleanTrue);

    CFTypeRef raw_result = nullptr;
    const OSStatus status = SecItemCopyMatching(query.get(), &raw_result);
    ScopedCFRef<CFTypeRef> result_guard(raw_result);
    return status == errSecSuccess;
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    if (!secure_storage_detail::IsValidScope(scope_)) {
      return keys;
    }
    auto service = CreateCFString(scope_);
    auto query = CreateMutableDict();
    if (!service || !query) {
      return keys;
    }

    CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query.get(), kSecAttrService, service.get());
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitAll);
    CFDictionarySetValue(query.get(), kSecReturnAttributes, kCFBooleanTrue);

    CFTypeRef raw_result = nullptr;
    const OSStatus status = SecItemCopyMatching(query.get(), &raw_result);
    ScopedCFRef<CFTypeRef> result_guard(raw_result);

    if (status == errSecItemNotFound) {
      return keys;
    }
    if (status != errSecSuccess || !raw_result) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain GetKeys failed, OSStatus=" << status);
      return keys;
    }

    auto extract_account = [&](CFDictionaryRef dict) {
      const void* acct_val = CFDictionaryGetValue(dict, kSecAttrAccount);
      if (acct_val && CFGetTypeID(acct_val) == CFStringGetTypeID()) {
        std::string key;
        if (CFStringToStdString(static_cast<CFStringRef>(acct_val), key)) {
          keys.push_back(std::move(key));
        }
      }
    };

    const CFTypeID type_id = CFGetTypeID(raw_result);
    if (type_id == CFArrayGetTypeID()) {
      auto array = static_cast<CFArrayRef>(raw_result);
      const CFIndex count = CFArrayGetCount(array);
      keys.reserve(static_cast<size_t>(count));
      for (CFIndex i = 0; i < count; ++i) {
        const void* elem = CFArrayGetValueAtIndex(array, i);
        if (elem && CFGetTypeID(elem) == CFDictionaryGetTypeID()) {
          extract_account(static_cast<CFDictionaryRef>(elem));
        }
      }
    } else if (type_id == CFDictionaryGetTypeID()) {
      extract_account(static_cast<CFDictionaryRef>(raw_result));
    }

    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
  }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> values;
    for (const auto& key : GetKeys()) {
      SecureReadResult result = Read(key);
      if (result.status == SecureStorageStatus::Ok) {
        values.emplace(key, std::move(result.value));
      }
    }
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  mutable std::mutex mutex_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  return true;
}

SecureStorage::SecureStorage() : SecureStorage("default") {}

SecureStorage::SecureStorage(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

SecureStorage::~SecureStorage() = default;

void SecureStorage::SetAccessibility(SecureStorageAccessibility accessibility) {
  pimpl_->SetAccessibility(accessibility);
}

SecureStorageAccessibility SecureStorage::GetAccessibility() const {
  return pimpl_->GetAccessibility();
}

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

SecureReadResult SecureStorage::Read(const std::string& key) const {
  return pimpl_->Read(key);
}

bool SecureStorage::Remove(const std::string& key) {
  return pimpl_->Remove(key);
}

bool SecureStorage::Clear() {
  return pimpl_->Clear();
}

bool SecureStorage::Contains(const std::string& key) const {
  return pimpl_->Contains(key);
}

std::vector<std::string> SecureStorage::GetKeys() const {
  return pimpl_->GetKeys();
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
