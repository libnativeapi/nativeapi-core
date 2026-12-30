// Regression tests for View frame completion & capturable-frame notifications (#246).
// Covers:
// - Payload & invalid argument contracts (portable across all platforms/WASI)
// - Backend guaranteed stage reporting & explicit fallback (no fixed timers)
// - Empty updates (View::SetFrames({})), batch BeginUpdates/EndUpdates + SetFrames
// - Sequential A/B/C and rapid coalesced A/B/C burst (stale-frame prevention)
// - Real ScreenCapturer::Capture pixel verification when capture is available
// - Independent multi-window updates
// - Termination on hide, minimize, close, detach, cancel, unsubscribe
// - Windows Win32 vs WinUI 3 independent backend verification

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include "../src/platform/windows/gdiplus_compat.h"
// clang-format on
#endif

#if defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "../src/application.h"
#include "../src/capture_source.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"
#include "../src/screen_capturer.h"
#include "../src/view.h"
#include "../src/window.h"

namespace {

using namespace nativeapi;

int g_failures = 0;

void Check(bool ok, const std::string& label) {
  if (!ok) {
    std::cerr << "FAIL: " << label << std::endl;
    ++g_failures;
  } else {
    std::cout << "PASS: " << label << std::endl;
  }
}

bool PumpUntil(const std::function<bool()>& done, int timeout_ms = 5000) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!done() && std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
#if defined(__linux__) && !defined(__ANDROID__)
    GtkTestPump();
#endif
  }
  return done();
}

void PumpBriefly(int ms = 60) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
#if defined(__linux__) && !defined(__ANDROID__)
    GtkTestPump();
#endif
  }
}

int StageRank(ViewFrameStage stage) {
  switch (stage) {
    case ViewFrameStage::None:
      return 0;
    case ViewFrameStage::LayoutCommitted:
      return 1;
    case ViewFrameStage::Painted:
      return 2;
    case ViewFrameStage::Presented:
      return 3;
    case ViewFrameStage::Capturable:
      return 4;
    default:
      return 0;
  }
}

bool CanCaptureWindowPixels() {
  if (!ScreenCapturer::IsSupported() ||
      !ScreenCapturer::IsDirectCaptureSupported(CaptureSourceType::Window)) {
    return false;
  }
#if defined(__APPLE__)
  return CGPreflightScreenCaptureAccess();
#elif defined(_WIN32)
  DWORD session = 0;
  return ProcessIdToSessionId(GetCurrentProcessId(), &session) && session != 0;
#else
  return false;
#endif
}

bool ReadCenterRgb(const std::shared_ptr<Image>& image, int* r, int* g, int* b) {
  if (!image || !image->GetNativeObject()) {
    return false;
  }
  const nativeapi::Size sz = image->GetSize();
  if (sz.width < 4 || sz.height < 4) {
    return false;
  }
#if defined(__APPLE__)
  @autoreleasepool {
    NSImage* ns_image = (__bridge NSImage*)image->GetNativeObject();
    if (!ns_image) return false;
    NSData* tiff = ns_image.TIFFRepresentation;
    if (!tiff) return false;
    NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:tiff];
    if (!rep || rep.pixelsWide < 4 || rep.pixelsHigh < 4) return false;
    NSColor* color = [[rep colorAtX:rep.pixelsWide / 2 y:rep.pixelsHigh / 2]
        colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!color) return false;
    *r = static_cast<int>(std::lround(color.redComponent * 255.0));
    *g = static_cast<int>(std::lround(color.greenComponent * 255.0));
    *b = static_cast<int>(std::lround(color.blueComponent * 255.0));
    return true;
  }
#elif defined(_WIN32)
  auto* bitmap = static_cast<Gdiplus::Bitmap*>(image->GetNativeObject());
  if (!bitmap || bitmap->GetWidth() < 4 || bitmap->GetHeight() < 4) {
    return false;
  }
  Gdiplus::Color px;
  if (bitmap->GetPixel(bitmap->GetWidth() / 2, bitmap->GetHeight() / 2, &px) != Gdiplus::Ok) {
    return false;
  }
  *r = px.GetR();
  *g = px.GetG();
  *b = px.GetB();
  return true;
