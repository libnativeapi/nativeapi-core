#include "media_picker.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <utility>

#include "file_manager.h"
#include "media_picker_internal.h"
#include "platform/shared/file_io_common.h"

namespace nativeapi {

class MediaAsset::Impl {
 public:
  explicit Impl(detail::MediaAssetData asset_data, detail::MediaThumbnailLoader loader)
      : data(std::move(asset_data)), thumbnail_loader(std::move(loader)) {}

  mutable std::mutex mutex;
  detail::MediaAssetData data;
  detail::MediaThumbnailLoader thumbnail_loader;
};

class MediaPickSession::Impl {
 public:
  MediaPickStatus status = MediaPickStatus::Ok;
  std::string error_message;
  std::vector<std::shared_ptr<MediaAsset>> assets;
};

MediaAsset::MediaAsset(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

MediaAsset::~MediaAsset() = default;

MediaType MediaAsset::GetMediaType() const {
  if (!pimpl_) {
    return MediaType::Unknown;
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.media_type;
}

std::string MediaAsset::GetSourceUri() const {
  if (!pimpl_) {
    return {};
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.source_uri;
}

std::string MediaAsset::GetLocalPath() const {
  if (!pimpl_) {
    return {};
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.local_path;
}

std::string MediaAsset::GetFileName() const {
  if (!pimpl_) {
    return {};
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.file_name;
}

std::string MediaAsset::GetMimeType() const {
  if (!pimpl_) {
    return {};
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.mime_type;
}

int64_t MediaAsset::GetByteSize() const {
  if (!pimpl_) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.byte_size;
}

Size MediaAsset::GetPixelSize() const {
  if (!pimpl_) {
    return {0.0, 0.0};
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.pixel_size;
}

double MediaAsset::GetDuration() const {
  if (!pimpl_) {
    return 0.0;
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.duration;
}

std::optional<std::string> MediaAsset::GetPairedVideoLocalPath() const {
  if (!pimpl_) {
    return std::nullopt;
  }
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->data.paired_video_local_path;
}

void MediaAsset::LoadThumbnail(
    int max_dimension_px,
    std::function<void(bool, std::shared_ptr<Image>)> callback) const {
  detail::OnceMediaCallback<bool, std::shared_ptr<Image>> once(std::move(callback));
  if (!pimpl_) {
    once.Complete(false, nullptr);
    return;
  }

  detail::MediaAssetData snapshot;
  detail::MediaThumbnailLoader loader;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    snapshot = pimpl_->data;
    loader = pimpl_->thumbnail_loader;
  }

  if (snapshot.local_path.empty()) {
    once.Complete(false, nullptr);
    return;
  }

  const int clamped_dim = detail::NormalizeThumbnailMaxDimension(max_dimension_px);
#if defined(__wasi__)
  std::shared_ptr<Image> image =
      loader ? loader(snapshot, clamped_dim) : detail::LoadMediaThumbnailPlatform(snapshot, clamped_dim);
  const bool ok = image != nullptr;
  once.Complete(ok, std::move(image));
#else
  std::thread([snapshot = std::move(snapshot), loader = std::move(loader), clamped_dim,
               once = std::move(once)]() mutable {
    std::shared_ptr<Image> image;
    try {
      image = loader ? loader(snapshot, clamped_dim)
                     : detail::LoadMediaThumbnailPlatform(snapshot, clamped_dim);
    } catch (...) {
      image = nullptr;
    }
    const bool ok = image != nullptr;
    once.Complete(ok, std::move(image));
  }).detach();
#endif
}

bool MediaAsset::ReleaseLocalCopy() {
  if (!pimpl_) {
    return false;
  }
  std::string local_path;
  std::optional<std::string> paired_path;
  bool owns_copy = false;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    owns_copy = pimpl_->data.owns_local_copy;
    local_path = pimpl_->data.local_path;
    paired_path = pimpl_->data.paired_video_local_path;
    if (!owns_copy || (local_path.empty() && !paired_path.has_value())) {
      return false;
    }
    pimpl_->data.local_path.clear();
    pimpl_->data.paired_video_local_path.reset();
    pimpl_->data.byte_size = 0;
  }

  bool removed_any = false;
  if (!local_path.empty()) {
    removed_any |= detail::RemoveMediaCacheFile(local_path);
  }
  if (paired_path.has_value() && !paired_path->empty()) {
    removed_any |= detail::RemoveMediaCacheFile(*paired_path);
  }
  return removed_any;
}

MediaPickSession::MediaPickSession(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

MediaPickSession::~MediaPickSession() = default;

MediaPickStatus MediaPickSession::GetStatus() const {
  return pimpl_ ? pimpl_->status : MediaPickStatus::Failed;
}

std::string MediaPickSession::GetErrorMessage() const {
  return pimpl_ ? pimpl_->error_message : std::string{};
}

std::vector<std::shared_ptr<MediaAsset>> MediaPickSession::GetAssets() const {
  return pimpl_ ? pimpl_->assets : std::vector<std::shared_ptr<MediaAsset>>{};
}

namespace detail {
namespace {

uint16_t ReadBe16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint32_t ReadBe32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

uint16_t ReadLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

std::string ToLowerExt(const std::string& name_or_path) {
  const std::string base = file_io::ExtractDisplayName(name_or_path);
  const size_t dot = base.rfind('.');
  if (dot == std::string::npos || dot + 1 >= base.size()) {
    return {};
  }
  std::string ext = base.substr(dot + 1);
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

}  // namespace

std::shared_ptr<MediaAsset> MediaPickerAccess::CreateAsset(
    MediaAssetData data,
    MediaThumbnailLoader thumbnail_loader) {
  if (data.file_name.empty()) {
    data.file_name = file_io::ExtractDisplayName(
        !data.local_path.empty() ? data.local_path : data.source_uri);
  }
  if (data.mime_type.empty()) {
    data.mime_type = InferMediaMimeType(data.file_name);
  }
  if (data.media_type == MediaType::Unknown) {
    data.media_type = InferMediaTypeFromMimeOrName(data.mime_type, data.file_name);
  }
  if (data.byte_size < 0) {
    data.byte_size = 0;
  }
  auto impl = std::make_unique<MediaAsset::Impl>(std::move(data), std::move(thumbnail_loader));
  return std::shared_ptr<MediaAsset>(new MediaAsset(std::move(impl)));
}

std::shared_ptr<MediaPickSession> MediaPickerAccess::CreateSession(
    MediaPickStatus status,
    std::vector<std::shared_ptr<MediaAsset>> assets,
    std::string error_message) {
  auto impl = std::make_unique<MediaPickSession::Impl>();
  impl->status = status;
  impl->assets = std::move(assets);
  impl->error_message = std::move(error_message);
  return std::shared_ptr<MediaPickSession>(new MediaPickSession(std::move(impl)));
}

std::string InferMediaMimeType(const std::string& name_or_path) {
  const std::string ext = ToLowerExt(name_or_path);
  if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
  if (ext == "png") return "image/png";
  if (ext == "gif") return "image/gif";
  if (ext == "webp") return "image/webp";
  if (ext == "heic") return "image/heic";
  if (ext == "heif") return "image/heif";
  if (ext == "bmp") return "image/bmp";
  if (ext == "tif" || ext == "tiff") return "image/tiff";
  if (ext == "avif") return "image/avif";
  if (ext == "mp4" || ext == "m4v") return "video/mp4";
  if (ext == "mov" || ext == "qt") return "video/quicktime";
  if (ext == "webm") return "video/webm";
  if (ext == "mkv") return "video/x-matroska";
  if (ext == "avi") return "video/x-msvideo";
  if (ext == "3gp" || ext == "3gpp") return "video/3gpp";
  if (ext == "mpg" || ext == "mpeg") return "video/mpeg";
  return file_io::InferMimeTypeFromName(name_or_path);
}

MediaType InferMediaTypeFromMimeOrName(const std::string& mime_type,
                                       const std::string& file_name) {
  std::string lower_mime = mime_type;
  std::transform(lower_mime.begin(), lower_mime.end(), lower_mime.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower_mime.rfind("image/", 0) == 0) {
    return MediaType::Image;
  }
  if (lower_mime.rfind("video/", 0) == 0) {
    return MediaType::Video;
  }
  const std::string inferred = InferMediaMimeType(file_name);
  if (inferred.rfind("image/", 0) == 0) {
    return MediaType::Image;
  }
  if (inferred.rfind("video/", 0) == 0) {
    return MediaType::Video;
  }
  return MediaType::Unknown;
}

std::vector<std::string> GetMediaExtensionsForFilter(MediaFilter filter) {
  const std::vector<std::string> image_exts = {
      ".jpg", ".jpeg", ".png", ".gif", ".webp", ".heic", ".heif", ".bmp", ".tif", ".tiff"};
  const std::vector<std::string> video_exts = {
      ".mp4", ".mov", ".m4v", ".webm", ".mkv", ".avi", ".3gp"};
  if (filter == MediaFilter::Images) {
    return image_exts;
  }
  if (filter == MediaFilter::Videos) {
    return video_exts;
  }
  std::vector<std::string> all = image_exts;
  all.insert(all.end(), video_exts.begin(), video_exts.end());
  return all;
}

double ClampImageQuality(double quality) {
  if (!std::isfinite(quality) || quality <= 0.0) {
    return 0.9;
  }
  if (quality > 1.0) {
    return 1.0;
  }
  return quality;
}

int NormalizeThumbnailMaxDimension(int max_dimension_px) {
  if (max_dimension_px <= 0) {
    return 256;
  }
  if (max_dimension_px > 4096) {
    return 4096;
  }
  return max_dimension_px;
}

std::string ResolveMediaCacheRoot() {
  std::string root = FileManager::GetInstance().GetCacheDirectory();
  if (root.empty()) {
    root = FileManager::GetInstance().GetTempDirectory();
  }
#if !defined(__wasi__)
  if (root.empty()) {
    std::error_code ec;
    const auto tmp = std::filesystem::temp_directory_path(ec);
    if (!ec) {
      const auto utf8 = tmp.u8string();
      root.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    }
  }
#endif
  return root;
}

std::string GenerateMediaCacheFilePath(const std::string& cache_root,
                                       const std::string& display_name,
                                       const std::string& fallback_extension) {
  if (cache_root.empty()) {
    return {};
  }
  std::error_code ec;
  const std::filesystem::path media_dir =
      std::filesystem::u8path(cache_root) / "nativeapi_media";
  std::filesystem::create_directories(media_dir, ec);
  if (ec) {
    return {};
  }
  static std::atomic<uint64_t> counter{0};
  const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  const uint64_t seq = counter.fetch_add(1, std::memory_order_relaxed);
  std::string safe_name =
      file_io::SanitizeFilename(display_name.empty() ? "media" : display_name);
  if (safe_name == "imported_file") {
    safe_name = "media";
  }
  if (!fallback_extension.empty() && safe_name.find('.') == std::string::npos) {
    if (fallback_extension[0] == '.') {
      safe_name += fallback_extension;
    } else {
      safe_name += "." + fallback_extension;
    }
  }
  const std::string filename =
      std::to_string(now_ms) + "_" + std::to_string(seq) + "_" + safe_name;
  const auto utf8 = (media_dir / std::filesystem::u8path(filename)).u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

Size ProbeImagePixelSizeFromFile(const std::string& path) {
  if (path.empty()) {
    return {0.0, 0.0};
  }
  std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
  if (!in) {
    return {0.0, 0.0};
  }

  uint8_t head[64]{};
  in.read(reinterpret_cast<char*>(head), sizeof(head));
  const std::streamsize n = in.gcount();
  if (n < 10) {
    return {0.0, 0.0};
  }

  // PNG: 8-byte signature + IHDR chunk (width @ 16, height @ 20, big-endian).
  static constexpr uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (n >= 24 && std::equal(std::begin(kPngSig), std::end(kPngSig), head)) {
    const uint32_t w = ReadBe32(head + 16);
    const uint32_t h = ReadBe32(head + 20);
    if (w > 0 && h > 0) {
      return {static_cast<double>(w), static_cast<double>(h)};
    }
    return {0.0, 0.0};
  }

  // GIF87a / GIF89a: width @ 6, height @ 8 (little-endian).
  if (n >= 10 && head[0] == 'G' && head[1] == 'I' && head[2] == 'F' && head[3] == '8' &&
      (head[4] == '7' || head[4] == '9') && head[5] == 'a') {
    const uint16_t w = ReadLe16(head + 6);
    const uint16_t h = ReadLe16(head + 8);
    if (w > 0 && h > 0) {
      return {static_cast<double>(w), static_cast<double>(h)};
    }
    return {0.0, 0.0};
  }

  // BMP: 'BM' + DIB header (BITMAPINFOHEADER width @ 18, height @ 22, signed LE32).
  if (n >= 26 && head[0] == 'B' && head[1] == 'M') {
    const uint32_t dib_size = ReadLe32(head + 14);
    if (dib_size >= 40) {
      const int32_t w = static_cast<int32_t>(ReadLe32(head + 18));
      const int32_t h = static_cast<int32_t>(ReadLe32(head + 22));
      if (w > 0 && h != 0) {
        return {static_cast<double>(w), static_cast<double>(h < 0 ? -h : h)};
      }
    } else if (dib_size == 12 && n >= 22) {
      const uint16_t w = ReadLe16(head + 18);
      const uint16_t h = ReadLe16(head + 20);
      if (w > 0 && h > 0) {
        return {static_cast<double>(w), static_cast<double>(h)};
      }
    }
    return {0.0, 0.0};
  }

  // WebP: RIFF....WEBP + VP8X / VP8 / VP8L chunk.
  if (n >= 30 && head[0] == 'R' && head[1] == 'I' && head[2] == 'F' && head[3] == 'F' &&
      head[8] == 'W' && head[9] == 'E' && head[10] == 'B' && head[11] == 'P') {
    if (head[12] == 'V' && head[13] == 'P' && head[14] == '8' && head[15] == 'X') {
      const uint32_t w = 1u + (static_cast<uint32_t>(head[24]) |
                               (static_cast<uint32_t>(head[25]) << 8) |
                               (static_cast<uint32_t>(head[26]) << 16));
      const uint32_t h = 1u + (static_cast<uint32_t>(head[27]) |
                               (static_cast<uint32_t>(head[28]) << 8) |
                               (static_cast<uint32_t>(head[29]) << 16));
      return {static_cast<double>(w), static_cast<double>(h)};
    }
    if (head[12] == 'V' && head[13] == 'P' && head[14] == '8' && head[15] == ' ' &&
        head[23] == 0x9D && head[24] == 0x01 && head[25] == 0x2A) {
      const uint16_t w = ReadLe16(head + 26) & 0x3FFFu;
      const uint16_t h = ReadLe16(head + 28) & 0x3FFFu;
      if (w > 0 && h > 0) {
        return {static_cast<double>(w), static_cast<double>(h)};
      }
    }
    if (head[12] == 'V' && head[13] == 'P' && head[14] == '8' && head[15] == 'L' &&
        head[20] == 0x2F) {
      const uint32_t bits = ReadLe32(head + 21);
      const uint32_t w = (bits & 0x3FFFu) + 1u;
      const uint32_t h = ((bits >> 14) & 0x3FFFu) + 1u;
      return {static_cast<double>(w), static_cast<double>(h)};
    }
    return {0.0, 0.0};
  }

  // JPEG: SOI (FF D8), scan marker segments up to SOFn without decoding image data.
  if (head[0] == 0xFF && head[1] == 0xD8) {
    in.clear();
    in.seekg(2, std::ios::beg);
    while (in) {
      int byte = in.get();
      if (byte != 0xFF) {
        continue;
      }
      int marker = in.get();
      while (marker == 0xFF) {
        marker = in.get();
      }
      if (marker == EOF || marker == 0xD9 || marker == 0xDA) {
        break;
      }
      if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
        continue;
      }
      uint8_t len_bytes[2]{};
      if (!in.read(reinterpret_cast<char*>(len_bytes), 2)) {
        break;
      }
      const uint16_t seg_len = ReadBe16(len_bytes);
      if (seg_len < 2) {
        break;
      }
      const bool is_sof = (marker >= 0xC0 && marker <= 0xC3) ||
                          (marker >= 0xC5 && marker <= 0xC7) ||
                          (marker >= 0xC9 && marker <= 0xCB) ||
                          (marker >= 0xCD && marker <= 0xCF);
      if (is_sof && seg_len >= 7) {
        uint8_t sof[5]{};
        if (in.read(reinterpret_cast<char*>(sof), sizeof(sof))) {
          const uint16_t h = ReadBe16(sof + 1);
          const uint16_t w = ReadBe16(sof + 3);
          if (w > 0 && h > 0) {
            return {static_cast<double>(w), static_cast<double>(h)};
          }
        }
        break;
      }
      in.seekg(static_cast<std::streamoff>(seg_len - 2), std::ios::cur);
    }
  }

  return {0.0, 0.0};
}

Size ComputeScaledDimensions(Size original, int max_dimension_px) {
  if (original.width <= 0.0 || original.height <= 0.0 || max_dimension_px <= 0) {
    return original;
  }
  const double max_edge = std::max(original.width, original.height);
  if (max_edge <= static_cast<double>(max_dimension_px)) {
    return original;
  }
  const double scale = static_cast<double>(max_dimension_px) / max_edge;
  const double w = std::max(1.0, std::floor(original.width * scale + 0.5));
  const double h = std::max(1.0, std::floor(original.height * scale + 0.5));
  return {w, h};
}

bool RemoveMediaCacheFile(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  std::error_code ec;
  const bool removed = std::filesystem::remove(std::filesystem::u8path(path), ec);
  return !ec && removed;
}

bool ExtractEmbeddedMotionPhotoVideo(const std::string& image_path,
                                     const std::string& dst_video_path) {
  if (image_path.empty() || dst_video_path.empty()) {
    return false;
  }
  std::ifstream in(std::filesystem::u8path(image_path), std::ios::binary);
  if (!in) {
    return false;
  }
  uint8_t sig[2]{};
  if (!in.read(reinterpret_cast<char*>(sig), 2) || sig[0] != 0xFF || sig[1] != 0xD8) {
    return false;
  }

  in.seekg(0, std::ios::end);
  const std::streamoff total_size = in.tellg();
  if (total_size < 32) {
    return false;
  }
  in.seekg(0, std::ios::beg);

  // Stream-scan in 64 KB chunks for an ISO BMFF `ftyp` box after a JPEG EOI marker (FF D9).
  constexpr size_t kChunk = file_io::kStreamChunkSize;
  constexpr size_t kOverlap = 12;
  std::vector<uint8_t> buf(kChunk + kOverlap);
  bool saw_eoi = false;
  std::streamoff mp4_offset = -1;
  std::streamoff file_pos = 0;
  size_t carry = 0;

  while (in && mp4_offset < 0) {
    in.read(reinterpret_cast<char*>(buf.data() + carry), static_cast<std::streamsize>(kChunk));
    const size_t got = static_cast<size_t>(in.gcount());
    if (got == 0) {
      break;
    }
    const size_t len = carry + got;
    for (size_t i = 0; i + 8 <= len; ++i) {
      if (!saw_eoi && buf[i] == 0xFF && buf[i + 1] == 0xD9) {
        saw_eoi = true;
      }
      if (saw_eoi && i >= 4 && buf[i] == 'f' && buf[i + 1] == 't' && buf[i + 2] == 'y' &&
          buf[i + 3] == 'p') {
        const uint32_t box_size = ReadBe32(buf.data() + (i - 4));
        const std::streamoff candidate = file_pos - static_cast<std::streamoff>(carry) +
                                         static_cast<std::streamoff>(i - 4);
        if (box_size >= 16 && box_size <= 128 && candidate + 16 <= total_size) {
          mp4_offset = candidate;
          break;
        }
      }
    }
    file_pos += static_cast<std::streamoff>(got);
    if (len >= kOverlap) {
      std::copy(buf.begin() + static_cast<std::ptrdiff_t>(len - kOverlap),
                buf.begin() + static_cast<std::ptrdiff_t>(len), buf.begin());
      carry = kOverlap;
    } else {
      carry = len;
    }
  }

  if (mp4_offset < 0) {
    return false;
  }

  in.clear();
  in.seekg(mp4_offset, std::ios::beg);
  std::ofstream out(std::filesystem::u8path(dst_video_path), std::ios::binary | std::ios::trunc);
  if (!out) {
    return false;
  }

  std::vector<char> copy_buf(kChunk);
  while (in) {
    in.read(copy_buf.data(), static_cast<std::streamsize>(copy_buf.size()));
    const std::streamsize n = in.gcount();
    if (n > 0) {
      out.write(copy_buf.data(), n);
      if (!out) {
        out.close();
        RemoveMediaCacheFile(dst_video_path);
        return false;
      }
    }
  }
  out.close();
  return out.good();
}

}  // namespace detail
}  // namespace nativeapi
