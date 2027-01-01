#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "foundation/geometry.h"
#include "image.h"

namespace nativeapi {

namespace detail {
struct MediaPickerAccess;
}  // namespace detail

/**
 * @brief Media kind of a picked or captured asset.
 */
enum class MediaType {
  /** Unrecognized or undetermined media type. */
  Unknown,
  /** Still image (for example, JPEG, PNG, HEIC, GIF, or WebP). */
  Image,
  /** Video asset (for example, MP4 or QuickTime MOV). */
  Video,
  /** Live Photo / Moving Photo containing a still image and an optional paired video. */
  LivePhoto
};

/**
 * @brief Filter controlling which media kinds appear in the system gallery picker.
 */
enum class MediaFilter {
  /** Show still images (and Live Photos when include_live_photo is enabled). */
  Images,
  /** Show videos only. */
  Videos,
  /** Show both images and videos. */
  ImagesAndVideos
};

/**
 * @brief Preferred camera lens facing direction for CaptureFromCamera().
 */
enum class CameraDevice {
  /** Back / environment-facing camera (default). */
  Rear,
  /** Front / user-facing selfie camera. */
  Front
};

/**
 * @brief Outcome status of a MediaPicker pick or camera capture operation.
 */
enum class MediaPickStatus {
  /** Operation succeeded and produced one or more media assets. */
  Ok,
  /** User dismissed or cancelled the picker or camera without selecting media. */
  Cancelled,
  /** Required permission (such as camera access) was denied or missing from host configuration. */
  PermissionDenied,
  /** Operation failed due to a runtime, I/O, or host integration error. */
  Failed,
  /** Media picking or camera capture is not supported on this platform or device. */
  Unsupported
};

/**
 * @brief Configuration options for MediaPicker::PickMedia().
 */
struct MediaPickOptions {
  /** Media types shown in the picker. */
  MediaFilter filter = MediaFilter::Images;
  /** Maximum number of items selectable in one session (1 = single-select; <= 0 = unlimited). */
  int max_selection = 1;
  /** Whether to request Live Photo / Moving Photo paired video extraction when supported. */
  bool include_live_photo = false;
  /** Optional maximum pixel dimension for picked images; 0 keeps original resolution. */
  int max_dimension_px = 0;
  /** JPEG/re-encoding quality in (0.0, 1.0] used when downscaling images. */
  double image_quality = 0.9;
};

/**
 * @brief Configuration options for MediaPicker::CaptureFromCamera().
 */
struct CameraCaptureOptions {
  /** Capture mode: MediaType::Image for still photography or MediaType::Video for recording. */
  MediaType capture_type = MediaType::Image;
  /** Preferred camera facing direction (Rear or Front). */
  CameraDevice preferred_camera = CameraDevice::Rear;
  /** Maximum video recording duration in seconds (ignored for still image capture). */
  double max_video_duration_seconds = 60.0;
  /** JPEG encoding quality in (0.0, 1.0] used for captured still images. */
  double image_quality = 0.9;
};

/**
 * @brief Picked or captured media asset cached locally (IdTypeTag = 46).
 *
 * Represents an immutable media item copied into the application's temporary
 * or cache sandbox directory (`nativeapi_media/`) via 64 KB chunked streaming
 * so large videos never exhaust process memory. Call ReleaseLocalCopy() when
 * the cached file is no longer needed.
 *
 * @code
 * auto& picker = nativeapi::MediaPicker::GetInstance();
 * nativeapi::MediaPickOptions opts;
 * opts.filter = nativeapi::MediaFilter::ImagesAndVideos;
 * opts.max_selection = 4;
 * picker.PickMedia(opts, [](std::shared_ptr<nativeapi::MediaPickSession> session) {
 *   if (!session || session->GetStatus() != nativeapi::MediaPickStatus::Ok) {
 *     return;
 *   }
 *   for (const auto& asset : session->GetAssets()) {
 *     asset->LoadThumbnail(256, [](bool ok, std::shared_ptr<nativeapi::Image> thumb) {
 *       if (ok && thumb) {
 *         auto size = thumb->GetSize();
 *         (void)size;
 *       }
 *     });
 *   }
 * });
 * @endcode
 */
class MediaAsset {
 public:
  ~MediaAsset();
  MediaAsset(const MediaAsset&) = delete;
  MediaAsset& operator=(const MediaAsset&) = delete;
  MediaAsset(MediaAsset&&) = delete;
  MediaAsset& operator=(MediaAsset&&) = delete;

