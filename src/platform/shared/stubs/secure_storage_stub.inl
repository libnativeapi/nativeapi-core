// Shared unsupported-platform stub implementation.
#include "../../../secure_storage.h"

namespace nativeapi {

class SecureStorage::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {}

  ~Impl() = default;

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const { return accessibility_; }

  bool Set(const std::string&, const std::string&) { return false; }

  SecureReadResult Read(const std::string&) const {
    return {SecureStorageStatus::Unsupported, {}};
  }

  bool Remove(const std::string&) { return false; }

  bool Clear() { return false; }

  bool Contains(const std::string&) const { return false; }

  std::vector<std::string> GetKeys() const { return {}; }

  std::map<std::string, std::string> GetAll() const { return {}; }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  return false;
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
