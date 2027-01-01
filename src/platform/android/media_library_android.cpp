#include <jni.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_library.h"
#include "../../media_library_internal.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

using detail::OnceMediaSaveCallback;

constexpr jint kPermissionGranted = 0;
constexpr const char* kWriteExternalStoragePerm = "android.permission.WRITE_EXTERNAL_STORAGE";

int GetSdkInt(JNIEnv* env) {
  static std::atomic<int> cached_sdk{0};
  int val = cached_sdk.load(std::memory_order_relaxed);
  if (val > 0 || !env) {
    return val;
  }
  jclass version_cls = env->FindClass("android/os/Build$VERSION");
  if (!android::ClearException(env) && version_cls) {
    jfieldID fid = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
    if (!android::ClearException(env) && fid) {
      val = static_cast<int>(env->GetStaticIntField(version_cls, fid));
      if (!android::ClearException(env) && val > 0) {
        cached_sdk.store(val, std::memory_order_relaxed);
      }
    }
    env->DeleteLocalRef(version_cls);
  }
  return val;
}

bool CheckWriteStoragePermission(JNIEnv* env, jobject context, int sdk_int) {
  if (!env || !context) {
    return false;
  }
  if (sdk_int < 23) {
    return true;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  jmethodID check_self = env->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !check_self) {
    return false;
  }
  jstring perm = android::ToJavaString(env, kWriteExternalStoragePerm);
  if (!perm) {
    return false;
  }
  const jint res = env->CallIntMethod(context, check_self, perm);
  env->DeleteLocalRef(perm);
  if (android::ClearException(env)) {
    return false;
  }
  return res == kPermissionGranted;
}

void CloseOutputStreamQuietly(JNIEnv* env, jobject stream) {
  if (!env || !stream) {
    return;
  }
  jclass cls = env->GetObjectClass(stream);
  if (!android::ClearException(env) && cls) {
    jmethodID flush_m = env->GetMethodID(cls, "flush", "()V");
    if (!android::ClearException(env) && flush_m) {
      env->CallVoidMethod(stream, flush_m);
      android::ClearException(env);
    }
    jmethodID close_m = env->GetMethodID(cls, "close", "()V");
    if (!android::ClearException(env) && close_m) {
      env->CallVoidMethod(stream, close_m);
      android::ClearException(env);
    }
    env->DeleteLocalRef(cls);
  }
}

void DeleteMediaStoreUriQuietly(JNIEnv* env, jobject resolver, jobject uri) {
  if (!env || !resolver || !uri) {
    return;
  }
  jclass res_cls = env->GetObjectClass(resolver);
  if (!android::ClearException(env) && res_cls) {
    jmethodID del_m = env->GetMethodID(
        res_cls, "delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I");
    if (!android::ClearException(env) && del_m) {
      env->CallIntMethod(resolver, del_m, uri, nullptr, nullptr);
      android::ClearException(env);
    }
    env->DeleteLocalRef(res_cls);
  }
}

bool PutContentValueString(JNIEnv* env,
                           jobject values,
                           jmethodID put_string,
                           const char* key,
                           const std::string& val) {
  jstring jkey = android::ToJavaString(env, key);
  jstring jval = android::ToJavaString(env, val);
  if (!jkey || !jval) {
    if (jkey) env->DeleteLocalRef(jkey);
    if (jval) env->DeleteLocalRef(jval);
    return false;
  }
  env->CallVoidMethod(values, put_string, jkey, jval);
  env->DeleteLocalRef(jkey);
  env->DeleteLocalRef(jval);
  return !android::ClearException(env);
}

bool PutContentValueInt(JNIEnv* env,
                        jobject values,
                        jmethodID put_int,
                        const char* key,
                        jint val) {
  jclass int_cls = env->FindClass("java/lang/Integer");
  if (android::ClearException(env) || !int_cls) {
    return false;
  }
  jmethodID value_of = env->GetStaticMethodID(int_cls, "valueOf", "(I)Ljava/lang/Integer;");
  jobject boxed = (!android::ClearException(env) && value_of)
                      ? env->CallStaticObjectMethod(int_cls, value_of, val)
                      : nullptr;
  env->DeleteLocalRef(int_cls);
  if (android::ClearException(env) || !boxed) {
    return false;
  }
  jstring jkey = android::ToJavaString(env, key);
  if (!jkey) {
    env->DeleteLocalRef(boxed);
    return false;
  }
  env->CallVoidMethod(values, put_int, jkey, boxed);
  env->DeleteLocalRef(jkey);
  env->DeleteLocalRef(boxed);
  return !android::ClearException(env);
}

