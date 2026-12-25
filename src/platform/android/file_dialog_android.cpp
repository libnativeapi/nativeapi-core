#include <jni.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog_impl.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "android_runtime.h"
#include "android_uri_stream.h"

namespace nativeapi {
namespace {

constexpr int kActivityResultOk = -1;
constexpr jint kFlagGrantReadUriPermission = 0x00000001;
constexpr jint kFlagGrantWriteUriPermission = 0x00000002;
constexpr jint kFlagGrantPersistableUriPermission = 0x00000040;

std::string ResolveMimeForExtension(JNIEnv* env, const std::string& ext_with_dot) {
  if (ext_with_dot == "*") {
    return "*/*";
  }
  std::string ext =
      (!ext_with_dot.empty() && ext_with_dot[0] == '.') ? ext_with_dot.substr(1) : ext_with_dot;
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (env && !ext.empty()) {
    jclass map_cls = env->FindClass("android/webkit/MimeTypeMap");
    if (!android::ClearException(env) && map_cls) {
      jmethodID get_singleton =
          env->GetStaticMethodID(map_cls, "getSingleton", "()Landroid/webkit/MimeTypeMap;");
      jmethodID get_mime = env->GetMethodID(map_cls, "getMimeTypeFromExtension",
                                            "(Ljava/lang/String;)Ljava/lang/String;");
      if (!android::ClearException(env) && get_singleton && get_mime) {
        jobject map_obj = env->CallStaticObjectMethod(map_cls, get_singleton);
        jstring j_ext = android::ToJavaString(env, ext);
        if (!android::ClearException(env) && map_obj && j_ext) {
          auto j_mime = static_cast<jstring>(env->CallObjectMethod(map_obj, get_mime, j_ext));
          if (!android::ClearException(env) && j_mime) {
            std::string resolved = android::FromJavaString(env, j_mime);
            env->DeleteLocalRef(j_mime);
            env->DeleteLocalRef(j_ext);
            env->DeleteLocalRef(map_obj);
            env->DeleteLocalRef(map_cls);
            if (!resolved.empty()) {
              return resolved;
            }
          }
        }
        if (j_ext) env->DeleteLocalRef(j_ext);
        if (map_obj) env->DeleteLocalRef(map_obj);
      }
      env->DeleteLocalRef(map_cls);
    }
  }
  return file_io::InferMimeTypeFromName("file." + ext);
}

jobject BuildSafIntent(JNIEnv* env,
                       FileDialogMode mode,
                       const std::vector<std::string>& extensions,
                       const std::string& suggested_name) {
  if (!env || env->PushLocalFrame(48) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }

  jclass intent_cls = env->FindClass("android/content/Intent");
  if (android::ClearException(env) || !intent_cls) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }
  jmethodID ctor = env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;)V");
  if (android::ClearException(env) || !ctor) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  const char* action = "android.intent.action.OPEN_DOCUMENT";
  if (mode == FileDialogMode::SaveFile) {
    action = "android.intent.action.CREATE_DOCUMENT";
  } else if (mode == FileDialogMode::SelectFolder) {
    action = "android.intent.action.OPEN_DOCUMENT_TREE";
  }

  jstring j_action = android::ToJavaString(env, action);
  jobject intent = j_action ? env->NewObject(intent_cls, ctor, j_action) : nullptr;
  if (android::ClearException(env) || !intent) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  jmethodID add_flags = env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;");
  if (!android::ClearException(env) && add_flags) {
    jint flags = kFlagGrantReadUriPermission | kFlagGrantPersistableUriPermission;
    if (mode == FileDialogMode::SaveFile || mode == FileDialogMode::SelectFolder) {
      flags |= kFlagGrantWriteUriPermission;
    }
    env->CallObjectMethod(intent, add_flags, flags);
    android::ClearException(env);
  }

  if (mode == FileDialogMode::SelectFolder) {
    return env->PopLocalFrame(intent);
  }

  jmethodID add_category =
      env->GetMethodID(intent_cls, "addCategory", "(Ljava/lang/String;)Landroid/content/Intent;");
  if (!android::ClearException(env) && add_category) {
    jstring j_cat = android::ToJavaString(env, "android.intent.category.OPENABLE");
    if (j_cat) {
      env->CallObjectMethod(intent, add_category, j_cat);
      android::ClearException(env);
    }
  }

  std::vector<std::string> mimes;
  bool wildcard = extensions.empty();
  for (const auto& ext : extensions) {
    if (ext == "*") {
      wildcard = true;
      break;
    }
    std::string mime = ResolveMimeForExtension(env, ext);
    if (!mime.empty() && std::find(mimes.begin(), mimes.end(), mime) == mimes.end()) {
      mimes.push_back(std::move(mime));
    }
  }

