#include <multimedia/image_framework/image/image_packer_native.h>
#include <multimedia/image_framework/image/image_source_native.h>
#include <multimedia/image_framework/image/pixelmap_native.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../shared/file_io_common.h"
#include "ohos_image.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_uri_stream.h"

namespace nativeapi {
namespace {

bool SetNamed(napi_env env, napi_value obj, const char* name, napi_value val) {
  return obj && val && napi_set_named_property(env, obj, name, val) == napi_ok;
}

bool LoadPhotoPickerModule(napi_env env, napi_value& module_out, napi_value& ctor_out) {
  module_out = nullptr;
  ctor_out = nullptr;
  static constexpr const char* kModules[] = {
      "@ohos.file.photoAccessHelper",
      "@ohos.file.picker",
  };
  for (const char* mod_name : kModules) {
    napi_value mod = nullptr;
    napi_value ctor = nullptr;
    napi_valuetype type = napi_undefined;
    if (ohos::js::Module(env, mod_name, mod) &&
        ohos::js::Property(env, mod, "PhotoViewPicker", ctor) &&
        napi_typeof(env, ctor, &type) == napi_ok && type == napi_function) {
      module_out = mod;
      ctor_out = ctor;
      return true;
    }
  }
  return false;
}

Size ProbeOhosImagePixelSize(const std::string& local_path) {
  if (local_path.empty()) {
    return {0.0, 0.0};
  }
  OH_ImageSourceNative* source = nullptr;
  std::string mutable_path = local_path;
  if (OH_ImageSourceNative_CreateFromUri(mutable_path.data(), mutable_path.size(), &source) ==
          IMAGE_SUCCESS &&
      source) {
    OH_ImageSource_Info* info = nullptr;
    if (OH_ImageSourceInfo_Create(&info) == IMAGE_SUCCESS && info) {
      uint32_t w = 0;
      uint32_t h = 0;
      if (OH_ImageSourceNative_GetImageInfo(source, 0, info) == IMAGE_SUCCESS &&
          OH_ImageSourceInfo_GetWidth(info, &w) == IMAGE_SUCCESS &&
          OH_ImageSourceInfo_GetHeight(info, &h) == IMAGE_SUCCESS && w > 0 && h > 0) {
        OH_ImageSourceInfo_Release(info);
        OH_ImageSourceNative_Release(source);
        return {static_cast<double>(w), static_cast<double>(h)};
      }
      OH_ImageSourceInfo_Release(info);
    }
    OH_ImageSourceNative_Release(source);
  }
  return detail::ProbeImagePixelSizeFromFile(local_path);
}

bool DownscaleOhosImage(const std::string& path,
                        int max_dimension_px,
                        double quality,
                        const std::string& mime_type,
                        Size& out_size) {
  const Size orig = ProbeOhosImagePixelSize(path);
  if (orig.width <= 0.0 || orig.height <= 0.0 ||
      std::max(orig.width, orig.height) <= static_cast<double>(max_dimension_px)) {
    return false;
  }
  const Size target = detail::ComputeScaledDimensions(orig, max_dimension_px);
  OH_ImageSourceNative* source = nullptr;
  std::string mutable_path = path;
  if (OH_ImageSourceNative_CreateFromUri(mutable_path.data(), mutable_path.size(), &source) !=
          IMAGE_SUCCESS ||
      !source) {
    return false;
  }

  OH_DecodingOptions* decode_opts = nullptr;
  OH_PixelmapNative* pixelmap = nullptr;
  Image_Size desired{static_cast<uint32_t>(std::max(1.0, target.width)),
                     static_cast<uint32_t>(std::max(1.0, target.height))};
  if (OH_DecodingOptions_Create(&decode_opts) == IMAGE_SUCCESS && decode_opts) {
    (void)OH_DecodingOptions_SetDesiredSize(decode_opts, &desired);
    (void)OH_ImageSourceNative_CreatePixelmap(source, decode_opts, &pixelmap);
    OH_DecodingOptions_Release(decode_opts);
  }
  // Release image source before writing/renaming so the original file handle is closed.
  OH_ImageSourceNative_Release(source);

  if (!pixelmap) {
    return false;
  }

  bool ok = false;
  const std::string tmp_path = path + ".tmp";
  OH_ImagePackerNative* packer = nullptr;
  OH_PackingOptions* pack_opts = nullptr;
  if (OH_ImagePackerNative_Create(&packer) == IMAGE_SUCCESS && packer &&
      OH_PackingOptions_Create(&pack_opts) == IMAGE_SUCCESS && pack_opts) {
    std::string out_mime = (mime_type == "image/png") ? "image/png" : "image/jpeg";
    Image_MimeType mime_struct{out_mime.data(), out_mime.size()};
    const uint32_t q_val = static_cast<uint32_t>(
        std::clamp(static_cast<int>(detail::ClampImageQuality(quality) * 100.0 + 0.5), 1, 100));
    if (OH_PackingOptions_SetMimeType(pack_opts, &mime_struct) == IMAGE_SUCCESS &&
        OH_PackingOptions_SetQuality(pack_opts, q_val) == IMAGE_SUCCESS) {
      int fd = ::open(tmp_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
      if (fd >= 0) {
        const bool packed =
            (OH_ImagePackerNative_PackToFileFromPixelmap(packer, pack_opts, pixelmap, fd) ==
             IMAGE_SUCCESS);
        const int close_rc = ::close(fd);
        if (packed && close_rc == 0) {
          std::error_code ec;
          std::filesystem::rename(std::filesystem::u8path(tmp_path), std::filesystem::u8path(path),
                                  ec);
          if (!ec) {
            ok = true;
            out_size = {static_cast<double>(desired.width), static_cast<double>(desired.height)};
          }
        }
        if (!ok) {
          detail::RemoveMediaCacheFile(tmp_path);
        }
      }
    }
  }
  if (pack_opts) OH_PackingOptions_Release(pack_opts);
  if (packer) OH_ImagePackerNative_Release(packer);
  OH_PixelmapNative_Release(pixelmap);
  return ok;
}

std::shared_ptr<MediaAsset> StreamOhosUriToCache(const std::string& uri,
                                                 const std::string& cache_root,
                                                 int max_dimension_px,
                                                 double image_quality,
                                                 bool include_live_photo,
                                                 MediaType hint_type) {
  if (uri.empty()) {
    return nullptr;
  }
  const std::string file_name = file_io::ExtractDisplayName(uri);
  const std::string mime_type = detail::InferMediaMimeType(file_name);
  MediaType media_type = hint_type;
  if (media_type == MediaType::Unknown) {
    media_type = detail::InferMediaTypeFromMimeOrName(mime_type, file_name);
  }
  const std::string fallback_ext = (media_type == MediaType::Video) ? ".mp4" : ".jpg";
  const std::string dst_path =
      detail::GenerateMediaCacheFilePath(cache_root, file_name, fallback_ext);
  if (dst_path.empty()) {
    return nullptr;
  }

  int64_t written = 0;
  bool copied = false;
  if (ohos::IsVirtualDocumentUri(uri)) {
    int dup_fd = -1;
    if (ohos::OpenUriAsDupFd(uri, false, dup_fd)) {
      copied = (file_io::StreamCopyPosixFdToPath(dup_fd, dst_path, &written) ==
                FileReadTextStatus::Ok);
      ::close(dup_fd);
    }
  } else {
    copied = (file_io::StreamCopyPosixFile(uri, dst_path, &written) == FileReadTextStatus::Ok);
  }
  if (!copied) {
    return nullptr;
  }

  std::optional<std::string> paired_video_path;
  if (media_type == MediaType::Image && include_live_photo) {
    const std::string video_dst =
        detail::GenerateMediaCacheFilePath(cache_root, file_name + "_live.mp4", ".mp4");
    if (!video_dst.empty() && detail::ExtractEmbeddedMotionPhotoVideo(dst_path, video_dst)) {
      paired_video_path = video_dst;
      media_type = MediaType::LivePhoto;
    }
  }

  Size px{0.0, 0.0};
  if (media_type == MediaType::Image || media_type == MediaType::LivePhoto) {
    if (max_dimension_px > 0 &&
        DownscaleOhosImage(dst_path, max_dimension_px, image_quality, mime_type, px)) {
      written = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_path));
    } else {
      px = ProbeOhosImagePixelSize(dst_path);
    }
  }

