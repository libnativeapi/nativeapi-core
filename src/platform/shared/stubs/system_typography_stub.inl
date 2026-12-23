#include "../../../system_typography_impl.h"

namespace nativeapi {

struct SystemTypography::Impl::Platform {};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemTypography::Impl::~Impl() = default;

bool SystemTypography::Impl::IsNativeSupported() {
  return false;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData&) {
  return false;
}

void SystemTypography::Impl::StartNativeListening() {}
void SystemTypography::Impl::StopNativeListening() {}

}  // namespace nativeapi
