#include "../src/application.h"
#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/foundation/event_request.h"
#include "../src/window.h"
#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#ifdef _WIN32
#include <windows.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#include "../src/platform/linux/view_internal_linux.h"
#endif

#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::Color;
using nativeapi::Label;
using nativeapi::Size;
using nativeapi::TextField;
using nativeapi::TextMeasureOptions;
using nativeapi::TextRun;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewFrameUpdate;
using nativeapi::ViewKeyEvent;
using nativeapi::ViewLayout;
using nativeapi::ViewPointerEvent;
using nativeapi::ViewPointerEventKind;
using nativeapi::ViewResizedEvent;
using nativeapi::ViewScrollEvent;
using nativeapi::Window;
using nativeapi::WindowScaleFactorChangedEvent;

static int CheckViews(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  // Event payload contracts.
  WindowScaleFactorChangedEvent scale_ev(42, 2.0);
  check(scale_ev.GetWindowId() == 42 && scale_ev.GetScaleFactor() == 2.0 &&
            scale_ev.GetTypeName() == "WindowScaleFactorChangedEvent",
        "WindowScaleFactorChangedEvent payload");

  ViewResizedEvent resize_ev(7, Size{320, 240});
  check(resize_ev.GetViewId() == 7 && resize_ev.GetNewSize().width == 320 &&
            resize_ev.GetNewSize().height == 240 && resize_ev.GetTypeName() == "ViewResizedEvent",
        "ViewResizedEvent payload");

  ViewPointerEvent ptr_ev(9, ViewPointerEventKind::SecondaryDown, 125.5, 48.25, 3, 2);
  check(ptr_ev.GetViewId() == 9 && ptr_ev.GetKind() == ViewPointerEventKind::SecondaryDown &&
            ptr_ev.GetRootX() == 125.5 && ptr_ev.GetRootY() == 48.25 && ptr_ev.GetModifiers() == 3 &&
            ptr_ev.GetClickCount() == 2 && ptr_ev.GetTypeName() == "ViewPointerEvent",
        "ViewPointerEvent payload");

  ViewPointerEvent move_ev(9, ViewPointerEventKind::Move, 10.0, 20.0, 0);
  check(move_ev.GetClickCount() == 0, "ViewPointerEvent default click_count is 0");

  ViewScrollEvent scroll_ev(11, 80.0, 90.0, -2.5, 12.0, 1);
  check(scroll_ev.GetViewId() == 11 && scroll_ev.GetRootX() == 80.0 &&
            scroll_ev.GetRootY() == 90.0 && scroll_ev.GetDeltaX() == -2.5 &&
            scroll_ev.GetDeltaY() == 12.0 && scroll_ev.GetModifiers() == 1 &&
            scroll_ev.GetTypeName() == "ViewScrollEvent",
        "ViewScrollEvent payload");

  ViewKeyEvent key_ev(13, 36, true, 8, "a");
  check(key_ev.GetViewId() == 13 && key_ev.GetKeyCode() == 36 && key_ev.IsKeyDown() &&
            key_ev.GetKeyDown() && key_ev.GetModifiers() == 8 && key_ev.GetCharacters() == "a" &&
            key_ev.GetRequest() == nullptr && key_ev.GetTypeName() == "ViewKeyEvent",
        "ViewKeyEvent payload");

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return failures == 0 ? 77 : 1;
  }
#else
  (void)argc;
  (void)argv;
