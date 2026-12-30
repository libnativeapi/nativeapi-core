#include "../src/application.h"
#include "../src/view.h"
#include "../src/view_controls.h"
#include "../src/window.h"

#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using nativeapi::Application;
using nativeapi::Brightness;
using nativeapi::Button;
using nativeapi::Checkbox;
using nativeapi::ControlKind;
using nativeapi::ControlMeasureOptions;
using nativeapi::ControlMeasureResult;
using nativeapi::Picker;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::TextField;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace {

const char* BackendName(ViewBackend backend) {
  return backend == ViewBackend::WinUI3 ? "WinUI3" : "Native";
}

void PrintComparison(const char* kind_name,
                     const char* case_name,
                     const ControlMeasureResult& m,
                     Size actual) {
  const double dw = m.natural_size.width - actual.width;
  const double dh = m.natural_size.height - actual.height;
  std::cout << std::fixed << std::setprecision(2) << "  [" << BackendName(m.backend)
            << " scale=" << m.scale_factor << "] " << kind_name << " (" << case_name
            << "): query=(" << m.natural_size.width << ", " << m.natural_size.height
            << ") actual=(" << actual.width << ", " << actual.height << ") delta=(" << dw << ", "
            << dh << ")";
  if (m.has_minimum_size) {
    std::cout << " min=(" << m.minimum_size.width << ", " << m.minimum_size.height << ")";
  } else {
    std::cout << " min=N/A";
  }
  if (m.has_content_insets) {
    std::cout << " insets=(" << m.content_insets.top << "," << m.content_insets.right << ","
              << m.content_insets.bottom << "," << m.content_insets.left << ")";
  } else {
    std::cout << " insets=N/A";
  }
  if (m.has_baseline) {
    std::cout << " baseline=" << m.baseline_from_top;
  } else {
    std::cout << " baseline=N/A";
  }
  std::cout << std::endl;
}

bool ApproxEqual(double a, double b, double tol) {
  return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= tol;
}

void CheckResultInvariants(const ControlMeasureResult& m,
                           ViewBackend expected_backend,
                           const char* context,
                           int& failures) {
  auto check = [&](bool ok, const char* detail) {
    if (!ok) {
      std::cerr << "FAIL [" << BackendName(expected_backend) << "] " << context << ": " << detail
                << std::endl;
      ++failures;
    }
  };
  check(m.valid, "result must be valid");
  check(m.backend == expected_backend, "result backend matches active window backend");
  check(std::isfinite(m.scale_factor) && m.scale_factor > 0.0, "scale_factor > 0");
  check(std::isfinite(m.natural_size.width) && m.natural_size.width > 0.0,
        "natural_size.width > 0");
  check(std::isfinite(m.natural_size.height) && m.natural_size.height > 0.0,
        "natural_size.height > 0");

  if (m.has_minimum_size) {
    check(m.minimum_size.width >= 0.0 && m.minimum_size.height >= 0.0,
          "minimum_size non-negative");
    check(m.minimum_size.width <= m.natural_size.width + 0.01 &&
              m.minimum_size.height <= m.natural_size.height + 0.01,
          "minimum_size <= natural_size");
  } else {
    check(m.minimum_size.width == 0.0 && m.minimum_size.height == 0.0,
          "unavailable minimum_size uses {0, 0} sentinel");
  }

  if (m.has_content_insets) {
    check(m.content_insets.top >= 0.0 && m.content_insets.right >= 0.0 &&
              m.content_insets.bottom >= 0.0 && m.content_insets.left >= 0.0,
          "content_insets non-negative");
    check(m.content_insets.left + m.content_insets.right <= m.natural_size.width + 0.05 &&
              m.content_insets.top + m.content_insets.bottom <= m.natural_size.height + 0.05,
          "content_insets fit inside natural_size");
  } else {
    check(m.content_insets.top == 0.0 && m.content_insets.right == 0.0 &&
              m.content_insets.bottom == 0.0 && m.content_insets.left == 0.0,
          "unavailable content_insets uses zero sentinel");
  }

  if (m.has_baseline) {
    check(m.baseline_from_top > 0.0 && m.baseline_from_top <= m.natural_size.height + 0.5,
          "baseline_from_top within (0, natural_size.height]");
  } else {
    check(m.baseline_from_top == -1.0, "unavailable baseline uses -1.0 sentinel");
  }
}

int RunBackendSuite(ViewBackend requested_backend) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL [" << BackendName(requested_backend) << "]: " << what << std::endl;
      ++failures;
    }
  };

  if (!View::SetDefaultBackend(requested_backend)) {
    std::cout << "control_measure_test: backend " << BackendName(requested_backend)
              << " unsupported in this build (skipped)" << std::endl;
    return 0;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{640.0, 480.0});
  auto root = window->GetContentView();
  if (!root) {
    std::cerr << "FAIL [" << BackendName(requested_backend) << "]: Window GetContentView null"
              << std::endl;
    window->Close();
    return 1;
  }
  const ViewBackend active_backend = root->GetBackend();
  if (active_backend != requested_backend) {
    std::cout << "control_measure_test: requested " << BackendName(requested_backend)
              << " fell back to " << BackendName(active_backend)
              << " (runtime unavailable; skipping backend-specific suite)" << std::endl;
    window->Close();
    return 0;
  }

  std::cout << "=== control_measure_test backend=" << BackendName(active_backend)
            << " ===" << std::endl;

  // Tolerance: same-backend, same-window measurements should closely match
  // newly created controls (allow 1.0 logical point for backend layout rounding).
  constexpr double kParityTol = 1.0;

  // 1. Button comparisons: empty, short/long English, Chinese, mixed, font sizes, family/weight.
  struct ButtonCase {
    const char* name;
    std::string text;
    double font_size;
    std::string font_family;
    int font_weight;
  };
  const std::vector<ButtonCase> button_cases = {
      {"empty", "", 0.0, "", 0},
      {"short-en", "OK", 0.0, "", 0},
      {"long-en", "Confirm and save all workspace configuration changes", 0.0, "", 0},
      {"short-zh", "确定", 0.0, "", 0},
      {"long-zh", "确认并保存当前窗口的全部主题与字体排版配置", 0.0, "", 0},
      {"mixed", "保存 Save Settings (2026)", 0.0, "", 0},
      {"size-11", "Save Changes", 11.0, "", 0},
      {"size-20", "Save Changes", 20.0, "", 0},
      {"size-28", "Save Changes", 28.0, "", 0},
      {"mono-bold", "Run Build", 15.0, "monospace", 700},
  };

  double btn_short_w = 0.0;
  double btn_long_w = 0.0;
  double btn_11_w = 0.0, btn_28_w = 0.0;
  double btn_11_h = 0.0;
  double btn_28_h = 0.0;
  for (const auto& tc : button_cases) {
    ControlMeasureOptions opts{};
    opts.kind = ControlKind::Button;
    opts.text = tc.text;
    opts.font_size = tc.font_size;
    opts.font_family = tc.font_family;
    opts.font_weight = tc.font_weight;

    const ControlMeasureResult measured = View::MeasureControl(opts, {}, window);
    CheckResultInvariants(measured, active_backend, tc.name, failures);

    auto actual_btn = std::make_shared<Button>(tc.text);
    if (tc.font_size > 0.0) actual_btn->SetFontSize(tc.font_size);
    if (!tc.font_family.empty()) actual_btn->SetFontFamily(tc.font_family);
    if (tc.font_weight > 0) actual_btn->SetFontWeight(tc.font_weight);
    root->AddSubview(actual_btn);
    const Size actual = actual_btn->GetIntrinsicSize();
    root->RemoveSubview(actual_btn);

    PrintComparison("Button", tc.name, measured, actual);
    check(ApproxEqual(measured.natural_size.width, actual.width, kParityTol) &&
              ApproxEqual(measured.natural_size.height, actual.height, kParityTol),
          ("Button natural_size parity for " + std::string(tc.name)).c_str());

    if (std::string(tc.name) == "short-en") btn_short_w = measured.natural_size.width;
    if (std::string(tc.name) == "long-en") btn_long_w = measured.natural_size.width;
    if (std::string(tc.name) == "size-11") {
      btn_11_h = measured.natural_size.height;
      btn_11_w = measured.natural_size.width;
    }
    if (std::string(tc.name) == "size-28") {
      btn_28_h = measured.natural_size.height;
      btn_28_w = measured.natural_size.width;
    }
  }
  check(btn_long_w > btn_short_w, "Button long title is wider than short title");
  // AppKit can keep native chrome at a fixed height across font sizes.
  check(btn_28_w > btn_11_w && btn_28_h >= btn_11_h, "Button respects font size");

  // 2. Checkbox comparisons: empty, short/long English & Chinese, mixed, checked/unchecked, font sizes.
  struct CheckboxCase {
    const char* name;
    std::string text;
    bool checked;
  };
  const std::vector<CheckboxCase> checkbox_cases = {
      {"empty-unchecked", "", false},
      {"empty-checked", "", true},
      {"short-en", "Sync", false},
      {"long-en", "Automatically synchronize preferences across devices", true},
      {"short-zh", "启用", false},
      {"long-zh", "启动时自动恢复上次会话窗口布局与缩放倍率", true},
      {"mixed", "启用 Auto-Save", false},
  };

  double cb_short_w = 0.0;
  double cb_long_w = 0.0;
  for (const auto& tc : checkbox_cases) {
    ControlMeasureOptions opts{};
    opts.kind = ControlKind::Checkbox;
    opts.text = tc.text;
    opts.checked = tc.checked;

    const ControlMeasureResult measured = View::MeasureControl(opts, {}, window);
    CheckResultInvariants(measured, active_backend, tc.name, failures);

    auto actual_cb = std::make_shared<Checkbox>(tc.text, tc.checked);
    root->AddSubview(actual_cb);
    const Size actual = actual_cb->GetIntrinsicSize();
    root->RemoveSubview(actual_cb);

    PrintComparison("Checkbox", tc.name, measured, actual);
    check(ApproxEqual(measured.natural_size.width, actual.width, kParityTol) &&
              ApproxEqual(measured.natural_size.height, actual.height, kParityTol),
          ("Checkbox natural_size parity for " + std::string(tc.name)).c_str());

    if (std::string(tc.name) == "short-en") cb_short_w = measured.natural_size.width;
    if (std::string(tc.name) == "long-en") cb_long_w = measured.natural_size.width;
  }
  check(cb_long_w > cb_short_w, "Checkbox long label is wider than short label");

  {
    ControlMeasureOptions small_cb{};
    small_cb.kind = ControlKind::Checkbox;
    small_cb.text = "Enable live sync";
    small_cb.font_size = 11.0;
    ControlMeasureOptions large_cb = small_cb;
    large_cb.font_size = 24.0;
    const ControlMeasureResult m_small = View::MeasureControl(small_cb, {}, window);
    const ControlMeasureResult m_large = View::MeasureControl(large_cb, {}, window);
    CheckResultInvariants(m_small, active_backend, "Checkbox size-11", failures);
    CheckResultInvariants(m_large, active_backend, "Checkbox size-24", failures);
    check(m_large.natural_size.width > m_small.natural_size.width &&
              m_large.natural_size.height > m_small.natural_size.height,
          "Checkbox grows with larger font_size");
  }

  // 3. Picker comparisons: empty, short/long options, Chinese/mixed options, selection & option changes.
  struct PickerCase {
    const char* name;
    std::vector<std::string> items;
    int selected_index;
  };
  const std::vector<PickerCase> picker_cases = {
      {"empty", {}, -1},
      {"short-en-none", {"A", "B", "C"}, -1},
      {"short-en-sel0", {"A", "B", "C"}, 0},
      {"long-en-sel1", {"Short", "A significantly longer dropdown option label for measurement"}, 1},
      {"zh-mixed", {"浅色", "深色模式 Dark", "跟随系统外观设置 (Automatic)"}, 2},
  };

  double picker_short_w = 0.0;
  double picker_long_w = 0.0;
  for (const auto& tc : picker_cases) {
    ControlMeasureOptions opts{};
    opts.kind = ControlKind::Picker;
    opts.selected_index = tc.selected_index;

    const ControlMeasureResult measured = View::MeasureControl(opts, tc.items, window);
    CheckResultInvariants(measured, active_backend, tc.name, failures);

    auto actual_picker = std::make_shared<Picker>();
    actual_picker->SetItems(tc.items);
    actual_picker->SetSelectedIndex(tc.selected_index);
    root->AddSubview(actual_picker);
    const Size actual = actual_picker->GetIntrinsicSize();
    root->RemoveSubview(actual_picker);

    PrintComparison("Picker", tc.name, measured, actual);
    check(ApproxEqual(measured.natural_size.width, actual.width, kParityTol) &&
              ApproxEqual(measured.natural_size.height, actual.height, kParityTol),
          ("Picker natural_size parity for " + std::string(tc.name)).c_str());

    if (std::string(tc.name) == "short-en-sel0") picker_short_w = measured.natural_size.width;
    if (std::string(tc.name) == "long-en-sel1") picker_long_w = measured.natural_size.width;
  }
  check(picker_long_w > picker_short_w, "Picker with long option is wider than short options");

  // Compare adding a wide option with the same selection and with the new option selected.
  {
    ControlMeasureOptions opts{};
    opts.kind = ControlKind::Picker;
    opts.selected_index = 0;
    const ControlMeasureResult before = View::MeasureControl(opts, {"One", "Two"}, window);
    const ControlMeasureResult expanded = View::MeasureControl(
        opts, {"One", "Two", "Extremely wide dropdown option for layout verification"}, window);
    const ControlMeasureResult after = View::MeasureControl(opts, {"One", "Two"}, window);
    auto live = std::make_shared<Picker>();
    live->SetItems({"One", "Two", "Extremely wide dropdown option for layout verification"});
    live->SetSelectedIndex(0);
    root->AddSubview(live);
    const Size unselected = live->GetIntrinsicSize();
    root->RemoveSubview(live);
    // GtkDropDown can size to the selected item alone.
    check(ApproxEqual(expanded.natural_size.width, unselected.width, kParityTol),
          "Picker width matches live control when an unselected option grows");
    opts.selected_index = 2;
    const ControlMeasureResult selected = View::MeasureControl(
        opts, {"One", "Two", "Extremely wide dropdown option for layout verification"}, window);
    check(selected.natural_size.width > before.natural_size.width,
          "Picker widens when a longer option is selected");
    check(ApproxEqual(after.natural_size.width, before.natural_size.width, 0.01) &&
              ApproxEqual(after.natural_size.height, before.natural_size.height, 0.01),
          "Picker shrinks back identically when longer option is removed");
  }

  // Picker font size scaling.
  {
    ControlMeasureOptions small_p{};
    small_p.kind = ControlKind::Picker;
    small_p.selected_index = 0;
    small_p.font_size = 11.0;
    ControlMeasureOptions large_p = small_p;
    large_p.font_size = 24.0;
    const std::vector<std::string> opts_list = {"Standard Option", "Another Choice"};
    const ControlMeasureResult m_small = View::MeasureControl(small_p, opts_list, window);
    const ControlMeasureResult m_large = View::MeasureControl(large_p, opts_list, window);
    CheckResultInvariants(m_small, active_backend, "Picker size-11", failures);
    CheckResultInvariants(m_large, active_backend, "Picker size-24", failures);
    check(m_large.natural_size.width > m_small.natural_size.width &&
              m_large.natural_size.height >= m_small.natural_size.height,
          "Picker grows with larger font_size");
  }

  // 4. Sanitization of non-finite / out-of-range options and null window fallback.
  {
    ControlMeasureOptions weird{};
    weird.kind = ControlKind::Button;
    weird.text = "Sanitized";
    weird.font_size = std::numeric_limits<double>::quiet_NaN();
    weird.font_weight = -50;
    weird.selected_index = 999;
    const ControlMeasureResult res = View::MeasureControl(weird, {}, nullptr);
    CheckResultInvariants(res, active_backend, "Sanitized null-window Button", failures);
  }

  // 5. Theme switching and (on Linux) live system font switching produce valid updated results.
  {
    const Brightness orig_win_b = window->GetBrightness();
    if (Window::IsBrightnessSupported()) {
      window->SetBrightness(Brightness::Dark);
      ControlMeasureOptions opts{};
      opts.kind = ControlKind::Button;
      opts.text = "Theme Check";
      const ControlMeasureResult dark_m = View::MeasureControl(opts, {}, window);
      CheckResultInvariants(dark_m, active_backend, "Dark theme Button", failures);

      window->SetBrightness(Brightness::Light);
      const ControlMeasureResult light_m = View::MeasureControl(opts, {}, window);
      CheckResultInvariants(light_m, active_backend, "Light theme Button", failures);

      window->SetBrightness(orig_win_b);
    }

#if defined(__linux__) && !defined(__ANDROID__)
    if (GtkSettings* settings = gtk_settings_get_default()) {
      gchar* orig_font = nullptr;
      g_object_get(settings, "gtk-font-name", &orig_font, nullptr);

      g_object_set(settings, "gtk-font-name", "Sans 9", nullptr);
      ControlMeasureOptions opts{};
      opts.kind = ControlKind::Button;
      opts.text = "Dynamic System Font";
      const ControlMeasureResult small_sys = View::MeasureControl(opts, {}, window);

      g_object_set(settings, "gtk-font-name", "Sans 20", nullptr);
      const ControlMeasureResult large_sys = View::MeasureControl(opts, {}, window);

      auto live_btn = std::make_shared<Button>("Dynamic System Font");
      root->AddSubview(live_btn);
      const Size live_large = live_btn->GetIntrinsicSize();
      root->RemoveSubview(live_btn);

      std::cout << "GTK font change: small=" << small_sys.natural_size.width << "x"
                << small_sys.natural_size.height << " large=" << large_sys.natural_size.width
                << "x" << large_sys.natural_size.height << " live=" << live_large.width
                << "x" << live_large.height << std::endl;
      if (orig_font) {
        g_object_set(settings, "gtk-font-name", orig_font, nullptr);
        g_free(orig_font);
      }

      CheckResultInvariants(small_sys, active_backend, "GTK live font 9pt", failures);
      CheckResultInvariants(large_sys, active_backend, "GTK live font 20pt", failures);
      check(large_sys.natural_size.width > small_sys.natural_size.width &&
                large_sys.natural_size.height > small_sys.natural_size.height,
            "MeasureControl picks up live GtkSettings font change immediately");
      check(ApproxEqual(large_sys.natural_size.width, live_large.width, kParityTol) &&
                ApproxEqual(large_sys.natural_size.height, live_large.height, kParityTol),
            "MeasureControl matches newly created Button after live system font change");
    }
#endif
  }

  // 6. Repeated queries must not mutate existing controls, focus, or window visibility.
  {
    auto existing_btn = std::make_shared<Button>("Existing Button");
    existing_btn->SetFrame(nativeapi::Rectangle{10.0, 10.0, 140.0, 32.0});
    auto existing_cb = std::make_shared<Checkbox>("Existing Check", true);
    existing_cb->SetFrame(nativeapi::Rectangle{10.0, 50.0, 160.0, 24.0});
    auto existing_picker = std::make_shared<Picker>();
    existing_picker->SetItems({"First", "Second"});
    existing_picker->SetSelectedIndex(1);
    existing_picker->SetFrame(nativeapi::Rectangle{10.0, 84.0, 140.0, 32.0});
    auto existing_field = std::make_shared<TextField>("Keep me");
    existing_field->SetFrame(nativeapi::Rectangle{10.0, 126.0, 180.0, 28.0});

    root->AddSubview(existing_btn);
    root->AddSubview(existing_cb);
    root->AddSubview(existing_picker);
    root->AddSubview(existing_field);

    const bool visible_before = window->IsVisible();
    const bool win_focused_before = window->IsFocused();
    const size_t subview_count_before = root->GetSubviewCount();
    const bool field_focused_before = existing_field->IsFocused();
    const nativeapi::Rectangle btn_frame_before = existing_btn->GetFrame();

    for (int i = 0; i < 60; ++i) {
      ControlMeasureOptions opts{};
      if (i % 3 == 0) {
        opts.kind = ControlKind::Button;
        opts.text = "Repeat " + std::to_string(i);
        opts.font_size = 12.0 + (i % 5) * 2.0;
        const auto m = View::MeasureControl(opts, {}, window);
        if (!m.valid) ++failures;
      } else if (i % 3 == 1) {
        opts.kind = ControlKind::Checkbox;
        opts.text = "Check " + std::to_string(i);
        opts.checked = (i % 2) == 0;
        const auto m = View::MeasureControl(opts, {}, window);
        if (!m.valid) ++failures;
      } else {
        opts.kind = ControlKind::Picker;
        opts.selected_index = i % 2;
        const auto m = View::MeasureControl(opts, {"Item A", "Longer Item B"}, window);
        if (!m.valid) ++failures;
      }
    }

    check(window->IsVisible() == visible_before, "window visibility unchanged after repeated queries");
    check(window->IsFocused() == win_focused_before, "window focus unchanged after repeated queries");
    check(root->GetSubviewCount() == subview_count_before,
          "root subview count unchanged after repeated queries");
    check(existing_field->IsFocused() == field_focused_before,
          "child control focus unchanged after repeated queries");
    check(existing_btn->GetText() == "Existing Button" && existing_cb->IsChecked() &&
              existing_picker->GetSelectedIndex() == 1 && existing_field->GetText() == "Keep me",
          "existing controls state unchanged after repeated queries");
    const nativeapi::Rectangle btn_frame_after = existing_btn->GetFrame();
    check(ApproxEqual(btn_frame_after.x, btn_frame_before.x, 0.01) &&
              ApproxEqual(btn_frame_after.y, btn_frame_before.y, 0.01) &&
              ApproxEqual(btn_frame_after.width, btn_frame_before.width, 0.01) &&
              ApproxEqual(btn_frame_after.height, btn_frame_before.height, 0.01),
          "existing control frame unchanged after repeated queries");
  }

  // 7. Releasing internal measurement resources is idempotent and subsequent queries recover cleanly.
  {
    ControlMeasureOptions btn_opts{};
    btn_opts.kind = ControlKind::Button;
    btn_opts.text = "Release Roundtrip";
    const ControlMeasureResult before_release = View::MeasureControl(btn_opts, {}, window);

    View::ReleaseControlMeasureResources();
    View::ReleaseControlMeasureResources();  // idempotent

    const ControlMeasureResult after_release = View::MeasureControl(btn_opts, {}, window);
    CheckResultInvariants(after_release, active_backend, "Post-release Button", failures);
    check(ApproxEqual(after_release.natural_size.width, before_release.natural_size.width, 0.01) &&
              ApproxEqual(after_release.natural_size.height, before_release.natural_size.height,
                          0.01),
          "MeasureControl returns identical results after ReleaseControlMeasureResources()");

    ControlMeasureOptions picker_opts{};
    picker_opts.kind = ControlKind::Picker;
    picker_opts.selected_index = 1;
    const ControlMeasureResult picker_after =
        View::MeasureControl(picker_opts, {"Alpha", "Beta"}, window);
    CheckResultInvariants(picker_after, active_backend, "Post-release Picker", failures);

    View::ReleaseControlMeasureResources();
  }

  window->Close();
  return failures;
}

int CheckControlMeasure(int argc, char** argv) {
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
    ControlMeasureOptions opts{};
    opts.kind = ControlKind::Button;
    opts.text = "Unsupported";
    const ControlMeasureResult res = View::MeasureControl(opts);
    View::ReleaseControlMeasureResources();
    if (res.valid || res.has_minimum_size || res.has_content_insets || res.has_baseline ||
        res.baseline_from_top != -1.0) {
      std::cerr << "FAIL: unsupported platform must return invalid ControlMeasureResult"
                << std::endl;
      return 1;
    }
    std::cout << "control_measure_test: View unsupported on this platform (verified invalid result)"
              << std::endl;
    return 0;
  }

  int failures = 0;
  failures += RunBackendSuite(ViewBackend::Native);
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    failures += RunBackendSuite(ViewBackend::WinUI3);
  }
  View::ReleaseControlMeasureResources();

  if (failures == 0) {
    std::cout << "PASS: control_measure_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: control_measure_test (" << failures << " failure(s))" << std::endl;
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  const int result = CheckControlMeasure(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  return result;
}
