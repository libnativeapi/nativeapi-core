#include "../../media_picker.h"
#include "../../media_picker_internal.h"

namespace nativeapi {

class MediaPicker::Impl {};

MediaPicker::MediaPicker() : pimpl_(std::make_unique<Impl>()) {}

MediaPicker::~MediaPicker() = default;

MediaPicker& MediaPicker::GetInstance() {
  static MediaPicker instance;
  return instance;
}

bool MediaPicker::IsSupported() {
  return false;
}

bool MediaPicker::IsCameraSupported() {
  return false;
}

void MediaPicker::PickMedia(const MediaPickOptions& /*options*/,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));
  once.Complete(detail::MediaPickerAccess::CreateSession(
      MediaPickStatus::Unsupported, {}, "MediaPicker is not supported on WASI"));
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& /*options*/,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));
  once.Complete(CameraCaptureResult{
      MediaPickStatus::Unsupported, nullptr, "MediaPicker camera capture is not supported on WASI"});
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& /*data*/,
                                                  int /*max_dimension_px*/) {
  return nullptr;
}

}  // namespace detail
}  // namespace nativeapi