#endif
  Application::GetInstance();

  if (!View::IsSupported()) {
    std::cout << "view_api_test: View unsupported on this platform (skipped runtime checks)"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  {
    auto editor = std::make_shared<nativeapi::TextView>("first");
    editor->SetFrame({0, 0, 240, 90});
    editor->SetFontSize(15);
    editor->SetLineHeight(24);
    editor->SetPlaceholder("Enter text");
    editor->SetPlaceholderWrapped(false);
    editor->SetAccessibilityLabel("Document");
    editor->SetAccessibilityIdentifier("document");
    editor->SetSubmitMode(nativeapi::TextViewSubmitMode::CommandReturn);
    int changes = 0, submits = 0, heights = 0;
    editor->AddListener<nativeapi::TextViewChangedEvent>([&](const auto&) { ++changes; });
    editor->AddListener<nativeapi::TextViewSubmittedEvent>([&](const auto&) { ++submits; });
    editor->AddListener<nativeapi::TextViewContentHeightChangedEvent>([&](const auto&) { ++heights; });
    double one = editor->GetContentHeight();
    editor->SetText("one\ntwo\nthree");
    check(editor->GetText().find("three") != std::string::npos && changes == 0,
          "multiline document, programmatic update is silent");
    check(editor->GetContentHeight() > one && heights > 0, "document grows with lines");
    check(!editor->IsPlaceholderWrapped() && editor->GetAccessibilityIdentifier() == "document",
          "hint and automation metadata");
    auto& state = *nativeapi::ViewInternal::Of(*editor).editor;
    check(!state.Submit(false, false) && !state.Submit(true, true) &&
              state.Submit(true, false) && submits == 1, "submit shortcut");
    editor->SetSubmitMode(nativeapi::TextViewSubmitMode::Return);
    auto marked = state.marked;
    state.marked = [] { return true; };
    check(!state.Submit(false, false) && submits == 1, "composition owns Return");
    state.marked = marked;
#if defined(__linux__) && !defined(__ANDROID__)
    auto& platform = *state.impl->platform;
    editor->SetText("");
    g_signal_emit_by_name(platform.text_view, "preedit-changed", "input");
    check(editor->IsComposing() && !state.Submit(false, false) &&
              !gtk_widget_get_visible(GTK_WIDGET(platform.placeholder_label)), "preedit hides hint");
    g_signal_emit_by_name(platform.text_view, "preedit-changed", "");
    check(!editor->IsComposing() && gtk_widget_get_visible(GTK_WIDGET(platform.placeholder_label)) &&
              !gtk_text_view_get_accepts_tab(platform.text_view), "hint restored and Tab traverses");
#endif
    int pasted = 0;
    state.paste = [&] { ++pasted; };
    auto listener = editor->AddListener<nativeapi::TextViewPasteRequestedEvent>(
        [](const auto& event) { event.GetRequest()->Cancel(); });
    check(state.InterceptPaste() && pasted == 0, "cancel custom paste");
    editor->RemoveListener(listener);
    check(state.InterceptPaste() && pasted == 1, "allow paste once");
    editor->SetEditable(false);
    editor->SelectAll();
    check(!editor->IsEditable() && editor->IsSelectable() && !state.Submit(false, false),
          "read-only selection and no submission");
  }

  auto container = std::make_shared<View>();
  check(!container->GetAccessibilityLabel().has_value(), "default accessibility label empty");
  container->SetAccessibilityLabel("Main container");
  check(container->GetAccessibilityLabel() == std::optional<std::string>("Main container"),
        "set accessibility label");
  container->SetAccessibilityLabel(std::nullopt);
  check(!container->GetAccessibilityLabel().has_value(), "clear accessibility label");

  // Visual layer and hit-test properties on View.
  check(container->GetBorderWidth() == 0.0 && container->GetCornerRadius() == 0.0 &&
            container->GetOpacity() == 1.0 && !container->IsClipToBounds() &&
            container->IsHitTestVisible() && !container->HasShadow(),
        "View visual & hit-test defaults");
  container->SetBorder(Color::FromRGBA(255, 128, 64, 255), 2.5);
  check(container->GetBorderColor().ToRGBA() == Color::FromRGBA(255, 128, 64, 255).ToRGBA() &&
            container->GetBorderWidth() == 2.5,
        "View SetBorder/GetBorderColor/GetBorderWidth");
  container->SetBorder(Color::FromRGBA(0, 0, 0, 255), -4.0);
  check(container->GetBorderWidth() == 0.0, "View SetBorder clamps negative width");

  container->SetCornerRadius(8.0);
  check(container->GetCornerRadius() == 8.0, "View SetCornerRadius");
  container->SetCornerRadius(-3.0);
  check(container->GetCornerRadius() == 0.0, "View SetCornerRadius clamps negative");

  container->SetOpacity(0.5);
  check(container->GetOpacity() == 0.5, "View SetOpacity");
  container->SetOpacity(2.0);
  check(container->GetOpacity() == 1.0, "View SetOpacity upper clamp");
  container->SetOpacity(-0.25);
  check(container->GetOpacity() == 0.0, "View SetOpacity lower clamp");
  container->SetOpacity(std::numeric_limits<double>::quiet_NaN());
  check(container->GetOpacity() == 0.0, "View SetOpacity ignores NaN");
  container->SetOpacity(1.0);

  container->SetClipToBounds(true);
  check(container->IsClipToBounds(), "View SetClipToBounds(true)");
  container->SetClipToBounds(false);
  check(!container->IsClipToBounds(), "View SetClipToBounds(false)");

  container->SetHitTestVisible(false);
  check(!container->IsHitTestVisible(), "View SetHitTestVisible(false)");
  container->SetHitTestVisible(true);
  check(container->IsHitTestVisible(), "View SetHitTestVisible(true)");

  container->SetShadow(Color::FromRGBA(0, 0, 0, 128), 10.0, 2.0, 4.0);
  check(container->HasShadow(), "View SetShadow/HasShadow");
  container->ClearShadow();
  check(!container->HasShadow(), "View ClearShadow/HasShadow");

  container->SetTransform(1.25, 0.75, 15.0);
  container->SetTransform(std::numeric_limits<double>::quiet_NaN(), 1.0, 0.0);
  container->ResetTransform();

  // Lazy raw input listener attach/detach lifecycle.
  auto ptr_id = container->AddListener<ViewPointerEvent>([](const ViewPointerEvent&) {});
  auto scroll_id = container->AddListener<ViewScrollEvent>([](const ViewScrollEvent&) {});
  auto key_id = container->AddListener<ViewKeyEvent>([](const ViewKeyEvent&) {});
  container->RemoveListener(ptr_id);
  container->RemoveListener(scroll_id);
  container->RemoveListener(key_id);

  // MeasureText: empty, width monotonicity, line_limit, line_spacing, tracking, and CJK wrapping.
  TextMeasureOptions measure_opts;
  measure_opts.font_size = 14.0;
  const Size empty_size = View::MeasureText("", measure_opts);
  check(empty_size.width == 0.0 && empty_size.height == 0.0, "MeasureText empty");
  const std::string measure_sample =
      "Hello world from nativeapi text layout wrapping across narrower widths";
  const Size single_size = View::MeasureText(measure_sample, measure_opts);
  TextMeasureOptions w240_opts = measure_opts;
  w240_opts.max_width = 240.0;
  const Size w240_size = View::MeasureText(measure_sample, w240_opts);
  TextMeasureOptions wrap_opts = measure_opts;
  wrap_opts.max_width = 120.0;
  const Size wrapped_size = View::MeasureText(measure_sample, wrap_opts);
  TextMeasureOptions w70_opts = measure_opts;
  w70_opts.max_width = 70.0;
  const Size w70_size = View::MeasureText(measure_sample, w70_opts);
  check(single_size.width > 0.0 && single_size.height > 0.0 && w240_size.width <= 240.5 &&
            wrapped_size.width <= 120.5 && w70_size.width <= 70.5 &&
            w70_size.height >= wrapped_size.height && wrapped_size.height >= w240_size.height &&
            w240_size.height >= single_size.height && w70_size.height > single_size.height,
        "MeasureText width-driven height monotonicity");
  TextMeasureOptions limit1_opts = wrap_opts;
  limit1_opts.line_limit = 1;
  TextMeasureOptions limit2_opts = wrap_opts;
  limit2_opts.line_limit = 2;
  const Size limit1_size = View::MeasureText(measure_sample, limit1_opts);
  const Size limit2_size = View::MeasureText(measure_sample, limit2_opts);
  check(limit1_size.height > 0.0 && limit1_size.height < limit2_size.height &&
            limit2_size.height <= wrapped_size.height,
        "MeasureText line_limit 1 < 2 <= unlimited");
  TextMeasureOptions spaced_opts = wrap_opts;
  spaced_opts.line_spacing = 8.0;
  const Size spaced_size = View::MeasureText(measure_sample, spaced_opts);
  check(spaced_size.height > wrapped_size.height,
        "MeasureText line_spacing increases wrapped height");
#ifdef NATIVEAPI_TEST_WINUI3
  if (container->GetBackend() == ViewBackend::WinUI3) {
    TextMeasureOptions compact;
    compact.font_size = 13;
    compact.max_width = 65;
    const std::string words = "Morning Morning Morning";
    const auto natural = View::MeasureText(words, compact);
    compact.line_spacing = -0.25;
    // BaselineToBaseline keeps the first line's natural ink box. Each
    // subsequent line advances by 13 * 1.25 - 0.25 = 16 logical points.
    const auto reduced = View::MeasureText(words, compact);
    const auto first = View::MeasureText("Morning", compact);
    check(reduced.height - first.height == 32,
          "WinUI honors both baseline intervals below the natural line height");
    compact.line_spacing = 0;
    check(View::MeasureText(words, compact).height == natural.height &&
              natural.height > reduced.height,
          "WinUI restores default line stacking on a reused measurement block");
  }
#endif
  TextMeasureOptions tracked_opts = measure_opts;
  tracked_opts.tracking = 3.0;
  const Size tracked_size = View::MeasureText("Tracking sample", tracked_opts);
  const Size untracked_size = View::MeasureText("Tracking sample", measure_opts);
  check(tracked_size.width > untracked_size.width, "MeasureText tracking increases width");
  const std::string cjk_sample =
      "你好世界这是一段用于跨平台文本测量与自动换行一致性验证的中文测试文本内容。";
  const Size cjk_single = View::MeasureText(cjk_sample, measure_opts);
  TextMeasureOptions cjk_wrap_opts = measure_opts;
  cjk_wrap_opts.max_width = 100.0;
  const Size cjk_wrapped = View::MeasureText(cjk_sample, cjk_wrap_opts);
  check(cjk_single.width > 0.0 && cjk_single.height > 0.0 && cjk_wrapped.width <= 100.5 &&
            cjk_wrapped.height > cjk_single.height,
        "MeasureText CJK wrapping within max_width increases height");

  auto root_box = std::make_shared<View>();
  root_box->SetFrame(nativeapi::Rectangle{40, 50, 300, 200});
  auto mid_box = std::make_shared<View>();
  mid_box->SetFrame(nativeapi::Rectangle{10, 20, 150, 100});
  auto leaf_box = std::make_shared<View>();
  leaf_box->SetFrame(nativeapi::Rectangle{5, 15, 60, 30});
  mid_box->AddSubview(leaf_box);
  root_box->AddSubview(mid_box);
  const nativeapi::Rectangle leaf_in_root = leaf_box->GetBoundsInRoot();
  check(std::fabs(leaf_in_root.x - 15.0) <= 1.0 && std::fabs(leaf_in_root.y - 35.0) <= 1.0 &&
            std::fabs(leaf_in_root.width - 60.0) <= 1.0 &&
            std::fabs(leaf_in_root.height - 30.0) <= 1.0,
        "View GetBoundsInRoot nested coordinates");

  // View::SetFrames batch updates + stale/destroyed ID safety.
  View::SetFrames({});
  auto batch_a = std::make_shared<View>();
  auto batch_b = std::make_shared<View>();
  nativeapi::ViewId dead_id = 0;
  {
    auto ephemeral = std::make_shared<View>();
    dead_id = ephemeral->GetId();
  }
  root_box->AddSubview(batch_a);
  root_box->AddSubview(batch_b);
  View::SetFrames({
      ViewFrameUpdate{batch_a->GetId(), nativeapi::Rectangle{12, 24, 110, 44}},
      ViewFrameUpdate{99999999u, nativeapi::Rectangle{1, 2, 3, 4}},
      ViewFrameUpdate{dead_id, nativeapi::Rectangle{5, 6, 7, 8}},
      ViewFrameUpdate{batch_b->GetId(), nativeapi::Rectangle{30, 80, 90, 36}},
  });
  const nativeapi::Rectangle fa = batch_a->GetFrame();
  const nativeapi::Rectangle fb = batch_b->GetFrame();
  check(std::fabs(fa.x - 12.0) <= 1.0 && std::fabs(fa.y - 24.0) <= 1.0 &&
            std::fabs(fa.width - 110.0) <= 1.0 && std::fabs(fa.height - 44.0) <= 1.0,
        "View::SetFrames applies frame to batch_a");
  check(std::fabs(fb.x - 30.0) <= 1.0 && std::fabs(fb.y - 80.0) <= 1.0 &&
            std::fabs(fb.width - 90.0) <= 1.0 && std::fabs(fb.height - 36.0) <= 1.0,
        "View::SetFrames applies frame to batch_b while skipping stale/destroyed IDs");

  // Window-hosted nested View::SetFrames + View::GetBoundsInRoot accuracy within 1pt.
  {
    auto host_window = std::make_shared<Window>();
    host_window->SetContentSize(Size{480.0, 360.0});
    auto win_root = host_window->GetContentView();
    check(win_root != nullptr, "Window GetContentView returns root View");
    if (win_root) {
      auto outer = std::make_shared<View>();
      auto inner = std::make_shared<View>();
      auto leaf_a = std::make_shared<View>();
      auto leaf_b = std::make_shared<View>();
      inner->AddSubview(leaf_a);
      inner->AddSubview(leaf_b);
      outer->AddSubview(inner);
      win_root->AddSubview(outer);

      View::SetFrames({
          ViewFrameUpdate{outer->GetId(), nativeapi::Rectangle{24.0, 32.0, 380.0, 280.0}},
          ViewFrameUpdate{inner->GetId(), nativeapi::Rectangle{16.0, 20.0, 240.0, 180.0}},
          ViewFrameUpdate{leaf_a->GetId(), nativeapi::Rectangle{12.0, 18.0, 96.0, 36.0}},
          ViewFrameUpdate{leaf_b->GetId(), nativeapi::Rectangle{120.0, 64.0, 88.0, 42.0}},
      });
      auto rect_near = [](const nativeapi::Rectangle& a, const nativeapi::Rectangle& b) {
        return std::fabs(a.x - b.x) <= 1.0 && std::fabs(a.y - b.y) <= 1.0 &&
               std::fabs(a.width - b.width) <= 1.0 && std::fabs(a.height - b.height) <= 1.0;
      };
      check(rect_near(outer->GetBoundsInRoot(), nativeapi::Rectangle{24.0, 32.0, 380.0, 280.0}),
            "Window-hosted outer GetBoundsInRoot within 1pt");
      check(rect_near(inner->GetBoundsInRoot(), nativeapi::Rectangle{40.0, 52.0, 240.0, 180.0}),
            "Window-hosted inner GetBoundsInRoot within 1pt");
      check(rect_near(leaf_a->GetBoundsInRoot(), nativeapi::Rectangle{52.0, 70.0, 96.0, 36.0}),
            "Window-hosted leaf_a GetBoundsInRoot within 1pt");
      check(rect_near(leaf_b->GetBoundsInRoot(), nativeapi::Rectangle{160.0, 116.0, 88.0, 42.0}),
            "Window-hosted leaf_b GetBoundsInRoot within 1pt");

      View::SetFrames({
          ViewFrameUpdate{outer->GetId(), nativeapi::Rectangle{30.0, 40.0, 380.0, 280.0}},
          ViewFrameUpdate{leaf_a->GetId(), nativeapi::Rectangle{8.0, 12.0, 104.0, 40.0}},
      });
      check(rect_near(outer->GetBoundsInRoot(), nativeapi::Rectangle{30.0, 40.0, 380.0, 280.0}),
            "Window-hosted outer GetBoundsInRoot after second SetFrames batch");
      check(rect_near(inner->GetBoundsInRoot(), nativeapi::Rectangle{46.0, 60.0, 240.0, 180.0}),
            "Window-hosted inner GetBoundsInRoot after second SetFrames batch");
      check(rect_near(leaf_a->GetBoundsInRoot(), nativeapi::Rectangle{54.0, 72.0, 104.0, 40.0}),
            "Window-hosted leaf_a GetBoundsInRoot after second SetFrames batch");
      win_root->RemoveSubview(outer);
    }
    host_window->Close();
  }

  // ViewResizedEvent fires on size change, not on pure translation, and after Row/Column layout.
  std::vector<Size> observed_sizes;
  auto listener_id = container->AddListener<ViewResizedEvent>(
      [&](const ViewResizedEvent& e) { observed_sizes.push_back(e.GetNewSize()); });
  container->SetFrame(nativeapi::Rectangle{10, 20, 200, 120});
  check(observed_sizes.size() == 1 && observed_sizes[0].width == 200 &&
            observed_sizes[0].height == 120,
        "ViewResizedEvent on SetFrame resize");
  container->SetFrame(nativeapi::Rectangle{50, 60, 200, 120});
  check(observed_sizes.size() == 1, "ViewResizedEvent suppressed on pure move");

  container->SetLayout(ViewLayout::Row);
  auto child = std::make_shared<View>();
  child->SetFlex(1.0);
  std::vector<Size> child_sizes;
  child->AddListener<ViewResizedEvent>(
      [&](const ViewResizedEvent& e) { child_sizes.push_back(e.GetNewSize()); });
  container->AddSubview(child);
  check(child_sizes.size() == 1 && child_sizes[0].width == 200 && child_sizes[0].height == 120,
        "ViewResizedEvent on child laid out by Row");
#if defined(_WIN32)
  // A composed container can acquire its label before or after SetEnabled.
  // Changing or clearing it must preserve its child and native identity.
  auto* native_container = container->GetNativeObject();
  for (bool name_first : {true, false}) {
    if (name_first) container->SetAccessibilityLabel("Group");
    container->SetEnabled(false);
    if (!name_first) container->SetAccessibilityLabel("Group");
    check(!container->IsEnabled() && container->GetAccessibilityLabel() == "Group",
          "Named container retains its disabled state");
    container->SetEnabled(true);
    container->SetAccessibilityLabel(std::nullopt);
    check(container->IsEnabled() && !container->GetAccessibilityLabel() &&
              container->GetNativeObject() == native_container,
          "Reusing the enabled container clears its label without replacing its host");
  }
#endif
  container->SetFrame(nativeapi::Rectangle{50, 60, 300, 140});
  check(child_sizes.size() == 2 && child_sizes[1].width == 300 && child_sizes[1].height == 140,
        "ViewResizedEvent on child after parent resize");
  container->RemoveListener(listener_id);

  // Label, Button, TextField font & border properties.
  auto label = std::make_shared<Label>("Hello");
  label->SetFontFamily("monospace");
  label->SetFontWeight(600);
  label->SetFontSize(14.0);
  check(label->GetFontFamily() == std::optional<std::string>("monospace") &&
            label->GetFontWeight() == 600 && label->GetFontSize() == 14.0,
        "Label font properties");
  label->SetFontWeight(9999);
  check(label->GetFontWeight() == 900, "Label font weight upper clamp");
  label->SetFontWeight(0);
  label->SetFontFamily(std::nullopt);
  check(label->GetFontWeight() == 0 && !label->GetFontFamily().has_value(),
        "Label font reset");
  check(label->GetLineLimit() == 0 && label->GetLineSpacing() == 0.0 &&
            label->GetTracking() == 0.0,
        "Label typography defaults");
  check(label->GetLineHeight() == 0.0, "Label line height defaults to automatic");
  label->SetLineHeight(16.5);
  label->SetLineHeight(-1);
  label->SetLineHeight(std::numeric_limits<double>::quiet_NaN());
  check(label->GetLineHeight() == 16.5, "Label ignores invalid line heights");
  label->SetLineLimit(2);
  label->SetLineSpacing(4.0);
  check(label->GetLineHeight() == 16.5, "Label keeps height separate from spacing");
  check(label->GetTruncationMode() == nativeapi::TextTruncationMode::Tail,
        "Label truncation mode defaults to Tail");
  label->SetTruncationMode(nativeapi::TextTruncationMode::Head);
  check(label->GetTruncationMode() == nativeapi::TextTruncationMode::Head,
        "Label truncation mode Head");
  label->SetTruncationMode(nativeapi::TextTruncationMode::Middle);
  check(label->GetTruncationMode() == nativeapi::TextTruncationMode::Middle,
        "Label truncation mode Middle");
  label->SetTruncationMode(nativeapi::TextTruncationMode::Clip);
  check(label->GetTruncationMode() == nativeapi::TextTruncationMode::Clip,
        "Label truncation mode Clip");
  label->SetTruncationMode(static_cast<nativeapi::TextTruncationMode>(99));
  check(label->GetTruncationMode() == nativeapi::TextTruncationMode::Clip,
        "Label ignores unknown truncation mode");
  label->SetTruncationMode(nativeapi::TextTruncationMode::Tail);
  label->SetLineHeight(0.0);
  check(label->GetLineHeight() == 0.0, "Label restores automatic height");
  label->SetTracking(1.5);
  check(label->GetLineLimit() == 2 && label->GetLineSpacing() == 4.0 &&
            label->GetTracking() == 1.5,
        "Label typography set/get");
  label->SetLineLimit(-5);
  label->SetLineSpacing(0.0);
  label->SetTracking(0.0);
  check(label->GetLineLimit() == 0 && label->GetLineSpacing() == 0.0 &&
            label->GetTracking() == 0.0,
        "Label typography reset & clamp");

#if defined(__linux__) && !defined(__ANDROID__)
  {
    Label lines("Morning\nMorning");
    auto* native = GTK_LABEL(lines.GetNativeObject());
    auto distance = [&]() {
      auto* iter = pango_layout_get_iter(gtk_label_get_layout(native));
      int first = pango_layout_iter_get_baseline(iter);
      check(pango_layout_iter_next_line(iter), "GTK label has two lines");
      int second = pango_layout_iter_get_baseline(iter);
      pango_layout_iter_free(iter);
      return (second - first) / static_cast<double>(PANGO_SCALE);
    };
    const double natural = distance();
    lines.SetLineSpacing(5);
    check(distance() == natural + 5, "GTK increases the distance between baselines");
    lines.SetText("Evening\nEvening");
    check(distance() == natural + 5, "GTK retains spacing after replacing text");
    lines.SetLineSpacing(-2);
    lines.SetTracking(1);
    check(distance() == natural - 2, "GTK retains tighter spacing after changing tracking");
    lines.SetLineSpacing(0);
    check(distance() == natural, "GTK restores default line spacing");
#if PANGO_VERSION_CHECK(1, 50, 0)
    lines.SetLineHeight(16);
    check(distance() == 16, "GTK applies fixed height");
    lines.SetLineSpacing(2);
    lines.SetText("Winter\nRain");
    check(distance() == 18, "GTK keeps fixed height plus spacing after text changes");
    TextRun piece;
    piece.text = "Morning\nEvening";
    piece.font_weight = 600;
    lines.SetTextRuns({piece});
    check(distance() == 18, "GTK retains height and spacing in rich labels");
    lines.ClearTextRuns();
    lines.SetText("Winter\nRain");
    lines.SetLineHeight(0);
    check(distance() == natural + 2, "GTK restores natural height plus spacing");
#endif
  }
#endif

  // Label rich TextRun segments.
  TextRun run1;
  run1.text = "Hello ";
  run1.font_weight = 700;
  run1.has_foreground = true;
  run1.foreground = Color::FromRGBA(220, 40, 40, 255);
  TextRun run2;
  run2.text = "World";
  run2.italic = true;
  run2.underline = true;
  run2.strikethrough = true;
  run2.tracking = 1.0;
  run2.link_index = 0;
  label->SetTextRuns({run1, run2});
  check(label->GetText() == "Hello World", "Label::SetTextRuns concatenates run text");
  label->ClearTextRuns();
  check(label->GetText() == "Hello World", "Label::ClearTextRuns preserves plain text");
  label->SetTextRuns({});
  check(label->GetText().empty(), "Label::SetTextRuns empty clears label text");

  auto button = std::make_shared<Button>("Action");
  button->SetFontFamily("system-ui");
  button->SetFontWeight(700);
  button->SetFontSize(13.0);
  button->SetAccessibilityLabel("Primary action");
  check(button->GetFontFamily() == std::optional<std::string>("system-ui") &&
            button->GetFontWeight() == 700 && button->GetFontSize() == 13.0 &&
            button->GetAccessibilityLabel() == std::optional<std::string>("Primary action"),
        "Button font & accessibility properties");

  auto field = std::make_shared<TextField>("initial");
  check(field->IsBordered(), "TextField bordered by default");
  field->SetBordered(false);
  check(!field->IsBordered(), "TextField SetBordered(false)");
  field->SetFontFamily("Menlo");
  field->SetFontWeight(500);
  field->SetFontSize(12.0);
  field->SetAccessibilityLabel("Search query");
  field->SetSecure(true);
  check(!field->IsBordered() && field->IsSecure() &&
            field->GetFontFamily() == std::optional<std::string>("Menlo") &&
            field->GetFontWeight() == 500 &&
            field->GetAccessibilityLabel() == std::optional<std::string>("Search query"),
        "TextField preserves unbordered, font & accessibility across SetSecure");
  field->SetSecure(false);
  field->SetPlaceholder("Enter or paste text");
  field->SetMultiline(true);
  check(!field->IsBordered() && field->IsMultiline() &&
            field->GetPlaceholder() == std::optional<std::string>("Enter or paste text"),
        "TextField preserves unbordered & placeholder in multiline");
  field->SetText("");
  check(field->GetText().empty(), "TextField multiline clear keeps placeholder state");

  if (View::IsBackendSupported(ViewBackend::Native)) {
    const ViewBackend previous_backend = View::GetDefaultBackend();
    View::SetDefaultBackend(ViewBackend::Native);

    auto native_host = std::make_shared<View>();
    native_host->SetFrame(nativeapi::Rectangle{0, 0, 240, 120});
    auto native_multiline = std::make_shared<TextField>("");
    native_multiline->SetPlaceholder("Excluded bundle IDs, one per line");
    native_multiline->SetMultiline(true);
    native_multiline->SetBordered(false);
    native_multiline->SetFrame(nativeapi::Rectangle{0, 0, 240, 80});
    native_host->AddSubview(native_multiline);

#ifdef _WIN32
    if (auto* hwnd = static_cast<HWND>(native_multiline->GetNativeObject())) {
      check(GetWindowTextLengthW(hwnd) == 0, "Native multiline TextField WM_GETTEXTLENGTH");
      InvalidateRect(hwnd, nullptr, TRUE);
      UpdateWindow(hwnd);
    }
#endif

    check(native_multiline->GetText().empty(), "Native multiline TextField initially empty");
    native_multiline->SetText("com.example.App\norg.example.Tool");
    check(native_multiline->GetText() == "com.example.App\norg.example.Tool",
          "Native multiline TextField SetText roundtrip");
    native_multiline->SetText("");
    check(native_multiline->GetText().empty(), "Native multiline TextField clear roundtrip");

    View::SetDefaultBackend(previous_backend);
  }

  // Inactive hover flag + synchronous key interception via EventRequest.
  {
    auto input_view = std::make_shared<View>();
    check(!input_view->IsInactiveHoverEnabled(), "IsInactiveHoverEnabled defaults to false");
    input_view->SetInactiveHoverEnabled(true);
    check(input_view->IsInactiveHoverEnabled(), "SetInactiveHoverEnabled(true) persists");
    input_view->SetInactiveHoverEnabled(false);
    check(!input_view->IsInactiveHoverEnabled(), "SetInactiveHoverEnabled(false) persists");

    bool cancel_next = false;
    int seen_keys = 0;
    bool last_cancelable = false;
    auto lid = input_view->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      ++seen_keys;
      auto req = ev.GetRequest();
      last_cancelable = req && req->IsCancelable();
      if (cancel_next && req) {
        req->Cancel();
      }
    });
    auto& impl = nativeapi::ViewInternal::Of(*input_view);
    check(!impl.EmitKeyEvent(27, true, 0, "", true),
          "EmitKeyEvent returns false when not cancelled");
    check(seen_keys == 1 && last_cancelable, "ViewKeyEvent delivers cancelable EventRequest");

    cancel_next = true;
    check(impl.EmitKeyEvent(27, true, 0, "", true),
          "EmitKeyEvent returns true when listener cancels request");
    check(seen_keys == 2, "second ViewKeyEvent delivered");

    check(!impl.EmitKeyEvent(27, false, 0, "", false),
          "non-cancelable ViewKeyEvent cannot be consumed");
    check(seen_keys == 3 && !last_cancelable, "non-cancelable request reports IsCancelable=false");
    input_view->RemoveListener(lid);
  }

  // Absolute tree bulk construction, unchanged Label setter short-circuiting,
  // and nested Column inside Absolute still relayouting on child size changes.
  {
    auto abs_root = std::make_shared<View>();
    abs_root->SetFrame(nativeapi::Rectangle{0, 0, 600, 400});
    std::vector<std::shared_ptr<Label>> labels;
    labels.reserve(120);
    for (int i = 0; i < 120; ++i) {
      auto lbl = std::make_shared<Label>("Item " + std::to_string(i));
      lbl->SetFrame(nativeapi::Rectangle{static_cast<double>((i % 10) * 50),
                                         static_cast<double>((i / 10) * 24), 48.0, 20.0});
      abs_root->AddSubview(lbl);
      labels.push_back(lbl);
    }
    check(abs_root->GetSubviews().size() == 120, "Absolute container added 120 explicit-frame labels");
    // Unchanged setters should short-circuit cleanly while real changes apply.
    labels[0]->SetText("Item 0");
    labels[0]->SetFontSize(14.0);
    labels[0]->SetFontSize(14.0);
    labels[0]->SetFontWeight(600);
    labels[0]->SetFontWeight(600);
    labels[0]->SetText("Updated 0");
    check(labels[0]->GetText() == "Updated 0" && labels[0]->GetFontWeight() == 600,
          "Label unchanged short-circuit preserves real updates");

    // Nested Column inside an Absolute container must still relayout when a child grows.
    auto col = std::make_shared<View>();
    col->SetLayout(ViewLayout::Column);
    col->SetSpacing(6.0);
    col->SetFrame(nativeapi::Rectangle{10, 10, 200, 200});
    auto top = std::make_shared<View>();
    top->SetPreferredSize(Size{120, 20});
    auto bottom = std::make_shared<View>();
    bottom->SetPreferredSize(Size{120, 20});
    col->AddSubview(top);
    col->AddSubview(bottom);
    abs_root->AddSubview(col);
    const double bottom_y_before = bottom->GetFrame().y;
    top->SetPreferredSize(Size{120, 50});
    const double bottom_y_after = bottom->GetFrame().y;
    check(std::fabs(bottom_y_before - 26.0) <= 1.0 && std::fabs(bottom_y_after - 56.0) <= 1.0,
          "Nested Column inside Absolute container relayouts on child preferred-size change");

    for (auto& lbl : labels) {
      abs_root->RemoveSubview(lbl);
    }
    abs_root->RemoveSubview(col);
    check(abs_root->GetSubviews().empty(), "Absolute container removed all children cleanly");
  }

  if (failures == 0) {
    std::cout << "view_api_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}

int main(int argc, char** argv) {
  const int result = CheckViews(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  // This standalone test owns the STA. Let every view leave scope before
  // draining the XAML dispatcher, while its message pump can still run.
  nativeapi::ShutdownWinUI3();
#endif
  return result;
}
