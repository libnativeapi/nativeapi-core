// Shared Apple Keychain Services implementation for macOS and iOS.
// The query dictionary retains the per-operation LAContext under both ARC and MRC.

#include <CoreFoundation/CoreFoundation.h>
#import <LocalAuthentication/LocalAuthentication.h>
#include <Security/Security.h>
#include <TargetConditionals.h>
#if TARGET_OS_OSX
#include <Security/SecTask.h>
#endif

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
  const CFIndex max_bytes = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8) + 1;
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

struct KeychainPolicy {
  SecureStorageAccessibility accessibility = SecureStorageAccessibility::AfterFirstUnlock;
  bool interaction_allowed = true;
};

// Start every SecItem operation here, including writes that turn into adds.
// Never issue an unqualified query if configuring the backend or context fails.
SecureStorageStatus PrepareQuery(CFMutableDictionaryRef query,
                                 const std::string& scope,
                                 const std::string* key,
                                 const KeychainPolicy& policy) {
  if (!query)
    return SecureStorageStatus::IoError;
  if (!secure_storage_detail::IsValidScope(scope) ||
      (key && !secure_storage_detail::IsValidKey(*key))) {
    return SecureStorageStatus::InvalidArgument;
  }
  auto service = CreateCFString(scope);
  if (!service)
    return SecureStorageStatus::InvalidArgument;
  CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
  CFDictionarySetValue(query, kSecAttrService, service.get());
  if (key) {
    auto account = CreateCFString(*key);
    if (!account)
      return SecureStorageStatus::InvalidArgument;
    CFDictionarySetValue(query, kSecAttrAccount, account.get());
  }

#if TARGET_OS_OSX
  if (@available(macOS 10.15, *)) {
    CFDictionarySetValue(query, kSecUseDataProtectionKeychain, kCFBooleanTrue);
  } else {
    return SecureStorageStatus::Unsupported;
  }
  // An unrestricted search spans all of the host's access groups, including shared
  // ones. Pin reads, writes and scope-wide deletion to the signed app's private group.
  ScopedCFRef<SecTaskRef> task(SecTaskCreateFromSelf(kCFAllocatorDefault));
  if (!task)
    return SecureStorageStatus::IoError;
  ScopedCFRef<CFTypeRef> app_id(SecTaskCopyValueForEntitlement(
      task.get(), CFSTR("com.apple.application-identifier"), nullptr));
  if (!app_id || CFGetTypeID(app_id.get()) != CFStringGetTypeID() ||
      CFStringGetLength(static_cast<CFStringRef>(app_id.get())) == 0) {
    NATIVEAPI_LOG_ERROR("SecureStorage",
                        "Data Protection Keychain requires a provisioned "
                        "com.apple.application-identifier on the host executable");
    return SecureStorageStatus::AccessDenied;
  }
  CFDictionarySetValue(query, kSecAttrAccessGroup, app_id.get());
#endif

  if (!policy.interaction_allowed) {
    if (@available(macOS 10.13, iOS 11.0, *)) {
      LAContext* context = [[LAContext alloc] init];
      if (!context)
        return SecureStorageStatus::IoError;
      context.interactionNotAllowed = YES;
      // Sandboxed hosts may not be able to configure the authentication service.
      const bool configured = context.interactionNotAllowed;
      if (configured) {
        CFDictionarySetValue(query, kSecUseAuthenticationContext, (__bridge CFTypeRef)context);
      }
#if !__has_feature(objc_arc)
      [context release];
#endif
      if (!configured) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "Could not disable authentication UI");
        return SecureStorageStatus::Unsupported;
      }
    } else {
      return SecureStorageStatus::Unsupported;
    }
  }
  return SecureStorageStatus::Ok;
}

