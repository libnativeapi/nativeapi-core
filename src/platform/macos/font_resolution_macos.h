#pragma once

#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../font_manager.h"

namespace nativeapi {
namespace macos_font {

inline std::string ToLowerAscii(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

inline std::string FromNSString(NSString* value) {
  if (!value) return {};
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

inline std::string FromCFString(CFStringRef value) {
  if (!value) return {};
  return FromNSString((__bridge NSString*)value);
}

inline NSString* ToNSString(const std::string& value) {
  return [NSString stringWithUTF8String:value.c_str()];
}

inline bool IsSystemUiAlias(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "-apple-system" ||
         family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
         family == ".AppleSystemUIFont" || family == "SF Pro" || family == "SF Pro Text" ||
         family == "SF Pro Display";
}

inline bool IsMonospaceAlias(const std::string& family) {
  return family == "monospace" || family == "ui-monospace" || family == "SF Mono";
}

inline bool IsSerifAlias(const std::string& family) {
  return family == "serif" || family == "ui-serif" || family == "New York";
}

inline bool IsGenericFamily(const std::string& family) {
  return IsSystemUiAlias(family) || IsMonospaceAlias(family) || IsSerifAlias(family);
}

inline NSFontWeight ToNSFontWeight(int weight) {
  if (weight <= 150) return NSFontWeightUltraLight;
  if (weight <= 250) return NSFontWeightThin;
  if (weight <= 350) return NSFontWeightLight;
  if (weight <= 450) return NSFontWeightRegular;
  if (weight <= 550) return NSFontWeightMedium;
  if (weight <= 650) return NSFontWeightSemibold;
  if (weight <= 750) return NSFontWeightBold;
  if (weight <= 850) return NSFontWeightHeavy;
  return NSFontWeightBlack;
}

inline int WeightFromNSFontTrait(double trait) {
  const double stops_trait[9] = {
      static_cast<double>(NSFontWeightUltraLight), static_cast<double>(NSFontWeightThin),
      static_cast<double>(NSFontWeightLight),      static_cast<double>(NSFontWeightRegular),
      static_cast<double>(NSFontWeightMedium),     static_cast<double>(NSFontWeightSemibold),
      static_cast<double>(NSFontWeightBold),       static_cast<double>(NSFontWeightHeavy),
      static_cast<double>(NSFontWeightBlack),
  };
  const int stops_weight[9] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
  if (trait <= stops_trait[0]) return 100;
  if (trait >= stops_trait[8]) return 900;
  for (int i = 0; i < 8; ++i) {
    if (trait >= stops_trait[i] && trait <= stops_trait[i + 1]) {
      const double span = stops_trait[i + 1] - stops_trait[i];
      if (span <= 1e-6) return stops_weight[i];
      const double t = (trait - stops_trait[i]) / span;
      return std::clamp(
          static_cast<int>(std::lround(stops_weight[i] + t * (stops_weight[i + 1] - stops_weight[i]))),
          100, 900);
    }
  }
  return 400;
}

inline bool ReadVariationWeightAxis(CTFontRef ct_font,
                                    int* out_min,
                                    int* out_max,
                                    int* out_default) {
  if (!ct_font) return false;
  CFArrayRef axes = CTFontCopyVariationAxes(ct_font);
  if (!axes) return false;
  bool found = false;
  constexpr uint32_t kWghtTag = 0x77676874u;  // 'wght'
  const CFIndex count = CFArrayGetCount(axes);
  for (CFIndex i = 0; i < count; ++i) {
    CFDictionaryRef axis = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(axes, i));
    if (!axis) continue;
    CFNumberRef id_num =
        static_cast<CFNumberRef>(CFDictionaryGetValue(axis, kCTFontVariationAxisIdentifierKey));
    int64_t tag = 0;
    if (!id_num || !CFNumberGetValue(id_num, kCFNumberSInt64Type, &tag) ||
        static_cast<uint32_t>(tag) != kWghtTag) {
      continue;
    }
    double min_v = 400.0;
    double max_v = 400.0;
    double def_v = 400.0;
    if (CFNumberRef n = static_cast<CFNumberRef>(
            CFDictionaryGetValue(axis, kCTFontVariationAxisMinimumValueKey))) {
      CFNumberGetValue(n, kCFNumberDoubleType, &min_v);
    }
    if (CFNumberRef n = static_cast<CFNumberRef>(
            CFDictionaryGetValue(axis, kCTFontVariationAxisMaximumValueKey))) {
      CFNumberGetValue(n, kCFNumberDoubleType, &max_v);
    }
    if (CFNumberRef n = static_cast<CFNumberRef>(
            CFDictionaryGetValue(axis, kCTFontVariationAxisDefaultValueKey))) {
      CFNumberGetValue(n, kCFNumberDoubleType, &def_v);
    }
    if (max_v > min_v) {
      if (out_min) *out_min = std::clamp(static_cast<int>(std::lround(min_v)), 1, 1000);
      if (out_max) *out_max = std::clamp(static_cast<int>(std::lround(max_v)), 1, 1000);
      if (out_default) *out_default = std::clamp(static_cast<int>(std::lround(def_v)), 1, 1000);
      found = true;
      break;
    }
  }
  CFRelease(axes);
  return found;
}

inline int ReadOs2WeightClass(CTFontRef ct_font) {
  if (!ct_font) return 0;
  CFDataRef os2 = CTFontCopyTable(ct_font, kCTFontTableOS2, kCTFontTableOptionNoOptions);
  if (!os2) return 0;
  int weight = 0;
  if (CFDataGetLength(os2) >= 6) {
    const uint8_t* bytes = CFDataGetBytePtr(os2);
    const uint16_t us_weight = (static_cast<uint16_t>(bytes[4]) << 8) | bytes[5];
    if (us_weight >= 1 && us_weight <= 1000) {
      weight = static_cast<int>(us_weight);
    }
  }
  CFRelease(os2);
  return weight;
}

inline bool ReadFontWeightTrait(CTFontRef ct_font, double* out_trait) {
  if (!ct_font || !out_trait) return false;
  CFDictionaryRef traits = CTFontCopyTraits(ct_font);
  if (!traits) return false;
  bool ok = false;
  CFNumberRef num = static_cast<CFNumberRef>(CFDictionaryGetValue(traits, kCTFontWeightTrait));
  if (num) {
    double val = 0.0;
    if (CFNumberGetValue(num, kCFNumberDoubleType, &val)) {
      *out_trait = val;
      ok = true;
    }
  }
  CFRelease(traits);
  return ok;
}

inline int ReadResolvedWeight(CTFontRef ct_font,
                              bool* out_is_variable = nullptr,
                              int* out_min_w = nullptr,
                              int* out_max_w = nullptr) {
  if (!ct_font) return 0;
  int min_w = 0;
  int max_w = 0;
  int def_w = 0;
  const bool is_var = ReadVariationWeightAxis(ct_font, &min_w, &max_w, &def_w);
  if (out_is_variable) *out_is_variable = is_var;

  if (is_var) {
    if (out_min_w) *out_min_w = min_w;
    if (out_max_w) *out_max_w = max_w;
    constexpr uint32_t kWghtTag = 0x77676874u;
    CFDictionaryRef variation = CTFontCopyVariation(ct_font);
    if (variation) {
      int64_t tag = static_cast<int64_t>(kWghtTag);
      CFNumberRef key = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &tag);
      double active_w = 0.0;
      bool got_var = false;
      if (key) {
        if (CFNumberRef val = static_cast<CFNumberRef>(CFDictionaryGetValue(variation, key))) {
          if (CFNumberGetValue(val, kCFNumberDoubleType, &active_w)) {
            got_var = true;
          }
        }
        CFRelease(key);
      }
      CFRelease(variation);
      if (got_var && active_w > 0.0) {
        return std::clamp(static_cast<int>(std::lround(active_w)), 1, 1000);
      }
    }
    double trait = 0.0;
    if (ReadFontWeightTrait(ct_font, &trait)) {
      return std::clamp(WeightFromNSFontTrait(trait), min_w, max_w);
    }
    if (def_w > 0) return def_w;
  }

  const int os2_weight = ReadOs2WeightClass(ct_font);
  if (os2_weight > 0) {
    if (out_min_w && !is_var) *out_min_w = os2_weight;
    if (out_max_w && !is_var) *out_max_w = os2_weight;
    return os2_weight;
  }

  double trait = 0.0;
  if (ReadFontWeightTrait(ct_font, &trait)) {
    const int mapped = WeightFromNSFontTrait(trait);
    if (out_min_w && !is_var) *out_min_w = mapped;
    if (out_max_w && !is_var) *out_max_w = mapped;
    return mapped;
  }
  return 400;
}

inline std::string CopyFamilyName(CTFontRef ct_font) {
  if (!ct_font) return {};
  CFStringRef cf_family = CTFontCopyFamilyName(ct_font);
  std::string result = FromCFString(cf_family);
  if (cf_family) CFRelease(cf_family);
  return result;
}

inline std::string CopyStyleName(CTFontRef ct_font) {
  if (!ct_font) return {};
  CFStringRef cf_style =
      static_cast<CFStringRef>(CTFontCopyAttribute(ct_font, kCTFontStyleNameAttribute));
  std::string result = FromCFString(cf_style);
  if (cf_style) CFRelease(cf_style);
  if (result.empty()) {
    CFStringRef cf_display = CTFontCopyDisplayName(ct_font);
    result = FromCFString(cf_display);
    if (cf_display) CFRelease(cf_display);
  }
  return result;
}

inline std::string CopyPostScriptName(CTFontRef ct_font) {
  if (!ct_font) return {};
  CFStringRef cf_ps = CTFontCopyPostScriptName(ct_font);
  std::string result = FromCFString(cf_ps);
  if (cf_ps) CFRelease(cf_ps);
  return result;
}

inline NSString* FindCanonicalFamilyName(const std::string& requested) {
  if (requested.empty()) return nil;
  NSString* ns_requested = ToNSString(requested);
  if (!ns_requested || ns_requested.length == 0) return nil;

  NSDictionary* attrs = @{(__bridge NSString*)kCTFontFamilyNameAttribute : ns_requested};
  CTFontDescriptorRef query =
      CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attrs);
  if (query) {
    const void* keys[] = {kCTFontFamilyNameAttribute};
    CFSetRef mandatory = CFSetCreate(kCFAllocatorDefault, keys, 1, &kCFTypeSetCallBacks);
    CTFontDescriptorRef match = CTFontDescriptorCreateMatchingFontDescriptor(query, mandatory);
    if (mandatory) CFRelease(mandatory);
    CFRelease(query);
    if (match) {
      CFStringRef matched_fam =
          static_cast<CFStringRef>(CTFontDescriptorCopyAttribute(match, kCTFontFamilyNameAttribute));
      NSString* out = matched_fam ? [NSString stringWithString:(__bridge NSString*)matched_fam]
                                  : ns_requested;
      if (matched_fam) CFRelease(matched_fam);
      CFRelease(match);
      return out;
    }
  }

