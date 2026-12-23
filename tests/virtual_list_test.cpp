#include "../src/application.h"
#include "../src/view.h"
#include "../src/virtual_list.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using nativeapi::Application;
using nativeapi::Label;
using nativeapi::Point;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::VirtualList;
using nativeapi::VirtualListBindSlotEvent;
using nativeapi::VirtualListRecycleSlotEvent;
using nativeapi::VirtualListScrolledEvent;
using nativeapi::VirtualListTeardownSlotEvent;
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

  VirtualListBindSlotEvent bind_ev(31, 7, 42);
  check(bind_ev.GetViewId() == 31 && bind_ev.GetSlotId() == 7 && bind_ev.GetRowIndex() == 42 &&
            bind_ev.GetTypeName() == "VirtualListBindSlotEvent",
        "VirtualListBindSlotEvent payload");

  VirtualListRecycleSlotEvent recycle_ev(31, 7);
  check(recycle_ev.GetViewId() == 31 && recycle_ev.GetSlotId() == 7 &&
            recycle_ev.GetTypeName() == "VirtualListRecycleSlotEvent",
        "VirtualListRecycleSlotEvent payload");

  VirtualListTeardownSlotEvent teardown_ev(31, 7);
  check(teardown_ev.GetViewId() == 31 && teardown_ev.GetSlotId() == 7 &&
            teardown_ev.GetTypeName() == "VirtualListTeardownSlotEvent",
        "VirtualListTeardownSlotEvent payload");

  VirtualListScrolledEvent scrolled_ev(31, 12.5, 340.0);
  check(scrolled_ev.GetViewId() == 31 && ApproxEqual(scrolled_ev.GetOffsetX(), 12.5) &&
            ApproxEqual(scrolled_ev.GetOffsetY(), 340.0) &&
            scrolled_ev.GetTypeName() == "VirtualListScrolledEvent",
        "VirtualListScrolledEvent payload");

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
    std::cout << "virtual_list_test: View unsupported on this platform (skipped runtime checks)"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  auto window = std::make_shared<Window>();
  window->SetContentSize(Size{400.0, 460.0});
  auto root = window->GetContentView();
  check(root != nullptr, "Window GetContentView returns root View");

  if (root) {
    std::unordered_map<int64_t, std::shared_ptr<Label>> slot_views;
    std::unordered_map<int64_t, int> active_slot_rows;
    std::unordered_set<int64_t> active_slots;
    std::unordered_set<int64_t> all_seen_slots;
    int bind_count = 0;
    int recycle_count = 0;
    int teardown_count = 0;
    int scroll_event_count = 0;
    double last_scroll_x = -1.0;
    double last_scroll_y = -1.0;

    {
      auto list = std::make_shared<VirtualList>();
      root->AddSubview(list);
      list->SetFrame(Rectangle{0.0, 0.0, 320.0, 400.0});
      list->SetVertical(true);
      list->SetEstimatedItemExtent(40.0);
      list->SetSpacing(4.0);

      std::weak_ptr<VirtualList> weak_list = list;
      list->SetBindSlotHandler([&](int64_t slot_id, int index) {
        ++bind_count;
        active_slots.insert(slot_id);
        active_slot_rows[slot_id] = index;
        all_seen_slots.insert(slot_id);
        auto locked = weak_list.lock();
        if (!locked) {
          return;
        }
        auto it = slot_views.find(slot_id);
        if (it == slot_views.end()) {
          auto row = std::make_shared<Label>("Row " + std::to_string(index));
          slot_views[slot_id] = row;
          locked->SetSlotContentView(slot_id, row);
        } else {
          it->second->SetText("Row " + std::to_string(index));
        }
        locked->SetSlotExtent(slot_id, 44.0);
      });
      list->SetRecycleSlotHandler([&](int64_t slot_id) {
        ++recycle_count;
        active_slots.erase(slot_id);
        active_slot_rows.erase(slot_id);
      });
      list->SetTeardownSlotHandler([&](int64_t slot_id) {
        ++teardown_count;
        active_slots.erase(slot_id);
        active_slot_rows.erase(slot_id);
        slot_views.erase(slot_id);
      });
      list->SetScrolledHandler([&](double ox, double oy) {
        ++scroll_event_count;
        last_scroll_x = ox;
        last_scroll_y = oy;
      });

      list->SetItemCount(1000);
      list->ReloadData();

      check(list->GetItemCount() == 1000 && list->IsVertical() &&
                ApproxEqual(list->GetEstimatedItemExtent(), 40.0) &&
                ApproxEqual(list->GetSpacing(), 4.0),
            "VirtualList configuration getters");
      check(bind_count > 0 && !active_slots.empty() && active_slots.size() <= 40 &&
                all_seen_slots.size() <= 64,
            "VirtualList initial 1000-item bind stays O(viewport)");

      list->ScrollToIndex(500, false);
      check(recycle_count > 0 && !active_slots.empty() && active_slots.size() <= 40 &&
                all_seen_slots.size() <= 64,
            "VirtualList ScrollToIndex(500) recycles slots and keeps pool O(viewport)");
      const Point scrolled_offset = list->GetScrollOffset();
      check(scrolled_offset.y > 1000.0 && scroll_event_count > 0 &&
                ApproxEqual(last_scroll_y, scrolled_offset.y, 1.0) &&
                ApproxEqual(last_scroll_x, 0.0, 1.0),
            "VirtualList GetScrollOffset and SetScrolledHandler report scrolled offset");

      bool found_visible_slot_frame = false;
      for (const auto& [slot_id, row_index] : active_slot_rows) {
        if (row_index == 500) {
          const Rectangle sf = list->GetSlotFrame(slot_id);
          found_visible_slot_frame = sf.height > 0.0 && sf.y >= -60.0 && sf.y <= 400.0;
          break;
        }
      }
      check(found_visible_slot_frame,
            "VirtualList GetSlotFrame returns viewport-relative frame for scrolled row 500");

      list->ScrollToIndex(0, false);
      check(!active_slots.empty() && active_slots.size() <= 40 && all_seen_slots.size() <= 64,
            "VirtualList ScrollToIndex(0) reuses bounded slot pool");
      check(ApproxEqual(list->GetScrollOffset().y, 0.0, 1.0),
            "VirtualList GetScrollOffset returns to 0 after ScrollToIndex(0)");

      root->RemoveSubview(list);
    }

    check(teardown_count > 0 && teardown_count >= static_cast<int>(all_seen_slots.size()) &&
              slot_views.empty(),
          "VirtualList teardown callback fires for every live slot on destruction");

    // Randomized Fenwick-tree vs brute-force oracle test:
    // Exercises variable row extents, SetEstimatedItemExtent, SetSpacing,
    // SetItemCount grow/shrink, ReloadData, and random ScrollToIndex jumps.
    {
      int item_count = 2000;
      double estimated = 36.0;
      double spacing = 4.0;
      std::unordered_map<int, double> oracle_measured;
      std::unordered_map<int64_t, int> live_slot_row;
      std::unordered_map<int64_t, std::shared_ptr<Label>> live_slot_view;
      std::mt19937 rng(20261223u);

      // Declare list AFTER the maps captured by its teardown handler so ~VirtualList
      // runs while the maps are still alive.
      auto list = std::make_shared<VirtualList>();
      root->AddSubview(list);
      const double viewport_w = 320.0;
      const double viewport_h = 400.0;
      list->SetFrame(Rectangle{0.0, 0.0, viewport_w, viewport_h});
      list->SetVertical(true);

      auto oracle_extent = [&](int row) -> double {
        auto it = oracle_measured.find(row);
        return it != oracle_measured.end() ? it->second : estimated;
      };
      auto oracle_offset = [&](int row) -> double {
        double off = 0.0;
        for (int i = 0; i < row; ++i) {
          off += oracle_extent(i) + spacing;
        }
        return off;
      };
      auto oracle_total = [&]() -> double {
        if (item_count <= 0) return 0.0;
        double total = 0.0;
        for (int i = 0; i < item_count; ++i) {
          total += oracle_extent(i);
        }
        total += static_cast<double>(item_count - 1) * spacing;
        return total;
      };

      std::weak_ptr<VirtualList> weak_list = list;
      list->SetBindSlotHandler([&](int64_t slot_id, int index) {
        live_slot_row[slot_id] = index;
        auto locked = weak_list.lock();
        if (!locked) return;
        auto it = live_slot_view.find(slot_id);
        if (it == live_slot_view.end()) {
          auto lbl = std::make_shared<Label>("Item " + std::to_string(index));
          live_slot_view[slot_id] = lbl;
          locked->SetSlotContentView(slot_id, lbl);
        } else {
          it->second->SetText("Item " + std::to_string(index));
        }
        // Deterministic variable height per row (varies between 22 and 111 pt).
        const double measured_h = 22.0 + static_cast<double>((index * 37 + 13) % 90);
        oracle_measured[index] = measured_h;
        locked->SetSlotExtent(slot_id, measured_h);
      });
      list->SetRecycleSlotHandler([&](int64_t slot_id) { live_slot_row.erase(slot_id); });
      list->SetTeardownSlotHandler([&](int64_t slot_id) {
        live_slot_row.erase(slot_id);
        live_slot_view.erase(slot_id);
      });

      list->SetEstimatedItemExtent(estimated);
      list->SetSpacing(spacing);
      list->SetItemCount(item_count);
      list->ReloadData();

      bool oracle_ok = true;
      auto verify_visible_slots = [&](const char* phase) {
        const double scroll_y = list->GetScrollOffset().y;
        for (const auto& [slot_id, row] : live_slot_row) {
          if (row < 0 || row >= item_count) {
            oracle_ok = false;
            std::cerr << "FAIL: VirtualList oracle out-of-range row " << row << " (" << phase
                      << ")\n";
            return;
          }
          const Rectangle sf = list->GetSlotFrame(slot_id);
          const double expected_y = oracle_offset(row) - scroll_y;
          const double expected_h = oracle_extent(row);
          if (!ApproxEqual(sf.y, expected_y, 1.5) || !ApproxEqual(sf.height, expected_h, 1.5)) {
            oracle_ok = false;
            std::cerr << "FAIL: VirtualList oracle mismatch at row " << row << " (" << phase
                      << "): got y=" << sf.y << " h=" << sf.height << ", expected y=" << expected_y
                      << " h=" << expected_h << "\n";
            return;
          }
        }
      };

      verify_visible_slots("initial");
      for (int step = 0; step < 80 && oracle_ok; ++step) {
        const int action = static_cast<int>(rng() % 10);
        if (action < 6 && item_count > 0) {
          const int target = static_cast<int>(rng() % static_cast<uint32_t>(item_count));
          // Compute expected target scroll offset BEFORE ScrollToIndex because binding
          // newly visible overscan rows above `target` updates measured extents afterward.
          const double pre_max_off = std::max(0.0, oracle_total() - viewport_h);
          const double expected_off = std::clamp(oracle_offset(target), 0.0, pre_max_off);
          list->ScrollToIndex(target, false);
          const double actual_off = list->GetScrollOffset().y;
          const double post_max_off = std::max(0.0, oracle_total() - viewport_h);
          const double clamped_expected = std::clamp(expected_off, 0.0, post_max_off);
          if (!ApproxEqual(actual_off, expected_off, 2.0) &&
              !ApproxEqual(actual_off, clamped_expected, 2.0)) {
            oracle_ok = false;
            std::cerr << "FAIL: VirtualList scroll offset mismatch at step " << step << " target "
                      << target << ": got " << actual_off << ", expected " << expected_off
                      << " (clamped " << clamped_expected << ")\n";
          }
          verify_visible_slots("scroll");
        } else if (action == 6) {
          estimated = 24.0 + static_cast<double>((rng() % 40));
          list->SetEstimatedItemExtent(estimated);
          verify_visible_slots("estimated");
        } else if (action == 7) {
          spacing = static_cast<double>(rng() % 12);
          list->SetSpacing(spacing);
          verify_visible_slots("spacing");
        } else if (action == 8) {
          const int next_count = (step % 2 == 0) ? 500 + static_cast<int>(rng() % 3000)
                                                 : 50 + static_cast<int>(rng() % 400);
          item_count = next_count;
          for (auto it = oracle_measured.begin(); it != oracle_measured.end();) {
            if (it->first >= item_count) {
              it = oracle_measured.erase(it);
            } else {
              ++it;
            }
          }
          list->SetItemCount(item_count);
          verify_visible_slots("resize_count");
        } else {
          oracle_measured.clear();
          list->ReloadData();
          verify_visible_slots("reload");
        }
      }
      check(oracle_ok, "VirtualList Fenwick tree matches brute-force oracle across random ops");

      // Large-list O(log N) scroll-jump performance sanity check (50,000 items).
      oracle_measured.clear();
      item_count = 50000;
      list->SetEstimatedItemExtent(32.0);
      list->SetSpacing(2.0);
      list->SetItemCount(item_count);
      list->ReloadData();
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < 100; ++i) {
        const int target = (i * 499) % item_count;
        list->ScrollToIndex(target, false);
      }
      const auto elapsed_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                t0)
              .count();
      std::cout << "virtual_list_test: 100 random jumps across 50,000 rows in " << elapsed_ms
                << "ms\n";
      check(live_slot_row.size() <= 64, "VirtualList 50,000-row jumps keep active pool bounded");

      root->RemoveSubview(list);
    }
  }

  window->Close();

  if (failures == 0) {
    std::cout << "virtual_list_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
