#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>
#if __has_include(<UniformTypeIdentifiers/UniformTypeIdentifiers.h>)
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
asm(".linker_option \"-weak_framework\", \"UniformTypeIdentifiers\"");
#define NATIVEAPI_IOS_HAS_UTTYPE 1
#else
#define NATIVEAPI_IOS_HAS_UTTYPE 0
#endif

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog_impl.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "ios_runtime.h"

namespace nativeapi {
namespace {

std::string NSStringToStd(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string{};
}

NSString* StdToNSString(const std::string& str) {
  NSString* result = [NSString stringWithUTF8String:str.c_str()];
  return result ? result : @"";
}

bool IsDirectoryMode(FileDialogMode mode) {
  return mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
}

bool IsMultipleMode(FileDialogMode mode) {
  return mode == FileDialogMode::OpenFiles || mode == FileDialogMode::SelectFolders;
}

struct ScopedUrlEntry {
  NSURL* url = nil;
  bool accessed = false;

  ScopedUrlEntry(NSURL* u, bool acc) : url(u), accessed(acc) {
#if !__has_feature(objc_arc)
    if (url) {
      [url retain];
    }
#endif
  }

  ~ScopedUrlEntry() {
    if (url) {
      if (accessed) {
        [url stopAccessingSecurityScopedResource];
      }
#if !__has_feature(objc_arc)
      [url release];
#endif
      url = nil;
    }
  }

  ScopedUrlEntry(const ScopedUrlEntry&) = delete;
  ScopedUrlEntry& operator=(const ScopedUrlEntry&) = delete;
};

struct IosSelectedUrls {
  std::vector<std::shared_ptr<ScopedUrlEntry>> entries;
};

std::string QueryUrlMimeType(NSURL* url, const std::string& display_name) {
#if NATIVEAPI_IOS_HAS_UTTYPE
  if (@available(iOS 14.0, *)) {
    UTType* content_type = nil;
    if ([url getResourceValue:&content_type forKey:NSURLContentTypeKey error:nil] && content_type) {
      if (content_type.preferredMIMEType.length > 0) {
        return NSStringToStd(content_type.preferredMIMEType);
      }
    }
    NSString* ext = [url pathExtension];
    if (ext.length > 0) {
      UTType* ext_type = [UTType typeWithFilenameExtension:ext];
      if (ext_type && ext_type.preferredMIMEType.length > 0) {
        return NSStringToStd(ext_type.preferredMIMEType);
      }
    }
  }
#endif
  return file_io::InferMimeTypeFromName(display_name);
}

int64_t QueryUrlFileSize(NSURL* url) {
  if (!url) {
    return -1;
  }
  NSNumber* is_dir = nil;
  if ([url getResourceValue:&is_dir forKey:NSURLIsDirectoryKey error:nil] && [is_dir boolValue]) {
    return -1;
  }
  NSNumber* file_size = nil;
  if ([url getResourceValue:&file_size forKey:NSURLFileSizeKey error:nil] && file_size) {
    return [file_size longLongValue];
  }
  NSString* path = [url path];
  if (path.length > 0) {
    return file_io::GetPosixFileSize(NSStringToStd(path));
  }
  return -1;
}

std::string CreateStagingSavePath(const std::string& suggested_name,
                                  const std::vector<std::string>& extensions) {
  NSString* temp_dir = NSTemporaryDirectory();
  if (!temp_dir || temp_dir.length == 0) {
    return {};
  }
  std::string name = suggested_name.empty() ? "Untitled" : suggested_name;
  if (!extensions.empty() && extensions.front() != "*" && name.find('.') == std::string::npos) {
    name += extensions.front();
  }
  std::string base_dir = NSStringToStd(temp_dir);
  while (base_dir.size() > 1 && base_dir.back() == '/') {
    base_dir.pop_back();
  }
  static std::atomic<uint64_t> seq{0};
  const std::string subdir =
      base_dir + "/nativeapi_save_" + std::to_string(seq.fetch_add(1, std::memory_order_relaxed));
  std::error_code ec;
  std::filesystem::create_directories(subdir, ec);
  if (ec) {
    return {};
  }
  const std::string file_path = subdir + "/" + file_io::SanitizeFilename(name);
  int fd = ::open(file_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) {
    return {};
  }
  ::close(fd);
  return file_path;
}

void CleanupStagingSavePath(const std::string& staging_path) {
  if (staging_path.empty()) {
    return;
  }
  std::error_code ec;
  std::filesystem::path p(staging_path);
  std::filesystem::remove(p, ec);
  if (p.has_parent_path()) {
    std::filesystem::remove(p.parent_path(), ec);
  }
}

struct PickerCompletion {
  std::atomic<bool> fired{false};
  std::function<void(NSArray<NSURL*>* urls, bool cancelled)> handler;
};

}  // namespace
}  // namespace nativeapi

