#include "../src/application.h"
#include "../src/foundation/dispatcher.h"
#include "../src/system_colors.h"
#include "../src/window.h"

#include <atomic>
#include <iostream>
#include <memory>
#include <vector>

using nativeapi::Application;
using nativeapi::Brightness;
using nativeapi::Color;
using nativeapi::IdAllocator;
using nativeapi::RunMainThreadLoopFor;
using nativeapi::SystemColorBackend;
using nativeapi::SystemColorChangeReason;
using nativeapi::SystemColorEntry;
using nativeapi::SystemColorRole;
using nativeapi::SystemColorSource;
using nativeapi::SystemColorSpace;
using nativeapi::SystemColors;
using nativeapi::SystemColorsChangedEvent;
using nativeapi::SystemColorsSnapshot;
using nativeapi::Window;
using nativeapi::WindowId;

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

double Luminance(Color c) {
  return (0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) / 255.0;
}

bool ColorsEqual(Color a, Color b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

void CheckAllRolesConsistent(const SystemColorsSnapshot& snap, const char* label) {
  static constexpr SystemColorRole kAllRoles[] = {
      SystemColorRole::PrimaryText,
      SystemColorRole::SecondaryText,
      SystemColorRole::DisabledText,
      SystemColorRole::WindowBackground,
      SystemColorRole::ControlBackground,
      SystemColorRole::Separator,
      SystemColorRole::Accent,
      SystemColorRole::SelectedBackground,
      SystemColorRole::SelectedText,
      SystemColorRole::UnfocusedSelectedBackground,
      SystemColorRole::UnfocusedSelectedText,
      SystemColorRole::FocusRing,
  };
  for (SystemColorRole role : kAllRoles) {
    const SystemColorEntry entry = snap.GetColor(role);
    if (entry.available) {
      if (entry.source == SystemColorSource::Missing) {
        std::cerr << "FAIL: [" << label << "] available role has Missing source" << std::endl;
        ++g_failures;
      }
    } else {
      if (entry.source != SystemColorSource::Missing ||
          !ColorsEqual(entry.color, Color::Transparent)) {
        std::cerr << "FAIL: [" << label << "] unavailable role not marked Missing/Transparent"
                  << std::endl;
        ++g_failures;
      }
    }
  }
}

void VerifyBackendPair(SystemColors& colors,
                       const std::shared_ptr<Window>& win_a,
                       const std::shared_ptr<Window>& win_b,
                       SystemColorBackend backend,
                       const char* label) {
  auto& app = Application::GetInstance();

  // Independent per-window overrides: A = Light, B = Dark.
  Check(win_a->SetBrightness(Brightness::Light), "win_a SetBrightness(Light)");
  Check(win_b->SetBrightness(Brightness::Dark), "win_b SetBrightness(Dark)");

  const SystemColorsSnapshot snap_a_light = colors.GetWindowSnapshot(win_a, backend);
  const SystemColorsSnapshot snap_b_dark = colors.GetWindowSnapshot(win_b, backend);

  Check(snap_a_light.valid, "snap_a_light valid");
  Check(snap_b_dark.valid, "snap_b_dark valid");
  Check(snap_a_light.window_id == win_a->GetId(), "snap_a_light window_id matches win_a");
  Check(snap_b_dark.window_id == win_b->GetId(), "snap_b_dark window_id matches win_b");
  Check(snap_a_light.color_space == SystemColorSpace::SRGB, "snap_a_light SRGB");
  Check(snap_b_dark.color_space == SystemColorSpace::SRGB, "snap_b_dark SRGB");
  Check(snap_a_light.effective_brightness == Brightness::Light,
        "snap_a_light effective_brightness is Light");
  Check(snap_b_dark.effective_brightness == Brightness::Dark,
        "snap_b_dark effective_brightness is Dark");
  if (backend != SystemColorBackend::Auto) {
    Check(snap_a_light.backend == backend, "snap_a_light backend matches requested");
    Check(snap_b_dark.backend == backend, "snap_b_dark backend matches requested");
  }

  CheckAllRolesConsistent(snap_a_light, label);
  CheckAllRolesConsistent(snap_b_dark, label);

  // Core semantic roles must be available on all desktop backends.
  Check(snap_a_light.primary_text.available && snap_b_dark.primary_text.available,
        "primary_text available in Light and Dark");
  Check(snap_a_light.secondary_text.available && snap_b_dark.secondary_text.available,
        "secondary_text available in Light and Dark");
  Check(snap_a_light.disabled_text.available && snap_b_dark.disabled_text.available,
        "disabled_text available in Light and Dark");
  Check(snap_a_light.window_background.available && snap_b_dark.window_background.available,
        "window_background available in Light and Dark");
  Check(snap_a_light.control_background.available && snap_b_dark.control_background.available,
        "control_background available in Light and Dark");
  Check(snap_a_light.separator.available && snap_b_dark.separator.available,
        "separator available in Light and Dark");
  Check(snap_a_light.accent.available && snap_b_dark.accent.available,
        "accent available in Light and Dark");
  Check(snap_a_light.selected_background.available && snap_b_dark.selected_background.available,
        "selected_background available in Light and Dark");
  Check(snap_a_light.selected_text.available && snap_b_dark.selected_text.available,
        "selected_text available in Light and Dark");
  Check(snap_a_light.unfocused_selected_background.available &&
            snap_b_dark.unfocused_selected_background.available,
        "unfocused_selected_background available in Light and Dark");
  Check(snap_a_light.unfocused_selected_text.available &&
            snap_b_dark.unfocused_selected_text.available,
        "unfocused_selected_text available in Light and Dark");
  Check(snap_a_light.focus_ring.available && snap_b_dark.focus_ring.available,
        "focus_ring available in Light and Dark");

  // When both snapshots resolved native per-window appearance (non-high-contrast),
  // Light and Dark must differ in background/text polarity.
  if (!snap_a_light.high_contrast && snap_a_light.per_window_appearance_supported &&
      snap_b_dark.per_window_appearance_supported) {
    Check(Luminance(snap_a_light.window_background.color) >
              Luminance(snap_b_dark.window_background.color),
          "Light window_background is lighter than Dark window_background");
    Check(Luminance(snap_a_light.primary_text.color) < Luminance(snap_b_dark.primary_text.color),
          "Light primary_text is darker than Dark primary_text");
  }

  // Application-level Dark override must NOT overwrite win_a's Light override.
  Check(app.SetBrightness(Brightness::Dark), "Application::SetBrightness(Dark)");
  const SystemColorsSnapshot snap_a_under_app_dark = colors.GetWindowSnapshot(win_a, backend);
  Check(snap_a_under_app_dark.valid &&
            snap_a_under_app_dark.effective_brightness == Brightness::Light,
        "win_a Light override takes precedence over Application Dark");

  // Clearing win_a's override causes win_a to inherit Application Dark.
  Check(win_a->SetBrightness(Brightness::System), "win_a SetBrightness(System) clears override");
  const SystemColorsSnapshot snap_a_cleared = colors.GetWindowSnapshot(win_a, backend);
  Check(snap_a_cleared.valid && snap_a_cleared.effective_brightness == Brightness::Dark,
        "win_a inherits Application Dark after clearing override");

  // Switching Application to Light updates win_a while win_b keeps Dark override.
  Check(app.SetBrightness(Brightness::Light), "Application::SetBrightness(Light)");
  const SystemColorsSnapshot snap_a_app_light = colors.GetWindowSnapshot(win_a, backend);
  const SystemColorsSnapshot snap_b_still_dark = colors.GetWindowSnapshot(win_b, backend);
  Check(snap_a_app_light.valid && snap_a_app_light.effective_brightness == Brightness::Light,
        "win_a follows Application Light");
  Check(snap_b_still_dark.valid && snap_b_still_dark.effective_brightness == Brightness::Dark,
        "win_b Dark override takes precedence over Application Light");

  // Restore defaults.
  Check(app.SetBrightness(Brightness::System), "Application::SetBrightness(System)");
  Check(win_b->SetBrightness(Brightness::System), "win_b SetBrightness(System)");
}

}  // namespace