SecureStorageStatus MapOsStatus(OSStatus status, const KeychainPolicy& policy) {
  switch (status) {
    case errSecSuccess:
      return SecureStorageStatus::Ok;
    case errSecItemNotFound:
      return SecureStorageStatus::NotFound;
    case errSecInteractionNotAllowed:
      // With UI disabled, a prompt-required item can produce the same status as a lock.
      return policy.interaction_allowed ? SecureStorageStatus::DeviceLocked
                                        : SecureStorageStatus::AccessDenied;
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
    policy_.accessibility = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return policy_.accessibility;
  }

  void SetInteractionAllowed(bool allowed) {
    std::lock_guard<std::mutex> lock(mutex_);
    policy_.interaction_allowed = allowed;
  }

  KeychainPolicy Policy() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return policy_;
  }

  bool Set(const std::string& key, const std::string& value) {
    if (!secure_storage_detail::IsValidValueSize(value.size()))
      return false;
    const auto policy = Policy();
    auto query = CreateMutableDict();
    if (PrepareQuery(query.get(), scope_, &key, policy) != SecureStorageStatus::Ok)
      return false;

    ScopedCFRef<CFDataRef> data(CFDataCreate(
        kCFAllocatorDefault, value.empty() ? nullptr : reinterpret_cast<const UInt8*>(value.data()),
        static_cast<CFIndex>(value.size())));
    if (!data) {
      return false;
    }

    const CFTypeRef accessible = AccessibilityToKeychainAttr(policy.accessibility);
    auto update_attrs = CreateMutableDict();
    if (!update_attrs)
      return false;
    CFDictionarySetValue(update_attrs.get(), kSecValueData, data.get());
    CFDictionarySetValue(update_attrs.get(), kSecAttrAccessible, accessible);

    OSStatus status = SecItemUpdate(query.get(), update_attrs.get());
    if (status == errSecItemNotFound) {
      ScopedCFRef<CFMutableDictionaryRef> add_attrs(
          CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, query.get()));
      if (!add_attrs)
        return false;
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

  SecureReadResult Read(const std::string& key, const KeychainPolicy& policy) const {
    auto query = CreateMutableDict();
    const auto prepared = PrepareQuery(query.get(), scope_, &key, policy);
    if (prepared != SecureStorageStatus::Ok)
      return {prepared, {}};
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query.get(), kSecReturnData, kCFBooleanTrue);

    CFTypeRef raw_result = nullptr;
    const OSStatus status = SecItemCopyMatching(query.get(), &raw_result);
    ScopedCFRef<CFTypeRef> result_guard(raw_result);

    if (status != errSecSuccess) {
      if (status != errSecItemNotFound) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain read failed, OSStatus=" << status);
      }
      return {MapOsStatus(status, policy), {}};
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

  bool Remove(const std::string& key) { return Delete(&key); }

  bool Clear() { return Delete(nullptr); }

  bool Contains(const std::string& key) const {
    auto query = CreateMutableDict();
    if (PrepareQuery(query.get(), scope_, &key, Policy()) != SecureStorageStatus::Ok)
      return false;
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query.get(), kSecReturnAttributes, kCFBooleanTrue);

    CFTypeRef raw_result = nullptr;
    const OSStatus status = SecItemCopyMatching(query.get(), &raw_result);
    ScopedCFRef<CFTypeRef> result_guard(raw_result);
    return status == errSecSuccess;
  }

  std::vector<std::string> GetKeys(const KeychainPolicy& policy) const {
    std::vector<std::string> keys;
    auto query = CreateMutableDict();
    if (PrepareQuery(query.get(), scope_, nullptr, policy) != SecureStorageStatus::Ok)
      return keys;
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
    const auto policy = Policy();
    for (const auto& key : GetKeys(policy)) {
      SecureReadResult result = Read(key, policy);
      if (result.status == SecureStorageStatus::Ok) {
        values.emplace(key, std::move(result.value));
      }
    }
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  bool Delete(const std::string* key) {
    auto query = CreateMutableDict();
    if (PrepareQuery(query.get(), scope_, key, Policy()) != SecureStorageStatus::Ok)
      return false;
    // Both Apple platforms delete all matches in the Data Protection Keychain.
    const OSStatus status = SecItemDelete(query.get());
    if (status == errSecItemNotFound)
      return key == nullptr;
    if (status != errSecSuccess) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "Keychain delete failed, OSStatus=" << status);
    }
    return status == errSecSuccess;
  }

  std::string scope_;
  mutable std::mutex mutex_;
  KeychainPolicy policy_;
};

bool SecureStorage::IsSupported() {
#if TARGET_OS_OSX
  if (@available(macOS 10.15, *))
    return true;
  return false;
#else
  return true;
#endif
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

void SecureStorage::SetInteractionAllowed(bool is_interaction_allowed) {
  pimpl_->SetInteractionAllowed(is_interaction_allowed);
}

bool SecureStorage::IsInteractionAllowed() const {
  return pimpl_->Policy().interaction_allowed;
}

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

SecureReadResult SecureStorage::Read(const std::string& key) const {
  return pimpl_->Read(key, pimpl_->Policy());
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
  return pimpl_->GetKeys(pimpl_->Policy());
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
