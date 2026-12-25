#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "foundation/dispatcher.h"
#include "platform/shared/file_io_common.h"
#include "share_manager.h"

namespace nativeapi {

namespace share_internal {

inline bool HasNonEmptyText(const std::optional<std::string>& value) {
  return value.has_value() && !value->empty();
}

inline bool HasShareableContent(const ShareContent& content) {
  if (HasNonEmptyText(content.text) || HasNonEmptyText(content.url) || content.image != nullptr) {
    return true;
  }
  for (const auto& path : content.file_paths) {
    if (!path.empty()) {
      return true;
    }
  }
  return false;
}

inline bool ValidateShareContent(const ShareContent& content, std::string& error_out) {
  if (!HasShareableContent(content)) {
    error_out =
        "Share content is empty: provide at least one of text, url, image, or file_paths";
    return false;
  }
  for (const auto& path : content.file_paths) {
    if (path.find('\0') != std::string::npos) {
      error_out = "Share file path contains an invalid NUL character";
      return false;
    }
  }
  return true;
}

inline std::string CombineTextAndUrl(const std::optional<std::string>& text,
                                     const std::optional<std::string>& url) {
  const bool has_text = HasNonEmptyText(text);
  const bool has_url = HasNonEmptyText(url);
  if (has_text && has_url) {
    if (text->find(*url) != std::string::npos) {
      return *text;
    }
    return *text + "\n" + *url;
  }
  if (has_text) {
    return *text;
  }
  if (has_url) {
    return *url;
  }
  return {};
}

inline std::string MergeMimeTypes(const std::vector<std::string>& mimes) {
  if (mimes.empty()) {
    return "*/*";
  }
  std::string first = mimes.front();
  bool all_equal = true;
  for (size_t i = 1; i < mimes.size(); ++i) {
    if (mimes[i] != first) {
      all_equal = false;
      break;
    }
  }
  if (all_equal) {
    return first;
  }
  const size_t slash = first.find('/');
  if (slash != std::string::npos) {
    const std::string prefix = first.substr(0, slash + 1);
    bool same_category = true;
    for (size_t i = 1; i < mimes.size(); ++i) {
      if (mimes[i].rfind(prefix, 0) != 0) {
        same_category = false;
        break;
      }
    }
    if (same_category) {
      return prefix + "*";
    }
  }
  return "*/*";
}

inline std::string NormalizeShareMimeType(const ShareContent& content) {
  if (!content.mime_type.empty()) {
    return content.mime_type;
  }
  std::vector<std::string> item_mimes;
  if (content.image != nullptr) {
    item_mimes.push_back("image/png");
  }
  for (const auto& path : content.file_paths) {
    if (path.empty()) {
      continue;
    }
    item_mimes.push_back(file_io::InferMimeTypeFromName(file_io::ExtractDisplayName(path)));
  }
  if (!item_mimes.empty()) {
    return MergeMimeTypes(item_mimes);
  }
  return "text/plain";
}

inline Rectangle ConvertTopLeftRectToCocoaViewRect(Rectangle anchor_rect,
                                                   double view_height,
                                                   bool is_flipped) {
  const double safe_x = std::isfinite(anchor_rect.x) ? anchor_rect.x : 0.0;
  const double safe_y = std::isfinite(anchor_rect.y) ? anchor_rect.y : 0.0;
  const double safe_w =
      (std::isfinite(anchor_rect.width) && anchor_rect.width > 0.0) ? anchor_rect.width : 1.0;
  const double safe_h =
      (std::isfinite(anchor_rect.height) && anchor_rect.height > 0.0) ? anchor_rect.height : 1.0;
  const double safe_vh =
      (std::isfinite(view_height) && view_height > 0.0) ? view_height : 0.0;

  if (is_flipped) {
    return Rectangle{safe_x, safe_y, safe_w, safe_h};
  }
  return Rectangle{safe_x, safe_vh - (safe_y + safe_h), safe_w, safe_h};
}

inline Rectangle ComputeCenteredFallbackRect(double view_width,
                                             double view_height,
                                             double fallback_extent) {
  const double safe_w = (std::isfinite(view_width) && view_width > 0.0) ? view_width : 0.0;
  const double safe_h = (std::isfinite(view_height) && view_height > 0.0) ? view_height : 0.0;
  const double ext =
      (std::isfinite(fallback_extent) && fallback_extent >= 0.0) ? fallback_extent : 0.0;
  return Rectangle{safe_w * 0.5, safe_h * 0.5, ext, ext};
}

inline void DeliverShareResult(std::function<void(const ShareResult&)> callback,
                               ShareResult result) {
  if (!callback) {
    return;
  }
  file_io::DeliverOnMainOrInline([cb = std::move(callback), res = std::move(result)]() {
    cb(res);
  });
}

inline std::string MakeShareCacheDirectory(const std::string& cache_root) {
  if (cache_root.empty()) {
    return {};
  }
  std::error_code ec;
  const std::filesystem::path dir =
      std::filesystem::u8path(cache_root) / "nativeapi_share";
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    return {};
  }
  const auto utf8 = dir.u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

inline void CleanupStaleShareCacheDir(
    const std::string& share_dir,
    std::chrono::seconds max_age = std::chrono::hours(24)) {
  if (share_dir.empty()) {
    return;
  }
  std::error_code ec;
  const std::filesystem::path dir = std::filesystem::u8path(share_dir);
  if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
    return;
  }
  const auto now = std::filesystem::file_time_type::clock::now();
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    if (ec) {
      break;
    }
    std::error_code entry_ec;
    if (!entry.is_regular_file(entry_ec) || entry_ec) {
      continue;
    }
    const auto mtime = entry.last_write_time(entry_ec);
    if (entry_ec) {
      continue;
    }
    if (now > mtime && (now - mtime) >= max_age) {
      std::filesystem::remove(entry.path(), entry_ec);
    }
  }
}

inline std::string GenerateUniqueShareFilePath(const std::string& share_dir,
                                               const std::string& display_name) {
  if (share_dir.empty()) {
    return {};
  }
  static std::atomic<uint64_t> counter{0};
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
  const std::string safe_name = file_io::SanitizeFilename(display_name);
  const std::string filename =
      "share_" + std::to_string(now_ms) + "_" + std::to_string(seq) + "_" + safe_name;
  const auto utf8 =
      (std::filesystem::u8path(share_dir) / std::filesystem::u8path(filename)).u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

bool PlatformIsSupported();

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback);

}  // namespace share_internal

}  // namespace nativeapi
