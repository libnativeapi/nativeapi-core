#include "font_manager.h"
#include "font_manager_impl.h"
#include "foundation/font_runtime_state.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace nativeapi {

namespace {

constexpr size_t kMaxMatchCacheEntries = 512;
constexpr size_t kMaxCapabilitiesCacheEntries = 128;

std::string ToLowerAscii(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

FontMatchOptions NormalizeMatchOptions(const FontMatchOptions& options) {
  FontMatchOptions normalized = options;
  if (!std::isfinite(normalized.font_size) || normalized.font_size < 0.0) {
    normalized.font_size = 0.0;
  }
  if (normalized.font_size == 0.0) {
    normalized.font_size = 0.0;  // Canonicalize -0.0.
  }
  normalized.font_weight =
      normalized.font_weight <= 0 ? 400 : std::clamp(normalized.font_weight, 100, 900);
  return normalized;
}

std::string BuildMatchCacheKey(uint64_t epoch,
                               bool winui3_active,
                               const FontMatchOptions& normalized) {
  uint64_t size_bits = 0;
  std::memcpy(&size_bits, &normalized.font_size, sizeof(size_bits));
  std::string key;
  key.reserve(normalized.font_family.size() + normalized.sample_text.size() + 64);
  key += std::to_string(epoch);
  key.push_back('|');
  key.push_back(winui3_active ? '1' : '0');
  key.push_back('|');
  key += std::to_string(size_bits);
  key.push_back('|');
  key += std::to_string(normalized.font_weight);
  key.push_back('|');
  key.push_back(normalized.italic ? '1' : '0');
  key.push_back('|');
  key += std::to_string(normalized.font_family.size());
  key.push_back(':');
  key += normalized.font_family;
  key.push_back('|');
  key += std::to_string(normalized.sample_text.size());
  key.push_back(':');
  key += normalized.sample_text;
  return key;
}

std::string BuildCapabilitiesCacheKey(uint64_t epoch,
                                      bool winui3_active,
                                      const std::string& family_name) {
  std::string key;
  key.reserve(family_name.size() + 32);
  key += std::to_string(epoch);
  key.push_back('|');
  key.push_back(winui3_active ? '1' : '0');
  key.push_back('|');
  key += family_name;
  return key;
}

}  // namespace

void FontManager::Impl::EnsureInitialized() {
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (initialized) {
      return;
    }
  }
  Refresh(false);
}

std::vector<std::string> FontManager::Impl::GetFamilies() {
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);
  return ordered_names;
}

std::map<std::string, std::string> FontManager::Impl::GetFamilyDisplayNames() {
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);
  std::map<std::string, std::string> result;
  for (const auto& name : ordered_names) {
    auto it = by_exact_name.find(name);
    if (it != by_exact_name.end()) {
      result.emplace(name, it->second.display_name);
    }
  }
  return result;
}

FontFamilyInfo FontManager::Impl::GetFamilyInfo(const std::string& family_name) {
  if (family_name.empty()) {
    return FontFamilyInfo{};
  }
  EnsureInitialized();
  std::lock_guard<std::mutex> lock(mutex);

  if (auto it = by_exact_name.find(family_name); it != by_exact_name.end()) {
    return it->second;
  }
  const std::string lowered = ToLowerAscii(family_name);
  if (auto it = lower_to_exact_name.find(lowered); it != lower_to_exact_name.end()) {
    if (auto exact = by_exact_name.find(it->second); exact != by_exact_name.end()) {
      return exact->second;
    }
  }
  if (auto it = lower_display_to_exact_name.find(lowered);
      it != lower_display_to_exact_name.end()) {
    if (auto exact = by_exact_name.find(it->second); exact != by_exact_name.end()) {
      return exact->second;
    }
  }
  return FontFamilyInfo{};
}

bool FontManager::Impl::HasFamily(const std::string& family_name) {
  return GetFamilyInfo(family_name).is_available;
}

