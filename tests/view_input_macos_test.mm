#import <Cocoa/Cocoa.h>

#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/application.h"
#include "../src/foundation/event_request.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::View;
using nativeapi::ViewKeyEvent;
using nativeapi::ViewMouseEnteredEvent;
using nativeapi::ViewMouseExitedEvent;
using nativeapi::ViewPointerEvent;
using nativeapi::ViewPointerEventKind;
using nativeapi::Window;

int main() {
  @autoreleasepool {
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
      if (!ok) {
        std::cerr << "FAIL: " << what << std::endl;
        ++failures;
      }
    };

    Application::GetInstance();

    auto window = std::make_shared<Window>();
    window->SetContentSize({320, 200});
    window->SetNonActivating(true);

    auto root = window->GetContentView();
    check(root != nullptr, "window content view exists");
    if (!root) {
      return 1;
    }

    auto child = std::make_shared<View>();
    child->SetFrame({20, 30, 120, 60});
    root->AddSubview(child);

    NSView* ns_child = (__bridge NSView*)child->GetNativeObject();
    check(ns_child != nil, "child native NSView exists");
    check(ns_child.trackingAreas.count == 0, "no tracking area before listening");

    std::vector<ViewPointerEvent> pointer_events;
    int mouse_entered_count = 0;
    int mouse_exited_count = 0;
    auto listener_id = child->AddListener<ViewPointerEvent>([&](const ViewPointerEvent& ev) {
      pointer_events.push_back(ev);
    });
    auto enter_id = child->AddListener<ViewMouseEnteredEvent>([&](const ViewMouseEnteredEvent& ev) {
      if (ev.GetViewId() == child->GetId()) ++mouse_entered_count;
    });
    auto exit_id = child->AddListener<ViewMouseExitedEvent>([&](const ViewMouseExitedEvent& ev) {
      if (ev.GetViewId() == child->GetId()) ++mouse_exited_count;
    });

    check(ns_child.trackingAreas.count == 1, "tracking area installed while listening");
    NSTrackingArea* area = ns_child.trackingAreas.firstObject;
    check((area.options & NSTrackingActiveInActiveApp) != 0 &&
              (area.options & NSTrackingActiveAlways) == 0,
          "default tracking area uses ActiveInActiveApp");

    child->SetInactiveHoverEnabled(true);
    check(ns_child.trackingAreas.count == 1, "updating inactive hover replaces tracking area");
    area = ns_child.trackingAreas.firstObject;
    check((area.options & NSTrackingActiveAlways) != 0 &&
              (area.options & NSTrackingMouseMoved) != 0 &&
              (area.options & NSTrackingMouseEnteredAndExited) != 0,
          "inactive hover enables ActiveAlways and MouseMoved");

    NSWindow* ns_window = ns_child.window;
    check(ns_window != nil, "child view is attached to NSWindow");
    if (ns_window) {
      // Simulate tracking area callbacks for an inactive/non-activating window.
      // AppKit window coordinates are bottom-left (y=150 on 200pt height -> root_y=50).
      const NSPoint win_pt = NSMakePoint(40.0, 150.0);
      NSEvent* enter_ev = [NSEvent enterExitEventWithType:NSEventTypeMouseEntered
                                                 location:win_pt
                                            modifierFlags:0
                                                timestamp:100.0
                                             windowNumber:ns_window.windowNumber
                                                  context:nil
                                              eventNumber:1
                                           trackingNumber:0
                                                 userData:nullptr];
      NSEvent* move_ev = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
                                            location:NSMakePoint(45.0, 140.0)
                                       modifierFlags:NSEventModifierFlagShift
                                           timestamp:101.0
                                        windowNumber:ns_window.windowNumber
                                             context:nil
                                         eventNumber:2
                                          clickCount:0
                                            pressure:0.0];
      NSEvent* exit_ev = [NSEvent enterExitEventWithType:NSEventTypeMouseExited
                                                location:NSMakePoint(10.0, 190.0)
                                           modifierFlags:0
                                               timestamp:102.0
                                            windowNumber:ns_window.windowNumber
                                                 context:nil
                                             eventNumber:3
                                          trackingNumber:0
                                                userData:nullptr];

      id owner = area.owner;
      [owner mouseEntered:enter_ev];
      [owner mouseEntered:enter_ev];  // duplicate enter must be ignored
      [owner mouseMoved:move_ev];
      [owner mouseMoved:move_ev];  // duplicate timestamp must be ignored
      [owner mouseExited:exit_ev];
      [owner mouseExited:exit_ev];  // duplicate exit must be ignored

      check(pointer_events.size() == 3, "exactly Enter, Move, Leave emitted");
      check(mouse_entered_count == 1, "ViewMouseEnteredEvent emitted once");
      check(mouse_exited_count == 1, "ViewMouseExitedEvent emitted once");
      if (pointer_events.size() == 3) {
        check(pointer_events[0].GetKind() == ViewPointerEventKind::Enter &&
                  std::fabs(pointer_events[0].GetRootX() - 40.0) < 0.5 &&
                  std::fabs(pointer_events[0].GetRootY() - 50.0) < 0.5 &&
                  pointer_events[0].GetClickCount() == 0,
              "Enter reports top-left root coordinates");
        check(pointer_events[1].GetKind() == ViewPointerEventKind::Move &&
                  std::fabs(pointer_events[1].GetRootX() - 45.0) < 0.5 &&
                  std::fabs(pointer_events[1].GetRootY() - 60.0) < 0.5 &&
                  pointer_events[1].GetModifiers() != 0,
              "Move reports top-left root coordinates and modifiers");
        check(pointer_events[2].GetKind() == ViewPointerEventKind::Leave &&
                  std::fabs(pointer_events[2].GetRootX() - 10.0) < 0.5 &&
                  std::fabs(pointer_events[2].GetRootY() - 10.0) < 0.5,
              "Leave reports top-left root coordinates");
      }
    }

    child->RemoveListener(listener_id);
    child->RemoveListener(enter_id);
    child->RemoveListener(exit_id);
    check(ns_child.trackingAreas.count == 0, "tracking area removed when last listener removed");

    if (failures == 0) {
      std::cout << "view_input_macos_test: all passed" << std::endl;
    }
    return failures == 0 ? 0 : 1;
  }
}
