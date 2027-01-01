#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

using detail::OnceMediaSaveCallback;

std::string QueryKnownFolder(REFKNOWNFOLDERID folder_id) {
  PWSTR wide_path = nullptr;
  const HRESULT hr = SHGetKnownFolderPath(folder_id, KF_FLAG_DONT_VERIFY, nullptr, &wide_path);
  if (FAILED(hr) || !wide_path) {
    if (wide_path) {
      CoTaskMemFree(wide_path);
    }
    return {};
  }
  std::string result = WideToUtf8(wide_path);
  CoTaskMemFree(wide_path);
  return result;
}

std::string ResolveWindowsMediaDirectory(bool is_video) {
  std::string dir = QueryKnownFolder(is_video ? FOLDERID_Videos : FOLDERID_Pictures);
  if (!dir.empty()) {
    return dir;
  }
  const std::string profile = QueryKnownFolder(FOLDERID_Profile);
  if (profile.empty()) {
    return {};
  }
  return profile + (is_video ? "\\Videos" : "\\Pictures");
}

}  // namespace

class MediaLibrary::Impl {};

MediaLibrary::MediaLibrary() : pimpl_(std::make_unique<Impl>()) {}
MediaLibrary::~MediaLibrary() = default;

bool MediaLibrary::IsSupported() {
  return true;
}

void MediaLibrary::SaveImage(std::shared_ptr<Image> image,
                             const std::string& album_name,
                             std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  if (!image) {
    once.Complete(MediaSaveStatus::IoError, {}, "Image is null");
    return;
  }
  // Prime the Windows main-thread dispatch window if called on the main thread
  // so the worker thread can marshal completion back to it.
  (void)IsMainThread();
  std::thread([image = std::move(image), album_name, once]() {
    const std::string base_dir = ResolveWindowsMediaDirectory(/*is_video=*/false);
    once.Complete(detail::SaveMediaImageToDesktopDirectory(image, base_dir, album_name));
  }).detach();
}

void MediaLibrary::SaveImageFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  (void)IsMainThread();
  std::thread([file_path, album_name, once]() {
    const std::string base_dir = ResolveWindowsMediaDirectory(/*is_video=*/false);
    once.Complete(
        detail::SaveMediaFileToDesktopDirectory(file_path, base_dir, album_name, /*is_video=*/false));
  }).detach();
}

void MediaLibrary::SaveVideoFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  (void)IsMainThread();
  std::thread([file_path, album_name, once]() {
    const std::string base_dir = ResolveWindowsMediaDirectory(/*is_video=*/true);
    once.Complete(
        detail::SaveMediaFileToDesktopDirectory(file_path, base_dir, album_name, /*is_video=*/true));
  }).detach();
}

}  // namespace nativeapi