bool WriteImageToJavaOutputStream(JNIEnv* env,
                                  const std::shared_ptr<Image>& image,
                                  jobject output_stream,
                                  std::string& error_message) {
  jobject bitmap = image ? static_cast<jobject>(image->GetNativeObject()) : nullptr;
  if (!bitmap) {
    error_message = "Image has no native Android Bitmap";
    return false;
  }
  jclass bitmap_cls = env->GetObjectClass(bitmap);
  jclass format_cls = env->FindClass("android/graphics/Bitmap$CompressFormat");
  if (android::ClearException(env) || !bitmap_cls || !format_cls) {
    if (bitmap_cls) env->DeleteLocalRef(bitmap_cls);
    if (format_cls) env->DeleteLocalRef(format_cls);
    error_message = "Failed to resolve Android Bitmap classes";
    return false;
  }
  jfieldID png_field =
      env->GetStaticFieldID(format_cls, "PNG", "Landroid/graphics/Bitmap$CompressFormat;");
  jmethodID compress_m =
      env->GetMethodID(bitmap_cls, "compress",
                       "(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z");
  jobject png_format = (!android::ClearException(env) && png_field)
                           ? env->GetStaticObjectField(format_cls, png_field)
                           : nullptr;
  bool ok = false;
  if (!android::ClearException(env) && compress_m && png_format) {
    ok = env->CallBooleanMethod(bitmap, compress_m, png_format, static_cast<jint>(100),
                                output_stream) == JNI_TRUE;
    if (android::ClearException(env)) {
      ok = false;
    }
  }
  if (png_format) env->DeleteLocalRef(png_format);
  env->DeleteLocalRef(format_cls);
  env->DeleteLocalRef(bitmap_cls);
  if (!ok) {
    error_message = "Bitmap.compress(PNG) to MediaStore OutputStream failed";
  }
  return ok;
}

bool StreamFileToJavaOutputStream(JNIEnv* env,
                                  const std::string& file_path,
                                  jobject output_stream,
                                  std::string& error_message) {
  std::ifstream in(std::filesystem::u8path(file_path), std::ios::binary);
  if (!in.is_open()) {
    error_message = "Failed to open source file for reading";
    return false;
  }
  jclass os_cls = env->GetObjectClass(output_stream);
  if (android::ClearException(env) || !os_cls) {
    error_message = "Failed to inspect OutputStream class";
    return false;
  }
  jmethodID write_m = env->GetMethodID(os_cls, "write", "([BII)V");
  env->DeleteLocalRef(os_cls);
  if (android::ClearException(env) || !write_m) {
    error_message = "Failed to resolve OutputStream.write([BII)V";
    return false;
  }

  const jsize chunk_size = static_cast<jsize>(detail::kMediaStreamBufferSize);
  jbyteArray jbuf = env->NewByteArray(chunk_size);
  if (android::ClearException(env) || !jbuf) {
    error_message = "Failed to allocate 64 KB JNI transfer buffer";
    return false;
  }

  std::vector<char> cbuf(detail::kMediaStreamBufferSize);
  bool ok = true;
  while (in) {
    in.read(cbuf.data(), static_cast<std::streamsize>(cbuf.size()));
    const std::streamsize count = in.gcount();
    if (count > 0) {
      env->SetByteArrayRegion(jbuf, 0, static_cast<jsize>(count),
                              reinterpret_cast<const jbyte*>(cbuf.data()));
      if (android::ClearException(env)) {
        ok = false;
        error_message = "Failed copying bytes to JNI buffer";
        break;
      }
      env->CallVoidMethod(output_stream, write_m, jbuf, static_cast<jint>(0),
                          static_cast<jint>(count));
      if (android::ClearException(env)) {
        ok = false;
        error_message = "OutputStream.write threw an exception";
        break;
      }
    }
  }
  if (ok && in.bad()) {
    ok = false;
    error_message = "Error while reading source file";
  }

  env->DeleteLocalRef(jbuf);
  return ok;
}

