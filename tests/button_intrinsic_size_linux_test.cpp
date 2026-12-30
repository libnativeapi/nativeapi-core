#include "../src/application.h"
#include "../src/view.h"
#include "../src/window.h"

#include "gtk_test_compat.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace nativeapi::detail {
void InvalidateViewTextMetricsCache();
}  // namespace nativeapi::detail

using nativeapi::Application;
using nativeapi::Button;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::Window;

namespace {

struct FontSpec {
  const char* label;
  std::optional<std::string> family;
  double size;
  int weight;
};

enum class ApplyOrder {
  FontThenText,
  TextThenFont,
  BatchedUpdates,
};

const char* OrderName(ApplyOrder order) {
  switch (order) {
    case ApplyOrder::FontThenText:
      return "font-then-text";
    case ApplyOrder::TextThenFont:
      return "text-then-font";
    case ApplyOrder::BatchedUpdates:
      return "batched";
  }
  return "unknown";
}

void ApplyFont(Button& button, const FontSpec& font) {
  button.SetFontFamily(font.family);
  button.SetFontSize(font.size);
  button.SetFontWeight(font.weight);
}

void ApplyState(Button& button, const std::string& title, const FontSpec& font, ApplyOrder order) {
  switch (order) {
    case ApplyOrder::FontThenText:
      ApplyFont(button, font);
      button.SetText(title);
      break;
    case ApplyOrder::TextThenFont:
      button.SetText(title);
      ApplyFont(button, font);
      break;
    case ApplyOrder::BatchedUpdates:
      View::BeginUpdates();
      ApplyFont(button, font);
      button.SetText(title);
      View::EndUpdates();
      break;
  }
}

std::shared_ptr<Button> MakeFreshButton(const std::string& title,
                                        const FontSpec& font,
                                        const std::shared_ptr<View>& host = nullptr) {
  auto fresh = std::make_shared<Button>(title);
  ApplyFont(*fresh, font);
  if (host) {
    host->AddSubview(fresh);
  }
  return fresh;
}

bool SameSize(Size a, Size b) {
  return std::isfinite(a.width) && std::isfinite(a.height) && std::isfinite(b.width) &&
         std::isfinite(b.height) && a.width == b.width && a.height == b.height;
}

bool SameRect(Rectangle a, Rectangle b) {
  return std::fabs(a.x - b.x) <= 0.5 && std::fabs(a.y - b.y) <= 0.5 &&
         std::fabs(a.width - b.width) <= 0.5 && std::fabs(a.height - b.height) <= 0.5;
}

std::string DescribeDisplayBackend() {
  GdkDisplay* display = gdk_display_get_default();
  if (!display) {
    return "none";
  }
  const GType x11_type = g_type_from_name("GdkX11Display");
  if (x11_type != 0 && G_TYPE_CHECK_INSTANCE_TYPE(display, x11_type)) {
    return "X11";
  }
  const GType wayland_type = g_type_from_name("GdkWaylandDisplay");
  if (wayland_type != 0 && G_TYPE_CHECK_INSTANCE_TYPE(display, wayland_type)) {
    return "Wayland";
  }
  return G_OBJECT_TYPE_NAME(display);
}

}  // namespace

