#include "../../../system_colors_impl.h"

namespace nativeapi {

struct SystemColors::Impl::Platform {};

SystemColors::Impl::Impl(SystemColors* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemColors::Impl::~Impl() = default;

bool SystemColors::Impl::IsNativeSupported() {
  return false;
}

bool SystemColors::Impl::IsNativeBackendSupported(SystemColorBackend) {
  return false;
}

bool SystemColors::Impl::IsNativePerWindowAppearanceSupported(SystemColorBackend) {
  return false;
}

bool SystemColors::Impl::QueryNativeSystemSnapshot(SystemColorBackend, SystemColorsSnapshot&) {
  return false;
}

bool SystemColors::Impl::QueryNativeWindowSnapshot(const std::shared_ptr<Window>&,
                                                   SystemColorBackend,
                                                   SystemColorsSnapshot&) {
  return false;
}

void SystemColors::Impl::StartNativeSystemListening() {}
void SystemColors::Impl::StopNativeSystemListening() {}
void SystemColors::Impl::StartNativeWindowListening(WindowId, const std::shared_ptr<Window>&) {}
void SystemColors::Impl::StopNativeWindowListening(WindowId) {}
void SystemColors::Impl::StopAllNativeWindowListening() {}

}  // namespace nativeapi