// API 29+ (Android 10+): Zero-permission scoped storage MediaStore insert with IS_PENDING.
MediaSaveResult SaveViaMediaStoreApi29(JNIEnv* env,
                                       jobject context,
                                       const std::shared_ptr<Image>& image,
                                       const std::string& file_path,
                                       const std::string& album_name,
                                       bool is_video) {
  MediaSaveResult result;
  const bool from_image = (image != nullptr);
  const std::string display_name = from_image ? detail::ExtractDisplayName("", false)
                                              : detail::ExtractDisplayName(file_path, is_video);
  const std::string mime_type =
      from_image ? std::string("image/png") : detail::InferMimeType(file_path, is_video);
  const std::string relative_path = detail::BuildAndroidRelativePath(is_video, album_name);

  // Acquire ContentResolver.
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_resolver =
      ctx_cls ? env->GetMethodID(ctx_cls, "getContentResolver", "()Landroid/content/ContentResolver;")
              : nullptr;
  jobject resolver = (!android::ClearException(env) && get_resolver)
                         ? env->CallObjectMethod(context, get_resolver)
                         : nullptr;
  if (ctx_cls) env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !resolver) {
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to obtain Android ContentResolver";
    return result;
  }

  // Resolve MediaStore collection URI.
  const char* media_cls_name =
      is_video ? "android/provider/MediaStore$Video$Media"
               : "android/provider/MediaStore$Images$Media";
  jclass media_cls = env->FindClass(media_cls_name);
  jfieldID uri_field =
      media_cls ? env->GetStaticFieldID(media_cls, "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;")
                : nullptr;
  jobject collection_uri = (!android::ClearException(env) && uri_field)
                               ? env->GetStaticObjectField(media_cls, uri_field)
                               : nullptr;
  if (media_cls) env->DeleteLocalRef(media_cls);
  if (android::ClearException(env) || !collection_uri) {
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to resolve MediaStore EXTERNAL_CONTENT_URI";
    return result;
  }

  // Populate ContentValues with IS_PENDING = 1.
  jclass cv_cls = env->FindClass("android/content/ContentValues");
  jmethodID cv_ctor = cv_cls ? env->GetMethodID(cv_cls, "<init>", "()V") : nullptr;
  jmethodID put_str =
      cv_cls ? env->GetMethodID(cv_cls, "put", "(Ljava/lang/String;Ljava/lang/String;)V") : nullptr;
  jmethodID put_int =
      cv_cls ? env->GetMethodID(cv_cls, "put", "(Ljava/lang/String;Ljava/lang/Integer;)V")
             : nullptr;
  jobject values = (!android::ClearException(env) && cv_ctor) ? env->NewObject(cv_cls, cv_ctor)
                                                              : nullptr;
  if (android::ClearException(env) || !values || !put_str || !put_int) {
    if (values) env->DeleteLocalRef(values);
    if (cv_cls) env->DeleteLocalRef(cv_cls);
    env->DeleteLocalRef(collection_uri);
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to construct Android ContentValues";
    return result;
  }

  const bool cv_ok = PutContentValueString(env, values, put_str, "_display_name", display_name) &&
                     PutContentValueString(env, values, put_str, "mime_type", mime_type) &&
                     PutContentValueString(env, values, put_str, "relative_path", relative_path) &&
                     PutContentValueInt(env, values, put_int, "is_pending", 1);
  if (!cv_ok) {
    env->DeleteLocalRef(values);
    env->DeleteLocalRef(cv_cls);
    env->DeleteLocalRef(collection_uri);
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "Failed to populate ContentValues for MediaStore insert";
    return result;
  }

  jclass res_cls = env->GetObjectClass(resolver);
  jmethodID insert_m =
      res_cls ? env->GetMethodID(res_cls, "insert",
                                 "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;")
              : nullptr;
  jmethodID open_os_m =
      res_cls ? env->GetMethodID(res_cls, "openOutputStream",
                                 "(Landroid/net/Uri;)Ljava/io/OutputStream;")
              : nullptr;
  jmethodID update_m =
      res_cls ? env->GetMethodID(
                    res_cls, "update",
                    "(Landroid/net/Uri;Landroid/content/ContentValues;Ljava/lang/String;[Ljava/lang/String;)I")
              : nullptr;

  jobject asset_uri = (!android::ClearException(env) && insert_m)
                          ? env->CallObjectMethod(resolver, insert_m, collection_uri, values)
                          : nullptr;
  env->DeleteLocalRef(values);
  env->DeleteLocalRef(collection_uri);

  if (android::ClearException(env) || !asset_uri) {
    if (res_cls) env->DeleteLocalRef(res_cls);
    env->DeleteLocalRef(cv_cls);
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "ContentResolver.insert failed";
    return result;
  }

  jobject output_stream = (!android::ClearException(env) && open_os_m)
                              ? env->CallObjectMethod(resolver, open_os_m, asset_uri)
                              : nullptr;
  if (android::ClearException(env) || !output_stream) {
    DeleteMediaStoreUriQuietly(env, resolver, asset_uri);
    env->DeleteLocalRef(asset_uri);
    if (res_cls) env->DeleteLocalRef(res_cls);
    env->DeleteLocalRef(cv_cls);
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = "ContentResolver.openOutputStream failed";
    return result;
  }

  std::string write_error;
  const bool wrote = from_image
                         ? WriteImageToJavaOutputStream(env, image, output_stream, write_error)
                         : StreamFileToJavaOutputStream(env, file_path, output_stream, write_error);
  CloseOutputStreamQuietly(env, output_stream);
  env->DeleteLocalRef(output_stream);

  if (!wrote) {
    DeleteMediaStoreUriQuietly(env, resolver, asset_uri);
    env->DeleteLocalRef(asset_uri);
    if (res_cls) env->DeleteLocalRef(res_cls);
    env->DeleteLocalRef(cv_cls);
    env->DeleteLocalRef(resolver);
    result.status = MediaSaveStatus::IoError;
    result.error_message = std::move(write_error);
    return result;
  }

  // Flip IS_PENDING back to 0 so the asset immediately appears in system galleries.
  jobject commit_values = env->NewObject(cv_cls, cv_ctor);
  if (!android::ClearException(env) && commit_values) {
    if (PutContentValueInt(env, commit_values, put_int, "is_pending", 0) && update_m) {
      env->CallIntMethod(resolver, update_m, asset_uri, commit_values, nullptr, nullptr);
      android::ClearException(env);
    }
    env->DeleteLocalRef(commit_values);
  }

  // Convert Uri.toString() for result.asset_uri.
  std::string uri_str;
  jclass uri_cls = env->GetObjectClass(asset_uri);
  jmethodID to_str_m =
      uri_cls ? env->GetMethodID(uri_cls, "toString", "()Ljava/lang/String;") : nullptr;
  if (!android::ClearException(env) && to_str_m) {
    jstring juri = static_cast<jstring>(env->CallObjectMethod(asset_uri, to_str_m));
    if (!android::ClearException(env) && juri) {
      uri_str = android::FromJavaString(env, juri);
      env->DeleteLocalRef(juri);
    }
  }
  if (uri_cls) env->DeleteLocalRef(uri_cls);
  env->DeleteLocalRef(asset_uri);
  if (res_cls) env->DeleteLocalRef(res_cls);
  env->DeleteLocalRef(cv_cls);
  env->DeleteLocalRef(resolver);

  result.status = MediaSaveStatus::Ok;
  result.asset_uri = std::move(uri_str);
  return result;
}

