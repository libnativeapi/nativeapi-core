// Regression test for Linux GTK multiline/vertical TextField sizing:
// verifies that GtkScrolledWindow's theme scrollbar minimum (~54px) never
// inflates compact vertical TextFields or their composed border containers
// while preserving editability, automatic vertical scrolling, intrinsic
// height sizing, and single-line/plain/disabled/secure variants.

#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"
#include "gtk_test_compat.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>

using nativeapi::Application;
using nativeapi::Color;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::TextField;
using nativeapi::View;
using nativeapi::Window;

namespace {

void MeasureWidget(GtkWidget* widget, int* min_w, int* nat_w, int* min_h, int* nat_h) {
#if GTK_MAJOR_VERSION >= 4
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, min_w, nat_w, nullptr, nullptr);
  gtk_widget_measure(widget, GTK_ORIENTATION_VERTICAL, -1, min_h, nat_h, nullptr, nullptr);
#else
  GtkRequisition min_req{};
  GtkRequisition nat_req{};
  gtk_widget_get_preferred_size(widget, &min_req, &nat_req);
  if (min_w) *min_w = min_req.width;
  if (nat_w) *nat_w = nat_req.width;
  if (min_h) *min_h = min_req.height;
  if (nat_h) *nat_h = nat_req.height;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  if (!GtkTestInit(&argc, &argv)) {
    std::cout << "textfield_vertical_size_linux_test: no GTK display; skipping." << std::endl;
    return 77;
  }

