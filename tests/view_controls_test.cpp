#include "../src/application.h"
#include "../src/view.h"
#include "../src/view_controls.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

using nativeapi::Application;
using nativeapi::Checkbox;
using nativeapi::Picker;
using nativeapi::ProgressBar;
using nativeapi::Separator;
using nativeapi::SeparatorOrientation;
using nativeapi::Size;
using nativeapi::Slider;
using nativeapi::Toggle;
using nativeapi::View;
using nativeapi::Window;

namespace {

bool ApproxEqual(double actual, double expected, double tolerance = 0.01) {
  return std::isfinite(actual) && std::fabs(actual - expected) <= tolerance;
}

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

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
    std::cout << "view_controls_test: View unsupported on this platform (skipped runtime checks)"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{400.0, 300.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window GetContentView returns root View");

  if (root) {
    auto toggle = std::make_shared<Toggle>(false);
    check(!toggle->IsChecked(), "Toggle initial state false");
    toggle->SetChecked(true);
    toggle->SetChangedHandler([](bool) {});
    toggle->SetChangedHandler(std::nullopt);
    root->AddSubview(toggle);
    const Size toggle_size = toggle->GetIntrinsicSize();
    check(toggle->IsChecked() && toggle_size.width > 0.0 && toggle_size.height > 0.0,
          "Toggle state, handler clear, and positive intrinsic size");

    auto checkbox = std::make_shared<Checkbox>("Enable sync", false);
    check(checkbox->GetText() == "Enable sync" && !checkbox->IsChecked(),
          "Checkbox initial state");
    checkbox->SetChecked(true);
    checkbox->SetText("Enable live sync");
    checkbox->SetChangedHandler([](bool) {});
    checkbox->SetChangedHandler(std::nullopt);
    root->AddSubview(checkbox);
    const Size checkbox_size = checkbox->GetIntrinsicSize();
    check(checkbox->IsChecked() && checkbox->GetText() == "Enable live sync" &&
              checkbox_size.width > 0.0 && checkbox_size.height > 0.0,
          "Checkbox state, handler clear, and positive intrinsic size");

    auto slider = std::make_shared<Slider>(0.0, 100.0, 25.0);
    slider->SetStep(5.0);
    slider->SetValue(45.0);
    check(ApproxEqual(slider->GetMinimumValue(), 0.0) &&
              ApproxEqual(slider->GetMaximumValue(), 100.0) &&
              ApproxEqual(slider->GetStep(), 5.0) && ApproxEqual(slider->GetValue(), 45.0),
          "Slider range, step, and value");
    slider->SetValue(999.0);
    check(ApproxEqual(slider->GetValue(), 100.0), "Slider upper bound clamp");
    slider->SetValue(-50.0);
    check(ApproxEqual(slider->GetValue(), 0.0), "Slider lower bound clamp");
    slider->SetValueChangedHandler([](double) {});
    slider->SetValueChangedHandler(std::nullopt);
    root->AddSubview(slider);
    const Size slider_size = slider->GetIntrinsicSize();
    check(slider_size.width > 0.0 && slider_size.height > 0.0, "Slider positive intrinsic size");

    auto picker = std::make_shared<Picker>();
    picker->SetItems({"Alpha", "Beta", "Gamma"});
    picker->SetSelectedIndex(1);
    picker->SetSelectionChangedHandler([](int) {});
    picker->SetSelectionChangedHandler(std::nullopt);
    root->AddSubview(picker);
    const Size picker_size = picker->GetIntrinsicSize();
    check(picker->GetItems().size() == 3 && picker->GetSelectedIndex() == 1 &&
              picker_size.width > 0.0 && picker_size.height > 0.0,
          "Picker items, selection, handler clear, and positive intrinsic size");

    auto progress = std::make_shared<ProgressBar>(0.4);
    progress->SetValue(0.65);
    check(ApproxEqual(progress->GetValue(), 0.65) && !progress->IsIndeterminate(),
          "ProgressBar value set");
    progress->SetValue(2.5);
    check(ApproxEqual(progress->GetValue(), 1.0), "ProgressBar upper clamp");
    progress->SetValue(-1.0);
    check(ApproxEqual(progress->GetValue(), 0.0), "ProgressBar lower clamp");
    progress->SetIndeterminate(true);
    check(progress->IsIndeterminate(), "ProgressBar SetIndeterminate(true)");
    progress->SetIndeterminate(false);
    root->AddSubview(progress);
    const Size progress_size = progress->GetIntrinsicSize();
    check(std::isfinite(progress_size.width) && progress_size.width >= 0.0 &&
              progress_size.height > 0.0,
          "ProgressBar non-negative width and positive intrinsic height");

    auto h_sep = std::make_shared<Separator>();
    check(h_sep->GetOrientation() == SeparatorOrientation::Horizontal,
          "Separator defaults to Horizontal");
    root->AddSubview(h_sep);
    const Size h_sep_size = h_sep->GetIntrinsicSize();
    check(std::isfinite(h_sep_size.width) && h_sep_size.width >= 0.0 && h_sep_size.height > 0.0,
          "Horizontal Separator non-negative width and positive intrinsic height");
    h_sep->SetOrientation(SeparatorOrientation::Vertical);
    check(h_sep->GetOrientation() == SeparatorOrientation::Vertical,
          "Separator SetOrientation(Vertical)");
    const Size v_sep_size = h_sep->GetIntrinsicSize();
    check(v_sep_size.width > 0.0 && std::isfinite(v_sep_size.height) && v_sep_size.height >= 0.0,
          "Vertical Separator positive intrinsic width and non-negative height");

    auto v_sep = std::make_shared<Separator>(SeparatorOrientation::Vertical);
    check(v_sep->GetOrientation() == SeparatorOrientation::Vertical,
          "Separator constructed with Vertical orientation");
    root->AddSubview(v_sep);
  }

  window->Close();

  if (failures == 0) {
    std::cout << "view_controls_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
