#include "secure_storage.h"

#include "platform/shared/secure_storage_common.h"

namespace nativeapi {

bool SecureStorage::IsAvailable() {
  return IsSupported();
}

std::string SecureStorage::Get(const std::string& key, const std::string& default_value) const {
  const SecureReadResult result = Read(key);
  return result.status == SecureStorageStatus::Ok ? result.value : default_value;
}

size_t SecureStorage::GetSize() const {
  return GetKeys().size();
}

bool SecureStorage::WriteBase64(const std::string& key, const std::string& base64_data) {
  if (!secure_storage_detail::IsValidKey(key) ||
      secure_storage_detail::HasEmbeddedNul(base64_data)) {
    return false;
  }
  std::string decoded;
  if (!secure_storage_detail::Base64Decode(base64_data, decoded)) {
    return false;
  }
  if (!secure_storage_detail::IsValidValueSize(decoded.size())) {
    return false;
  }
  return Set(key, decoded);
}

SecureReadResult SecureStorage::ReadBase64(const std::string& key) const {
  SecureReadResult result = Read(key);
  if (result.status != SecureStorageStatus::Ok) {
    return {result.status, {}};
  }
  return {SecureStorageStatus::Ok, secure_storage_detail::Base64Encode(result.value)};
}

std::vector<std::string> SecureStorage::GetKeysWithPrefix(const std::string& prefix) const {
  if (secure_storage_detail::HasEmbeddedNul(prefix)) {
    return {};
  }
  return secure_storage_detail::FilterKeysWithPrefix(GetKeys(), prefix);
}

}  // namespace nativeapi
