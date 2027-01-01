#pragma once

#include <jni.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <string>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"
#include "android_runtime.h"

namespace nativeapi::android {

struct UriMetadata {
  std::string display_name;
  std::string mime_type;
  int64_t byte_size = -1;
};

inline bool IsAndroidContentUri(const std::string& uri) {
  return file_io::StartsWithCaseInsensitive(uri, "content://") ||
         file_io::StartsWithCaseInsensitive(uri, "android.resource://");
}

inline jobject ParseAndroidUri(JNIEnv* env, const std::string& uri_str) {
  if (!env || uri_str.empty()) return nullptr;
  jclass uri_cls = env->FindClass("android/net/Uri");
  if (ClearException(env) || !uri_cls) return nullptr;
  jmethodID parse_mid =
      env->GetStaticMethodID(uri_cls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
  jstring j_uri = ToJavaString(env, uri_str);
  jobject uri_obj = nullptr;
  if (!ClearException(env) && parse_mid && j_uri) {
    uri_obj = env->CallStaticObjectMethod(uri_cls, parse_mid, j_uri);
    if (ClearException(env)) {
      uri_obj = nullptr;
    }
  }
  if (j_uri) env->DeleteLocalRef(j_uri);
  env->DeleteLocalRef(uri_cls);
  return uri_obj;
}

inline jobject GetContentResolver(JNIEnv* env, jobject context) {
  if (!env || !context) return nullptr;
  jclass ctx_cls = env->GetObjectClass(context);
  if (ClearException(env) || !ctx_cls) return nullptr;
  jmethodID mid =
      env->GetMethodID(ctx_cls, "getContentResolver", "()Landroid/content/ContentResolver;");
  jobject resolver = nullptr;
  if (!ClearException(env) && mid) {
    resolver = env->CallObjectMethod(context, mid);
    if (ClearException(env)) {
      resolver = nullptr;
    }
  }
  env->DeleteLocalRef(ctx_cls);
  return resolver;
}

inline bool QueryUriMetadata(JNIEnv* env,
                             jobject context,
                             jobject uri_obj,
                             const std::string& uri_str,
                             UriMetadata& out) {
  out = {};
  if (!env || !context || !uri_obj) return false;
  if (env->PushLocalFrame(32) != JNI_OK) {
    ClearException(env);
    return false;
  }

  jobject resolver = GetContentResolver(env, context);
  if (resolver) {
    jclass resolver_cls = env->GetObjectClass(resolver);
    if (!ClearException(env) && resolver_cls) {
      // MIME type via ContentResolver.getType(Uri)
      jmethodID get_type =
          env->GetMethodID(resolver_cls, "getType", "(Landroid/net/Uri;)Ljava/lang/String;");
      if (!ClearException(env) && get_type) {
        auto j_mime = static_cast<jstring>(env->CallObjectMethod(resolver, get_type, uri_obj));
        if (!ClearException(env) && j_mime) {
          out.mime_type = FromJavaString(env, j_mime);
        }
      }

      // Projection: OpenableColumns.DISPLAY_NAME ("_display_name"), OpenableColumns.SIZE ("_size")
      jclass str_cls = env->FindClass("java/lang/String");
      if (!ClearException(env) && str_cls) {
        jobjectArray projection = env->NewObjectArray(2, str_cls, nullptr);
        jstring col_name = ToJavaString(env, "_display_name");
        jstring col_size = ToJavaString(env, "_size");
        if (!ClearException(env) && projection && col_name && col_size) {
          env->SetObjectArrayElement(projection, 0, col_name);
          env->SetObjectArrayElement(projection, 1, col_size);
          jmethodID query_mid = env->GetMethodID(
              resolver_cls, "query",
              "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;"
              "Ljava/lang/String;)Landroid/database/Cursor;");
          if (!ClearException(env) && query_mid) {
            jobject cursor = env->CallObjectMethod(resolver, query_mid, uri_obj, projection,
                                                   nullptr, nullptr, nullptr);
            if (!ClearException(env) && cursor) {
              jclass cursor_cls = env->GetObjectClass(cursor);
              if (!ClearException(env) && cursor_cls) {
                jmethodID move_first = env->GetMethodID(cursor_cls, "moveToFirst", "()Z");
                jmethodID get_col_idx =
                    env->GetMethodID(cursor_cls, "getColumnIndex", "(Ljava/lang/String;)I");
                jmethodID is_null = env->GetMethodID(cursor_cls, "isNull", "(I)Z");
                jmethodID get_string =
                    env->GetMethodID(cursor_cls, "getString", "(I)Ljava/lang/String;");
                jmethodID get_long = env->GetMethodID(cursor_cls, "getLong", "(I)J");
                jmethodID close_mid = env->GetMethodID(cursor_cls, "close", "()V");
                if (!ClearException(env) && move_first &&
                    env->CallBooleanMethod(cursor, move_first) == JNI_TRUE && !ClearException(env)) {
                  if (get_col_idx && is_null && get_string) {
                    const jint name_idx = env->CallIntMethod(cursor, get_col_idx, col_name);
                    if (!ClearException(env) && name_idx >= 0 &&
                        env->CallBooleanMethod(cursor, is_null, name_idx) == JNI_FALSE &&
                        !ClearException(env)) {
                      auto j_name =
                          static_cast<jstring>(env->CallObjectMethod(cursor, get_string, name_idx));
                      if (!ClearException(env) && j_name) {
                        out.display_name = FromJavaString(env, j_name);
                      }
                    }
                  }
                  if (get_col_idx && is_null && get_long) {
                    const jint size_idx = env->CallIntMethod(cursor, get_col_idx, col_size);
                    if (!ClearException(env) && size_idx >= 0 &&
                        env->CallBooleanMethod(cursor, is_null, size_idx) == JNI_FALSE &&
                        !ClearException(env)) {
                      const jlong sz = env->CallLongMethod(cursor, get_long, size_idx);
                      if (!ClearException(env) && sz >= 0) {
                        out.byte_size = static_cast<int64_t>(sz);
                      }
                    }
                  }
                }
                if (close_mid) {
                  env->CallVoidMethod(cursor, close_mid);
                  ClearException(env);
                }
              }
            }
          }
        }
      }
    }
  }

  env->PopLocalFrame(nullptr);
  if (out.display_name.empty()) {
    out.display_name = file_io::ExtractDisplayName(uri_str);
  }
  if (out.mime_type.empty()) {
    out.mime_type = file_io::InferMimeTypeFromName(out.display_name);
  }
  return true;
}

inline FileReadTextStatus CopyContentUriToPath(JNIEnv* env,
                                               jobject context,
                                               const std::string& uri_str,
                                               const std::string& dst_path,
                                               int64_t* bytes_written_out = nullptr) {
  if (!env || !context || uri_str.empty() || dst_path.empty()) {
    return FileReadTextStatus::InvalidPath;
  }
  if (env->PushLocalFrame(32) != JNI_OK) {
    ClearException(env);
    return FileReadTextStatus::IoError;
  }

  FileReadTextStatus status = FileReadTextStatus::IoError;
  jobject uri_obj = ParseAndroidUri(env, uri_str);
  jobject resolver = uri_obj ? GetContentResolver(env, context) : nullptr;
  jobject input_stream = nullptr;
  jclass input_cls = nullptr;
  jmethodID read_mid = nullptr;
  jmethodID close_mid = nullptr;

  if (resolver) {
    jclass resolver_cls = env->GetObjectClass(resolver);
    jmethodID open_in =
        resolver_cls ? env->GetMethodID(resolver_cls, "openInputStream",
                                        "(Landroid/net/Uri;)Ljava/io/InputStream;")
                     : nullptr;
    if (!ClearException(env) && open_in) {
      input_stream = env->CallObjectMethod(resolver, open_in, uri_obj);
      if (ClearException(env)) {
        input_stream = nullptr;
      }
    }
  }

  if (!input_stream) {
    env->PopLocalFrame(nullptr);
    return FileReadTextStatus::NotFound;
  }

  input_cls = env->GetObjectClass(input_stream);
  if (!ClearException(env) && input_cls) {
    read_mid = env->GetMethodID(input_cls, "read", "([B)I");
    close_mid = env->GetMethodID(input_cls, "close", "()V");
  }

  int dst_fd = ::open(dst_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (dst_fd < 0) {
    status = file_io::ErrnoToReadStatus(errno);
  } else if (!ClearException(env) && read_mid) {
    // Reuse a single 64 KB Java byte[] and 64 KB native buffer to bound peak memory < 256 KB.
    jbyteArray jbuf = env->NewByteArray(static_cast<jsize>(file_io::kStreamChunkSize));
    if (!ClearException(env) && jbuf) {
      char native_buf[file_io::kStreamChunkSize];
      int64_t total = 0;
      status = FileReadTextStatus::Ok;
      while (true) {
        const jint n = env->CallIntMethod(input_stream, read_mid, jbuf);
        if (ClearException(env)) {
          status = FileReadTextStatus::IoError;
          break;
        }
        if (n < 0) {
          break;
        }
        if (n == 0) {
          continue;
        }
        env->GetByteArrayRegion(jbuf, 0, n, reinterpret_cast<jbyte*>(native_buf));
        if (ClearException(env) ||
            !file_io::WriteAllPosixFd(dst_fd, native_buf, static_cast<size_t>(n))) {
          status = FileReadTextStatus::IoError;
          break;
        }
        total += static_cast<int64_t>(n);
      }
      if (status == FileReadTextStatus::Ok && bytes_written_out) {
        *bytes_written_out = total;
      }
    }
  }

  if (dst_fd >= 0) {
    if (::close(dst_fd) != 0 && status == FileReadTextStatus::Ok) {
      status = FileReadTextStatus::IoError;
    }
    if (status != FileReadTextStatus::Ok) {
      ::unlink(dst_path.c_str());
    }
  }

  if (close_mid) {
    env->CallVoidMethod(input_stream, close_mid);
    ClearException(env);
  }

  env->PopLocalFrame(nullptr);
  return status;
}

inline bool CopyPathToContentUri(JNIEnv* env,
                                 jobject context,
                                 const std::string& src_path,
                                 const std::string& dst_uri_str) {
  if (!env || !context || src_path.empty() || dst_uri_str.empty()) {
    return false;
  }

  int src_fd = ::open(src_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (src_fd < 0) {
    return false;
  }
  struct stat st {};
  if (::fstat(src_fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    ::close(src_fd);
    return false;
  }

  if (env->PushLocalFrame(32) != JNI_OK) {
    ClearException(env);
    ::close(src_fd);
    return false;
  }

  bool ok = false;
  jobject uri_obj = ParseAndroidUri(env, dst_uri_str);
  jobject resolver = uri_obj ? GetContentResolver(env, context) : nullptr;
  jobject output_stream = nullptr;

  if (resolver) {
    jclass resolver_cls = env->GetObjectClass(resolver);
    if (!ClearException(env) && resolver_cls) {
      jmethodID open_out_mode = env->GetMethodID(
          resolver_cls, "openOutputStream",
          "(Landroid/net/Uri;Ljava/lang/String;)Ljava/io/OutputStream;");
      jstring mode_wt = ToJavaString(env, "wt");
      if (!ClearException(env) && open_out_mode && mode_wt) {
        output_stream = env->CallObjectMethod(resolver, open_out_mode, uri_obj, mode_wt);
        if (ClearException(env)) {
          output_stream = nullptr;
        }
      }
      if (!output_stream) {
        jmethodID open_out = env->GetMethodID(resolver_cls, "openOutputStream",
                                              "(Landroid/net/Uri;)Ljava/io/OutputStream;");
        if (!ClearException(env) && open_out) {
          output_stream = env->CallObjectMethod(resolver, open_out, uri_obj);
          if (ClearException(env)) {
            output_stream = nullptr;
          }
        }
      }
    }
  }

  if (output_stream) {
    jclass out_cls = env->GetObjectClass(output_stream);
    jmethodID write_mid = out_cls ? env->GetMethodID(out_cls, "write", "([BII)V") : nullptr;
    jmethodID flush_mid = out_cls ? env->GetMethodID(out_cls, "flush", "()V") : nullptr;
    jmethodID close_mid = out_cls ? env->GetMethodID(out_cls, "close", "()V") : nullptr;
    jbyteArray jbuf = (!ClearException(env) && write_mid)
                          ? env->NewByteArray(static_cast<jsize>(file_io::kStreamChunkSize))
                          : nullptr;
    if (!ClearException(env) && jbuf) {
      char native_buf[file_io::kStreamChunkSize];
      ok = true;
      while (true) {
        const ssize_t n = ::read(src_fd, native_buf, sizeof(native_buf));
        if (n == 0) break;
        if (n < 0) {
          if (errno == EINTR) continue;
          ok = false;
          break;
        }
        env->SetByteArrayRegion(jbuf, 0, static_cast<jsize>(n),
                                reinterpret_cast<const jbyte*>(native_buf));
        if (ClearException(env)) {
          ok = false;
          break;
        }
        env->CallVoidMethod(output_stream, write_mid, jbuf, static_cast<jint>(0),
                            static_cast<jint>(n));
        if (ClearException(env)) {
          ok = false;
          break;
        }
      }
      if (ok && flush_mid) {
        env->CallVoidMethod(output_stream, flush_mid);
        if (ClearException(env)) {
          ok = false;
        }
      }
    }
    if (close_mid) {
      env->CallVoidMethod(output_stream, close_mid);
      ClearException(env);
    }
  }

  env->PopLocalFrame(nullptr);
  ::close(src_fd);
  return ok;
}

}  // namespace nativeapi::android
