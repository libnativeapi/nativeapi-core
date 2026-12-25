#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../share_manager_impl.h"
#include "../../window.h"
#include "ios_runtime.h"

@interface NativeApiShareItemSource : NSObject <UIActivityItemSource>
- (instancetype)initWithItem:(id)item subject:(NSString*)subject;
@end

@implementation NativeApiShareItemSource {
  id _item;
  NSString* _subject;
}

- (instancetype)initWithItem:(id)item subject:(NSString*)subject {
  self = [super init];
  if (self) {
#if __has_feature(objc_arc)
    _item = item;
    _subject = [subject copy];
#else
    _item = [item retain];
    _subject = [subject copy];
#endif
  }
  return self;
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_item release];
  [_subject release];
  [super dealloc];
}
#endif

- (id)activityViewControllerPlaceholderItem:(UIActivityViewController*)activityViewController {
  (void)activityViewController;
  return _item;
}

- (id)activityViewController:(UIActivityViewController*)activityViewController
         itemForActivityType:(UIActivityType)activityType {
  (void)activityViewController;
  (void)activityType;
  return _item;
}

- (NSString*)activityViewController:(UIActivityViewController*)activityViewController
             subjectForActivityType:(UIActivityType)activityType {
  (void)activityViewController;
  (void)activityType;
  return _subject;
}

@end

namespace nativeapi::share_internal {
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

struct IosShareCompletion {
  std::atomic<bool> fired{false};
  std::function<void(const ShareResult&)> callback;
  std::string temp_file_path;

  void Settle(ShareResult result) {
    bool expected = false;
    if (!fired.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
      return;
    }
    if (!temp_file_path.empty()) {
      std::error_code ec;
      std::filesystem::remove(std::filesystem::u8path(temp_file_path), ec);
      temp_file_path.clear();
    }
    auto cb = std::move(callback);
    DeliverShareResult(std::move(cb), std::move(result));
  }
};

void PresentShareSheetOnMain(ShareContent content,
                             std::optional<Rectangle> anchor_rect,
                             std::function<void(const ShareResult&)> callback) {
  auto completion = std::make_shared<IosShareCompletion>();
  completion->callback = std::move(callback);

  UIViewController* presenter = ios::GetTopPresentingViewController(content.parent_window);
  if (!presenter) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "No active UIViewController available to present the share sheet";
    completion->Settle(std::move(failed));
    return;
  }

  NSMutableArray* items = [NSMutableArray array];
  NSString* subject =
      HasNonEmptyText(content.title) ? StdToNSString(*content.title) : nil;
  bool subject_attached = false;

  auto append_item = [&](id item) {
    if (!item) {
      return;
    }
    if (subject && subject.length > 0 && !subject_attached) {
      NativeApiShareItemSource* wrapped =
          [[NativeApiShareItemSource alloc] initWithItem:item subject:subject];
      [items addObject:wrapped];
#if !__has_feature(objc_arc)
      [wrapped release];
#endif
      subject_attached = true;
    } else {
      [items addObject:item];
    }
  };

  if (HasNonEmptyText(content.text)) {
    append_item(StdToNSString(*content.text));
  }

  if (HasNonEmptyText(content.url)) {
    NSString* raw_url = StdToNSString(*content.url);
    NSURL* parsed = [NSURL URLWithString:raw_url];
    if (parsed && parsed.scheme.length > 0) {
      append_item(parsed);
    } else {
      append_item(raw_url);
    }
  }

  if (content.image) {
    UIImage* ui_image = (__bridge UIImage*)content.image->GetNativeObject();
    if (ui_image) {
      append_item(ui_image);
    } else {
      NSString* temp_root = NSTemporaryDirectory();
      const std::string share_dir = MakeShareCacheDirectory(NSStringToStd(temp_root));
      CleanupStaleShareCacheDir(share_dir);
      const std::string png_path = GenerateUniqueShareFilePath(share_dir, "image.png");
      if (png_path.empty() || !content.image->SaveToFile(png_path)) {
        ShareResult failed;
        failed.status = ShareStatus::Failed;
        failed.error_message = "Failed to encode in-memory image for sharing";
        completion->Settle(std::move(failed));
        return;
      }
      completion->temp_file_path = png_path;
      NSURL* file_url = [NSURL fileURLWithPath:StdToNSString(png_path)];
      if (file_url) {
        append_item(file_url);
      }
    }
  }

