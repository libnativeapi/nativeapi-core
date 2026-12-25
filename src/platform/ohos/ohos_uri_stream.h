#pragma once

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <string>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi::ohos {

inline bool IsVirtualDocumentUri(const std::string& uri) {
  return file_io::StartsWithCaseInsensitive(uri, "file://") ||
         file_io::StartsWithCaseInsensitive(uri, "datashare://") ||
         file_io::StartsWithCaseInsensitive(uri, "content://");
}

inline int32_t ReadOpenModeFlag(napi_env env,
                                napi_value open_mode_obj,
                                const char* name,
                                int32_t fallback) {
  int32_t value = fallback;
  if (open_mode_obj && js::Int32Property(env, open_mode_obj, name, value)) {
    return value;
  }
  return fallback;
}

// Opens an authorized OpenHarmony document URI via @ohos.file.fs on the UI
// environment, duplicates its underlying POSIX fd so background workers can
// perform 64 KB chunked streaming I/O without touching N-API or blocking the
// UI thread, and immediately closes the JS File wrapper.
inline bool OpenUriAsDupFd(const std::string& uri,
                           bool for_write,
                           int& dup_fd_out,
                           int64_t* size_out = nullptr) {
  dup_fd_out = -1;
  if (size_out) {
    *size_out = -1;
  }
  if (uri.empty()) {
    return false;
  }

  bool ok = false;
  WithEnvironment([&](napi_env env) {
    napi_value fs_module = nullptr;
    if (!js::Module(env, "@ohos.file.fs", fs_module)) {
      return;
    }

    napi_value open_mode_obj = nullptr;
    (void)js::Property(env, fs_module, "OpenMode", open_mode_obj);

    int32_t mode = 0;
    if (for_write) {
      const int32_t write_only = ReadOpenModeFlag(env, open_mode_obj, "WRITE_ONLY", 0x1);
      const int32_t trunc_flag = ReadOpenModeFlag(env, open_mode_obj, "TRUNC", 0x200);
      mode = write_only | trunc_flag;
    } else {
      mode = ReadOpenModeFlag(env, open_mode_obj, "READ_ONLY", 0x0);
    }

    napi_value uri_val = js::CreateString(env, uri);
    napi_value mode_val = js::Number(env, static_cast<double>(mode));
    if (!uri_val || !mode_val) {
      return;
    }

    napi_value file_obj = nullptr;
    if (!js::Call(env, fs_module, "openSync", {uri_val, mode_val}, file_obj) || !file_obj) {
      return;
    }

    int32_t raw_fd = -1;
    if (js::Int32Property(env, file_obj, "fd", raw_fd) && raw_fd >= 0) {
      if (size_out) {
        struct stat st {};
        if (::fstat(raw_fd, &st) == 0 && S_ISREG(st.st_mode)) {
          *size_out = static_cast<int64_t>(st.st_size);
        } else {
          napi_value stat_obj = nullptr;
          if (js::Call(env, fs_module, "statSync", {js::Number(env, raw_fd)}, stat_obj) &&
              stat_obj) {
            double js_size = -1;
            if (js::DoubleProperty(env, stat_obj, "size", js_size) && js_size >= 0) {
              *size_out = static_cast<int64_t>(js_size);
            }
          }
        }
      }

      int duplicated = ::dup(raw_fd);
      if (duplicated >= 0) {
        (void)::fcntl(duplicated, F_SETFD, FD_CLOEXEC);
        dup_fd_out = duplicated;
        ok = true;
      }
    }

    napi_value ignored = nullptr;
    (void)js::Call(env, fs_module, "closeSync", {file_obj}, ignored);
  });

  return ok && dup_fd_out >= 0;
}

inline int64_t QueryUriSize(const std::string& uri) {
  if (!IsVirtualDocumentUri(uri)) {
    return file_io::GetPosixFileSize(uri);
  }
  int dup_fd = -1;
  int64_t size = -1;
  if (OpenUriAsDupFd(uri, false, dup_fd, &size)) {
    ::close(dup_fd);
    return size;
  }
  return -1;
}

}  // namespace nativeapi::ohos
