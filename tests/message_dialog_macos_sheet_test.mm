#import <Cocoa/Cocoa.h>
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include "../src/application.h"
#include "../src/message_dialog.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::MessageDialog;
using nativeapi::MessageDialogResult;
using nativeapi::Window;

static void PumpRunLoop(double seconds) {
  NSDate* until = [NSDate dateWithTimeIntervalSinceNow:seconds];
  while ([until timeIntervalSinceNow] > 0) {
    NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                        untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]
                                           inMode:NSDefaultRunLoopMode
                                          dequeue:YES];
    if (event) {
      [NSApp sendEvent:event];
    }
  }
}

static NSButton* FindButtonWithTitle(NSView* root, NSString* title) {
  if ([root isKindOfClass:[NSButton class]]) {
    NSButton* btn = (NSButton*)root;
    if ([[btn title] isEqualToString:title]) {
      return btn;
    }
  }
  for (NSView* sub in [root subviews]) {
    if (NSButton* found = FindButtonWithTitle(sub, title)) {
      return found;
    }
  }
  return nil;
}

static void PollMainQueueWhenModalActive(
    std::weak_ptr<MessageDialog> weak_dialog,
    std::chrono::steady_clock::time_point deadline,
    std::shared_ptr<std::function<void()>> action) {
  bool is_open = false;
  {
    auto dialog = weak_dialog.lock();
    if (!dialog) {
      return;
    }
    is_open = dialog->IsOpen();
  }
  if (is_open && [NSApp modalWindow] != nil) {
    if (action && *action) {
      (*action)();
    }
    return;
  }
  if (std::chrono::steady_clock::now() >= deadline) {
    return;
  }
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(10 * NSEC_PER_MSEC)),
                 dispatch_get_main_queue(), ^{
                   PollMainQueueWhenModalActive(weak_dialog, deadline, action);
                 });
}

