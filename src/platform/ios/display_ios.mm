#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <string>

#include "../../display.h"

namespace nativeapi {

// Private implementation class
class Display::Impl {
 public:
  explicit Impl(UIScreen* screen) : ui_screen_(screen) {
#if !__has_feature(objc_arc)
    [ui_screen_ retain];
#endif
  }

  ~Impl() {
#if !__has_feature(objc_arc)
    [ui_screen_ release];
#endif
  }

  const DisplayId id_ = IdAllocator::Allocate<Display>();
  UIScreen* ui_screen_;
};

Display::Display(void* display) : pimpl_(std::make_unique<Impl>((__bridge UIScreen*)display)) {}

Display::~Display() {}

DisplayId Display::GetId() const {
  return pimpl_->id_;
}

std::string Display::GetName() const {
  if (!pimpl_->ui_screen_) {
    return "Unknown";
  }

  CGFloat scale = pimpl_->ui_screen_.scale;
  CGRect bounds = pimpl_->ui_screen_.bounds;

  return std::string("Screen ") + std::to_string(static_cast<int>(bounds.size.width)) + "x" +
         std::to_string(static_cast<int>(bounds.size.height)) + "@" +
         std::to_string(static_cast<int>(scale)) + "x";
}

Point Display::GetPosition() const {
  if (!pimpl_->ui_screen_) {
    return Point{0, 0};
  }

  CGRect bounds = pimpl_->ui_screen_.bounds;
  return Point{static_cast<double>(bounds.origin.x), static_cast<double>(bounds.origin.y)};
}

Size Display::GetSize() const {
  if (!pimpl_->ui_screen_) {
    return Size{0, 0};
  }

  CGRect bounds = pimpl_->ui_screen_.bounds;
  return Size{static_cast<double>(bounds.size.width), static_cast<double>(bounds.size.height)};
}

Rectangle Display::GetWorkArea() const {
  if (!pimpl_->ui_screen_) {
    return Rectangle{0, 0, 0, 0};
  }

  CGRect bounds = pimpl_->ui_screen_.bounds;
  if ([NSThread isMainThread]) {
    if (@available(iOS 13.0, *)) {
      @autoreleasepool {
        UIApplication* app = [UIApplication sharedApplication];
        for (UIScene* scene in app.connectedScenes) {
          if (![scene isKindOfClass:[UIWindowScene class]]) {
            continue;
          }
          UIWindowScene* ws = (UIWindowScene*)scene;
          if (ws.screen != pimpl_->ui_screen_) {
            continue;
          }
          for (UIWindow* window in ws.windows) {
            if (window.isKeyWindow || !window.hidden) {
              UIEdgeInsets insets = window.safeAreaInsets;
              double w = static_cast<double>(bounds.size.width - insets.left - insets.right);
              double h = static_cast<double>(bounds.size.height - insets.top - insets.bottom);
              if (w > 0.0 && h > 0.0) {
                return Rectangle{static_cast<double>(bounds.origin.x + insets.left),
                                 static_cast<double>(bounds.origin.y + insets.top), w, h};
              }
            }
          }
        }
      }
    }
  }
  return Rectangle{static_cast<double>(bounds.origin.x), static_cast<double>(bounds.origin.y),
                   static_cast<double>(bounds.size.width), static_cast<double>(bounds.size.height)};
}

double Display::GetScaleFactor() const {
  return pimpl_->ui_screen_ ? static_cast<double>(pimpl_->ui_screen_.scale) : 1.0;
}

bool Display::IsPrimary() const {
  return pimpl_->ui_screen_ == [UIScreen mainScreen];
}

DisplayOrientation Display::GetOrientation() const {
  if (!pimpl_->ui_screen_) {
    return DisplayOrientation::kPortrait;
  }

  if ([NSThread isMainThread]) {
    if (@available(iOS 13.0, *)) {
      @autoreleasepool {
        UIApplication* app = [UIApplication sharedApplication];
        for (UIScene* scene in app.connectedScenes) {
          if (![scene isKindOfClass:[UIWindowScene class]]) {
            continue;
          }
          UIWindowScene* ws = (UIWindowScene*)scene;
          if (ws.screen != pimpl_->ui_screen_) {
            continue;
          }
          switch (ws.interfaceOrientation) {
            case UIInterfaceOrientationPortrait:
              return DisplayOrientation::kPortrait;
            case UIInterfaceOrientationPortraitUpsideDown:
              return DisplayOrientation::kPortraitFlipped;
            case UIInterfaceOrientationLandscapeLeft:
              return DisplayOrientation::kLandscape;
            case UIInterfaceOrientationLandscapeRight:
              return DisplayOrientation::kLandscapeFlipped;
            case UIInterfaceOrientationUnknown:
            default:
              break;
          }
        }
      }
    }
  }

  CGRect bounds = pimpl_->ui_screen_.bounds;
  if (bounds.size.width > bounds.size.height) {
    return DisplayOrientation::kLandscape;
  }
  return DisplayOrientation::kPortrait;
}

int Display::GetRefreshRate() const {
  if (!pimpl_->ui_screen_) {
    return 60;
  }

  if (@available(iOS 10.3, *)) {
    const NSInteger fps = pimpl_->ui_screen_.maximumFramesPerSecond;
    if (fps > 0) {
      return static_cast<int>(fps);
    }
  }
  return 60;
}

int Display::GetBitDepth() const {
  return 32;
}

void* Display::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->ui_screen_;
}

}  // namespace nativeapi
