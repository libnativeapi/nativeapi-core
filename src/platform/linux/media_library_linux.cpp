#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"

namespace nativeapi {
namespace {

using detail::OnceMediaSaveCallback;

std::string TrimTrailingSlashes(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

std::string ResolveHomeDirectory() {
  if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
    return TrimTrailingSlashes(std::string(home));
  }
  if (struct passwd* pw = getpwuid(getuid()); pw && pw->pw_dir && pw->pw_dir[0] == '/') {
    return TrimTrailingSlashes(std::string(pw->pw_dir));
  }
  return {};
}

std::string ResolveConfigHome(const std::string& home) {
  if (const char* config_home = std::getenv("XDG_CONFIG_HOME");
      config_home && config_home[0] == '/') {
    return TrimTrailingSlashes(std::string(config_home));
  }
  if (home.empty()) {
    return {};
  }
  return home + "/.config";
}

std::string ResolveLinuxMediaDirectory(bool is_video) {
  const char* env_key = is_video ? "XDG_VIDEOS_DIR" : "XDG_PICTURES_DIR";
  if (const char* env_val = std::getenv(env_key); env_val && env_val[0] == '/') {
    return TrimTrailingSlashes(std::string(env_val));
  }

  const std::string home = ResolveHomeDirectory();
  const std::string config_home = ResolveConfigHome(home);
  if (!config_home.empty()) {
    std::ifstream file(config_home + "/user-dirs.dirs");
    if (file.is_open()) {
      std::ostringstream ss;
      ss << file.rdbuf();
      const std::string parsed = detail::ParseXdgUserDirsContent(ss.str(), env_key, home);
      if (!parsed.empty()) {
        return parsed;
      }
    }
  }

  if (home.empty()) {
    return {};
  }
  return home + (is_video ? "/Videos" : "/Pictures");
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
  std::thread([image = std::move(image), album_name, once]() {
    const std::string base_dir = ResolveLinuxMediaDirectory(/*is_video=*/false);
    once.Complete(detail::SaveMediaImageToDesktopDirectory(image, base_dir, album_name));
  }).detach();
}

void MediaLibrary::SaveImageFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  std::thread([file_path, album_name, once]() {
    const std::string base_dir = ResolveLinuxMediaDirectory(/*is_video=*/false);
    once.Complete(
        detail::SaveMediaFileToDesktopDirectory(file_path, base_dir, album_name, /*is_video=*/false));
  }).detach();
}

void MediaLibrary::SaveVideoFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  std::thread([file_path, album_name, once]() {
    const std::string base_dir = ResolveLinuxMediaDirectory(/*is_video=*/true);
    once.Complete(
        detail::SaveMediaFileToDesktopDirectory(file_path, base_dir, album_name, /*is_video=*/true));
  }).detach();
}

}  // namespace nativeapi
