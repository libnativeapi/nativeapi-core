#pragma once

#include <functional>
#include <memory>
#include <string>

namespace nativeapi {

class Image;

/**
 * @brief Outcome status for saving an image or video to the system media library.
 */
enum class MediaSaveStatus {
  /** Media asset was successfully saved to the system media library or user media directory. */
  Ok,
  /** The user explicitly cancelled the system save confirmation prompt. */
  Cancelled,
  /** Permission was denied or required host usage descriptions are missing. */
  PermissionDenied,
  /** File I/O, encoding, or system media store error occurred. */
  IoError,
  /** Media library saving is not supported on the current platform or build configuration. */
  Unsupported
};

/**
 * @brief Result returned asynchronously by MediaLibrary save operations.
 */
struct MediaSaveResult {
  /** Resulting save status. */
  MediaSaveStatus status = MediaSaveStatus::Ok;
  /** Platform URI of the saved asset (e.g. `content://`, `ph://`, `file://media/...`, or `file://`). */
  std::string asset_uri;
  /** Optional diagnostic error message; empty when status is MediaSaveStatus::Ok. */
  std::string error_message;
};

/**
 * @brief Zero-restricted-permission media library saver for images and videos.
 *
 * Saves in-memory Image objects, image files, and video files into the system
 * photo/video gallery (mobile) or user Pictures/Videos directory (desktop)
 * without blocking the UI thread and without requiring restricted read/write
 * permissions on modern OS versions.
 *
 * All save operations execute file I/O off the UI thread and deliver their
 * completion callback exactly once on the main thread via RunOnMainThread().
 *
 * @code
 * auto& library = nativeapi::MediaLibrary::GetInstance();
 * if (nativeapi::MediaLibrary::IsSupported()) {
 *   auto image = nativeapi::Image::FromFile("/path/to/poster.png");
 *   if (image) {
 *     library.SaveImage(image, "MyApp", [](const nativeapi::MediaSaveResult& result) {
 *       if (result.status == nativeapi::MediaSaveStatus::Ok) {
 *         // Saved asset URI is available in result.asset_uri.
 *       }
 *     });
 *   }
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Uses Photos (`PHPhotoLibrary` add-only) in bundled apps with `NSPhotoLibraryAddUsageDescription`; otherwise atomically copies to `~/Pictures` or `~/Movies` and returns a `file://` URI
 * - Windows: ✅ Fully supported - Atomically copies to Known Folder `Pictures` or `Videos` (optional album subfolder) and returns a `file://` URI
 * - Linux: ✅ Fully supported - Atomically copies to `XDG_PICTURES_DIR` or `XDG_VIDEOS_DIR` (optional album subfolder) and returns a `file://` URI
 * - Android: ✅ Fully supported - Zero-permission `MediaStore` `IS_PENDING` streaming insert on API 29+; `WRITE_EXTERNAL_STORAGE` + `MediaScannerConnection` fallback on API 24-28
 * - iOS: ✅ Fully supported - `PHPhotoLibrary` with `PHAccessLevelAddOnly` (`NSPhotoLibraryAddUsageDescription` only) and `PHAssetCreationRequest`
 * - OpenHarmony: ✅ Fully supported - Zero-ACL `photoAccessHelper.showAssetsCreationDialog` + 64 KB worker-thread streaming copy via `@ohos.file.fs`
 */
class MediaLibrary {
 public:
  /** @brief Returns the process-wide MediaLibrary singleton. */
  static MediaLibrary& GetInstance();

  /**
   * @brief Checks whether saving media to the system library is supported on this platform.
   * @return true on Android, iOS, macOS, OpenHarmony, Windows, and Linux; false on WASI.
   */
  static bool IsSupported();

  virtual ~MediaLibrary();
  MediaLibrary(const MediaLibrary&) = delete;
  MediaLibrary& operator=(const MediaLibrary&) = delete;
  MediaLibrary(MediaLibrary&&) = delete;
  MediaLibrary& operator=(MediaLibrary&&) = delete;

  /**
   * @brief Asynchronously saves an in-memory Image to the system media library.
   *
   * Encodes @p image as PNG and stores it into the platform media gallery or
   * user Pictures directory without blocking the UI thread.
   *
   * @param image Non-null Image to save. Passing nullptr yields MediaSaveStatus::IoError.
   * @param album_name Optional destination album/subfolder name; empty uses the default gallery root.
   * @param callback Completion callback invoked once on the main thread with MediaSaveResult.
   */
  void SaveImage(std::shared_ptr<Image> image,
                 const std::string& album_name,
                 std::function<void(const MediaSaveResult&)> callback);

  /**
   * @brief Asynchronously saves an image file on disk to the system media library.
   *
   * Streams the file at @p file_path into the platform media gallery or user
   * Pictures directory without loading the whole file into memory.
   *
   * @param file_path Path to an existing readable image file.
   * @param album_name Optional destination album/subfolder name; empty uses the default gallery root.
   * @param callback Completion callback invoked once on the main thread with MediaSaveResult.
   */
  void SaveImageFile(const std::string& file_path,
                     const std::string& album_name,
                     std::function<void(const MediaSaveResult&)> callback);

  /**
   * @brief Asynchronously saves a video file on disk to the system media library.
   *
   * Streams the file at @p file_path in 64 KB chunks into the platform media
   * gallery or user Videos directory without loading the whole video into memory.
   *
   * @param file_path Path to an existing readable video file.
   * @param album_name Optional destination album/subfolder name; empty uses the default gallery root.
   * @param callback Completion callback invoked once on the main thread with MediaSaveResult.
   */
  void SaveVideoFile(const std::string& file_path,
                     const std::string& album_name,
                     std::function<void(const MediaSaveResult&)> callback);

 private:
  MediaLibrary();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
