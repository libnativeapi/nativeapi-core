#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>

#include "../src/window.h"
#include "../src/window_close_dispatch.h"
#include "../src/window_mobile_helpers.h"

namespace {

using namespace nativeapi;
using namespace nativeapi::detail;

void TestKeepScreenOnRegistryLifecycle() {
  int acquire_calls = 0;
  int release_calls = 0;
  bool allow_acquire = true;

  KeepScreenOnRegistry reg(
      [&]() -> bool {
        if (!allow_acquire) return false;
        ++acquire_calls;
        return true;
      },
      [&]() { ++release_calls; });

  // Hidden window requesting keep-screen-on does not acquire yet.
  assert(reg.SetRequested(101, true, false));
  assert(reg.IsRequested(101));
  assert(reg.ActiveCount() == 0);
  assert(!reg.IsAssertionHeld());
  assert(acquire_calls == 0);

  // Showing window transitions 0 -> 1 and acquires.
  reg.SetVisible(101, true);
  assert(reg.ActiveCount() == 1);
  assert(reg.IsAssertionHeld());
  assert(acquire_calls == 1);
  assert(release_calls == 0);

  // Second visible window requesting keep-screen-on increments count without extra acquire.
  assert(reg.SetRequested(202, true, true));
  assert(reg.IsRequested(202));
  assert(reg.ActiveCount() == 2);
  assert(acquire_calls == 1);
  assert(release_calls == 0);

  // Hiding first window decrements to 1; assertion remains held.
  reg.SetVisible(101, false);
  assert(reg.ActiveCount() == 1);
  assert(reg.IsAssertionHeld());
  assert(release_calls == 0);

  // Unregistering (closing/destroying) second window transitions 1 -> 0 and releases!
  reg.Unregister(202);
  assert(!reg.IsRequested(202));
  assert(reg.ActiveCount() == 0);
  assert(!reg.IsAssertionHeld());
  assert(release_calls == 1);

  // Showing first window again re-acquires since it still has requested == true.
  reg.SetVisible(101, true);
  assert(reg.ActiveCount() == 1);
  assert(reg.IsAssertionHeld());
  assert(acquire_calls == 2);

  // Clearing request releases immediately.
  assert(reg.SetRequested(101, false, true));
  assert(!reg.IsRequested(101));
  assert(reg.ActiveCount() == 0);
  assert(!reg.IsAssertionHeld());
  assert(release_calls == 2);

  // Failed acquire rolls back requested state cleanly.
  allow_acquire = false;
  assert(!reg.SetRequested(303, true, true));
  assert(!reg.IsRequested(303));
  assert(reg.ActiveCount() == 0);
  assert(!reg.IsAssertionHeld());

  // Key 0 is always rejected.
  allow_acquire = true;
  assert(!reg.SetRequested(0, true, true));
  assert(!reg.IsRequested(0));
}

void TestLuminanceNormalization() {
  double out = 0.0;
  assert(NormalizeScreenLuminance(0.5, out) && std::abs(out - 0.5) < 1e-9);
  assert(NormalizeScreenLuminance(0.0, out) && std::abs(out - 0.0) < 1e-9);
  assert(NormalizeScreenLuminance(1.0, out) && std::abs(out - 1.0) < 1e-9);
  assert(NormalizeScreenLuminance(2.5, out) && std::abs(out - 1.0) < 1e-9);
  assert(NormalizeScreenLuminance(-0.1, out) && std::abs(out - (-1.0)) < 1e-9);
  assert(NormalizeScreenLuminance(-1.0, out) && std::abs(out - (-1.0)) < 1e-9);
  assert(!NormalizeScreenLuminance(std::numeric_limits<double>::quiet_NaN(), out));
  assert(!NormalizeScreenLuminance(std::numeric_limits<double>::infinity(), out));
  assert(!NormalizeScreenLuminance(-std::numeric_limits<double>::infinity(), out));
}

void TestKeyboardBottomInsetMath() {
  const Rectangle phone_window{0.0, 0.0, 390.0, 844.0};

  // Standard portrait keyboard covering bottom 336pt.
  EdgeInsets kb = ComputeKeyboardBottomInset(phone_window, {0.0, 508.0, 390.0, 336.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 336.0, 0.0}));

  // Dismissed keyboard slid below window bottom.
  kb = ComputeKeyboardBottomInset(phone_window, {0.0, 844.0, 390.0, 336.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 0.0, 0.0}));

  // Split-screen right window where keyboard is only on left half -> no horizontal overlap.
  const Rectangle right_window{500.0, 0.0, 500.0, 800.0};
  kb = ComputeKeyboardBottomInset(right_window, {0.0, 500.0, 480.0, 300.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 0.0, 0.0}));

  // Keyboard partially overlapping split-screen window bottom.
  kb = ComputeKeyboardBottomInset(right_window, {450.0, 620.0, 550.0, 250.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 180.0, 0.0}));

  // Degenerate / NaN rects yield zeros.
  kb = ComputeKeyboardBottomInset(phone_window, {0.0, 500.0, 0.0, 300.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 0.0, 0.0}));
  kb = ComputeKeyboardBottomInset(
      phone_window, {0.0, std::numeric_limits<double>::quiet_NaN(), 390.0, 300.0});
  assert(EdgeInsetsAlmostEqual(kb, {0.0, 0.0, 0.0, 0.0}));
}