  // Case-insensitive lookup against installed CoreText families.
  CFArrayRef families = CTFontManagerCopyAvailableFontFamilyNames();
  if (!families) return nil;
  const std::string lowered = ToLowerAscii(requested);
  NSString* found = nil;
  const CFIndex count = CFArrayGetCount(families);
  for (CFIndex i = 0; i < count; ++i) {
    CFStringRef cf_name = static_cast<CFStringRef>(CFArrayGetValueAtIndex(families, i));
    if (!cf_name) continue;
    const std::string candidate = FromCFString(cf_name);
    if (ToLowerAscii(candidate) == lowered) {
      found = [NSString stringWithString:(__bridge NSString*)cf_name];
      break;
    }
  }
  CFRelease(families);
  return found;
}

inline bool MacFontFamilyExists(const std::string& requested) {
  return FindCanonicalFamilyName(requested) != nil;
}

struct ResolvedMacFont {
  NSFont* font = nil;  // Autoreleased / ARC-managed
  bool is_family_fallback = false;
  bool is_synthetic_italic = false;
};

inline ResolvedMacFont ResolveMacFont(const std::string& family,
                                      double font_size,
                                      int font_weight,
                                      bool italic) {
  ResolvedMacFont resolved{};
  const CGFloat size =
      (std::isfinite(font_size) && font_size > 0.0) ? static_cast<CGFloat>(font_size)
                                                    : [NSFont systemFontSize];
  const int weight = font_weight <= 0 ? 400 : std::clamp(font_weight, 100, 900);
  const NSFontWeight ns_weight = ToNSFontWeight(weight);

  NSFont* font = nil;
  if (IsSystemUiAlias(family)) {
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  } else if (IsMonospaceAlias(family)) {
    font = [NSFont monospacedSystemFontOfSize:size weight:ns_weight];
  } else if (IsSerifAlias(family)) {
    if (@available(macOS 10.15, *)) {
      NSFont* base = [NSFont systemFontOfSize:size weight:ns_weight];
      NSFontDescriptor* serif_desc =
          [base.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignSerif];
      if (serif_desc) {
        font = [NSFont fontWithDescriptor:serif_desc size:size];
      }
    }
    if (!font) {
      NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
        NSFontFamilyAttribute : @"Georgia",
        NSFontTraitsAttribute : @{NSFontWeightTrait : @(ns_weight)},
      }];
      font = [NSFont fontWithDescriptor:desc size:size];
    }
  } else {
    NSString* canonical = FindCanonicalFamilyName(family);
    if (!canonical) {
      resolved.is_family_fallback = true;
      font = [NSFont systemFontOfSize:size weight:ns_weight];
    } else {
      // Enumerate all faces of the canonical family and select the closest
      // matching face by slant, normal width, and OpenType weight (or variable
      // `wght` axis instance) so CoreText never jumps families or ignores
      // intermediate weights.
      NSDictionary* fam_attrs = @{(__bridge NSString*)kCTFontFamilyNameAttribute : canonical};
      CTFontDescriptorRef fam_query =
          CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)fam_attrs);
      if (fam_query) {
        const void* keys[] = {kCTFontFamilyNameAttribute};
        CFSetRef mandatory = CFSetCreate(kCFAllocatorDefault, keys, 1, &kCFTypeSetCallBacks);
        CFArrayRef matches = CTFontDescriptorCreateMatchingFontDescriptors(fam_query, mandatory);
        if (mandatory) CFRelease(mandatory);
        CFRelease(fam_query);
        if (matches) {
          const CFIndex count = CFArrayGetCount(matches);
          CTFontRef best_ct = nullptr;
          double best_score = 1e18;
          for (CFIndex i = 0; i < count; ++i) {
            CTFontDescriptorRef desc =
                static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(matches, i));
            if (!desc) continue;
            CTFontRef cand = CTFontCreateWithFontDescriptor(desc, size, nullptr);
            if (!cand) continue;

            const CTFontSymbolicTraits sym = CTFontGetSymbolicTraits(cand);
            const bool cand_italic = (sym & kCTFontTraitItalic) != 0;
            const bool cand_condensed = (sym & kCTFontTraitCondensed) != 0;
            const bool cand_expanded = (sym & kCTFontTraitExpanded) != 0;
            bool cand_var = false;
            int min_w = 0;
            int max_w = 0;
            const int cand_weight = ReadResolvedWeight(cand, &cand_var, &min_w, &max_w);

            int effective_weight = cand_weight;
            CTFontRef instantiated = nullptr;
            if (cand_var && max_w > min_w) {
              const int clamped_w = std::clamp(weight, min_w, max_w);
              effective_weight = clamped_w;
              constexpr uint32_t kWghtTag = 0x77676874u;
              NSDictionary* var_attrs = @{
                (__bridge NSString*)kCTFontVariationAttribute : @{
                  @(kWghtTag) : @(static_cast<double>(clamped_w)),
                },
              };
              CTFontDescriptorRef var_desc = CTFontDescriptorCreateCopyWithAttributes(
                  desc, (__bridge CFDictionaryRef)var_attrs);
              if (var_desc) {
                instantiated = CTFontCreateWithFontDescriptor(var_desc, size, nullptr);
                CFRelease(var_desc);
              }
            }

            // Priority: exact slant match > normal width > closest weight.
            double score = 0.0;
            if (cand_italic != italic) score += 100000.0;
            if (cand_condensed || cand_expanded) score += 5000.0;
            score += static_cast<double>(std::abs(effective_weight - weight)) * 10.0;
            // Subtle tie-breaker matching CSS Fonts directionality.
            if (weight < 400 && effective_weight > weight) score += 1.0;
            if (weight > 500 && effective_weight < weight) score += 1.0;

            CTFontRef chosen = instantiated ? instantiated : cand;
            if (score < best_score) {
              best_score = score;
              if (best_ct) CFRelease(best_ct);
              best_ct = static_cast<CTFontRef>(CFRetain(chosen));
            }
            if (instantiated) CFRelease(instantiated);
            CFRelease(cand);
          }
          CFRelease(matches);
          if (best_ct) {
#if __has_feature(objc_arc)
            font = (__bridge_transfer NSFont*)best_ct;
#else
            font = [(__bridge NSFont*)best_ct autorelease];
#endif
          }
        }
      }
      if (!font) {
        NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
          NSFontFamilyAttribute : canonical,
          NSFontTraitsAttribute : @{NSFontWeightTrait : @(ns_weight)},
        }];
        font = [NSFont fontWithDescriptor:desc size:size];
      }
    }
  }

  if (!font) {
    if (!IsGenericFamily(family)) {
      resolved.is_family_fallback = true;
    }
    font = [NSFont systemFontOfSize:size weight:ns_weight];
  }

  if (italic && font &&
      (CTFontGetSymbolicTraits((__bridge CTFontRef)font) & kCTFontTraitItalic) == 0) {
    const std::string base_family_lower = ToLowerAscii(CopyFamilyName((__bridge CTFontRef)font));
    auto same_family_italic = [&](NSFont* candidate) -> bool {
      if (!candidate) return false;
      CTFontRef ct = (__bridge CTFontRef)candidate;
      if ((CTFontGetSymbolicTraits(ct) & kCTFontTraitItalic) == 0) return false;
      return ToLowerAscii(CopyFamilyName(ct)) == base_family_lower;
    };

    NSFont* italic_font =
        [[NSFontManager sharedFontManager] convertFont:font toHaveTrait:NSItalicFontMask];
    if (same_family_italic(italic_font)) {
      font = italic_font;
    } else {
      NSFontDescriptor* italic_desc = [font.fontDescriptor
          fontDescriptorWithSymbolicTraits:(font.fontDescriptor.symbolicTraits |
                                            NSFontDescriptorTraitItalic)];
      NSFont* desc_font = italic_desc ? [NSFont fontWithDescriptor:italic_desc size:size] : nil;
      if (same_family_italic(desc_font)) {
        font = desc_font;
      } else {
        resolved.is_synthetic_italic = true;
      }
    }
  }

  resolved.font = font;
  return resolved;
}

