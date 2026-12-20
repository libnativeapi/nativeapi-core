#include "../src/system_typography.h"

#include <algorithm>
#include <atomic>
#include <iostream>
#include <vector>

using nativeapi::ControlSize;
using nativeapi::ControlSizingMetrics;
using nativeapi::SystemFontInfo;
using nativeapi::SystemTypography;
using nativeapi::SystemTypographyChangedEvent;
using nativeapi::SystemTypographySnapshot;

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  check(SystemTypography::IsSupported(), "SystemTypography::IsSupported() is true on desktop");

  SystemTypography& typography = SystemTypography::GetInstance();
  const SystemTypographySnapshot snap = typography.GetSnapshot();
  check(snap.valid, "snapshot is valid");
  check(!snap.body_font.family_name.empty(), "body_font.family_name non-empty");
  check(snap.body_font.size > 0.0, "body_font.size > 0");
  check(snap.body_font.weight >= 100 && snap.body_font.weight <= 900,
        "body_font.weight in [100, 900]");
  check(!snap.label_font.family_name.empty() && snap.label_font.size > 0.0,
        "label_font populated");
  check(!snap.monospace_font.family_name.empty() && snap.monospace_font.size > 0.0,
        "monospace_font populated");
  check(snap.text_scale_factor > 0.0, "text_scale_factor > 0");
  check(snap.display_scale_factor >= 1.0, "display_scale_factor >= 1.0");

  const SystemFontInfo body = typography.GetBodyFont();
  check(body.family_name == snap.body_font.family_name && body.size == snap.body_font.size,
        "GetBodyFont matches snapshot.body_font");

  // Control sizing tiers: monotonic growth from Mini -> Small -> Regular -> Large -> ExtraLarge.
  const ControlSizingMetrics mini = typography.GetControlSizing(ControlSize::Mini);
  const ControlSizingMetrics small = typography.GetControlSizing(ControlSize::Small);
  const ControlSizingMetrics regular = typography.GetControlSizing(ControlSize::Regular);
  const ControlSizingMetrics large = typography.GetControlSizing(ControlSize::Large);
  const ControlSizingMetrics xl = typography.GetControlSizing(ControlSize::ExtraLarge);

  check(mini.control_size == ControlSize::Mini && mini.font_size > 0.0 && mini.standard_height > 0.0,
        "Mini tier positive metrics");
  check(small.control_size == ControlSize::Small && small.font_size >= mini.font_size &&
            small.standard_height >= mini.standard_height,
        "Small >= Mini");
  check(regular.control_size == ControlSize::Regular && regular.is_native_tier &&
            regular.font_size >= small.font_size &&
            regular.standard_height >= small.standard_height,
        "Regular is native and >= Small");
  check(large.control_size == ControlSize::Large && large.font_size >= regular.font_size &&
            large.standard_height >= regular.standard_height,
        "Large >= Regular");
  check(xl.control_size == ControlSize::ExtraLarge && xl.font_size >= large.font_size &&
            xl.standard_height >= large.standard_height,
        "ExtraLarge >= Large");

  const std::vector<ControlSize> supported = typography.GetSupportedControlSizes();
  check(!supported.empty(), "supported control sizes non-empty");
  check(std::find(supported.begin(), supported.end(), ControlSize::Regular) != supported.end(),
        "Regular is in supported control sizes");

#if defined(__APPLE__)
  check(mini.is_native_tier && small.is_native_tier && regular.is_native_tier &&
            large.is_native_tier,
        "macOS reports Mini/Small/Regular/Large as native tiers");
  // Logical font sizes must not be double-scaled by display_scale_factor.
  check(regular.font_size >= 10.0 && regular.font_size <= 24.0,
        "macOS Regular font_size is in logical points without double display scaling");
#endif

  // Listener subscribe/unsubscribe lifecycle + Refresh().
  std::atomic<int> event_count{0};
  const size_t listener_id =
      typography.AddListener<SystemTypographyChangedEvent>([&](const SystemTypographyChangedEvent&) {
        event_count.fetch_add(1);
      });
  check(listener_id != 0, "AddListener returns non-zero id");
  check(typography.Refresh(), "Refresh succeeds while listening");
  // Re-subscribing after removing must be idempotent and stop callbacks cleanly.
  typography.RemoveListener(listener_id);
  check(typography.GetTotalListenerCount() == 0, "listener removed cleanly");
  check(typography.Refresh(), "Refresh succeeds after unsubscribing");
  check(event_count.load() == 0, "no spurious change event when OS settings did not change");

  if (failures == 0) {
    std::cout << "PASS: system_typography_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: system_typography_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
