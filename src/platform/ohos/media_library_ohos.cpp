#include <napi/native_api.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"
#include "ohos_file_uri.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

using detail::OnceMediaSaveCallback;

// OpenHarmony @ohos.file.fs.OpenMode fallbacks if enum properties cannot be read.
constexpr int32_t kOhosOpenModeWriteOnly = 0x1;
constexpr int32_t kOhosOpenModeReadWrite = 0x2;
constexpr int32_t kOhosPhotoTypeImage = 1;
constexpr int32_t kOhosPhotoTypeVideo = 2;
constexpr int32_t kOhosPhotoSubtypeDefault = 0;

void CleanupTempFile(const std::string& path, bool should_delete) {
  if (!should_delete || path.empty()) {
    return;
  }
  std::error_code ec;
  std::filesystem::remove(std::filesystem::path(path), ec);
}

bool SetNamedString(napi_env env, napi_value obj, const char* key, const std::string& value) {
  napi_value str = ohos::js::CreateString(env, value);
  if (!str || napi_set_named_property(env, obj, key, str) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

bool SetNamedInt32(napi_env env, napi_value obj, const char* key, int32_t value) {
  napi_value num = nullptr;
  if (napi_create_int32(env, value, &num) != napi_ok || !num ||
      napi_set_named_property(env, obj, key, num) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

int32_t ReadNestedInt32(napi_env env,
                        napi_value module,
                        const char* enum_name,
                        const char* member_name,
                        int32_t fallback) {
  napi_value enum_obj = nullptr;
  int32_t out = fallback;
  if (ohos::js::Property(env, module, enum_name, enum_obj) && enum_obj &&
      ohos::js::Int32Property(env, enum_obj, member_name, out)) {
    return out;
  }
  return fallback;
}

// Opens the system-granted media library destination URI via @ohos.file.fs.openSync
// on the ArkTS UI thread and returns its kernel file descriptor for non-blocking
// 64 KB worker-thread streaming.
int OpenGrantedMediaUriFd(napi_env env, const std::string& dest_uri) {
  napi_value fs_mod = nullptr;
  if (!ohos::js::Module(env, "@ohos.file.fs", fs_mod) || !fs_mod) {
    return -1;
  }
  const int32_t write_only =
      ReadNestedInt32(env, fs_mod, "OpenMode", "WRITE_ONLY", kOhosOpenModeWriteOnly);
  const int32_t read_write =
      ReadNestedInt32(env, fs_mod, "OpenMode", "READ_WRITE", kOhosOpenModeReadWrite);

  napi_value uri_arg = ohos::js::CreateString(env, dest_uri);
  if (!uri_arg) {
    return -1;
  }

  for (int32_t mode : {read_write, write_only}) {
    napi_value mode_arg = nullptr;
    if (napi_create_int32(env, mode, &mode_arg) != napi_ok || !mode_arg) {
      ohos::js::ClearException(env);
      continue;
    }
    napi_value file_obj = nullptr;
    if (ohos::js::Call(env, fs_mod, "openSync", {uri_arg, mode_arg}, file_obj) && file_obj) {
      int32_t fd = -1;
      if (ohos::js::Int32Property(env, file_obj, "fd", fd) && fd >= 0) {
        return fd;
      }
    }
  }
  return -1;
}

void CloseMediaFdAndFinish(int fd,
                           std::function<void()> on_closed) {
  if (fd < 0) {
    if (on_closed) {
      on_closed();
    }
    return;
  }
  auto closed = std::make_shared<std::atomic<bool>>(false);
  auto finish = std::make_shared<std::function<void()>>(std::move(on_closed));
  const bool posted = ohos::Post([fd, closed, finish]() {
    ohos::WithEnvironment([fd, closed](napi_env env) {
      napi_value fs_mod = nullptr;
      napi_value fd_arg = nullptr;
      napi_value ignored = nullptr;
      if (ohos::js::Module(env, "@ohos.file.fs", fs_mod) && fs_mod &&
          napi_create_int32(env, fd, &fd_arg) == napi_ok && fd_arg &&
          ohos::js::Call(env, fs_mod, "closeSync", {fd_arg}, ignored)) {
        closed->store(true, std::memory_order_release);
      }
    });
    if (!closed->exchange(true, std::memory_order_acq_rel)) {
      ::close(fd);
    }
    if (*finish) {
      (*finish)();
    }
  });
  if (!posted) {
    if (!closed->exchange(true, std::memory_order_acq_rel)) {
      ::close(fd);
    }
    if (*finish) {
      (*finish)();
    }
  }
}

bool WriteAllToFd(int fd, const char* data, size_t len) {
  size_t written = 0;
  while (written < len) {
    const ssize_t n = ::write(fd, data + written, len - written);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (n == 0) {
      return false;
    }
    written += static_cast<size_t>(n);
  }
  return true;
}

void StreamCopySourceToGrantedFd(const std::string& src_path,
                                 const std::string& dest_uri,
                                 int dest_fd,
                                 bool delete_source_after,
                                 OnceMediaSaveCallback once) {
  std::thread([src_path, dest_uri, dest_fd, delete_source_after, once]() {
    const int src_fd = ::open(src_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (src_fd < 0) {
      const int err = errno;
      CleanupTempFile(src_path, delete_source_after);
      CloseMediaFdAndFinish(dest_fd, [once, err]() {
        once.Complete(MediaSaveStatus::IoError, {},
                      "Failed to open source file for streaming, errno=" + std::to_string(err));
      });
      return;
    }

    std::vector<char> buffer(detail::kMediaStreamBufferSize);
    bool ok = true;
    std::string error_msg;
    while (true) {
      const ssize_t n = ::read(src_fd, buffer.data(), buffer.size());
      if (n == 0) {
        break;
      }
      if (n < 0) {
        if (errno == EINTR) {
          continue;
        }
        ok = false;
        error_msg = "Failed reading source media file, errno=" + std::to_string(errno);
        break;
      }
      if (!WriteAllToFd(dest_fd, buffer.data(), static_cast<size_t>(n))) {
        ok = false;
        error_msg = "Failed writing to OpenHarmony media library fd, errno=" +
                    std::to_string(errno);
        break;
      }
    }

    ::close(src_fd);
    if (ok) {
      (void)::fsync(dest_fd);
    }
    CleanupTempFile(src_path, delete_source_after);
    CloseMediaFdAndFinish(dest_fd, [ok, dest_uri, error_msg, once]() {
      if (ok) {
        once.Complete(MediaSaveStatus::Ok, dest_uri, {});
      } else {
        once.Complete(MediaSaveStatus::IoError, {}, error_msg);
      }
    });
  }).detach();
}

// Invokes photoAccessHelper.showAssetsCreationDialog(srcFileUris, photoCreationConfigs)
// on the ArkTS UI thread without any restricted WRITE_IMAGEVIDEO ACL permission.
void LaunchShowAssetsCreationDialog(const std::string& src_path,
                                    const std::string& src_uri,
                                    bool is_video,
                                    bool delete_source_after,
                                    OnceMediaSaveCallback once) {
  const bool posted = ohos::Post([src_path, src_uri, is_video, delete_source_after, once]() {
    const bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      napi_value photo_mod = nullptr;
      if (!ohos::js::Module(env, "@ohos.file.photoAccessHelper", photo_mod) || !photo_mod) {
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::Unsupported, {},
                      "@ohos.file.photoAccessHelper module unavailable");
        return;
      }

      napi_value helper = nullptr;
      if (!ohos::js::Call(env, photo_mod, "getPhotoAccessHelper", {context}, helper) || !helper) {
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::IoError, {},
                      "photoAccessHelper.getPhotoAccessHelper failed");
        return;
      }

      napi_value src_uris = nullptr;
      napi_value src_uri_val = ohos::js::CreateString(env, src_uri);
      if (napi_create_array_with_length(env, 1, &src_uris) != napi_ok || !src_uris ||
          !src_uri_val || napi_set_element(env, src_uris, 0, src_uri_val) != napi_ok) {
        ohos::js::ClearException(env);
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::IoError, {}, "Failed to create srcFileUris array");
        return;
      }

      const std::string title = detail::ExtractTitleStem(src_path, is_video);
      const std::string ext = detail::InferMediaExtension(src_path, is_video);
      const int32_t photo_type = ReadNestedInt32(
          env, photo_mod, "PhotoType", is_video ? "VIDEO" : "IMAGE",
          is_video ? kOhosPhotoTypeVideo : kOhosPhotoTypeImage);
      const int32_t subtype =
          ReadNestedInt32(env, photo_mod, "PhotoSubtype", "DEFAULT", kOhosPhotoSubtypeDefault);

      napi_value config = nullptr;
      napi_value configs = nullptr;
      if (napi_create_object(env, &config) != napi_ok || !config ||
          !SetNamedString(env, config, "title", title) ||
          !SetNamedString(env, config, "fileNameExtension", ext) ||
          !SetNamedInt32(env, config, "photoType", photo_type) ||
          !SetNamedInt32(env, config, "subtype", subtype) ||
          napi_create_array_with_length(env, 1, &configs) != napi_ok || !configs ||
          napi_set_element(env, configs, 0, config) != napi_ok) {
        ohos::js::ClearException(env);
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::IoError, {}, "Failed to create photoCreationConfigs");
        return;
      }

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, helper, "showAssetsCreationDialog", {src_uris, configs}, promise) ||
          !promise || !ohos::js::IsPromise(env, promise)) {
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::IoError, {},
                      "photoAccessHelper.showAssetsCreationDialog call failed");
        return;
      }

      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [src_path, delete_source_after, once](napi_env res_env, napi_value value) {
            bool is_array = false;
            uint32_t len = 0;
            if (!value || napi_is_array(res_env, value, &is_array) != napi_ok || !is_array ||
                napi_get_array_length(res_env, value, &len) != napi_ok) {
              ohos::js::ClearException(res_env);
              CleanupTempFile(src_path, delete_source_after);
              once.Complete(MediaSaveStatus::IoError, {},
                            "Unexpected showAssetsCreationDialog result");
              return;
            }
            if (len == 0) {
              CleanupTempFile(src_path, delete_source_after);
              once.Complete(MediaSaveStatus::Cancelled, {},
                            "User cancelled media save confirmation dialog");
              return;
            }
            napi_value first = nullptr;
            if (napi_get_element(res_env, value, 0, &first) != napi_ok || !first) {
              ohos::js::ClearException(res_env);
              CleanupTempFile(src_path, delete_source_after);
              once.Complete(MediaSaveStatus::Cancelled, {},
                            "No target media URI returned by system dialog");
              return;
            }
            const std::string dest_uri = ohos::js::String(res_env, first);
            if (dest_uri.empty()) {
              CleanupTempFile(src_path, delete_source_after);
              once.Complete(MediaSaveStatus::Cancelled, {},
                            "Empty target media URI returned by system dialog");
              return;
            }
            const int dest_fd = OpenGrantedMediaUriFd(res_env, dest_uri);
            if (dest_fd < 0) {
              CleanupTempFile(src_path, delete_source_after);
              once.Complete(MediaSaveStatus::IoError, {},
                            "Failed to open granted media library URI via @ohos.file.fs");
              return;
            }
            StreamCopySourceToGrantedFd(src_path, dest_uri, dest_fd, delete_source_after, once);
          },
          [src_path, delete_source_after, once](napi_env err_env, napi_value err) {
            int32_t code = 0;
            ohos::js::ErrorCode(err_env, err, code);
            const std::string msg = ohos::js::ErrorMessage(err_env, err);
            const MediaSaveStatus status = detail::MapOhosErrorToStatus(code, msg);
            CleanupTempFile(src_path, delete_source_after);
            once.Complete(status, {},
                          msg.empty() ? ("showAssetsCreationDialog rejected (code=" +
                                         std::to_string(code) + ")")
                                      : msg);
          },
          [src_path, delete_source_after, once]() {
            CleanupTempFile(src_path, delete_source_after);
            once.Complete(MediaSaveStatus::Cancelled, {},
                          "OpenHarmony ability context torn down during save");
          });
      if (!attached) {
        CleanupTempFile(src_path, delete_source_after);
        once.Complete(MediaSaveStatus::IoError, {},
                      "Failed to attach Promise callbacks for showAssetsCreationDialog");
      }
    });
    if (!ran) {
      CleanupTempFile(src_path, delete_source_after);
      once.Complete(MediaSaveStatus::IoError, {}, "OpenHarmony UIAbilityContext is not attached");
    }
  });

  if (!posted) {
    CleanupTempFile(src_path, delete_source_after);
    once.Complete(MediaSaveStatus::IoError, {}, "OpenHarmony runtime is not initialized");
  }
}

