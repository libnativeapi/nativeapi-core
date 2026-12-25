#pragma once

// Internal helpers shared by MediaPicker platform implementations and portable
// host unit tests. Never added to API_HEADERS or the public C ABI.

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "foundation/dispatcher.h"
#include "media_picker.h"

namespace nativeapi::detail {

struct MediaAssetData {
  MediaType media_type = MediaType::Unknown;
  std::string source_uri;
  std::string local_path;
  std::string file_name;
  std::string mime_type;
  int64_t byte_size = 0;
  Size pixel_size{0.0, 0.0};
  double duration = 0.0;
  std::optional<std::string> paired_video_local_path;
  bool owns_local_copy = true;
};

using MediaThumbnailLoader =
    std::function<std::shared_ptr<Image>(const MediaAssetData& data, int max_dimension_px)>;

struct MediaPickerAccess {
  static std::shared_ptr<MediaAsset> CreateAsset(MediaAssetData data,
                                                 MediaThumbnailLoader thumbnail_loader = nullptr);

  static std::shared_ptr<MediaPickSession> CreateSession(
      MediaPickStatus status,
      std::vector<std::shared_ptr<MediaAsset>> assets = {},
      std::string error_message = {});
};

// Implemented once per platform in core/src/platform/<os>/media_picker_<os>.{cpp,mm}.
// Runs on a worker thread (never blocks the UI thread).
std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px);

// Schedules `fn` on the platform main thread via RunOnMainThread(). If the
// platform has no active main-thread dispatch mechanism (e.g. WASI or tests
// without a run loop), invokes `fn` inline so completion callbacks still fire
// exactly once.
inline void DeliverMediaCallbackOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  auto shared_fn = std::make_shared<std::function<void()>>(std::move(fn));
  auto fired = std::make_shared<std::atomic<bool>>(false);
  auto run_once = [shared_fn, fired]() {
    if (fired->exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto local = std::move(*shared_fn);
    if (local) {
      local();
    }
  };
  if (!IsMainThreadDispatchSupported() || !RunOnMainThread(run_once)) {
    run_once();
  }
}

// Wraps a callback taking Args... so that even if a native delegate fires more
// than once, the underlying user callback is delivered at most once on the
// main thread and its captures are released immediately afterward.
template <typename... Args>
class OnceMediaCallback {
 public:
  OnceMediaCallback() = default;
  explicit OnceMediaCallback(std::function<void(Args...)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  void Complete(Args... args) const {
    if (!state_) {
      return;
    }
    if (state_->fired.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (!cb) {
      return;
    }
    DeliverMediaCallbackOnMainThread(
        [cb = std::move(cb), tup = std::make_tuple(std::move(args)...)]() mutable {
          std::apply(cb, std::move(tup));
        });
  }

  bool HasFired() const {
    return !state_ || state_->fired.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(Args...)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> fired{false};
    std::function<void(Args...)> callback;
  };

  std::shared_ptr<State> state_;
};

// Portable media metadata, extension, MIME, and cache-path utilities.
std::string InferMediaMimeType(const std::string& name_or_path);
MediaType InferMediaTypeFromMimeOrName(const std::string& mime_type,
                                       const std::string& file_name);
std::vector<std::string> GetMediaExtensionsForFilter(MediaFilter filter);
double ClampImageQuality(double quality);
int NormalizeThumbnailMaxDimension(int max_dimension_px);
std::string ResolveMediaCacheRoot();
std::string GenerateMediaCacheFilePath(const std::string& cache_root,
                                       const std::string& display_name,
                                       const std::string& fallback_extension = {});

// Lightweight header-only image pixel dimension parser (PNG, JPEG, GIF, WebP, BMP)
// that never decodes the full image bitmap into RAM.
Size ProbeImagePixelSizeFromFile(const std::string& path);

// Computes scaled target dimensions preserving aspect ratio so the longer edge
// is at most `max_dimension_px` (never upscales).
Size ComputeScaledDimensions(Size original, int max_dimension_px);

// Returns true if the file existed and was removed.
bool RemoveMediaCacheFile(const std::string& path);

// Extracts an embedded MP4 trailer from a JPEG Motion Photo / Moving Photo into
// `dst_video_path` using 64 KB chunked streaming (zero restricted photo permissions).
bool ExtractEmbeddedMotionPhotoVideo(const std::string& image_path,
                                     const std::string& dst_video_path);

}  // namespace nativeapi::detail