  /** @brief Returns the resolved media type of this asset. */
  MediaType GetMediaType() const;

  /** @brief Returns the original platform URI or path reported by the picker or camera. */
  std::string GetSourceUri() const;

  /** @brief Returns the local readable cache file path, or empty string if released/unavailable. */
  std::string GetLocalPath() const;

  /** @brief Returns the display file name of this asset. */
  std::string GetFileName() const;

  /** @brief Returns the MIME type of this asset (for example, "image/jpeg" or "video/mp4"). */
  std::string GetMimeType() const;

  /** @brief Returns the byte size of the local cached copy, or 0 if unknown. */
  int64_t GetByteSize() const;

  /** @brief Returns the media pixel dimensions (width x height), or Size{0, 0} if unknown. */
  Size GetPixelSize() const;

  /** @brief Returns the video duration in seconds, or 0.0 for still images or unknown durations. */
  double GetDuration() const;

  /**
   * @brief Returns the local cached path of the paired video for Live Photo / Moving Photo assets.
   * @return Local file path of the paired video, or std::nullopt if this asset has no paired video.
   */
  std::optional<std::string> GetPairedVideoLocalPath() const;

  /**
   * @brief Asynchronously decodes a scaled thumbnail Image for this asset without blocking the UI thread.
   *
   * Generates a downscaled thumbnail (or first keyframe for videos) fitting within
   * @p max_dimension_px on its longer edge, then invokes @p callback once on the
   * main thread with `(true, image)` on success or `(false, nullptr)` on failure.
   *
   * @param max_dimension_px Maximum width or height in pixels; values <= 0 default to 256.
   * @param callback Completion callback receiving success flag and thumbnail Image (or nullptr).
   */
  void LoadThumbnail(int max_dimension_px,
                     std::function<void(bool, std::shared_ptr<Image>)> callback) const;

  /**
   * @brief Deletes the local cached copy (and any paired video copy) managed by this asset.
   *
   * @return true if a cached file was deleted; false if already released, absent, or deletion failed.
   */
  bool ReleaseLocalCopy();

 private:
  class Impl;
  explicit MediaAsset(std::unique_ptr<Impl> impl);
  friend class MediaPicker;
  friend struct detail::MediaPickerAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Immutable snapshot of a MediaPicker::PickMedia() operation (IdTypeTag = 47).
 */
class MediaPickSession {
 public:
  ~MediaPickSession();
  MediaPickSession(const MediaPickSession&) = delete;
  MediaPickSession& operator=(const MediaPickSession&) = delete;
  MediaPickSession(MediaPickSession&&) = delete;
  MediaPickSession& operator=(MediaPickSession&&) = delete;

  /** @brief Returns the outcome status of the pick operation. */
  MediaPickStatus GetStatus() const;

  /** @brief Returns a diagnostic error message when GetStatus() is Failed or PermissionDenied, or empty string otherwise. */
  std::string GetErrorMessage() const;

  /** @brief Returns the picked media assets in user-selected order; empty unless GetStatus() == MediaPickStatus::Ok. */
  std::vector<std::shared_ptr<MediaAsset>> GetAssets() const;

