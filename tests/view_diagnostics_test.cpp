#include "../src/application.h"
#include "../src/scroll_view.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef NATIVEAPI_TEST_WINUI3
#include <windows.h>
#undef GetCurrentTime
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <memory>
#include <string>

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::Label;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::ScrollView;
using nativeapi::Size;
using nativeapi::TextField;
using nativeapi::TextFieldChangedEvent;
using nativeapi::TextFieldSubmittedEvent;
using nativeapi::TextRange;
using nativeapi::TextVerticalAlignment;
using nativeapi::TextView;
using nativeapi::TextViewChangedEvent;
using nativeapi::TextViewContentHeightChangedEvent;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewBlurredEvent;
using nativeapi::ViewDiagnostics;
using nativeapi::ViewFocusedEvent;
using nativeapi::ViewResizedEvent;
using nativeapi::Window;

namespace {

bool Near(double actual, double expected, double tolerance = 1.5) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= tolerance;
}

bool RectNear(const nativeapi::Rectangle& a, const nativeapi::Rectangle& b, double tolerance = 1.5) {
  return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance) &&
         Near(a.width, b.width, tolerance) && Near(a.height, b.height, tolerance);
}

void RunBackendSuite(int& failures, const char* tag) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [" << tag << "]: " << what << std::endl;
      ++failures;
    }
  };

  // 1. Invalid native pointer wrapper returns safely with valid == false.
  {
    auto invalid_view = std::make_shared<View>(nullptr);
    const ViewDiagnostics d = invalid_view->GetDiagnostics();
    check(!d.valid && !d.mounted && !d.has_window_scale_factor && !d.has_screen_bounds &&
              !d.backend_name.empty(),
          "View(nullptr) GetDiagnostics returns safely with valid=false");
  }

  // 2. Detached view reports valid=true, mounted=false, and requested/actual frames.
  {
    auto detached = std::make_shared<View>();
    detached->SetFrame(nativeapi::Rectangle{12.0, 18.0, 140.0, 64.0});
    const ViewDiagnostics d = detached->GetDiagnostics();
    check(d.valid && !d.mounted && !d.has_window_scale_factor && !d.has_screen_bounds &&
              !d.has_visible_screen_bounds,
          "detached view is valid but not mounted and has no window scale/screen bounds");
    check(d.has_requested_frame && RectNear(d.requested_frame, nativeapi::Rectangle{12.0, 18.0, 140.0, 64.0}),
          "detached view requested_frame matches SetFrame");
    check(d.has_actual_frame && Near(d.actual_frame.width, 140.0) &&
              Near(d.actual_frame.height, 64.0),
          "detached view actual_frame size matches SetFrame");
    check(d.actual_backend == detached->GetBackend() &&
              d.backend_fell_back == (d.requested_backend != d.actual_backend),
          "detached view backend attribution is consistent");
    check(!d.text.is_text_control && !d.text.available,
          "plain container is not a text control");
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{520.0, 400.0});
  window->SetPosition(Point{80.0, 90.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window::GetContentView() returns root view");
  if (!root) {
    window->Close();
    return;
  }

  // 3. Mounted geometry, scale factor, screen mapping, and backend identity.
  {
    auto box = std::make_shared<View>();
    root->AddSubview(box);
    box->SetFrame(nativeapi::Rectangle{30.0, 40.0, 160.0, 80.0});
    const ViewDiagnostics d = box->GetDiagnostics();

    check(d.valid && d.mounted && d.is_visible && d.view_id == box->GetId(),
          "mounted box is valid, mounted, visible with matching view_id");
    check(d.has_window_scale_factor && std::isfinite(d.window_scale_factor) &&
              d.window_scale_factor >= 1.0,
          "mounted box reports valid window_scale_factor >= 1.0");
    check(d.actual_backend == box->GetBackend() &&
              d.backend_fell_back == (d.requested_backend != d.actual_backend),
          "mounted box requested/actual backend fields are consistent");
#if defined(__APPLE__)
    check(d.backend_name == "AppKit" && d.actual_backend == ViewBackend::Native &&
              !d.backend_fell_back,
          "macOS reports AppKit Native backend");
#elif defined(_WIN32)
    check((d.actual_backend == ViewBackend::WinUI3 && d.backend_name == "WinUI3") ||
              (d.actual_backend == ViewBackend::Native && d.backend_name == "Win32/GDI"),
          "Windows backend_name strictly matches actual_backend (WinUI3 vs Win32/GDI)");
#elif defined(__linux__)
    check((d.backend_name == "GTK4" || d.backend_name == "GTK3") &&
              d.actual_backend == ViewBackend::Native && !d.backend_fell_back,
          "Linux reports GTK4 or GTK3 Native backend");
#endif
    check(d.has_requested_frame && RectNear(d.requested_frame, nativeapi::Rectangle{30.0, 40.0, 160.0, 80.0}),
          "mounted box requested_frame matches SetFrame");
    check(d.has_actual_frame && RectNear(d.actual_frame, box->GetFrame()),
          "mounted box actual_frame matches GetFrame()");
    check(d.has_bounds_in_root && RectNear(d.bounds_in_root, nativeapi::Rectangle{30.0, 40.0, 160.0, 80.0}),
          "mounted box bounds_in_root matches expected root placement");
    check(d.has_visible_bounds && RectNear(d.visible_bounds_in_root, d.bounds_in_root),
          "unclipped box visible_bounds_in_root equals bounds_in_root");
    check(!d.clipped_by_parent && !d.clipped_by_scroll_viewport && !d.inside_scroll_viewport &&
              d.scroll_viewport_depth == 0,
          "unclipped box has no parent or scroll clipping");

    const Point expected_screen =
        window->ClientToScreen(Point{d.bounds_in_root.x, d.bounds_in_root.y});
    check(d.has_screen_bounds && Near(d.screen_bounds.x, expected_screen.x) &&
              Near(d.screen_bounds.y, expected_screen.y) &&
              Near(d.screen_bounds.width, d.bounds_in_root.width) &&
              Near(d.screen_bounds.height, d.bounds_in_root.height),
          "screen_bounds aligns with Window::ClientToScreen()");
    check(d.has_visible_screen_bounds && RectNear(d.visible_screen_bounds, d.screen_bounds),
          "unclipped visible_screen_bounds matches screen_bounds");

    box->SetVisible(false);
    const ViewDiagnostics hidden_d = box->GetDiagnostics();
    check(!hidden_d.is_visible && hidden_d.has_visible_bounds &&
              hidden_d.visible_bounds_in_root.width == 0.0 &&
              hidden_d.visible_bounds_in_root.height == 0.0,
          "hidden box reports is_visible=false and empty visible_bounds_in_root");
    root->RemoveSubview(box);
  }

  // 4. Parent clipping (SetClipToBounds) distinguished from scroll viewport clipping.
  {
    auto clip_parent = std::make_shared<View>();
    clip_parent->SetClipToBounds(true);
    auto child = std::make_shared<View>();
    clip_parent->AddSubview(child);
    root->AddSubview(clip_parent);
    clip_parent->SetFrame(nativeapi::Rectangle{20.0, 20.0, 100.0, 60.0});
    child->SetFrame(nativeapi::Rectangle{60.0, 10.0, 80.0, 30.0});

    const ViewDiagnostics d = child->GetDiagnostics();
    check(d.valid && d.mounted, "clipped child is valid and mounted");
    check(d.has_bounds_in_root && RectNear(d.bounds_in_root, nativeapi::Rectangle{80.0, 30.0, 80.0, 30.0}),
          "clipped child bounds_in_root is unclipped placement");
    check(d.clipped_by_parent && !d.clipped_by_scroll_viewport && !d.inside_scroll_viewport,
          "clipped child attributes clipping to parent, not scroll viewport");
    check(d.has_parent_clip_bounds &&
              RectNear(d.parent_clip_bounds_in_root, nativeapi::Rectangle{20.0, 20.0, 100.0, 60.0}),
          "parent_clip_bounds_in_root matches clipping ancestor");
    check(d.has_visible_bounds &&
              RectNear(d.visible_bounds_in_root, nativeapi::Rectangle{80.0, 30.0, 40.0, 30.0}),
          "visible_bounds_in_root is trimmed to parent clip boundary");
    root->RemoveSubview(clip_parent);
  }

  // 5. Nested ScrollViews: scroll viewport depth, scroll offset tracking, and clipping distinction.
  {
    auto outer = std::make_shared<ScrollView>();
    outer->SetScrollAxes(true, true);
    outer->SetContentSize(Size{400.0, 500.0});
    root->AddSubview(outer);
    outer->SetFrame(nativeapi::Rectangle{20.0, 20.0, 220.0, 160.0});

    const ViewDiagnostics outer_d = outer->GetDiagnostics();
    check(outer_d.has_content_overflow && outer_d.overflows_horizontally &&
              outer_d.overflows_vertically && outer_d.clipped_by_self_overflow,
          "ScrollView reports self content overflow when content exceeds viewport");

    auto inner = std::make_shared<ScrollView>();
    inner->SetScrollAxes(true, true);
    inner->SetContentSize(Size{300.0, 400.0});
    outer->GetContentView()->AddSubview(inner);
    inner->SetFrame(nativeapi::Rectangle{10.0, 30.0, 180.0, 110.0});

    auto item = std::make_shared<View>();
    inner->GetContentView()->AddSubview(item);
    item->SetFrame(nativeapi::Rectangle{10.0, 90.0, 120.0, 40.0});

    // At offset (0, 0): inner viewport is y in [50, 160], item is y in [140, 180] -> clipped to 20pt.
    const ViewDiagnostics before_scroll = item->GetDiagnostics();
    check(before_scroll.valid && before_scroll.mounted && before_scroll.has_window_scale_factor,
          "nested scroll item is mounted with window scale factor");
    check(before_scroll.inside_scroll_viewport && before_scroll.scroll_viewport_depth == 2,
          "nested scroll item reports scroll_viewport_depth == 2");
    check(before_scroll.clipped_by_scroll_viewport && !before_scroll.clipped_by_parent,
          "nested scroll item clipped by scroll viewport, not parent clip");
    check(before_scroll.has_scroll_viewport_bounds &&
              RectNear(before_scroll.scroll_viewport_bounds_in_root,
                       nativeapi::Rectangle{30.0, 50.0, 180.0, 110.0}, 2.0),
          "nested scroll viewport bounds equals intersection of outer and inner viewports");
    check(before_scroll.has_visible_bounds &&
              RectNear(before_scroll.visible_bounds_in_root, nativeapi::Rectangle{40.0, 140.0, 120.0, 20.0},
                       2.0),
          "nested scroll item visible_bounds_in_root trimmed to 20pt height");

    // Scroll inner down by 40pt so item moves to y in [100, 140] -> fully visible.
    inner->SetScrollOffset(Point{0.0, 40.0}, false);
    const Point actual_inner_offset = inner->GetScrollOffset();
    if (Near(actual_inner_offset.y, 40.0, 2.0)) {
      const ViewDiagnostics mid_scroll = item->GetDiagnostics();
      check(!mid_scroll.clipped_by_scroll_viewport && mid_scroll.has_visible_bounds &&
                Near(mid_scroll.visible_bounds_in_root.height, 40.0, 2.0),
            "after scrolling into view, nested scroll item is fully visible");
    }

    // Scroll inner down by 200pt so item scrolls completely out above viewport -> height == 0.
    inner->SetScrollOffset(Point{0.0, 200.0}, false);
    const Point far_offset = inner->GetScrollOffset();
    if (far_offset.y >= 140.0) {
      const ViewDiagnostics off_scroll = item->GetDiagnostics();
      check(off_scroll.clipped_by_scroll_viewport && off_scroll.has_visible_bounds &&
                off_scroll.visible_bounds_in_root.height == 0.0,
            "after scrolling past viewport, nested scroll item visible height is 0");
    }

    root->RemoveSubview(outer);
  }

  // 6. Height-limited text, multi-line baselines, ink bounds, line_limit truncation, and self overflow.
  {
    auto tall_label = std::make_shared<Label>("Single line");
    tall_label->SetFontSize(14.0);
    root->AddSubview(tall_label);
    tall_label->SetFrame(nativeapi::Rectangle{10.0, 10.0, 220.0, 40.0});
    const ViewDiagnostics single_d = tall_label->GetDiagnostics();
    check(single_d.text.is_text_control && single_d.text.available && !single_d.text.is_secure,
          "single-line Label reports text diagnostics available");
    check(single_d.text.has_actual_font_family && !single_d.text.actual_font_family.empty(),
          "single-line Label reports actual_font_family");
    check(single_d.text.has_actual_font_weight && single_d.text.actual_font_weight >= 100 &&
              single_d.text.actual_font_weight <= 900,
          "single-line Label reports valid actual_font_weight");
    check(single_d.text.has_actual_font_size && Near(single_d.text.actual_font_size, 14.0, 2.0),
          "single-line Label reports actual_font_size near 14pt");
    check(single_d.text.has_line_count && single_d.text.line_count == 1,
          "single-line Label reports line_count == 1");
    check(single_d.text.has_baselines && single_d.text.first_baseline > 0.0 &&
              Near(single_d.text.first_baseline, single_d.text.last_baseline, 0.5),
          "single-line Label reports positive first_baseline == last_baseline");
    check(single_d.text.has_layout_bounds && single_d.text.layout_bounds.width > 0.0 &&
              single_d.text.layout_bounds.height > 0.0,
          "single-line Label reports positive layout_bounds");
    check(single_d.text.has_ink_bounds && single_d.text.ink_bounds.width > 0.0 &&
              single_d.text.ink_bounds.height > 0.0,
          "single-line Label reports positive tight ink_bounds");
    check(single_d.text.has_truncation && !single_d.text.is_truncated &&
              !single_d.clipped_by_self_overflow,
          "fitting single-line Label is not truncated and does not overflow");
    root->RemoveSubview(tall_label);

    // Height-limited 4-line bold label inside a 22pt-tall frame.
    auto short_label = std::make_shared<Label>(
        "Line one\nLine two\nLine three\nLine four");
    short_label->SetFontSize(16.0);
    short_label->SetFontWeight(700);
    root->AddSubview(short_label);
    short_label->SetFrame(nativeapi::Rectangle{10.0, 60.0, 220.0, 22.0});
    const ViewDiagnostics clipped_d = short_label->GetDiagnostics();
    check(clipped_d.text.has_actual_font_weight && clipped_d.text.actual_font_weight >= 600,
          "bold height-limited Label reports bold actual_font_weight");
    check(clipped_d.text.has_line_count && clipped_d.text.line_count >= 4,
          "height-limited 4-line Label reports line_count >= 4");
    check(clipped_d.text.has_baselines && clipped_d.text.first_baseline > 0.0 &&
              clipped_d.text.last_baseline > clipped_d.text.first_baseline + 20.0,
          "height-limited 4-line Label reports last_baseline > first_baseline");
    check(clipped_d.text.has_layout_bounds && clipped_d.text.layout_bounds.height > 22.0,
          "height-limited Label layout_bounds height exceeds frame height");
    check(clipped_d.has_content_overflow && clipped_d.overflows_vertically &&
              clipped_d.clipped_by_self_overflow && !clipped_d.clipped_by_parent &&
              !clipped_d.clipped_by_scroll_viewport,
          "height-limited Label attributes clipping to self vertical overflow");
    check(clipped_d.text.has_truncation && clipped_d.text.is_truncated,
          "height-limited Label reports is_truncated == true");
    root->RemoveSubview(short_label);

    // Line-limited single-line label with long text.
    auto limit_label = std::make_shared<Label>(
        "This is a deliberately long diagnostic string that must truncate on line one");
    limit_label->SetFontSize(14.0);
    limit_label->SetLineLimit(1);
    root->AddSubview(limit_label);
    limit_label->SetFrame(nativeapi::Rectangle{10.0, 100.0, 80.0, 24.0});
    const ViewDiagnostics limit_d = limit_label->GetDiagnostics();
    check(limit_d.text.has_line_count && limit_d.text.line_count == 1,
          "line_limit=1 Label reports line_count == 1");
    check(limit_d.text.has_truncation && limit_d.text.is_truncated,
          "line_limit=1 Label with narrow width reports is_truncated == true");
    root->RemoveSubview(limit_label);

    // Empty label.
    auto empty_label = std::make_shared<Label>("");
    root->AddSubview(empty_label);
    empty_label->SetFrame(nativeapi::Rectangle{10.0, 130.0, 120.0, 24.0});
    const ViewDiagnostics empty_d = empty_label->GetDiagnostics();
    check(empty_d.text.is_text_control && empty_d.text.has_actual_font_family &&
              empty_d.text.has_line_count && empty_d.text.line_count == 0 &&
              !empty_d.text.has_baselines && empty_d.text.has_truncation &&
              !empty_d.text.is_truncated,
          "empty Label reports 0 lines, no baselines, and not truncated");
    root->RemoveSubview(empty_label);
  }

  // 7. Font fallback diagnostics.
  {
    auto missing_font_label = std::make_shared<Label>("Fallback check");
    missing_font_label->SetFontFamily("NonExistentNativeApiDiagFont_247");
    missing_font_label->SetFontSize(15.0);
    root->AddSubview(missing_font_label);
    missing_font_label->SetFrame(nativeapi::Rectangle{10.0, 160.0, 200.0, 30.0});
    const ViewDiagnostics fb_d = missing_font_label->GetDiagnostics();
    check(fb_d.text.requested_font_family == "NonExistentNativeApiDiagFont_247",
          "fallback Label records requested_font_family");
    check(fb_d.text.has_actual_font_family && !fb_d.text.actual_font_family.empty() &&
              fb_d.text.actual_font_family != "NonExistentNativeApiDiagFont_247",
          "fallback Label resolves to an actual system font family");
    check(fb_d.text.has_font_fallback && fb_d.text.is_font_fallback,
          "missing font triggers is_font_fallback == true");
    root->RemoveSubview(missing_font_label);

#if defined(__APPLE__)
    auto known_font_label = std::make_shared<Label>("Helvetica check");
    known_font_label->SetFontFamily("Helvetica");
    known_font_label->SetFontSize(15.0);
    root->AddSubview(known_font_label);
    known_font_label->SetFrame(nativeapi::Rectangle{10.0, 195.0, 200.0, 30.0});
    const ViewDiagnostics ok_d = known_font_label->GetDiagnostics();
    check(ok_d.text.has_actual_font_family && ok_d.text.actual_font_family == "Helvetica" &&
              ok_d.text.has_font_fallback && !ok_d.text.is_font_fallback,
          "macOS installed Helvetica resolves with is_font_fallback == false");
    root->RemoveSubview(known_font_label);
#elif defined(_WIN32)
    auto known_font_label = std::make_shared<Label>("Segoe UI check");
    known_font_label->SetFontFamily("Segoe UI");
    known_font_label->SetFontSize(15.0);
    root->AddSubview(known_font_label);
    known_font_label->SetFrame(nativeapi::Rectangle{10.0, 195.0, 200.0, 30.0});
    const ViewDiagnostics ok_d = known_font_label->GetDiagnostics();
    check(ok_d.text.has_actual_font_family && !ok_d.text.actual_font_family.empty() &&
              ok_d.text.has_font_fallback && !ok_d.text.is_font_fallback,
          "Windows installed Segoe UI resolves with is_font_fallback == false");
    root->RemoveSubview(known_font_label);
#endif
  }

  // 8. Secure TextField privacy + read-only non-perturbation (no layout/focus/input side effects).
  {
    auto field = std::make_shared<TextField>("TopSecretPassword_247!");
    field->SetSecure(true);
    field->SetFontSize(14.0);
    root->AddSubview(field);
    field->SetFrame(nativeapi::Rectangle{10.0, 230.0, 220.0, 32.0});

    int event_count = 0;
    field->AddListener<ViewResizedEvent>([&](const ViewResizedEvent&) { ++event_count; });
    field->AddListener<ViewFocusedEvent>([&](const ViewFocusedEvent&) { ++event_count; });
    field->AddListener<ViewBlurredEvent>([&](const ViewBlurredEvent&) { ++event_count; });
    field->AddListener<TextFieldChangedEvent>([&](const TextFieldChangedEvent&) { ++event_count; });
    field->AddListener<TextFieldSubmittedEvent>(
        [&](const TextFieldSubmittedEvent&) { ++event_count; });

    const bool focus_before = field->IsFocused();
    const std::string text_before = field->GetText();
    const TextRange sel_before = field->GetSelection();

    ViewDiagnostics sec_d;
    for (int i = 0; i < 5; ++i) {
      sec_d = field->GetDiagnostics();
    }
    check(sec_d.valid && sec_d.mounted && sec_d.text.is_text_control && sec_d.text.is_secure,
          "secure TextField reports is_text_control=true and is_secure=true");
    check(sec_d.text.has_actual_font_family && !sec_d.text.actual_font_family.empty(),
          "secure TextField still reports actual_font_family");
    check(!sec_d.text.has_line_count && !sec_d.text.has_baselines && !sec_d.text.has_ink_bounds &&
              !sec_d.text.has_layout_bounds && !sec_d.text.has_truncation,
          "secure TextField redacts line/baseline/ink/layout/truncation metrics");
    check(event_count == 0 && field->IsFocused() == focus_before &&
              field->GetText() == text_before && field->GetSelection().start == sel_before.start &&
              field->GetSelection().length == sel_before.length,
          "GetDiagnostics() triggers zero resize/focus/input side effects on TextField");
    root->RemoveSubview(field);

    // Non-secure TextView and Button diagnostics without side effects.
    auto editor = std::make_shared<TextView>("Alpha\nBeta\nGamma");
    editor->SetFontSize(14.0);
    root->AddSubview(editor);
    editor->SetFrame(nativeapi::Rectangle{10.0, 270.0, 220.0, 70.0});
    int tv_events = 0;
    editor->AddListener<TextViewChangedEvent>([&](const TextViewChangedEvent&) { ++tv_events; });
    editor->AddListener<TextViewContentHeightChangedEvent>(
        [&](const TextViewContentHeightChangedEvent&) { ++tv_events; });
    editor->AddListener<ViewFocusedEvent>([&](const ViewFocusedEvent&) { ++tv_events; });
    const ViewDiagnostics tv_d = editor->GetDiagnostics();
    check(tv_d.valid && tv_d.mounted && tv_d.text.is_text_control && !tv_d.text.is_secure &&
              tv_d.text.has_actual_font_family && tv_d.text.has_line_count &&
              tv_d.text.line_count >= 3 && tv_events == 0 && !editor->IsFocused(),
          "TextView reports >=3 lines and font diagnostics without side effects");
    root->RemoveSubview(editor);

    auto button = std::make_shared<Button>("Confirm");
    root->AddSubview(button);
    button->SetFrame(nativeapi::Rectangle{250.0, 270.0, 120.0, 32.0});
    const ViewDiagnostics btn_d = button->GetDiagnostics();
    check(btn_d.valid && btn_d.mounted && btn_d.text.is_text_control &&
              btn_d.text.has_actual_font_family && btn_d.text.has_line_count &&
              btn_d.text.line_count == 1,
          "Button reports text control diagnostics with 1 line");
    root->RemoveSubview(button);
  }

  // 9. Detach and post-close / invalidated window safety.
  auto detached_child = std::make_shared<Label>("Detached label");
  root->AddSubview(detached_child);
  detached_child->SetFrame(nativeapi::Rectangle{10.0, 10.0, 120.0, 24.0});
  check(detached_child->GetDiagnostics().mounted, "child mounted before RemoveSubview");
  root->RemoveSubview(detached_child);
  const ViewDiagnostics after_detach = detached_child->GetDiagnostics();
  check(after_detach.valid && !after_detach.mounted && !after_detach.has_window_scale_factor &&
            !after_detach.has_screen_bounds,
        "child reports mounted=false after RemoveSubview");

  auto surviving = std::make_shared<Label>("Surviving label");
  root->AddSubview(surviving);
  surviving->SetFrame(nativeapi::Rectangle{10.0, 10.0, 120.0, 24.0});
  check(surviving->GetDiagnostics().mounted, "surviving label mounted before window close");

  window->Close();
#if defined(__linux__) && !defined(__ANDROID__)
  GtkTestPump();
#endif
  const ViewDiagnostics after_close = surviving->GetDiagnostics();
  check(!after_close.mounted && !after_close.has_window_scale_factor &&
            !after_close.has_screen_bounds,
        "GetDiagnostics() returns safely with mounted=false after Window::Close()");
  root.reset();
  window.reset();
  const ViewDiagnostics after_release = surviving->GetDiagnostics();
  check(!after_release.mounted && !after_release.has_window_scale_factor &&
            !after_release.has_screen_bounds,
        "GetDiagnostics() returns safely after Window wrapper release");
}

#ifdef NATIVEAPI_TEST_WINUI3
void PumpWinUI3Frames(int iterations = 15) {
  for (int i = 0; i < iterations; ++i) {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(10);
  }
}

void RunWinUI3LiveDiagnosticsSuite(int& failures) {
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL [windows-winui3-live]: " << what << std::endl;
      ++failures;
    }
  };

  if (!View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "SKIP [windows-winui3-live]: WinUI3 backend is not supported" << std::endl;
    return;
  }
  View::SetDefaultBackend(ViewBackend::WinUI3);

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{420.0, 380.0});
  window->SetPosition(Point{60.0, 60.0});
  auto root = window->GetContentView();
  if (!root || root->GetBackend() != ViewBackend::WinUI3) {
    // Honor Win32/GDI fallback when WinUI 3 runtime is unavailable.
    std::cout << "SKIP [windows-winui3-live]: fell back from WinUI3 to "
              << (root ? root->GetDiagnostics().backend_name : "null root") << std::endl;
    window->Close();
    return;
  }

  auto top_label = std::make_shared<Label>("Baseline check");
  top_label->SetFontSize(14.0);
  root->AddSubview(top_label);
  top_label->SetFrame(nativeapi::Rectangle{10.0, 10.0, 200.0, 80.0});

  auto centered_label = std::make_shared<Label>("Baseline check");
  centered_label->SetFontSize(14.0);
  centered_label->SetBorder(nativeapi::Color::FromRGBA(40, 80, 160, 255), 4.0);
  centered_label->SetTextVerticalAlignment(TextVerticalAlignment::Center);
  root->AddSubview(centered_label);
  centered_label->SetFrame(nativeapi::Rectangle{10.0, 100.0, 200.0, 80.0});

  auto wrapped_label = std::make_shared<Label>(
      "The quick brown fox jumps over the lazy dog across multiple wrapped lines");
  wrapped_label->SetFontSize(14.0);
  root->AddSubview(wrapped_label);
  wrapped_label->SetFrame(nativeapi::Rectangle{220.0, 10.0, 120.0, 140.0});

  // Fitting 3-line and monospaced 2-line labels sized to their intrinsic bounds must
  // report exact laid-out visual line counts without spurious self-overflow/truncation.
  auto fit_multiline = std::make_shared<Label>("One\nTwo words\nThree longer words");
  fit_multiline->SetFontSize(13.0);
  root->AddSubview(fit_multiline);
  const Size fit_multi_size = fit_multiline->GetIntrinsicSize();
  const double fit_multi_w = fit_multi_size.width > 1.0 ? fit_multi_size.width : 1.0;
  const double fit_multi_h = fit_multi_size.height > 1.0 ? fit_multi_size.height : 1.0;
  fit_multiline->SetFrame(nativeapi::Rectangle{10.0, 195.0, fit_multi_w, fit_multi_h});

  auto fit_mono = std::make_shared<Label>("0123456789\nABCDEFGHIJ");
  fit_mono->SetFontFamily("monospace");
  fit_mono->SetFontSize(13.0);
  root->AddSubview(fit_mono);
  const Size fit_mono_size = fit_mono->GetIntrinsicSize();
  const double fit_mono_w = fit_mono_size.width > 1.0 ? fit_mono_size.width : 1.0;
  const double fit_mono_h = fit_mono_size.height > 1.0 ? fit_mono_size.height : 1.0;
  fit_mono->SetFrame(
      nativeapi::Rectangle{10.0, 195.0 + fit_multi_h + 15.0, fit_mono_w, fit_mono_h});

  // Show and pump WinUI 3 so XAML elements load and complete layout frames.
  window->Show();
  PumpWinUI3Frames();

  const ViewDiagnostics top_d = top_label->GetDiagnostics();
  const ViewDiagnostics centered_d = centered_label->GetDiagnostics();
  const ViewDiagnostics wrapped_d = wrapped_label->GetDiagnostics();
  const ViewDiagnostics fit_multi_d = fit_multiline->GetDiagnostics();
  const ViewDiagnostics fit_mono_d = fit_mono->GetDiagnostics();

  check(top_d.valid && top_d.mounted && top_d.actual_backend == ViewBackend::WinUI3,
        "live WinUI3 top_label is valid and mounted");
  check(top_d.text.has_baselines && top_d.text.first_baseline > 0.0 &&
            top_d.text.has_layout_bounds && top_d.text.layout_bounds.width > 0.0 &&
            top_d.text.layout_bounds.height > 0.0,
        "live WinUI3 top_label reports positive baseline and layout_bounds");
  if (top_d.text.has_ink_bounds) {
    check(top_d.text.ink_bounds.width > 0.0 && top_d.text.ink_bounds.height > 0.0,
          "live WinUI3 top_label reports positive ink_bounds when available");
  }

  check(centered_d.text.has_baselines &&
            centered_d.text.first_baseline > top_d.text.first_baseline + 10.0,
        "live WinUI3 bordered + vertically centered label includes offset_y in first_baseline");

  check(wrapped_d.text.has_line_count && wrapped_d.text.line_count >= 2,
        "live WinUI3 wrapped label reports line_count >= 2 after layout");
  check(wrapped_d.text.has_baselines && wrapped_d.text.first_baseline > 0.0 &&
            wrapped_d.text.last_baseline > wrapped_d.text.first_baseline,
        "live WinUI3 wrapped label reports last_baseline > first_baseline");
  check(wrapped_d.text.has_layout_bounds && wrapped_d.text.layout_bounds.width > 0.0 &&
            wrapped_d.text.layout_bounds.height > 0.0,
        "live WinUI3 wrapped label reports positive layout_bounds");

  check(fit_multi_d.text.has_line_count && fit_multi_d.text.line_count == 3,
        "live WinUI3 fitting 3-line Label sized to intrinsic bounds reports line_count == 3");
  check(fit_multi_d.text.has_truncation && !fit_multi_d.text.is_truncated &&
            !fit_multi_d.clipped_by_self_overflow,
        "live WinUI3 fitting 3-line Label does not over-report truncation or self overflow");

  check(fit_mono_d.text.has_line_count && fit_mono_d.text.line_count == 2,
        "live WinUI3 fitting 2-line monospace Label sized to intrinsic bounds reports line_count == 2");
  check(fit_mono_d.text.has_truncation && !fit_mono_d.text.is_truncated &&
            !fit_mono_d.clipped_by_self_overflow,
        "live WinUI3 fitting 2-line monospace Label does not over-report truncation or self overflow");

  // Query the intrinsic size between two diagnostics reads, without pumping
  // the dispatcher. Measurement must not replace the live wrapped layout.
  const auto wrap_intrinsic = wrapped_label->GetIntrinsicSize();
  const auto after_intrinsic = wrapped_label->GetDiagnostics();
  const auto layout_metrics = wrapped_label->GetTextLayoutMetrics();
  const auto after_metrics = wrapped_label->GetDiagnostics();
  check(wrap_intrinsic.width > 120.0 && layout_metrics.valid,
        "unconstrained measurement and label metrics are available");
  for (const auto* reading : {&after_intrinsic, &after_metrics}) {
    check(reading->text.has_line_count && reading->text.line_count == wrapped_d.text.line_count &&
              reading->text.has_truncation && !reading->text.is_truncated &&
              !reading->clipped_by_self_overflow,
          "measuring a fitting wrapped label preserves line count and truncation state");
  }

  root->RemoveSubview(fit_mono);
  root->RemoveSubview(fit_multiline);
  root->RemoveSubview(wrapped_label);
  root->RemoveSubview(centered_label);
  root->RemoveSubview(top_label);
  // Reuse the same mounted label to catch stale trim state on resizing or
  // switching between explicit breaks, automatic wrapping and ellipsis.
  auto sample = std::make_shared<Label>("Pack one two three four five six seven eight");
  sample->SetFontSize(13.0);
  root->AddSubview(sample);
  auto inspect = [&](double w, double h, bool truncated, const char* description) {
    sample->SetFrame(nativeapi::Rectangle{10.0, 10.0, w, h});
    PumpWinUI3Frames(8);
    const auto d = sample->GetDiagnostics();
    check(d.text.has_truncation && d.text.is_truncated == truncated, description);
    if (!truncated) {
      check(!d.clipped_by_self_overflow, std::string(description) + ": no self clipping");
    }
    return d;
  };

  const auto full = inspect(118, 100, false, "unlimited wrapping fits");
  check(full.text.has_line_count && full.text.line_count > 2, "paragraph needs more than two lines");
  const auto clipped = inspect(118, 20, true, "height clips the wrapped paragraph");
  check(clipped.overflows_vertically && clipped.clipped_by_self_overflow, "vertical overflow");
  inspect(118, 100, false, "restoring the height clears clipping");
  sample->SetLineLimit(2);
  sample->SetTruncationMode(nativeapi::TextTruncationMode::Tail);
  inspect(118, 48, true, "two-line tail");
  sample->SetText("First line\\nSecond line");
  inspect(118, 48, false, "exactly two lines fit");
  sample->SetText("First line\\nSecond line\\nLast");
  inspect(118, 48, true, "third hard line truncated");

  sample->SetLineLimit(0);
  sample->SetText("Heading\\nBlue italic   \\nHidden");
  inspect(66, 80, false, "trailing spaces do not clip glyphs");
  sample->SetLineLimit(1);
  sample->SetText("Alpha beta gamma delta 18");
  using Mode = nativeapi::TextTruncationMode;
  for (const auto mode : {Mode::None, Mode::Head, Mode::Middle, Mode::Tail}) {
    sample->SetTruncationMode(mode);
    inspect(60, 24, true, "narrow single line clipped or trimmed");
    inspect(260, 24, false, "widened single line fits");
  }
  sample->SetText("Title 28");
  sample->SetFontSize(28.0);
  sample->SetLineHeight(33.0);
  inspect(140, 34, false, "typographic leading outside the line box is not ink");
  inspect(140, 8, true, "tight single line with clipped glyphs");
  root->RemoveSubview(sample);
  window->Hide();
  window->Close();
  PumpWinUI3Frames(3);
}
#endif

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif

  Application::GetInstance();

  if (!View::IsSupported()) {
    auto v = std::make_shared<View>();
    const ViewDiagnostics d = v->GetDiagnostics();
    if (d.valid || d.mounted || d.backend_name != "Unsupported") {
      std::cerr << "FAIL: unsupported platform ViewDiagnostics contract" << std::endl;
      return 1;
    }
    std::cout << "view_diagnostics_test: View unsupported on this platform (stub contract passed)"
              << std::endl;
    return 0;
  }

#ifdef NATIVEAPI_TEST_WINUI3
  // Run with default backend (WinUI 3 if runtime starts, or verified Win32/GDI fallback),
  // exercise live WinUI 3 after showing and pumping frames when available,
  // AND explicitly test the independent classic Win32/GDI path.
  RunBackendSuite(failures, "windows-default");
  RunWinUI3LiveDiagnosticsSuite(failures);
  if (View::SetDefaultBackend(ViewBackend::Native)) {
    RunBackendSuite(failures, "windows-win32-native");
    View::SetDefaultBackend(ViewBackend::WinUI3);
  }
#else
  RunBackendSuite(failures, "default");
#endif

  if (failures == 0) {
    std::cout << "PASS: view_diagnostics_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: view_diagnostics_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
