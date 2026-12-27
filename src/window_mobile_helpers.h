#pragma once

// Private cross-platform helpers for mobile window policies (safe-area/keyboard
// inset arithmetic, keep-screen-on reference counting, orientation mapping, and
// screen luminance validation). Never included in API_HEADERS or the C ABI.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>

#include "foundation/geometry.h"
#include "window.h"

namespace nativeapi::detail {

// Reference-counted keep-screen-on coordinator shared across visible windows.
// A window holds an active display-sleep assertion iff both requested == true
// and visible == true. Transitions 0 -> 1 invoke acquire_fn; transitions 1 -> 0
// invoke release_fn. Hiding or unregistering (closing/destroying) a window
// immediately drops its active contribution so no wake lock ever leaks.
class KeepScreenOnRegistry {
 public:
  using AcquireFn = std::function<bool()>;
  using ReleaseFn = std::function<void()>;

  KeepScreenOnRegistry(AcquireFn acquire_fn, ReleaseFn release_fn)
      : acquire_(std::move(acquire_fn)), release_(std::move(release_fn)) {}

  bool SetRequested(uintptr_t key, bool requested, bool is_visible) {
    if (key == 0)
      return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    const bool was_active = (it != entries_.end()) && it->second.IsActive();

    if (!requested) {
      if (it == entries_.end())
        return true;
      it->second.requested = false;
      it->second.visible = is_visible;
      if (was_active) {
        DecrementActiveLocked();
      }
      entries_.erase(it);
      return true;
    }

    Entry& entry = entries_[key];
    const bool prev_requested = entry.requested;
    const bool prev_visible = entry.visible;
    entry.requested = true;
    entry.visible = is_visible;
    const bool now_active = entry.IsActive();

    if (!was_active && now_active) {
      if (!IncrementActiveLocked()) {
        // Roll back on acquisition failure.
        entry.requested = prev_requested;
        entry.visible = prev_visible;
        if (!entry.requested) {
          entries_.erase(key);
        }
        return false;
      }
    } else if (was_active && !now_active) {
      DecrementActiveLocked();
    }
    return true;
  }

  bool IsRequested(uintptr_t key) const {
    if (key == 0)
      return false;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    return it != entries_.end() && it->second.requested;
  }

  void SetVisible(uintptr_t key, bool visible) {
    if (key == 0)
      return;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end())
      return;
    const bool was_active = it->second.IsActive();
    it->second.visible = visible;
    const bool now_active = it->second.IsActive();
    if (!was_active && now_active) {
      (void)IncrementActiveLocked();
    } else if (was_active && !now_active) {
      DecrementActiveLocked();
    }
  }

  void Unregister(uintptr_t key) {
    if (key == 0)
      return;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(key);
    if (it == entries_.end())
      return;
    const bool was_active = it->second.IsActive();
    entries_.erase(it);
    if (was_active) {
      DecrementActiveLocked();
    }
  }

  size_t ActiveCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_count_;
  }

  bool IsAssertionHeld() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return assertion_held_;
  }

 private:
  struct Entry {
    bool requested = false;
    bool visible = false;
    bool IsActive() const { return requested && visible; }
  };

  bool IncrementActiveLocked() {
    if (active_count_ == 0) {
      if (acquire_ && !acquire_())
        return false;
      assertion_held_ = true;
    }
    ++active_count_;
    return true;
  }

  void DecrementActiveLocked() {
    if (active_count_ == 0)
      return;
    --active_count_;
    if (active_count_ == 0 && assertion_held_) {
      assertion_held_ = false;
      if (release_)
        release_();
    }
  }

  AcquireFn acquire_;
  ReleaseFn release_;
  mutable std::mutex mutex_;
  std::unordered_map<uintptr_t, Entry> entries_;
  size_t active_count_ = 0;
  bool assertion_held_ = false;
};

// Validates and normalizes a screen luminance value.
// Returns false for NaN / +/-Inf. Negative values normalize to -1.0 (restore
// system auto-brightness); non-negative values clamp to [0.0, 1.0].
inline bool NormalizeScreenLuminance(double luminance, double& out_normalized) {
  if (!std::isfinite(luminance))
    return false;
  if (luminance < 0.0) {
    out_normalized = -1.0;
    return true;
  }
  out_normalized = std::clamp(luminance, 0.0, 1.0);
  return true;
}

