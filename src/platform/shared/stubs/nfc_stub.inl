#include "../../../nfc_impl.h"

namespace nativeapi {

struct NfcManager::Impl::Platform {};

bool NfcManager::IsSupported() {
  return false;
}

bool NfcManager::IsNdefWriteSupported() {
  return false;
}

NfcManager::Impl::Impl(NfcManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

NfcManager::Impl::~Impl() = default;

bool NfcManager::Impl::IsEnabled() const {
  return false;
}

bool NfcManager::Impl::StartTagSession(const std::string&, bool) {
  return false;
}

void NfcManager::Impl::SetSessionAlertMessage(const std::string&) {}

void NfcManager::Impl::StopTagSession() {}

bool NfcManager::Impl::IsSessionActive() const {
  return false;
}

}  // namespace nativeapi
