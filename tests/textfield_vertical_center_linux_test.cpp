// Regression test for Linux GTK4 single-line TextField vertical centering inside
// bordered containers: verifies that GtkFixed child placement compensates for
// GTK 4's CSS border inset so single-line TextFields, SecureFields, small
// variants, focused 2px borders, and multiline 40pt TextFields stay aligned to
// the container's border-box frame without vertical shift, horizontal shift, or
// height inflation, while preserving plain/borderless styles and editability.

#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"
#include "gtk_test_compat.h"

#include <chrono>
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
using nativeapi::ViewDiagnostics;
using nativeapi::Window;

namespace {

bool Near(double a, double b, double eps = 0.5) {
  return std::fabs(a - b) <= eps;
}

bool IsWidgetAllocated(GtkWidget* widget) {
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return false;
  }
#if GTK_MAJOR_VERSION >= 4
  return gtk_widget_get_realized(widget) && gtk_widget_get_width(widget) > 0 &&
         gtk_widget_get_height(widget) > 0;
#else
  GtkAllocation alloc{};
  gtk_widget_get_allocation(widget, &alloc);
  return gtk_widget_get_realized(widget) && alloc.width > 1 && alloc.height > 1;
#endif
}

// A size from the preceding frame is still readable immediately after a
// border change. Wait for GTK to process a new layout before sampling.
bool PumpUntilAllocated(GtkWidget* widget, int max_ms = 1000) {
  auto* clock = gtk_widget_get_frame_clock(widget);
  const auto before = clock ? gdk_frame_clock_get_frame_counter(clock) : -1;
  gtk_widget_queue_allocate(widget);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(max_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    GtkTestPump();
    clock = gtk_widget_get_frame_clock(widget);
    if (clock && gdk_frame_clock_get_frame_counter(clock) > before && IsWidgetAllocated(widget)) {
      return true;
    }
    g_usleep(1000);
  }
  return false;
}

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