inline void InspectMacGlyphFallback(CTFontRef primary_font,
                                    const std::string& sample_text,
                                    std::vector<std::string>& out_fallback_families) {
  out_fallback_families.clear();
  if (!primary_font || sample_text.empty()) return;
  NSString* ns_text = ToNSString(sample_text);
  if (!ns_text || ns_text.length == 0) return;

  NSDictionary* attrs = @{(__bridge NSString*)kCTFontAttributeName : (__bridge id)primary_font};
  NSAttributedString* attr_str = [[NSAttributedString alloc] initWithString:ns_text
                                                                 attributes:attrs];
  CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attr_str);
#if !__has_feature(objc_arc)
  [attr_str release];
#endif
  if (!line) return;

  const std::string primary_family_lower = ToLowerAscii(CopyFamilyName(primary_font));
  std::unordered_set<std::string> seen;

  CFArrayRef runs = CTLineGetGlyphRuns(line);
  if (runs) {
    const CFIndex run_count = CFArrayGetCount(runs);
    for (CFIndex i = 0; i < run_count; ++i) {
      CTRunRef run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runs, i));
      if (!run) continue;
      CFDictionaryRef run_attrs = CTRunGetAttributes(run);
      if (!run_attrs) continue;
      CTFontRef run_font =
          static_cast<CTFontRef>(CFDictionaryGetValue(run_attrs, kCTFontAttributeName));
      if (!run_font) continue;
      const std::string run_family = CopyFamilyName(run_font);
      if (run_family.empty()) continue;
      const std::string run_lower = ToLowerAscii(run_family);
      if (run_lower != primary_family_lower && seen.insert(run_lower).second) {
        out_fallback_families.push_back(run_family);
      }
    }
  }
  CFRelease(line);
}

