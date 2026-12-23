#include <string>
#include <vector>

#include "../../display.h"
#include "../../display_manager.h"
#include "coordinate_utils_macos.h"

// Import Cocoa and Core Graphics headers
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>

namespace nativeapi {

namespace {
id g_display_observer = nil;
}  // namespace

DisplayManager::DisplayManager() {}

DisplayManager::~DisplayManager() {
  ShutdownEmitter();
  StopEventListening();
}

bool DisplayManager::EnumerateNativeDisplays(std::vector<NativeDisplayInfo>& natives) {
  natives.clear();
  NSArray<NSScreen*>* screens = [NSScreen screens];
  bool isPrimary = true;  // Only the first NSScreen is the primary display
  for (NSScreen* screen in screens) {
    CGDirectDisplayID displayID =
        [[[screen deviceDescription] objectForKey:@"NSScreenNumber"] unsignedIntValue];
    natives.push_back({std::to_string(displayID), (__bridge void*)screen, isPrimary});
    isPrimary = false;
  }
  return true;
}

Point DisplayManager::GetCursorPosition() {
  NSPoint mouseLocation = [NSEvent mouseLocation];

  // Convert from bottom-left (macOS default) to top-left coordinate system
  CGPoint topLeftPoint = NSPointExt::topLeft(mouseLocation);

  Point point;
  point.x = topLeftPoint.x;
  point.y = topLeftPoint.y;
  return point;
}

void DisplayManager::StartEventListening() {
  if (g_display_observer != nil) {
    return;
  }
  // Prime the instance cache so the first change notification diffs against
  // the displays present when listening starts.
  GetAll();
  id observer = [[NSNotificationCenter defaultCenter]
      addObserverForName:NSApplicationDidChangeScreenParametersNotification
                  object:nil
                   queue:[NSOperationQueue mainQueue]
              usingBlock:^(NSNotification* /*notification*/) {
                HandleDisplaysChanged();
              }];
#if !__has_feature(objc_arc)
  [observer retain];
#endif
  g_display_observer = observer;
}

void DisplayManager::StopEventListening() {
  if (g_display_observer != nil) {
    [[NSNotificationCenter defaultCenter] removeObserver:g_display_observer];
#if !__has_feature(objc_arc)
    [g_display_observer release];
#endif
    g_display_observer = nil;
  }
}

}  // namespace nativeapi
