#import <Cocoa/Cocoa.h>
#include "../src/drop_target.h"

using namespace nativeapi;
@interface TestNSHostingView : NSView
@end
@implementation TestNSHostingView
@end

// A controllable promise provider. Hold the reader past target destruction too.
@interface Promise : NSObject
@property(copy) void (^reader)(NSURL*, NSError*);
@property(strong) NSURL* folder;
@end
@implementation Promise
- (NSArray*)fileNames {
  return @[ @"sample" ];
}
- (void)receivePromisedFilesAtDestination:(NSURL*)folder
                                  options:(NSDictionary*)options
                           operationQueue:(NSOperationQueue*)queue
                                   reader:(void (^)(NSURL*, NSError*))reader {
  self.reader = reader;
  self.folder = folder;
}
@end

@interface TestDrag : NSObject
@property(strong) Promise* promise;
@property(strong) NSPasteboard* board;
@end
@implementation TestDrag
- (NSPoint)draggingLocation {
  return NSMakePoint(10, 10);
}
- (NSDragOperation)draggingSourceOperationMask {
  return NSDragOperationCopy;
}
- (id)draggingPasteboard {
  return self.promise ? (id)self : self.board;
}
- (BOOL)canReadObjectForClasses:(NSArray*)classes options:(NSDictionary*)options {
  return NO;
}
- (NSArray*)readObjectsForClasses:(NSArray*)classes options:(NSDictionary*)options {
  return classes.firstObject == NSFilePromiseReceiver.class ? @[ self.promise ] : @[];
}
- (NSString*)availableTypeFromArray:(NSArray*)types {
  return [types firstObjectCommonWithArray:NSFilePromiseReceiver.readableDraggedTypes];
}
- (NSString*)stringForType:(NSString*)type {
  return nil;
}
@end

#define CHECK(x)                                           \
  do {                                                     \
    if (!(x)) {                                            \
      fprintf(stderr, "Failed at %d: %s\n", __LINE__, #x); \
      return 1;                                            \
    }                                                      \
  } while (0)
int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 200, 100)
                                              styleMask:NSWindowStyleMaskTitled
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    w.releasedWhenClosed = NO;
    w.contentView = [[TestNSHostingView alloc] initWithFrame:w.contentView.bounds];
    auto window = std::make_shared<Window>((__bridge void*)w);
    TestDrag* drag = [TestDrag new];
    drag.board = [NSPasteboard pasteboardWithUniqueName];
    [drag.board setString:@"text" forType:NSPasteboardTypeString];
    id<NSDraggingInfo> info = (id)drag;
    NSString* imagePath;
    NSString* promisedPath;
    auto exists = [](NSString* path) {
      return [NSFileManager.defaultManager fileExistsAtPath:path];
    };
    {
      DropTarget target(window);
      bool allow = false;
      int enters = 0, receiving = 0, failures = 0, drops = 0;
      std::vector<std::string> paths;
      target.AddListener<DropTargetValidatingEvent>([&](const auto&) { target.SetEnabled(allow); });
      target.AddListener<DropTargetEnteredEvent>([&](const auto&) { ++enters; });
      target.AddListener<DropTargetReceivingEvent>([&](const auto&) { ++receiving; });
      target.AddListener<DropTargetFailedEvent>([&](const auto&) { ++failures; });
      target.AddListener<DropTargetDroppedEvent>([&](const auto& e) {
        ++drops;
        paths = e.GetFilePaths();
      });
      NSView* overlay = nil;
      for (NSView* sibling in w.contentView.superview.subviews) {
        if ([sibling.registeredDraggedTypes containsObject:NSPasteboardTypePNG] &&
            sibling != w.contentView)
          overlay = sibling;
      }
      CHECK(overlay != nil);
      CHECK(overlay != w.contentView && [overlay hitTest:NSMakePoint(10, 10)] == nil);
      id<NSDraggingDestination> dest = (id)overlay;
      CHECK([dest draggingEntered:info] == NSDragOperationNone && enters == 0);
      allow = true;
      auto drop = [&] {
        return [dest draggingEntered:info] == NSDragOperationCopy &&
               [dest prepareForDragOperation:info] && [dest performDragOperation:info];
      };
      [drag.board clearContents];
      [drag.board writeObjects:@[ [NSURL fileURLWithPath:@"/tmp"] ]];
      CHECK(drop() && paths.size() == 1 && paths.front() == "/tmp");
      [drag.board clearContents];
      NSBitmapImageRep* rep =
          [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                  pixelsWide:2
                                                  pixelsHigh:2
                                               bitsPerSample:8
                                             samplesPerPixel:4
                                                    hasAlpha:YES
                                                    isPlanar:NO
                                              colorSpaceName:NSDeviceRGBColorSpace
                                                 bytesPerRow:0
                                                bitsPerPixel:0];
      [drag.board setData:rep.TIFFRepresentation forType:NSPasteboardTypeTIFF];
      CHECK(drop() && paths.size() == 1);
      imagePath = [NSString stringWithUTF8String:paths.front().c_str()];
      CHECK([[NSImage alloc] initWithContentsOfFile:imagePath] != nil);
      drag.promise = [Promise new];
      CHECK(drop() && receiving == 1 && drops == 2);
      [dest draggingEnded:info];
      NSURL* file = [drag.promise.folder URLByAppendingPathComponent:@"sample"];
      CHECK([NSData.data writeToURL:file atomically:YES]);
      drag.promise.reader(file, nil);
      promisedPath = file.path;
      CHECK(drops == 3 && exists(promisedPath));
      CHECK(drop() && receiving == 2);
      drag.promise.reader(nil, [NSError errorWithDomain:@"drop" code:1 userInfo:nil]);
      CHECK(failures == 1 && !exists(drag.promise.folder.path));
      CHECK(drop() && receiving == 3);
      // Explicit release removes completed temporary drop directories without touching in-flight promises.
      CHECK(exists(imagePath) && exists(promisedPath) && exists(drag.promise.folder.path));
      target.ReleaseTemporaryFiles();
      CHECK(!exists(imagePath) && !exists(promisedPath) && exists(drag.promise.folder.path));
    }
    CHECK(!exists(imagePath) && !exists(promisedPath) && !exists(drag.promise.folder.path));
    drag.promise.reader(nil, nil);
    [drag.board releaseGlobally];
    [w close];
  }
}