int main(int argc, char** argv) {
  if (!GtkTestInit(&argc, &argv) || !gdk_display_get_default()) {
    std::cout << "button_intrinsic_size_linux_test: no GTK display available; skipping."
              << std::endl;
    return 77;
  }

  Application::GetInstance();
  if (!View::IsSupported()) {
    std::cout << "button_intrinsic_size_linux_test: View unsupported; skipping." << std::endl;
    return 77;
  }

  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  auto check_size_equal = [&](Size actual, Size expected, const std::string& context) {
    if (!SameSize(actual, expected)) {
      std::ostringstream oss;
      oss << context << " expected=" << expected.width << "x" << expected.height
          << " actual=" << actual.width << "x" << actual.height;
      std::cerr << "FAIL: " << oss.str() << std::endl;
      ++failures;
    }
  };

  const char* gdk_scale_env = std::getenv("GDK_SCALE");
  auto probe_btn = std::make_shared<Button>("A");
  auto* probe_widget = static_cast<GtkWidget*>(probe_btn->GetNativeObject());
  const int scale_factor = probe_widget ? gtk_widget_get_scale_factor(probe_widget) : 1;
  probe_btn.reset();
  std::cout << "button_intrinsic_size_linux_test: GTK " << gtk_get_major_version() << "."
            << gtk_get_minor_version() << "." << gtk_get_micro_version()
            << " backend=" << DescribeDisplayBackend()
            << " GDK_SCALE=" << (gdk_scale_env ? gdk_scale_env : "<unset>")
            << " scale_factor=" << scale_factor << std::endl;

  const std::vector<FontSpec> forward_fonts = {
      {"default-initial", std::nullopt, 0.0, 0},
      {"body", std::optional<std::string>("system-ui"), 14.0, 400},
      {"title", std::optional<std::string>("system-ui"), 22.0, 700},
      {"default-reset", std::nullopt, 0.0, 0},
  };
  const std::vector<FontSpec> reverse_fonts = {
      {"default-rev-start", std::nullopt, 0.0, 0},
      {"title-rev", std::optional<std::string>("system-ui"), 22.0, 700},
      {"body-rev", std::optional<std::string>("system-ui"), 14.0, 400},
      {"default-rev-end", std::nullopt, 0.0, 0},
  };
  const std::vector<FontSpec> family_cycle_fonts = {
      {"default", std::nullopt, 0.0, 0},
      {"monospace-16-600", std::optional<std::string>("monospace"), 16.0, 600},
      {"serif-20-700", std::optional<std::string>("serif"), 20.0, 700},
      {"default-restored", std::nullopt, 0.0, 0},
  };
  const std::vector<std::string> forward_titles = {
      "A",
      "longer label",
      "\xE6\x9B\xB4\xE9\x95\xBF\xE7\x9A\x84\xE6\xA0\x87\xE9\xA2\x98",
      "B",
  };
  const std::vector<std::string> reverse_titles(forward_titles.rbegin(), forward_titles.rend());

  auto run_matrix = [&](const std::shared_ptr<Button>& reused,
                        const std::vector<FontSpec>& fonts,
                        const std::vector<std::string>& titles,
                        ApplyOrder order,
                        const std::string& phase,
                        const std::shared_ptr<View>& host = nullptr) {
    std::vector<Size> first_group_sizes;
    std::vector<Size> last_group_sizes;
    for (size_t fi = 0; fi < fonts.size(); ++fi) {
      const FontSpec& font = fonts[fi];
      for (size_t ti = 0; ti < titles.size(); ++ti) {
        const std::string& title = titles[ti];
        ApplyState(*reused, title, font, order);
        const Size reused_size = reused->GetIntrinsicSize();

        auto fresh = MakeFreshButton(title, font, host);
        const Size fresh_size = fresh->GetIntrinsicSize();

        // Also ensure fresh buttons constructed empty then updated via SetText
        // match direct Button(title) construction.
        auto fresh_via_set_text = std::make_shared<Button>("");
        ApplyState(*fresh_via_set_text, title, font, ApplyOrder::FontThenText);
        if (host) {
          host->AddSubview(fresh_via_set_text);
        }
        const Size fresh_alt_size = fresh_via_set_text->GetIntrinsicSize();

        const std::string ctx =
            phase + "/" + OrderName(order) + "/" + font.label + "/'" + title + "'";
        check(reused_size.width > 0.0 && reused_size.height > 0.0,
              ctx + " positive intrinsic size");
        check_size_equal(reused_size, fresh_size, ctx + " reused vs fresh");
        check_size_equal(fresh_alt_size, fresh_size, ctx + " fresh(setText) vs fresh(ctor)");

        if (host) {
          host->RemoveSubview(fresh);
          host->RemoveSubview(fresh_via_set_text);
        }

        if (fi == 0) {
          first_group_sizes.push_back(reused_size);
        }
        if (fi + 1 == fonts.size()) {
          last_group_sizes.push_back(reused_size);
        }
      }
    }

    if (fonts.size() >= 2 && fonts.front().size == fonts.back().size &&
        fonts.front().weight == fonts.back().weight &&
        fonts.front().family == fonts.back().family) {
      for (size_t i = 0; i < first_group_sizes.size() && i < last_group_sizes.size(); ++i) {
        check_size_equal(last_group_sizes[i], first_group_sizes[i],
                         phase + "/" + OrderName(order) + " default reset round-trip idx=" +
                             std::to_string(i));
      }
    }
  };

  // 1. Detached reused Button across all setter orders (forward, reverse, cache-cleared retry).
  {
    auto reused = std::make_shared<Button>("");
    for (ApplyOrder order :
         {ApplyOrder::FontThenText, ApplyOrder::TextThenFont, ApplyOrder::BatchedUpdates}) {
      run_matrix(reused, forward_fonts, forward_titles, order, "detached-forward");
      run_matrix(reused, reverse_fonts, reverse_titles, order, "detached-reverse");
    }

    // Font-only changes with unchanged title (tests child label cache invalidation).
    const std::string fixed_title = forward_titles[2];
    reused->SetText(fixed_title);
    for (const FontSpec& font : family_cycle_fonts) {
      ApplyFont(*reused, font);
      const Size reused_size = reused->GetIntrinsicSize();
      auto fresh = MakeFreshButton(fixed_title, font);
      const Size fresh_size = fresh->GetIntrinsicSize();
      check_size_equal(reused_size, fresh_size,
                       std::string("detached-font-only/") + font.label);
    }

    // Clear text/font measurement cache and retry forward & reverse.
    nativeapi::detail::InvalidateViewTextMetricsCache();
    run_matrix(reused, forward_fonts, forward_titles, ApplyOrder::TextThenFont,
               "detached-cache-cleared-forward");
    run_matrix(reused, reverse_fonts, reverse_titles, ApplyOrder::FontThenText,
               "detached-cache-cleared-reverse");

    // Basic natural sizing sanity: longer text is wider and title font is larger than body.
    ApplyState(*reused, "A", forward_fonts[1], ApplyOrder::FontThenText);
    const Size body_short = reused->GetIntrinsicSize();
    ApplyState(*reused, "longer label", forward_fonts[1], ApplyOrder::FontThenText);
    const Size body_long = reused->GetIntrinsicSize();
    ApplyState(*reused, "longer label", forward_fonts[2], ApplyOrder::FontThenText);
    const Size title_long = reused->GetIntrinsicSize();
    check(body_long.width > body_short.width, "longer label wider than 'A'");
    check(title_long.width > body_long.width && title_long.height >= body_long.height,
          "title font grows natural size relative to body font");
  }

  // 2. Detached Button with explicit frame and hidden visibility invariants.
  {
    auto framed = std::make_shared<Button>("A");
    framed->SetFrame(Rectangle{0.0, 0.0, 240.0, 56.0});
    framed->SetVisible(false);
    auto* gtk_widget = static_cast<GtkWidget*>(framed->GetNativeObject());
    check(gtk_widget != nullptr, "detached framed button has native GtkWidget");

    for (const FontSpec& font : forward_fonts) {
      for (const std::string& title : forward_titles) {
        ApplyState(*framed, title, font, ApplyOrder::TextThenFont);
        const Size measured = framed->GetIntrinsicSize();
        auto fresh = MakeFreshButton(title, font);
        const Size expected = fresh->GetIntrinsicSize();
        check_size_equal(measured, expected,
                         std::string("detached-framed-hidden/") + font.label + "/'" + title + "'");

        const Rectangle after_frame = framed->GetFrame();
        check(SameRect(after_frame, Rectangle{0.0, 0.0, 240.0, 56.0}),
              "detached framed GetIntrinsicSize preserves frame");
        check(framed->GetParent() == nullptr && gtk_widget_get_parent(gtk_widget) == nullptr,
              "detached GetIntrinsicSize leaves button unparented");
        check(!framed->IsVisible() && gtk_widget_get_visible(gtk_widget) == FALSE,
              "detached GetIntrinsicSize preserves hidden visibility");
        int req_w = -1;
        int req_h = -1;
        gtk_widget_get_size_request(gtk_widget, &req_w, &req_h);
        check(req_w == 240 && req_h == 56,
              "detached GetIntrinsicSize restores native size request");
      }
    }
  }

  // 3. Before/after Window mounting, explicit frame, visibility, parent-child, and focus invariants.
  {
    auto window = std::make_shared<Window>();
    window->SetContentSize(Size{520.0, 360.0});
    auto root = window->GetContentView();
    check(root != nullptr, "Window::GetContentView returns root");
    if (root) {
      auto mounted = std::make_shared<Button>("A");
      const Size pre_mount_default = mounted->GetIntrinsicSize();

      root->AddSubview(mounted);
      const Size post_mount_default = mounted->GetIntrinsicSize();
      check_size_equal(post_mount_default, pre_mount_default,
                       "button intrinsic size consistent before and after mounting");

      // Reuse inside window across forward & reverse passes with explicit frame.
      const Rectangle explicit_frame{18.0, 26.0, 240.0, 56.0};
      mounted->SetFrame(explicit_frame);
      run_matrix(mounted, forward_fonts, forward_titles, ApplyOrder::TextThenFont,
                 "mounted-framed-forward", root);
      run_matrix(mounted, reverse_fonts, reverse_titles, ApplyOrder::FontThenText,
                 "mounted-framed-reverse", root);
      check(SameRect(mounted->GetFrame(), explicit_frame),
            "mounted framed GetIntrinsicSize preserves explicit frame");
      check(mounted->GetParent() == root && root->GetSubviewCount() == 1,
            "mounted GetIntrinsicSize preserves parent-child tree");

      // Hidden mounted button keeps visibility unchanged.
      mounted->SetVisible(false);
      auto* mounted_widget = static_cast<GtkWidget*>(mounted->GetNativeObject());
      (void)mounted->GetIntrinsicSize();
      check(!mounted->IsVisible() && gtk_widget_get_visible(mounted_widget) == FALSE,
            "mounted hidden GetIntrinsicSize preserves visibility");
      mounted->SetVisible(true);

      // Focus preservation on a shown window.
      window->Show();
      GtkTestPump();
      mounted->Focus();
      GtkTestPump();
      const bool focused_before = mounted->IsFocused();
      const gboolean gtk_focused_before = gtk_widget_is_focus(mounted_widget);

      ApplyState(*mounted, forward_titles[2], forward_fonts[2], ApplyOrder::TextThenFont);
      const Size focused_measured = mounted->GetIntrinsicSize();
      auto fresh_title = MakeFreshButton(forward_titles[2], forward_fonts[2], root);
      const Size focused_expected = fresh_title->GetIntrinsicSize();
      root->RemoveSubview(fresh_title);

      check_size_equal(focused_measured, focused_expected,
                       "shown-window focused button matches fresh instance");
      check(SameRect(mounted->GetFrame(), explicit_frame),
            "shown-window GetIntrinsicSize preserves explicit frame");
      check(mounted->GetParent() == root && root->GetSubviewCount() == 1,
            "shown-window GetIntrinsicSize preserves parent-child relationship");
      check(mounted->IsVisible() && gtk_widget_get_visible(mounted_widget) == TRUE,
            "shown-window GetIntrinsicSize preserves visible state");
      check(mounted->IsFocused() == focused_before &&
                gtk_widget_is_focus(mounted_widget) == gtk_focused_before,
            "shown-window GetIntrinsicSize preserves keyboard focus");

      root->RemoveSubview(mounted);
      window->Hide();
      GtkTestPump();
    }
    window->Close();
    GtkTestPump();
  }

  // 4. Continuous reuse stress & clean resource release (no leaked GtkWidget references).
  {
    std::weak_ptr<Button> weak_button;
    gpointer weak_gtk_widget = nullptr;
    {
      auto stress_window = std::make_shared<Window>();
      stress_window->SetContentSize(Size{400.0, 240.0});
      auto stress_root = stress_window->GetContentView();
      auto stress_button = std::make_shared<Button>("start");
      weak_button = stress_button;
      weak_gtk_widget = stress_button->GetNativeObject();
      check(weak_gtk_widget != nullptr, "stress button has native GtkWidget");
      if (weak_gtk_widget) {
        g_object_add_weak_pointer(G_OBJECT(weak_gtk_widget), &weak_gtk_widget);
      }

      for (int round = 0; round < 20; ++round) {
        const FontSpec& font = forward_fonts[static_cast<size_t>(round) % forward_fonts.size()];
        const std::string& title =
            forward_titles[static_cast<size_t>(round) % forward_titles.size()];
        if (round % 3 == 0 && stress_root) {
          stress_root->AddSubview(stress_button);
          stress_button->SetFrame(Rectangle{10.0, 12.0, 180.0, 44.0});
        } else if (round % 3 == 2 && stress_root) {
          stress_root->RemoveSubview(stress_button);
        }
        ApplyState(*stress_button, title, font,
                   (round % 2 == 0) ? ApplyOrder::FontThenText : ApplyOrder::TextThenFont);
        const Size s = stress_button->GetIntrinsicSize();
        check(s.width > 0.0 && s.height > 0.0,
              "stress round " + std::to_string(round) + " positive size");
      }
      if (stress_root) {
        stress_root->RemoveSubview(stress_button);
      }
      stress_window->Close();
      GtkTestPump();
    }
    check(weak_button.expired(), "reused Button shared_ptr released cleanly");
    check(weak_gtk_widget == nullptr, "reused GtkButton widget finalized without ref leaks");
    if (weak_gtk_widget != nullptr) {
      g_object_remove_weak_pointer(G_OBJECT(weak_gtk_widget), &weak_gtk_widget);
    }
  }

  if (failures == 0) {
    std::cout << "button_intrinsic_size_linux_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
