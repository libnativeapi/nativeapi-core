#include "../../drop_target_impl.h"

#include "drag_drop_utils_macos.h"
#include "string_utils_macos.h"

#include <algorithm>
#include <cstdlib>

#import <Cocoa/Cocoa.h>

namespace nativeapi {
namespace {

NSDictionary* FileURLOptions() {
  return @{NSPasteboardURLReadingFileURLsOnlyKey : @YES};
}

// Only remove directories we created, never paths supplied by the source.
struct DropDirectory {
  DropDirectory() {
    NSString* pattern =
        [NSTemporaryDirectory() stringByAppendingPathComponent:@"nativeapi-drop-XXXXXX"];
    path = ToStdString(pattern);
    if (path.empty() || !mkdtemp(path.data()))
      path.clear();
  }
  DropDirectory(const DropDirectory&) = delete;
  ~DropDirectory() {
    if (!path.empty()) {
      [[NSFileManager defaultManager] removeItemAtPath:ToNSString(path) error:nil];
    }
  }
  std::string path;
};

NSArray<NSString*>* ImageTypes() {
  return [@[ NSPasteboardTypePNG, NSPasteboardTypeTIFF ]
      arrayByAddingObjectsFromArray:NSImage.imageTypes];
}

bool IsHostingView(NSView* content) {
  for (Class cls = content.class; cls; cls = [cls superclass]) {
    if ([NSStringFromClass(cls) containsString:@"NSHostingView"])
      return true;
  }
  return false;
}

}  // namespace

// What the view reports to; implemented by DropTarget::Impl::Platform.
class DropTargetViewHandler {
 public:
  virtual ~DropTargetViewHandler() = default;
  virtual NSDragOperation Entered(Point position, NSDragOperation source_mask, bool has_data) = 0;
  virtual NSDragOperation Moved(Point position, NSDragOperation source_mask) = 0;
  virtual void Exited(Point position) = 0;
  virtual bool IsAccepted() const = 0;
  virtual bool Dropped(Point position, NSPasteboard* pasteboard) = 0;
};

}  // namespace nativeapi

// Laid over the window's content view so that the content (a Flutter view, a
// web view) needs no changes. It returns nil from -hitTest:, so mouse events go
// to the views below; AppKit finds drag destinations by their registered types
// instead.
@interface NativeAPIDropTargetView : NSView
@property(nonatomic, assign) nativeapi::DropTargetViewHandler* target;
@end

@implementation NativeAPIDropTargetView

- (NSView*)hitTest:(NSPoint)point {
  return nil;
}

- (BOOL)wantsPeriodicDraggingUpdates {
  return NO;
}

- (nativeapi::Point)positionOf:(id<NSDraggingInfo>)info {
  NSView* content = self.window.contentView ?: self;
  NSPoint point = [content convertPoint:info.draggingLocation fromView:nil];
  if (!content.isFlipped) {
    point.y = NSHeight(content.bounds) - point.y;
  }
  return {point.x, point.y};
}

- (BOOL)hasData:(id<NSDraggingInfo>)info {
  NSPasteboard* pasteboard = info.draggingPasteboard;
  return [pasteboard canReadObjectForClasses:@[ [NSURL class] ]
                                     options:nativeapi::FileURLOptions()] ||
         [pasteboard availableTypeFromArray:@[ NSPasteboardTypeString ]] != nil ||
         [pasteboard availableTypeFromArray:nativeapi::ImageTypes()] != nil ||
         [pasteboard availableTypeFromArray:NSFilePromiseReceiver.readableDraggedTypes] != nil;
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
  if (!self.target) {
    return NSDragOperationNone;
  }
  return self.target->Entered([self positionOf:info], info.draggingSourceOperationMask,
                              [self hasData:info]);
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
  if (!self.target) {
    return NSDragOperationNone;
  }
  return self.target->Moved([self positionOf:info], info.draggingSourceOperationMask);
}

- (void)draggingExited:(id<NSDraggingInfo>)info {
  if (self.target) {
    self.target->Exited([self positionOf:info]);
  }
}

// Also sent when a drop was refused after -draggingEntered: accepted it.
- (void)draggingEnded:(id<NSDraggingInfo>)info {
  if (self.target) {
    self.target->Exited([self positionOf:info]);
  }
}

- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)info {
  return self.target != nullptr && self.target->IsAccepted();
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
  if (!self.target || !self.target->IsAccepted()) {
    return NO;
  }
  return self.target->Dropped([self positionOf:info], info.draggingPasteboard);
}

@end

namespace nativeapi {

struct DropTarget::Impl::Platform : DropTargetViewHandler {
  explicit Platform(Impl* impl) : impl(impl) {}

  static unsigned SourceOperations(NSDragOperation mask) {
    unsigned result = 0;
    for (DragOperation operation :
         {DragOperation::Copy, DragOperation::Move, DragOperation::Link}) {
      if (mask & ToNSDragOperation(operation)) {
        result |= OperationBit(operation);
      }
    }
    return result;
  }

  NSDragOperation Entered(Point position, NSDragOperation source_mask, bool has_data) override {
    return ToNSDragOperation(impl->Entered(position, SourceOperations(source_mask), has_data));
  }
  NSDragOperation Moved(Point position, NSDragOperation source_mask) override {
    return ToNSDragOperation(impl->Moved(position, SourceOperations(source_mask)));
  }
  void Exited(Point position) override { impl->Exited(position); }
  bool IsAccepted() const override { return impl->accepted; }
  struct Delivery {
    Platform* platform;
    Point position;
    std::shared_ptr<DropDirectory> directory;
    std::vector<std::string> paths;
    std::string text;
    NSUInteger remaining = 0;
  };

  // Main queue only. No callback retains the target or a raw Platform pointer.
  // Erasing the pending entry invalidates the weak callback tokens.
  void Finish(std::shared_ptr<Delivery> delivery, std::string error) {
    pending.erase(std::remove(pending.begin(), pending.end(), delivery), pending.end());
    if (!error.empty()) {
      delivery->directory.reset();
      impl->owner->Emit(
          DropTargetFailedEvent(impl->window_id, delivery->position, std::move(error)));
      return;
    }
    completed.push_back(std::move(delivery->directory));
    impl->owner->Emit(DropTargetDroppedEvent(impl->window_id, delivery->position,
                                             std::move(delivery->paths),
                                             std::move(delivery->text)));
  }

  void Receive(const std::shared_ptr<Delivery>& delivery,
               NSArray<NSFilePromiseReceiver*>* promises) {
    pending.push_back(delivery);
    std::weak_ptr<Delivery> token = delivery;
    NSURL* directory = [NSURL fileURLWithPath:ToNSString(delivery->directory->path)
                                  isDirectory:YES];
    for (NSFilePromiseReceiver* receiver in promises) {
      [receiver receivePromisedFilesAtDestination:directory
          options:@{}
          operationQueue:NSOperationQueue.mainQueue
          reader:^(NSURL* url, NSError* error) {
            auto batch = token.lock();
            if (!batch)
              return;
            if (error || !url.isFileURL ||
                ![NSFileManager.defaultManager fileExistsAtPath:url.path]) {
              batch->platform->Finish(
                  batch, ToStdString(error.localizedDescription ?: @"Missing promised file"));
              return;
            }
            batch->paths.push_back(ToStdString(url.path));
            if (--batch->remaining == 0)
              batch->platform->Finish(batch, {});
          }];
      // Legacy senders can promise several files in one pasteboard item.
      delivery->remaining += MAX(1UL, receiver.fileNames.count);
    }
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 60 * NSEC_PER_SEC), dispatch_get_main_queue(),
                   ^{
                     if (auto batch = token.lock())
                       batch->platform->Finish(batch, "File promise timed out");
                   });
    impl->owner->Emit(DropTargetReceivingEvent(impl->window_id, delivery->position));
  }

  bool Dropped(Point position, NSPasteboard* pasteboard) override {
    std::vector<std::string> paths;
    for (NSURL* url in [pasteboard readObjectsForClasses:@[ NSURL.class ]
                                                 options:FileURLOptions()]) {
      if (url.fileURL && url.path.length)
        paths.push_back(ToStdString(url.path));
    }
    auto text = ToStdString([pasteboard stringForType:NSPasteboardTypeString]);
    NSArray* promises = [pasteboard readObjectsForClasses:@[ NSFilePromiseReceiver.class ]
                                                  options:@{}];
    NSString* imageType = [pasteboard availableTypeFromArray:ImageTypes()];
    if (!promises.count && (!paths.empty() || !imageType)) {
      if (paths.empty() && text.empty()) {
        impl->Exited(position);
        return false;
      }
      impl->Dropped(position, std::move(paths), std::move(text));
      return true;
    }

    // Detach this drop before draggingEnded: or a new drag changes impl state.
    impl->accepted = false;
    auto delivery = std::make_shared<Delivery>();
    delivery->platform = this;
    delivery->position = position;
    delivery->text = std::move(text);
    delivery->paths = std::move(paths);
    delivery->directory = std::make_shared<DropDirectory>();
    if (delivery->directory->path.empty()) {
      Finish(delivery, "Cannot create temporary drop directory");
      return false;
    }
    if (promises.count) {
      Receive(delivery, promises);
      return true;
    }
    NSData* data = [pasteboard dataForType:imageType];
    NSBitmapImageRep* bitmap = data ? [NSBitmapImageRep imageRepWithData:data] : nil;
    NSData* png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    auto path = delivery->directory->path + "/image.png";
    if (![png writeToFile:ToNSString(path) atomically:YES]) {
      Finish(delivery, "Cannot decode or save dropped image");
      return false;
    }
    delivery->paths.push_back(std::move(path));
    Finish(delivery, {});
    return true;
  }

  std::vector<std::shared_ptr<Delivery>> pending;
  std::vector<std::shared_ptr<DropDirectory>> completed;
  Impl* impl;
  NativeAPIDropTargetView* view = nil;
};

