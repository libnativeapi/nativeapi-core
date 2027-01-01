// Classic Win32 backend regression test for View / CanvasView corner radius,
// clipping boundaries, opacity restoration, and view reuse.

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/platform/windows/dpi_utils_windows.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::PathCommand;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace {

int ToPx(double pts, double scale) {
  return static_cast<int>(std::floor(pts * scale + 0.5 + 1e-8));
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  Application::GetInstance();

  const ViewBackend previous_backend = View::GetDefaultBackend();
  check(View::SetDefaultBackend(ViewBackend::Native), "select classic Win32 backend");

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{360.0, 260.0});
  auto root = window->GetContentView();
  check(root != nullptr && root->GetBackend() == ViewBackend::Native,
        "classic Win32 root View created");

  if (root) {
    auto parent = std::make_shared<View>();
    check(parent->GetBackend() == ViewBackend::Native, "container uses classic Win32 backend");
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 120.0, 80.0});
    parent->SetBackgroundColor(Color::FromRGBA(240, 240, 240, 255));
    parent->SetBorder(Color::FromRGBA(0, 90, 220, 255), 4.0);
    root->AddSubview(parent);

    HWND parent_hwnd = static_cast<HWND>(parent->GetNativeObject());
    check(parent_hwnd != nullptr && IsWindow(parent_hwnd), "parent Win32 HWND valid");
    const double scale =
        nativeapi::GetScaleFactorForWindow(parent_hwnd) > 0.0
            ? nativeapi::GetScaleFactorForWindow(parent_hwnd)
            : 1.0;

    // 1. Normal corner radius -> rounded HRGN with corner pixel excluded and center included.
    parent->SetCornerRadius(20.0);
    {
      HRGN rgn = CreateRectRgn(0, 0, 0, 0);
      const int type = GetWindowRgn(parent_hwnd, rgn);
      RECT box{};
      GetRgnBox(rgn, &box);
      check(type == COMPLEXREGION, "SetCornerRadius(20) installs complex rounded HRGN");
      check(std::abs((box.right - box.left) - ToPx(120.0, scale)) <= 2 &&
                std::abs((box.bottom - box.top) - ToPx(80.0, scale)) <= 2,
            "rounded HRGN matches 120x80 frame");
      check(!PtInRegion(rgn, 1, 1), "outer corner (1, 1) excluded from rounded HRGN");
      check(PtInRegion(rgn, ToPx(60.0, scale), ToPx(40.0, scale)),
            "interior center included in rounded HRGN");
      DeleteObject(rgn);
    }

    // 2. Oversized corner radius on 120x40 -> stadium capsule, NOT a stretched football ellipse.
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 120.0, 40.0});
    parent->SetCornerRadius(200.0);
    {
      HRGN rgn = CreateRectRgn(0, 0, 0, 0);
      const int type = GetWindowRgn(parent_hwnd, rgn);
      check(type == COMPLEXREGION, "oversized corner radius installs rounded HRGN");
      // For a 120x40 capsule (r=20), top flat edge spans x in [20, 100], so (25, 1) is inside.
      // For a 120x40 ellipse (a=60, b=20), y_min at x=25 is ~3.76, so (25, 1) would be outside.
      const int test_x = ToPx(25.0, scale);
      const int test_y = (std::max)(1, ToPx(1.0, scale));
      check(PtInRegion(rgn, test_x, test_y),
            "oversized radius produces stadium capsule (not football ellipse)");
      check(!PtInRegion(rgn, 1, 1), "capsule corner (1, 1) remains excluded");
      DeleteObject(rgn);
    }

    // 3. Resize to 0x0 clears HRGN; resizing back restores it; zero radius removes HRGN cleanly.
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 0.0, 0.0});
    {
      HRGN rgn = CreateRectRgn(0, 0, 0, 0);
      check(GetWindowRgn(parent_hwnd, rgn) == ERROR, "0x0 resize clears stale window HRGN");
      DeleteObject(rgn);
    }
    parent->SetFrame(nativeapi::Rectangle{40.0, 30.0, 160.0, 90.0});
    {
      HRGN rgn = CreateRectRgn(0, 0, 0, 0);
      const int type = GetWindowRgn(parent_hwnd, rgn);
      RECT box{};
      GetRgnBox(rgn, &box);
      check(type == COMPLEXREGION &&
                std::abs((box.right - box.left) - ToPx(160.0, scale)) <= 2 &&
                std::abs((box.bottom - box.top) - ToPx(90.0, scale)) <= 2,
            "resizing back restores rounded HRGN at new 160x90 bounds");
      DeleteObject(rgn);
    }

    // 4. Overflowing child View and overflowing CanvasView inside Win32 container + opacity & reuse.
    auto child = std::make_shared<View>();
    child->SetFrame(nativeapi::Rectangle{-16.0, -16.0, 192.0, 122.0});
    child->SetBackgroundColor(Color::FromRGBA(220, 40, 40, 255));
    parent->AddSubview(child);

    auto canvas = std::make_shared<CanvasView>();
    check(canvas->GetBackend() == ViewBackend::Native, "CanvasView uses classic Win32 backend");
    canvas->SetFrame(nativeapi::Rectangle{-10.0, -10.0, 180.0, 110.0});
    canvas->SetBackgroundColor(Color::FromRGBA(30, 180, 90, 255));
    canvas->SetBorder(Color::FromRGBA(10, 40, 180, 255), 3.0);
    canvas->SetCornerRadius(18.0);
    canvas->SetClipToBounds(true);
    canvas->SetPath(
        {
            PathCommand{0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
            PathCommand{1, 180.0, 0.0, 0.0, 0.0, 0.0, 0.0},
            PathCommand{1, 180.0, 110.0, 0.0, 0.0, 0.0, 0.0},
            PathCommand{1, 0.0, 110.0, 0.0, 0.0, 0.0, 0.0},
            PathCommand{3, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0},
        },
        false);
    canvas->SetFillColor(Color::FromRGBA(240, 120, 20, 255));
    canvas->SetStroke(Color::FromRGBA(20, 20, 20, 255), 2.0);
    parent->AddSubview(canvas);

    // Classic Win32 opacity toggles WS_EX_LAYERED on containers and restores cleanly at 1.0.
    parent->SetOpacity(0.5);
    check((GetWindowLongPtrW(parent_hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) != 0,
          "Win32 container SetOpacity(0.5) enables WS_EX_LAYERED");
    canvas->SetOpacity(0.5);
    canvas->SetOpacity(1.0);
    parent->SetOpacity(1.0);
    check((GetWindowLongPtrW(parent_hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) == 0,
          "Win32 container SetOpacity(1.0) clears WS_EX_LAYERED");

    // Stored-only transform on classic Win32 does not crash or corrupt HWND state.
    parent->SetTransform(1.25, 0.8, 30.0);
    parent->ResetTransform();

    // 5. Full reset removes corner HRGN and restores initial state cleanly.
    parent->SetCornerRadius(0.0);
    parent->SetClipToBounds(false);
    parent->SetBorder(Color{0, 0, 0, 0}, 0.0);
    parent->SetBackgroundColor(Color{0, 0, 0, 0});
    {
      HRGN rgn = CreateRectRgn(0, 0, 0, 0);
      check(GetWindowRgn(parent_hwnd, rgn) == ERROR,
            "SetCornerRadius(0) removes window HRGN completely");
      DeleteObject(rgn);
    }

    canvas->SetCornerRadius(0.0);
    canvas->SetClipToBounds(false);
    canvas->SetBorder(Color{0, 0, 0, 0}, 0.0);
    canvas->SetBackgroundColor(Color{0, 0, 0, 0});
    canvas->ClearDrawing();

    root->RemoveSubview(parent);
  }

  window->Close();
  View::SetDefaultBackend(previous_backend);

  if (failures == 0) {
    std::cout << "view_clipping_bounds_windows_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
