// clang-format off
#include <windows.h>
#include <wincred.h>
// clang-format on

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "string_utils_windows.h"

namespace nativeapi {

namespace {

#ifdef CRED_MAX_CREDENTIAL_BLOB_SIZE
constexpr size_t kMaxCredentialBlobSize = CRED_MAX_CREDENTIAL_BLOB_SIZE;
#else
constexpr size_t kMaxCredentialBlobSize = 2560;
#endif

#ifdef CRED_MAX_GENERIC_TARGET_NAME_LENGTH
constexpr size_t kMaxTargetNameLength = CRED_MAX_GENERIC_TARGET_NAME_LENGTH;
#else
constexpr size_t kMaxTargetNameLength = 32767;
#endif

#ifdef CRED_MAX_USERNAME_LENGTH
constexpr size_t kMaxUserNameLength = CRED_MAX_USERNAME_LENGTH;
#else
constexpr size_t kMaxUserNameLength = 513;
#endif

struct ScopedCredential {
  PCREDENTIALW ptr = nullptr;

  ScopedCredential() = default;
  ~ScopedCredential() {
    if (ptr) {
      CredFree(ptr);
    }
  }

  ScopedCredential(const ScopedCredential&) = delete;
  ScopedCredential& operator=(const ScopedCredential&) = delete;
};

struct ScopedCredentialList {
  PCREDENTIALW* ptr = nullptr;

  ScopedCredentialList() = default;
  ~ScopedCredentialList() {
    if (ptr) {
      CredFree(ptr);
    }
  }