FontMatchResult FontManager::Impl::ResolveFont(const FontMatchOptions& options) {
  const FontMatchOptions normalized = NormalizeMatchOptions(options);
  if (!IsNativeFontMatchingSupported()) {
    FontMatchResult unavailable;
    unavailable.status = FontMatchStatus::Unavailable;
    unavailable.is_available = false;
    unavailable.backend = "Unavailable";
    unavailable.requested_family = normalized.font_family;
    unavailable.requested_weight = normalized.font_weight;
    unavailable.requested_italic = normalized.italic;
    unavailable.fallback_granularity = FontFallbackGranularity::Unavailable;
    return unavailable;
  }

  EnsureInitialized();

  // Map localized display names to their canonical family name when matched.
  FontMatchOptions query = normalized;
  if (!query.font_family.empty()) {
    const FontFamilyInfo info = GetFamilyInfo(query.font_family);
    if (info.is_available && !info.name.empty()) {
      query.font_family = info.name;
    }
  }

  const uint64_t epoch = detail::GetFontCacheEpoch();
  const bool winui3_active = detail::IsWinUI3FontBackendActive();
  const bool cacheable = normalized.sample_text.size() <= 1024;
  const std::string key =
      cacheable ? BuildMatchCacheKey(epoch, winui3_active, normalized) : std::string();

  if (cacheable) {
    std::lock_guard<std::mutex> lock(mutex);
    if (cached_epoch != epoch) {
      match_cache.clear();
      capabilities_cache.clear();
      cached_epoch = epoch;
    }
    if (auto it = match_cache.find(key); it != match_cache.end()) {
      return it->second;
    }
  }

  FontMatchResult result = ResolveNativeFont(query);
  result.requested_family = normalized.font_family;
  result.requested_weight = normalized.font_weight;
  result.requested_italic = normalized.italic;
  result.is_available = (result.status == FontMatchStatus::Resolved);
  if (!result.is_available) {
    result.status = FontMatchStatus::Unavailable;
  } else {
    result.is_fallback = result.is_family_fallback || result.is_weight_approximated ||
                         result.is_glyph_fallback || result.is_synthetic_bold ||
                         result.is_synthetic_italic;
  }

  if (cacheable && result.is_available) {
    std::lock_guard<std::mutex> lock(mutex);
    if (cached_epoch != epoch) {
      match_cache.clear();
      capabilities_cache.clear();
      cached_epoch = epoch;
    }
    if (match_cache.size() >= kMaxMatchCacheEntries) {
      match_cache.clear();
    }
    match_cache.emplace(key, result);
  }
  return result;
}

FontFamilyCapabilities FontManager::Impl::GetFamilyCapabilities(const std::string& family_name) {
  if (!IsNativeFontMatchingSupported()) {
    FontFamilyCapabilities unavailable;
    unavailable.is_available = false;
    unavailable.backend = "Unavailable";
    unavailable.requested_family = family_name;
    unavailable.weight_matching_mode = FontWeightMatchingMode::Unavailable;
    unavailable.fallback_granularity = FontFallbackGranularity::Unavailable;
    return unavailable;
  }

  EnsureInitialized();

  std::string query_family = family_name;
  if (!query_family.empty()) {
    const FontFamilyInfo info = GetFamilyInfo(query_family);
    if (info.is_available && !info.name.empty()) {
      query_family = info.name;
    }
  }

  const uint64_t epoch = detail::GetFontCacheEpoch();
  const bool winui3_active = detail::IsWinUI3FontBackendActive();
  const std::string key = BuildCapabilitiesCacheKey(epoch, winui3_active, family_name);

  {
    std::lock_guard<std::mutex> lock(mutex);
    if (cached_epoch != epoch) {
      match_cache.clear();
      capabilities_cache.clear();
      cached_epoch = epoch;
    }
    if (auto it = capabilities_cache.find(key); it != capabilities_cache.end()) {
      return it->second.capabilities;
    }
  }

  CachedFamilyCapabilities entry;
  const bool ok =
      QueryNativeFamilyCapabilities(query_family, entry.capabilities, entry.faces);
  entry.capabilities.requested_family = family_name;
  if (!ok || !entry.capabilities.is_available) {
    entry.capabilities.is_available = false;
    entry.capabilities.face_count = 0;
    entry.capabilities.face_names.clear();
    entry.faces.clear();
    return entry.capabilities;
  }

  entry.capabilities.face_count = entry.faces.size();
  entry.capabilities.face_names.clear();
  entry.capabilities.face_names.reserve(entry.faces.size());
  for (const auto& face : entry.faces) {
    entry.capabilities.face_names.push_back(face.face_name);
  }

  {
    std::lock_guard<std::mutex> lock(mutex);
    if (cached_epoch != epoch) {
      match_cache.clear();
      capabilities_cache.clear();
      cached_epoch = epoch;
    }
    if (capabilities_cache.size() >= kMaxCapabilitiesCacheEntries) {
      capabilities_cache.clear();
    }
    capabilities_cache.emplace(key, entry);
  }
  return entry.capabilities;
}