std::string ResolveLegacyPublicMediaDir(JNIEnv* env, bool is_video) {
  jclass env_cls = env->FindClass("android/os/Environment");
  if (android::ClearException(env) || !env_cls) {
    return {};
  }
  const char* field_name = is_video ? "DIRECTORY_MOVIES" : "DIRECTORY_PICTURES";
  jfieldID dir_field = env->GetStaticFieldID(env_cls, field_name, "Ljava/lang/String;");
  jmethodID get_dir = env->GetStaticMethodID(
      env_cls, "getExternalStoragePublicDirectory", "(Ljava/lang/String;)Ljava/io/File;");
  jstring dir_type = (!android::ClearException(env) && dir_field)
                         ? static_cast<jstring>(env->GetStaticObjectField(env_cls, dir_field))
                         : nullptr;
  jobject file_obj = (!android::ClearException(env) && get_dir && dir_type)
                         ? env->CallStaticObjectMethod(env_cls, get_dir, dir_type)
                         : nullptr;
  if (dir_type) env->DeleteLocalRef(dir_type);
  env->DeleteLocalRef(env_cls);
  if (android::ClearException(env) || !file_obj) {
    return {};
  }

  std::string path;
  jclass file_cls = env->GetObjectClass(file_obj);
  jmethodID get_abs =
      file_cls ? env->GetMethodID(file_cls, "getAbsolutePath", "()Ljava/lang/String;") : nullptr;
  if (!android::ClearException(env) && get_abs) {
    jstring jpath = static_cast<jstring>(env->CallObjectMethod(file_obj, get_abs));
    if (!android::ClearException(env) && jpath) {
      path = android::FromJavaString(env, jpath);
      env->DeleteLocalRef(jpath);
    }
  }
  if (file_cls) env->DeleteLocalRef(file_cls);
  env->DeleteLocalRef(file_obj);
  return path;
}

