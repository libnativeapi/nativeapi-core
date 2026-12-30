// Desktop regression test for Issue #239:
// - Window::GetScaleFactor() source & separation from SystemTypography text_scale_factor
// - Adjacent rectangles, nested containers, text labels, and CanvasView bounds
// - Records requested logical rect, actual native pixel rect, and scale-factor events
// - Explicitly distinguishes fixed-scale verification from real cross-display transitions
// - On Windows, runs independently for classic Win32 (ViewBackend::Native) and
//   WinUI 3 (ViewBackend::WinUI3 when compiled with NATIVEAPI_TEST_WINUI3)

#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/display_manager.h"
#include "../src/pixel_rounding.h"
#include "../src/system_typography.h"
#include "../src/view.h"
#include "../src/window.h"
#include "../src/window_manager.h"

#ifdef _WIN32
#include <windows.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using nativeapi::Application;
using nativeapi::CanvasView;
using nativeapi::Color;
using nativeapi::Display;
using nativeapi::DisplayManager;
using nativeapi::GradientStop;
using nativeapi::Label;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::SystemTypography;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewLayout;
using nativeapi::Window;
using nativeapi::WindowScaleFactorChangedEvent;
using nativeapi::pixel_rounding::PixelRect;
using nativeapi::pixel_rounding::SnapRectToPixels;

