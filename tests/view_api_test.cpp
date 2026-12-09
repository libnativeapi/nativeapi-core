#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef _WIN32
#include <windows.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::Color;
using nativeapi::Label;
using nativeapi::Rectangle;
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

int main(int argc, char** argv) {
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

  ViewPointerEvent ptr_ev(9, ViewPointerEventKind::SecondaryDown, 125.5, 48.25, 3);
  check(ptr_ev.GetViewId() == 9 && ptr_ev.GetKind() == ViewPointerEventKind::SecondaryDown &&
            ptr_ev.GetRootX() == 125.5 && ptr_ev.GetRootY() == 48.25 && ptr_ev.GetModifiers() == 3 &&
            ptr_ev.GetTypeName() == "ViewPointerEvent",
        "ViewPointerEvent payload");

  ViewScrollEvent scroll_ev(11, 80.0, 90.0, -2.5, 12.0, 1);
  check(scroll_ev.GetViewId() == 11 && scroll_ev.GetRootX() == 80.0 &&
            scroll_ev.GetRootY() == 90.0 && scroll_ev.GetDeltaX() == -2.5 &&
            scroll_ev.GetDeltaY() == 12.0 && scroll_ev.GetModifiers() == 1 &&
            scroll_ev.GetTypeName() == "ViewScrollEvent",
        "ViewScrollEvent payload");

  ViewKeyEvent key_ev(13, 36, true, 8, "a");
  check(key_ev.GetViewId() == 13 && key_ev.GetKeyCode() == 36 && key_ev.IsKeyDown() &&
            key_ev.GetKeyDown() && key_ev.GetModifiers() == 8 && key_ev.GetCharacters() == "a" &&
            key_ev.GetTypeName() == "ViewKeyEvent",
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

  // MeasureText & GetBoundsInRoot.
  TextMeasureOptions measure_opts;
  measure_opts.font_size = 14.0;
  const Size empty_size = View::MeasureText("", measure_opts);
  check(empty_size.width == 0.0 && empty_size.height == 0.0, "MeasureText empty");
  const Size single_size = View::MeasureText("Hello world from nativeapi text layout", measure_opts);
  TextMeasureOptions wrap_opts = measure_opts;
  wrap_opts.max_width = 90.0;
  const Size wrapped_size =
      View::MeasureText("Hello world from nativeapi text layout", wrap_opts);
  check(single_size.width > 0.0 && single_size.height > 0.0 && wrapped_size.width <= 90.5 &&
            wrapped_size.height > single_size.height,
        "MeasureText width-driven wrapping");
  TextMeasureOptions limit_opts = wrap_opts;
  limit_opts.line_limit = 1;
  const Size limited_size =
      View::MeasureText("Hello world from nativeapi text layout", limit_opts);
  check(limited_size.height < wrapped_size.height, "MeasureText line_limit");

  auto root_box = std::make_shared<View>();
  root_box->SetFrame(Rectangle{40, 50, 300, 200});
  auto mid_box = std::make_shared<View>();
  mid_box->SetFrame(Rectangle{10, 20, 150, 100});
  auto leaf_box = std::make_shared<View>();
  leaf_box->SetFrame(Rectangle{5, 15, 60, 30});
  mid_box->AddSubview(leaf_box);
  root_box->AddSubview(mid_box);
  const Rectangle leaf_in_root = leaf_box->GetBoundsInRoot();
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
      ViewFrameUpdate{batch_a->GetId(), Rectangle{12, 24, 110, 44}},
      ViewFrameUpdate{99999999u, Rectangle{1, 2, 3, 4}},
      ViewFrameUpdate{dead_id, Rectangle{5, 6, 7, 8}},
      ViewFrameUpdate{batch_b->GetId(), Rectangle{30, 80, 90, 36}},
  });
  const Rectangle fa = batch_a->GetFrame();
  const Rectangle fb = batch_b->GetFrame();
  check(std::fabs(fa.x - 12.0) <= 1.0 && std::fabs(fa.y - 24.0) <= 1.0 &&
            std::fabs(fa.width - 110.0) <= 1.0 && std::fabs(fa.height - 44.0) <= 1.0,
        "View::SetFrames applies frame to batch_a");
  check(std::fabs(fb.x - 30.0) <= 1.0 && std::fabs(fb.y - 80.0) <= 1.0 &&
            std::fabs(fb.width - 90.0) <= 1.0 && std::fabs(fb.height - 36.0) <= 1.0,
        "View::SetFrames applies frame to batch_b while skipping stale/destroyed IDs");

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
  label->SetLineLimit(2);
  label->SetLineSpacing(4.0);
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

  if (failures == 0) {
    std::cout << "view_api_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
