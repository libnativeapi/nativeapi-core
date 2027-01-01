// Regression test for nativeapi #225: a newly constructed nativeapi::Window
// starts hidden, stays hidden across SetBounds() and event-loop turns without
// emitting shown/visible events, becomes visible only after explicit
// ShowInactive(), and closes cleanly.
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>

#include "../src/foundation/dispatcher.h"
#include "../src/window.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

void PumpFrames(int frames) {
  for (int i = 0; i < frames; ++i) {
    nativeapi::RunMainThreadLoopFor(10);
  }
}

template <typename Predicate>
bool PumpUntil(Predicate done, int timeout_ms) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline)
      return false;
    nativeapi::RunMainThreadLoopFor(10);
  }
  return true;
}

}  // namespace

int main() {
  using namespace nativeapi;

  auto window = std::make_shared<Window>();
  Check(window->GetNativeObject() != nullptr, "new Window has a native handle");
  Check(!window->IsVisible(), "new Window reports hidden immediately");

  std::atomic<int> visible_occlusion_events{0};
  std::atomic<int> closed_events{0};

  window->AddListener<WindowOcclusionChangedEvent>(
      [&](const WindowOcclusionChangedEvent& event) {
        if (event.GetWindowId() == window->GetId() &&
            event.GetOcclusionState() == WindowOcclusionState::Visible) {
          ++visible_occlusion_events;
        }
      });

  window->AddListener<WindowClosedEvent>([&](const WindowClosedEvent& event) {
    if (event.GetWindowId() == window->GetId())
      ++closed_events;
  });

  window->SetBounds(Rectangle{60, 60, 320, 220});
  PumpFrames(5);

  Check(!window->IsVisible(),
        "Window remains hidden after SetBounds() and pumping event-loop frames");
  Check(visible_occlusion_events.load() == 0,
        "no visible occlusion event emitted before ShowInactive()");
  Check(closed_events.load() == 0, "no WindowClosedEvent emitted while hidden");

  window->ShowInactive();
  Check(PumpUntil([&] { return window->IsVisible(); }, 5000),
        "Window becomes visible after explicit ShowInactive()");
  Check(window->IsVisible(), "Window::IsVisible() is true after ShowInactive()");

  Check(window->Close(), "Close() succeeds on shown Window");
  Check(PumpUntil([&] { return closed_events.load() >= 1; }, 10000),
        "Window emits WindowClosedEvent on Close()");
  Check(!window->IsVisible(), "Window is hidden after Close()");

  std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures
            << " failures" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