namespace {

int g_failures = 0;

void Check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

bool Near(double a, double b, double tol) {
  return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= tol;
}

void PumpEvents(int iterations = 15) {
#ifdef _WIN32
  for (int i = 0; i < iterations; ++i) {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(10);
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  for (int i = 0; i < iterations; ++i) {
    GtkTestPump();
    g_usleep(5000);
  }
#else
  (void)iterations;
#endif
}

struct MeasuredViewRect {
  nativeapi::Rectangle requested{};
  nativeapi::Rectangle bounds_in_root{};
  PixelRect actual_pixels{};
  bool has_native_pixels = false;
};

MeasuredViewRect MeasureView(const std::shared_ptr<View>& view,
                             const std::shared_ptr<View>& root,
                             double scale) {
  MeasuredViewRect out;
  out.requested = view->GetFrame();
  out.bounds_in_root = view->GetBoundsInRoot();
#ifdef _WIN32
  if (view->GetBackend() == ViewBackend::Native) {
    HWND hwnd = static_cast<HWND>(view->GetNativeObject());
    HWND root_hwnd = static_cast<HWND>(root->GetNativeObject());
    RECT r{};
    if (hwnd && root_hwnd && IsWindow(hwnd) && IsWindow(root_hwnd) && GetWindowRect(hwnd, &r)) {
      MapWindowPoints(nullptr, root_hwnd, reinterpret_cast<POINT*>(&r), 2);
      out.actual_pixels = PixelRect{r.left, r.top, r.right, r.bottom};
      out.has_native_pixels = true;
    }
  } else {
    // WinUI 3: judge strictly by XAML's own layout bounds scaled by window backing
    // scale (no Win32/GDI text-rounding compensation).
    out.actual_pixels = SnapRectToPixels(out.bounds_in_root, scale);
    out.has_native_pixels = true;
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  (void)root;
  out.actual_pixels = SnapRectToPixels(out.bounds_in_root, scale);
  out.has_native_pixels = true;
#else
  (void)root;
  out.actual_pixels = SnapRectToPixels(out.bounds_in_root, scale);
  out.has_native_pixels = true;
#endif
  return out;
}

void PrintRectRecord(const char* name, const MeasuredViewRect& m, double scale) {
  std::printf(
      "  [%s] scale=%.2f requested=(%.2f,%.2f %.2fx%.2f) bounds_in_root=(%.2f,%.2f %.2fx%.2f) "
      "actual_px=[%ld,%ld..%ld,%ld (%ldx%ld)]\n",
      name, scale, m.requested.x, m.requested.y, m.requested.width, m.requested.height,
      m.bounds_in_root.x, m.bounds_in_root.y, m.bounds_in_root.width, m.bounds_in_root.height,
      m.actual_pixels.left, m.actual_pixels.top, m.actual_pixels.right, m.actual_pixels.bottom,
      m.actual_pixels.Width(), m.actual_pixels.Height());
}

}  // namespace

int main(int argc, char** argv) {
#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

#ifdef _WIN32
#ifdef NATIVEAPI_TEST_WINUI3
  const ViewBackend target_backend = ViewBackend::WinUI3;
  const char* backend_label = "WinUI3";
#else
  const ViewBackend target_backend = ViewBackend::Native;
  const char* backend_label = "Win32";
#endif
  Check(View::SetDefaultBackend(target_backend),
        std::string("SetDefaultBackend(") + backend_label + ")");
#elif defined(__APPLE__)
  const char* backend_label = "AppKit";
#else
  const char* backend_label = "GTK";
#endif

  auto window = std::make_shared<Window>();
  window->SetTitle("nativeapi #239 scale & geometry test");
  window->SetContentSize(Size{480.0, 320.0});

  auto root = window->GetContentView();
  if (!root) {
    std::cerr << "SKIP: Window::GetContentView() returned null" << std::endl;
    window->Close();
    return 77;
  }

#if defined(_WIN32) && defined(NATIVEAPI_TEST_WINUI3)
  if (root->GetBackend() != ViewBackend::WinUI3) {
    std::cerr << "SKIP: Windows App Runtime unavailable; WinUI 3 backend not active" << std::endl;
    window->Close();
    return 77;
  }
#elif defined(_WIN32)
  Check(root->GetBackend() == ViewBackend::Native, "Win32 test uses ViewBackend::Native");
#endif

  std::vector<double> observed_scale_events;
  window->AddListener<WindowScaleFactorChangedEvent>(
      [&](const WindowScaleFactorChangedEvent& ev) {
        observed_scale_events.push_back(ev.GetScaleFactor());
      });

  // 1. Adjacent horizontal rectangles (fractional/half-pixel widths) directly under root.
  auto tile_a = std::make_shared<View>();
  auto tile_b = std::make_shared<View>();
  auto tile_c = std::make_shared<View>();
  tile_a->SetBackgroundColor(Color{220, 60, 60, 255});
  tile_b->SetBackgroundColor(Color{60, 180, 75, 255});
  tile_c->SetBackgroundColor(Color{60, 120, 220, 255});
  tile_a->SetFrame(nativeapi::Rectangle{10.5, 12.5, 50.5, 30.0});
  tile_b->SetFrame(nativeapi::Rectangle{61.0, 12.5, 49.5, 30.0});
  tile_c->SetFrame(nativeapi::Rectangle{110.5, 12.5, 50.0, 30.0});
  root->AddSubview(tile_a);
  root->AddSubview(tile_b);
  root->AddSubview(tile_c);

  // 2. Nested container with inner adjacent children, text label, and gradient canvas.
  auto nested_box = std::make_shared<View>();
  nested_box->SetFrame(nativeapi::Rectangle{16.5, 60.5, 360.0, 180.0});
  nested_box->SetBorder(Color{100, 100, 100, 255}, 1.0);
  root->AddSubview(nested_box);

  auto nested_left = std::make_shared<View>();
  auto nested_right = std::make_shared<View>();
  nested_left->SetFrame(nativeapi::Rectangle{8.5, 8.5, 80.5, 32.0});
  nested_right->SetFrame(nativeapi::Rectangle{89.0, 8.5, 80.5, 32.0});
  nested_box->AddSubview(nested_left);
  nested_box->AddSubview(nested_right);

  auto label = std::make_shared<Label>("Scale & Pixel Boundary 125/150/175");
  label->SetFontSize(14.0);
  const Size initial_label_size = label->GetIntrinsicSize();
  label->SetFrame(nativeapi::Rectangle{8.5, 52.0, (std::max)(180.0, initial_label_size.width),
                            (std::max)(24.0, initial_label_size.height)});
  nested_box->AddSubview(label);

  auto canvas = std::make_shared<CanvasView>();
  canvas->SetFrame(nativeapi::Rectangle{8.5, 92.0, 120.0, 60.0});
  canvas->SetAngularGradient(
      Point{60.0, 30.0}, 0.0, 360.0,
      std::vector<GradientStop>{{Color{255, 0, 0, 255}, 0.0}, {Color{0, 0, 255, 255}, 1.0}});
  nested_box->AddSubview(canvas);

  window->Show();
  PumpEvents(20);

  const double scale0 = window->GetScaleFactor();
  const auto typography = SystemTypography::GetInstance().GetSnapshot();
  Check(std::isfinite(scale0) && scale0 > 0.0, "Window::GetScaleFactor() finite positive");
  Check(std::isfinite(typography.text_scale_factor) && typography.text_scale_factor > 0.0,
        "SystemTypography::GetSnapshot().text_scale_factor finite positive");

  // Enumerate attached displays to classify fixed-scale vs real cross-display mode.
  auto displays = DisplayManager::GetInstance().GetAll();
  std::shared_ptr<Display> primary_display;
  std::shared_ptr<Display> distinct_scale_display;
  for (const auto& d : displays) {
    if (d && !primary_display && d->IsPrimary()) {
      primary_display = d;
    }
  }
  if (!primary_display && !displays.empty()) {
    primary_display = displays[0];
  }
  for (const auto& d : displays) {
    if (d && std::fabs(d->GetScaleFactor() - scale0) > 0.05) {
      distinct_scale_display = d;
      break;
    }
  }

  const bool cross_display_available = (primary_display != nullptr && distinct_scale_display != nullptr);
  std::printf("window_scale_geometry_test: backend=%s mode=%s window_scale=%.2f text_scale=%.2f "
              "displays=%zu\n",
              backend_label, cross_display_available ? "cross-display" : "fixed-scale", scale0,
              typography.text_scale_factor, displays.size());

  auto verify_geometry_at_scale = [&](const char* phase, double active_scale) {
    std::printf("Phase [%s] scale=%.2f:\n", phase, active_scale);
    const auto m_a = MeasureView(tile_a, root, active_scale);
    const auto m_b = MeasureView(tile_b, root, active_scale);
    const auto m_c = MeasureView(tile_c, root, active_scale);
    const auto m_box = MeasureView(nested_box, root, active_scale);
    const auto m_nl = MeasureView(nested_left, root, active_scale);
    const auto m_nr = MeasureView(nested_right, root, active_scale);
    const auto m_lbl = MeasureView(label, root, active_scale);
    const auto m_cvs = MeasureView(canvas, root, active_scale);

    PrintRectRecord("tile_a", m_a, active_scale);
    PrintRectRecord("tile_b", m_b, active_scale);
    PrintRectRecord("tile_c", m_c, active_scale);
    PrintRectRecord("nested_box", m_box, active_scale);
    PrintRectRecord("nested_left", m_nl, active_scale);
    PrintRectRecord("nested_right", m_nr, active_scale);
    PrintRectRecord("label", m_lbl, active_scale);
    PrintRectRecord("canvas", m_cvs, active_scale);

    // Adjacent tiles must meet seamlessly with zero 1-pixel gap or overlap.
    Check(m_a.actual_pixels.right == m_b.actual_pixels.left,
          std::string(phase) + ": tile_a.right == tile_b.left (zero gap/overlap)");
    Check(m_b.actual_pixels.right == m_c.actual_pixels.left,
          std::string(phase) + ": tile_b.right == tile_c.left (zero gap/overlap)");
    Check(m_nl.actual_pixels.right == m_nr.actual_pixels.left,
          std::string(phase) + ": nested_left.right == nested_right.left (zero gap/overlap)");

    // Nested bounds must sit inside parent bounds without double-scaling.
    Check(m_nl.bounds_in_root.x >= m_box.bounds_in_root.x - 1.0 &&
              m_nr.bounds_in_root.x + m_nr.bounds_in_root.width <=
                  m_box.bounds_in_root.x + m_box.bounds_in_root.width + 1.0,
          std::string(phase) + ": nested children stay inside nested_box without double-scaling");

    // Label intrinsic size must stay positive and reasonable (never scaled twice).
    const Size lbl_intrinsic = label->GetIntrinsicSize();
    Check(std::isfinite(lbl_intrinsic.width) && lbl_intrinsic.width > 20.0 &&
              lbl_intrinsic.width < 1200.0 && std::isfinite(lbl_intrinsic.height) &&
              lbl_intrinsic.height > 8.0 && lbl_intrinsic.height < 200.0,
          std::string(phase) + ": label intrinsic size finite and un-double-scaled");

    // ClientToScreen / ScreenToClient round-trip at positive, negative, and half-pixel offsets.
    const Point pts[] = {{0.0, 0.0}, {42.5, 19.25}, {-15.5, -8.5}};
    for (const Point& p : pts) {
      const Point scr = window->ClientToScreen(p);
      const Point back = window->ScreenToClient(scr);
      Check(Near(back.x, p.x, 1.0) && Near(back.y, p.y, 1.0),
            std::string(phase) + ": ClientToScreen/ScreenToClient round-trip");
    }
  };

  verify_geometry_at_scale("initial", scale0);

  if (cross_display_available) {
    const nativeapi::Rectangle orig_bounds = window->GetBounds();
    const nativeapi::Rectangle target_work = distinct_scale_display->GetWorkArea();
    const Point target_pos{target_work.x + 40.0, target_work.y + 40.0};
    const size_t events_before = observed_scale_events.size();

    window->SetPosition(target_pos);
    PumpEvents(30);

    const double scale1 = window->GetScaleFactor();
    std::printf("Cross-display transition: %.2f -> %.2f (events=%zu)\n", scale0, scale1,
                observed_scale_events.size() - events_before);
    Check(std::fabs(scale1 - distinct_scale_display->GetScaleFactor()) < 0.05,
          "first-frame Window::GetScaleFactor() matches target display");
    Check(observed_scale_events.size() > events_before,
          "WindowScaleFactorChangedEvent emitted on cross-display move");
    if (!observed_scale_events.empty()) {
      Check(std::fabs(observed_scale_events.back() - scale1) < 0.05,
            "WindowScaleFactorChangedEvent payload matches Window::GetScaleFactor()");
    }
    verify_geometry_at_scale("cross-display-target", scale1);

    // Move back and verify zero drift.
    window->SetBounds(orig_bounds);
    PumpEvents(30);
    const double scale_back = window->GetScaleFactor();
    Check(std::fabs(scale_back - scale0) < 0.05,
          "Window::GetScaleFactor() restored after returning to original display");
    verify_geometry_at_scale("cross-display-return", scale_back);
  } else {
    std::printf("NOTE: Single-scale display environment detected (%.2fx); cross-display move "
                "validation requires >=2 displays with distinct scale factors.\n",
                scale0);
  }

  window->Close();
  PumpEvents(5);
  Check(window->GetScaleFactor() == 1.0, "Closed window GetScaleFactor() returns 1.0");

  std::printf("window_scale_geometry_test (%s): %s\n", backend_label,
              g_failures ? "FAILED" : "OK");
  return g_failures ? 1 : 0;
}