FontFaceInfo FontManager::Impl::GetFamilyFaceAt(const std::string& family_name, size_t index) {
  if (!IsNativeFontMatchingSupported()) {
    return FontFaceInfo{};
  }
  const FontFamilyCapabilities caps = GetFamilyCapabilities(family_name);
  if (!caps.is_available || index >= caps.face_count) {
    return FontFaceInfo{};
  }

  const uint64_t epoch = detail::GetFontCacheEpoch();
  const bool winui3_active = detail::IsWinUI3FontBackendActive();
  const std::string key = BuildCapabilitiesCacheKey(epoch, winui3_active, family_name);

  {
    std::lock_guard<std::mutex> lock(mutex);
    if (auto it = capabilities_cache.find(key); it != capabilities_cache.end()) {
      if (index < it->second.faces.size()) {
        return it->second.faces[index];
      }
    }
  }

  // Fallback if evicted between GetFamilyCapabilities() and lock acquisition.
  std::string query_family = family_name;
  if (!query_family.empty()) {
    const FontFamilyInfo info = GetFamilyInfo(query_family);
    if (info.is_available && !info.name.empty()) {
      query_family = info.name;
    }
  }
  FontFamilyCapabilities fresh_caps;
  std::vector<FontFaceInfo> fresh_faces;
  if (QueryNativeFamilyCapabilities(query_family, fresh_caps, fresh_faces) &&
      index < fresh_faces.size()) {
    return fresh_faces[index];
  }
  return FontFaceInfo{};
}

bool FontManager::Impl::Refresh(bool emit_if_changed) {
  // Always bump the shared font epoch on Refresh() so face/weight/glyph
  // resolution caches and View text/font metrics caches observe font updates
  // even when the set of family names did not change (e.g. a new weight face
  // was installed for an existing family).
  const uint64_t next_epoch = detail::BumpFontCacheEpoch();

  std::vector<FontFamilyInfo> raw;
  if (!EnumerateNativeFontFamilies(raw)) {
    std::lock_guard<std::mutex> lock(mutex);
    match_cache.clear();
    capabilities_cache.clear();
    cached_epoch = next_epoch;
    initialized = true;
    return false;
  }

  // Deduplicate by case-insensitive canonical family name so multiple weights
  // or styles of a family never produce duplicate entries.
  std::unordered_map<std::string, FontFamilyInfo> next_by_exact;
  std::unordered_map<std::string, std::string> next_lower_to_exact;
  std::unordered_map<std::string, std::string> next_lower_display_to_exact;
  std::vector<std::string> next_ordered;

  for (auto& entry : raw) {
    if (entry.name.empty()) {
      continue;
    }
    const std::string lowered = ToLowerAscii(entry.name);
    auto existing_it = next_lower_to_exact.find(lowered);
    if (existing_it != next_lower_to_exact.end()) {
      auto& existing = next_by_exact[existing_it->second];
      existing.is_monospace = existing.is_monospace || entry.is_monospace;
      if (existing.display_name == existing.name && !entry.display_name.empty() &&
          entry.display_name != entry.name) {
        existing.display_name = entry.display_name;
      }
      continue;
    }

    FontFamilyInfo normalized;
    normalized.name = std::move(entry.name);
    normalized.display_name =
        entry.display_name.empty() ? normalized.name : std::move(entry.display_name);
    normalized.is_monospace = entry.is_monospace;
    normalized.is_available = true;

    const std::string exact_name = normalized.name;
    const std::string lowered_display = ToLowerAscii(normalized.display_name);
    next_ordered.push_back(exact_name);
    next_lower_to_exact.emplace(lowered, exact_name);
    if (!lowered_display.empty()) {
      next_lower_display_to_exact.emplace(lowered_display, exact_name);
    }
    next_by_exact.emplace(exact_name, std::move(normalized));
  }

  std::sort(next_ordered.begin(), next_ordered.end(),
            [](const std::string& a, const std::string& b) {
              const std::string la = ToLowerAscii(a);
              const std::string lb = ToLowerAscii(b);
              return la != lb ? la < lb : a < b;
            });

  std::vector<std::string> added;
  std::vector<std::string> removed;
  bool should_emit = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (initialized) {
      std::unordered_set<std::string> prev_set(ordered_names.begin(), ordered_names.end());
      std::unordered_set<std::string> next_set(next_ordered.begin(), next_ordered.end());
      for (const auto& name : next_ordered) {
        if (prev_set.find(name) == prev_set.end()) {
          added.push_back(name);
        }
      }
      for (const auto& name : ordered_names) {
        if (next_set.find(name) == next_set.end()) {
          removed.push_back(name);
        }
      }
      should_emit = emit_if_changed && (!added.empty() || !removed.empty());
    }

    ordered_names = std::move(next_ordered);
    by_exact_name = std::move(next_by_exact);
    lower_to_exact_name = std::move(next_lower_to_exact);
    lower_display_to_exact_name = std::move(next_lower_display_to_exact);
    match_cache.clear();
    capabilities_cache.clear();
    cached_epoch = next_epoch;
    initialized = true;
  }

  if (should_emit && owner) {
    owner->EmitAsync(
        std::make_unique<FontListChangedEvent>(std::move(added), std::move(removed)));
  }
  return true;
}

