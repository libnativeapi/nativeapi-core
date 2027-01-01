#include "../../device_info.h"
namespace nativeapi {
namespace {
class WasiDeviceInfoImpl final : public DeviceInfo::Impl {
 public:
  std::string GetName() const override { return ""; }
  std::string GetModel() const override { return ""; }
  std::string GetManufacturer() const override { return ""; }
  std::string GetOsName() const override { return "WASI"; }
  std::string GetOsVersion() const override { return ""; }
  int GetOsApiLevel() const override { return 0; }
  DeviceFormFactor GetFormFactor() const override { return DeviceFormFactor::Unknown; }
  std::string GetKernelVersion() const override { return ""; }
  std::string GetArchitecture() const override {
#ifdef __wasm64__
    return "wasm64";
#else
    return "wasm32";
#endif
  }
};
}  // namespace
DeviceInfo::DeviceInfo() : pimpl_(std::make_unique<WasiDeviceInfoImpl>()) {}
DeviceInfo::~DeviceInfo() = default;

bool DeviceInfo::IsTouchInputDetectionSupported() {
  return false;
}

bool DeviceInfo::HasTouchInput() const {
  return false;
}
}  // namespace nativeapi
