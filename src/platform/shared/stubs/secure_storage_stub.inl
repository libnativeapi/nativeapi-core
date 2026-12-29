// Shared unsupported-platform stub implementation.
#include <atomic>

#include "../../../secure_storage.h"

namespace nativeapi {

class SecureStorage::Impl {
 public:
  static constexpr bool kSupportsSilentAccess = false;
  std::atomic<bool> interaction_allowed{true};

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

#include "../secure_storage_non_apple.inl"

}  // namespace nativeapi
