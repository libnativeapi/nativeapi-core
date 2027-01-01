#include <memory>
#include <string>
#include <utility>

#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"

namespace nativeapi {

class MediaLibrary::Impl {};

MediaLibrary::MediaLibrary() : pimpl_(std::make_unique<Impl>()) {}
MediaLibrary::~MediaLibrary() = default;

bool MediaLibrary::IsSupported() {
  return false;
}

void MediaLibrary::SaveImage(std::shared_ptr<Image> /*image*/,
                             const std::string& /*album_name*/,
                             std::function<void(const MediaSaveResult&)> callback) {
  detail::OnceMediaSaveCallback once(std::move(callback));
  once.Complete(MediaSaveStatus::Unsupported, {}, "MediaLibrary is not supported on WASI");
}

void MediaLibrary::SaveImageFile(const std::string& /*file_path*/,
                                 const std::string& /*album_name*/,
                                 std::function<void(const MediaSaveResult&)> callback) {
  detail::OnceMediaSaveCallback once(std::move(callback));
  once.Complete(MediaSaveStatus::Unsupported, {}, "MediaLibrary is not supported on WASI");
}

void MediaLibrary::SaveVideoFile(const std::string& /*file_path*/,
                                 const std::string& /*album_name*/,
                                 std::function<void(const MediaSaveResult&)> callback) {
  detail::OnceMediaSaveCallback once(std::move(callback));
  once.Complete(MediaSaveStatus::Unsupported, {}, "MediaLibrary is not supported on WASI");
}

}  // namespace nativeapi
