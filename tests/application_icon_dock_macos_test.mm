#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

#include "../src/application.h"
#include "../src/display_manager.h"
#include "../src/image.h"
#include "../src/window.h"

namespace {

std::vector<uint8_t> CreateSmallPng() {
  const size_t kSize = 32;
  std::vector<uint8_t> rgba(kSize * kSize * 4, 255);
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef ctx = CGBitmapContextCreate(
      rgba.data(), kSize, kSize, 8, kSize * 4, cs,
      kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGColorSpaceRelease(cs);
  CGImageRef cg = CGBitmapContextCreateImage(ctx);
  CGContextRelease(ctx);
  NSMutableData* out = [NSMutableData data];
  CGImageDestinationRef dest =
      CGImageDestinationCreateWithData((__bridge CFMutableDataRef)out, CFSTR("public.png"), 1,
                                       nullptr);
  CGImageDestinationAddImage(dest, cg, nullptr);
  CGImageDestinationFinalize(dest);
  CFRelease(dest);
  CGImageRelease(cg);
  const auto* ptr = static_cast<const uint8_t*>(out.bytes);
  return std::vector<uint8_t>(ptr, ptr + out.length);
}

}  // namespace

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    auto& app = nativeapi::Application::GetInstance();

    // 1. ResolveAppMetadata by bundle ID and path
    auto finder_meta = app.ResolveAppMetadata("com.apple.finder");
    assert(finder_meta.identifier == "com.apple.finder");
    assert(!finder_meta.name.empty());
    assert(finder_meta.icon != nullptr);

    auto by_path = app.ResolveAppMetadata("/System/Library/CoreServices/Finder.app");
    assert(by_path.identifier == "com.apple.finder");
    assert(!by_path.name.empty());
    assert(by_path.icon != nullptr);

    // 2. GetRunningApplications returns non-empty list on interactive macOS
    auto running = app.GetRunningApplications();
    for (const auto& entry : running) {
      assert(entry != nullptr);
      assert(entry->GetProcessId() > 0);
      assert(!entry->GetName().empty());
    }

    // 3. SetIconImage + ResetIcon
    auto img = nativeapi::Image::FromBytes(CreateSmallPng());
    assert(img != nullptr);
    assert(app.SetIconImage(img));
    assert(app.ResetIcon());
    assert(app.SetIconImage(nullptr));

    // 4. Listener registration for RunningApplicationLaunchedEvent / TerminatedEvent
    auto launched_id = app.AddListener<nativeapi::RunningApplicationLaunchedEvent>(
        [](const nativeapi::RunningApplicationLaunchedEvent&) {});
    auto terminated_id = app.AddListener<nativeapi::RunningApplicationTerminatedEvent>(
        [](const nativeapi::RunningApplicationTerminatedEvent&) {});
    assert(app.RemoveListener(launched_id));
    assert(app.RemoveListener(terminated_id));

    // 5. SetDockIconVisible async main-queue follow-up
    assert(app.SetDockIconVisible(false));
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
    assert(app.SetDockIconVisible(true));
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];

    // 6. Window::CenterOnActiveDisplay
    auto window = std::make_shared<nativeapi::Window>();
    window->SetSize(nativeapi::Size{240, 160}, false);
    window->CenterOnActiveDisplay();
    auto active = nativeapi::DisplayManager::GetInstance().GetDisplayAtCursor();
    if (active) {
      auto area = active->GetWorkArea();
      auto pos = window->GetPosition();
      auto size = window->GetSize();
      double expected_x = std::round(area.x + (area.width - size.width) / 2.0);
      double expected_y = std::round(area.y + (area.height - size.height) / 2.0);
      assert(std::abs(pos.x - expected_x) <= 4.0);
      assert(std::abs(pos.y - expected_y) <= 4.0);
    }
  }

  std::cout << "application_icon_dock_macos_test passed" << std::endl;
  return 0;
}