  detail::MediaAssetData data;
  data.media_type = media_type;
  data.source_uri = uri;
  data.local_path = dst_path;
  data.file_name = file_name;
  data.mime_type = mime_type;
  data.byte_size = written;
  data.pixel_size = px;
  data.duration = 0.0;
  data.paired_video_local_path = std::move(paired_video_path);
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
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value) {
    napi_value mod = nullptr;
    napi_value ctor = nullptr;
    supported = LoadPhotoPickerModule(env, mod, ctor);
  });
  return supported;
}

bool MediaPicker::IsCameraSupported() {
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value) {
    napi_value mod = nullptr;
    napi_value pick_fn = nullptr;
    napi_valuetype type = napi_undefined;
    supported = ohos::js::Module(env, "@ohos.multimedia.cameraPicker", mod) &&
                ohos::js::Property(env, mod, "pick", pick_fn) &&
                napi_typeof(env, pick_fn, &type) == napi_ok && type == napi_function;
  });
  return supported;
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

  auto launch = [options, once]() {
    bool submitted = false;
    ohos::WithContext([&](napi_env env, napi_value) {
      napi_value mod = nullptr;
      napi_value ctor = nullptr;
      if (!LoadPhotoPickerModule(env, mod, ctor)) {
        return;
      }

      napi_value picker_obj = nullptr;
      if (napi_new_instance(env, ctor, 0, nullptr, &picker_obj) != napi_ok || !picker_obj) {
        ohos::js::ClearException(env);
        return;
      }

      napi_value select_opts = nullptr;
      if (napi_create_object(env, &select_opts) != napi_ok || !select_opts) {
        ohos::js::ClearException(env);
        return;
      }

      // Resolve PhotoViewMIMETypes enum values (zero restricted ACL permission).
      napi_value mime_enum = nullptr;
      napi_value mime_val = nullptr;
      (void)ohos::js::Property(env, mod, "PhotoViewMIMETypes", mime_enum);
      if (options.filter == MediaFilter::Images) {
        if (!mime_enum || !ohos::js::Property(env, mime_enum, "IMAGE_TYPE", mime_val) ||
            !mime_val) {
          mime_val = ohos::js::CreateString(env, "image/*");
        }
      } else if (options.filter == MediaFilter::Videos) {
        if (!mime_enum || !ohos::js::Property(env, mime_enum, "VIDEO_TYPE", mime_val) ||
            !mime_val) {
          mime_val = ohos::js::CreateString(env, "video/*");
        }
      } else {
        if (!mime_enum || !ohos::js::Property(env, mime_enum, "IMAGE_VIDEO_TYPE", mime_val) ||
            !mime_val) {
          mime_val = ohos::js::CreateString(env, "*/*");
        }
      }
      SetNamed(env, select_opts, "MIMEType", mime_val);

      const int max_select = (options.max_selection <= 0) ? 500 : options.max_selection;
      SetNamed(env, select_opts, "maxSelectNumber",
               ohos::js::Number(env, static_cast<double>(max_select)));

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, picker_obj, "select", {select_opts}, promise) ||
          !ohos::js::IsPromise(env, promise)) {
        return;
      }

      submitted = ohos::AttachPromiseCallbacks(
          env, promise,
          [options, once](napi_env cb_env, napi_value result_obj) {
            napi_value uris_val = nullptr;
            bool is_array = false;
            uint32_t length = 0;
            if (!result_obj || !ohos::js::Property(cb_env, result_obj, "photoUris", uris_val) ||
                !uris_val || napi_is_array(cb_env, uris_val, &is_array) != napi_ok || !is_array ||
                napi_get_array_length(cb_env, uris_val, &length) != napi_ok || length == 0) {
              once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
              return;
            }

            std::vector<std::string> uris;
            uris.reserve(length);
            for (uint32_t i = 0; i < length; ++i) {
              napi_value elem = nullptr;
              if (napi_get_element(cb_env, uris_val, i, &elem) == napi_ok && elem) {
                std::string uri = ohos::js::String(cb_env, elem);
                if (!uri.empty()) {
                  uris.push_back(std::move(uri));
                }
              }
            }
            if (uris.empty()) {
              once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
              return;
            }
            if (options.max_selection > 0 &&
                uris.size() > static_cast<size_t>(options.max_selection)) {
              uris.resize(static_cast<size_t>(options.max_selection));
            }

            const std::string cache_root = detail::ResolveMediaCacheRoot();
            std::thread([uris = std::move(uris), options, cache_root, once]() {
              std::vector<std::shared_ptr<MediaAsset>> assets;
              assets.reserve(uris.size());
              for (const auto& uri : uris) {
                auto asset = StreamOhosUriToCache(uri, cache_root, options.max_dimension_px,
                                                  options.image_quality, options.include_live_photo,
                                                  MediaType::Unknown);
                if (asset) {
                  assets.push_back(std::move(asset));
                }
              }
              if (assets.empty()) {
                once.Complete(detail::MediaPickerAccess::CreateSession(
                    MediaPickStatus::Failed, {}, "Failed to stream selected OHOS media to cache"));
                return;
              }
              once.Complete(
                  detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
            }).detach();
          },
          [once](napi_env cb_env, napi_value err) {
            int32_t code = 0;
            const bool has_code = ohos::js::ErrorCode(cb_env, err, code);
            const std::string msg = ohos::js::ErrorMessage(cb_env, err);
            if (has_code && code == -1) {
              once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
            } else {
              once.Complete(detail::MediaPickerAccess::CreateSession(
                  MediaPickStatus::Failed, {},
                  "PhotoViewPicker failed (" + std::to_string(code) + "): " + msg));
            }
          },
          [once]() {
            once.Complete(detail::MediaPickerAccess::CreateSession(
                MediaPickStatus::Cancelled, {}, "OHOS UIAbility context was detached"));
          });
    });

    if (!submitted) {
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {},
          "Cannot start OHOS PhotoViewPicker: missing AbilityContext or module unavailable"));
    }
  };

  if (IsMainThread()) {
    launch();
  } else if (!ohos::Post(std::move(launch))) {
    once.Complete(detail::MediaPickerAccess::CreateSession(
        MediaPickStatus::Failed, {}, "OHOS ArkTS runtime is not initialized"));
  }
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& options,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));

  auto launch = [options, once]() {
    bool submitted = false;
    ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value picker_mod = nullptr;
      if (!ohos::js::Module(env, "@ohos.multimedia.cameraPicker", picker_mod) || !picker_mod) {
        return;
      }

      const bool is_video = (options.capture_type == MediaType::Video);
      napi_value media_type_enum = nullptr;
      napi_value media_type_val = nullptr;
      (void)ohos::js::Property(env, picker_mod, "PickerMediaType", media_type_enum);
      if (is_video) {
        if (!media_type_enum ||
            !ohos::js::Property(env, media_type_enum, "VIDEO", media_type_val) ||
            !media_type_val) {
          media_type_val = ohos::js::CreateString(env, "video");
        }
      } else {
        if (!media_type_enum ||
            !ohos::js::Property(env, media_type_enum, "PHOTO", media_type_val) ||
            !media_type_val) {
          media_type_val = ohos::js::CreateString(env, "photo");
        }
      }

      napi_value media_types_arr = nullptr;
      if (napi_create_array_with_length(env, 1, &media_types_arr) != napi_ok ||
          !media_types_arr ||
          napi_set_element(env, media_types_arr, 0, media_type_val) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }

      napi_value profile = nullptr;
      if (napi_create_object(env, &profile) != napi_ok || !profile) {
        ohos::js::ClearException(env);
        return;
      }

      // CAMERA_POSITION_BACK = 1, CAMERA_POSITION_FRONT = 2.
      int32_t cam_pos = (options.preferred_camera == CameraDevice::Front) ? 2 : 1;
      napi_value camera_mod = nullptr;
      napi_value pos_enum = nullptr;
      if (ohos::js::Module(env, "@ohos.multimedia.camera", camera_mod) &&
          ohos::js::Property(env, camera_mod, "CameraPosition", pos_enum) && pos_enum) {
        (void)ohos::js::Int32Property(
            env, pos_enum,
            (options.preferred_camera == CameraDevice::Front) ? "CAMERA_POSITION_FRONT"
                                                              : "CAMERA_POSITION_BACK",
            cam_pos);
      }
      SetNamed(env, profile, "cameraPosition", ohos::js::Number(env, static_cast<double>(cam_pos)));
      if (is_video && options.max_video_duration_seconds > 0.0) {
        SetNamed(env, profile, "videoDuration",
                 ohos::js::Number(env, options.max_video_duration_seconds));
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, picker_mod, "pick", {context, media_types_arr, profile}, promise) ||
          !ohos::js::IsPromise(env, promise)) {
        return;
      }

      submitted = ohos::AttachPromiseCallbacks(
          env, promise,
          [options, is_video, once](napi_env cb_env, napi_value result_obj) {
            int32_t result_code = -1;
            if (!result_obj || !ohos::js::Int32Property(cb_env, result_obj, "resultCode", result_code) ||
                result_code != 0) {
              once.Complete(CameraCaptureResult{MediaPickStatus::Cancelled, nullptr, {}});
              return;
            }
            const std::string result_uri = ohos::js::StringProperty(cb_env, result_obj, "resultUri");
            if (result_uri.empty()) {
              once.Complete(CameraCaptureResult{MediaPickStatus::Cancelled, nullptr, {}});
              return;
            }

            const std::string cache_root = detail::ResolveMediaCacheRoot();
            const MediaType hint = is_video ? MediaType::Video : MediaType::Image;
            std::thread([result_uri, cache_root, options, hint, once]() {
              auto asset = StreamOhosUriToCache(result_uri, cache_root, 0, options.image_quality,
                                                false, hint);
              if (!asset) {
                once.Complete(CameraCaptureResult{
                    MediaPickStatus::Failed, nullptr, "Failed to stream OHOS camera capture to cache"});
                return;
              }
              once.Complete(CameraCaptureResult{MediaPickStatus::Ok, std::move(asset), {}});
            }).detach();
          },
          [once](napi_env cb_env, napi_value err) {
            int32_t code = 0;
            const bool has_code = ohos::js::ErrorCode(cb_env, err, code);
            const std::string msg = ohos::js::ErrorMessage(cb_env, err);
            if (has_code && code == -1) {
              once.Complete(CameraCaptureResult{MediaPickStatus::Cancelled, nullptr, {}});
            } else {
              once.Complete(CameraCaptureResult{
                  MediaPickStatus::Failed, nullptr,
                  "cameraPicker.pick failed (" + std::to_string(code) + "): " + msg});
            }
          },
          [once]() {
            once.Complete(CameraCaptureResult{
                MediaPickStatus::Cancelled, nullptr, "OHOS UIAbility context was detached"});
          });
    });

    if (!submitted) {
      once.Complete(CameraCaptureResult{
          MediaPickStatus::Unsupported, nullptr,
          "OHOS cameraPicker is unavailable or AbilityContext is not attached"});
    }
  };

  if (IsMainThread()) {
    launch();
  } else if (!ohos::Post(std::move(launch))) {
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "OHOS ArkTS runtime is not initialized"});
  }
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px) {
  if (data.local_path.empty() || data.media_type == MediaType::Video) {
    return nullptr;
  }
  const Size orig = ProbeOhosImagePixelSize(data.local_path);
  const Size target = ComputeScaledDimensions(orig, max_dimension_px);
  OH_ImageSourceNative* source = nullptr;
  std::string mutable_path = data.local_path;
  if (OH_ImageSourceNative_CreateFromUri(mutable_path.data(), mutable_path.size(), &source) ==
          IMAGE_SUCCESS &&
      source) {
    OH_DecodingOptions* decode_opts = nullptr;
    OH_PixelmapNative* pixelmap = nullptr;
    std::shared_ptr<Image> img;
    if (OH_DecodingOptions_Create(&decode_opts) == IMAGE_SUCCESS && decode_opts) {
      if (target.width > 0.0 && target.height > 0.0) {
        Image_Size desired{static_cast<uint32_t>(std::max(1.0, target.width)),
                           static_cast<uint32_t>(std::max(1.0, target.height))};
        (void)OH_DecodingOptions_SetDesiredSize(decode_opts, &desired);
      }
      if (OH_ImageSourceNative_CreatePixelmap(source, decode_opts, &pixelmap) == IMAGE_SUCCESS &&
          pixelmap) {
        const std::string png_b64 = ohos::EncodePixelmapPng(pixelmap);
        OH_PixelmapNative_Release(pixelmap);
        if (!png_b64.empty()) {
          img = Image::FromBase64(png_b64);
        }
      }
      OH_DecodingOptions_Release(decode_opts);
    }
    OH_ImageSourceNative_Release(source);
    if (img) {
      return img;
    }
  }
  return Image::FromFile(data.local_path);
}

}  // namespace detail
}  // namespace nativeapi
