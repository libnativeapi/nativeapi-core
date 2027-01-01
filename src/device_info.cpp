#include "device_info.h"
#include "platform/shared/device_info_utils.h"

namespace nativeapi {

DeviceInfo& DeviceInfo::GetInstance() {
  static DeviceInfo instance;
  return instance;
}

std::string DeviceInfo::GetName() const {
  return pimpl_->GetName();
}

std::string DeviceInfo::GetModel() const {
  return pimpl_->GetModel();
}

std::string DeviceInfo::GetManufacturer() const {
  return pimpl_->GetManufacturer();
}

std::string DeviceInfo::GetOsName() const {
  return pimpl_->GetOsName();
}

std::string DeviceInfo::GetOsVersion() const {
  return pimpl_->GetOsVersion();
}

int DeviceInfo::GetOsApiLevel() const {
  return pimpl_->GetOsApiLevel();
}

DeviceFormFactor DeviceInfo::GetFormFactor() const {
  return pimpl_->GetFormFactor();
}

DesktopEnvironment DeviceInfo::GetDesktopEnvironment() const {
  return pimpl_->GetDesktopEnvironment();
}

DesktopEnvironment DeviceInfo::ResolveDesktopEnvironment(
    const std::vector<std::string>& environment,
    const std::string& os_name) const {
  return detail::ResolveDesktopEnvironment(environment, os_name);
}

std::string DeviceInfo::GetKernelVersion() const {
  return pimpl_->GetKernelVersion();
}

std::string DeviceInfo::GetArchitecture() const {
  return pimpl_->GetArchitecture();
}

}  // namespace nativeapi