void TriggerMediaScanner(JNIEnv* env,
                         jobject context,
                         const std::string& abs_path,
                         const std::string& mime_type) {
  if (!env || !context || abs_path.empty()) {
    return;
  }
  jclass scanner_cls = env->FindClass("android/media/MediaScannerConnection");
  jclass str_cls = env->FindClass("java/lang/String");
  if (android::ClearException(env) || !scanner_cls || !str_cls) {
    if (scanner_cls) env->DeleteLocalRef(scanner_cls);
    if (str_cls) env->DeleteLocalRef(str_cls);
    return;
  }
  jmethodID scan_m = env->GetStaticMethodID(
      scanner_cls, "scanFile",
      "(Landroid/content/Context;[Ljava/lang/String;[Ljava/lang/String;"
      "Landroid/media/MediaScannerConnection$OnScanCompletedListener;)V");
  if (!android::ClearException(env) && scan_m) {
    jobjectArray paths = env->NewObjectArray(1, str_cls, nullptr);
    jobjectArray mimes = env->NewObjectArray(1, str_cls, nullptr);
    jstring jpath = android::ToJavaString(env, abs_path);
    jstring jmime = android::ToJavaString(env, mime_type);
    if (!android::ClearException(env) && paths && mimes && jpath && jmime) {
      env->SetObjectArrayElement(paths, 0, jpath);
      env->SetObjectArrayElement(mimes, 0, jmime);
      env->CallStaticVoidMethod(scanner_cls, scan_m, context, paths, mimes, nullptr);
      android::ClearException(env);
    }
    if (jmime) env->DeleteLocalRef(jmime);
    if (jpath) env->DeleteLocalRef(jpath);
    if (mimes) env->DeleteLocalRef(mimes);
    if (paths) env->DeleteLocalRef(paths);
  }
  env->DeleteLocalRef(str_cls);
  env->DeleteLocalRef(scanner_cls);
}

// API 24-28 fallback: save into external public Pictures/Movies + MediaScannerConnection.scanFile.
MediaSaveResult SaveViaLegacyExternalStorage(JNIEnv* env,
                                             jobject context,
                                             const std::shared_ptr<Image>& image,
                                             const std::string& file_path,
                                             const std::string& album_name,
                                             bool is_video) {
  const std::string base_dir = ResolveLegacyPublicMediaDir(env, is_video);
  if (base_dir.empty()) {
    return {MediaSaveStatus::IoError, {}, "Failed to resolve external public media directory"};
  }
  MediaSaveResult res =
      image ? detail::SaveMediaImageToDesktopDirectory(image, base_dir, album_name)
            : detail::SaveMediaFileToDesktopDirectory(file_path, base_dir, album_name, is_video);
  if (res.status == MediaSaveStatus::Ok && res.asset_uri.rfind("file://", 0) == 0) {
    const std::string scan_path = detail::DecodeFileUriPath(res.asset_uri);
    const std::string mime =
        image ? std::string("image/png") : detail::InferMimeType(file_path, is_video);
    TriggerMediaScanner(env, context, scan_path, mime);
  }
  return res;
}

