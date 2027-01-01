// Window::SetPopupWindow(): the owned-popup preset forwards to the existing
// setters, keeps its options readable, and a popup closes when its owner
// closes (the N55 cascade). Detaching the owner removes the cascade.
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

template <typename Predicate>
bool PumpUntil(Predicate done, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline)
      return false;
    nativeapi::RunMainThreadLoopFor(10);
  }
  return true;
}

struct Closed {
  std::atomic<int> count{0};
};

void Watch(nativeapi::Window& window, Closed& closed) {
  window.AddListener<nativeapi::WindowClosedEvent>(
      [&](const nativeapi::WindowClosedEvent& event) {
        if (event.GetWindowId() == window.GetId())
          ++closed.count;
      });
}

}  // namespace

int main() {
  using namespace nativeapi;

  auto owner = std::make_shared<Window>();
  auto popup = std::make_shared<Window>();
  Check(!popup->IsPopupWindow(), "a plain Window is not a popup");
  Check(popup->GetPopupWindowOptions().frameless && popup->GetPopupWindowOptions().non_activating,
        "the default preset is frameless and non-activating");

  PopupWindowOptions options;
  options.has_shadow = false;
  options.light_dismiss = false;
  options.visible_in_taskbar = true;
  Check(popup->SetPopupWindow(owner, options), "SetPopupWindow() establishes the owner");
  Check(popup->IsPopupWindow(), "IsPopupWindow() after SetPopupWindow()");
  Check(popup->GetParentWindow() && popup->GetParentWindow()->GetId() == owner->GetId(),
        "the preset sets the parent window");
  Check(popup->IsFrameless(), "the preset makes the popup frameless");
  Check(popup->IsNonActivating(), "the preset makes the popup non-activating");
  Check(!popup->HasShadow(), "the preset applies has_shadow = false");
  Check(!popup->IsLightDismiss(), "the preset applies light_dismiss = false");
  Check(popup->IsVisibleInTaskbar(), "the preset applies visible_in_taskbar = true");
  Check(popup->GetLevel() == options.level, "the preset applies the stacking level");
  Check(popup->GetPopupWindowOptions().has_shadow == false &&
            popup->GetPopupWindowOptions().visible_in_taskbar == true,
        "GetPopupWindowOptions() returns the applied preset");
  Check(!owner->IsPopupWindow(), "the owner itself stays a plain window");

  // The cascade closes the popup once its owner closes.
  Closed owner_closed;
  Closed popup_closed;
  Watch(*owner, owner_closed);
  Watch(*popup, popup_closed);
  owner->SetBounds(Rectangle{60, 60, 360, 240});
  popup->SetBounds(Rectangle{80, 80, 200, 120});
  owner->ShowInactive();
  popup->ShowInactive();
  Check(owner->IsVisible(), "the owner is shown");
  Check(popup->IsVisible(), "the popup is shown");
  Check(owner->Close(), "Close() on the owner");
  Check(PumpUntil([&] { return owner_closed.count.load() >= 1; }, 10000), "the owner emits WindowClosedEvent");
  Check(PumpUntil([&] { return popup_closed.count.load() >= 1; }, 10000),
        "the owned popup is closed with its owner");
  Check(!popup->IsVisible(), "the popup is no longer visible after the cascade");

  // Detaching: a window whose preset is removed no longer follows its former owner.
  auto owner2 = std::make_shared<Window>();
  auto popup2 = std::make_shared<Window>();
  Check(popup2->SetPopupWindow(owner2, PopupWindowOptions()), "second popup gets an owner");
  Check(popup2->IsPopupWindow(), "second popup is a popup");
  Check(popup2->SetPopupWindow(nullptr, PopupWindowOptions()), "SetPopupWindow(nullptr) detaches the owner");
  Check(!popup2->IsPopupWindow(), "a detached window is not a popup");
  Closed popup2_closed;
  Watch(*popup2, popup2_closed);
  owner2->SetBounds(Rectangle{60, 60, 360, 240});
  popup2->SetBounds(Rectangle{80, 80, 200, 120});
  owner2->ShowInactive();
  popup2->ShowInactive();
  Check(owner2->Close(), "Close() on the former owner");
  RunMainThreadLoopFor(300);
  Check(popup2_closed.count.load() == 0, "the detached popup survives its former owner");
  Check(popup2->IsVisible(), "the detached popup is still visible");
  Check(popup2->Close(), "Close() on the detached frameless popup");
  Check(PumpUntil([&] { return popup2_closed.count.load() >= 1; }, 10000),
        "the detached frameless popup emits WindowClosedEvent on Close()");
  Check(!popup2->IsVisible(), "the detached popup is hidden after Close()");

  // Direct SetParentWindow(nullptr) detach invalidates the popup binding and
  // stops the cascade, while reassigning the same parent keeps it intact.
  auto owner3 = std::make_shared<Window>();
  auto popup3 = std::make_shared<Window>();
  Check(popup3->SetPopupWindow(owner3, PopupWindowOptions()), "third popup gets an owner");
  Check(popup3->SetParentWindow(owner3), "reassigning the same parent succeeds");
  Check(popup3->IsPopupWindow(), "reassigning the same parent preserves the popup binding");
  Check(popup3->SetParentWindow(nullptr), "direct SetParentWindow(nullptr) detaches the owner");
  Check(!popup3->IsPopupWindow(), "direct SetParentWindow(nullptr) clears popup state");
  Check(popup3->GetParentWindow() == nullptr, "direct SetParentWindow(nullptr) clears parent");
  Closed popup3_closed;
  Watch(*popup3, popup3_closed);
  owner3->SetBounds(Rectangle{60, 60, 360, 240});
  popup3->SetBounds(Rectangle{80, 80, 200, 120});
  owner3->ShowInactive();
  popup3->ShowInactive();
  Check(owner3->Close(), "Close() on the owner after direct SetParentWindow(nullptr)");
  RunMainThreadLoopFor(300);
  Check(popup3_closed.count.load() == 0,
        "popup detached via SetParentWindow(nullptr) survives its former owner");
  Check(popup3->IsVisible(), "popup detached via SetParentWindow(nullptr) stays visible");
  Check(popup3->Close(), "Close() on the directly detached popup");
  Check(PumpUntil([&] { return popup3_closed.count.load() >= 1; }, 10000),
        "directly detached popup emits WindowClosedEvent on Close()");
  Check(!popup3->IsVisible(), "directly detached popup is hidden after Close()");

  // An invalid owner (a window's own child) is reported through the return value.
  auto a = std::make_shared<Window>();
  auto b = std::make_shared<Window>();
  Check(b->SetPopupWindow(a, PopupWindowOptions()), "b is a popup of a");
  Check(!a->SetPopupWindow(b, PopupWindowOptions()), "a popup cycle is refused");
  Check(!a->IsPopupWindow(), "a refused owner leaves the window detached");
  a->SetPopupWindow(nullptr, PopupWindowOptions());
  b->SetPopupWindow(nullptr, PopupWindowOptions());

  std::cout << (g_failures == 0 ? "PASS" : "FAILED") << ": " << g_failures << " failures" << std::endl;
  return g_failures == 0 ? 0 : 1;
}