 private:
  class Impl;
  explicit MediaPickSession(std::unique_ptr<Impl> impl);
  friend class MediaPicker;
  friend struct detail::MediaPickerAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Outcome of a MediaPicker::CaptureFromCamera() operation.
 */
struct CameraCaptureResult {
  /** Outcome status of the camera capture. */
  MediaPickStatus status = MediaPickStatus::Ok;
  /** Captured media asset when status is Ok; nullptr otherwise. */
  std::shared_ptr<MediaAsset> asset;
  /** Diagnostic error message on failure or permission denial; empty otherwise. */
  std::string error_message;
};

/**
 * @brief Zero-gallery-permission system photo/video picker and system camera capture manager.
 *
 * Uses each operating system's out-of-process security picker for gallery selection so
 * mobile apps never need to request broad photo library read permissions
 * (`READ_MEDIA_IMAGES`, `NSPhotoLibraryUsageDescription`, or OpenHarmony restricted ACL
 * `ohos.permission.READ_IMAGEVIDEO`). Selected and captured media are streamed in 64 KB
 * chunks into the app cache directory so 100 MB+ videos do not spike memory usage.
 *
 * @code
 * auto& picker = nativeapi::MediaPicker::GetInstance();
 * if (nativeapi::MediaPicker::IsSupported()) {
 *   nativeapi::MediaPickOptions options;
 *   options.filter = nativeapi::MediaFilter::Images;
 *   options.max_selection = 3;
 *   picker.PickMedia(options, [](std::shared_ptr<nativeapi::MediaPickSession> session) {
 *     if (session && session->GetStatus() == nativeapi::MediaPickStatus::Ok) {
 *       for (const auto& asset : session->GetAssets()) {
 *         asset->ReleaseLocalCopy();
 *       }
 *     }
 *   });
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Gallery picking via NSOpenPanel (filtered by media extensions) with ImageIO/AVAsset metadata and thumbnails; IsCameraSupported() returns false
 * - Windows: ✅ Gallery picking via native FileDialog (filtered by media extensions) with WIC/Media Foundation metadata and thumbnails; IsCameraSupported() returns false
 * - Linux: ✅ Gallery picking via GTK FileDialog (filtered by media extensions) with GDK-Pixbuf/header metadata and thumbnails; IsCameraSupported() returns false
 * - Android: ✅ Android Photo Picker (ACTION_PICK_IMAGES on API 33+/R-ext, zero storage permissions) with SAF fallback, plus MediaStore camera capture via FileProvider
 * - iOS: ✅ PHPickerViewController (zero NSPhotoLibraryUsageDescription) with Live Photo paired video extraction, plus UIImagePickerController camera capture (requires NSCameraUsageDescription)
 * - OpenHarmony: ✅ Zero-ACL PhotoViewPicker (@ohos.file.photoAccessHelper) and system cameraPicker.pick (@ohos.multimedia.cameraPicker) with 64 KB @ohos.file.fs streaming copy
 */
class MediaPicker {
 public:
  /** @brief Returns the process-wide MediaPicker singleton. */
  static MediaPicker& GetInstance();

  /**
   * @brief Checks whether system media gallery picking is supported on this platform.
   * @return true on macOS, Windows, Linux, Android, iOS, and OpenHarmony (when host is initialized);
   *         false on WASI or unavailable hosts.
   */
  static bool IsSupported();

  /**
   * @brief Checks whether system camera capture is supported on the current platform and device.
   * @return true on mobile platforms with camera hardware/picker support; false on desktop and WASI.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always returns false
   * - Windows: ❌ Not applicable - Always returns false
   * - Linux: ❌ Not applicable - Always returns false
   * - Android: ✅ Checks PackageManager.FEATURE_CAMERA_ANY
   * - iOS: ✅ Checks UIImagePickerController camera source availability
   * - OpenHarmony: ✅ Checks @ohos.multimedia.cameraPicker availability
   */
  static bool IsCameraSupported();

  virtual ~MediaPicker();
  MediaPicker(const MediaPicker&) = delete;
  MediaPicker& operator=(const MediaPicker&) = delete;
  MediaPicker(MediaPicker&&) = delete;
  MediaPicker& operator=(MediaPicker&&) = delete;

  /**
   * @brief Asynchronously opens the system media gallery picker without requesting broad photo permissions.
   *
   * Selected items are streamed in 64 KB chunks into the application cache directory on a
   * worker thread and delivered once on the main thread via @p callback.
   *
   * @param options Picker filter, selection limit, Live Photo, and optional image downscaling settings.
   * @param callback Completion callback receiving a non-null MediaPickSession snapshot.
   */
  void PickMedia(const MediaPickOptions& options,
                 std::function<void(std::shared_ptr<MediaPickSession>)> callback);

  /**
   * @brief Asynchronously opens the system camera UI to capture a photo or video.
   *
   * Delivers the captured asset (or status) once on the main thread via @p callback.
   * On platforms where IsCameraSupported() is false, completes immediately with
   * MediaPickStatus::Unsupported.
   *
   * @param options Capture media type (Image or Video), preferred camera lens, duration limit, and quality.
   * @param callback Completion callback receiving a CameraCaptureResult.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Completes with MediaPickStatus::Unsupported
   * - Windows: ❌ Not supported - Completes with MediaPickStatus::Unsupported
   * - Linux: ❌ Not supported - Completes with MediaPickStatus::Unsupported
   * - Android: ✅ Launches ACTION_IMAGE_CAPTURE / ACTION_VIDEO_CAPTURE with FileProvider output URI
   * - iOS: ✅ Launches UIImagePickerController in Camera mode (requires NSCameraUsageDescription)
   * - OpenHarmony: ✅ Launches @ohos.multimedia.cameraPicker.pick() (zero camera permission prompt)
   */
  void CaptureFromCamera(const CameraCaptureOptions& options,
                         std::function<void(const CameraCaptureResult&)> callback);

 private:
  MediaPicker();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
