#include <jni.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <utility>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"
#include "android_runtime.h"
#include "android_uri_stream.h"

namespace nativeapi {
namespace {

std::string TrimTrailingSlash(std::string path) {
  while (path.size() > 1 && path.back() == '/') {
    path.pop_back();
  }
  return path;
}

std::string QueryContextDirectory(const char* method_name) {
  jobject ctx = android::ApplicationContext();
  if (!ctx) return {};
  android::Environment env;
  if (!env) return {};
  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(jni);
    return {};
  }
  std::string result;
  jclass ctx_cls = jni->GetObjectClass(ctx);
  if (!android::ClearException(jni) && ctx_cls) {
    jmethodID mid = jni->GetMethodID(ctx_cls, method_name, "()Ljava/io/File;");
    if (!android::ClearException(jni) && mid) {
      jobject file_obj = jni->CallObjectMethod(ctx, mid);
      if (!android::ClearException(jni) && file_obj) {
        jclass file_cls = jni->GetObjectClass(file_obj);
        jmethodID get_path =
            file_cls ? jni->GetMethodID(file_cls, "getAbsolutePath", "()Ljava/lang/String;")
                     : nullptr;
        if (!android::ClearException(jni) && get_path) {
          auto j_path = static_cast<jstring>(jni->CallObjectMethod(file_obj, get_path));
          if (!android::ClearException(jni) && j_path) {
            result = TrimTrailingSlash(android::FromJavaString(jni, j_path));
          }
        }
      }
    }
  }
  jni->PopLocalFrame(nullptr);
  return result;
}

std::string QueryJavaTmpDir() {
  android::Environment env;
  if (!env) return {};
  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(jni);
    return {};
  }
  std::string result;
  jclass sys_cls = jni->FindClass("java/lang/System");
  if (!android::ClearException(jni) && sys_cls) {
    jmethodID get_prop =
        jni->GetStaticMethodID(sys_cls, "getProperty", "(Ljava/lang/String;)Ljava/lang/String;");
    jstring key = android::ToJavaString(jni, "java.io.tmpdir");
    if (!android::ClearException(jni) && get_prop && key) {
      auto j_val = static_cast<jstring>(jni->CallStaticObjectMethod(sys_cls, get_prop, key));
      if (!android::ClearException(jni) && j_val) {
        std::string path = TrimTrailingSlash(android::FromJavaString(jni, j_val));
        if (!path.empty() && path[0] == '/') {
          result = std::move(path);
        }
      }
    }
  }
  jni->PopLocalFrame(nullptr);
  return result;
}

