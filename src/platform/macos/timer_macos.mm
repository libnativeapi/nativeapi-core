#import <Cocoa/Cocoa.h>

namespace {
double ReadMainDisplayRefreshRate() {
  @autoreleasepool {
    CGDisplayModeRef mode = CGDisplayCopyDisplayMode(CGMainDisplayID());
    if (!mode)
      return 0.0;
    const double rate = CGDisplayModeGetRefreshRate(mode);
    CFRelease(mode);
    return rate;
  }
}
}  // namespace

#define NATIVEAPI_APPLE_DISPLAY_REFRESH_RATE ReadMainDisplayRefreshRate
#include "../timer_apple.inc"
