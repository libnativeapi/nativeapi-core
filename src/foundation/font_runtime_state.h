#pragma once

#include <atomic>
#include <cstdint>

namespace nativeapi {
namespace detail {

inline std::atomic<uint64_t>& FontCacheEpochAtom() {
  static std::atomic<uint64_t> epoch{1};
  return epoch;
}

/// Monotonic generation bumped whenever FontManager refreshes system fonts or
/// the active text rendering backend changes. View text/font caches and
/// platform font caches observe this epoch without linking font_manager -> view.
inline uint64_t GetFontCacheEpoch() {
  return FontCacheEpochAtom().load(std::memory_order_acquire);
}

inline uint64_t BumpFontCacheEpoch() {
  return FontCacheEpochAtom().fetch_add(1, std::memory_order_acq_rel) + 1;
}

inline std::atomic<bool>& WinUI3FontBackendAtom() {
  static std::atomic<bool> active{
#ifdef NATIVEAPI_ENABLE_WINUI3
      true
#else
      false
#endif
  };
  return active;
}

/// Returns true when the active Windows view/text backend is WinUI 3 rather
/// than classic Win32/GDI. Always false on non-Windows platforms.
inline bool IsWinUI3FontBackendActive() {
  return WinUI3FontBackendAtom().load(std::memory_order_acquire);
}

/// Updates the active Windows font backend state and bumps the shared font
/// cache epoch when it changes.
inline void SetWinUI3FontBackendActive(bool active) {
  if (WinUI3FontBackendAtom().exchange(active, std::memory_order_acq_rel) != active) {
    BumpFontCacheEpoch();
  }
}

}  // namespace detail
}  // namespace nativeapi