// Computes the bottom software-keyboard occlusion inset for a window given both
// rectangles in the same coordinate space (origin top-left, y downward).
inline EdgeInsets ComputeKeyboardBottomInset(Rectangle window_frame, Rectangle keyboard_frame) {
  if (!std::isfinite(window_frame.x) || !std::isfinite(window_frame.y) ||
      !std::isfinite(window_frame.width) || !std::isfinite(window_frame.height) ||
      !std::isfinite(keyboard_frame.x) || !std::isfinite(keyboard_frame.y) ||
      !std::isfinite(keyboard_frame.width) || !std::isfinite(keyboard_frame.height) ||
      window_frame.width <= 0.0 || window_frame.height <= 0.0 || keyboard_frame.width <= 0.0 ||
      keyboard_frame.height <= 0.0) {
    return {0.0, 0.0, 0.0, 0.0};
  }

  const double win_left = window_frame.x;
  const double win_right = window_frame.x + window_frame.width;
  const double win_top = window_frame.y;
  const double win_bottom = window_frame.y + window_frame.height;

  const double kb_left = keyboard_frame.x;
  const double kb_right = keyboard_frame.x + keyboard_frame.width;
  const double kb_top = keyboard_frame.y;
  const double kb_bottom = keyboard_frame.y + keyboard_frame.height;

  if (win_right <= kb_left || kb_right <= win_left || win_bottom <= kb_top ||
      kb_bottom <= win_top) {
    return {0.0, 0.0, 0.0, 0.0};
  }

  const double overlap_top = (std::max)(win_top, kb_top);
  const double bottom_inset = std::clamp(win_bottom - overlap_top, 0.0, window_frame.height);
  return {0.0, 0.0, bottom_inset, 0.0};
}

// Converts physical pixel insets into logical points/dp/vp, clamping negatives
// and non-finite inputs to 0.0.
inline EdgeInsets ScaleEdgeInsets(double top,
                                  double right,
                                  double bottom,
                                  double left,
                                  double scale) {
  const double divisor = (std::isfinite(scale) && scale > 0.0) ? scale : 1.0;
  auto sanitize = [divisor](double value) -> double {
    if (!std::isfinite(value) || value <= 0.0)
      return 0.0;
    return value / divisor;
  };
  return {sanitize(top), sanitize(right), sanitize(bottom), sanitize(left)};
}

inline EdgeInsets MergeMaxEdgeInsets(EdgeInsets a, EdgeInsets b) {
  return {(std::max)(a.top, b.top), (std::max)(a.right, b.right), (std::max)(a.bottom, b.bottom),
          (std::max)(a.left, b.left)};
}

inline bool EdgeInsetsAlmostEqual(EdgeInsets a, EdgeInsets b, double eps = 0.01) {
  return std::abs(a.top - b.top) <= eps && std::abs(a.right - b.right) <= eps &&
         std::abs(a.bottom - b.bottom) <= eps && std::abs(a.left - b.left) <= eps;
}

inline bool IsValidWindowOrientation(WindowOrientation orientation) {
  switch (orientation) {
    case WindowOrientation::Unspecified:
    case WindowOrientation::Portrait:
    case WindowOrientation::Landscape:
    case WindowOrientation::PortraitInverted:
    case WindowOrientation::LandscapeInverted:
    case WindowOrientation::Sensor:
    case WindowOrientation::SensorLandscape:
    case WindowOrientation::UserLocked:
      return true;
    default:
      return false;
  }
}

inline bool IsValidBrightness(Brightness brightness) {
  switch (brightness) {
    case Brightness::System:
    case Brightness::Light:
    case Brightness::Dark:
      return true;
    default:
      return false;
  }
}

// Android ActivityInfo.SCREEN_ORIENTATION_* constants.
// Returns true and writes out_android_value for valid WindowOrientation values.
inline bool WindowOrientationToAndroidScreenOrientation(WindowOrientation orientation,
                                                        int& out_android_value) {
  switch (orientation) {
    case WindowOrientation::Unspecified:
      out_android_value = -1;  // SCREEN_ORIENTATION_UNSPECIFIED
      return true;
    case WindowOrientation::Portrait:
      out_android_value = 1;  // SCREEN_ORIENTATION_PORTRAIT
      return true;
    case WindowOrientation::Landscape:
      out_android_value = 0;  // SCREEN_ORIENTATION_LANDSCAPE
      return true;
    case WindowOrientation::PortraitInverted:
      out_android_value = 9;  // SCREEN_ORIENTATION_REVERSE_PORTRAIT
      return true;
    case WindowOrientation::LandscapeInverted:
      out_android_value = 8;  // SCREEN_ORIENTATION_REVERSE_LANDSCAPE
      return true;
    case WindowOrientation::Sensor:
      out_android_value = 4;  // SCREEN_ORIENTATION_SENSOR
      return true;
    case WindowOrientation::SensorLandscape:
      out_android_value = 6;  // SCREEN_ORIENTATION_SENSOR_LANDSCAPE
      return true;
    case WindowOrientation::UserLocked:
      out_android_value = 14;  // SCREEN_ORIENTATION_LOCKED
      return true;
    default:
      return false;
  }
}

