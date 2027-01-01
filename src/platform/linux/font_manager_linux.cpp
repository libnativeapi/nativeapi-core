#include "../../font_manager_impl.h"
#include "font_resolution_linux.h"

#include <gio/gio.h>
#include <pango/pangocairo.h>

#include <string>
#include <vector>

namespace nativeapi {

struct FontManager::Impl::Platform {
  static constexpr guint kDebounceDelayMs = 200;

  std::vector<GFileMonitor*> monitors;
  guint debounce_source_id = 0;
  FontManager::Impl* owner_impl = nullptr;

  static gboolean OnDebounceTimeout(gpointer data) {
    auto* self = static_cast<Platform*>(data);
    self->debounce_source_id = 0;
    if (self->owner_impl) {
      self->owner_impl->NotifyPlatformChanged();
    }
    return G_SOURCE_REMOVE;
  }

  void ScheduleNotify() {
    if (debounce_source_id != 0) {
      g_source_remove(debounce_source_id);
      debounce_source_id = 0;
    }
    debounce_source_id = g_timeout_add(kDebounceDelayMs, &Platform::OnDebounceTimeout, this);
  }

  static void OnFontDirChanged(GFileMonitor*,
                               GFile*,
                               GFile*,
                               GFileMonitorEvent,
                               gpointer data) {
    if (auto* self = static_cast<Platform*>(data)) {
      self->ScheduleNotify();
    }
  }

  void ClearMonitors() {
    if (debounce_source_id != 0) {
      g_source_remove(debounce_source_id);
      debounce_source_id = 0;
    }
    for (GFileMonitor* mon : monitors) {
      if (mon) {
        g_file_monitor_cancel(mon);
        g_object_unref(mon);
      }
    }
    monitors.clear();
  }

  ~Platform() { ClearMonitors(); }
};

FontManager::Impl::Impl(FontManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->owner_impl = this;
}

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
  return linux_font::ResolveLinuxFontMatch(options);
}

bool FontManager::Impl::QueryNativeFamilyCapabilities(const std::string& family_name,
                                                      FontFamilyCapabilities& out_caps,
                                                      std::vector<FontFaceInfo>& out_faces) {
  return linux_font::QueryLinuxFamilyCapabilities(family_name, out_caps, out_faces);
}

bool FontManager::Impl::EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>& out_families) {
  // Create a fresh font map so newly installed or removed fonts are picked up
  // on Refresh() without being masked by stale process-wide Pango caches.
  PangoFontMap* font_map = pango_cairo_font_map_new();
  bool owns_map = true;
  if (!font_map) {
    font_map = pango_cairo_font_map_get_default();
    owns_map = false;
  }
  if (!font_map) {
    return false;
  }

  PangoFontFamily** families = nullptr;
  int n_families = 0;
  pango_font_map_list_families(font_map, &families, &n_families);

  if (families && n_families > 0) {
    out_families.reserve(static_cast<size_t>(n_families));
    for (int i = 0; i < n_families; ++i) {
      PangoFontFamily* fam = families[i];
      if (!fam) {
        continue;
      }
      const char* name = pango_font_family_get_name(fam);
      if (!name || !*name) {
        continue;
      }
      FontFamilyInfo info;
      info.name = name;
      info.display_name = info.name;
      info.is_monospace = pango_font_family_is_monospace(fam) != FALSE;
      info.is_available = true;
      out_families.push_back(std::move(info));
    }
  }
  g_free(families);
  if (owns_map) {
    g_object_unref(font_map);
  }
  return true;
}

void FontManager::Impl::StartNativeListening() {
  if (!platform) {
    return;
  }
  platform->ClearMonitors();

  std::vector<std::string> dirs;
  if (const char* data_dir = g_get_user_data_dir()) {
    dirs.push_back(std::string(data_dir) + "/fonts");
  }
  if (const char* home = g_get_home_dir()) {
    dirs.push_back(std::string(home) + "/.fonts");
  }
  dirs.emplace_back("/usr/local/share/fonts");
  dirs.emplace_back("/usr/share/fonts");

  for (const auto& dir : dirs) {
    if (!g_file_test(dir.c_str(), G_FILE_TEST_IS_DIR)) {
      continue;
    }
    GFile* file = g_file_new_for_path(dir.c_str());
    if (!file) {
      continue;
    }
    GFileMonitor* mon = g_file_monitor_directory(file, G_FILE_MONITOR_NONE, nullptr, nullptr);
    g_object_unref(file);
    if (mon) {
      g_signal_connect(mon, "changed", G_CALLBACK(&Platform::OnFontDirChanged), platform.get());
      platform->monitors.push_back(mon);
    }
  }
}

void FontManager::Impl::StopNativeListening() {
  if (platform) {
    platform->ClearMonitors();
  }
}

}  // namespace nativeapi