#if GTK_MAJOR_VERSION >= 4
bool ReadRawFixedPos(GtkWidget* parent, GtkWidget* child, int* out_x, int* out_y) {
  if (!parent || !child || !GTK_IS_FIXED(parent)) {
    return false;
  }
  GskTransform* transform = gtk_fixed_get_child_transform(GTK_FIXED(parent), child);
  if (!transform) {
    *out_x = 0;
    *out_y = 0;
    return true;
  }
  if (gsk_transform_get_category(transform) >= GSK_TRANSFORM_CATEGORY_2D) {
    float xx = 1.0f, yx = 0.0f, xy = 0.0f, yy = 1.0f, dx = 0.0f, dy = 0.0f;
    gsk_transform_to_2d(transform, &xx, &yx, &xy, &yy, &dx, &dy);
    *out_x = static_cast<int>(std::lround(dx));
    *out_y = static_cast<int>(std::lround(dy));
    return true;
  }
  double px = 0.0;
  double py = 0.0;
  gtk_fixed_get_child_position(GTK_FIXED(parent), child, &px, &py);
  *out_x = static_cast<int>(std::lround(px));
  *out_y = static_cast<int>(std::lround(py));
  return true;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (!GtkTestInit(&argc, &argv)) {
    std::cout << "textfield_vertical_center_linux_test: no GTK display; skipping." << std::endl;
    return 77;
  }

  Application::GetInstance();
  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{320.0, 260.0});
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

  // 1. Regular single-line rounded TextField (1px resting border -> 2px focused border -> 1px -> 0px).
  auto chrome = std::make_shared<View>();
  chrome->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
  chrome->SetCornerRadius(6.0);
  chrome->SetFrame(Rectangle{10.0, 20.0, 132.0, 24.0});

  auto field = std::make_shared<TextField>("Studio Alpha");
  field->SetBordered(false);
  field->SetFontSize(13.0);
  field->SetFrame(Rectangle{6.0, 3.0, 120.0, 18.0});
  chrome->AddSubview(field);
  root->AddSubview(chrome);

  // 2. Small single-line rounded TextField (1px border, 19pt chrome, 15pt field).
  auto small_chrome = std::make_shared<View>();
  small_chrome->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  small_chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
  small_chrome->SetCornerRadius(5.0);
  small_chrome->SetFrame(Rectangle{160.0, 20.0, 132.0, 19.0});

  auto small_field = std::make_shared<TextField>("v2.4");
  small_field->SetBordered(false);
  small_field->SetFontSize(11.0);
  small_field->SetFrame(Rectangle{5.0, 2.0, 122.0, 15.0});
  small_chrome->AddSubview(small_field);
  root->AddSubview(small_chrome);

  // 3. Borderless plainSurface container (0px border) must remain untouched.
  auto plain_surface = std::make_shared<View>();
  plain_surface->SetBackgroundColor(Color::FromRGBA(240, 240, 240, 255));
  plain_surface->SetCornerRadius(6.0);
  plain_surface->SetFrame(Rectangle{10.0, 64.0, 132.0, 28.0});

  auto plain_field = std::make_shared<TextField>("tokens");
  plain_field->SetBordered(false);
  plain_field->SetFontSize(13.0);
  plain_field->SetFrame(Rectangle{8.0, 5.0, 116.0, 18.0});
  plain_surface->AddSubview(plain_field);
  root->AddSubview(plain_surface);

  // 4. Secure single-line rounded TextField (1px border).
  auto secure_chrome = std::make_shared<View>();
  secure_chrome->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  secure_chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
  secure_chrome->SetCornerRadius(6.0);
  secure_chrome->SetFrame(Rectangle{160.0, 64.0, 132.0, 24.0});

  auto secure_field = std::make_shared<TextField>("secretpass");
  secure_field->SetBordered(false);
  secure_field->SetSecure(true);
  secure_field->SetFontSize(13.0);
  secure_field->SetFrame(Rectangle{6.0, 3.0, 120.0, 18.0});
  secure_chrome->AddSubview(secure_field);
  root->AddSubview(secure_chrome);

  // 5. Multiline 40pt vertical TextField (1px border) preserves 40pt height and alignment.
  auto multi_chrome = std::make_shared<View>();
  multi_chrome->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  multi_chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
  multi_chrome->SetCornerRadius(6.0);
  multi_chrome->SetFrame(Rectangle{10.0, 112.0, 132.0, 40.0});

  auto multi_field = std::make_shared<TextField>("Short note\nLine two");
  multi_field->SetMultiline(true);
  multi_field->SetBordered(false);
  multi_field->SetFontSize(12.0);
  multi_field->SetFrame(Rectangle{6.0, 3.0, 120.0, 34.0});
  multi_chrome->AddSubview(multi_field);
  root->AddSubview(multi_chrome);

  window->Show();

  GtkWidget* chrome_w = static_cast<GtkWidget*>(chrome->GetNativeObject());
  GtkWidget* field_w = static_cast<GtkWidget*>(field->GetNativeObject());
  check(PumpUntilAllocated(field_w), "GTK completed layout after changing the field");

  // Logical GetFrame() always reports border-box coordinates.
  {
    const Rectangle f = field->GetFrame();
    check(Near(f.x, 6.0) && Near(f.y, 3.0) && Near(f.width, 120.0) && Near(f.height, 18.0),
          "regular single-line TextField GetFrame() stays in border-box coords (got " +
              std::to_string(f.x) + "," + std::to_string(f.y) + "," + std::to_string(f.width) +
              "x" + std::to_string(f.height) + ")");
  }

#if GTK_MAJOR_VERSION >= 4
  // Raw GtkFixed child coordinates compensate for 1px resting border (6-1=5, 3-1=2).
  GtkWidget* small_chrome_w = static_cast<GtkWidget*>(small_chrome->GetNativeObject());
  GtkWidget* small_field_w = static_cast<GtkWidget*>(small_field->GetNativeObject());
  GtkWidget* plain_surface_w = static_cast<GtkWidget*>(plain_surface->GetNativeObject());
  GtkWidget* plain_field_w = static_cast<GtkWidget*>(plain_field->GetNativeObject());
  GtkWidget* multi_chrome_w = static_cast<GtkWidget*>(multi_chrome->GetNativeObject());
  GtkWidget* multi_field_w = static_cast<GtkWidget*>(multi_field->GetNativeObject());
  {
    int rx = 0, ry = 0;
    check(ReadRawFixedPos(chrome_w, field_w, &rx, &ry) && rx == 5 && ry == 2,
          "GTK4 1px bordered container subtracts border inset from GtkFixed child pos (got " +
              std::to_string(rx) + "," + std::to_string(ry) + ")");
    check(ReadRawFixedPos(small_chrome_w, small_field_w, &rx, &ry) && rx == 4 && ry == 1,
          "GTK4 small 1px bordered container subtracts border inset (got " + std::to_string(rx) +
              "," + std::to_string(ry) + ")");
    check(ReadRawFixedPos(plain_surface_w, plain_field_w, &rx, &ry) && rx == 8 && ry == 5,
          "GTK4 borderless container leaves GtkFixed child pos unchanged (got " +
              std::to_string(rx) + "," + std::to_string(ry) + ")");
    check(ReadRawFixedPos(multi_chrome_w, multi_field_w, &rx, &ry) && rx == 5 && ry == 2,
          "GTK4 multiline 40pt 1px bordered container compensates GtkFixed child pos (got " +
              std::to_string(rx) + "," + std::to_string(ry) + ")");
  }