@interface NativeApiDocumentPickerDelegate
    : NSObject <UIDocumentPickerDelegate, UIAdaptivePresentationControllerDelegate> {
 @public
  std::shared_ptr<nativeapi::PickerCompletion> _completion;
}
@end

@implementation NativeApiDocumentPickerDelegate

- (void)finishWithURLs:(NSArray<NSURL*>*)urls cancelled:(BOOL)cancelled {
  if (!_completion) {
    return;
  }
  bool expected = false;
  if (!_completion->fired.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  auto handler = std::move(_completion->handler);
  _completion.reset();
  if (handler) {
    handler(urls, cancelled == YES);
  }
}

- (void)documentPicker:(UIDocumentPickerViewController*)controller
    didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
  (void)controller;
  [self finishWithURLs:urls cancelled:NO];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller {
  (void)controller;
  [self finishWithURLs:nil cancelled:YES];
}

- (void)presentationControllerDidDismiss:(UIPresentationController*)presentationController {
  (void)presentationController;
  [self finishWithURLs:nil cancelled:YES];
}

@end

namespace nativeapi {
namespace {

UIDocumentPickerViewController* CreateDocumentPicker(FileDialogMode mode,
                                                     const std::vector<std::string>& extensions,
                                                     const std::string& staging_save_path) {
  if (mode == FileDialogMode::SaveFile) {
    if (staging_save_path.empty()) {
      return nil;
    }
    NSURL* staging_url = [NSURL fileURLWithPath:StdToNSString(staging_save_path)];
    if (!staging_url) {
      return nil;
    }
#if NATIVEAPI_IOS_HAS_UTTYPE
    if (@available(iOS 14.0, *)) {
      UIDocumentPickerViewController* picker =
          [[UIDocumentPickerViewController alloc] initForExportingURLs:@[ staging_url ] asCopy:NO];
      return picker;
    }
#endif
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    return [[UIDocumentPickerViewController alloc]
        initWithURL:staging_url
             inMode:UIDocumentPickerModeExportToService];
#pragma clang diagnostic pop
  }

  const bool is_folder = IsDirectoryMode(mode);
  const bool is_multi = IsMultipleMode(mode);

#if NATIVEAPI_IOS_HAS_UTTYPE
  if (@available(iOS 14.0, *)) {
    NSMutableArray<UTType*>* content_types = [NSMutableArray array];
    if (is_folder) {
      [content_types addObject:UTTypeFolder];
    } else {
      bool wildcard = extensions.empty();
      for (const auto& ext : extensions) {
        if (ext == "*") {
          wildcard = true;
          break;
        }
      }
      if (wildcard) {
        [content_types addObject:UTTypeItem];
      } else {
        for (const auto& ext : extensions) {
          if (ext.size() < 2 || ext[0] != '.') {
            continue;
          }
          UTType* t = [UTType typeWithFilenameExtension:StdToNSString(ext.substr(1))];
          if (t && ![content_types containsObject:t]) {
            [content_types addObject:t];
          }
        }
        if (content_types.count == 0) {
          [content_types addObject:UTTypeItem];
        }
      }
    }
    UIDocumentPickerViewController* picker =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:content_types
                                                                    asCopy:NO];
    picker.allowsMultipleSelection = is_multi ? YES : NO;
    return picker;
  }
#endif

  NSMutableArray<NSString*>* utis = [NSMutableArray array];
  if (is_folder) {
    [utis addObject:@"public.folder"];
  } else {
    [utis addObject:@"public.item"];
  }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  UIDocumentPickerViewController* picker =
      [[UIDocumentPickerViewController alloc] initWithDocumentTypes:utis
                                                             inMode:UIDocumentPickerModeOpen];
#pragma clang diagnostic pop
  if (@available(iOS 11.0, *)) {
    picker.allowsMultipleSelection = is_multi ? YES : NO;
  }
  return picker;
}

struct DelegateHolder {
  NativeApiDocumentPickerDelegate* delegate = nil;
  UIDocumentPickerViewController* picker = nil;

  ~DelegateHolder() {
#if !__has_feature(objc_arc)
    if (picker) {
      picker.delegate = nil;
      [picker release];
    }
    if (delegate) {
      [delegate release];
    }
#else
    if (picker) {
      picker.delegate = nil;
    }
#endif
  }
};

}  // namespace

bool FileDialog::IsSupported() { return true; }

bool FileDialog::IsModeSupported(FileDialogMode mode) {
  return mode >= FileDialogMode::OpenFile && mode <= FileDialogMode::SelectFolders;
}

FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
  std::function<bool()> cancel_fn;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    cancel_fn = std::move(cancel);
    platform_data.reset();
  }
  if (cancel_fn) {
    cancel_fn();
  }
}

