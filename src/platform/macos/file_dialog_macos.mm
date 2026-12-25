#import <Cocoa/Cocoa.h>
#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
// Static-archive consumers (notably Cargo) do not inherit CMake's link flags.
// Attach this dependency to the file dialog object itself. With deployment
// targets earlier than macOS 11.0, the @available-guarded UTType references
// turn this into a weak framework load.
asm(".linker_option \"-framework\", \"UniformTypeIdentifiers\"");
#define NATIVEAPI_HAS_UTTYPE 1
#else
#define NATIVEAPI_HAS_UTTYPE 0
#endif

#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "../../file_dialog_impl.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "string_utils_macos.h"

namespace nativeapi {
namespace {

void PostWakeupEvent() {
  NSEvent* wakeup = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                       location:NSZeroPoint
                                  modifierFlags:0
                                      timestamp:0
                                   windowNumber:0
                                        context:nil
                                        subtype:0
                                          data1:0
                                          data2:0];
  if (wakeup) {
    [NSApp postEvent:wakeup atStart:NO];
  }
}

bool IsDirectoryMode(FileDialogMode mode) {
  return mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
}

bool IsMultipleMode(FileDialogMode mode) {
  return mode == FileDialogMode::OpenFiles || mode == FileDialogMode::SelectFolders;
}

void ApplyFileTypes(NSSavePanel* panel,
                    FileDialogMode mode,
                    const std::vector<std::string>& extensions) {
  if (IsDirectoryMode(mode) || extensions.empty()) {
    return;
  }
  for (const auto& ext : extensions) {
    if (ext == "*") {
      return;
    }
  }

#if NATIVEAPI_HAS_UTTYPE
  if (@available(macOS 11.0, *)) {
    NSMutableArray<UTType*>* content_types = [NSMutableArray array];
    for (const auto& ext : extensions) {
      if (ext.size() < 2 || ext[0] != '.') {
        continue;
      }
      NSString* raw_ext = ToNSString(ext.substr(1));
      if (!raw_ext || [raw_ext length] == 0) {
        continue;
      }
      UTType* ut_type = [UTType typeWithFilenameExtension:raw_ext];
      if (ut_type && ![content_types containsObject:ut_type]) {
        [content_types addObject:ut_type];
      }
    }
    if ([content_types count] > 0) {
      [panel setAllowedContentTypes:content_types];
      if (mode == FileDialogMode::SaveFile) {
        [panel setAllowsOtherFileTypes:NO];
      }
    }
    return;
  }
#endif

  NSMutableArray<NSString*>* file_types = [NSMutableArray array];
  for (const auto& ext : extensions) {
    if (ext.size() < 2 || ext[0] != '.') {
      continue;
    }
    NSString* raw_ext = ToNSString(ext.substr(1));
    if (raw_ext && [raw_ext length] > 0 && ![file_types containsObject:raw_ext]) {
      [file_types addObject:raw_ext];
    }
  }
  if ([file_types count] > 0) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    [panel setAllowedFileTypes:file_types];
#pragma clang diagnostic pop
    if (mode == FileDialogMode::SaveFile) {
      [panel setAllowsOtherFileTypes:NO];
    }
  }
}

void CollectSelectedPaths(NSSavePanel* panel,
                          FileDialogMode mode,
                          std::vector<std::string>& out) {
  const bool directory_only = IsDirectoryMode(mode);
  auto append_url = [&](NSURL* url) {
    if (!url || ![url isFileURL]) {
      return;
    }
    NSString* ns_path = [url path];
    if (!ns_path || [ns_path length] == 0) {
      return;
    }
    if (directory_only) {
      BOOL is_dir = NO;
      if (![[NSFileManager defaultManager] fileExistsAtPath:ns_path isDirectory:&is_dir] ||
          !is_dir) {
        return;
      }
    }
    std::string path = ToStdString(ns_path);
    if (!path.empty()) {
      out.push_back(std::move(path));
    }
  };

  if (IsMultipleMode(mode)) {
    NSOpenPanel* open_panel = static_cast<NSOpenPanel*>(panel);
    for (NSURL* url in [open_panel URLs]) {
      append_url(url);
    }
    return;
  }

  append_url([panel URL]);
}

}  // namespace

