#include "../../../biometric_auth.h"
#include "../../../biometric_auth_request_table.h"

namespace nativeapi {

class BiometricAuth::Impl {};

BiometricAuth::BiometricAuth() : pimpl_(std::make_unique<Impl>()) {}

BiometricAuth::~BiometricAuth() = default;

BiometricAuth& BiometricAuth::GetInstance() {
  static BiometricAuth instance;
  return instance;
}

bool BiometricAuth::IsSupported() {
  return false;
}

BiometricAvailability BiometricAuth::GetAvailability() const {
  return BiometricAvailability::Unknown;
}

bool BiometricAuth::IsDeviceCredentialAvailable() const {
  return false;
}

std::vector<BiometricType> BiometricAuth::GetAvailableTypes() const {
  return {};
}

BiometricAuthRequestId BiometricAuth::Authenticate(
    const std::string&,
    const BiometricAuthOptions&,
    std::function<void(const BiometricAuthResult&)> callback) {
  BiometricAuthResult result;
  result.status = BiometricAuthStatus::NotAvailable;
  result.is_authenticated = false;
  result.error_message = "Biometric authentication is not supported on this platform.";
  detail::DeliverBiometricAuthResult(std::move(callback), std::move(result));
  return 0;
}

bool BiometricAuth::CancelAuthentication(BiometricAuthRequestId) {
  return false;
}

bool BiometricAuth::IsAuthenticationPending(BiometricAuthRequestId) const {
  return false;
}

}  // namespace nativeapi