void TestInsetsScalingAndMerging() {
  // 3x display density (e.g. 132px status bar, 102px gesture bar).
  EdgeInsets system_bar = ScaleEdgeInsets(132.0, 0.0, 102.0, 0.0, 3.0);
  assert(EdgeInsetsAlmostEqual(system_bar, {44.0, 0.0, 34.0, 0.0}));

  EdgeInsets cutout = ScaleEdgeInsets(162.0, 0.0, 0.0, 24.0, 3.0);
  EdgeInsets merged = MergeMaxEdgeInsets(system_bar, cutout);
  assert(EdgeInsetsAlmostEqual(merged, {54.0, 0.0, 34.0, 8.0}));

  // Negative & NaN inputs sanitize to 0, non-positive scale falls back to 1.0.
  EdgeInsets bad =
      ScaleEdgeInsets(-10.0, std::numeric_limits<double>::quiet_NaN(), 20.0, 0.0, 0.0);
  assert(EdgeInsetsAlmostEqual(bad, {0.0, 0.0, 20.0, 0.0}));
}

void TestOrientationMappings() {
  const WindowOrientation all[] = {
      WindowOrientation::Unspecified,      WindowOrientation::Portrait,
      WindowOrientation::Landscape,        WindowOrientation::PortraitInverted,
      WindowOrientation::LandscapeInverted, WindowOrientation::Sensor,
      WindowOrientation::SensorLandscape,  WindowOrientation::UserLocked,
  };
  for (WindowOrientation orient : all) {
    assert(IsValidWindowOrientation(orient));

    int android_val = -999;
    assert(WindowOrientationToAndroidScreenOrientation(orient, android_val));
    assert(AndroidScreenOrientationToWindowOrientation(android_val) == orient);

    int32_t ohos_val = -999;
    assert(WindowOrientationToOhosOrientation(orient, ohos_val));
    assert(OhosOrientationToWindowOrientation(ohos_val) == orient);
  }

  // Verify exact OpenHarmony @ohos.window.Orientation constants (LOCKED = 11,
  // AUTO_ROTATION_UNSPECIFIED = 12).
  int32_t ohos_locked = -1;
  assert(WindowOrientationToOhosOrientation(WindowOrientation::UserLocked, ohos_locked));
  assert(ohos_locked == 11);
  assert(OhosOrientationToWindowOrientation(11) == WindowOrientation::UserLocked);
  assert(OhosOrientationToWindowOrientation(12) == WindowOrientation::Sensor);

  int android_invalid = 0;
  int32_t ohos_invalid = 0;
  auto bad_orient = static_cast<WindowOrientation>(99);
  assert(!IsValidWindowOrientation(bad_orient));
  assert(!WindowOrientationToAndroidScreenOrientation(bad_orient, android_invalid));
  assert(!WindowOrientationToOhosOrientation(bad_orient, ohos_invalid));

  assert(IsValidBrightness(Brightness::System));
  assert(IsValidBrightness(Brightness::Light));
  assert(IsValidBrightness(Brightness::Dark));
  assert(!IsValidBrightness(static_cast<Brightness>(42)));
}

void TestSafeAreaEventPayloadAndDispatch() {
  const EdgeInsets safe{47.0, 0.0, 34.0, 0.0};
  const EdgeInsets kb{0.0, 0.0, 312.0, 0.0};
  WindowSafeAreaInsetsChangedEvent ev(77, safe, kb);
  assert(ev.GetWindowId() == 77);
  assert(ev.GetTypeName() == "WindowSafeAreaInsetsChangedEvent");
  assert(EdgeInsetsAlmostEqual(ev.GetSafeAreaInsets(), safe));
  assert(EdgeInsetsAlmostEqual(ev.GetKeyboardInsets(), kb));

  // Verify WindowCloseState routes WindowSafeAreaInsetsChangedEvent to subscribers.
  auto state = WindowCloseState::Create(
      77,
      [](std::function<void()> fn) {
        fn();
        return true;
      },
      [] { return true; });
  bool received = false;
  EdgeInsets got_safe{};
  EdgeInsets got_kb{};
  auto reg = state->Subscribe([&](const WindowEvent& e) {
    if (const auto* inset_ev = dynamic_cast<const WindowSafeAreaInsetsChangedEvent*>(&e)) {
      received = true;
      got_safe = inset_ev->GetSafeAreaInsets();
      got_kb = inset_ev->GetKeyboardInsets();
    }
  });
  EmitObservedWindowEvent(ev);
  assert(received);
  assert(EdgeInsetsAlmostEqual(got_safe, safe));
  assert(EdgeInsetsAlmostEqual(got_kb, kb));
  reg.reset();
}

}  // namespace

int main() {
  TestKeepScreenOnRegistryLifecycle();
  TestLuminanceNormalization();
  TestKeyboardBottomInsetMath();
  TestInsetsScalingAndMerging();
  TestOrientationMappings();
  TestSafeAreaEventPayloadAndDispatch();
  std::cout << "window_mobile_test passed" << std::endl;
  return 0;
}
