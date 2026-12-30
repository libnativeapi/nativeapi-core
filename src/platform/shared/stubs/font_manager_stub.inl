#include "../../../font_manager_impl.h"

namespace nativeapi {

struct FontManager::Impl::Platform {};

FontManager::Impl::Impl(FontManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

FontManager::Impl::~Impl() = default;

bool FontManager::Impl::IsNativeSupported() {
  return false;
}

bool FontManager::Impl::IsNativeFontMatchingSupported() {
  return false;
}

bool FontManager::Impl::EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>&) {
  return false;
}

FontMatchResult FontManager::Impl::ResolveNativeFont(const FontMatchOptions& options) {
  FontMatchResult result;
  result.status = FontMatchStatus::Unavailable;
  result.is_available = false;
  result.backend = "Unavailable";
  result.requested_family = options.font_family;
  result.requested_weight = options.font_weight;
  result.requested_italic = options.italic;
  result.fallback_granularity = FontFallbackGranularity::Unavailable;
  return result;
}

bool FontManager::Impl::QueryNativeFamilyCapabilities(const std::string& family_name,
                                                      FontFamilyCapabilities& out_caps,
                                                      std::vector<FontFaceInfo>& out_faces) {
  out_caps = FontFamilyCapabilities{};
  out_caps.is_available = false;
  out_caps.backend = "Unavailable";
  out_caps.requested_family = family_name;
  out_caps.weight_matching_mode = FontWeightMatchingMode::Unavailable;
  out_caps.fallback_granularity = FontFallbackGranularity::Unavailable;
  out_faces.clear();
  return false;
}

void FontManager::Impl::StartNativeListening() {}
void FontManager::Impl::StopNativeListening() {}

}  // namespace nativeapi