  jmethodID set_type =
      env->GetMethodID(intent_cls, "setType", "(Ljava/lang/String;)Landroid/content/Intent;");
  if (!android::ClearException(env) && set_type) {
    std::string primary_type = "*/*";
    if (mode == FileDialogMode::SaveFile) {
      primary_type = mimes.empty() ? "application/octet-stream" : mimes.front();
    } else if (!wildcard && mimes.size() == 1) {
      primary_type = mimes.front();
    }
    jstring j_type = android::ToJavaString(env, primary_type);
    if (j_type) {
      env->CallObjectMethod(intent, set_type, j_type);
      android::ClearException(env);
    }
  }

  if (mode != FileDialogMode::SaveFile && !wildcard && mimes.size() > 1) {
    jclass str_cls = env->FindClass("java/lang/String");
    jmethodID put_extra_arr = env->GetMethodID(
        intent_cls, "putExtra",
        "(Ljava/lang/String;[Ljava/lang/String;)Landroid/content/Intent;");
    if (!android::ClearException(env) && str_cls && put_extra_arr) {
      jobjectArray arr = env->NewObjectArray(static_cast<jsize>(mimes.size()), str_cls, nullptr);
      if (!android::ClearException(env) && arr) {
        for (size_t i = 0; i < mimes.size(); ++i) {
          jstring s = android::ToJavaString(env, mimes[i]);
          if (s) {
            env->SetObjectArrayElement(arr, static_cast<jsize>(i), s);
            android::ClearException(env);
            env->DeleteLocalRef(s);
          }
        }
        jstring key = android::ToJavaString(env, "android.intent.extra.MIME_TYPES");
        if (key) {
          env->CallObjectMethod(intent, put_extra_arr, key, arr);
          android::ClearException(env);
        }
      }
    }
  }

  if (mode == FileDialogMode::OpenFiles) {
    jmethodID put_extra_bool =
        env->GetMethodID(intent_cls, "putExtra", "(Ljava/lang/String;Z)Landroid/content/Intent;");
    if (!android::ClearException(env) && put_extra_bool) {
      jstring key = android::ToJavaString(env, "android.intent.extra.ALLOW_MULTIPLE");
      if (key) {
        env->CallObjectMethod(intent, put_extra_bool, key, JNI_TRUE);
        android::ClearException(env);
      }
    }
  }

  if (mode == FileDialogMode::SaveFile) {
    std::string title = suggested_name;
    if (!extensions.empty() && extensions.front() != "*" && !title.empty() &&
        title.find('.') == std::string::npos) {
      title += extensions.front();
    }
    if (!title.empty()) {
      jmethodID put_extra_str = env->GetMethodID(
          intent_cls, "putExtra",
          "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;");
      if (!android::ClearException(env) && put_extra_str) {
        jstring key = android::ToJavaString(env, "android.intent.extra.TITLE");
        jstring val = android::ToJavaString(env, title);
        if (key && val) {
          env->CallObjectMethod(intent, put_extra_str, key, val);
          android::ClearException(env);
        }
      }
    }
  }

  return env->PopLocalFrame(intent);
}