#else
  (void)r;
  (void)g;
  (void)b;
  return false;
#endif
}

struct CapturedRgb {
  bool ok = false;
  int r = 0;
  int g = 0;
  int b = 0;
};

CapturedRgb CaptureWindowCenter(const std::shared_ptr<Window>& window) {
  CapturedRgb out;
  auto source = CaptureSource::FromWindow(window);
  if (!source) {
    return out;
  }
  bool done = false;
  ScreenCapturer::Capture(source, {}, [&](bool ok, std::shared_ptr<Image> img) {
    if (ok && img) {
      out.ok = ReadCenterRgb(img, &out.r, &out.g, &out.b);
    }
    done = true;
  });
  PumpUntil([&] { return done; }, 5000);
  return out;
}

void RunBackendSuite(const std::string& tag, ViewBackend expected_backend) {
  auto window = std::make_shared<Window>();
  window->SetTitle("ViewFrameNotificationTest " + tag);
  window->SetContentSize(nativeapi::Size{320, 240});
  auto root = window->GetContentView();
  Check(root != nullptr, tag + ": Window::GetContentView returns root");
  if (!root) {
    window->Close();
    return;
  }
  if (root->GetBackend() != expected_backend) {
    std::cout << "SKIP: " << tag << " requested backend unavailable at runtime (actual="
              << static_cast<int>(root->GetBackend()) << ")" << std::endl;
    window->Close();
    return;
  }

  auto panel = std::make_shared<View>();
  panel->SetFrame(nativeapi::Rectangle{0, 0, 320, 240});
  panel->SetBackgroundColor(Color::FromRGBA(20, 20, 20, 255));
  root->AddSubview(panel);

  std::vector<ViewFrameNotificationEvent> events;
  bool all_on_main_thread = true;
  auto sub_id = root->AddListener<ViewFrameNotificationEvent>(
      [&](const ViewFrameNotificationEvent& e) {
        if (!IsMainThread()) {
          all_on_main_thread = false;
        }
        events.push_back(e);
      });

  // 1. Already-hidden window terminates with WindowHidden asynchronously.
  {
    events.clear();
    const uint64_t hidden_id = root->RequestFrameNotification(ViewFrameStage::Painted);
    Check(hidden_id != 0, tag + ": hidden window returns non-zero update_id");
    Check(events.empty(), tag + ": hidden window does not deliver synchronously");
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": hidden window terminates waiting");
    if (!events.empty()) {
      Check(events[0].GetUpdateId() == hidden_id &&
                events[0].GetStatus() == ViewFrameNotificationStatus::WindowHidden &&
                events[0].GetReachedStage() == ViewFrameStage::None &&
                events[0].GetPresentedUpdateId() == 0,
            tag + ": hidden window reports WindowHidden with None reached_stage");
    }
    Check(!root->HasPendingFrameNotifications(),
          tag + ": no pending notifications after WindowHidden");
  }

  // Show the window without stealing focus for interactive tests.
  window->ShowInactive();
  PumpBriefly(80);

  const ViewFrameStage guaranteed = root->GetGuaranteedFrameStage();
  Check(guaranteed != ViewFrameStage::None, tag + ": guaranteed frame stage is non-None");

  // 2. LayoutCommitted stage completes asynchronously on main thread.
  {
    events.clear();
    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{0, 0, 320, 240}}});
    const uint64_t layout_id = root->RequestFrameNotification(ViewFrameStage::LayoutCommitted);
    Check(layout_id != 0 && events.empty(),
          tag + ": LayoutCommitted request is asynchronous");
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": LayoutCommitted completes");
    if (!events.empty()) {
      Check(events[0].GetUpdateId() == layout_id &&
                events[0].GetPresentedUpdateId() == layout_id &&
                events[0].GetBackend() == expected_backend &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Completed &&
                StageRank(events[0].GetReachedStage()) >=
                    StageRank(ViewFrameStage::LayoutCommitted),
            tag + ": LayoutCommitted payload & backend match");
    }
  }

  // 3. Empty update (SetFrames({})) still completes with correlated update_id.
  {
    events.clear();
    View::SetFrames({});
    const uint64_t empty_id = root->RequestFrameNotification(guaranteed);
    Check(empty_id != 0 && events.empty(), tag + ": empty update is async");
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": empty update completes at guaranteed stage");
    if (!events.empty()) {
      Check(events[0].GetUpdateId() == empty_id &&
                events[0].GetPresentedUpdateId() == empty_id &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Completed &&
                StageRank(events[0].GetReachedStage()) >= StageRank(guaranteed),
            tag + ": empty update reports Completed at guaranteed stage");
    }
  }

  // 4. BeginUpdates / EndUpdates transaction defers fence until outermost EndUpdates().
  {
    events.clear();
    View::BeginUpdates();
    View::BeginUpdates();
    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{4, 4, 312, 232}}});
    const uint64_t batch_id = root->RequestFrameNotification(guaranteed);
    View::EndUpdates();
    Check(View::IsUpdating() && events.empty(),
          tag + ": inner EndUpdates does not complete frame notification");
    panel->SetBackgroundColor(Color::FromRGBA(220, 40, 40, 255));
    View::EndUpdates();
    Check(!View::IsUpdating() && events.empty(),
          tag + ": outer EndUpdates does not block or fire synchronously");
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": batch EndUpdates notification completes asynchronously");
    if (!events.empty()) {
      Check(events.size() == 1 && events[0].GetUpdateId() == batch_id &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Completed,
            tag + ": batch notification fires exactly once with Completed");
    }
  }