void FontManager::Impl::NotifyPlatformChanged() {
  Refresh(true);
}

void FontManager::Impl::StartListening() {
  bool should_start = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!listening) {
      listening = true;
      should_start = true;
    }
  }
  if (should_start) {
    EnsureInitialized();
    StartNativeListening();
  }
}

void FontManager::Impl::StopListening() {
  bool should_stop = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (listening) {
      listening = false;
      should_stop = true;
    }
  }
  if (should_stop) {
    StopNativeListening();
  }
}

bool FontManager::IsSupported() {
  return Impl::IsNativeSupported();
}

bool FontManager::IsFontMatchingSupported() {
  return Impl::IsNativeFontMatchingSupported();
}

FontManager& FontManager::GetInstance() {
  static FontManager instance;
  return instance;
}

FontManager::FontManager() : pimpl_(std::make_unique<Impl>(this)) {}

FontManager::~FontManager() {
  ShutdownEmitter();
  if (pimpl_) {
    pimpl_->StopListening();
  }
}

std::vector<std::string> FontManager::GetFamilies() const {
  return pimpl_->GetFamilies();
}

std::map<std::string, std::string> FontManager::GetFamilyDisplayNames() const {
  return pimpl_->GetFamilyDisplayNames();
}

FontFamilyInfo FontManager::GetFamilyInfo(const std::string& family_name) const {
  return pimpl_->GetFamilyInfo(family_name);
}

bool FontManager::HasFamily(const std::string& family_name) const {
  return pimpl_->HasFamily(family_name);
}

FontMatchResult FontManager::ResolveFont(const FontMatchOptions& options) const {
  return pimpl_->ResolveFont(options);
}

FontFamilyCapabilities FontManager::GetFamilyCapabilities(const std::string& family_name) const {
  return pimpl_->GetFamilyCapabilities(family_name);
}

FontFaceInfo FontManager::GetFamilyFaceAt(const std::string& family_name, size_t index) const {
  return pimpl_->GetFamilyFaceAt(family_name, index);
}

bool FontManager::Refresh() {
  return pimpl_->Refresh(true);
}

void FontManager::StartEventListening() {
  pimpl_->StartListening();
}

void FontManager::StopEventListening() {
  pimpl_->StopListening();
}

}  // namespace nativeapi
