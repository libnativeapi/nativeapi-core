#include "../../font_manager_impl.h"

#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#include "font_resolution_macos.h"
#include "string_utils_macos.h"

namespace nativeapi {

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

bool FontManager::Impl::IsNativeFontMatchingSupported() {
  return true;
}

FontMatchResult FontManager::Impl::ResolveNativeFont(const FontMatchOptions& options) {
  @autoreleasepool {
    FontMatchResult result;
    result.backend = "CoreText";
    result.requested_family = options.font_family;
    result.requested_weight = options.font_weight;
    result.requested_italic = options.italic;
    result.fallback_granularity = FontFallbackGranularity::GlyphRun;

    macos_font::ResolvedMacFont resolved = macos_font::ResolveMacFont(
        options.font_family, options.font_size, options.font_weight, options.italic);
    if (!resolved.font) {
      result.status = FontMatchStatus::Unavailable;
      result.is_available = false;
      return result;
    }

    CTFontRef ct_font = (__bridge CTFontRef)resolved.font;
    bool is_variable = false;
    const int resolved_weight = macos_font::ReadResolvedWeight(ct_font, &is_variable);
    const bool native_italic = (CTFontGetSymbolicTraits(ct_font) & kCTFontTraitItalic) != 0;

    result.status = FontMatchStatus::Resolved;
    result.is_available = true;
    result.resolved_family = macos_font::CopyFamilyName(ct_font);
    result.resolved_face = macos_font::CopyStyleName(ct_font);
    result.postscript_name = macos_font::CopyPostScriptName(ct_font);
    result.font_size = std::max(0.0, static_cast<double>(CTFontGetSize(ct_font)));
    result.resolved_weight = resolved_weight;
    result.resolved_italic = native_italic || resolved.is_synthetic_italic;
    result.is_variable_font = is_variable;
    result.is_synthetic_bold = false;
    result.is_synthetic_italic = resolved.is_synthetic_italic;
    result.is_family_fallback = resolved.is_family_fallback;
    result.is_weight_approximated =
        (resolved_weight <= 0 || std::abs(resolved_weight - options.font_weight) > 25);

    if (!options.sample_text.empty()) {
      macos_font::InspectMacGlyphFallback(ct_font, options.sample_text,
                                          result.glyph_fallback_families);
      result.is_glyph_fallback = !result.glyph_fallback_families.empty();
    }

    result.is_fallback = result.is_family_fallback || result.is_weight_approximated ||
                         result.is_glyph_fallback || result.is_synthetic_bold ||
                         result.is_synthetic_italic;
    return result;
  }
}

bool FontManager::Impl::QueryNativeFamilyCapabilities(const std::string& family_name,
                                                      FontFamilyCapabilities& out_caps,
                                                      std::vector<FontFaceInfo>& out_faces) {
  @autoreleasepool {
    return macos_font::QueryMacFamilyCapabilities(family_name, out_caps, out_faces);
  }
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
      const std::string canonical = ToStdString(ns_name);
      if (canonical.empty()) {
        continue;
      }

      NSString* ns_display =
          font_manager ? [font_manager localizedNameForFamily:ns_name face:nil] : nil;
      std::string display = ToStdString(ns_display);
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