#if defined(_WIN32) && defined(NATIVEAPI_TEST_WINUI3)
  // 4b. Windows backend isolation: Win32 WM_PAINT must NOT complete a WinUI 3 fence.
  if (expected_backend == ViewBackend::WinUI3) {
    events.clear();
    panel->SetBackgroundColor(Color::FromRGBA(30, 180, 200, 255));
    const uint64_t xaml_id = root->RequestFrameNotification(ViewFrameStage::Painted);
    HWND host_hwnd = static_cast<HWND>(window->GetNativeObject());
    if (host_hwnd && IsWindow(host_hwnd)) {
      RedrawWindow(host_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    }
    Check(events.empty(),
          tag + ": synchronous Win32 WM_PAINT cannot prematurely resolve WinUI 3 notification");
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": WinUI 3 notification completes via XAML CompositionTarget::Rendering");
    if (!events.empty()) {
      Check(events[0].GetUpdateId() == xaml_id &&
                events[0].GetBackend() == ViewBackend::WinUI3 &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Completed,
            tag + ": WinUI 3 completion reports ViewBackend::WinUI3");
    }
  }
#endif

  // 5. Explicit fallback when requesting a stage higher than guaranteed.
  if (StageRank(guaranteed) < StageRank(ViewFrameStage::Capturable)) {
    events.clear();
    const uint64_t fallback_id = root->RequestFrameNotification(ViewFrameStage::Capturable);
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": higher-than-guaranteed request terminates without hanging");
    if (!events.empty()) {
      const auto st = events[0].GetStatus();
      Check(events[0].GetUpdateId() == fallback_id &&
                (st == ViewFrameNotificationStatus::Unsupported ||
                 st == ViewFrameNotificationStatus::Unavailable) &&
                StageRank(events[0].GetReachedStage()) >= StageRank(guaranteed),
            tag + ": unconfirmed Capturable explicitly reports Unsupported/Unavailable with actual reached_stage");
    }
  }

  // 6. Rapid A -> B -> C burst coalescing & stale-frame protection.
  {
    events.clear();
    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{0, 0, 320, 240}}});
    panel->SetBackgroundColor(Color::FromRGBA(240, 20, 20, 255));
    const uint64_t id_a = root->RequestFrameNotification(guaranteed);

    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{2, 2, 316, 236}}});
    panel->SetBackgroundColor(Color::FromRGBA(20, 220, 20, 255));
    const uint64_t id_b = root->RequestFrameNotification(guaranteed);

    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{0, 0, 320, 240}}});
    panel->SetBackgroundColor(Color::FromRGBA(20, 20, 240, 255));
    const uint64_t id_c = root->RequestFrameNotification(guaranteed);

    Check(id_a < id_b && id_b < id_c, tag + ": update IDs are strictly monotonic");
    Check(PumpUntil([&] { return events.size() >= 3; }),
          tag + ": burst A/B/C delivers all three correlated notifications");
    if (events.size() == 3) {
      Check(events[0].GetUpdateId() == id_a &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Coalesced &&
                events[0].GetPresentedUpdateId() == id_c,
            tag + ": burst A marked Coalesced into C (prevents stale attribution)");
      Check(events[1].GetUpdateId() == id_b &&
                events[1].GetStatus() == ViewFrameNotificationStatus::Coalesced &&
                events[1].GetPresentedUpdateId() == id_c,
            tag + ": burst B marked Coalesced into C");
      Check(events[2].GetUpdateId() == id_c &&
                events[2].GetStatus() == ViewFrameNotificationStatus::Completed &&
                events[2].GetPresentedUpdateId() == id_c,
            tag + ": burst C marked Completed with presented_update_id == id_c");
    }
    PumpBriefly(40);
    Check(events.size() == 3, tag + ": burst A/B/C produces no duplicate callbacks");
  }

  // 6b. Overlapping in-flight A + newly submitted B (A's fence must never satisfy B).
  {
    events.clear();
    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{0, 0, 320, 240}}});
    panel->SetBackgroundColor(Color::FromRGBA(240, 20, 20, 255));
    const uint64_t id_a = root->RequestFrameNotification(guaranteed);
    // Pump a single non-blocking turn so Fence #1 for A starts in flight.
    RunMainThreadLoopFor(0);