void DispatchAndroidSave(std::shared_ptr<Image> image,
                         std::string file_path,
                         std::string album_name,
                         bool is_video,
                         OnceMediaSaveCallback once) {
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    once.Complete(MediaSaveStatus::IoError, {}, "Android runtime is not initialized");
    return;
  }

  std::thread([image = std::move(image), file_path = std::move(file_path),
               album_name = std::move(album_name), is_video, once]() mutable {
    if (!image) {
      std::string err;
      if (!detail::ValidateReadableRegularFile(file_path, err)) {
        once.Complete(MediaSaveStatus::IoError, {}, err);
        return;
      }
    }

    android::Environment scope;
    if (!scope) {
      once.Complete(MediaSaveStatus::IoError, {}, "Failed to attach JNIEnv on worker thread");
      return;
    }
    JNIEnv* env = scope.get();
    jobject context = android::ApplicationContext();
    if (!context) {
      once.Complete(MediaSaveStatus::IoError, {}, "Android ApplicationContext unavailable");
      return;
    }

    const int sdk_int = GetSdkInt(env);
    if (sdk_int >= 29) {
      once.Complete(SaveViaMediaStoreApi29(env, context, image, file_path, album_name, is_video));
      return;
    }

    if (CheckWriteStoragePermission(env, context, sdk_int)) {
      once.Complete(
          SaveViaLegacyExternalStorage(env, context, image, file_path, album_name, is_video));
      return;
    }

    // On API <= 28, attempt runtime permission request if an Activity is attached.
    auto req_work = [image = std::move(image), file_path = std::move(file_path),
                     album_name = std::move(album_name), is_video, once]() mutable {
      android::Environment ui_scope;
      if (!ui_scope) {
        once.Complete(MediaSaveStatus::PermissionDenied, {},
                      "WRITE_EXTERNAL_STORAGE permission required on Android API <= 28");
        return;
      }
      JNIEnv* ui_env = ui_scope.get();
      const int req_code = android::AllocatePermissionsRequest(
          [image = std::move(image), file_path = std::move(file_path),
           album_name = std::move(album_name), is_video, once](
              JNIEnv* /*cb_env*/, const std::vector<std::string>& perms,
              const std::vector<int>& grants) mutable {
            bool granted = false;
            for (size_t i = 0; i < perms.size() && i < grants.size(); ++i) {
              if (perms[i] == kWriteExternalStoragePerm && grants[i] == kPermissionGranted) {
                granted = true;
                break;
              }
            }
            if (!granted) {
              once.Complete(MediaSaveStatus::PermissionDenied, {},
                            "WRITE_EXTERNAL_STORAGE permission denied");
              return;
            }
            std::thread([image = std::move(image), file_path = std::move(file_path),
                         album_name = std::move(album_name), is_video, once]() mutable {
              android::Environment worker_scope;
              if (!worker_scope || !android::ApplicationContext()) {
                once.Complete(MediaSaveStatus::IoError, {},
                              "Android runtime unavailable after permission grant");
                return;
              }
              once.Complete(SaveViaLegacyExternalStorage(
                  worker_scope.get(), android::ApplicationContext(), image, file_path, album_name,
                  is_video));
            }).detach();
          });
      if (req_code < 0) {
        once.Complete(MediaSaveStatus::PermissionDenied, {},
                      "Unable to allocate permission request for WRITE_EXTERNAL_STORAGE");
        return;
      }
      if (!android::RequestPermissions(ui_env, {kWriteExternalStoragePerm}, req_code)) {
        android::CancelPermissionsRequest(req_code);
        once.Complete(MediaSaveStatus::PermissionDenied, {},
                      "WRITE_EXTERNAL_STORAGE permission required on Android API <= 28");
      }
    };

    if (!android::Post(std::move(req_work))) {
      once.Complete(MediaSaveStatus::PermissionDenied, {},
                    "WRITE_EXTERNAL_STORAGE permission required on Android API <= 28");
    }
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
                             const std::string& album_name,
                             std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  if (!image) {
    once.Complete(MediaSaveStatus::IoError, {}, "Image is null");
    return;
  }
  DispatchAndroidSave(std::move(image), {}, album_name, /*is_video=*/false, once);
}

void MediaLibrary::SaveImageFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  DispatchAndroidSave(nullptr, file_path, album_name, /*is_video=*/false, once);
}

void MediaLibrary::SaveVideoFile(const std::string& file_path,
                                 const std::string& album_name,
                                 std::function<void(const MediaSaveResult&)> callback) {
  OnceMediaSaveCallback once(std::move(callback));
  DispatchAndroidSave(nullptr, file_path, album_name, /*is_video=*/true, once);
}

}  // namespace nativeapi
