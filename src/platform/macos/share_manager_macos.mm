#import <Cocoa/Cocoa.h>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../share_manager_impl.h"
#include "../../window.h"
#include "string_utils_macos.h"

namespace nativeapi::share_internal {
namespace {

struct MacShareCompletion {
  std::atomic<bool> fired{false};
  std::function<void(const ShareResult&)> callback;

  void Settle(ShareResult result) {
    bool expected = false;
    if (!fired.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(callback);
    DeliverShareResult(std::move(cb), std::move(result));
  }
};

NSMutableSet* ActiveShareDelegates() {
  static NSMutableSet* delegates = [[NSMutableSet alloc] init];
  return delegates;
}

}  // namespace
}  // namespace nativeapi::share_internal

@interface NativeApiSharingServicePickerDelegate
    : NSObject <NSSharingServicePickerDelegate, NSSharingServiceDelegate> {
 @public
  std::shared_ptr<nativeapi::share_internal::MacShareCompletion> _completion;
  NSSharingServicePicker* _picker;
#if __has_feature(objc_arc)
  __weak NSWindow* _sourceWindow;
#else
  NSWindow* _sourceWindow;
#endif
  NSString* _subject;
  BOOL _finished;
}
- (void)attachPicker:(NSSharingServicePicker*)picker
        sourceWindow:(NSWindow*)sourceWindow
             subject:(NSString*)subject;
@end

@implementation NativeApiSharingServicePickerDelegate

- (void)attachPicker:(NSSharingServicePicker*)picker
        sourceWindow:(NSWindow*)sourceWindow
             subject:(NSString*)subject {
#if __has_feature(objc_arc)
  _picker = picker;
  _sourceWindow = sourceWindow;
  _subject = [subject copy];
#else
  [_picker release];
  _picker = [picker retain];
  _sourceWindow = sourceWindow;
  [_subject release];
  _subject = [subject copy];
#endif
  _finished = NO;
  _picker.delegate = self;
  [nativeapi::share_internal::ActiveShareDelegates() addObject:self];
}

- (void)cleanupDelegate {
  if (_finished) {
    return;
  }
  _finished = YES;
  if (_picker) {
    _picker.delegate = nil;
#if !__has_feature(objc_arc)
    [_picker release];
#endif
    _picker = nil;
  }
  _sourceWindow = nil;
  _completion.reset();
#if !__has_feature(objc_arc)
  [[self retain] autorelease];
#endif
  [nativeapi::share_internal::ActiveShareDelegates() removeObject:self];
}

#if !__has_feature(objc_arc)
- (void)dealloc {
  [_picker release];
  [_subject release];
  [super dealloc];
}
#endif

- (void)sharingServicePicker:(NSSharingServicePicker*)sharingServicePicker
     didChooseSharingService:(NSSharingService*)service {
  (void)sharingServicePicker;
  nativeapi::ShareResult result;
  if (service) {
    if (_subject && _subject.length > 0) {
      service.subject = _subject;
    }
    result.status = nativeapi::ShareStatus::Completed;
    NSString* title = service.title;
    if (!title || title.length == 0) {
      title = service.menuItemTitle;
    }
    result.chosen_target = nativeapi::ToStdString(title);
  } else {
    result.status = nativeapi::ShareStatus::Canceled;
  }

  auto completion = _completion;
  _completion.reset();
  if (completion) {
    completion->Settle(std::move(result));
  }

  if (!service) {
    [self cleanupDelegate];
  } else {
    // Keep delegate alive briefly for sourceWindowForShareItems: callback,
    // then release even if the chosen service never fires didShareItems:.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(10 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                     [self cleanupDelegate];
                   });
  }
}

- (id<NSSharingServiceDelegate>)sharingServicePicker:(NSSharingServicePicker*)sharingServicePicker
                           delegateForSharingService:(NSSharingService*)sharingService {
  (void)sharingServicePicker;
  (void)sharingService;
  return self;
}

- (NSWindow*)sharingService:(NSSharingService*)sharingService
    sourceWindowForShareItems:(NSArray*)items
          sharingContentScope:(NSSharingContentScope*)sharingContentScope {
  (void)sharingService;
  (void)items;
  (void)sharingContentScope;
  return _sourceWindow;
}

- (void)sharingService:(NSSharingService*)sharingService didShareItems:(NSArray*)items {
  (void)sharingService;
  (void)items;
  [self cleanupDelegate];
}

- (void)sharingService:(NSSharingService*)sharingService
      didFailToShareItems:(NSArray*)items
                    error:(NSError*)error {
  (void)sharingService;
  (void)items;
  (void)error;
  [self cleanupDelegate];
}

@end

