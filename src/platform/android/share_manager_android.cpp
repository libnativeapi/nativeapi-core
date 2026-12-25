#include <jni.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../share_manager_impl.h"
#include "android_runtime.h"

namespace nativeapi::share_internal {
namespace {

constexpr jint kFlagGrantReadUriPermission = 0x00000001;
constexpr int kActivityResultOk = -1;
constexpr auto kCancelRecheckDelay = std::chrono::milliseconds(150);

// Loads an application DEX class via ApplicationContext.getClassLoader().loadClass(...)
// so lookups succeed on native/ALooper threads where env->FindClass uses BootClassLoader.
jclass LoadAppClass(JNIEnv* env, jobject context, const char* dotted_name) {
  if (!env || !dotted_name) {
    return nullptr;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }

  jclass resolved = nullptr;
  if (context) {
    jclass ctx_cls = env->GetObjectClass(context);
    jmethodID get_loader =
        ctx_cls ? env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;")
                : nullptr;
    if (!android::ClearException(env) && get_loader) {
      jobject loader = env->CallObjectMethod(context, get_loader);
      if (!android::ClearException(env) && loader) {
        jclass loader_cls = env->GetObjectClass(loader);
        jmethodID load_cls =
            loader_cls ? env->GetMethodID(loader_cls, "loadClass",
                                          "(Ljava/lang/String;)Ljava/lang/Class;")
                       : nullptr;
        jstring j_name = android::ToJavaString(env, dotted_name);
        if (!android::ClearException(env) && load_cls && j_name) {
          resolved = static_cast<jclass>(env->CallObjectMethod(loader, load_cls, j_name));
          if (android::ClearException(env)) {
            resolved = nullptr;
          }
        }
      }
    }
  }

  if (!resolved) {
    std::string slashed(dotted_name);
    for (char& ch : slashed) {
      if (ch == '.') ch = '/';
    }
    resolved = env->FindClass(slashed.c_str());
    if (android::ClearException(env)) {
      resolved = nullptr;
    }
  }

  return static_cast<jclass>(env->PopLocalFrame(resolved));
}

jclass FindHostClass(JNIEnv* env, jobject context) {
  static std::mutex cls_mutex;
  static jclass cached_global = nullptr;
  {
    std::lock_guard<std::mutex> lock(cls_mutex);
    if (cached_global) {
      jclass local = static_cast<jclass>(env->NewLocalRef(cached_global));
      if (!android::ClearException(env) && local) {
        return local;
      }
    }
  }
  jclass resolved = LoadAppClass(env, context, "dev.nativeapi.NativeApiHost");
  if (resolved) {
    std::lock_guard<std::mutex> lock(cls_mutex);
    if (!cached_global) {
      jclass global = static_cast<jclass>(env->NewGlobalRef(resolved));
      if (!android::ClearException(env) && global) {
        cached_global = global;
      }
    }
  }
  return resolved;
}

std::string QueryContextString(JNIEnv* env, jobject context, const char* method_name) {
  if (!env || !context || env->PushLocalFrame(16) != JNI_OK) {
    if (env) android::ClearException(env);
    return {};
  }
  jclass cls = env->GetObjectClass(context);
  jmethodID mid = cls ? env->GetMethodID(cls, method_name, "()Ljava/lang/String;") : nullptr;
  std::string out;
  if (!android::ClearException(env) && mid) {
    auto jstr = static_cast<jstring>(env->CallObjectMethod(context, mid));
    if (!android::ClearException(env) && jstr) {
      out = android::FromJavaString(env, jstr);
    }
  }
  env->PopLocalFrame(nullptr);
  return out;
}

std::string QueryCacheDir(JNIEnv* env, jobject context) {
  if (!env || !context || env->PushLocalFrame(16) != JNI_OK) {
    if (env) android::ClearException(env);
    return {};
  }
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_cache =
      ctx_cls ? env->GetMethodID(ctx_cls, "getCacheDir", "()Ljava/io/File;") : nullptr;
  std::string out;
  if (!android::ClearException(env) && get_cache) {
    jobject dir = env->CallObjectMethod(context, get_cache);
    if (!android::ClearException(env) && dir) {
      jclass file_cls = env->GetObjectClass(dir);
      jmethodID get_path =
          file_cls ? env->GetMethodID(file_cls, "getAbsolutePath", "()Ljava/lang/String;")
                   : nullptr;
      if (!android::ClearException(env) && get_path) {
        auto jpath = static_cast<jstring>(env->CallObjectMethod(dir, get_path));
        if (!android::ClearException(env) && jpath) {
          out = android::FromJavaString(env, jpath);
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return out;
}

bool StageLocalFileIntoShareCache(const std::string& raw_path,
                                  const std::string& share_dir,
                                  std::string& staged_path_out,
                                  std::string& error_out) {
  const std::string local_path = file_io::UriToLocalPathIfFileScheme(raw_path);
  struct stat st {};
  if (local_path.empty() || ::stat(local_path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) ||
      ::access(local_path.c_str(), R_OK) != 0) {
    error_out = "Share file not found or unreadable: " + raw_path;
    return false;
  }

  const std::string display_name = file_io::ExtractDisplayName(local_path);
  const std::string dst_path = GenerateUniqueShareFilePath(share_dir, display_name);
  if (dst_path.empty()) {
    error_out = "Failed to prepare cache staging path for sharing";
    return false;
  }

  // Prefer zero-copy hard link when source and cache reside on the same filesystem.
  if (::link(local_path.c_str(), dst_path.c_str()) == 0) {
    staged_path_out = dst_path;
    return true;
  }

  // Fall back to 64 KB chunked streaming copy.
  const int in_fd = ::open(local_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (in_fd < 0) {
    error_out = "Failed to open share file for staging: " + raw_path;
    return false;
  }
  const int out_fd = ::open(dst_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (out_fd < 0) {
    ::close(in_fd);
    error_out = "Failed to create staged share file in cache directory";
    return false;
  }

  std::vector<char> buffer(file_io::kStreamChunkSize);
  bool copy_ok = true;
  while (true) {
    const ssize_t n = ::read(in_fd, buffer.data(), buffer.size());
    if (n == 0) {
      break;
    }
    if (n < 0) {
      if (errno == EINTR) continue;
      copy_ok = false;
      break;
    }
    ssize_t written = 0;
    while (written < n) {
      const ssize_t w = ::write(out_fd, buffer.data() + written, static_cast<size_t>(n - written));
      if (w < 0) {
        if (errno == EINTR) continue;
        copy_ok = false;
        break;
      }
      written += w;
    }
    if (!copy_ok) {
      break;
    }
  }
  ::close(in_fd);
  ::close(out_fd);

  if (!copy_ok) {
    std::error_code ec;
    std::filesystem::remove(std::filesystem::u8path(dst_path), ec);
    error_out = "Failed to stream share file into cache directory: " + raw_path;
    return false;
  }

  staged_path_out = dst_path;
  return true;
}

// Converts a staged local file under `<cacheDir>/nativeapi_share/` to a content:// Uri via
// FileProvider.getUriForFile(context, "${applicationId}.nativeapi.fileprovider", file).
// Never returns a file:// URI (Android 7.0+ FileUriExposedException redline).
jobject FileToContentUri(JNIEnv* env,
                         jobject context,
                         const std::string& authority,
                         const std::string& staged_path,
                         std::string& error_out) {
  if (!env || !context || env->PushLocalFrame(32) != JNI_OK) {
    if (env) android::ClearException(env);
    error_out = "JNI local frame unavailable for FileProvider lookup";
    return nullptr;
  }

  jclass fp_cls = LoadAppClass(env, context, "androidx.core.content.FileProvider");
  if (!fp_cls) {
    fp_cls = LoadAppClass(env, context, "android.support.v4.content.FileProvider");
  }
  if (!fp_cls) {
    env->PopLocalFrame(nullptr);
    error_out =
        "FileProvider class (androidx.core.content.FileProvider) not found; "
        "add androidx.core and register FileProvider with authority " +
        authority;
    return nullptr;
  }

  jmethodID get_uri = env->GetStaticMethodID(
      fp_cls, "getUriForFile",
      "(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;");
  jclass file_cls = env->FindClass("java/io/File");
  jmethodID file_ctor =
      file_cls ? env->GetMethodID(file_cls, "<init>", "(Ljava/lang/String;)V") : nullptr;
  if (android::ClearException(env) || !get_uri || !file_cls || !file_ctor) {
    env->PopLocalFrame(nullptr);
    error_out = "Failed to resolve FileProvider.getUriForFile JNI signature";
    return nullptr;
  }

  jstring j_path = android::ToJavaString(env, staged_path);
  jstring j_auth = android::ToJavaString(env, authority);
  jobject j_file = j_path ? env->NewObject(file_cls, file_ctor, j_path) : nullptr;
  if (android::ClearException(env) || !j_auth || !j_file) {
    env->PopLocalFrame(nullptr);
    error_out = "Failed to allocate File/authority arguments for FileProvider";
    return nullptr;
  }

  jobject content_uri = env->CallStaticObjectMethod(fp_cls, get_uri, context, j_auth, j_file);
  if (android::ClearException(env) || !content_uri) {
    env->PopLocalFrame(nullptr);
    error_out =
        "FileProvider.getUriForFile failed for authority '" + authority +
        "'; ensure AndroidManifest.xml declares FileProvider with <cache-path "
        "name=\"nativeapi_share\" path=\"nativeapi_share/\"/>";
    return nullptr;
  }

  return env->PopLocalFrame(content_uri);
}

jobject ParseContentUri(JNIEnv* env, const std::string& uri_str) {
  if (!env || env->PushLocalFrame(16) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }
  jclass uri_cls = env->FindClass("android/net/Uri");
  jmethodID parse_mid = uri_cls
                            ? env->GetStaticMethodID(uri_cls, "parse",
                                                     "(Ljava/lang/String;)Landroid/net/Uri;")
                            : nullptr;
  jstring j_str = android::ToJavaString(env, uri_str);
  jobject uri = nullptr;
  if (!android::ClearException(env) && parse_mid && j_str) {
    uri = env->CallStaticObjectMethod(uri_cls, parse_mid, j_str);
    if (android::ClearException(env)) {
      uri = nullptr;
    }
  }
  return env->PopLocalFrame(uri);
}

void CancelHostShareReceiver(int64_t token) {
  if (token == 0 || !android::IsInitialized()) {
    return;
  }
  android::Environment scope;
  if (!scope) {
    return;
  }
  JNIEnv* env = scope.get();
  jobject ctx = android::ApplicationContext();
  if (!ctx || env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return;
  }
  jclass host_cls = FindHostClass(env, ctx);
  if (host_cls) {
    jmethodID cancel_mid = env->GetStaticMethodID(host_cls, "cancelShareChooserReceiver",
                                                  "(Landroid/content/Context;J)V");
    if (!android::ClearException(env) && cancel_mid) {
      env->CallStaticVoidMethod(host_cls, cancel_mid, ctx, static_cast<jlong>(token));
      android::ClearException(env);
    }
  }
  env->PopLocalFrame(nullptr);
}

struct AndroidShareSession : std::enable_shared_from_this<AndroidShareSession> {
  int64_t token = 0;
  int request_code = -1;
  uint64_t lifecycle_token = 0;
  bool has_intent_sender_receiver = false;
  std::atomic<bool> settled{false};
  std::atomic<bool> recheck_scheduled{false};
  std::function<void(const ShareResult&)> callback;

  void Settle(ShareResult result);
  void ScheduleCancelRecheck(bool fallback_result_ok);
};

std::mutex& SessionMutex() {
  static std::mutex m;
  return m;
}

std::unordered_map<int64_t, std::shared_ptr<AndroidShareSession>>& PendingSessions() {
  static std::unordered_map<int64_t, std::shared_ptr<AndroidShareSession>> map;
  return map;
}

int64_t NextShareToken() {
  static std::atomic<int64_t> counter{1};
  return counter.fetch_add(1, std::memory_order_relaxed);
}

void RegisterSession(int64_t token, const std::shared_ptr<AndroidShareSession>& session) {
  std::lock_guard<std::mutex> lock(SessionMutex());
  PendingSessions()[token] = session;
}

std::shared_ptr<AndroidShareSession> TakeSession(int64_t token) {
  std::lock_guard<std::mutex> lock(SessionMutex());
  auto it = PendingSessions().find(token);
  if (it == PendingSessions().end()) {
    return nullptr;
  }
  auto session = std::move(it->second);
  PendingSessions().erase(it);
  return session;
}

void EraseSession(int64_t token) {
  std::lock_guard<std::mutex> lock(SessionMutex());
  PendingSessions().erase(token);
}

void AndroidShareSession::Settle(ShareResult result) {
  bool expected = false;
  if (!settled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
  EraseSession(token);
  if (lifecycle_token != 0) {
    const uint64_t lt = lifecycle_token;
    lifecycle_token = 0;
    android::RemoveActivityLifecycleHandler(lt);
  }
  if (request_code >= 0) {
    const int rc = request_code;
    request_code = -1;
    android::CancelActivityResultRequest(rc);
  }
  if (has_intent_sender_receiver) {
    CancelHostShareReceiver(token);
  }
  auto cb = std::move(callback);
  DeliverShareResult(std::move(cb), std::move(result));
}

void AndroidShareSession::ScheduleCancelRecheck(bool fallback_result_ok) {
  if (settled.load(std::memory_order_acquire)) {
    return;
  }
  bool expected = false;
  if (!recheck_scheduled.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
  auto self = shared_from_this();
  std::thread([self, fallback_result_ok]() {
    std::this_thread::sleep_for(kCancelRecheckDelay);
    auto finish_on_main = [self, fallback_result_ok]() {
      if (self->settled.load(std::memory_order_acquire)) {
        return;
      }
      ShareResult res;
      if (!self->has_intent_sender_receiver && fallback_result_ok) {
        res.status = ShareStatus::Completed;
      } else {
        res.status = ShareStatus::Canceled;
      }
      self->Settle(std::move(res));
    };
    if (!android::Post(finish_on_main)) {
      finish_on_main();
    }
  }).detach();
}

void LaunchShareOnMain(ShareContent content,
                       std::function<void(const ShareResult&)> callback) {
  if (!android::IsInitialized()) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Android runtime is not initialized";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  android::Environment scope;
  if (!scope) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to attach JNIEnv for sharing";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  JNIEnv* env = scope.get();
  jobject app_context = android::ApplicationContext();
  if (!app_context) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Android ApplicationContext is unavailable";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  if (env->PushLocalFrame(96) != JNI_OK) {
    android::ClearException(env);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to allocate JNI local frame for sharing";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  const std::string cache_root = QueryCacheDir(env, app_context);
  const std::string share_dir = MakeShareCacheDirectory(cache_root);
  CleanupStaleShareCacheDir(share_dir);

  const std::string pkg_name = QueryContextString(env, app_context, "getPackageName");
  const std::string authority = pkg_name + ".nativeapi.fileprovider";

  std::vector<jobject> content_uris;
  std::string stage_error;

  if (content.image) {
    if (share_dir.empty()) {
      env->PopLocalFrame(nullptr);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Android cache directory is unavailable for image sharing";
      DeliverShareResult(std::move(callback), std::move(failed));
      return;
    }
    const std::string png_path = GenerateUniqueShareFilePath(share_dir, "image.png");
    if (png_path.empty() || !content.image->SaveToFile(png_path)) {
      env->PopLocalFrame(nullptr);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = "Failed to encode in-memory image to temporary PNG for sharing";
      DeliverShareResult(std::move(callback), std::move(failed));
      return;
    }
    jobject uri = FileToContentUri(env, app_context, authority, png_path, stage_error);
    if (!uri) {
      env->PopLocalFrame(nullptr);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = std::move(stage_error);
      DeliverShareResult(std::move(callback), std::move(failed));
      return;
    }
    content_uris.push_back(uri);
  }

  for (const auto& path : content.file_paths) {
    if (path.empty()) {
      continue;
    }
    jobject uri = nullptr;
    if (file_io::StartsWithCaseInsensitive(path, "content://")) {
      uri = ParseContentUri(env, path);
      if (!uri) {
        stage_error = "Invalid content:// URI: " + path;
      }
    } else {
      if (share_dir.empty()) {
        stage_error = "Android cache directory is unavailable for file staging";
      } else {
        std::string staged_path;
        if (StageLocalFileIntoShareCache(path, share_dir, staged_path, stage_error)) {
          uri = FileToContentUri(env, app_context, authority, staged_path, stage_error);
        }
      }
    }
    if (!uri) {
      env->PopLocalFrame(nullptr);
      ShareResult failed;
      failed.status = ShareStatus::Failed;
      failed.error_message = std::move(stage_error);
      DeliverShareResult(std::move(callback), std::move(failed));
      return;
    }
    content_uris.push_back(uri);
  }

  jclass intent_cls = env->FindClass("android/content/Intent");
  jmethodID intent_ctor =
      intent_cls ? env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;)V") : nullptr;
  if (android::ClearException(env) || !intent_cls || !intent_ctor) {
    env->PopLocalFrame(nullptr);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to resolve android.content.Intent";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  const bool is_multiple = content_uris.size() > 1;
  const char* action =
      is_multiple ? "android.intent.action.SEND_MULTIPLE" : "android.intent.action.SEND";
  jstring j_action = android::ToJavaString(env, action);
  jobject send_intent = j_action ? env->NewObject(intent_cls, intent_ctor, j_action) : nullptr;
  if (android::ClearException(env) || !send_intent) {
    env->PopLocalFrame(nullptr);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to construct share Intent";
    DeliverShareResult(std::move(callback), std::move(failed));
    return;
  }

  // MIME type
  const std::string mime_type = NormalizeShareMimeType(content);
  jmethodID set_type =
      env->GetMethodID(intent_cls, "setType", "(Ljava/lang/String;)Landroid/content/Intent;");
  if (!android::ClearException(env) && set_type) {
    jstring j_mime = android::ToJavaString(env, mime_type);
    if (j_mime) {
      env->CallObjectMethod(send_intent, set_type, j_mime);
      android::ClearException(env);
    }
  }

  jmethodID put_extra_str = env->GetMethodID(
      intent_cls, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;");
  const std::string combined_text = CombineTextAndUrl(content.text, content.url);
  if (!combined_text.empty() && !android::ClearException(env) && put_extra_str) {
    jstring key = android::ToJavaString(env, "android.intent.extra.TEXT");
    jstring val = android::ToJavaString(env, combined_text);
    if (key && val) {
      env->CallObjectMethod(send_intent, put_extra_str, key, val);
      android::ClearException(env);
    }
  }

  if (HasNonEmptyText(content.title) && !android::ClearException(env) && put_extra_str) {
    jstring j_title = android::ToJavaString(env, *content.title);
    jstring subj_key = android::ToJavaString(env, "android.intent.extra.SUBJECT");
    jstring title_key = android::ToJavaString(env, "android.intent.extra.TITLE");
    if (j_title && subj_key) {
      env->CallObjectMethod(send_intent, put_extra_str, subj_key, j_title);
      android::ClearException(env);
    }
    if (j_title && title_key) {
      env->CallObjectMethod(send_intent, put_extra_str, title_key, j_title);
      android::ClearException(env);
    }
  }

  // Attach content:// URIs + ClipData (required for Android 10+ Sharesheet previews) +
  // FLAG_GRANT_READ_URI_PERMISSION.
  if (!content_uris.empty()) {
    jmethodID add_flags =
        env->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;");
    if (!android::ClearException(env) && add_flags) {
      env->CallObjectMethod(send_intent, add_flags, kFlagGrantReadUriPermission);
      android::ClearException(env);
    }

    if (is_multiple) {
      jclass list_cls = env->FindClass("java/util/ArrayList");
      jmethodID list_ctor = list_cls ? env->GetMethodID(list_cls, "<init>", "(I)V") : nullptr;
      jmethodID list_add =
          list_cls ? env->GetMethodID(list_cls, "add", "(Ljava/lang/Object;)Z") : nullptr;
      jmethodID put_parcelable_list = env->GetMethodID(
          intent_cls, "putParcelableArrayListExtra",
          "(Ljava/lang/String;Ljava/util/ArrayList;)Landroid/content/Intent;");
      if (!android::ClearException(env) && list_cls && list_ctor && list_add &&
          put_parcelable_list) {
        jobject arr =
            env->NewObject(list_cls, list_ctor, static_cast<jint>(content_uris.size()));
        if (!android::ClearException(env) && arr) {
          for (jobject uri : content_uris) {
            env->CallBooleanMethod(arr, list_add, uri);
            android::ClearException(env);
          }
          jstring key = android::ToJavaString(env, "android.intent.extra.STREAM");
          if (key) {
            env->CallObjectMethod(send_intent, put_parcelable_list, key, arr);
            android::ClearException(env);
          }
        }
      }
    } else {
      jmethodID put_parcelable = env->GetMethodID(
          intent_cls, "putExtra",
          "(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;");
      if (!android::ClearException(env) && put_parcelable) {
        jstring key = android::ToJavaString(env, "android.intent.extra.STREAM");
        if (key) {
          env->CallObjectMethod(send_intent, put_parcelable, key, content_uris.front());
          android::ClearException(env);
        }
      }
    }

    // Populate ClipData with all content:// URIs for Android 10+ thumbnails & grant propagation.
    jclass clip_cls = env->FindClass("android/content/ClipData");
    jclass item_cls = env->FindClass("android/content/ClipData$Item");
    jmethodID new_raw_uri =
        clip_cls ? env->GetStaticMethodID(
                       clip_cls, "newRawUri",
                       "(Ljava/lang/CharSequence;Landroid/net/Uri;)Landroid/content/ClipData;")
                 : nullptr;
    jmethodID item_ctor =
        item_cls ? env->GetMethodID(item_cls, "<init>", "(Landroid/net/Uri;)V") : nullptr;
    jmethodID add_item =
        clip_cls ? env->GetMethodID(clip_cls, "addItem", "(Landroid/content/ClipData$Item;)V")
                 : nullptr;
    jmethodID set_clip =
        env->GetMethodID(intent_cls, "setClipData", "(Landroid/content/ClipData;)V");
    if (!android::ClearException(env) && clip_cls && new_raw_uri && set_clip) {
      jstring j_label = HasNonEmptyText(content.title) ? android::ToJavaString(env, *content.title)
                                                       : android::ToJavaString(env, "Share");
      jobject clip_data =
          env->CallStaticObjectMethod(clip_cls, new_raw_uri, j_label, content_uris.front());
      if (!android::ClearException(env) && clip_data) {
        if (item_cls && item_ctor && add_item) {
          for (size_t i = 1; i < content_uris.size(); ++i) {
            jobject item = env->NewObject(item_cls, item_ctor, content_uris[i]);
            if (!android::ClearException(env) && item) {
              env->CallVoidMethod(clip_data, add_item, item);
              android::ClearException(env);
              env->DeleteLocalRef(item);
            }
          }
        }
        env->CallVoidMethod(send_intent, set_clip, clip_data);
        android::ClearException(env);
      }
    }
  }

  auto session = std::make_shared<AndroidShareSession>();
  session->token = NextShareToken();
  session->callback = std::move(callback);
  RegisterSession(session->token, session);

  jstring j_chooser_title =
      HasNonEmptyText(content.title) ? android::ToJavaString(env, *content.title) : nullptr;
  jobject chooser_intent = nullptr;

  // Prefer NativeApiHost.createShareChooserIntent (API 22+ IntentSender + BroadcastReceiver).
  jclass host_cls = FindHostClass(env, app_context);
  if (host_cls) {
    jmethodID create_chooser_mid = env->GetStaticMethodID(
        host_cls, "createShareChooserIntent",
        "(Landroid/content/Context;JLandroid/content/Intent;Ljava/lang/String;)"
        "Landroid/content/Intent;");
    if (!android::ClearException(env) && create_chooser_mid) {
      chooser_intent = env->CallStaticObjectMethod(
          host_cls, create_chooser_mid, app_context, static_cast<jlong>(session->token),
          send_intent, j_chooser_title);
      if (!android::ClearException(env) && chooser_intent) {
        session->has_intent_sender_receiver = true;
      } else {
        chooser_intent = nullptr;
      }
    }
  }

  // Fallback for pure-C++ ANativeActivity hosts without NativeApiHost.
  if (!chooser_intent) {
    jmethodID create_chooser = env->GetStaticMethodID(
        intent_cls, "createChooser",
        "(Landroid/content/Intent;Ljava/lang/CharSequence;)Landroid/content/Intent;");
    if (!android::ClearException(env) && create_chooser) {
      chooser_intent =
          env->CallStaticObjectMethod(intent_cls, create_chooser, send_intent, j_chooser_title);
      if (android::ClearException(env)) {
        chooser_intent = nullptr;
      }
    }
  }

  if (!chooser_intent) {
    env->PopLocalFrame(nullptr);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to construct Android share chooser Intent";
    session->Settle(std::move(failed));
    return;
  }

  // Observe Activity.onResume() so dismissing the share sheet without selecting a target
  // deterministically settles as Canceled after a 150 ms recheck.
  session->lifecycle_token = android::AddActivityLifecycleHandler(
      [session](JNIEnv*, jobject, android::ActivityLifecycle event) {
        if (event == android::ActivityLifecycle::Resumed) {
          session->ScheduleCancelRecheck(false);
        }
      });

  session->request_code = android::AllocateActivityResultRequest(
      [session](JNIEnv*, int result_code, jobject) {
        session->ScheduleCancelRecheck(result_code == kActivityResultOk);
      });
  if (session->request_code < 0) {
    env->PopLocalFrame(nullptr);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to allocate Android activity result request code";
    session->Settle(std::move(failed));
    return;
  }

  if (!android::StartActivityForResult(env, chooser_intent, session->request_code)) {
    env->PopLocalFrame(nullptr);
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to launch Android share chooser (no active Activity)";
    session->Settle(std::move(failed));
    return;
  }

  env->PopLocalFrame(nullptr);
}

}  // namespace

bool PlatformIsSupported() { return true; }

void PlatformShare(const ShareContent& content,
                   std::optional<Rectangle> anchor_rect,
                   std::function<void(const ShareResult&)> callback) {
  (void)anchor_rect;
  auto content_copy = content;
  auto cb_shared =
      std::make_shared<std::function<void(const ShareResult&)>>(std::move(callback));

  if (!android::IsInitialized()) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Android runtime is not initialized";
    DeliverShareResult(std::move(*cb_shared), std::move(failed));
    return;
  }

  if (android::IsMainLooperThread()) {
    LaunchShareOnMain(std::move(content_copy), std::move(*cb_shared));
    return;
  }

  if (!android::Post([content_copy = std::move(content_copy), cb_shared]() mutable {
        LaunchShareOnMain(std::move(content_copy), std::move(*cb_shared));
      })) {
    ShareResult failed;
    failed.status = ShareStatus::Failed;
    failed.error_message = "Failed to dispatch share request onto Android main thread";
    DeliverShareResult(std::move(*cb_shared), std::move(failed));
  }
}

}  // namespace nativeapi::share_internal

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeDispatchShareChosen(JNIEnv* env,
                                                           jclass,
                                                           jlong token,
                                                           jstring chosen_component) {
  auto session = nativeapi::share_internal::TakeSession(static_cast<int64_t>(token));
  if (!session) {
    return;
  }
  nativeapi::ShareResult result;
  result.status = nativeapi::ShareStatus::Completed;
  if (env && chosen_component) {
    result.chosen_target = nativeapi::android::FromJavaString(env, chosen_component);
  }
  session->Settle(std::move(result));
}