bool FileDialog::IsSupported() { return true; }

bool FileDialog::IsModeSupported(FileDialogMode mode) {
  return mode >= FileDialogMode::OpenFile && mode <= FileDialogMode::SelectFolders;
}

FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
}

bool FileDialog::Impl::Close() {
  if (![NSThread isMainThread]) {
    return false;
  }
  return open && cancel && cancel();
}

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto alive_token = alive;
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

  auto start_on_main = [this, alive_token, cb_shared]() {
    if (!alive_token->load(std::memory_order_acquire)) {
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    @autoreleasepool {
      @try {
        [NSApplication sharedApplication];

        FileDialogMode local_mode;
        std::shared_ptr<Window> local_parent;
        std::vector<std::string> local_extensions;
        std::string local_suggested;
        std::string local_prompt;
        std::string local_message;
        bool local_can_create = false;
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          local_mode = mode;
          local_parent = parent;
          local_extensions = extensions;
          local_suggested = suggested_name;
          local_prompt = prompt;
          local_message = message;
          local_can_create = can_create_directories;
        }

        NSWindow* parent_window = nil;
        if (local_parent) {
          parent_window = (__bridge NSWindow*)local_parent->GetNativeObject();
          if (!parent_window || ![parent_window isKindOfClass:[NSWindow class]] ||
              !parent_window.visible || parent_window.miniaturized || parent_window.attachedSheet) {
            {
              std::lock_guard<std::mutex> lock(state_mutex);
              opening = false;
              open = false;
              result = FileDialogResult::Failed;
              error = "Picker parent must be visible and have no attached sheet";
            }
            if (*cb_shared) (*cb_shared)(false);
            return;
          }
        }

        NSSavePanel* panel = nil;
        if (local_mode == FileDialogMode::SaveFile) {
          panel = [NSSavePanel savePanel];
        } else {
          NSOpenPanel* open_panel = [NSOpenPanel openPanel];
          const BOOL select_folder = IsDirectoryMode(local_mode) ? YES : NO;
          [open_panel setCanChooseFiles:(select_folder ? NO : YES)];
          [open_panel setCanChooseDirectories:(select_folder ? YES : NO)];
          [open_panel setAllowsMultipleSelection:(IsMultipleMode(local_mode) ? YES : NO)];
          panel = open_panel;
        }
        if (!panel) {
          {
            std::lock_guard<std::mutex> lock(state_mutex);
            opening = false;
            open = false;
            result = FileDialogResult::Failed;
            error = "Failed to create native file panel";
          }
          if (*cb_shared) (*cb_shared)(false);
          return;
        }

        [panel setCanCreateDirectories:(local_can_create ? YES : NO)];
        if (!local_prompt.empty()) {
          if (NSString* prompt_str = ToNSString(local_prompt)) {
            [panel setPrompt:prompt_str];
          }
        }
        if (!local_message.empty()) {
          if (NSString* message_str = ToNSString(local_message)) {
            [panel setMessage:message_str];
          }
        }
        if (local_mode == FileDialogMode::SaveFile && !local_suggested.empty()) {
          if (NSString* name_str = ToNSString(local_suggested)) {
            [panel setNameFieldStringValue:name_str];
          }
        }
        ApplyFileTypes(panel, local_mode, local_extensions);

#if !__has_feature(objc_arc)
        [panel retain];
#endif
        struct AsyncState {
          FileDialog::Impl* impl;
          std::shared_ptr<std::atomic<bool>> alive;
          std::shared_ptr<std::function<void(bool)>> cb;
          FileDialogMode mode;
          NSSavePanel* panel;
          NSWindow* parent_window;
          std::atomic<bool> done{false};
        };
        auto state = std::make_shared<AsyncState>();
        state->impl = this;
        state->alive = alive_token;
        state->cb = cb_shared;
        state->mode = local_mode;
        state->panel = panel;
        state->parent_window = parent_window;

        {
          std::lock_guard<std::mutex> lock(state_mutex);
          open = true;
          cancel = [state]() -> bool {
            if (![NSThread isMainThread] || state->done.load(std::memory_order_acquire)) {
              return false;
            }
            [state->panel cancel:nil];
            if (!state->done.load(std::memory_order_acquire) && state->parent_window &&
                [state->parent_window attachedSheet] == state->panel) {
              [state->parent_window endSheet:state->panel returnCode:NSModalResponseCancel];
            }
            return true;
          };
        }

        auto* state_holder = new std::shared_ptr<AsyncState>(state);
        void (^on_complete)(NSModalResponse) = ^(NSModalResponse resp) {
          std::unique_ptr<std::shared_ptr<AsyncState>> owned(state_holder);
          auto s = *owned;
          bool expected = false;
          if (!s->done.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;
          }

          std::vector<std::string> picked;
          if (resp == NSModalResponseOK) {
            CollectSelectedPaths(s->panel, s->mode, picked);
          }

#if !__has_feature(objc_arc)
          if (s->panel) {
            [s->panel release];
            s->panel = nil;
          }
#endif

          bool accepted = false;
          if (s->alive->load(std::memory_order_acquire)) {
            std::lock_guard<std::mutex> lock(s->impl->state_mutex);
            s->impl->cancel = {};
            s->impl->open = false;
            s->impl->opening = false;
            if (resp == NSModalResponseOK) {
              if (picked.empty()) {
                s->impl->paths.clear();
                s->impl->error = "The file panel returned no usable file URL";
                s->impl->result = FileDialogResult::Failed;
              } else {
                s->impl->paths = std::move(picked);
                s->impl->error.clear();
                s->impl->result = FileDialogResult::Accepted;
                accepted = true;
              }
            } else {
              s->impl->paths.clear();
              s->impl->error.clear();
              s->impl->result = FileDialogResult::Cancelled;
            }
          }
          if (*s->cb) {
            (*s->cb)(accepted);
          }
        };

        if (parent_window) {
          [panel beginSheetModalForWindow:parent_window completionHandler:on_complete];
        } else {
          [panel beginWithCompletionHandler:on_complete];
        }
      } @catch (NSException* ex) {
        std::string reason = ToStdString([ex reason]);
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          cancel = {};
          open = false;
          opening = false;
          paths.clear();
          error = reason.empty() ? "Native file panel threw an exception" : reason;
          result = FileDialogResult::Failed;
        }
        NATIVEAPI_LOG_ERROR("FileDialog", "OpenAsync failed: " << error);
        if (*cb_shared) (*cb_shared)(false);
      }
    }
  };

  if ([NSThread isMainThread]) {
    start_on_main();
  } else {
    file_io::DeliverOnMainOrInline(std::move(start_on_main));
  }
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::string path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) return -1;
    if (index < selected_files.size() && selected_files[index].byte_size >= 0) {
      return selected_files[index].byte_size;
    }
    if (index >= paths.size()) return -1;
    path = paths[index];
  }
  return file_io::GetPosixFileSize(path);
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::string src_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || index >= paths.size()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    src_path = paths[index];
  }

  std::thread([src_path, dst = destination_path, cb = std::move(callback)]() mutable {
    const bool ok = (file_io::StreamCopyPosixFile(src_path, dst) == FileReadTextStatus::Ok);
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string& source_path,
                                                   std::function<void(bool)> callback) const {
  std::string dst_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || paths.empty()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    dst_path = paths.front();
  }

  std::thread([src = source_path, dst_path, cb = std::move(callback)]() mutable {
    const bool ok = (file_io::StreamCopyPosixFile(src, dst_path) == FileReadTextStatus::Ok);
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

bool FileDialog::Impl::Open() {
  if (![NSThread isMainThread]) {
    error = "File dialogs must be opened on the main thread";
    result = FileDialogResult::Failed;
    return false;
  }

  @autoreleasepool {
    @try {
    [NSApplication sharedApplication];

    NSWindow* parent_window = nil;
    if (parent) {
      parent_window = (__bridge NSWindow*)parent->GetNativeObject();
      if (!parent_window || ![parent_window isKindOfClass:[NSWindow class]]) {
        error = "Invalid picker parent";
        result = FileDialogResult::Failed;
        return false;
      }
      // A nested blocking Open cannot wait for another sheet to finish.
      // Never convert a requested sheet to an application-modal picker.
      if (!parent_window.visible || parent_window.miniaturized || parent_window.attachedSheet) {
        error = "Picker parent must be visible and have no attached sheet";
        result = FileDialogResult::Failed;
        return false;
      }
    }

    NSSavePanel* panel = nil;
    if (mode == FileDialogMode::SaveFile) {
      panel = [NSSavePanel savePanel];
    } else {
      NSOpenPanel* open_panel = [NSOpenPanel openPanel];
      const BOOL select_folder = IsDirectoryMode(mode) ? YES : NO;
      [open_panel setCanChooseFiles:(select_folder ? NO : YES)];
      [open_panel setCanChooseDirectories:(select_folder ? YES : NO)];
      [open_panel setAllowsMultipleSelection:(IsMultipleMode(mode) ? YES : NO)];
      panel = open_panel;
    }
    if (!panel) {
      error = "Failed to create native file panel";
      result = FileDialogResult::Failed;
      return false;
    }

#if !__has_feature(objc_arc)
    [panel retain];
#endif
    struct PanelGuard {
      Impl& self;
      NSSavePanel* panel;
      ~PanelGuard() {
        self.cancel = {};
        self.open = false;
#if !__has_feature(objc_arc)
        if (panel) {
          [panel release];
        }
#endif
      }
    } guard{*this, panel};

    [panel setCanCreateDirectories:(can_create_directories ? YES : NO)];

    if (!prompt.empty()) {
      NSString* prompt_str = ToNSString(prompt);
      if (prompt_str) {
        [panel setPrompt:prompt_str];
      }
    }

    if (!message.empty()) {
      NSString* message_str = ToNSString(message);
      if (message_str) {
        [panel setMessage:message_str];
      }
    }

    if (mode == FileDialogMode::SaveFile && !suggested_name.empty()) {
      NSString* name_str = ToNSString(suggested_name);
      if (name_str) {
        [panel setNameFieldStringValue:name_str];
      }
    }

    ApplyFileTypes(panel, mode, extensions);

    NSModalResponse response = NSModalResponseCancel;
    open = true;

    if (parent_window) {
      // Attach as a window sheet and pump the default run loop without
      // forcibly activating the app, so non-activating floating panels keep
      // their focus ownership.
      struct SheetSession {
        bool done = false;
        NSModalResponse response = NSModalResponseCancel;
      };
      auto session = std::make_shared<SheetSession>();
      cancel = [panel, parent_window, session]() -> bool {
        if (![NSThread isMainThread] || session->done) {
          return false;
        }
        [panel cancel:nil];
        if (!session->done && [parent_window attachedSheet] == panel) {
          [parent_window endSheet:panel returnCode:NSModalResponseCancel];
        }
        PostWakeupEvent();
        return true;
      };

      [panel beginSheetModalForWindow:parent_window
                    completionHandler:^(NSModalResponse resp) {
                      if (session->done) {
                        return;
                      }
                      session->response = resp;
                      session->done = true;
                      PostWakeupEvent();
                    }];

      while (!session->done) {
        @autoreleasepool {
          NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                              untilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]
                                                 inMode:NSDefaultRunLoopMode
                                                dequeue:YES];
          if (event) {
            [NSApp sendEvent:event];
            [NSApp updateWindows];
          }
        }
      }
      response = session->response;
    } else {
      bool modal_done = false;
      cancel = [panel, &modal_done]() -> bool {
        if (![NSThread isMainThread] || modal_done) {
          return false;
        }
        [panel cancel:nil];
        return true;
      };
      response = [panel runModal];
      modal_done = true;
    }

    if (response == NSModalResponseOK) {
      CollectSelectedPaths(panel, mode, paths);
      if (paths.empty()) {
        error = "The file panel returned no usable file URL";
        result = FileDialogResult::Failed;
        return false;
      }
    }
    result = paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
    return true;
    } @catch (NSException* ex) {
      paths.clear();
      std::string reason = ToStdString([ex reason]);
      error = reason.empty() ? "Native file panel threw an exception" : reason;
      NATIVEAPI_LOG_ERROR("FileDialog", "Open failed: " << error);
      result = FileDialogResult::Failed;
      return false;
    }
  }
}

}  // namespace nativeapi
