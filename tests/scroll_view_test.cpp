#include "../src/application.h"
#include "../src/scroll_view.h"
#include "../src/view.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <iostream>
#include <memory>
#include <optional>

using nativeapi::Application;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::ScrollView;
using nativeapi::ScrollViewScrolledEvent;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::Window;

namespace {

bool ApproxEqual(double actual, double expected, double tolerance = 1.0) {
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

  ScrollViewScrolledEvent scrolled_ev(21, 14.5, 88.25);
  check(scrolled_ev.GetViewId() == 21 && scrolled_ev.GetOffsetX() == 14.5 &&
            scrolled_ev.GetOffsetY() == 88.25 &&
            scrolled_ev.GetTypeName() == "ScrollViewScrolledEvent",
        "ScrollViewScrolledEvent payload");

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
    std::cout << "scroll_view_test: View unsupported on this platform (skipped runtime checks)"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{400.0, 300.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window GetContentView returns root View");

  if (root) {
    auto scroll = std::make_shared<ScrollView>();
    root->AddSubview(scroll);
    scroll->SetFrame(Rectangle{0.0, 0.0, 300.0, 200.0});
    check(scroll->GetContentView() != nullptr, "ScrollView GetContentView non-null");

    scroll->SetContentSize(Size{1200.0, 2000.0});
    const Size content_size = scroll->GetContentSize();
    check(ApproxEqual(content_size.width, 1200.0, 1.0) &&
              ApproxEqual(content_size.height, 2000.0, 1.0),
          "ScrollView SetContentSize/GetContentSize");

    scroll->SetShowsScrollIndicators(false);
    check(!scroll->GetShowsScrollIndicators(), "ScrollView hide indicators");
    scroll->SetShowsScrollIndicators(true);
    check(scroll->GetShowsScrollIndicators(), "ScrollView show indicators");

    scroll->SetScrollAxes(false, true);
    check(!scroll->IsHorizontalScrollEnabled() && scroll->IsVerticalScrollEnabled(),
          "ScrollView vertical-only axes");
    scroll->SetScrollAxes(true, false);
    check(scroll->IsHorizontalScrollEnabled() && !scroll->IsVerticalScrollEnabled(),
          "ScrollView horizontal-only axes");
    scroll->SetScrollAxes(true, true);
    check(scroll->IsHorizontalScrollEnabled() && scroll->IsVerticalScrollEnabled(),
          "ScrollView bidirectional axes");

    scroll->SetScrollOffset(Point{150.0, 400.0}, false);
    const Point mid_offset = scroll->GetScrollOffset();
    check(ApproxEqual(mid_offset.x, 150.0, 1.0) && ApproxEqual(mid_offset.y, 400.0, 1.0),
          "ScrollView SetScrollOffset within scrollable bounds");

    scroll->SetScrollOffset(Point{5000.0, 5000.0}, false);
    const Point max_offset = scroll->GetScrollOffset();
    check(ApproxEqual(max_offset.x, 900.0, 2.0) && ApproxEqual(max_offset.y, 1800.0, 2.0),
          "ScrollView clamps scroll offset to max content - viewport");

    scroll->SetScrollOffset(Point{-50.0, -50.0}, false);
    const Point min_offset = scroll->GetScrollOffset();
    check(ApproxEqual(min_offset.x, 0.0, 1.0) && ApproxEqual(min_offset.y, 0.0, 1.0),
          "ScrollView clamps negative scroll offset to 0");

    scroll->SetScrolledHandler([](double, double) {});
    scroll->SetScrollOffset(Point{80.0, 120.0}, false);
    scroll->SetScrolledHandler(std::nullopt);
    scroll->SetScrollOffset(Point{0.0, 0.0}, false);

    root->RemoveSubview(scroll);
  }

  window->Close();

  if (failures == 0) {
    std::cout << "scroll_view_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
