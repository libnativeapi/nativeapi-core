#include <windows.h>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "nativeapi.h"

using namespace nativeapi;

namespace {

void Require(bool ok, const char* name) {
  std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
  if (!ok) {
    std::exit(1);
  }
}

void Pump(unsigned milliseconds) {
  const auto end = GetTickCount64() + milliseconds;
  do {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(5);
  } while (GetTickCount64() < end);
}

LPARAM KeyLParam(UINT vk, bool is_up) {
  const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFF;
  LPARAM lparam = 1 | (static_cast<LPARAM>(scan) << 16);
  if (is_up) {
    lparam |= (1LL << 30) | (1LL << 31);
  }
  return lparam;
}

HWND FindDescendantWindow(HWND root, const wchar_t* class_substr) {
  struct Ctx {
    const wchar_t* substr;
    HWND found = nullptr;
  } ctx{class_substr, nullptr};
  EnumChildWindows(
      root,
      [](HWND child, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        wchar_t cls[256] = {};
        if (GetClassNameW(child, cls, 256) > 0 && wcsstr(cls, c->substr) != nullptr) {
          c->found = child;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&ctx));
  return ctx.found;
}

}  // namespace

int main() {
  Application::GetInstance();

  if (View::GetDefaultBackend() != ViewBackend::WinUI3) {
    std::cout << "SKIP WinUI3 backend is not active\n";
    return 77;
  }

  // 1. Root keyboard delivery on an unfocused XAML island (no focusable controls)
  //    + rapid consecutive identical keys in the same tick are NOT dropped.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 root key test");
    window->SetBounds(nativeapi::Rectangle{80, 80, 360, 240});
    auto root = window->GetContentView();
    Require(root != nullptr, "create WinUI3 root view");
    if (View::GetDefaultBackend() != ViewBackend::WinUI3) {
      std::cout << "SKIP WinUI3 runtime unavailable in this session\n";
      return 77;
    }

    struct KeyRecord {
      int vk;
      bool down;
    };
    std::vector<KeyRecord> received;
    auto lid = root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      received.push_back({ev.GetKeyCode(), ev.IsKeyDown()});
    });

    window->Show();
    Pump(250);

    HWND hwnd = static_cast<HWND>(window->GetNativeObject());
    Require(hwnd != nullptr, "window HWND valid");
    if (!FindDescendantWindow(hwnd, L"DesktopChildSiteBridge") &&
        !FindDescendantWindow(hwnd, L"InputSite")) {
      std::cout << "SKIP WinUI3 island unavailable in this session (fell back to Win32)\n";
      window->Close();
      return 77;
    }

    // Post Escape down + up directly to the top-level HWND (no focused XAML control).
    PostMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, KeyLParam(VK_ESCAPE, false));
    PostMessageW(hwnd, WM_KEYUP, VK_ESCAPE, KeyLParam(VK_ESCAPE, true));
    Pump(120);

    int esc_down = 0;
    int esc_up = 0;
    for (const auto& r : received) {
      if (r.vk == VK_ESCAPE && r.down) ++esc_down;
      if (r.vk == VK_ESCAPE && !r.down) ++esc_up;
    }
    Require(esc_down == 1 && esc_up == 1,
            "unfocused WinUI3 root receives WM_KEYDOWN/WM_KEYUP via hook");

    // Post two identical WM_KEYDOWN messages back-to-back (same tick): neither may be dropped.
    received.clear();
    PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, KeyLParam(VK_DOWN, false));
    PostMessageW(hwnd, WM_KEYDOWN, VK_DOWN, KeyLParam(VK_DOWN, false));
    Pump(120);

    int down_count = 0;
    for (const auto& r : received) {
      if (r.vk == VK_DOWN && r.down) ++down_count;
    }
    Require(down_count == 2, "back-to-back identical root key events in same tick are not dropped");

    root->RemoveListener(lid);
    window->Close();
    Pump(100);
  }

  // 2. Focused XAML TextField: non-cancelled key fires once and reaches TextField;
  //    cancelled key (GetRequest()->Cancel()) fires once and does NOT reach TextField.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 root key cancel test");
    window->SetBounds(nativeapi::Rectangle{100, 100, 420, 240});
    auto root = window->GetContentView();
    Require(root != nullptr, "create root view for cancel test");

    auto field = std::make_shared<TextField>();
    field->SetFrame(nativeapi::Rectangle{20, 20, 320, 36});
    root->AddSubview(field);

    int key_a_down = 0;
    int key_b_down = 0;
    bool cancel_b = true;
    auto lid = root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      if (ev.IsKeyDown() && ev.GetKeyCode() == 'A') {
        ++key_a_down;
      } else if (ev.IsKeyDown() && ev.GetKeyCode() == 'B') {
        ++key_b_down;
        if (cancel_b && ev.GetRequest() && ev.GetRequest()->IsCancelable()) {
          ev.GetRequest()->Cancel();
        }
      }
    });

    window->Show();
    window->Focus();
    field->Focus();
    Pump(350);

    HWND hwnd = static_cast<HWND>(window->GetNativeObject());
    HWND target = GetFocus();
    if (!target || (target != hwnd && GetAncestor(target, GA_ROOT) != hwnd)) {
      target = FindDescendantWindow(hwnd, L"InputSite");
    }
    if (!target) {
      target = hwnd;
    }

    // Key 'A' (not cancelled): fires exactly once and types into TextField.
    PostMessageW(target, WM_KEYDOWN, 'A', KeyLParam('A', false));
    Pump(100);
    PostMessageW(target, WM_KEYUP, 'A', KeyLParam('A', true));
    Pump(100);
    Require(key_a_down == 1, "focused WinUI3 island delivers non-cancelled key exactly once");

    const std::string text_after_a = field->GetText();
    Require(!text_after_a.empty(), "non-cancelled key reaches focused WinUI3 TextField");

    // Key 'B' (cancelled): fires exactly once and MUST NOT alter TextField text.
    PostMessageW(target, WM_KEYDOWN, 'B', KeyLParam('B', false));
    Pump(100);
    PostMessageW(target, WM_KEYUP, 'B', KeyLParam('B', true));
    Pump(100);
    Require(key_b_down == 1, "focused WinUI3 island delivers cancelled key exactly once");
    Require(field->GetText() == text_after_a,
            "cancelled root ViewKeyEvent does not leak into focused TextField");

    root->RemoveListener(lid);
    window->Close();
    Pump(100);
  }

  // 3. Listener closing window / removing itself during root ViewKeyEvent must not crash.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 root key self-close test");
    window->SetBounds(nativeapi::Rectangle{120, 120, 320, 200});
    auto root = window->GetContentView();
    bool saw_escape = false;
    root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      if (ev.IsKeyDown() && ev.GetKeyCode() == VK_ESCAPE) {
        saw_escape = true;
        if (ev.GetRequest()) ev.GetRequest()->Cancel();
        window->Close();
      }
    });
    window->Show();
    Pump(200);
    HWND hwnd = static_cast<HWND>(window->GetNativeObject());
    PostMessageW(hwnd, WM_KEYDOWN, VK_ESCAPE, KeyLParam(VK_ESCAPE, false));
    Pump(150);
    Require(saw_escape, "closing window inside root ViewKeyEvent callback stays safe");
  }

  // 4. Window::SetBackgroundColor transparent <-> translucent <-> opaque sync
  //    both AFTER and BEFORE GetContentView().
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 background sync after GetContentView");
    window->SetBounds(nativeapi::Rectangle{140, 140, 320, 220});
    auto root = window->GetContentView();
    Require(root != nullptr, "root created before SetBackgroundColor");
    window->Show();
    Pump(200);

    HWND hwnd = static_cast<HWND>(window->GetNativeObject());
    window->SetBackgroundColor(Color::FromRGBA(0, 0, 0, 0));
    Pump(120);
    const Color c0 = window->GetBackgroundColor();
    Require(c0.a == 0 && GetPropW(hwnd, L"NativeAPITranslucentBackground") != nullptr,
            "SetBackgroundColor(transparent) after GetContentView syncs state");

    window->SetBackgroundColor(Color::FromRGBA(10, 20, 30, 128));
    Pump(120);
    const Color c1 = window->GetBackgroundColor();
    Require(c1.r == 10 && c1.g == 20 && c1.b == 30 && c1.a == 128,
            "SetBackgroundColor(translucent) after GetContentView syncs state");

    window->SetBackgroundColor(Color::FromRGBA(240, 242, 245, 255));
    Pump(120);
    const Color c2 = window->GetBackgroundColor();
    Require(c2.r == 240 && c2.g == 242 && c2.b == 245 && c2.a == 255 &&
                GetPropW(hwnd, L"NativeAPITranslucentBackground") == nullptr,
            "SetBackgroundColor(opaque) clears translucent backdrop cleanly");

    window->Close();
    Pump(100);
  }
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 background sync before GetContentView");
    window->SetBounds(nativeapi::Rectangle{160, 160, 320, 220});
    window->SetBackgroundColor(Color::FromRGBA(10, 20, 30, 128));
    auto root = window->GetContentView();
    Require(root != nullptr, "root created after SetBackgroundColor(translucent)");
    window->Show();
    Pump(200);
    const Color c = window->GetBackgroundColor();
    Require(c.r == 10 && c.g == 20 && c.b == 30 && c.a == 128,
            "SetBackgroundColor(translucent) before GetContentView preserved");
    window->Close();
    Pump(100);
  }

  std::cout << "WinUI3 root key and backdrop tests passed\n";
  return 0;
}
