// A discrete family with no extra-bold face should gain ink without changing
// layout. Test the rendered label, including clearing stale CSS on reuse.
#include "../src/application.h"
#include "../src/font_manager.h"
#include "../src/view.h"
#include "../src/window.h"
#include "gtk_test_compat.h"

#include <iostream>
#include <memory>
#include <string>
#include <utility>

#if GTK_MAJOR_VERSION >= 4
namespace {
std::pair<int, int> Sample(GtkWidget* widget) {
  const auto until = g_get_monotonic_time() + 150000;
  while (g_get_monotonic_time() < until) {
    GtkTestPump();
    g_usleep(2000);
  }
  int width = 0;
  gtk_widget_measure(widget, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &width, nullptr, nullptr);
  GtkSnapshot* snapshot = gtk_snapshot_new();
  gtk_widget_snapshot_child(gtk_widget_get_parent(widget), widget, snapshot);
  auto* node = gtk_snapshot_free_to_node(snapshot);
  if (!node) return {0, 0};
  auto* surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 480, 96);
  auto* cr = cairo_create(surface);
  cairo_scale(cr, 2, 2);
  gsk_render_node_draw(node, cr);
  cairo_surface_flush(surface);
  const auto* bytes = cairo_image_surface_get_data(surface);
  int ink = 0;
  for (int i = 0; i < 96 * cairo_image_surface_get_stride(surface); ++i) ink += bytes[i];
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  gsk_render_node_unref(node);
  return {width, ink};
}
}  // namespace
#endif

int main(int argc, char** argv) {
#if GTK_MAJOR_VERSION < 4
  return 77;
#else
  using namespace nativeapi;
  if (!GtkTestInit(&argc, &argv)) return 77;
  Application::GetInstance();
  std::string family;
  for (const auto* name : {"DejaVu Sans", "Noto Sans", "Liberation Sans"}) {
    const auto caps = FontManager::GetInstance().GetFamilyCapabilities(name);
    if (caps.is_available && caps.resolved_family == name && caps.max_weight == 700 &&
        caps.weight_matching_mode == FontWeightMatchingMode::DiscreteFaces) {
      family = name;
      break;
    }
  }
  if (family.empty()) return 77;
  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{240, 48});
  auto label = std::make_shared<Label>("Heavy text 42");
  label->SetFontFamily(family);
  label->SetFontSize(15);
  label->SetFrame(Rectangle{0, 0, 240, 48});
  window->GetContentView()->AddSubview(label);
  window->ShowInactive();
  auto* widget = GTK_WIDGET(label->GetNativeObject());
  auto measure = [&](int weight) {
    label->SetFontWeight(weight);
    return Sample(widget);
  };
  const auto initial = measure(800);
  auto check = [&](const Color& color) {
    label->SetTextColor(color);
    const auto bold = measure(700);
    const auto heavy = measure(800);
    const auto black = measure(900);
    const auto restored = measure(700);
    std::cout << family << " ink " << bold.second << " " << heavy.second << " " << black.second
              << " restored " << restored.second << std::endl;
    if (bold.first <= 0 || bold.first != heavy.first || heavy.first != black.first ||
        bold.second <= 0 || bold.second >= heavy.second || heavy.second >= black.second ||
        restored != bold) {
      return std::pair<int, int>{0, 0};
    }
    return std::make_pair(heavy.second, black.second);
  };
  const auto dark = check(Color::FromRGBA(0, 0, 0, 217));
  const auto light = check(Color::FromRGBA(255, 255, 255, 217));

  // A reused label must drop the additional pass, including when the
  // foreground reverts to the inherited theme color.
  label->SetFontWeight(800);
  label->SetTextColor(Color::Transparent);
  const auto reset = Sample(widget);
  TextRun run;
  run.text = "Heavy text 42";
  run.font_weight = 700;
  label->SetTextRuns({run});
  const auto rich = Sample(widget);
  const auto rich_bold = measure(700);
  label->SetFontWeight(800);
  label->SetText(run.text);
  const auto plain = Sample(widget);
  window->Close();
  return dark.first > 0 && light.first > dark.first && light.second > dark.second &&
                 reset == initial && rich.second > 0 && rich == rich_bold && plain == initial
             ? 0
             : 1;
#endif
}