bool DropTarget::IsSupported() {
  return true;
}

DropTarget::Impl::Impl(DropTarget* owner, std::shared_ptr<Window> window)
    : owner(owner),
      window(std::move(window)),
      window_id(this->window ? this->window->GetId() : 0),
      platform(std::make_unique<Platform>(this)) {}

DropTarget::Impl::~Impl() = default;

bool DropTarget::Impl::Register() {
  NSWindow* ns_window = (__bridge NSWindow*)window->GetNativeObject();
  NSView* content = ns_window.contentView;
  if (!content) {
    return false;
  }
  NativeAPIDropTargetView* view = [[NativeAPIDropTargetView alloc] initWithFrame:content.bounds];
  view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  view.target = platform.get();
  NSMutableArray* types =
      [NSMutableArray arrayWithObjects:NSPasteboardTypeFileURL, NSPasteboardTypeString, nil];
  [types addObjectsFromArray:ImageTypes()];
  [types addObjectsFromArray:NSFilePromiseReceiver.readableDraggedTypes];
  [view registerForDraggedTypes:types];
  if (IsHostingView(content) && content.superview) {
    // Keep the overlay outside SwiftUI's managed subtree. Do not replace the
    // hosting controller, its first responder or its Auto Layout constraints.
    view.translatesAutoresizingMaskIntoConstraints = NO;
    [content.superview addSubview:view positioned:NSWindowAbove relativeTo:content];
    [NSLayoutConstraint activateConstraints:@[
      [view.topAnchor constraintEqualToAnchor:content.topAnchor],
      [view.bottomAnchor constraintEqualToAnchor:content.bottomAnchor],
      [view.leadingAnchor constraintEqualToAnchor:content.leadingAnchor],
      [view.trailingAnchor constraintEqualToAnchor:content.trailingAnchor],
    ]];
  } else {
    [content addSubview:view positioned:NSWindowAbove relativeTo:nil];
  }
  // Kept (the +1 from alloc under manual reference counting) until
  // Unregister(), even if the content view goes away first.
  platform->view = view;
  return true;
}

void DropTarget::Impl::Unregister() {
  NativeAPIDropTargetView* view = platform->view;
  platform->view = nil;
  platform->pending.clear();
  if (!view) {
    return;
  }
  view.target = nullptr;
  [view unregisterDraggedTypes];
  [view removeFromSuperview];
  ReleaseIfManual(view);
}

void DropTarget::Impl::ReleaseTemporaryFiles() {
  platform->completed.clear();
}

}  // namespace nativeapi