namespace nativeapi::share_internal {
namespace {

NSWindow* ResolveTargetWindow(const std::shared_ptr<Window>& parent_window) {
  if (parent_window) {
    NSWindow* explicit_win = (__bridge NSWindow*)parent_window->GetNativeObject();
    if (explicit_win) {
      return explicit_win;
    }
  }
  if (!NSApp) {
    return nil;
  }
  if (NSWindow* key_win = [NSApp keyWindow]) {
    return key_win;
  }
  if (NSWindow* main_win = [NSApp mainWindow]) {
    return main_win;
  }
  for (NSWindow* win in [NSApp windows]) {
    if (win.isVisible && win.contentView) {
      return win;
    }
  }
  return nil;
}

void PresentSharePickerOnMain(ShareContent content,
                              std::optional<Rectangle> anchor_rect,
                              std::function<void(const ShareResult&)> callback) {
  auto completion = std::make_shared<MacShareCompletion>();
  completion->callback = std::move(callback);

  NSWindow* target_window = ResolveTargetWindow(content.parent_window);
  NSView* target_view = target_window ? target_window.contentView : nil;
  if (!target_view) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "No active NSWindow/NSView available to anchor NSSharingServicePicker";
    completion->Settle(std::move(failed));
    return;
  }

  NSMutableArray* items = [NSMutableArray array];

  if (HasNonEmptyText(content.text)) {
    NSString* ns_text = ToNSString(*content.text);
    if (ns_text) {
      [items addObject:ns_text];
    }
  }

  if (HasNonEmptyText(content.url)) {
    NSString* raw_url = ToNSString(*content.url);
    NSURL* parsed = raw_url ? [NSURL URLWithString:raw_url] : nil;
    if (parsed && parsed.scheme.length > 0) {
      [items addObject:parsed];
    } else if (raw_url) {
      [items addObject:raw_url];
    }
  }

  if (content.image) {
    NSImage* ns_image = (__bridge NSImage*)content.image->GetNativeObject();
    if (ns_image) {
      [items addObject:ns_image];
    } else {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "In-memory image has no valid native NSImage";
      completion->Settle(std::move(failed));
      return;
    }
  }

  NSFileManager* fm = [NSFileManager defaultManager];
  for (const auto& path : content.file_paths) {
    if (path.empty()) {
      continue;
    }
    NSURL* file_url = nil;
    if (file_io::StartsWithCaseInsensitive(path, "file://")) {
      NSString* raw = ToNSString(path);
      file_url = raw ? [NSURL URLWithString:raw] : nil;
      if (!file_url) {
        NSString* local = ToNSString(file_io::UriToLocalPathIfFileScheme(path));
        file_url = local ? [NSURL fileURLWithPath:local] : nil;
      }
    } else {
      NSString* local = ToNSString(path);
      file_url = local ? [NSURL fileURLWithPath:local] : nil;
    }
    if (!file_url || !file_url.path || ![fm fileExistsAtPath:file_url.path]) {
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Share file not found: " + path;
      completion->Settle(std::move(failed));
      return;
    }
    [items addObject:file_url];
  }

  if (items.count == 0) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "No valid items available to share";
    completion->Settle(std::move(failed));
    return;
  }

  NSSharingServicePicker* picker = [[NSSharingServicePicker alloc] initWithItems:items];
  if (!picker) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to initialize NSSharingServicePicker";
    completion->Settle(std::move(failed));
    return;
  }

  NativeApiSharingServicePickerDelegate* delegate =
      [[NativeApiSharingServicePickerDelegate alloc] init];
  delegate->_completion = completion;
  NSString* subject = HasNonEmptyText(content.title) ? ToNSString(*content.title) : nil;
  [delegate attachPicker:picker sourceWindow:target_window subject:subject];

  const NSRect bounds = target_view.bounds;
  Rectangle converted;
  if (anchor_rect.has_value()) {
    converted = ConvertTopLeftRectToCocoaViewRect(
        *anchor_rect, bounds.size.height, target_view.isFlipped == YES);
  } else {
    converted = ComputeCenteredFallbackRect(bounds.size.width, bounds.size.height, 1.0);
  }
  const NSRect cocoa_rect =
      NSMakeRect(converted.x, converted.y, converted.width, converted.height);

  @try {
    [picker showRelativeToRect:cocoa_rect ofView:target_view preferredEdge:NSRectEdgeMinY];
  } @catch (NSException* exception) {
    NATIVEAPI_LOG_ERROR("ShareManager",
                        "NSSharingServicePicker showRelativeToRect threw: "
                            << ToStdString(exception.reason));
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message =
        "Failed to show NSSharingServicePicker: " + ToStdString(exception.reason);
    completion->Settle(std::move(failed));
    [delegate cleanupDelegate];
  }

#if !__has_feature(objc_arc)
  [picker release];
  [delegate release];
#endif
}

}  // namespace

bool PlatformIsSupported() { return true; }

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback) {
  auto content_shared = std::make_shared<ShareContent>(content);
  auto cb_shared =
      std::make_shared<std::function<void(const ShareResult&)>>(std::move(callback));

  if ([NSThread isMainThread]) {
    PresentSharePickerOnMain(std::move(*content_shared), anchor_rect, std::move(*cb_shared));
    return;
  }

  RunOnMainThread([content_shared, anchor_rect, cb_shared]() mutable {
    PresentSharePickerOnMain(std::move(*content_shared), anchor_rect, std::move(*cb_shared));
  });
}

}  // namespace nativeapi::share_internal