bool FileDialog::Impl::Close() {
  std::function<bool()> cancel_fn;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!open || !cancel) {
      return false;
    }
    cancel_fn = cancel;
  }
  return cancel_fn();
}

bool FileDialog::Impl::Open() {
  if ([NSThread isMainThread]) {
    error = "Use OpenAsync() on iOS; UIKit cannot block the main thread for file pickers";
    result = FileDialogResult::Failed;
    return false;
  }
  std::mutex wait_mutex;
  std::condition_variable cv;
  bool done = false;
  OpenAsync([&](bool) {
    std::lock_guard<std::mutex> lock(wait_mutex);
    done = true;
    cv.notify_all();
  });
  std::unique_lock<std::mutex> lock(wait_mutex);
  cv.wait(lock, [&] { return done; });
  return result == FileDialogResult::Accepted || result == FileDialogResult::Cancelled;
}

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto alive_token = alive;
  auto launch = [this, alive_token, cb = std::move(callback)]() mutable {
    if (!alive_token->load(std::memory_order_acquire)) {
      if (cb) cb(false);
      return;
    }

    @autoreleasepool {
      FileDialogMode local_mode;
      std::shared_ptr<Window> local_parent;
      std::vector<std::string> local_extensions;
      std::string local_suggested_name;
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        local_mode = mode;
        local_parent = parent;
        local_extensions = extensions;
        local_suggested_name = suggested_name;
      }

      UIViewController* presenter = ios::GetTopPresentingViewController(local_parent);
      if (!presenter) {
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          opening = false;
          open = false;
          result = FileDialogResult::Failed;
          error = "No active UIViewController available to present file picker";
        }
        if (cb) cb(false);
        return;
      }

      std::string staging_path;
      if (local_mode == FileDialogMode::SaveFile) {
        staging_path = CreateStagingSavePath(local_suggested_name, local_extensions);
        if (staging_path.empty()) {
          {
            std::lock_guard<std::mutex> lock(state_mutex);
            opening = false;
            open = false;
            result = FileDialogResult::Failed;
            error = "Failed to create temporary staging file for save picker";
          }
          if (cb) cb(false);
          return;
        }
      }

      UIDocumentPickerViewController* picker =
          CreateDocumentPicker(local_mode, local_extensions, staging_path);
      if (!picker) {
        CleanupStagingSavePath(staging_path);
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          opening = false;
          open = false;
          result = FileDialogResult::Failed;
          error = "Failed to create UIDocumentPickerViewController";
        }
        if (cb) cb(false);
        return;
      }

      auto holder = std::make_shared<DelegateHolder>();
      holder->picker = picker;
      holder->delegate = [[NativeApiDocumentPickerDelegate alloc] init];

      auto completion = std::make_shared<PickerCompletion>();
      auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(cb));

      completion->handler = [this, alive_token, holder, cb_shared, staging_path](
                                NSArray<NSURL*>* urls, bool cancelled) {
        CleanupStagingSavePath(staging_path);
        bool accepted = false;
        if (alive_token->load(std::memory_order_acquire)) {
          std::vector<std::string> new_paths;
          std::vector<FileDialogSelectedFile> new_files;
          auto scoped = std::make_shared<IosSelectedUrls>();

          if (!cancelled && urls && urls.count > 0) {
            for (NSURL* url in urls) {
              if (!url) continue;
              const BOOL accessed = [url startAccessingSecurityScopedResource];
              scoped->entries.push_back(std::make_shared<ScopedUrlEntry>(url, accessed == YES));
              NSString* path_ns = [url path];
              std::string path_str =
                  (path_ns && path_ns.length > 0) ? NSStringToStd(path_ns) : NSStringToStd(url.absoluteString);
              std::string name_str = NSStringToStd(url.lastPathComponent);
              if (name_str.empty()) {
                name_str = file_io::ExtractDisplayName(path_str);
              }
              FileDialogSelectedFile entry;
              entry.name = name_str;
              entry.mime_type = QueryUrlMimeType(url, name_str);
              entry.byte_size = QueryUrlFileSize(url);
              new_paths.push_back(std::move(path_str));
              new_files.push_back(std::move(entry));
            }
          }

          {
            std::lock_guard<std::mutex> lock(state_mutex);
            cancel = {};
            open = false;
            opening = false;
            if (!new_paths.empty()) {
              paths = std::move(new_paths);
              selected_files = std::move(new_files);
              platform_data = std::move(scoped);
              result = FileDialogResult::Accepted;
              error.clear();
              accepted = true;
            } else {
              paths.clear();
              selected_files.clear();
              platform_data.reset();
              result = FileDialogResult::Cancelled;
              error.clear();
              accepted = false;
            }
          }
        }
        if (*cb_shared) {
          (*cb_shared)(accepted);
        }
      };

      holder->delegate->_completion = completion;
      picker.delegate = holder->delegate;
      if (@available(iOS 13.0, *)) {
        picker.presentationController.delegate = holder->delegate;
      }

      {
        std::lock_guard<std::mutex> lock(state_mutex);
        open = true;
        cancel = [holder, completion]() -> bool {
          auto dismiss = [holder, completion]() {
            if (holder->picker) {
              [holder->picker dismissViewControllerAnimated:YES completion:nil];
            }
            if (holder->delegate) {
              [holder->delegate finishWithURLs:nil cancelled:YES];
            }
          };
          if ([NSThread isMainThread]) {
            dismiss();
          } else {
            ios::DispatchToMain(std::move(dismiss));
          }
          return true;
        };
      }

      [presenter presentViewController:picker animated:YES completion:nil];
    }
  };

  if ([NSThread isMainThread]) {
    launch();
  } else {
    ios::DispatchToMain(std::move(launch));
  }
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::shared_ptr<IosSelectedUrls> scoped;
  std::string path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) return -1;
    if (index < selected_files.size() && selected_files[index].byte_size >= 0) {
      return selected_files[index].byte_size;
    }
    scoped = std::static_pointer_cast<IosSelectedUrls>(platform_data);
    if (index < paths.size()) {
      path = paths[index];
    }
  }
  if (scoped && index < scoped->entries.size() && scoped->entries[index]) {
    @autoreleasepool {
      return QueryUrlFileSize(scoped->entries[index]->url);
    }
  }
  return file_io::GetPosixFileSize(path);
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::shared_ptr<ScopedUrlEntry> url_entry;
  std::string src_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    auto scoped = std::static_pointer_cast<IosSelectedUrls>(platform_data);
    if (scoped && index < scoped->entries.size()) {
      url_entry = scoped->entries[index];
    }
    if (index < paths.size()) {
      src_path = paths[index];
    }
  }

  if (!url_entry && src_path.empty()) {
    file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
      if (cb) cb(false);
    });
    return;
  }

  std::thread([url_entry, src_path, dst = destination_path, cb = std::move(callback)]() mutable {
    bool ok = false;
    @autoreleasepool {
      if (url_entry && url_entry->url) {
        NSFileCoordinator* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError* coord_error = nil;
        __block bool copied = false;
        const std::string dst_copy = dst;
        [coordinator coordinateReadingItemAtURL:url_entry->url
                                        options:0
                                          error:&coord_error
                                     byAccessor:^(NSURL* newURL) {
                                       NSString* p = [newURL path];
                                       if (p && p.length > 0) {
                                         copied = (file_io::StreamCopyPosixFile(NSStringToStd(p),
                                                                                dst_copy) ==
                                                   FileReadTextStatus::Ok);
                                       }
                                     }];
#if !__has_feature(objc_arc)
        [coordinator release];
#endif
        ok = (coord_error == nil) && copied;
      } else {
        ok = (file_io::StreamCopyPosixFile(src_path, dst) == FileReadTextStatus::Ok);
      }
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string& source_path,
                                                   std::function<void(bool)> callback) const {
  std::shared_ptr<ScopedUrlEntry> url_entry;
  std::string dst_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || paths.empty()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    auto scoped = std::static_pointer_cast<IosSelectedUrls>(platform_data);
    if (scoped && !scoped->entries.empty()) {
      url_entry = scoped->entries.front();
    }
    dst_path = paths.front();
  }

  std::thread([url_entry, src = source_path, dst_path, cb = std::move(callback)]() mutable {
    bool ok = false;
    @autoreleasepool {
      if (url_entry && url_entry->url) {
        NSFileCoordinator* coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        NSError* coord_error = nil;
        __block bool written = false;
        const std::string src_copy = src;
        [coordinator coordinateWritingItemAtURL:url_entry->url
                                        options:NSFileCoordinatorWritingForReplacing
                                          error:&coord_error
                                     byAccessor:^(NSURL* newURL) {
                                       NSString* p = [newURL path];
                                       if (p && p.length > 0) {
                                         written = (file_io::StreamCopyPosixFile(src_copy,
                                                                                 NSStringToStd(p)) ==
                                                    FileReadTextStatus::Ok);
                                       }
                                     }];
#if !__has_feature(objc_arc)
        [coordinator release];
#endif
        ok = (coord_error == nil) && written;
      } else {
        ok = (file_io::StreamCopyPosixFile(src, dst_path) == FileReadTextStatus::Ok);
      }
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

}  // namespace nativeapi