  ScopedCredentialList(const ScopedCredentialList&) = delete;
  ScopedCredentialList& operator=(const ScopedCredentialList&) = delete;
};

bool HasEmbeddedNul(const std::string& value) {
  return value.find('\0') != std::string::npos;
}

bool EnumerateScopedCredentials(const std::wstring& prefix_w,
                                DWORD& out_count,
                                ScopedCredentialList& out_list,
                                DWORD& out_error) {
  out_count = 0;
  out_error = ERROR_SUCCESS;
  // CredEnumerateW only accepts a wildcard '*' at the very end of the filter.
  // If the scope itself contains '*', enumerate all and filter by exact prefix.
  const bool prefix_has_wildcard = prefix_w.find(L'*') != std::wstring::npos;
  const std::wstring filter = prefix_has_wildcard ? std::wstring() : (prefix_w + L"*");
  const LPCWSTR filter_ptr = prefix_has_wildcard ? nullptr : filter.c_str();
  if (!CredEnumerateW(filter_ptr, 0, &out_count, &out_list.ptr)) {
    out_error = GetLastError();
    return false;
  }
  return true;
}

bool TargetMatchesPrefix(const CREDENTIALW* cred, const std::wstring& prefix_w) {
  if (!cred || cred->Type != CRED_TYPE_GENERIC || !cred->TargetName) {
    return false;
  }
  const std::wstring target(cred->TargetName);
  return target.size() >= prefix_w.size() &&
         target.compare(0, prefix_w.size(), prefix_w) == 0;
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(std::string scope)
      : scope_(std::move(scope)),
        valid_scope_(!HasEmbeddedNul(scope_)),
        prefix_w_(valid_scope_ ? StringToWString("nativeapi:" + scope_ + ":") : std::wstring()),
        scope_w_(valid_scope_ ? StringToWString(scope_) : std::wstring()) {
    if (prefix_w_.empty()) {
      valid_scope_ = false;
    }
  }

  ~Impl() = default;

  bool BuildTargetName(const std::string& key, std::wstring& out_target) const {
    if (!valid_scope_ || HasEmbeddedNul(key)) {
      return false;
    }
    const std::wstring key_w = StringToWString(key);
    if (!key.empty() && key_w.empty()) {
      return false;
    }
    out_target = prefix_w_ + key_w;
    return !out_target.empty() && out_target.size() <= kMaxTargetNameLength;
  }

  bool Set(const std::string& key, const std::string& value) {
    std::wstring target_w;
    if (!BuildTargetName(key, target_w) || value.size() > kMaxCredentialBlobSize) {
      return false;
    }
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target_w.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(value.size());
    cred.CredentialBlob =
        value.empty() ? nullptr : reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!scope_w_.empty() && scope_w_.size() <= kMaxUserNameLength) {
      cred.UserName = const_cast<LPWSTR>(scope_w_.c_str());
    }
    if (!CredWriteW(&cred, 0)) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "CredWriteW failed, error=" << GetLastError());
      return false;
    }
    return true;
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    std::wstring target_w;
    if (!BuildTargetName(key, target_w)) {
      return default_value;
    }
    ScopedCredential cred;
    if (!CredReadW(target_w.c_str(), CRED_TYPE_GENERIC, 0, &cred.ptr)) {
      const DWORD error = GetLastError();
      if (error != ERROR_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "CredReadW failed, error=" << error);
      }
      return default_value;
    }
    if (!cred.ptr) {
      return default_value;
    }
    if (cred.ptr->CredentialBlobSize == 0) {
      return std::string();
    }
    if (!cred.ptr->CredentialBlob) {
      return default_value;
    }
    return std::string(reinterpret_cast<const char*>(cred.ptr->CredentialBlob),
                       static_cast<size_t>(cred.ptr->CredentialBlobSize));
  }

  bool Remove(const std::string& key) {
    std::wstring target_w;
    if (!BuildTargetName(key, target_w)) {
      return false;
    }
    if (!CredDeleteW(target_w.c_str(), CRED_TYPE_GENERIC, 0)) {
      const DWORD error = GetLastError();
      if (error != ERROR_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "CredDeleteW failed, error=" << error);
      }
      return false;
    }
    return true;
  }

  bool Clear() {
    if (!valid_scope_) {
      return false;
    }
    DWORD count = 0;
    DWORD error = ERROR_SUCCESS;
    ScopedCredentialList list;
    if (!EnumerateScopedCredentials(prefix_w_, count, list, error)) {
      if (error == ERROR_NOT_FOUND) {
        return true;
      }
      NATIVEAPI_LOG_ERROR("SecureStorage", "CredEnumerateW (Clear) failed, error=" << error);
      return false;
    }
    bool all_ok = true;
    for (DWORD i = 0; i < count; ++i) {
      const CREDENTIALW* cred = list.ptr[i];
      if (!TargetMatchesPrefix(cred, prefix_w_)) {
        continue;
      }
      if (!CredDeleteW(cred->TargetName, CRED_TYPE_GENERIC, 0)) {
        const DWORD del_error = GetLastError();
        if (del_error != ERROR_NOT_FOUND) {
          NATIVEAPI_LOG_ERROR("SecureStorage",
                              "CredDeleteW (Clear) failed, error=" << del_error);
          all_ok = false;
        }
      }
    }
    return all_ok;
  }

  bool Contains(const std::string& key) const {
    std::wstring target_w;
    if (!BuildTargetName(key, target_w)) {
      return false;
    }
    ScopedCredential cred;
    return CredReadW(target_w.c_str(), CRED_TYPE_GENERIC, 0, &cred.ptr) != FALSE;
  }

  std::vector<std::string> GetKeys() const {
    if (!valid_scope_) {
      return {};
    }
    DWORD count = 0;
    DWORD error = ERROR_SUCCESS;
    ScopedCredentialList list;
    if (!EnumerateScopedCredentials(prefix_w_, count, list, error)) {
      if (error != ERROR_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "CredEnumerateW (GetKeys) failed, error=" << error);
      }
      return {};
    }
    std::vector<std::string> keys;
    keys.reserve(static_cast<size_t>(count));
    for (DWORD i = 0; i < count; ++i) {
      const CREDENTIALW* cred = list.ptr[i];
      if (!TargetMatchesPrefix(cred, prefix_w_)) {
        continue;
      }
      const std::wstring target(cred->TargetName);
      keys.push_back(WStringToString(target.substr(prefix_w_.size())));
    }
    std::sort(keys.begin(), keys.end());
    return keys;
  }

  size_t GetSize() const { return GetKeys().size(); }

  std::map<std::string, std::string> GetAll() const {
    if (!valid_scope_) {
      return {};
    }
    DWORD count = 0;
    DWORD error = ERROR_SUCCESS;
    ScopedCredentialList list;
    if (!EnumerateScopedCredentials(prefix_w_, count, list, error)) {
      if (error != ERROR_NOT_FOUND) {
        NATIVEAPI_LOG_ERROR("SecureStorage", "CredEnumerateW (GetAll) failed, error=" << error);
      }
      return {};
    }
    std::map<std::string, std::string> values;
    for (DWORD i = 0; i < count; ++i) {
      const CREDENTIALW* cred = list.ptr[i];
      if (!TargetMatchesPrefix(cred, prefix_w_)) {
        continue;
      }
      const std::wstring target(cred->TargetName);
      const std::string key = WStringToString(target.substr(prefix_w_.size()));
      if (cred->CredentialBlobSize == 0) {
        values.emplace(key, std::string());
      } else if (cred->CredentialBlob) {
        values.emplace(key, std::string(reinterpret_cast<const char*>(cred->CredentialBlob),
                                        static_cast<size_t>(cred->CredentialBlobSize)));
      } else {
        values.emplace(key, Get(key, ""));
      }
    }
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  bool valid_scope_ = true;
  std::wstring prefix_w_;
  std::wstring scope_w_;
};

SecureStorage::SecureStorage() : SecureStorage("default") {}

SecureStorage::SecureStorage(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

SecureStorage::~SecureStorage() = default;

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

std::string SecureStorage::Get(const std::string& key, const std::string& default_value) const {
  return pimpl_->Get(key, default_value);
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

size_t SecureStorage::GetSize() const {
  return pimpl_->GetSize();
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}

bool SecureStorage::IsAvailable() {
  return true;
}

}  // namespace nativeapi