  NSFileManager* fm = [NSFileManager defaultManager];
  for (const auto& path : content.file_paths) {
    if (path.empty()) {
      continue;
    }
    NSURL* file_url = nil;
    if (file_io::StartsWithCaseInsensitive(path, "file://")) {
      file_url = [NSURL URLWithString:StdToNSString(path)];
      if (!file_url) {
        file_url = [NSURL fileURLWithPath:StdToNSString(file_io::UriToLocalPathIfFileScheme(path))];
      }
    } else {
      file_url = [NSURL fileURLWithPath:StdToNSString(path)];
    }
    if (!file_url || !file_url.path || ![fm fileExistsAtPath:file_url.path]) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Share file not found: " + path;
      completion->Settle(std::move(failed));
      return;
    }
    append_item(file_url);
  }

  if (items.count == 0) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "No valid items available to share";
    completion->Settle(std::move(failed));
    return;
  }

  UIActivityViewController* controller =
      [[UIActivityViewController alloc] initWithActivityItems:items applicationActivities:nil];
  if (!controller) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to initialize UIActivityViewController";
    completion->Settle(std::move(failed));
    return;
  }

  // Mandatory iPad popover anchor to prevent NSGenericException crashes.
  UIPopoverPresentationController* popover = controller.popoverPresentationController;
  if (popover) {
    UIView* source_view = presenter.view;
    if (!source_view) {
      UIWindow* key_window = ios::GetActiveKeyWindow(content.parent_window);
      source_view = key_window;
    }
    if (source_view) {
      popover.sourceView = source_view;
      if (anchor_rect.has_value()) {
        const double x = std::isfinite(anchor_rect->x) ? anchor_rect->x : 0.0;
        const double y = std::isfinite(anchor_rect->y) ? anchor_rect->y : 0.0;
        const double w =
            (std::isfinite(anchor_rect->width) && anchor_rect->width > 0.0)
                ? anchor_rect->width
                : 1.0;
        const double h =
            (std::isfinite(anchor_rect->height) && anchor_rect->height > 0.0)
                ? anchor_rect->height
                : 1.0;
        CGRect window_rect = CGRectMake(x, y, w, h);
        CGRect source_rect =
            source_view.window ? [source_view convertRect:window_rect fromView:nil] : window_rect;
        popover.sourceRect = source_rect;
        popover.permittedArrowDirections = UIPopoverArrowDirectionAny;
      } else {
        const CGRect bounds = source_view.bounds;
        const Rectangle centered =
            ComputeCenteredFallbackRect(bounds.size.width, bounds.size.height, 0.0);
        popover.sourceRect =
            CGRectMake(centered.x, centered.y, centered.width, centered.height);
        popover.permittedArrowDirections = static_cast<UIPopoverArrowDirection>(0);
      }
    }
  }

  controller.completionWithItemsHandler = ^(UIActivityType activityType,
                                            BOOL completed,
                                            NSArray* returnedItems,
                                            NSError* activityError) {
    (void)returnedItems;
    ShareResult result;
    if (completed) {
      result.status = ShareStatus::Completed;
      result.chosen_target = NSStringToStd(activityType);
    } else if (activityError) {
      result.status = ShareStatus::Failed;
      result.error_message = NSStringToStd([activityError localizedDescription]);
      if (result.error_message.empty()) {
        result.error_message = "UIActivityViewController failed to complete sharing";
      }
    } else {
      result.status = ShareStatus::Canceled;
    }
    completion->Settle(std::move(result));
  };

  @try {
    [presenter presentViewController:controller animated:YES completion:nil];
  } @catch (NSException* exception) {
    NATIVEAPI_LOG_ERROR("ShareManager",
                        "presentViewController threw exception: "
                            << NSStringToStd(exception.reason));
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message =
        "Failed to present UIActivityViewController: " + NSStringToStd(exception.reason);
    completion->Settle(std::move(failed));
  }

#if !__has_feature(objc_arc)
  [controller release];
#endif
}

}  // namespace

bool PlatformIsSupported() { return true; }

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback) {
  auto content_copy = content;
  auto cb_shared =
      std::make_shared<std::function<void(const ShareResult&)>>(std::move(callback));

  if ([NSThread isMainThread]) {
    PresentShareSheetOnMain(std::move(content_copy), anchor_rect, std::move(*cb_shared));
    return;
  }

  ios::DispatchToMain([content_copy = std::move(content_copy), anchor_rect, cb_shared]() mutable {
    PresentShareSheetOnMain(std::move(content_copy), anchor_rect, std::move(*cb_shared));
  });
}

}  // namespace nativeapi::share_internal