#endif

  // When realized/allocated, root bounds of every child must be symmetrically centered inside its
  // container border box (zero +border_width downward/rightward shift).
  if (IsWidgetAllocated(chrome_w) && IsWidgetAllocated(field_w)) {
    const Rectangle cr = chrome->GetBoundsInRoot();
    const Rectangle fr = field->GetBoundsInRoot();
    const double chrome_cy = cr.y + cr.height * 0.5;
    const double field_cy = fr.y + fr.height * 0.5;
    check(Near(cr.width, 132.0) && Near(cr.height, 24.0),
          "resting 1px chrome boundsInRoot stays 132x24 (got " + std::to_string(cr.width) + "x" +
              std::to_string(cr.height) + ")");
    check(Near(fr.x, cr.x + 6.0) && Near(fr.y, cr.y + 3.0) && Near(field_cy, chrome_cy),
          "resting 1px single-line TextField centered in chrome border box (field y=" +
              std::to_string(fr.y) + ", expected " + std::to_string(cr.y + 3.0) + ", dy=" +
              std::to_string(field_cy - chrome_cy) + ")");

    const ViewDiagnostics cdiag = chrome->GetDiagnostics();
    const ViewDiagnostics fdiag = field->GetDiagnostics();
    check(Near(cdiag.actual_frame.width, 132.0) && Near(cdiag.actual_frame.height, 24.0),
          "chrome diagnostics actual_frame reports border-box 132x24 (got " +
              std::to_string(cdiag.actual_frame.width) + "x" +
              std::to_string(cdiag.actual_frame.height) + ")");
    check(Near(fdiag.actual_frame.x, 6.0) && Near(fdiag.actual_frame.y, 3.0),
          "field diagnostics actual_frame reports border-box origin 6,3 (got " +
              std::to_string(fdiag.actual_frame.x) + "," + std::to_string(fdiag.actual_frame.y) +
              ")");

    const Rectangle scr = small_chrome->GetBoundsInRoot();
    const Rectangle sfr = small_field->GetBoundsInRoot();
    check(Near(scr.height, 19.0) && Near(sfr.x, scr.x + 5.0) && Near(sfr.y, scr.y + 2.0) &&
              Near(sfr.y + sfr.height * 0.5, scr.y + scr.height * 0.5),
          "small 1px TextField centered inside 19pt chrome (field y=" + std::to_string(sfr.y) +
              ", expected " + std::to_string(scr.y + 2.0) + ")");

    const Rectangle psr = plain_surface->GetBoundsInRoot();
    const Rectangle pfr = plain_field->GetBoundsInRoot();
    check(Near(pfr.x, psr.x + 8.0) && Near(pfr.y, psr.y + 5.0) &&
              Near(pfr.y + pfr.height * 0.5, psr.y + psr.height * 0.5),
          "borderless plainSurface TextField remains centered");

    const Rectangle sec_cr = secure_chrome->GetBoundsInRoot();
    const Rectangle sec_fr = secure_field->GetBoundsInRoot();
    check(Near(sec_fr.x, sec_cr.x + 6.0) && Near(sec_fr.y, sec_cr.y + 3.0) &&
              Near(sec_fr.y + sec_fr.height * 0.5, sec_cr.y + sec_cr.height * 0.5),
          "secure TextField centered inside 1px chrome");

    const Rectangle mcr = multi_chrome->GetBoundsInRoot();
    const Rectangle mfr = multi_field->GetBoundsInRoot();
    check(Near(mcr.height, 40.0) && Near(mfr.height, 34.0) && Near(mfr.x, mcr.x + 6.0) &&
              Near(mfr.y, mcr.y + 3.0),
          "multiline 40pt TextField preserves 40pt chrome and exact child placement (chrome h=" +
              std::to_string(mcr.height) + ", field y=" + std::to_string(mfr.y) + ")");
  }

  // 6. Focus border thickening (1px -> 2px -> 1px -> 0px) and batched updates keep field centered
  // without jumping or inflating the 24pt chrome to 25pt.
  {
    chrome->SetBorder(Color::FromRGBA(0, 122, 255, 217), 2.0);
    check(PumpUntilAllocated(field_w), "GTK completed layout after changing the field");

    int min_w = 0, nat_w = 0, min_h = 0, nat_h = 0;
    MeasureWidget(chrome_w, &min_w, &nat_w, &min_h, &nat_h);
    check(min_w == 132 && min_h == 24,
          "focused 2px bordered chrome measures 132x24 without inflating to 25pt (got " +
              std::to_string(min_w) + "x" + std::to_string(min_h) + ")");

#if GTK_MAJOR_VERSION >= 4
    int rx = 0, ry = 0;
    check(ReadRawFixedPos(chrome_w, field_w, &rx, &ry) && rx == 4 && ry == 1,
          "GTK4 2px focused border adjusts GtkFixed child pos to (4,1) (got " + std::to_string(rx) +
              "," + std::to_string(ry) + ")");
#endif

    const Rectangle f = field->GetFrame();
    check(Near(f.x, 6.0) && Near(f.y, 3.0),
          "focused 2px border preserves logical GetFrame() (6,3)");

    if (IsWidgetAllocated(chrome_w) && IsWidgetAllocated(field_w)) {
      const Rectangle cr = chrome->GetBoundsInRoot();
      const Rectangle fr = field->GetBoundsInRoot();
      check(Near(cr.height, 24.0) && Near(fr.x, cr.x + 6.0) && Near(fr.y, cr.y + 3.0) &&
                Near(fr.y + fr.height * 0.5, cr.y + cr.height * 0.5),
            "focused 2px chrome stays 24pt tall with zero vertical/horizontal jump (chrome h=" +
                std::to_string(cr.height) + ", field y=" + std::to_string(fr.y) + ", expected " +
                std::to_string(cr.y + 3.0) + ")");
    }

    // Repeated border mutations inside View::BeginUpdates()/EndUpdates() must not double-shift.
    View::BeginUpdates();
    chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
    chrome->SetBorder(Color{0, 0, 0, 0}, 0.0);
    chrome->SetBorder(Color::FromRGBA(0, 0, 0, 41), 1.0);
    View::EndUpdates();
    check(PumpUntilAllocated(field_w), "GTK completed layout after changing the field");

#if GTK_MAJOR_VERSION >= 4
    check(ReadRawFixedPos(chrome_w, field_w, &rx, &ry) && rx == 5 && ry == 2,
          "batched border changes restore exact GtkFixed child pos (5,2) (got " +
              std::to_string(rx) + "," + std::to_string(ry) + ")");
#endif
    const Rectangle after_batch = field->GetFrame();
    check(Near(after_batch.x, 6.0) && Near(after_batch.y, 3.0),
          "batched border changes keep logical GetFrame() (6,3)");
  }

  // 7. Editable behavior, secure mode, and multiline toggle inside bordered chrome remain intact.
  {
    check(field->IsEditable() && !field->IsMultiline() && !field->IsBordered(),
          "single-line TextField remains editable and unbordered");
    field->SetText("Updated Alpha");
    check(field->GetText() == "Updated Alpha", "single-line TextField accepts text edits");

    check(secure_field->IsSecure() && secure_field->IsEditable(),
          "secure TextField remains secure and editable");

    multi_field->SetMultiline(false);
    GtkTestPump();
    check(!multi_field->IsMultiline() && multi_field->GetText() == "Short note\nLine two",
          "toggling multiline -> single-line preserves text");
#if GTK_MAJOR_VERSION >= 4
    GtkWidget* replaced_w = static_cast<GtkWidget*>(multi_field->GetNativeObject());
    int rx = 0, ry = 0;
    check(ReadRawFixedPos(multi_chrome_w, replaced_w, &rx, &ry) && rx == 5 && ry == 2,
          "ReplaceWidget inside 1px bordered chrome preserves compensated GtkFixed pos (5,2)");
#endif
    multi_field->SetMultiline(true);
    GtkTestPump();
    check(multi_field->IsMultiline() && multi_field->IsEditable(),
          "toggling single-line -> multiline restores editable multiline state");
  }

  window->Close();
  GtkTestPump();

  if (failures == 0) {
    std::cout << "textfield_vertical_center_linux_test: all passed (GTK " << GTK_MAJOR_VERSION
              << ")" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
