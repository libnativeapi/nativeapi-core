#pragma once

#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>
#include "../../image.h"
#include "image_macos.h"

namespace nativeapi::detail {

// Renders |ns_view| directly into an independent sRGB Image without prompting
// for Screen Recording permission or capturing overlapping external windows.
//
// Prefers AppKit's bitmapImageRepForCachingDisplayInRect: /
// cacheDisplayInRect:toBitmapImageRep: (which handles AppKit views, layer-backed
// views, and SwiftUI NSHostingView subtrees at the window's backing scale
// factor, including offscreen windows), and falls back to CoreAnimation's
// CALayer renderInContext: when a caching bitmap representation cannot be
// created.
inline std::shared_ptr<Image> CaptureMacNSViewSnapshot(NSView* ns_view) {
  if (!ns_view) {
    return nullptr;
  }
  @autoreleasepool {
    NSWindow* ns_window = ns_view.window;
    if (ns_window) {
      [ns_window layoutIfNeeded];
    }
    [ns_view layoutSubtreeIfNeeded];

    const NSRect bounds = ns_view.bounds;
    if (!(bounds.size.width > 0.0) || !(bounds.size.height > 0.0)) {
      return nullptr;
    }

    if (NSBitmapImageRep* rep = [ns_view bitmapImageRepForCachingDisplayInRect:bounds]) {
      [ns_view cacheDisplayInRect:bounds toBitmapImageRep:rep];
      if (CGImageRef cg = [rep CGImage]) {
        if (auto image = CreateImageFromCGImage(cg, "PNG")) {
          return image;
        }
      }
    }

    if (ns_view.layer != nil) {
      CGFloat scale = ns_window ? ns_window.backingScaleFactor : 1.0;
      if (!(scale > 0.0) && ns_window && ns_window.screen) {
        scale = ns_window.screen.backingScaleFactor;
      }
      if (!(scale > 0.0)) {
        scale = 1.0;
      }
      const int px_w = std::max(1, static_cast<int>(std::ceil(bounds.size.width * scale)));
      const int px_h = std::max(1, static_cast<int>(std::ceil(bounds.size.height * scale)));
      std::vector<uint8_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4, 0);
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      if (!space) {
        return nullptr;
      }
      CGContextRef ctx = CGBitmapContextCreate(
          pixels.data(), static_cast<size_t>(px_w), static_cast<size_t>(px_h), 8,
          static_cast<size_t>(px_w) * 4, space,
          kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
      CGColorSpaceRelease(space);
      if (!ctx) {
        return nullptr;
      }
      CGContextScaleCTM(ctx, scale, scale);
      [ns_view displayIfNeeded];
      [CATransaction flush];
      [ns_view.layer renderInContext:ctx];
      CGImageRef cg_image = CGBitmapContextCreateImage(ctx);
      CGContextRelease(ctx);
      if (!cg_image) {
        return nullptr;
      }
      auto image = CreateImageFromCGImage(cg_image, "PNG");
      CGImageRelease(cg_image);
      return image;
    }

    return nullptr;
  }
}

}  // namespace nativeapi::detail