#if defined(__linux__) && !defined(__ANDROID__)
    GtkTestPump();
#endif
    View::SetFrames({ViewFrameUpdate{panel->GetId(), nativeapi::Rectangle{0, 0, 320, 240}}});
    panel->SetBackgroundColor(Color::FromRGBA(20, 220, 20, 255));
    const uint64_t id_b = root->RequestFrameNotification(guaranteed);
    Check(PumpUntil([&] { return events.size() >= 2; }),
          tag + ": overlapping in-flight A and B both resolve");
    if (events.size() == 2) {
      Check(events[0].GetUpdateId() == id_a && events[1].GetUpdateId() == id_b &&
                events[1].GetPresentedUpdateId() == id_b &&
                events[1].GetStatus() == ViewFrameNotificationStatus::Completed,
            tag + ": overlapping B never adopts A's older revision");
      Check(events[0].GetStatus() == ViewFrameNotificationStatus::Completed ||
                (events[0].GetStatus() == ViewFrameNotificationStatus::Coalesced &&
                 events[0].GetPresentedUpdateId() == id_b),
            tag + ": overlapping A is either Completed independently or explicitly Coalesced into B");
    }
    PumpBriefly(40);
    Check(events.size() == 2, tag + ": overlapping A/B produces no duplicate callbacks");
  }

  // 7. Sequential A (Red), B (Green), C (Blue) with optional real ScreenCapturer verification.
  const bool do_capture =
      (guaranteed == ViewFrameStage::Capturable) && CanCaptureWindowPixels();
  {
    struct FrameCase {
      const char* name;
      Color color;
      nativeapi::Rectangle rect;
      std::function<bool(int, int, int)> matches;
    };
    const std::vector<FrameCase> cases = {
        {"A(Red)", Color::FromRGBA(240, 20, 20, 255), nativeapi::Rectangle{0, 0, 320, 240},
         [](int r, int g, int b) { return r > 170 && g < 80 && b < 80; }},
        {"B(Green)", Color::FromRGBA(20, 220, 20, 255), nativeapi::Rectangle{0, 0, 320, 240},
         [](int r, int g, int b) { return g > 150 && r < 80 && b < 80; }},
        {"C(Blue)", Color::FromRGBA(20, 20, 240, 255), nativeapi::Rectangle{0, 0, 320, 240},
         [](int r, int g, int b) { return b > 170 && r < 80 && g < 80; }},
    };
    uint64_t prev_id = 0;
    for (const auto& fc : cases) {
      events.clear();
      View::BeginUpdates();
      View::SetFrames({ViewFrameUpdate{panel->GetId(), fc.rect}});
      panel->SetBackgroundColor(fc.color);
      const uint64_t id = root->RequestFrameNotification(guaranteed);
      View::EndUpdates();
      Check(id > prev_id, tag + ": sequential " + fc.name + " monotonic ID");
      prev_id = id;
      Check(PumpUntil([&] { return !events.empty(); }),
            tag + ": sequential " + fc.name + " notification arrives");
      if (!events.empty()) {
        Check(events.size() == 1 && events[0].GetUpdateId() == id &&
                  events[0].GetPresentedUpdateId() == id &&
                  events[0].GetStatus() == ViewFrameNotificationStatus::Completed,
              tag + ": sequential " + fc.name + " Completed");
      }
      if (do_capture) {
        const CapturedRgb rgb = CaptureWindowCenter(window);
        Check(rgb.ok && fc.matches(rgb.r, rgb.g, rgb.b),
              tag + ": ScreenCapturer pixel check for " + fc.name + " (got " +
                  std::to_string(rgb.r) + "," + std::to_string(rgb.g) + "," +
                  std::to_string(rgb.b) + ")");
      }
    }
    if (!do_capture) {
      std::cout << "INFO: " << tag
                << ": real pixel capture skipped (ScreenCapturer unavailable or no desktop permission)"
                << std::endl;
    }
  }

  // 8. Independent multi-window updates: hiding window 2 must not affect window 1.
  {
    auto window2 = std::make_shared<Window>();
    window2->SetTitle("ViewFrameNotificationTest " + tag + " #2");
    window2->SetContentSize(nativeapi::Size{240, 180});
    auto root2 = window2->GetContentView();
    window2->ShowInactive();
    PumpBriefly(60);

    std::vector<ViewFrameNotificationEvent> events2;
    auto sub2 = root2->AddListener<ViewFrameNotificationEvent>(
        [&](const ViewFrameNotificationEvent& e) { events2.push_back(e); });

    events.clear();
    const uint64_t id1 = root->RequestFrameNotification(guaranteed);
    const uint64_t id2 = root2->RequestFrameNotification(guaranteed);
    window2->Hide();

    Check(PumpUntil([&] { return !events.empty() && !events2.empty(); }),
          tag + ": multi-window independent resolution");
    if (!events.empty() && !events2.empty()) {
      Check(events[0].GetUpdateId() == id1 &&
                events[0].GetStatus() == ViewFrameNotificationStatus::Completed,
            tag + ": window 1 completes independently");
      Check(events2[0].GetUpdateId() == id2 &&
                events2[0].GetStatus() == ViewFrameNotificationStatus::WindowHidden,
            tag + ": window 2 terminates with WindowHidden independently");
    }
    root2->RemoveListener(sub2);
    window2->Close();
  }

  // 9. Child view detach mid-flight terminates with ViewDetached.
  {
    auto child = std::make_shared<View>();
    child->SetFrame(nativeapi::Rectangle{10, 10, 40, 40});
    root->AddSubview(child);
    std::vector<ViewFrameNotificationEvent> child_events;
    auto child_sub = child->AddListener<ViewFrameNotificationEvent>(
        [&](const ViewFrameNotificationEvent& e) { child_events.push_back(e); });
    const uint64_t child_id = child->RequestFrameNotification(guaranteed);
    root->RemoveSubview(child);
    Check(PumpUntil([&] { return !child_events.empty(); }),
          tag + ": detached child view terminates waiting");
    if (!child_events.empty()) {
      Check(child_events[0].GetUpdateId() == child_id &&
                child_events[0].GetStatus() == ViewFrameNotificationStatus::ViewDetached,
            tag + ": detached child view reports ViewDetached");
    }
    child->RemoveListener(child_sub);
  }

  // 10. CancelFrameNotification is silent, idempotent, and releases pending state.
  {
    events.clear();
    const uint64_t cancel_id = root->RequestFrameNotification(guaranteed);
    Check(root->HasPendingFrameNotifications(),
          tag + ": HasPendingFrameNotifications true before cancel");
    Check(root->CancelFrameNotification(cancel_id),
          tag + ": CancelFrameNotification returns true for pending ID");
    Check(!root->CancelFrameNotification(cancel_id),
          tag + ": second CancelFrameNotification returns false");
    Check(!root->HasPendingFrameNotifications(),
          tag + ": HasPendingFrameNotifications false after cancel");
    PumpBriefly(60);
    Check(events.empty(), tag + ": cancelled notification emits no event");
  }

  // 11. Rapid request/cancel stress loop leaves zero leaks or stray callbacks.
  {
    events.clear();
    for (int i = 0; i < 20; ++i) {
      const uint64_t id = root->RequestFrameNotification(guaranteed);
      root->CancelFrameNotification(id);
    }
    Check(!root->HasPendingFrameNotifications(),
          tag + ": stress request/cancel leaves no pending notifications");
    const uint64_t final_id = root->RequestFrameNotification(guaranteed);
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": request after cancel stress loop succeeds");
    Check(events.size() == 1 && events[0].GetUpdateId() == final_id &&
              events[0].GetStatus() == ViewFrameNotificationStatus::Completed,
          tag + ": exactly one event after cancel stress loop");
  }

  // 12. Hide mid-flight terminates with WindowHidden.
  {
    events.clear();
    const uint64_t id = root->RequestFrameNotification(guaranteed);
    window->Hide();
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": hide mid-flight terminates waiting");
    if (!events.empty()) {
      Check(events.size() == 1 && events[0].GetUpdateId() == id &&
                events[0].GetStatus() == ViewFrameNotificationStatus::WindowHidden,
            tag + ": hide mid-flight reports WindowHidden once");
    }
  }

  // 13. Minimize mid-flight terminates without hanging.
  {
    window->ShowInactive();
    PumpBriefly(60);
    events.clear();
    const uint64_t id = root->RequestFrameNotification(guaranteed);
    window->Minimize();
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": minimize mid-flight terminates waiting");
    if (!events.empty()) {
      const auto st = events[0].GetStatus();
      Check(events.size() == 1 && events[0].GetUpdateId() == id &&
                (st == ViewFrameNotificationStatus::WindowMinimized ||
                 st == ViewFrameNotificationStatus::WindowHidden ||
                 st == ViewFrameNotificationStatus::Completed),
            tag + ": minimize mid-flight terminates cleanly");
    }
    window->Restore();
    window->ShowInactive();
    PumpBriefly(60);
  }

  // 14. Unsubscribing (RemoveListener) tears down pending waits silently.
  {
    events.clear();
    const uint64_t unsub_id = root->RequestFrameNotification(guaranteed);
    Check(unsub_id != 0 && root->HasPendingFrameNotifications(),
          tag + ": pending before unsubscribe");
    root->RemoveListener(sub_id);
    Check(!root->HasPendingFrameNotifications(),
          tag + ": RemoveListener cancels pending notifications");
    PumpBriefly(60);
    Check(events.empty(), tag + ": unsubscribed listener receives no callbacks");
  }

  // 15. Window close mid-flight terminates waiting with WindowClosed (or WindowHidden).
  {
    events.clear();
    auto close_sub = root->AddListener<ViewFrameNotificationEvent>(
        [&](const ViewFrameNotificationEvent& e) { events.push_back(e); });
    const uint64_t close_id = root->RequestFrameNotification(guaranteed);
    window->Close();
    Check(PumpUntil([&] { return !events.empty(); }),
          tag + ": window close mid-flight terminates waiting");
    if (!events.empty()) {
      const auto st = events[0].GetStatus();
      Check(events.size() == 1 && events[0].GetUpdateId() == close_id &&
                (st == ViewFrameNotificationStatus::WindowClosed ||
                 st == ViewFrameNotificationStatus::WindowHidden),
            tag + ": window close mid-flight reports WindowClosed");
    }
    root->RemoveListener(close_sub);
  }

  Check(all_on_main_thread, tag + ": all ViewFrameNotificationEvents delivered on main thread");
}

}  // namespace