inline bool QueryMacFamilyCapabilities(const std::string& family_name,
                                       FontFamilyCapabilities& out_caps,
                                       std::vector<FontFaceInfo>& out_faces) {
  out_caps = FontFamilyCapabilities{};
  out_caps.backend = "CoreText";
  out_caps.requested_family = family_name;
  out_caps.fallback_granularity = FontFallbackGranularity::GlyphRun;
  out_faces.clear();

  const bool is_generic = IsGenericFamily(family_name);
  NSString* canonical_ns = nil;
  if (!is_generic) {
    canonical_ns = FindCanonicalFamilyName(family_name);
    if (!canonical_ns) {
      return false;
    }
  }

  std::vector<FontFaceInfo> faces;
  std::unordered_set<std::string> dedup;
  bool any_variable = false;
  int min_weight = 1000;
  int max_weight = 0;
  bool supports_italic = false;
  std::string resolved_family;

  auto record_ct_font = [&](CTFontRef ct) {
    if (!ct) return;
    if (resolved_family.empty()) {
      resolved_family = CopyFamilyName(ct);
    }
    bool is_var = false;
    int face_min = 0;
    int face_max = 0;
    const int weight = ReadResolvedWeight(ct, &is_var, &face_min, &face_max);
    const bool is_italic = (CTFontGetSymbolicTraits(ct) & kCTFontTraitItalic) != 0;
    const std::string face_name = CopyStyleName(ct);
    const std::string ps_name = CopyPostScriptName(ct);
    const std::string fam = CopyFamilyName(ct);

    const std::string key =
        ps_name + "|" + std::to_string(weight) + "|" + (is_italic ? "1" : "0");
    if (!dedup.insert(key).second) return;

    FontFaceInfo info;
    info.is_available = true;
    info.family_name = fam;
    info.face_name = face_name.empty() ? ps_name : face_name;
    info.postscript_name = ps_name;
    info.weight = weight;
    info.italic = is_italic;
    info.is_variable = is_var;
    info.min_weight = is_var ? face_min : weight;
    info.max_weight = is_var ? face_max : weight;

    if (is_var) {
      any_variable = true;
      min_weight = std::min(min_weight, face_min);
      max_weight = std::max(max_weight, face_max);
    } else if (weight > 0) {
      min_weight = std::min(min_weight, weight);
      max_weight = std::max(max_weight, weight);
    }
    if (is_italic) {
      supports_italic = true;
    }
    faces.push_back(std::move(info));
  };

  if (canonical_ns) {
    resolved_family = FromNSString(canonical_ns);
    NSDictionary* attrs = @{(__bridge NSString*)kCTFontFamilyNameAttribute : canonical_ns};
    CTFontDescriptorRef query =
        CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attrs);
    if (query) {
      const void* keys[] = {kCTFontFamilyNameAttribute};
      CFSetRef mandatory = CFSetCreate(kCFAllocatorDefault, keys, 1, &kCFTypeSetCallBacks);
      CFArrayRef matches = CTFontDescriptorCreateMatchingFontDescriptors(query, mandatory);
      if (mandatory) CFRelease(mandatory);
      CFRelease(query);
      if (matches) {
        const CFIndex count = CFArrayGetCount(matches);
        for (CFIndex i = 0; i < count; ++i) {
          CTFontDescriptorRef desc =
              static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(matches, i));
          if (!desc) continue;
          CTFontRef ct = CTFontCreateWithFontDescriptor(desc, 13.0, nullptr);
          if (ct) {
            record_ct_font(ct);
            CFRelease(ct);
          }
        }
        CFRelease(matches);
      }
    }
  }

  // Generic/system aliases (e.g. ".AppleSystemUIFont") are hidden from
  // CTFontDescriptorCreateMatchingFontDescriptors; probe standard tiers.
  if (faces.empty()) {
    const int tiers[9] = {100, 200, 300, 400, 500, 600, 700, 800, 900};
    for (int w : tiers) {
      for (int it = 0; it < 2; ++it) {
        ResolvedMacFont r = ResolveMacFont(family_name, 13.0, w, it == 1);
        if (r.font && !(it == 1 && r.is_synthetic_italic)) {
          record_ct_font((__bridge CTFontRef)r.font);
        }
      }
    }
  }

  if (faces.empty()) {
    return false;
  }

  std::sort(faces.begin(), faces.end(), [](const FontFaceInfo& a, const FontFaceInfo& b) {
    if (a.weight != b.weight) return a.weight < b.weight;
    if (a.italic != b.italic) return !a.italic && b.italic;
    return a.face_name < b.face_name;
  });

  out_caps.is_available = true;
  out_caps.resolved_family = resolved_family;
  out_caps.is_variable_weight = any_variable;
  out_caps.weight_matching_mode = any_variable ? FontWeightMatchingMode::VariableAxis
                                               : FontWeightMatchingMode::DiscreteFaces;
  out_caps.min_weight = min_weight <= max_weight ? min_weight : 0;
  out_caps.max_weight = min_weight <= max_weight ? max_weight : 0;
  out_caps.supports_italic = supports_italic;
  out_faces = std::move(faces);
  return true;
}

}  // namespace macos_font
}  // namespace nativeapi
