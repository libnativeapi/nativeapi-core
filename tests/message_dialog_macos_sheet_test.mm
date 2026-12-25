#import <Cocoa/Cocoa.h>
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
        check([[save_btn keyEquivalent] isEqualToString:@"\r"],
              "Primary button has Return keyEquivalent");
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

    [ns_window close];
  }

  if (failures == 0) {
    std::cout << "message_dialog_macos_sheet_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
