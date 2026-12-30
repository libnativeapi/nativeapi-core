#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "font_manager.h"

namespace nativeapi {

class FontManager::Impl {
 public:
  explicit Impl(FontManager* owner);
  ~Impl();

  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  // Shared logic (font_manager.cpp)
  void EnsureInitialized();
  std::vector<std::string> GetFamilies();
  std::map<std::string, std::string> GetFamilyDisplayNames();
  FontFamilyInfo GetFamilyInfo(const std::string& family_name);
  bool HasFamily(const std::string& family_name);
  FontMatchResult ResolveFont(const FontMatchOptions& options);
  FontFamilyCapabilities GetFamilyCapabilities(const std::string& family_name);
  FontFaceInfo GetFamilyFaceAt(const std::string& family_name, size_t index);
  bool Refresh(bool emit_if_changed);
  void NotifyPlatformChanged();
  void StartListening();
  void StopListening();

  // Platform seam (platform/<os>/font_manager_<os>.{mm,cpp})
  static bool IsNativeSupported();
  static bool IsNativeFontMatchingSupported();
  static bool EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>& out_families);
  static FontMatchResult ResolveNativeFont(const FontMatchOptions& options);
  static bool QueryNativeFamilyCapabilities(const std::string& family_name,
                                            FontFamilyCapabilities& out_caps,
                                            std::vector<FontFaceInfo>& out_faces);
  void StartNativeListening();
  void StopNativeListening();

  struct CachedFamilyCapabilities {
    FontFamilyCapabilities capabilities;
    std::vector<FontFaceInfo> faces;
  };

  struct Platform;

  FontManager* owner;
  mutable std::mutex mutex;
  bool initialized = false;
  bool listening = false;
  uint64_t cached_epoch = 0;
  std::vector<std::string> ordered_names;
  std::unordered_map<std::string, FontFamilyInfo> by_exact_name;
  std::unordered_map<std::string, std::string> lower_to_exact_name;
  std::unordered_map<std::string, std::string> lower_display_to_exact_name;
  std::unordered_map<std::string, FontMatchResult> match_cache;
  std::unordered_map<std::string, CachedFamilyCapabilities> capabilities_cache;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