int main() {
  nativeapi::SetMainThread();
  // Initialize application context (required for GTK / Win32 COM / AppKit).
  auto& app = Application::GetInstance();
  (void)app;

  if (!SystemColors::IsSupported()) {
#if defined(__linux__)
    // Headless Linux without DISPLAY/WAYLAND_DISPLAY skips cleanly.
    std::cout << "SKIP: SystemColors unsupported in headless environment" << std::endl;
    return 77;
#else
    Check(false, "SystemColors::IsSupported() must be true on desktop");
    return 1;
#endif
  }

  Check(SystemColors::IsBackendSupported(SystemColorBackend::Auto), "Auto backend supported");
  Check(SystemColors::IsBackendSupported(SystemColorBackend::Native), "Native backend supported");
#if defined(NATIVEAPI_TEST_WINUI3)
  Check(SystemColors::IsBackendSupported(SystemColorBackend::WinUI3),
        "WinUI3 backend supported when NATIVEAPI_ENABLE_WINUI3 is active");
#else
  Check(!SystemColors::IsBackendSupported(SystemColorBackend::WinUI3),
        "WinUI3 backend reported unsupported when not enabled");
#endif

  SystemColors& colors = SystemColors::GetInstance();

  // System snapshot checks.
  const SystemColorsSnapshot sys_snap = colors.GetSystemSnapshot(SystemColorBackend::Native);
  Check(sys_snap.valid, "GetSystemSnapshot(Native) is valid");
  Check(sys_snap.window_id == IdAllocator::kInvalidId, "system snapshot window_id is 0");
  Check(!sys_snap.window_active, "system snapshot window_active is false");
  Check(sys_snap.color_space == SystemColorSpace::SRGB, "system snapshot color_space is SRGB");
  Check(sys_snap.effective_brightness == Brightness::Light ||
            sys_snap.effective_brightness == Brightness::Dark,
        "system snapshot effective_brightness is resolved Light or Dark");
  CheckAllRolesConsistent(sys_snap, "system-native");

  const SystemColorEntry sys_primary =
      colors.GetSystemColor(SystemColorRole::PrimaryText, SystemColorBackend::Native);
  Check(sys_primary.available == sys_snap.primary_text.available &&
            ColorsEqual(sys_primary.color, sys_snap.primary_text.color),
        "GetSystemColor matches GetSystemSnapshot");

  // Null window must return invalid snapshot with Missing entries.
  const SystemColorsSnapshot null_snap = colors.GetWindowSnapshot(nullptr);
  Check(!null_snap.valid, "GetWindowSnapshot(nullptr) returns invalid snapshot");
  Check(!null_snap.primary_text.available &&
            null_snap.primary_text.source == SystemColorSource::Missing,
        "null window entry is Missing");
  Check(!colors.ObserveWindow(nullptr), "ObserveWindow(nullptr) returns false");

  // Create two windows for per-window override & isolation checks.
  auto win_a = std::make_shared<Window>();
  auto win_b = std::make_shared<Window>();
  if (!win_a->GetNativeObject() || !win_b->GetNativeObject()) {
#if defined(__linux__)
    std::cout << "SKIP: Unable to create native windows in headless environment" << std::endl;
    return 77;
#else
    Check(false, "Both native windows created");
    return 1;
#endif
  }

  // Test Native backend (AppKit / Classic Win32 / GTK).
  VerifyBackendPair(colors, win_a, win_b, SystemColorBackend::Native, "native");

  // Test WinUI 3 backend independently when enabled; verify rejection otherwise.
#if defined(NATIVEAPI_TEST_WINUI3)
  VerifyBackendPair(colors, win_a, win_b, SystemColorBackend::WinUI3, "winui3");
  const SystemColorsSnapshot winui_light =
      colors.GetWindowSnapshot(win_a, SystemColorBackend::WinUI3);
  if (winui_light.valid && !winui_light.high_contrast &&
      winui_light.selected_background.available &&
      winui_light.unfocused_selected_background.available) {
    Check(!ColorsEqual(winui_light.selected_background.color,
                       winui_light.unfocused_selected_background.color),
          "WinUI3 focused vs unfocused selection backgrounds are distinct");
  }
#else
  const SystemColorsSnapshot unsupported_winui =
      colors.GetWindowSnapshot(win_a, SystemColorBackend::WinUI3);
  Check(!unsupported_winui.valid, "WinUI3 query returns invalid when backend unavailable");
#endif

  // Observer lifecycle: subscribe, observe appearance change, unobserve, unsubscribe, destroy.
  Check(win_a->SetBrightness(Brightness::Light), "prepare win_a Light before observation");
  Check(colors.ObserveWindow(win_a, SystemColorBackend::Native), "ObserveWindow(win_a) succeeds");
  Check(colors.IsObservingWindow(win_a->GetId()), "IsObservingWindow(win_a) is true");

  std::atomic<int> event_count{0};
  std::atomic<WindowId> last_event_window{IdAllocator::kInvalidId};
  std::atomic<int> last_brightness{-1};

  const size_t listener_id = colors.AddListener<SystemColorsChangedEvent>(
      [&](const SystemColorsChangedEvent& ev) {
        event_count.fetch_add(1);
        last_event_window.store(ev.GetWindowId());
        last_brightness.store(static_cast<int>(ev.GetSnapshot().effective_brightness));
      });
  Check(listener_id != 0, "AddListener returns non-zero id");

  // Trigger a per-window appearance change on observed win_a.
  Check(win_a->SetBrightness(Brightness::Dark), "win_a Light -> Dark while observed");
  RunMainThreadLoopFor(50);
  Check(event_count.load() >= 1, "SystemColorsChangedEvent delivered on appearance change");
  Check(last_event_window.load() == win_a->GetId(), "event carries win_a WindowId");
  Check(last_brightness.load() == static_cast<int>(Brightness::Dark),
        "event snapshot reflects Dark brightness");

  // Unobserve win_a: further changes on win_a must not fire window events.
  const int count_before_unobserve = event_count.load();
  Check(colors.UnobserveWindow(win_a->GetId()), "UnobserveWindow(win_a) returns true");
  Check(!colors.IsObservingWindow(win_a->GetId()), "IsObservingWindow(win_a) is false");
  Check(!colors.UnobserveWindow(win_a->GetId()), "second UnobserveWindow returns false");
  Check(win_a->SetBrightness(Brightness::Light), "win_a Dark -> Light after unobserve");
  RunMainThreadLoopFor(50);
  Check(event_count.load() == count_before_unobserve,
        "no event emitted after UnobserveWindow");

  // Unsubscribe listener: re-observing + changing brightness must not invoke removed listener.
  colors.RemoveListener(listener_id);
  Check(colors.GetTotalListenerCount() == 0, "listener removed cleanly");
  Check(colors.ObserveWindow(win_a, SystemColorBackend::Native), "re-observe win_a succeeds");
  Check(win_a->SetBrightness(Brightness::Dark), "win_a Light -> Dark with no listeners");
  RunMainThreadLoopFor(50);
  Check(event_count.load() == count_before_unobserve,
        "no callback invoked after RemoveListener");
  Check(colors.UnobserveWindow(win_a->GetId()), "cleanup win_a observation");

  // Window destruction: closing and dropping an observed window must clean up safely.
  const WindowId id_b = win_b->GetId();
  Check(colors.ObserveWindow(win_b, SystemColorBackend::Native), "ObserveWindow(win_b) succeeds");
  Check(colors.IsObservingWindow(id_b), "IsObservingWindow(win_b) is true");

  std::atomic<int> post_close_events{0};
  const size_t destroy_listener = colors.AddListener<SystemColorsChangedEvent>(
      [&](const SystemColorsChangedEvent& ev) {
        if (ev.GetWindowId() == id_b) {
          post_close_events.fetch_add(1);
        }
      });

  win_b->Close();
  RunMainThreadLoopFor(50);
  const SystemColorsSnapshot closed_snap = colors.GetWindowSnapshot(win_b);
  Check(!closed_snap.valid, "GetWindowSnapshot returns invalid after window close");
  Check(colors.Refresh(), "Refresh succeeds safely after observed window closed");
  win_b.reset();
  RunMainThreadLoopFor(50);
  Check(!colors.IsObservingWindow(id_b), "destroyed window pruned from observation");
  Check(post_close_events.load() == 0, "no spurious event emitted for destroyed window");

  colors.RemoveListener(destroy_listener);
  win_a->Close();
  win_a.reset();

  if (g_failures == 0) {
    std::cout << "PASS: system_colors_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: system_colors_test (" << g_failures << " failure(s))" << std::endl;
  return 1;
}