int main(int argc, char** argv) {
  // Portable payload & contract checks (run on every platform including WASI/stubs).
  {
    ViewFrameNotificationEvent ev(7, 101, 103, ViewBackend::Native, ViewFrameStage::Capturable,
                                  ViewFrameStage::Painted, ViewFrameNotificationStatus::Coalesced);
    Check(ev.GetViewId() == 7 && ev.GetUpdateId() == 101 && ev.GetPresentedUpdateId() == 103 &&
              ev.GetBackend() == ViewBackend::Native &&
              ev.GetRequestedStage() == ViewFrameStage::Capturable &&
              ev.GetReachedStage() == ViewFrameStage::Painted &&
              ev.GetStatus() == ViewFrameNotificationStatus::Coalesced &&
              ev.GetTypeName() == "ViewFrameNotificationEvent",
          "ViewFrameNotificationEvent payload accessors");
  }

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    std::cout << "SKIP: no GTK display available" << std::endl;
    return g_failures ? 1 : 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

#if defined(_WIN32)
  SetProcessDPIAware();
#endif

#if defined(__APPLE__)
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  }
#endif

  SetMainThread();
  Application::GetInstance();

  // Non-shared view & invalid stage contracts.
  {
    View stack_view;
    Check(stack_view.RequestFrameNotification(ViewFrameStage::Capturable) == 0,
          "non-shared View rejects RequestFrameNotification");
    auto shared_view = std::make_shared<View>();
    Check(shared_view->RequestFrameNotification(ViewFrameStage::None) == 0,
          "ViewFrameStage::None is rejected");
    Check(shared_view->RequestFrameNotification(static_cast<ViewFrameStage>(999)) == 0,
          "out-of-range ViewFrameStage is rejected");
    Check(!shared_view->CancelFrameNotification(0) &&
              !shared_view->CancelFrameNotification(999999),
          "CancelFrameNotification returns false for unknown IDs");
    Check(!shared_view->HasPendingFrameNotifications(),
          "no pending notifications after invalid requests");

    if (!View::IsSupported()) {
      Check(shared_view->GetGuaranteedFrameStage() == ViewFrameStage::None,
            "unsupported platform reports ViewFrameStage::None");
      std::vector<ViewFrameNotificationEvent> stub_events;
      shared_view->AddListener<ViewFrameNotificationEvent>(
          [&](const ViewFrameNotificationEvent& e) { stub_events.push_back(e); });
      const uint64_t id = shared_view->RequestFrameNotification(ViewFrameStage::Capturable);
      Check(id != 0, "unsupported platform returns correlation ID");
      PumpUntil([&] { return !stub_events.empty(); }, 500);
      Check(stub_events.size() == 1 && stub_events[0].GetUpdateId() == id &&
                stub_events[0].GetStatus() == ViewFrameNotificationStatus::Unsupported &&
                stub_events[0].GetReachedStage() == ViewFrameStage::None,
            "unsupported platform explicitly reports Unsupported");
      return g_failures ? 1 : 0;
    }

    // Detached view on supported platforms reports ViewDetached asynchronously.
    std::vector<ViewFrameNotificationEvent> detached_events;
    auto sub = shared_view->AddListener<ViewFrameNotificationEvent>(
        [&](const ViewFrameNotificationEvent& e) { detached_events.push_back(e); });
    const uint64_t detached_id =
        shared_view->RequestFrameNotification(ViewFrameStage::Capturable);
    Check(detached_id != 0 && detached_events.empty(),
          "detached view queues async ViewDetached notification");
    Check(PumpUntil([&] { return !detached_events.empty(); }),
          "detached view delivers ViewDetached");
    if (!detached_events.empty()) {
      Check(detached_events[0].GetUpdateId() == detached_id &&
                detached_events[0].GetStatus() == ViewFrameNotificationStatus::ViewDetached &&
                detached_events[0].GetReachedStage() == ViewFrameStage::None,
            "detached view status is ViewDetached");
    }
    shared_view->RemoveListener(sub);
  }

  // Run native backend suite (macOS AppKit, Windows classic Win32, Linux GTK 3/4).
  const ViewBackend initial_default = View::GetDefaultBackend();
  View::SetDefaultBackend(ViewBackend::Native);
  RunBackendSuite("Native", ViewBackend::Native);

#if defined(_WIN32) && defined(NATIVEAPI_TEST_WINUI3)
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    View::SetDefaultBackend(ViewBackend::WinUI3);
    RunBackendSuite("WinUI3", ViewBackend::WinUI3);
  }
#endif

  View::SetDefaultBackend(initial_default);
  return g_failures ? 1 : 0;
}
