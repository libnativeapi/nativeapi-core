// Shared unsupported-platform stub implementation.
#include "../../../haptics_impl.h"

namespace nativeapi {

struct Haptics::Impl::Platform {};

Haptics::Impl::Impl() : platform_(std::make_unique<Platform>()) {}

Haptics::Impl::~Impl() = default;

bool Haptics::IsSupported() {
  return false;
}

bool Haptics::IsCustomVibrationSupported() {
  return false;
}

void Haptics::Impl::Prepare() {}

bool Haptics::Impl::Impact(HapticImpactStyle) {
  return false;
}

bool Haptics::Impl::Notify(HapticNotificationType) {
  return false;
}

bool Haptics::Impl::SelectionChanged() {
  return false;
}

bool Haptics::Impl::Vibrate(int64_t, double) {
  return false;
}

void Haptics::Impl::Cancel() {}

}  // namespace nativeapi