  Application::GetInstance();
  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{304.0, 240.0});
  auto root = window->GetContentView();
  if (!root) {
    std::cerr << "FAIL: missing root view" << std::endl;
    return 1;
  }

  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  // 1. Filled vertical multiline TextField inside a composed rounded-border
  // container (matching desktop.textInputs.textField.vertical.filled: container
  // 132x39 with 1px border & 6px radius, child 120x33 at (6, 3)).
  {
    auto chrome = std::make_shared<View>();
    chrome->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
    chrome->SetBorder(Color::FromRGBA(208, 208, 208, 255), 1.0);
    chrome->SetCornerRadius(6.0);
    chrome->SetFrame(Rectangle{10.0, 23.0, 132.0, 39.0});

    auto field = std::make_shared<TextField>("Short note\nLine two");
    field->SetMultiline(true);
    field->SetBordered(false);
    field->SetFontSize(12.0);
    field->SetPlaceholder("Summary...");
    field->SetFrame(Rectangle{6.0, 3.0, 120.0, 33.0});

    chrome->AddSubview(field);
    root->AddSubview(chrome);
    GtkTestPump();

    GtkWidget* field_widget = static_cast<GtkWidget*>(field->GetNativeObject());
    GtkWidget* chrome_widget = static_cast<GtkWidget*>(chrome->GetNativeObject());
    check(field_widget != nullptr && chrome_widget != nullptr,
          "vertical TextField and chrome container have native GTK widgets");

    if (field_widget && chrome_widget) {
      // Verify the GtkScrolledWindow uses EXTERNAL horizontally and AUTOMATIC
      // vertically with natural propagation disabled.
#if GTK_MAJOR_VERSION >= 4
      GtkWidget* scrolled = GTK_IS_OVERLAY(field_widget)
                                ? gtk_overlay_get_child(GTK_OVERLAY(field_widget))
                                : nullptr;
#else
      GtkWidget* scrolled =
          GTK_IS_BIN(field_widget) ? gtk_bin_get_child(GTK_BIN(field_widget)) : nullptr;
#endif
      check(scrolled != nullptr && GTK_IS_SCROLLED_WINDOW(scrolled),
            "multiline TextField wraps a GtkScrolledWindow");
      if (scrolled && GTK_IS_SCROLLED_WINDOW(scrolled)) {
        GtkPolicyType hpol = GTK_POLICY_ALWAYS;
        GtkPolicyType vpol = GTK_POLICY_ALWAYS;
        gtk_scrolled_window_get_policy(GTK_SCROLLED_WINDOW(scrolled), &hpol, &vpol);
        check(hpol == GTK_POLICY_EXTERNAL && vpol == GTK_POLICY_AUTOMATIC,
              "multiline TextField scrolled window policy is EXTERNAL/AUTOMATIC");
        check(gtk_scrolled_window_get_propagate_natural_width(GTK_SCROLLED_WINDOW(scrolled)) ==
                      FALSE &&
                  gtk_scrolled_window_get_propagate_natural_height(
                      GTK_SCROLLED_WINDOW(scrolled)) == FALSE,
              "multiline TextField scrolled window disables natural size propagation");
        check(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled)) != nullptr,
              "multiline TextField keeps vertical scroll adjustment");
      }

      // Unconstrained widget measurement must not impose a ~54px scrollbar floor.
      int req_w = -1, req_h = -1;
      gtk_widget_get_size_request(field_widget, &req_w, &req_h);
      gtk_widget_set_size_request(field_widget, -1, -1);
      int min_w = 0, nat_w = 0, min_h = 0, nat_h = 0;
      MeasureWidget(field_widget, &min_w, &nat_w, &min_h, &nat_h);
      gtk_widget_set_size_request(field_widget, req_w, req_h);
      check(min_w == 0 && min_h == 0,
            "unbordered multiline TextField widget minimum is 0x0 (got " + std::to_string(min_w) +
                "x" + std::to_string(min_h) + ")");

      // Framed measurement must honor 120x33 for the field and 132x39 for the
      // chrome container (must not inflate to ~54px / ~59px).
      int f_min_w = 0, f_nat_w = 0, f_min_h = 0, f_nat_h = 0;
      MeasureWidget(field_widget, &f_min_w, &f_nat_w, &f_min_h, &f_nat_h);
      check(f_min_w == 120 && f_min_h == 33,
            "framed vertical TextField measures 120x33 (got " + std::to_string(f_min_w) + "x" +
                std::to_string(f_min_h) + ")");

      int c_min_w = 0, c_nat_w = 0, c_min_h = 0, c_nat_h = 0;
      MeasureWidget(chrome_widget, &c_min_w, &c_nat_w, &c_min_h, &c_nat_h);
      check(c_min_w == 132 && c_min_h == 39,
            "framed vertical TextField chrome measures 132x39 (got " + std::to_string(c_min_w) +
                "x" + std::to_string(c_min_h) + ")");
    }

    // Multiline field remains editable and updates text cleanly.
    check(field->IsEditable() && field->IsMultiline() && !field->IsBordered(),
          "vertical TextField remains editable, multiline, and unbordered");
    field->SetText("Short note\nLine two\nLine three");
    check(field->GetText() == "Short note\nLine two\nLine three",
          "vertical TextField accepts multiline edits");

    // 2. Intrinsic sizing reflects actual text line count rather than 0 or ~54px.
    const Size s3 = field->GetIntrinsicSize();
    field->SetText("Short note\nLine two");
    const Size s2 = field->GetIntrinsicSize();
    field->SetText("Short note");
    const Size s1 = field->GetIntrinsicSize();
    field->SetText("");
    const Size s0 = field->GetIntrinsicSize();

    check(s0.width == 0.0 && s0.height > 0.0 && s0.height < 30.0,
          "empty multiline TextField has positive 1-line intrinsic height (" +
              std::to_string(s0.height) + ")");
    check(s1.width == 0.0 && s1.height > 0.0 && s1.height < 30.0,
          "1-line multiline TextField has positive intrinsic height (" +
              std::to_string(s1.height) + ")");
    check(s2.width == 0.0 && s2.height > s1.height && s2.height < 45.0,
          "2-line multiline TextField intrinsic height grows above 1-line and stays below 45pt (" +
              std::to_string(s2.height) + ")");
    check(s3.width == 0.0 && s3.height > s2.height,
          "3-line multiline TextField intrinsic height grows above 2-line (" +
              std::to_string(s3.height) + ")");

    root->RemoveSubview(chrome);
  }

  // 3. Single-line, plain, disabled, secure, and bordered variants remain intact.
  {
    auto single = std::make_shared<TextField>("Studio Alpha");
    single->SetFontSize(12.0);
    single->SetBordered(false);
    single->SetFrame(Rectangle{6.0, 3.0, 120.0, 18.0});
    root->AddSubview(single);
    GtkTestPump();
    const Size single_size = single->GetIntrinsicSize();
    check(single_size.height > 0.0 && single_size.height < 30.0,
          "single-line unbordered TextField keeps compact intrinsic height (" +
              std::to_string(single_size.height) + ")");

    single->SetEnabled(false);
    check(!single->IsEnabled(), "TextField disabled state preserved");
    single->SetEnabled(true);

    single->SetSecure(true);
    check(single->IsSecure() && !single->IsMultiline() && !single->IsBordered(),
          "secure single-line TextField preserves state");
    single->SetSecure(false);

    single->SetBordered(true);
    single->SetMultiline(true);
    check(single->IsMultiline() && single->IsBordered(),
          "bordered multiline TextField preserves bordered state");
    const Size bordered_multi = single->GetIntrinsicSize();
    check(bordered_multi.height > 0.0 && bordered_multi.height < 40.0,
          "bordered 1-line multiline TextField keeps compact intrinsic height (" +
              std::to_string(bordered_multi.height) + ")");

    single->SetMultiline(false);
    check(!single->IsMultiline() && single->GetText() == "Studio Alpha",
          "toggling multiline back to single-line preserves text");

    root->RemoveSubview(single);
  }

  window->Close();
  GtkTestPump();

  if (failures == 0) {
    std::cout << "textfield_vertical_size_linux_test: all passed (GTK " << GTK_MAJOR_VERSION << ")"
              << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
