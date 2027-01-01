#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../shared/file_io_common.h"
#include "image_linux.h"

namespace nativeapi {
namespace {

Size ProbeLinuxImagePixelSize(const std::string& path) {
  gint w = 0;
  gint h = 0;
  if (gdk_pixbuf_get_file_info(path.c_str(), &w, &h) != nullptr && w > 0 && h > 0) {
    return {static_cast<double>(w), static_cast<double>(h)};
  }
  return detail::ProbeImagePixelSizeFromFile(path);
}

std::shared_ptr<MediaAsset> ImportDesktopFileOnWorker(const std::string& src_path,
                                                      const MediaPickOptions& options,
                                                      const std::string& cache_root) {
  if (src_path.empty()) {
    return nullptr;
  }
  const std::string file_name = file_io::ExtractDisplayName(src_path);
  const std::string mime_type = detail::InferMediaMimeType(file_name);
  const MediaType media_type = detail::InferMediaTypeFromMimeOrName(mime_type, file_name);

  const std::string dst_path = detail::GenerateMediaCacheFilePath(cache_root, file_name);
  if (dst_path.empty()) {
    return nullptr;
  }

  int64_t written = 0;
  if (file_io::StreamCopyPosixFile(src_path, dst_path, &written) != FileReadTextStatus::Ok) {
    return nullptr;
  }

  Size pixel_size{0.0, 0.0};
  if (media_type == MediaType::Image) {
    pixel_size = ProbeLinuxImagePixelSize(dst_path);
    if (options.max_dimension_px > 0 &&
        std::max(pixel_size.width, pixel_size.height) >
            static_cast<double>(options.max_dimension_px)) {
      GError* err = nullptr;
      GdkPixbuf* scaled = gdk_pixbuf_new_from_file_at_scale(
          dst_path.c_str(), options.max_dimension_px, options.max_dimension_px, TRUE, &err);
      if (err) {
        g_error_free(err);
      }
      if (scaled) {
        GdkPixbuf* oriented = gdk_pixbuf_apply_embedded_orientation(scaled);
        if (oriented) {
          g_object_unref(scaled);
          scaled = oriented;
        }
        const int quality_pct =
            static_cast<int>(detail::ClampImageQuality(options.image_quality) * 100.0 + 0.5);
        const std::string q_str = std::to_string(std::clamp(quality_pct, 1, 100));
        const std::string tmp_path = dst_path + ".tmp";
        GError* save_err = nullptr;
        const bool is_png = (mime_type == "image/png");
        gboolean saved = is_png
                             ? gdk_pixbuf_save(scaled, tmp_path.c_str(), "png", &save_err, nullptr)
                             : gdk_pixbuf_save(scaled, tmp_path.c_str(), "jpeg", &save_err,
                                               "quality", q_str.c_str(), nullptr);
        if (save_err) {
          g_error_free(save_err);
        }
        if (saved) {
          std::error_code ec;
          std::filesystem::rename(std::filesystem::u8path(tmp_path),
                                  std::filesystem::u8path(dst_path), ec);
          if (!ec) {
            pixel_size = {static_cast<double>(gdk_pixbuf_get_width(scaled)),
                          static_cast<double>(gdk_pixbuf_get_height(scaled))};
            written = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_path));
          } else {
            detail::RemoveMediaCacheFile(tmp_path);
          }
        } else {
          detail::RemoveMediaCacheFile(tmp_path);
        }
        g_object_unref(scaled);
      }
    }
  }

  detail::MediaAssetData data;
  data.media_type = media_type;
  data.source_uri = "file://" + src_path;
  data.local_path = dst_path;
  data.file_name = file_name;
  data.mime_type = mime_type;
  data.byte_size = written;
  data.pixel_size = pixel_size;
  data.duration = 0.0;
  data.owns_local_copy = true;
  return detail::MediaPickerAccess::CreateAsset(std::move(data));
}

}  // namespace

class MediaPicker::Impl {};

MediaPicker::MediaPicker() : pimpl_(std::make_unique<Impl>()) {}

MediaPicker::~MediaPicker() = default;

MediaPicker& MediaPicker::GetInstance() {
  static MediaPicker instance;
  return instance;
}

bool MediaPicker::IsSupported() {
  return true;
}

bool MediaPicker::IsCameraSupported() {
  return false;
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

  const FileDialogMode mode =
      (options.max_selection == 1) ? FileDialogMode::OpenFile : FileDialogMode::OpenFiles;
  auto dialog = std::make_shared<FileDialog>(mode);
  dialog->SetFileTypes(detail::GetMediaExtensionsForFilter(options.filter));

  dialog->OpenAsync([dialog, options, once](bool accepted) {
    const FileDialogResult res = dialog->GetResult();
    if (!accepted || res != FileDialogResult::Accepted) {
      if (res == FileDialogResult::Cancelled) {
        once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      } else if (res == FileDialogResult::PermissionDenied) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::PermissionDenied, {}, dialog->GetLastError()));
      } else if (res == FileDialogResult::Unsupported) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Unsupported, {}, dialog->GetLastError()));
      } else {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, dialog->GetLastError()));
      }
      return;
    }

    std::vector<std::string> paths = dialog->GetPaths();
    if (paths.empty()) {
      once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      return;
    }
    if (options.max_selection > 0 &&
        paths.size() > static_cast<size_t>(options.max_selection)) {
      paths.resize(static_cast<size_t>(options.max_selection));
    }

    const std::string cache_root = detail::ResolveMediaCacheRoot();
    std::thread([paths = std::move(paths), options, cache_root, once]() {
      std::vector<std::shared_ptr<MediaAsset>> assets;
      assets.reserve(paths.size());
      for (const auto& path : paths) {
        auto asset = ImportDesktopFileOnWorker(path, options, cache_root);
        if (asset) {
          assets.push_back(std::move(asset));
        }
      }
      if (assets.empty()) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, "Failed to cache selected media files"));
        return;
      }
      once.Complete(
          detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
    }).detach();
  });
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& /*options*/,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));
  once.Complete(CameraCaptureResult{
      MediaPickStatus::Unsupported, nullptr, "Camera capture is not supported on Linux"});
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px) {
  if (data.local_path.empty() || data.media_type == MediaType::Video) {
    return nullptr;
  }
  GError* err = nullptr;
  GdkPixbuf* scaled = gdk_pixbuf_new_from_file_at_scale(
      data.local_path.c_str(), max_dimension_px, max_dimension_px, TRUE, &err);
  if (err) {
    g_error_free(err);
  }
  if (!scaled) {
    return Image::FromFile(data.local_path);
  }
  GdkPixbuf* oriented = gdk_pixbuf_apply_embedded_orientation(scaled);
  if (oriented) {
    g_object_unref(scaled);
    scaled = oriented;
  }
  return CreateImageFromGdkPixbuf(scaled, /*adopt_ref=*/true, "PNG");
}

}  // namespace detail
}  // namespace nativeapi