class AndroidFileManagerImpl final : public FileManager::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool Reveal(const std::string&) const override { return false; }

  bool OpenPath(const std::string&) const override { return false; }

  bool StartDirectoryWatch(
      FileWatchId,
      const std::string&,
      std::function<void(FileWatchId, const std::string&)>) override {
    return false;
  }

  bool StopDirectoryWatch(FileWatchId) override { return false; }

  bool IsWatchingDirectory(FileWatchId) const override { return false; }

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    return file_io::ReadPosixRegularFile(path, max_bytes);
  }

  std::string GetUserConfigDirectory() const override {
    return QueryContextDirectory("getFilesDir");
  }

  std::string GetUserStateDirectory() const override {
    std::string dir = QueryContextDirectory("getNoBackupFilesDir");
    if (!dir.empty()) {
      return dir;
    }
    return QueryContextDirectory("getFilesDir");
  }

  std::string GetDocumentsDirectory() const override {
    return QueryContextDirectory("getFilesDir");
  }

  std::string GetCacheDirectory() const override {
    return QueryContextDirectory("getCacheDir");
  }

  std::string GetTempDirectory() const override {
    std::string tmp = QueryJavaTmpDir();
    if (!tmp.empty()) {
      return tmp;
    }
    if (const char* env_tmp = std::getenv("TMPDIR"); env_tmp && env_tmp[0] == '/') {
      return TrimTrailingSlash(std::string(env_tmp));
    }
    return QueryContextDirectory("getCacheDir");
  }

  void ImportUriToCacheAsync(
      const std::string& uri,
      std::function<void(const FileImportResult&)> callback) const override {
    std::string cache_dir = GetCacheDirectory();
    if (cache_dir.empty()) {
      cache_dir = GetTempDirectory();
    }
    std::thread([uri, cache_dir, cb = std::move(callback)]() mutable {
      FileImportResult result;
      if (cache_dir.empty()) {
        result.status = FileReadTextStatus::IoError;
      } else if (android::IsAndroidContentUri(uri)) {
        android::Environment env;
        jobject ctx = android::ApplicationContext();
        if (!env || !ctx) {
          result.status = FileReadTextStatus::IoError;
        } else {
          jobject uri_obj = android::ParseAndroidUri(env.get(), uri);
          android::UriMetadata meta;
          if (uri_obj) {
            android::QueryUriMetadata(env.get(), ctx, uri_obj, uri, meta);
          } else {
            meta.display_name = file_io::ExtractDisplayName(uri);
            meta.mime_type = file_io::InferMimeTypeFromName(meta.display_name);
          }
          const std::string dst_path =
              file_io::GenerateUniqueCacheFilePath(cache_dir, meta.display_name);
          if (dst_path.empty()) {
            result.status = FileReadTextStatus::IoError;
          } else {
            int64_t written = -1;
            const FileReadTextStatus st =
                android::CopyContentUriToPath(env.get(), ctx, uri, dst_path, &written);
            result.status = st;
            if (st == FileReadTextStatus::Ok) {
              result.local_path = dst_path;
              result.display_name = std::move(meta.display_name);
              result.mime_type = std::move(meta.mime_type);
              result.byte_size = written;
            }
          }
        }
      } else {
        const std::string local_src = file_io::UriToLocalPathIfFileScheme(uri);
        const std::string display_name = file_io::ExtractDisplayName(local_src);
        const std::string dst_path = file_io::GenerateUniqueCacheFilePath(cache_dir, display_name);
        if (dst_path.empty()) {
          result.status = FileReadTextStatus::IoError;
        } else {
          int64_t written = -1;
          const FileReadTextStatus st =
              file_io::StreamCopyPosixFile(local_src, dst_path, &written);
          result.status = st;
          if (st == FileReadTextStatus::Ok) {
            result.local_path = dst_path;
            result.display_name = display_name;
            result.mime_type = file_io::InferMimeTypeFromName(display_name);
            result.byte_size = written;
          }
        }
      }

      file_io::DeliverOnMainOrInline([cb = std::move(cb), result = std::move(result)]() {
        if (cb) cb(result);
      });
    }).detach();
  }

  void ExportFileToUriAsync(const std::string& source_path,
                            const std::string& destination_uri,
                            std::function<void(bool)> callback) const override {
    std::thread([source_path, destination_uri, cb = std::move(callback)]() mutable {
      bool ok = false;
      if (android::IsAndroidContentUri(destination_uri)) {
        android::Environment env;
        jobject ctx = android::ApplicationContext();
        if (env && ctx) {
          ok = android::CopyPathToContentUri(env.get(), ctx, source_path, destination_uri);
        }
      } else {
        const std::string local_dst = file_io::UriToLocalPathIfFileScheme(destination_uri);
        ok = (file_io::StreamCopyPosixFile(source_path, local_dst) == FileReadTextStatus::Ok);
      }
      file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
        if (cb) cb(ok);
      });
    }).detach();
  }
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() { return false; }

FileManager::FileManager() : pimpl_(std::make_unique<AndroidFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
#include "../shared/disk_mounts_linux.inl"
#include "../shared/disk_space_posix.inl"
#include "../shared/path_kind_posix.inl"
#include "../shared/atomic_write_posix.inl"
