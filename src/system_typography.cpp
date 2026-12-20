#include "system_typography.h"
#include "system_typography_impl.h"

#include <cmath>
#include <utility>

namespace nativeapi {

namespace {

bool AlmostEqual(double a, double b) {
  return std::abs(a - b) <= 1e-4;
}

bool FontInfoEqual(const SystemFontInfo& a, const SystemFontInfo& b) {
  return a.family_name == b.family_name && AlmostEqual(a.size, b.size) && a.weight == b.weight &&
         a.italic == b.italic;
}

bool SnapshotEqual(const SystemTypographySnapshot& a, const SystemTypographySnapshot& b) {
  return a.valid == b.valid && FontInfoEqual(a.body_font, b.body_font) &&
         FontInfoEqual(a.label_font, b.label_font) &&
         FontInfoEqual(a.monospace_font, b.monospace_font) &&
         AlmostEqual(a.text_scale_factor, b.text_scale_factor) &&
         AlmostEqual(a.display_scale_factor, b.display_scale_factor);
}

bool ControlSizingEqual(const ControlSizingMetrics& a, const ControlSizingMetrics& b) {
  return a.control_size == b.control_size && a.is_native_tier == b.is_native_tier &&
         AlmostEqual(a.font_size, b.font_size) &&
         AlmostEqual(a.standard_height, b.standard_height) &&
         AlmostEqual(a.min_height, b.min_height);
}

bool NativeDataEqual(const NativeTypographyData& a, const NativeTypographyData& b) {
  if (!SnapshotEqual(a.snapshot, b.snapshot) ||
      a.supported_control_sizes != b.supported_control_sizes) {
    return false;
  }
  for (size_t i = 0; i < kControlSizeCount; ++i) {
    if (!ControlSizingEqual(a.control_sizing[i], b.control_sizing[i])) {
      return false;
    }
  }
  return true;
}

}  // namespace

void SystemTypography::Impl::EnsureInitialized() {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (initialized) {
      return;
    }
  }
  Refresh(false);
}

SystemTypographySnapshot SystemTypography::Impl::GetSnapshot() {
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);
  return data.snapshot;
}

ControlSizingMetrics SystemTypography::Impl::GetControlSizing(ControlSize size) {
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);
  return data.control_sizing[ControlSizeToIndex(size)];
}

std::vector<ControlSize> SystemTypography::Impl::GetSupportedControlSizes() {
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);
  return data.supported_control_sizes;
}

bool SystemTypography::Impl::Refresh(bool emit_if_changed) {
  NativeTypographyData next{};
  next.control_sizing[ControlSizeToIndex(ControlSize::Regular)].control_size = ControlSize::Regular;
  next.control_sizing[ControlSizeToIndex(ControlSize::Mini)].control_size = ControlSize::Mini;
  next.control_sizing[ControlSizeToIndex(ControlSize::Small)].control_size = ControlSize::Small;
  next.control_sizing[ControlSizeToIndex(ControlSize::Large)].control_size = ControlSize::Large;
  next.control_sizing[ControlSizeToIndex(ControlSize::ExtraLarge)].control_size =
      ControlSize::ExtraLarge;

  if (!QueryNativeTypography(next)) {
    std::lock_guard<std::mutex> lock(mutex);
    initialized = true;
    return false;
  }

  bool changed = false;
  SystemTypographySnapshot emitted_snapshot{};
  {
    std::lock_guard<std::mutex> lock(mutex);
    changed = initialized && !NativeDataEqual(data, next);
    data = std::move(next);
    initialized = true;
    if (changed) {
      emitted_snapshot = data.snapshot;
    }
  }

  if (emit_if_changed && changed && owner) {
    owner->EmitAsync(std::make_unique<SystemTypographyChangedEvent>(std::move(emitted_snapshot)));
  }
  return true;
}

void SystemTypography::Impl::NotifyPlatformChanged() {
  Refresh(true);
}

void SystemTypography::Impl::StartListening() {
  bool should_start = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!listening) {
      listening = true;
      should_start = true;
    }
  }
  if (should_start) {
    EnsureInitialized();
    StartNativeListening();
  }
}

void SystemTypography::Impl::StopListening() {
  bool should_stop = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (listening) {
      listening = false;
      should_stop = true;
    }
  }
  if (should_stop) {
    StopNativeListening();
  }
}

bool SystemTypography::IsSupported() {
  return Impl::IsNativeSupported();
}

SystemTypography& SystemTypography::GetInstance() {
  static SystemTypography instance;
  return instance;
}

SystemTypography::SystemTypography() : pimpl_(std::make_unique<Impl>(this)) {}

SystemTypography::~SystemTypography() {
  ShutdownEmitter();
  if (pimpl_) {
    pimpl_->StopListening();
  }
}

SystemTypographySnapshot SystemTypography::GetSnapshot() const {
  return pimpl_->GetSnapshot();
}

SystemFontInfo SystemTypography::GetBodyFont() const {
  return pimpl_->GetSnapshot().body_font;
}

ControlSizingMetrics SystemTypography::GetControlSizing(ControlSize size) const {
  return pimpl_->GetControlSizing(size);
}

std::vector<ControlSize> SystemTypography::GetSupportedControlSizes() const {
  return pimpl_->GetSupportedControlSizes();
}

bool SystemTypography::Refresh() {
  return pimpl_->Refresh(true);
}

void SystemTypography::StartEventListening() {
  pimpl_->StartListening();
}

void SystemTypography::StopEventListening() {
  pimpl_->StopListening();
}

}  // namespace nativeapi
