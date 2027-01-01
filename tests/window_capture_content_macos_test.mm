#import <Cocoa/Cocoa.h>

#include <cmath>
#include <cstdio>
#include <memory>

#include "../src/capi/image_c.h"
#include "../src/capi/window_c.h"
#include "../src/foundation/color.h"
#include "../src/image.h"
#include "../src/view.h"
#include "../src/window.h"

using namespace nativeapi;

#define CHECK(test)                                            \
  do {                                                         \
    if (!(test)) {                                             \
      fprintf(stderr, "Failure at %d: %s\n", __LINE__, #test); \
      return 1;                                                \
    }                                                          \
  } while (0)

@interface SolidColorTestView : NSView
@property(nonatomic, strong) NSColor* fillColor;
@end

@implementation SolidColorTestView
- (void)drawRect:(NSRect)dirtyRect {
  [self.fillColor setFill];
  NSRectFill(dirtyRect);
}
@end

static bool ContainsDominantChannel(const ImageRGBABuffer& rgba, int channel_index) {
  if (rgba.width <= 0 || rgba.height <= 0 ||
      rgba.pixels.size() < static_cast<size_t>(rgba.width) * static_cast<size_t>(rgba.height) * 4) {
    return false;
  }
  const int cx = rgba.width / 2;
  const int cy = rgba.height / 2;
  const size_t idx = (static_cast<size_t>(cy) * static_cast<size_t>(rgba.width) +
                      static_cast<size_t>(cx)) *
                     4;
  const uint8_t rgb[3] = {rgba.pixels[idx + 0], rgba.pixels[idx + 1], rgba.pixels[idx + 2]};
  const uint8_t a = rgba.pixels[idx + 3];
  const int other1 = (channel_index + 1) % 3;
  const int other2 = (channel_index + 2) % 3;
  return a > 200 && rgb[channel_index] > 180 && rgb[channel_index] > rgb[other1] + 80 &&
         rgb[channel_index] > rgb[other2] + 80;
}

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];

    // 1. Offscreen NSWindow with custom drawRect: view (never ordered front).
    {
      NSRect rect = NSMakeRect(0, 0, 200, 120);
      NSWindow* ns_window =
          [[NSWindow alloc] initWithContentRect:rect
                                      styleMask:NSWindowStyleMaskBorderless
                                        backing:NSBackingStoreBuffered
                                          defer:NO];
      ns_window.releasedWhenClosed = NO;
      SolidColorTestView* view = [[SolidColorTestView alloc] initWithFrame:NSMakeRect(0, 0, 200, 120)];
      view.fillColor = [NSColor colorWithSRGBRed:0.08 green:0.35 blue:0.92 alpha:1.0];
      ns_window.contentView = view;

      auto wrapped = std::make_shared<Window>((__bridge void*)ns_window);
      auto image = wrapped->CaptureContentImage();
      CHECK(image != nullptr);
      const nativeapi::Size size = image->GetSize();
      CHECK(size.width >= 200.0 && size.height >= 120.0);
      const ImageRGBABuffer rgba = image->DecodeOrientedRGBA();
      CHECK(rgba.width >= 200 && rgba.height >= 120);
      CHECK(ContainsDominantChannel(rgba, 2));  // Blue dominant

      [ns_window close];
    }

    // 2. NativeAPI Window with a layer-backed NativeAPI View child.
    {
      auto window = std::make_shared<Window>();
      window->SetContentSize({180, 120});
      auto root = window->GetContentView();
      CHECK(root != nullptr);
      auto box = std::make_shared<View>();
      box->SetFrame({0, 0, 180, 120});
      box->SetBackgroundColor(Color::FromRGBA(225, 40, 30, 255));
      root->AddSubview(box);

      auto image = window->CaptureContentImage();
      CHECK(image != nullptr);
      const nativeapi::Size size = image->GetSize();
      CHECK(size.width >= 180.0 && size.height >= 120.0);
      const ImageRGBABuffer rgba = image->DecodeOrientedRGBA();
      CHECK(rgba.width >= 180 && rgba.height >= 120);
      CHECK(ContainsDominantChannel(rgba, 0));  // Red dominant

      // 3. Closed window returns nullptr.
      NSWindow* native_win = (__bridge NSWindow*)window->GetNativeObject();
      CHECK(native_win != nullptr);
      [native_win close];
      CHECK(window->CaptureContentImage() == nullptr);
    }

    // 4. Zero-sized content view returns nullptr.
    {
      NSWindow* zero_window =
          [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 0, 0)
                                      styleMask:NSWindowStyleMaskBorderless
                                        backing:NSBackingStoreBuffered
                                          defer:NO];
      zero_window.releasedWhenClosed = NO;
      auto wrapped = std::make_shared<Window>((__bridge void*)zero_window);
      CHECK(wrapped->CaptureContentImage() == nullptr);
      [zero_window close];
    }

    // 5. C ABI invalid handle returns 0 cleanly.
    CHECK(native_window_capture_content_image(0) == 0);
    return 0;
  }
}
