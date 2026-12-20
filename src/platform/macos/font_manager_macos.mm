#include "../../font_manager_impl.h"

#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>

namespace nativeapi {

namespace {

std::string NSStringToStdString(NSString* str) {
  if (!str) {
    return {};
  }
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

}  // namespace

struct FontManager::Impl::Platform {
  bool registered = false;
  FontManager::Impl* observer_ptr = nullptr;

  static void OnRegisteredFontsChanged(CFNotificationCenterRef,
                                       void* observer,
                                       CFNotificationName,
                                       const void*,
                                       CFDictionaryRef) {
    if (auto* impl = static_cast<FontManager::Impl*>(observer)) {
      impl->NotifyPlatformChanged();
    }
  }

  void Unregister() {
    if (registered && observer_ptr) {
      CFNotificationCenterRemoveObserver(CFNotificationCenterGetLocalCenter(), observer_ptr,
                                         kCTFontManagerRegisteredFontsChangedNotification, nullptr);
      registered = false;
      observer_ptr = nullptr;
    }
  }

  ~Platform() { Unregister(); }
};

FontManager::Impl::Impl(FontManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

FontManager::Impl::~Impl() {
  StopNativeListening();
}

bool FontManager::Impl::IsNativeSupported() {
  return true;
}

bool FontManager::Impl::EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>& out_families) {
  @autoreleasepool {
    CFArrayRef cf_families = CTFontManagerCopyAvailableFontFamilyNames();
    if (!cf_families) {
      return false;
    }

    NSFontManager* font_manager = [NSFontManager sharedFontManager];
    const CFIndex count = CFArrayGetCount(cf_families);
    out_families.reserve(static_cast<size_t>(count));

    for (CFIndex i = 0; i < count; ++i) {
      CFStringRef cf_name = static_cast<CFStringRef>(CFArrayGetValueAtIndex(cf_families, i));
      if (!cf_name) {
        continue;
      }
      NSString* ns_name = (__bridge NSString*)cf_name;
      const std::string canonical = NSStringToStdString(ns_name);
      if (canonical.empty()) {
        continue;
      }

      NSString* ns_display =
          font_manager ? [font_manager localizedNameForFamily:ns_name face:nil] : nil;
      std::string display = NSStringToStdString(ns_display);
      if (display.empty()) {
        display = canonical;
      }

      bool is_monospace = false;
      if (font_manager) {
        NSArray<NSArray*>* members = [font_manager availableMembersOfFontFamily:ns_name];
        for (NSArray* member in members) {
          if (member.count >= 4 && [member[3] isKindOfClass:[NSNumber class]]) {
            const NSFontTraitMask traits = [member[3] unsignedIntegerValue];
            if ((traits & NSFixedPitchFontMask) != 0) {
              is_monospace = true;
              break;
            }
          }
        }
      }

      FontFamilyInfo info;
      info.name = canonical;
      info.display_name = display;
      info.is_monospace = is_monospace;
      info.is_available = true;
      out_families.push_back(std::move(info));
    }

    CFRelease(cf_families);
    return true;
  }
}

void FontManager::Impl::StartNativeListening() {
  if (!platform || platform->registered) {
    return;
  }
  platform->observer_ptr = this;
  platform->registered = true;
  CFNotificationCenterAddObserver(CFNotificationCenterGetLocalCenter(), this,
                                  &Platform::OnRegisteredFontsChanged,
                                  kCTFontManagerRegisteredFontsChangedNotification, nullptr,
                                  CFNotificationSuspensionBehaviorDeliverImmediately);
}

void FontManager::Impl::StopNativeListening() {
  if (platform) {
    platform->Unregister();
  }
}

}  // namespace nativeapi
