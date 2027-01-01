#pragma once

// Internal helpers shared by MediaLibrary platform implementations and
// portable host unit tests. Never added to API_HEADERS or the public C ABI.

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "foundation/dispatcher.h"
#include "media_library.h"

namespace nativeapi::detail {

inline constexpr size_t kMediaStreamBufferSize = 64 * 1024;

// Schedules `fn` on the platform main thread via RunOnMainThread(). If the
// platform has no active main-thread dispatch mechanism (e.g. WASI or an
// uninitialized mobile host), invokes `fn` inline so completion callbacks still
// fire exactly once.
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
  if (!RunOnMainThread(run_once)) {
    run_once();
  }
}

// Single-shot completion wrapper guaranteeing main-thread delivery at most once
// and immediate capture release.
class OnceMediaSaveCallback {
 public:
  OnceMediaSaveCallback() = default;
  explicit OnceMediaSaveCallback(std::function<void(const MediaSaveResult&)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  void Complete(MediaSaveResult result) const {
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
        [cb = std::move(cb), result = std::move(result)]() mutable { cb(result); });
  }

  void Complete(MediaSaveStatus status,
                std::string asset_uri = {},
                std::string error_message = {}) const {
    MediaSaveResult res;
    res.status = status;
    res.asset_uri = std::move(asset_uri);
    res.error_message = std::move(error_message);
    Complete(std::move(res));
  }

  bool HasFired() const {
    return !state_ || state_->fired.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(const MediaSaveResult&)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> fired{false};
    std::function<void(const MediaSaveResult&)> callback;
  };

  std::shared_ptr<State> state_;
};

// Sanitizes a user-supplied album/subfolder name into a single safe directory
// component (rejects traversal segments like "." / "..", replaces path
// separators and reserved characters, trims whitespace/trailing dots).
// Returns empty string if no usable component remains.
std::string SanitizeAlbumName(const std::string& album_name);

// Returns a lowercase extension without leading dot (e.g. "png", "jpg", "mp4").
// Falls back to "png" for images and "mp4" for videos when absent/invalid.
std::string InferMediaExtension(const std::string& file_path, bool is_video);

// Infers an IANA MIME type from the file extension (e.g. "image/jpeg", "video/mp4").
std::string InferMimeType(const std::string& file_path, bool is_video);

// Extracts a safe filename stem (without extension) from `file_path`, or
// generates a timestamped stem ("IMG_<ts>" / "VID_<ts>") when empty.
std::string ExtractTitleStem(const std::string& file_path, bool is_video);

// Extracts a safe display filename (`<stem>.<ext>`) from `file_path`.
std::string ExtractDisplayName(const std::string& file_path, bool is_video);

// Percent-encodes an absolute POSIX or Windows path into a `file://` URI.
std::string EncodeFileUri(const std::string& abs_path);

// Decodes a `file://` URI produced by EncodeFileUri back to a local filesystem path.
std::string DecodeFileUriPath(const std::string& file_uri);

// Builds Android MediaStore RELATIVE_PATH ("Pictures[/<album>]" or "Movies[/<album>]").
std::string BuildAndroidRelativePath(bool is_video, const std::string& album_name);

// Maps OpenHarmony photoAccessHelper / file error codes and messages to MediaSaveStatus.
MediaSaveStatus MapOhosErrorToStatus(int32_t code, const std::string& message);

// Parses `XDG_PICTURES_DIR` / `XDG_VIDEOS_DIR` entries from an XDG user-dirs.dirs file.
std::string ParseXdgUserDirsContent(const std::string& content,
                                    const std::string& key,
                                    const std::string& home_dir);

// Checks that `file_path` is a non-empty, NUL-free path to an existing regular
// readable file. Sets `error_message` on failure.
bool ValidateReadableRegularFile(const std::string& file_path, std::string& error_message);

// Resolves a non-existing destination path inside `target_dir`: tries
// `<stem>.<ext>`, then `<stem> (1).<ext>`, `<stem> (2).<ext>`, ...
std::filesystem::path ResolveUniqueDestinationPath(const std::filesystem::path& target_dir,
                                                   const std::string& base_stem,
                                                   const std::string& ext);

// Creates a unique hidden temporary path inside `target_dir` for atomic staging.
std::filesystem::path MakeStagingTempPath(const std::filesystem::path& target_dir,
                                          const std::string& ext);

// Atomically commits a staged temp file `temp_path` into a unique non-clobbering
// destination inside `target_dir` named `<base_stem>[ (N)].<ext>`.
// On failure, removes `temp_path` and populates `error_message`.
bool CommitStagedFileAtomically(const std::filesystem::path& temp_path,
                                const std::filesystem::path& target_dir,
                                const std::string& base_stem,
                                const std::string& ext,
                                std::filesystem::path& out_dest_path,
                                std::string& error_message);

// Synchronous desktop helpers (invoked from worker threads by macOS/Windows/Linux
// implementations, and directly testable in CTest against temporary directories).
MediaSaveResult SaveMediaFileToDesktopDirectory(const std::string& file_path,
                                                const std::string& base_dir,
                                                const std::string& album_name,
                                                bool is_video);

MediaSaveResult SaveMediaImageToDesktopDirectory(const std::shared_ptr<Image>& image,
                                                 const std::string& base_dir,
                                                 const std::string& album_name);

}  // namespace nativeapi::detail
