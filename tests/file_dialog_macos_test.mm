#import <Cocoa/Cocoa.h>
#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#define NATIVEAPI_TEST_HAS_UTTYPE 1
#else
#define NATIVEAPI_TEST_HAS_UTTYPE 0
#endif

#include <atomic>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../src/application.h"
#include "../src/file_dialog.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::DialogModality;
using nativeapi::FileDialog;
using nativeapi::FileDialogMode;
using nativeapi::FileDialogResult;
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

// Polls on NSRunLoopCommonModes until the attached NSSavePanel sheet appears,
// invokes `act(panel)`, and falls back to dialog.Close() on timeout so Open()
// never hangs if an assertion fails.
static void ScheduleSheetAction(FileDialog& dialog,
                                NSWindow* parent_window,
                                std::function<bool(NSSavePanel*)> act,
                                bool& acted,
                                bool auto_close,
                                bool& close_ok) {
  auto ticks = std::make_shared<int>(0);
  auto act_ptr = std::make_shared<std::function<bool(NSSavePanel*)>>(std::move(act));
  FileDialog* dialog_ptr = &dialog;
  bool* acted_ptr = &acted;
  bool* close_ok_ptr = &close_ok;

  NSTimer* timer = [NSTimer timerWithTimeInterval:0.05
                                          repeats:YES
                                            block:^(NSTimer* t) {
                                              (*ticks)++;
                                              NSWindow* sheet = [parent_window attachedSheet];
                                              if (sheet && [sheet isKindOfClass:[NSSavePanel class]]) {
                                                NSSavePanel* panel = (NSSavePanel*)sheet;
                                                if ((*act_ptr)(panel)) {
                                                  *acted_ptr = true;
                                                  if (auto_close) {
                                                    *close_ok_ptr = dialog_ptr->Close();
                                                  }
                                                  [t invalidate];
                                                  return;
                                                }
                                              }
                                              if (*ticks >= 80) {
                                                *close_ok_ptr = dialog_ptr->Close();
                                                [t invalidate];
                                              }
                                            }];
  [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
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

    // 1. Support & configuration defaults/validation.
    check(FileDialog::IsSupported(), "FileDialog::IsSupported() is true on macOS");
    check(FileDialog::IsModeSupported(FileDialogMode::OpenFile), "OpenFile mode supported");
    check(FileDialog::IsModeSupported(FileDialogMode::OpenFiles), "OpenFiles mode supported");
    check(FileDialog::IsModeSupported(FileDialogMode::SaveFile), "SaveFile mode supported");
    check(FileDialog::IsModeSupported(FileDialogMode::SelectFolder), "SelectFolder mode supported");
    check(FileDialog::IsModeSupported(FileDialogMode::SelectFolders),
          "SelectFolders mode supported");

    {
      FileDialog open_one(FileDialogMode::OpenFile);
      FileDialog open_many(FileDialogMode::OpenFiles);
      FileDialog save(FileDialogMode::SaveFile);
      FileDialog folder(FileDialogMode::SelectFolder);
      FileDialog folders(FileDialogMode::SelectFolders);

      check(!open_one.GetCanCreateDirectories(), "OpenFile defaults canCreateDirectories=false");
      check(!open_many.GetCanCreateDirectories(), "OpenFiles defaults canCreateDirectories=false");
      check(save.GetCanCreateDirectories(), "SaveFile defaults canCreateDirectories=true");
      check(folder.GetCanCreateDirectories(), "SelectFolder defaults canCreateDirectories=true");
      check(folders.GetCanCreateDirectories(),
            "SelectFolders defaults canCreateDirectories=true");

      check(save.SetPrompt("Export"), "SetPrompt accepts valid text");
      check(save.GetPrompt() == "Export", "GetPrompt returns configured prompt");
      check(!save.SetPrompt("Line1\nLine2"), "SetPrompt rejects newline");
      check(!save.SetPrompt(std::string("A\0B", 3)), "SetPrompt rejects NUL");
      check(save.GetPrompt() == "Export", "rejected SetPrompt preserves previous value");
      check(save.SetPrompt(""), "SetPrompt accepts empty string");
      check(save.GetPrompt().empty(), "GetPrompt returns empty string after reset");

      check(save.SetMessage("Choose export path\nSecond line"), "SetMessage accepts multiline text");
      check(save.GetMessage() == "Choose export path\nSecond line", "GetMessage round-trips");
      check(!save.SetMessage(std::string("A\0B", 3)), "SetMessage rejects NUL");

      check(save.SetCanCreateDirectories(false), "SetCanCreateDirectories(false) succeeds");
      check(!save.GetCanCreateDirectories(), "GetCanCreateDirectories returns false");

      save.SetModality(DialogModality::Application);
      check(!save.Open() && save.GetResult() == FileDialogResult::Failed,
            "Application modality rejected by Open()");
      save.SetModality(DialogModality::Window);
    }

    // 2. Off-main-thread Open() fails cleanly without crashing AppKit.
    {
      FileDialog off_thread(FileDialogMode::OpenFile);
      std::atomic<bool> opened{true};
      std::thread worker([&] { opened.store(off_thread.Open()); });
      worker.join();
      check(!opened.load() && off_thread.GetResult() == FileDialogResult::Failed &&
                !off_thread.GetLastError().empty(),
            "off-main-thread Open() fails cleanly");
    }

    NSWindow* ns_window =
        [[NSWindow alloc] initWithContentRect:NSMakeRect(120, 120, 360, 220)
                                    styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    [ns_window setReleasedWhenClosed:NO];
    [ns_window orderBack:nil];
    auto parent = std::make_shared<Window>((__bridge void*)ns_window);

    {
      FileDialog dialog(FileDialogMode::OpenFile);
      [ns_window orderOut:nil];
      check(dialog.SetParentWindow(parent) && !dialog.Open() &&
                dialog.GetResult() == FileDialogResult::Failed &&
                !dialog.GetLastError().empty() && dialog.GetPaths().empty(),
            "A hidden parent never falls back to an application-modal panel");
      [ns_window orderBack:nil];
    }

    // 3. OpenFile sheet: prompt, message, UTType filter (built-in + custom), immutability, Close().
    {
      FileDialog dialog(FileDialogMode::OpenFile);
      check(dialog.SetParentWindow(parent), "OpenFile SetParentWindow");
      check(dialog.SetPrompt("Pick Document"), "OpenFile SetPrompt");
      check(dialog.SetMessage("Select a text, PNG, or custom file"), "OpenFile SetMessage");
      check(dialog.SetFileTypes({".txt", ".png", ".nativeapicustom"}), "OpenFile SetFileTypes");
      check(dialog.SetCanCreateDirectories(true), "OpenFile SetCanCreateDirectories(true)");

      bool inspected = false;
      bool close_ok = false;
      bool immutable_ok = false;
      bool pending_ok = false;
      bool panel_props_ok = false;
      bool types_ok = false;

      ScheduleSheetAction(
          dialog, ns_window,
          [&](NSSavePanel* panel) {
            FileDialog nested(FileDialogMode::SaveFile);
            check(nested.SetParentWindow(parent) && !nested.Open() &&
                      nested.GetResult() == FileDialogResult::Failed &&
                      ns_window.attachedSheet == panel,
                  "Nested Open fails without replacing or queuing behind the active sheet");
            pending_ok = (dialog.GetResult() == FileDialogResult::None && dialog.GetPaths().empty());
            immutable_ok = (!dialog.SetPrompt("Other") && !dialog.SetMessage("Other") &&
                            !dialog.SetCanCreateDirectories(false) && !dialog.SetFileTypes({".md"}));
            if ([panel isKindOfClass:[NSOpenPanel class]]) {
              NSOpenPanel* open_panel = (NSOpenPanel*)panel;
              panel_props_ok =
                  [open_panel canChooseFiles] && ![open_panel canChooseDirectories] &&
                  ![open_panel allowsMultipleSelection] && [open_panel canCreateDirectories] &&
                  [[open_panel prompt] isEqualToString:@"Pick Document"] &&
                  [[open_panel message] isEqualToString:@"Select a text, PNG, or custom file"];
            }
#if NATIVEAPI_TEST_HAS_UTTYPE
            if (@available(macOS 11.0, *)) {
              NSArray<UTType*>* allowed = [panel allowedContentTypes];
              types_ok = ([allowed count] == 3 &&
                          [allowed containsObject:[UTType typeWithFilenameExtension:@"txt"]] &&
                          [allowed containsObject:[UTType typeWithFilenameExtension:@"png"]] &&
                          [allowed containsObject:[UTType typeWithFilenameExtension:@"nativeapicustom"]]);
            } else {
              types_ok = true;
            }
#else
            types_ok = true;
#endif
            return true;
          },
          inspected, true, close_ok);

      const bool opened = dialog.Open();
      check(opened, "OpenFile sheet Open() returns true");
      check(inspected, "OpenFile sheet attached to parent window");
      check(pending_ok, "OpenFile reports None/empty while open");
      check(immutable_ok, "OpenFile rejects configuration changes while open");
      check(panel_props_ok, "OpenFile NSOpenPanel flags/prompt/message match");
      check(types_ok, "OpenFile allowedContentTypes maps .txt, .png, and custom ext to UTType");
      check(close_ok, "OpenFile Close() returns true");
      check(dialog.GetResult() == FileDialogResult::Cancelled && dialog.GetPaths().empty(),
            "OpenFile ends Cancelled after Close()");
      PumpRunLoop(0.1);
    }

    // 4. OpenFiles sheet with wildcard "*" allows all types and multiple selection.
    {
      FileDialog dialog(FileDialogMode::OpenFiles);
      check(dialog.SetParentWindow(parent), "OpenFiles SetParentWindow");
      check(dialog.SetFileTypes({"*"}), "OpenFiles SetFileTypes wildcard");

      bool inspected = false;
      bool close_ok = false;
      bool multi_ok = false;
      bool wildcard_ok = false;

      ScheduleSheetAction(
          dialog, ns_window,
          [&](NSSavePanel* panel) {
            if ([panel isKindOfClass:[NSOpenPanel class]]) {
              NSOpenPanel* open_panel = (NSOpenPanel*)panel;
              multi_ok = [open_panel canChooseFiles] && ![open_panel canChooseDirectories] &&
                         [open_panel allowsMultipleSelection] && ![open_panel canCreateDirectories];
            }
#if NATIVEAPI_TEST_HAS_UTTYPE
            if (@available(macOS 11.0, *)) {
              wildcard_ok = [[panel allowedContentTypes] count] == 0;
            } else {
              wildcard_ok = true;
            }
#else
            wildcard_ok = true;
#endif
            return true;
          },
          inspected, true, close_ok);

      check(dialog.Open(), "OpenFiles sheet Open() returns true");
      check(inspected && multi_ok && wildcard_ok && close_ok,
            "OpenFiles sheet configures multi-select and wildcard filter");
      check(dialog.GetResult() == FileDialogResult::Cancelled, "OpenFiles ends Cancelled");
      PumpRunLoop(0.1);
    }

    // 5. SaveFile sheet: suggested name, .md UTType, canCreateDirectories=false.
    {
      FileDialog dialog(FileDialogMode::SaveFile);
      check(dialog.SetParentWindow(parent), "SaveFile SetParentWindow");
      check(dialog.SetSuggestedFileName("notes.md"), "SaveFile SetSuggestedFileName");
      check(dialog.SetFileTypes({".md"}), "SaveFile SetFileTypes .md");
      check(dialog.SetPrompt("Export Markdown"), "SaveFile SetPrompt");
      check(dialog.SetMessage("Pick a destination"), "SaveFile SetMessage");
      check(dialog.SetCanCreateDirectories(false), "SaveFile SetCanCreateDirectories(false)");

      bool inspected = false;
      bool close_ok = false;
      bool save_props_ok = false;

      ScheduleSheetAction(
          dialog, ns_window,
          [&](NSSavePanel* panel) {
            const bool not_open_panel = ![panel isKindOfClass:[NSOpenPanel class]];
            bool content_type_ok = true;
#if NATIVEAPI_TEST_HAS_UTTYPE
            if (@available(macOS 11.0, *)) {
              content_type_ok = ([[panel allowedContentTypes] count] == 1);
            }
#endif
            save_props_ok = not_open_panel && ![panel canCreateDirectories] &&
                            ![panel allowsOtherFileTypes] && content_type_ok &&
                            [[panel nameFieldStringValue] hasPrefix:@"notes"] &&
                            [[panel prompt] isEqualToString:@"Export Markdown"] &&
                            [[panel message] isEqualToString:@"Pick a destination"];
            return true;
          },
          inspected, true, close_ok);

      check(dialog.Open(), "SaveFile sheet Open() returns true");
      check(inspected && save_props_ok && close_ok,
            "SaveFile NSSavePanel configures suggested name, types, prompt, message, dirs");
      check(dialog.GetResult() == FileDialogResult::Cancelled, "SaveFile ends Cancelled");
      PumpRunLoop(0.1);
    }

    // 6. SelectFolder sheet: directory-only, canCreateDirectories=true by default.
    {
      FileDialog dialog(FileDialogMode::SelectFolder);
      check(dialog.SetParentWindow(parent), "SelectFolder SetParentWindow");
      check(dialog.SetPrompt("Choose Folder"), "SelectFolder SetPrompt");
      check(dialog.SetMessage("Pick an output folder"), "SelectFolder SetMessage");

      bool inspected = false;
      bool close_ok = false;
      bool folder_ok = false;

      ScheduleSheetAction(
          dialog, ns_window,
          [&](NSSavePanel* panel) {
            if ([panel isKindOfClass:[NSOpenPanel class]]) {
              NSOpenPanel* open_panel = (NSOpenPanel*)panel;
              folder_ok = ![open_panel canChooseFiles] && [open_panel canChooseDirectories] &&
                          ![open_panel allowsMultipleSelection] &&
                          [open_panel canCreateDirectories] &&
                          [[open_panel prompt] isEqualToString:@"Choose Folder"] &&
                          [[open_panel message] isEqualToString:@"Pick an output folder"];
            }
            return true;
          },
          inspected, true, close_ok);

      check(dialog.Open(), "SelectFolder sheet Open() returns true");
      check(inspected && folder_ok && close_ok,
            "SelectFolder sheet configures directories-only, canCreateDirectories=true, prompt, message");
      check(dialog.GetResult() == FileDialogResult::Cancelled && dialog.GetPaths().empty(),
            "SelectFolder ends Cancelled after Close()");
      PumpRunLoop(0.1);
    }

    // 6b. SelectFolders sheet: directory-only, multi-selection enabled, canCreateDirectories=true.
    {
      FileDialog dialog(FileDialogMode::SelectFolders);
      check(dialog.SetParentWindow(parent), "SelectFolders SetParentWindow");
      check(dialog.SetPrompt("Choose Folders"), "SelectFolders SetPrompt");
      check(dialog.SetMessage("Pick multiple workspace folders"), "SelectFolders SetMessage");

      bool inspected = false;
      bool close_ok = false;
      bool folders_ok = false;

      ScheduleSheetAction(
          dialog, ns_window,
          [&](NSSavePanel* panel) {
            if ([panel isKindOfClass:[NSOpenPanel class]]) {
              NSOpenPanel* open_panel = (NSOpenPanel*)panel;
              folders_ok = ![open_panel canChooseFiles] && [open_panel canChooseDirectories] &&
                           [open_panel allowsMultipleSelection] &&
                           [open_panel canCreateDirectories] &&
                           [[open_panel prompt] isEqualToString:@"Choose Folders"] &&
                           [[open_panel message] isEqualToString:@"Pick multiple workspace folders"];
            }
            return true;
          },
          inspected, true, close_ok);

      check(dialog.Open(), "SelectFolders sheet Open() returns true");
      check(inspected && folders_ok && close_ok,
            "SelectFolders sheet configures directories-only, multi-select, canCreateDirectories=true, prompt, message");
      check(dialog.GetResult() == FileDialogResult::Cancelled && dialog.GetPaths().empty(),
            "SelectFolders ends Cancelled after Close()");
      PumpRunLoop(0.1);
    }

    // 7. Non-activating floating NSPanel sheet preserves floating panel ownership & window level.
    {
      NSPanel* floating_panel =
          [[NSPanel alloc] initWithContentRect:NSMakeRect(160, 160, 320, 180)
                                     styleMask:(NSWindowStyleMaskTitled |
                                                NSWindowStyleMaskNonactivatingPanel)
                                       backing:NSBackingStoreBuffered
                                         defer:NO];
      [floating_panel setReleasedWhenClosed:NO];
      [floating_panel setLevel:NSFloatingWindowLevel];
      [floating_panel orderBack:nil];
      auto floating_parent = std::make_shared<Window>((__bridge void*)floating_panel);

      FileDialog dialog(FileDialogMode::OpenFile);
      check(dialog.SetParentWindow(floating_parent), "Floating panel SetParentWindow");

      bool inspected = false;
      bool close_ok = false;
      bool floating_sheet_ok = false;

      ScheduleSheetAction(
          dialog, floating_panel,
          [&](NSSavePanel* panel) {
            floating_sheet_ok =
                [floating_panel isVisible] &&
                [floating_panel level] == NSFloatingWindowLevel &&
                [panel level] >= NSFloatingWindowLevel &&
                [panel sheetParent] == floating_panel &&
                (([floating_panel styleMask] & NSWindowStyleMaskNonactivatingPanel) != 0);
            return true;
          },
          inspected, true, close_ok);

      check(dialog.Open(), "Floating panel sheet Open() returns true");
      check(inspected && close_ok, "Sheet attached to non-activating floating NSPanel");
      check(floating_sheet_ok,
            "Sheet on non-activating floating panel preserves parent visibility, level, and style");
      PumpRunLoop(0.1);
      check([floating_panel isVisible] && [floating_panel attachedSheet] == nil &&
                [floating_panel level] == NSFloatingWindowLevel,
            "Floating panel stays visible at floating level after sheet dismissal");
      [floating_panel close];
    }

    // 8. App-modal (no parent) Open() can be cancelled programmatically with Close().
    {
      FileDialog dialog(FileDialogMode::OpenFile);
      bool close_ok = false;
      FileDialog* dialog_ptr = &dialog;
      bool* close_ok_ptr = &close_ok;
      NSTimer* timer = [NSTimer timerWithTimeInterval:0.15
                                              repeats:NO
                                                block:^(NSTimer*) {
                                                  *close_ok_ptr = dialog_ptr->Close();
                                                }];
      [[NSRunLoop mainRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];

      const bool opened = dialog.Open();
      check(opened, "App-modal Open() returns true after Close()");
      check(close_ok, "App-modal Close() returns true");
      check(dialog.GetResult() == FileDialogResult::Cancelled && dialog.GetPaths().empty(),
            "App-modal Open() ends Cancelled after Close()");
    }

    [ns_window close];
  }

  if (failures == 0) {
    std::cout << "file_dialog_macos_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
