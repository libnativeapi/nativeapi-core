#include "../src/application.h"
#include "../src/view.h"
#include "../src/virtual_list.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

using nativeapi::Application;
using nativeapi::Label;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::View;
using nativeapi::VirtualList;
using nativeapi::VirtualListBindSlotEvent;
using nativeapi::VirtualListRecycleSlotEvent;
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
    std::unordered_set<int64_t> active_slots;
    std::unordered_set<int64_t> all_seen_slots;
    int bind_count = 0;
    int recycle_count = 0;
    int teardown_count = 0;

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
      });
      list->SetTeardownSlotHandler([&](int64_t slot_id) {
        ++teardown_count;
        active_slots.erase(slot_id);
        slot_views.erase(slot_id);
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

      list->ScrollToIndex(0, false);
      check(!active_slots.empty() && active_slots.size() <= 40 && all_seen_slots.size() <= 64,
            "VirtualList ScrollToIndex(0) reuses bounded slot pool");

      root->RemoveSubview(list);
    }

    check(teardown_count > 0 && teardown_count >= static_cast<int>(all_seen_slots.size()) &&
              slot_views.empty(),
          "VirtualList teardown callback fires for every live slot on destruction");
  }

  window->Close();

  if (failures == 0) {
    std::cout << "virtual_list_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