static void DispatchOnMainQueueWhenModalActive(
    const std::weak_ptr<MessageDialog>& weak_dialog,
    std::chrono::steady_clock::time_point deadline,
    std::function<void()> action) {
  std::weak_ptr<MessageDialog> weak_copy = weak_dialog;
  auto shared_action = std::make_shared<std::function<void()>>(std::move(action));
  dispatch_async(dispatch_get_main_queue(), ^{
    PollMainQueueWhenModalActive(weak_copy, deadline, shared_action);
  });
}

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  @autoreleasepool {
    Application::GetInstance();
    [NSApplication sharedApplication];

    NSWindow* ns_window =
        [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 320, 200)
                                    styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    [ns_window setReleasedWhenClosed:NO];
    [ns_window orderBack:nil];
    auto parent = std::make_shared<Window>((__bridge void*)ns_window);

    // 1. Non-blocking sheet with 3 custom buttons, default Return, Escape close, and Primary click.
    auto dialog = std::make_shared<MessageDialog>("Unsaved Changes", "Save before closing?");
    check(dialog->SetParentWindow(parent), "SetParentWindow succeeds");
    check(dialog->SetButtons("Save", "Don't Save", "Cancel"), "SetButtons succeeds");
    check(dialog->SetDefaultButton(MessageDialogResult::Primary), "SetDefaultButton succeeds");
    check(dialog->SetCheckbox("Apply to all", true), "SetCheckbox succeeds");
    check(dialog->SetInputEnabled(true), "SetInputEnabled succeeds");
    check(dialog->SetInputText("report.md"), "SetInputText succeeds");
    check(dialog->SetProgress(0.4), "SetProgress succeeds");

    check(dialog->Open(), "Open() returns true immediately for sheet");
    check(dialog->IsOpen(), "IsOpen() is true while sheet is open");
    check(dialog->GetResult() == MessageDialogResult::None, "GetResult() is None while open");

    PumpRunLoop(0.1);
    NSWindow* sheet = [ns_window attachedSheet];
    check(sheet != nil, "parent window has attachedSheet");
    if (sheet) {
      NSButton* save_btn = FindButtonWithTitle([sheet contentView], @"Save");
      NSButton* dont_save_btn = FindButtonWithTitle([sheet contentView], @"Don't Save");
      NSButton* cancel_btn = FindButtonWithTitle([sheet contentView], @"Cancel");
      check(save_btn != nil, "Save button present in sheet");
      check(dont_save_btn != nil, "Don't Save button present in sheet");
      check(cancel_btn != nil, "Cancel button present in sheet");
      if (save_btn) {
        NSString* save_key_equiv = [save_btn keyEquivalent];
        NSButtonCell* save_cell = [save_btn cell];
        // On macOS 27, AppKit's _NSAlertButton leaves keyEquivalent empty and
        // wires the Return default action via sheet.defaultButtonCell instead.
        bool has_return_default =
            [save_key_equiv isEqualToString:@"\r"] ||
            ([save_key_equiv length] == 0 && save_cell != nil &&
             [sheet defaultButtonCell] == save_cell);
        check([save_btn isEnabled], "Primary button is enabled");
        check(has_return_default,
              "Primary button handles Return default action via keyEquivalent or defaultButtonCell");
      }
      if (cancel_btn) {
        check([[cancel_btn keyEquivalent] isEqualToString:@"\x1b"],
              "Close button has Escape keyEquivalent");
      }
      // Live progress update while open.
      check(dialog->SetProgress(0.8), "live SetProgress(0.8) succeeds while open");
      if (save_btn) {
        [save_btn performClick:nil];
      }
    }

    for (int i = 0; i < 30 && dialog->IsOpen(); ++i) {
      PumpRunLoop(0.05);
    }
    check(!dialog->IsOpen(), "IsOpen() becomes false after Primary click");
    check(dialog->GetResult() == MessageDialogResult::Primary,
          "GetResult() is Primary after clicking Save");
    check(dialog->IsCheckboxChecked(), "checkbox state persisted after dismissal");
    check(dialog->GetInputText() == "report.md", "input text persisted after dismissal");

    // 2. Programmatic Close() dismisses an open sheet.
    check(dialog->SetButtons("OK", "", "Cancel"), "SetButtons for second sheet");
    check(dialog->Open(), "second Open() returns true");
    check(dialog->IsOpen(), "second sheet is open");
    PumpRunLoop(0.1);
    check(dialog->Close(), "Close() returns true on open sheet");
    for (int i = 0; i < 30 && dialog->IsOpen(); ++i) {
      PumpRunLoop(0.05);
    }
    check(!dialog->IsOpen(), "IsOpen() becomes false after Close()");
    check(dialog->GetResult() == MessageDialogResult::Close,
          "GetResult() is Close after programmatic Close()");

    // 3. True non-blocking OpenAsync() on a sheet invokes callback after dismissal.
    check(dialog->SetButtons("Confirm", "", "Cancel"), "SetButtons for OpenAsync sheet");
    bool async_called = false;
    bool async_ok = false;
    dialog->OpenAsync([&](bool ok) {
      async_called = true;
      async_ok = ok;
    });
    check(!async_called, "OpenAsync() returns immediately without blocking");
    check(dialog->IsOpen(), "IsOpen() is true immediately after OpenAsync() on sheet");
    PumpRunLoop(0.1);
    NSWindow* async_sheet = [ns_window attachedSheet];
    check(async_sheet != nil, "parent window has attachedSheet for OpenAsync");
    if (async_sheet) {
      NSButton* confirm_btn = FindButtonWithTitle([async_sheet contentView], @"Confirm");
      check(confirm_btn != nil, "Confirm button present in OpenAsync sheet");
      if (confirm_btn) {
        [confirm_btn performClick:nil];
      }
    }
    for (int i = 0; i < 30 && !async_called; ++i) {
      PumpRunLoop(0.05);
    }
    check(async_called && async_ok, "OpenAsync() callback invoked with true after dismissal");
    check(!dialog->IsOpen(), "IsOpen() is false after OpenAsync() dismissal");
    check(dialog->GetResult() == MessageDialogResult::Primary,
          "GetResult() is Primary inside/after OpenAsync() Confirm click");

    // 4. Parentless OpenAsync() runs outside GCD main queue so main-queue Close() can cancel runModal.
    {
      auto modal_dialog =
          std::make_shared<MessageDialog>("Parentless Async", "Cancel via GCD main queue");
      check(modal_dialog->SetButtons("OK", "", "Cancel"),
            "SetButtons for parentless OpenAsync");
      int callback_count = 0;
      bool callback_ok = false;
      bool main_queue_ran_during_modal = false;
      modal_dialog->OpenAsync([&](bool ok) {
        ++callback_count;
        callback_ok = ok;
      });
      check(callback_count == 0, "parentless OpenAsync() returns immediately");
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      DispatchOnMainQueueWhenModalActive(modal_dialog, deadline, [&]() {
        main_queue_ran_during_modal = modal_dialog->IsOpen();
        modal_dialog->Close();
      });
      while (callback_count == 0 && std::chrono::steady_clock::now() < deadline) {
        PumpRunLoop(0.05);
      }
      check(main_queue_ran_during_modal,
            "GCD main queue block executed while parentless runModal was active");
      check(callback_count == 1 && callback_ok,
            "parentless OpenAsync() callback invoked once with true after Close()");
      check(!modal_dialog->IsOpen(), "parentless dialog IsOpen() is false after Close()");
      check(modal_dialog->GetResult() == MessageDialogResult::Close,
            "parentless dialog GetResult() is Close after Close()");
    }

    // 5. Pending parentless OpenAsync() canceled via Close() before runloop drains.
    {
      auto pending_dialog =
          std::make_shared<MessageDialog>("Pending Cancel", "Canceled before runModal");
      int callback_count = 0;
      bool callback_ok = true;
      pending_dialog->OpenAsync([&](bool ok) {
        ++callback_count;
        callback_ok = ok;
      });
      check(callback_count == 0, "pending OpenAsync() has not invoked callback yet");
      check(pending_dialog->Close(), "Close() cancels pending parentless OpenAsync()");
      check(callback_count == 1 && !callback_ok,
            "pending Close() invokes callback once with false");
      PumpRunLoop(0.1);
      check(callback_count == 1, "no spurious double callback after runloop drains");
      check(!pending_dialog->IsOpen(), "canceled pending dialog never opens");
    }

    // 6. Pending parentless OpenAsync() disposed before runloop drains.
    {
      int callback_count = 0;
      bool callback_ok = true;
      {
        auto disposed_dialog =
            std::make_shared<MessageDialog>("Pending Dispose", "Disposed before runModal");
        disposed_dialog->OpenAsync([&](bool ok) {
          ++callback_count;
          callback_ok = ok;
        });
      }
      check(callback_count == 1 && !callback_ok,
            "disposing pending OpenAsync() invokes callback once with false");
      PumpRunLoop(0.1);
      check(callback_count == 1,
            "no spurious double callback or crash after disposing pending OpenAsync()");
    }

    // 7. Parentless OpenAsync() destroyed during active runModal does not UAF or double-callback.
    {
      int callback_count = 0;
      bool callback_ok = true;
      auto live_dialog =
          std::make_shared<MessageDialog>("Dispose In Modal", "Destroyed during runModal");
      live_dialog->OpenAsync([&](bool ok) {
        ++callback_count;
        callback_ok = ok;
      });
      std::shared_ptr<MessageDialog> holder = live_dialog;
      live_dialog.reset();
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      DispatchOnMainQueueWhenModalActive(holder, deadline, [&]() {
        holder.reset();
      });
      while (callback_count == 0 && std::chrono::steady_clock::now() < deadline) {
        PumpRunLoop(0.05);
      }
      check(callback_count == 1 && !callback_ok,
            "destroying dialog during runModal invokes callback once with false");
      PumpRunLoop(0.05);
      check(callback_count == 1, "no spurious double callback after in-modal destruction");
    }

    [ns_window close];
  }

  if (failures == 0) {
    std::cout << "message_dialog_macos_sheet_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
