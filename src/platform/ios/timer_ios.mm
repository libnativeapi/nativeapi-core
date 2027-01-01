#import <UIKit/UIKit.h>

namespace {
double ReadMainScreenRefreshRate() {
  @autoreleasepool {
    if ([[UIScreen screens] count] == 0)
      return 0.0;
    return static_cast<double>([[UIScreen mainScreen] maximumFramesPerSecond]);
  }
}
}  // namespace

#define NATIVEAPI_APPLE_DISPLAY_REFRESH_RATE ReadMainScreenRefreshRate
#include "../timer_apple.inc"
