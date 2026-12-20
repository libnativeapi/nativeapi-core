#include "font_manager.h"
#include "font_manager_impl.h"

#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <utility>

namespace nativeapi {

namespace {

std::string ToLowerAscii(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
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

bool FontManager::Impl::Refresh(bool emit_if_changed) {
  std::vector<FontFamilyInfo> raw;
  if (!EnumerateNativeFontFamilies(raw)) {
    std::lock_guard<std::mutex> lock(mutex);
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
