#include "haptics_impl.h"

namespace nativeapi {

Haptics& Haptics::GetInstance() {
  static Haptics instance;
  return instance;
}

Haptics::Haptics() : pimpl_(std::make_unique<Impl>()) {}

Haptics::~Haptics() = default;

void Haptics::Prepare() {
  if (!pimpl_) {
    return;
  }
  pimpl_->Prepare();
}

bool Haptics::Impact(HapticImpactStyle style) {
  if (!pimpl_) {
    return false;
  }
  return pimpl_->Impact(style);
}

bool Haptics::Notify(HapticNotificationType type) {
  if (!pimpl_) {
    return false;
  }
  return pimpl_->Notify(type);
}

bool Haptics::SelectionChanged() {
  if (!pimpl_) {
    return false;
  }
  return pimpl_->SelectionChanged();
}

bool Haptics::Vibrate(int64_t duration_ms, double intensity) {
  if (!pimpl_ || duration_ms <= 0) {
    return false;
  }
  return pimpl_->Vibrate(duration_ms, haptics_internal::ClampIntensity(intensity));
}

void Haptics::Cancel() {
  if (!pimpl_) {
    return;
  }
  pimpl_->Cancel();
}

}  // namespace nativeapi