void ExtractUrisFromResult(JNIEnv* env,
                           jobject data,
                           jobject context,
                           std::vector<std::string>& out_paths,
                           std::vector<FileDialogSelectedFile>& out_files) {
  if (!env || !data) return;
  if (env->PushLocalFrame(64) != JNI_OK) {
    android::ClearException(env);
    return;
  }

  jclass intent_cls = env->GetObjectClass(data);
  if (android::ClearException(env) || !intent_cls) {
    env->PopLocalFrame(nullptr);
    return;
  }

  auto record_uri = [&](jobject uri_obj) {
    if (!uri_obj) return;
    jclass uri_cls = env->GetObjectClass(uri_obj);
    jmethodID to_str =
        uri_cls ? env->GetMethodID(uri_cls, "toString", "()Ljava/lang/String;") : nullptr;
    if (android::ClearException(env) || !to_str) return;
    auto j_str = static_cast<jstring>(env->CallObjectMethod(uri_obj, to_str));
    if (android::ClearException(env) || !j_str) return;
    std::string uri_str = android::FromJavaString(env, j_str);
    if (uri_str.empty()) return;

    android::UriMetadata meta;
    if (context) {
      android::QueryUriMetadata(env, context, uri_obj, uri_str, meta);
    } else {
      meta.display_name = file_io::ExtractDisplayName(uri_str);
      meta.mime_type = file_io::InferMimeTypeFromName(meta.display_name);
    }

    FileDialogSelectedFile entry;
    entry.name = std::move(meta.display_name);
    entry.mime_type = std::move(meta.mime_type);
    entry.byte_size = meta.byte_size;
    out_paths.push_back(std::move(uri_str));
    out_files.push_back(std::move(entry));
  };

  jmethodID get_clip =
      env->GetMethodID(intent_cls, "getClipData", "()Landroid/content/ClipData;");
  if (!android::ClearException(env) && get_clip) {
    jobject clip = env->CallObjectMethod(data, get_clip);
    if (!android::ClearException(env) && clip) {
      jclass clip_cls = env->GetObjectClass(clip);
      jmethodID get_count = clip_cls ? env->GetMethodID(clip_cls, "getItemCount", "()I") : nullptr;
      jmethodID get_item =
          clip_cls ? env->GetMethodID(clip_cls, "getItemAt", "(I)Landroid/content/ClipData$Item;")
                   : nullptr;
      if (!android::ClearException(env) && get_count && get_item) {
        const jint count = env->CallIntMethod(clip, get_count);
        if (!android::ClearException(env) && count > 0) {
          for (jint i = 0; i < count; ++i) {
            if (env->PushLocalFrame(16) != JNI_OK) {
              android::ClearException(env);
              break;
            }
            jobject item = env->CallObjectMethod(clip, get_item, i);
            if (!android::ClearException(env) && item) {
              jclass item_cls = env->GetObjectClass(item);
              jmethodID get_uri =
                  item_cls ? env->GetMethodID(item_cls, "getUri", "()Landroid/net/Uri;") : nullptr;
              if (!android::ClearException(env) && get_uri) {
                jobject uri_obj = env->CallObjectMethod(item, get_uri);
                if (!android::ClearException(env) && uri_obj) {
                  record_uri(uri_obj);
                }
              }
            }
            env->PopLocalFrame(nullptr);
          }
        }
      }
    }
  }

  if (out_paths.empty()) {
    jmethodID get_data = env->GetMethodID(intent_cls, "getData", "()Landroid/net/Uri;");
    if (!android::ClearException(env) && get_data) {
      jobject uri_obj = env->CallObjectMethod(data, get_data);
      if (!android::ClearException(env) && uri_obj) {
        record_uri(uri_obj);
      }
    }
  }

  env->PopLocalFrame(nullptr);
}

}  // namespace

bool FileDialog::IsSupported() { return true; }

bool FileDialog::IsModeSupported(FileDialogMode mode) {
  return mode == FileDialogMode::OpenFile || mode == FileDialogMode::OpenFiles ||
         mode == FileDialogMode::SaveFile || mode == FileDialogMode::SelectFolder;
}

FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
  Close();
}

bool FileDialog::Impl::Close() {
  std::function<bool()> cancel_fn;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!open || !cancel) {
      return false;
    }
    cancel_fn = std::move(cancel);
  }
  return cancel_fn();
}