void StartFileSaveFlow(const std::string& file_path, bool is_video, OnceMediaSaveCallback once) {
  if (!ohos::IsInitialized()) {
    once.Complete(MediaSaveStatus::IoError, {}, "OpenHarmony runtime is not initialized");
    return;
  }
  std::thread([file_path, is_video, once]() {
    std::string err;
    if (!detail::ValidateReadableRegularFile(file_path, err)) {
      once.Complete(MediaSaveStatus::IoError, {}, err);
      return;
    }
    std::string src_uri;
    bool is_dir = false;
    if (!ohos::LocalPathToUri(file_path, src_uri, is_dir) || is_dir || src_uri.empty()) {
      once.Complete(MediaSaveStatus::IoError, {},
                    "Failed to convert source path to OpenHarmony file URI");
      return;
    }
    LaunchShowAssetsCreationDialog(file_path, src_uri, is_video, /*delete_source_after=*/false,
                                   once);
  }).detach();
}

}  // namespace

class MediaLibrary::Impl {};

MediaLibrary::MediaLibrary() : pimpl_(std::make_unique<Impl>()) {}
MediaLibrary::~MediaLibrary() = default;

bool MediaLibrary::IsSupported() {
  return true;
}

void MediaLibrary::SaveImage(std::shared_ptr<Image> image,
                             const std::string& /*album_name*/,
                             std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  if (!image) {
    once.Complete(MediaSaveStatus::IoError, {}, "Image is null");
    return;
  }
  if (!ohos::IsInitialized()) {
    once.Complete(MediaSaveStatus::IoError, {}, "OpenHarmony runtime is not initialized");
    return;
  }

  // Obtain sandbox cacheDir on the UI thread, then encode Image to a staging PNG on a worker.
  const bool posted = ohos::Post([image = std::move(image), once]() mutable {
    std::string cache_dir;
    const bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      cache_dir = ohos::js::StringProperty(env, context, "cacheDir");
      if (cache_dir.empty()) {
        cache_dir = ohos::js::StringProperty(env, context, "tempDir");
      }
    });
    if (!ran || cache_dir.empty()) {
      once.Complete(MediaSaveStatus::IoError, {},
                    "OpenHarmony UIAbilityContext cacheDir unavailable");
      return;
    }

    std::thread([image = std::move(image), cache_dir = std::move(cache_dir), once]() {
      const std::filesystem::path temp_path =
          detail::MakeStagingTempPath(std::filesystem::path(cache_dir), "png");
      const std::string temp_str = temp_path.string();
      if (!image->SaveToFile(temp_str)) {
        CleanupTempFile(temp_str, true);
        once.Complete(MediaSaveStatus::IoError, {}, "Failed to encode Image to temporary PNG");
        return;
      }
      std::string src_uri;
      bool is_dir = false;
      if (!ohos::LocalPathToUri(temp_str, src_uri, is_dir) || is_dir || src_uri.empty()) {
        CleanupTempFile(temp_str, true);
        once.Complete(MediaSaveStatus::IoError, {},
                      "Failed to convert staging PNG path to OpenHarmony file URI");
        return;
      }
      LaunchShowAssetsCreationDialog(temp_str, src_uri, /*is_video=*/false,
                                     /*delete_source_after=*/true, once);
    }).detach();
  });

  if (!posted) {
    once.Complete(MediaSaveStatus::IoError, {}, "OpenHarmony runtime is not initialized");
  }
}

void MediaLibrary::SaveImageFile(const std::string& file_path,
                                 const std::string& /*album_name*/,
                                 std::function<void(const MediaSaveResult&)> callback) {
  StartFileSaveFlow(file_path, /*is_video=*/false, OnceMediaSaveCallback(std::move(callback)));
}

void MediaLibrary::SaveVideoFile(const std::string& file_path,
                                 const std::string& /*album_name*/,
                                 std::function<void(const MediaSaveResult&)> callback) {
  StartFileSaveFlow(file_path, /*is_video=*/true, OnceMediaSaveCallback(std::move(callback)));
}

}  // namespace nativeapi