inline WindowOrientation AndroidScreenOrientationToWindowOrientation(int android_value) {
  switch (android_value) {
    case 1:   // SCREEN_ORIENTATION_PORTRAIT
    case 7:   // SCREEN_ORIENTATION_SENSOR_PORTRAIT
    case 12:  // SCREEN_ORIENTATION_USER_PORTRAIT
      return WindowOrientation::Portrait;
    case 0:   // SCREEN_ORIENTATION_LANDSCAPE
    case 11:  // SCREEN_ORIENTATION_USER_LANDSCAPE
      return WindowOrientation::Landscape;
    case 9:  // SCREEN_ORIENTATION_REVERSE_PORTRAIT
      return WindowOrientation::PortraitInverted;
    case 8:  // SCREEN_ORIENTATION_REVERSE_LANDSCAPE
      return WindowOrientation::LandscapeInverted;
    case 4:   // SCREEN_ORIENTATION_SENSOR
    case 10:  // SCREEN_ORIENTATION_FULL_SENSOR
    case 13:  // SCREEN_ORIENTATION_FULL_USER
      return WindowOrientation::Sensor;
    case 6:  // SCREEN_ORIENTATION_SENSOR_LANDSCAPE
      return WindowOrientation::SensorLandscape;
    case 14:  // SCREEN_ORIENTATION_LOCKED
      return WindowOrientation::UserLocked;
    case -1:  // SCREEN_ORIENTATION_UNSPECIFIED
    default:
      return WindowOrientation::Unspecified;
  }
}

// OpenHarmony @ohos.window.Orientation enum values.
inline bool WindowOrientationToOhosOrientation(WindowOrientation orientation,
                                               int32_t& out_ohos_value) {
  switch (orientation) {
    case WindowOrientation::Unspecified:
      out_ohos_value = 0;  // UNSPECIFIED
      return true;
    case WindowOrientation::Portrait:
      out_ohos_value = 1;  // PORTRAIT
      return true;
    case WindowOrientation::Landscape:
      out_ohos_value = 2;  // LANDSCAPE
      return true;
    case WindowOrientation::PortraitInverted:
      out_ohos_value = 3;  // PORTRAIT_INVERTED
      return true;
    case WindowOrientation::LandscapeInverted:
      out_ohos_value = 4;  // LANDSCAPE_INVERTED
      return true;
    case WindowOrientation::Sensor:
      out_ohos_value = 5;  // AUTO_ROTATION
      return true;
    case WindowOrientation::SensorLandscape:
      out_ohos_value = 6;  // AUTO_ROTATION_LANDSCAPE
      return true;
    case WindowOrientation::UserLocked:
      out_ohos_value = 11;  // LOCKED
      return true;
    default:
      return false;
  }
}

inline WindowOrientation OhosOrientationToWindowOrientation(int32_t ohos_value) {
  switch (ohos_value) {
    case 1:  // PORTRAIT
      return WindowOrientation::Portrait;
    case 2:  // LANDSCAPE
      return WindowOrientation::Landscape;
    case 3:  // PORTRAIT_INVERTED
      return WindowOrientation::PortraitInverted;
    case 4:  // LANDSCAPE_INVERTED
      return WindowOrientation::LandscapeInverted;
    case 5:   // AUTO_ROTATION
    case 8:   // AUTO_ROTATION_RESTRICTED
    case 12:  // AUTO_ROTATION_UNSPECIFIED
      return WindowOrientation::Sensor;
    case 6:  // AUTO_ROTATION_LANDSCAPE
    case 9:  // AUTO_ROTATION_LANDSCAPE_RESTRICTED
      return WindowOrientation::SensorLandscape;
    case 11:  // LOCKED
      return WindowOrientation::UserLocked;
    case 0:  // UNSPECIFIED
    default:
      return WindowOrientation::Unspecified;
  }
}

}  // namespace nativeapi::detail