bool FileDialog::Impl::Open() {
  if (android::IsMainLooperThread() || IsMainThread()) {
    error = "Use OpenAsync() on the Android UI thread; synchronous Open() would block the Looper";
    result = FileDialogResult::Failed;
    return false;
  }
  std::mutex wait_mutex;
  std::condition_variable cv;
  bool done = false;
  OpenAsync([&](bool) {
    std::lock_guard<std::mutex> lock(wait_mutex);
    done = true;
    cv.notify_all();
  });
  std::unique_lock<std::mutex> lock(wait_mutex);
  cv.wait(lock, [&] { return done; });
  return result == FileDialogResult::Accepted || result == FileDialogResult::Cancelled;
}

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto alive_token = alive;
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

  auto start_on_main = [this, alive_token, cb_shared]() {
    if (!alive_token->load(std::memory_order_acquire)) {
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    if (!android::IsInitialized()) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "Android runtime is not initialized";
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    android::Environment env;
    if (!env) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "Failed to acquire JNIEnv for file dialog";
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    FileDialogMode local_mode;
    std::vector<std::string> local_extensions;
    std::string local_suggested_name;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      local_mode = mode;
      local_extensions = extensions;
      local_suggested_name = suggested_name;
    }

    jobject intent = BuildSafIntent(env.get(), local_mode, local_extensions, local_suggested_name);
    if (!intent) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "Failed to build Android SAF Intent";
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    auto settled = std::make_shared<std::atomic<bool>>(false);
    const int request_code = android::AllocateActivityResultRequest(
        [this, alive_token, cb_shared, settled](JNIEnv* cb_env, int result_code, jobject data) {
          bool expected = false;
          if (!settled->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;
          }
          bool accepted = false;
          if (alive_token->load(std::memory_order_acquire)) {
            std::vector<std::string> new_paths;
            std::vector<FileDialogSelectedFile> new_files;
            if (result_code == kActivityResultOk && data && cb_env) {
              ExtractUrisFromResult(cb_env, data, android::ApplicationContext(), new_paths,
                                    new_files);
            }
            std::lock_guard<std::mutex> lock(state_mutex);
            cancel = {};
            open = false;
            opening = false;
            if (!new_paths.empty()) {
              paths = std::move(new_paths);
              selected_files = std::move(new_files);
              result = FileDialogResult::Accepted;
              error.clear();
              accepted = true;
            } else {
              paths.clear();
              selected_files.clear();
              result = FileDialogResult::Cancelled;
              error.clear();
              accepted = false;
            }
          }
          if (*cb_shared) (*cb_shared)(accepted);
        });

    if (request_code < 0) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "Failed to allocate Android ActivityResult request code";
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    {
      std::lock_guard<std::mutex> lock(state_mutex);
      open = true;
      cancel = [this, alive_token, cb_shared, settled, request_code]() -> bool {
        bool expected = false;
        if (!settled->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
          return false;
        }
        android::CancelActivityResultRequest(request_code);
        if (alive_token->load(std::memory_order_acquire)) {
          std::lock_guard<std::mutex> lock(state_mutex);
          open = false;
          opening = false;
          result = FileDialogResult::Cancelled;
        }
        file_io::DeliverOnMainOrInline([cb_shared]() {
          if (*cb_shared) (*cb_shared)(false);
        });
        return true;
      };
    }

    if (!android::StartActivityForResult(env.get(), intent, request_code)) {
      env.get()->DeleteLocalRef(intent);
      bool expected = false;
      if (settled->compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        android::CancelActivityResultRequest(request_code);
        {
          std::lock_guard<std::mutex> lock(state_mutex);
          cancel = {};
          open = false;
          opening = false;
          result = FileDialogResult::Failed;
          error = "Failed to launch Android SAF picker Activity";
        }
        if (*cb_shared) (*cb_shared)(false);
      }
    } else {
      env.get()->DeleteLocalRef(intent);
    }
  };

  if (android::IsMainLooperThread() || !android::IsInitialized()) {
    start_on_main();
  } else {
    if (!android::Post(std::move(start_on_main))) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        result = FileDialogResult::Failed;
        error = "Failed to dispatch file picker to Android main Looper";
      }
      if (*cb_shared) (*cb_shared)(false);
    }
  }
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::string uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) return -1;
    if (index < selected_files.size() && selected_files[index].byte_size >= 0) {
      return selected_files[index].byte_size;
    }
    if (index >= paths.size()) return -1;
    uri = paths[index];
  }
  if (!android::IsAndroidContentUri(uri)) {
    return file_io::GetPosixFileSize(file_io::UriToLocalPathIfFileScheme(uri));
  }
  android::Environment env;
  jobject ctx = android::ApplicationContext();
  if (!env || !ctx) return -1;
  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(jni);
    return -1;
  }
  int64_t size = -1;
  jobject uri_obj = android::ParseAndroidUri(jni, uri);
  if (uri_obj) {
    android::UriMetadata meta;
    android::QueryUriMetadata(jni, ctx, uri_obj, uri, meta);
    size = meta.byte_size;
  }
  jni->PopLocalFrame(nullptr);
  return size;
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::string uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || index >= paths.size()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    uri = paths[index];
  }

  std::thread([uri, dst = destination_path, cb = std::move(callback)]() mutable {
    bool ok = false;
    if (android::IsAndroidContentUri(uri)) {
      android::Environment env;
      jobject ctx = android::ApplicationContext();
      if (env && ctx) {
        ok = (android::CopyContentUriToPath(env.get(), ctx, uri, dst) == FileReadTextStatus::Ok);
      }
    } else {
      const std::string local_src = file_io::UriToLocalPathIfFileScheme(uri);
      ok = (file_io::StreamCopyPosixFile(local_src, dst) == FileReadTextStatus::Ok);
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string& source_path,
                                                   std::function<void(bool)> callback) const {
  std::string dst_uri;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || paths.empty()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    dst_uri = paths.front();
  }

  std::thread([src = source_path, dst_uri, cb = std::move(callback)]() mutable {
    bool ok = false;
    if (android::IsAndroidContentUri(dst_uri)) {
      android::Environment env;
      jobject ctx = android::ApplicationContext();
      if (env && ctx) {
        ok = android::CopyPathToContentUri(env.get(), ctx, src, dst_uri);
      }
    } else {
      const std::string local_dst = file_io::UriToLocalPathIfFileScheme(dst_uri);
      ok = (file_io::StreamCopyPosixFile(src, local_dst) == FileReadTextStatus::Ok);
    }
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

}  // namespace nativeapi
