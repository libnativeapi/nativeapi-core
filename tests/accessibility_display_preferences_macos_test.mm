#import <Cocoa/Cocoa.h>

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "../src/accessibility_manager.h"
#include "../src/capi/accessibility_manager_c.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* description) {
  if (!condition) {
    std::cerr << "FAIL: " << description << "\n";
    ++g_failures;
  }
}

void PumpMainLoop(double seconds) {
  [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

}  // namespace

int main() {
  @autoreleasepool {
    NSApplication* app = [NSApplication sharedApplication];
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto& manager = nativeapi::AccessibilityManager::GetInstance();

    Check(nativeapi::AccessibilityManager::IsDisplayPreferencesSupported(),
          "IsDisplayPreferencesSupported returns true on macOS");
    Check(native_accessibility_manager_is_display_preferences_supported(),
          "C API is_display_preferences_supported returns true on macOS");

    // Verify snapshot matches NSWorkspace and distinguishes Disabled vs Unavailable.
    NSWorkspace* ws = [NSWorkspace sharedWorkspace];
    auto expected_contrast = ws.accessibilityDisplayShouldIncreaseContrast
                                 ? nativeapi::AccessibilityPreferenceState::Enabled
                                 : nativeapi::AccessibilityPreferenceState::Disabled;
    auto expected_transparency = ws.accessibilityDisplayShouldReduceTransparency
                                     ? nativeapi::AccessibilityPreferenceState::Enabled
                                     : nativeapi::AccessibilityPreferenceState::Disabled;
    auto expected_motion = ws.accessibilityDisplayShouldReduceMotion
                               ? nativeapi::AccessibilityPreferenceState::Enabled
                               : nativeapi::AccessibilityPreferenceState::Disabled;

    auto prefs = manager.GetDisplayPreferences();
    Check(prefs.increase_contrast == expected_contrast,
          "increase_contrast matches NSWorkspace");
    Check(prefs.reduce_transparency == expected_transparency,
          "reduce_transparency matches NSWorkspace");
    Check(prefs.reduce_motion == expected_motion,
          "reduce_motion matches NSWorkspace");
    Check(!prefs.has_text_scale && std::fabs(prefs.text_scale) < 1e-9,
          "macOS reports text_scale as unavailable (has_text_scale=false, text_scale=0.0)");

    auto c_prefs = native_accessibility_manager_get_display_preferences();
    Check(c_prefs.increase_contrast ==
              to_c_accessibility_preference_state(prefs.increase_contrast),
          "C API increase_contrast matches C++");
    Check(c_prefs.reduce_transparency ==
              to_c_accessibility_preference_state(prefs.reduce_transparency),
          "C API reduce_transparency matches C++");
    Check(c_prefs.reduce_motion ==
              to_c_accessibility_preference_state(prefs.reduce_motion),
          "C API reduce_motion matches C++");
    Check(c_prefs.has_text_scale == prefs.has_text_scale,
          "C API has_text_scale matches C++");

    // Verify multi-observer subscription, main-thread delivery, registration order,
    // and independent unsubscription.
    std::vector<std::string> order;
    bool all_main_thread = true;
    nativeapi::AccessibilityDisplayPreferences received_a;

    size_t id_a = manager.AddListener<nativeapi::AccessibilityDisplayPreferencesChangedEvent>(
        [&](const nativeapi::AccessibilityDisplayPreferencesChangedEvent& event) {
          if (![NSThread isMainThread]) {
            all_main_thread = false;
          }
          order.push_back("A");
          received_a = event.GetPreferences();
        });
    size_t id_b = manager.AddListener<nativeapi::AccessibilityDisplayPreferencesChangedEvent>(
        [&](const nativeapi::AccessibilityDisplayPreferencesChangedEvent& /*event*/) {
          if (![NSThread isMainThread]) {
            all_main_thread = false;
          }
          order.push_back("B");
        });

    struct CCallbackState {
      int count = 0;
      bool on_main = true;
    } c_state;
    auto c_listener_id = native_accessibility_manager_add_listener(
        [](const native_accessibility_event_t* event, void* user_data) {
          auto* state = static_cast<CCallbackState*>(user_data);
          if (event &&
              event->type == NATIVE_ACCESSIBILITY_EVENT_TYPE_DISPLAY_PREFERENCES_CHANGED) {
            ++state->count;
            if (![NSThread isMainThread]) {
              state->on_main = false;
            }
          }
        },
        &c_state, nullptr);
    Check(c_listener_id != NATIVE_INVALID_LISTENER_ID,
          "C API add_listener returns valid listener id");

    // Simulate system display accessibility preference change notification.
    [[ws notificationCenter]
        postNotificationName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                      object:ws];
    PumpMainLoop(0.05);

    Check(order.size() == 2 && order[0] == "A" && order[1] == "B",
          "Listeners notified in registration order [A, B]");
    Check(all_main_thread && c_state.on_main,
          "Notifications delivered on the main thread");
    Check(received_a.increase_contrast == expected_contrast &&
              received_a.reduce_transparency == expected_transparency &&
              received_a.reduce_motion == expected_motion && !received_a.has_text_scale,
          "Event payload carries accurate preferences snapshot");
    Check(c_state.count == 1, "C API listener received one notification");

    // Unsubscribe A independently; B and C API listener should still fire.
    order.clear();
    Check(manager.RemoveListener(id_a), "RemoveListener(id_a) succeeds");
    [[ws notificationCenter]
        postNotificationName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                      object:ws];
    PumpMainLoop(0.05);

    Check(order.size() == 1 && order[0] == "B",
          "After removing A, only B receives notification");
    Check(c_state.count == 2, "C API listener still receives notification");

    // Unsubscribe remaining listeners; no further callbacks should run.
    order.clear();
    Check(manager.RemoveListener(id_b), "RemoveListener(id_b) succeeds");
    Check(native_accessibility_manager_remove_listener(c_listener_id),
          "C API remove_listener succeeds");
    [[ws notificationCenter]
        postNotificationName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                      object:ws];
    PumpMainLoop(0.05);

    Check(order.empty(), "No C++ listeners fire after all removed");
    Check(c_state.count == 2, "C API listener does not fire after removal");
  }

  return g_failures == 0 ? 0 : 1;
}
