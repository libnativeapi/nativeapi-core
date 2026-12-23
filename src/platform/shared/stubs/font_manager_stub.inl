#include "../../../font_manager_impl.h"

namespace nativeapi {

struct FontManager::Impl::Platform {};

FontManager::Impl::Impl(FontManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

FontManager::Impl::~Impl() = default;

bool FontManager::Impl::IsNativeSupported() {
  return false;
}

bool FontManager::Impl::EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>&) {
  return false;
}

void FontManager::Impl::StartNativeListening() {}
void FontManager::Impl::StopNativeListening() {}

}  // namespace nativeapi
