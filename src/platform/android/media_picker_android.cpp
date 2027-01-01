#include <jni.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../foundation/base64.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../../permission_manager.h"
#include "../shared/file_io_common.h"
#include "android_runtime.h"
#include "android_uri_stream.h"

namespace nativeapi {
namespace {

constexpr int kActivityResultOk = -1;
constexpr jint kFlagGrantReadUriPermission = 0x00000001;
constexpr jint kFlagGrantWriteUriPermission = 0x00000002;
constexpr jint kPackageManagerGetPermissions = 0x00001000;
constexpr jint kPackageManagerGetProviders = 0x00000008;
constexpr jint kMetadataKeyDuration = 9;
constexpr jint kMetadataKeyVideoWidth = 18;
constexpr jint kMetadataKeyVideoHeight = 19;
constexpr jint kMetadataKeyVideoRotation = 24;

// CheckJNI-safe wrappers: every single JNI call clears any pending exception
// immediately before returning so two JNI calls can never run consecutively
// with an unchecked pending exception.
jclass CheckedFindClass(JNIEnv* env, const char* name) {
  if (!env || !name) return nullptr;
  jclass cls = env->FindClass(name);
  if (android::ClearException(env)) return nullptr;
  return cls;
}

jclass CheckedGetObjectClass(JNIEnv* env, jobject obj) {
  if (!env || !obj) return nullptr;
  jclass cls = env->GetObjectClass(obj);
  if (android::ClearException(env)) return nullptr;
  return cls;
}

jmethodID CheckedGetMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig) return nullptr;
  jmethodID mid = env->GetMethodID(cls, name, sig);
  if (android::ClearException(env)) return nullptr;
  return mid;
}

jmethodID CheckedGetStaticMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig) return nullptr;
  jmethodID mid = env->GetStaticMethodID(cls, name, sig);
  if (android::ClearException(env)) return nullptr;
  return mid;
}

jfieldID CheckedGetFieldID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig) return nullptr;
  jfieldID fid = env->GetFieldID(cls, name, sig);
  if (android::ClearException(env)) return nullptr;
  return fid;
}

jfieldID CheckedGetStaticFieldID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig) return nullptr;
  jfieldID fid = env->GetStaticFieldID(cls, name, sig);
  if (android::ClearException(env)) return nullptr;
  return fid;
}

jstring CheckedToJavaString(JNIEnv* env, const std::string& value) {
  if (!env) return nullptr;
  jstring s = android::ToJavaString(env, value);
  if (android::ClearException(env)) return nullptr;
  return s;
}

jobjectArray CheckedNewObjectArray(JNIEnv* env, jsize len, jclass cls) {
  if (!env || !cls || len < 0) return nullptr;
  jobjectArray arr = env->NewObjectArray(len, cls, nullptr);
  if (android::ClearException(env)) return nullptr;
  return arr;
}

bool CheckedSetObjectArrayElement(JNIEnv* env, jobjectArray arr, jsize idx, jobject val) {
  if (!env || !arr) return false;
  env->SetObjectArrayElement(arr, idx, val);
  return !android::ClearException(env);
}

template <typename... Args>
jobject CheckedNewObject(JNIEnv* env, jclass cls, jmethodID ctor, Args... args) {
  if (!env || !cls || !ctor) return nullptr;
  jobject obj = env->NewObject(cls, ctor, args...);
  if (android::ClearException(env)) return nullptr;
  return obj;
}

template <typename... Args>
jobject CheckedCallObjectMethod(JNIEnv* env, jobject obj, jmethodID mid, Args... args) {
  if (!env || !obj || !mid) return nullptr;
  jobject res = env->CallObjectMethod(obj, mid, args...);
  if (android::ClearException(env)) return nullptr;
  return res;
}

template <typename... Args>
jobject CheckedCallStaticObjectMethod(JNIEnv* env, jclass cls, jmethodID mid, Args... args) {
  if (!env || !cls || !mid) return nullptr;
  jobject res = env->CallStaticObjectMethod(cls, mid, args...);
  if (android::ClearException(env)) return nullptr;
  return res;
}

template <typename... Args>
bool CheckedCallBooleanMethod(JNIEnv* env,
                              jobject obj,
                              jmethodID mid,
                              bool& out_value,
                              Args... args) {
  out_value = false;
  if (!env || !obj || !mid) return false;
  const jboolean res = env->CallBooleanMethod(obj, mid, args...);
  if (android::ClearException(env)) return false;
  out_value = (res == JNI_TRUE);
  return true;
}

template <typename... Args>
bool CheckedCallIntMethod(JNIEnv* env,
                          jobject obj,
                          jmethodID mid,
                          jint& out_value,
                          Args... args) {
  out_value = 0;
  if (!env || !obj || !mid) return false;
  const jint res = env->CallIntMethod(obj, mid, args...);
  if (android::ClearException(env)) return false;
  out_value = res;
  return true;
}

template <typename... Args>
bool CheckedCallStaticIntMethod(JNIEnv* env,
                                jclass cls,
                                jmethodID mid,
                                jint& out_value,
                                Args... args) {
  out_value = 0;
  if (!env || !cls || !mid) return false;
  const jint res = env->CallStaticIntMethod(cls, mid, args...);
  if (android::ClearException(env)) return false;
  out_value = res;
  return true;
}

template <typename... Args>
bool CheckedCallVoidMethod(JNIEnv* env, jobject obj, jmethodID mid, Args... args) {
  if (!env || !obj || !mid) return false;
  env->CallVoidMethod(obj, mid, args...);
  return !android::ClearException(env);
}

jobject CheckedGetObjectField(JNIEnv* env, jobject obj, jfieldID fid) {
  if (!env || !obj || !fid) return nullptr;
  jobject res = env->GetObjectField(obj, fid);
  if (android::ClearException(env)) return nullptr;
  return res;
}

jobject CheckedGetStaticObjectField(JNIEnv* env, jclass cls, jfieldID fid) {
  if (!env || !cls || !fid) return nullptr;
  jobject res = env->GetStaticObjectField(cls, fid);
  if (android::ClearException(env)) return nullptr;
  return res;
}

bool CheckedGetIntField(JNIEnv* env, jobject obj, jfieldID fid, jint& out_value) {
  out_value = 0;
  if (!env || !obj || !fid) return false;
  const jint res = env->GetIntField(obj, fid);
  if (android::ClearException(env)) return false;
  out_value = res;
  return true;
}

bool CheckedGetStaticIntField(JNIEnv* env, jclass cls, jfieldID fid, jint& out_value) {
  out_value = 0;
  if (!env || !cls || !fid) return false;
  const jint res = env->GetStaticIntField(cls, fid);
  if (android::ClearException(env)) return false;
  out_value = res;
  return true;
}

bool CheckedSetBooleanField(JNIEnv* env, jobject obj, jfieldID fid, jboolean val) {
  if (!env || !obj || !fid) return false;
  env->SetBooleanField(obj, fid, val);
  return !android::ClearException(env);
}

bool CheckedSetIntField(JNIEnv* env, jobject obj, jfieldID fid, jint val) {
  if (!env || !obj || !fid) return false;
  env->SetIntField(obj, fid, val);
  return !android::ClearException(env);
}

int GetAndroidSdkInt(JNIEnv* env) {
  static std::atomic<int> cached{0};
  int v = cached.load(std::memory_order_relaxed);
  if (v > 0 || !env) {
    return v;
  }
  if (env->PushLocalFrame(8) != JNI_OK) {
    android::ClearException(env);
    return 0;
  }
  jclass cls = CheckedFindClass(env, "android/os/Build$VERSION");
  jfieldID fid = CheckedGetStaticFieldID(env, cls, "SDK_INT", "I");
  jint sdk = 0;
  if (CheckedGetStaticIntField(env, cls, fid, sdk) && sdk > 0) {
    v = static_cast<int>(sdk);
    cached.store(v, std::memory_order_relaxed);
  }
  env->PopLocalFrame(nullptr);
  return v;
}

// Loads an app or AndroidX class through context.getClassLoader().loadClass(...)
// so worker threads never fail with ClassNotFoundException from raw FindClass.
jclass LoadClassWithContextLoader(JNIEnv* env, jobject context, const char* dot_class_name) {
  if (!env || !context || !dot_class_name) {
    return nullptr;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }
  jobject loaded = nullptr;
  jclass ctx_cls = CheckedGetObjectClass(env, context);
  jmethodID get_loader =
      CheckedGetMethodID(env, ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
  jobject loader = CheckedCallObjectMethod(env, context, get_loader);
  jclass loader_cls = CheckedGetObjectClass(env, loader);
  jmethodID load_class = CheckedGetMethodID(env, loader_cls, "loadClass",
                                            "(Ljava/lang/String;)Ljava/lang/Class;");
  if (load_class) {
    jstring j_name = CheckedToJavaString(env, dot_class_name);
    if (j_name) {
      loaded = CheckedCallObjectMethod(env, loader, load_class, j_name);
    }
  }
  return static_cast<jclass>(env->PopLocalFrame(loaded));
}

std::string GetAndroidPackageName(JNIEnv* env, jobject context) {
  if (!env || !context) return {};
  if (env->PushLocalFrame(8) != JNI_OK) {
    android::ClearException(env);
    return {};
  }
  std::string pkg;
  jclass ctx_cls = CheckedGetObjectClass(env, context);
  jmethodID mid = CheckedGetMethodID(env, ctx_cls, "getPackageName", "()Ljava/lang/String;");
  auto j_pkg = static_cast<jstring>(CheckedCallObjectMethod(env, context, mid));
  if (j_pkg) {
    pkg = android::FromJavaString(env, j_pkg);
  }
  env->PopLocalFrame(nullptr);
  return pkg;
}

bool IsManifestPermissionDeclared(JNIEnv* env, jobject context, const std::string& perm) {
  if (!env || !context || perm.empty()) return false;
  if (env->PushLocalFrame(20) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool declared = false;
  const std::string pkg = GetAndroidPackageName(env, context);
  jclass ctx_cls = pkg.empty() ? nullptr : CheckedGetObjectClass(env, context);
  jmethodID get_pm =
      CheckedGetMethodID(env, ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  jobject pm = CheckedCallObjectMethod(env, context, get_pm);
  jclass pm_cls = CheckedGetObjectClass(env, pm);
  jmethodID get_info = CheckedGetMethodID(
      env, pm_cls, "getPackageInfo", "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;");
  jstring j_pkg = get_info ? CheckedToJavaString(env, pkg) : nullptr;
  jobject info =
      j_pkg ? CheckedCallObjectMethod(env, pm, get_info, j_pkg, kPackageManagerGetPermissions)
            : nullptr;
  jclass info_cls = CheckedGetObjectClass(env, info);
  jfieldID req_fid =
      CheckedGetFieldID(env, info_cls, "requestedPermissions", "[Ljava/lang/String;");
  auto arr = static_cast<jobjectArray>(CheckedGetObjectField(env, info, req_fid));
  if (arr) {
    const jsize len = env->GetArrayLength(arr);
    if (!android::ClearException(env)) {
      for (jsize i = 0; i < len; ++i) {
        auto elem = static_cast<jstring>(env->GetObjectArrayElement(arr, i));
        if (android::ClearException(env)) {
          break;
        }
        if (elem) {
          if (android::FromJavaString(env, elem) == perm) {
            declared = true;
          }
          env->DeleteLocalRef(elem);
          if (declared) break;
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return declared;
}

bool IsPhotoPickerAvailable(JNIEnv* env, jobject context) {
  if (!env || !context) return false;
  const int sdk = GetAndroidSdkInt(env);
  bool os_supports = (sdk >= 33);
  if (!os_supports && sdk >= 30) {
    if (env->PushLocalFrame(8) == JNI_OK) {
      jclass ext_cls = CheckedFindClass(env, "android/os/ext/SdkExtensions");
      jmethodID get_ext = CheckedGetStaticMethodID(env, ext_cls, "getExtensionVersion", "(I)I");
      jint r_ext = 0;
      if (CheckedCallStaticIntMethod(env, ext_cls, get_ext, r_ext, static_cast<jint>(30)) &&
          r_ext >= 2) {
        os_supports = true;
      }
      env->PopLocalFrame(nullptr);
    } else {
      android::ClearException(env);
    }
  }
  if (!os_supports) {
    return false;
  }

  // Verify an Activity actually resolves ACTION_PICK_IMAGES on this ROM.
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool resolves = false;
  jclass intent_cls = CheckedFindClass(env, "android/content/Intent");
  jmethodID intent_ctor = CheckedGetMethodID(env, intent_cls, "<init>", "(Ljava/lang/String;)V");
  jstring j_act =
      intent_ctor ? CheckedToJavaString(env, "android.provider.action.PICK_IMAGES") : nullptr;
  jobject intent = j_act ? CheckedNewObject(env, intent_cls, intent_ctor, j_act) : nullptr;
  jclass ctx_cls = intent ? CheckedGetObjectClass(env, context) : nullptr;
  jmethodID get_pm =
      CheckedGetMethodID(env, ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  jobject pm = CheckedCallObjectMethod(env, context, get_pm);
  jclass pm_cls = CheckedGetObjectClass(env, pm);
  jmethodID resolve = CheckedGetMethodID(
      env, pm_cls, "resolveActivity", "(Landroid/content/Intent;I)Landroid/content/pm/ResolveInfo;");
  jobject res =
      resolve ? CheckedCallObjectMethod(env, pm, resolve, intent, static_cast<jint>(0)) : nullptr;
  if (res) {
    resolves = true;
  }
  env->PopLocalFrame(nullptr);
  return resolves;
}

int GetPickImagesMaxLimit(JNIEnv* env) {
  int limit = 100;
  if (!env || env->PushLocalFrame(8) != JNI_OK) {
    if (env) android::ClearException(env);
    return limit;
  }
  jclass ms_cls = CheckedFindClass(env, "android/provider/MediaStore");
  jmethodID mid = CheckedGetStaticMethodID(env, ms_cls, "getPickImagesMaxLimit", "()I");
  jint val = 0;
  if (CheckedCallStaticIntMethod(env, ms_cls, mid, val) && val >= 2) {
    limit = static_cast<int>(val);
  }
  env->PopLocalFrame(nullptr);
  return limit;
}

jobject BuildMediaPickerIntent(JNIEnv* env, jobject context, const MediaPickOptions& options) {
  if (!env || !context || env->PushLocalFrame(32) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }

  const bool use_photo_picker = IsPhotoPickerAvailable(env, context);
  jclass intent_cls = CheckedFindClass(env, "android/content/Intent");
  jmethodID ctor = CheckedGetMethodID(env, intent_cls, "<init>", "(Ljava/lang/String;)V");
  if (!ctor) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  const char* action =
      use_photo_picker ? "android.provider.action.PICK_IMAGES" : "android.intent.action.OPEN_DOCUMENT";
  jstring j_action = CheckedToJavaString(env, action);
  jobject intent = j_action ? CheckedNewObject(env, intent_cls, ctor, j_action) : nullptr;
  if (!intent) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  jmethodID add_flags =
      CheckedGetMethodID(env, intent_cls, "addFlags", "(I)Landroid/content/Intent;");
  if (add_flags) {
    (void)CheckedCallObjectMethod(env, intent, add_flags, kFlagGrantReadUriPermission);
  }

  if (!use_photo_picker) {
    jmethodID add_cat = CheckedGetMethodID(env, intent_cls, "addCategory",
                                           "(Ljava/lang/String;)Landroid/content/Intent;");
    jstring j_cat = add_cat ? CheckedToJavaString(env, "android.intent.category.OPENABLE") : nullptr;
    if (j_cat) {
      (void)CheckedCallObjectMethod(env, intent, add_cat, j_cat);
    }
  }

  jmethodID set_type = CheckedGetMethodID(env, intent_cls, "setType",
                                          "(Ljava/lang/String;)Landroid/content/Intent;");
  if (set_type) {
    const char* primary = "*/*";
    if (options.filter == MediaFilter::Images) {
      primary = "image/*";
    } else if (options.filter == MediaFilter::Videos) {
      primary = "video/*";
    }
    jstring j_type = CheckedToJavaString(env, primary);
    if (j_type) {
      (void)CheckedCallObjectMethod(env, intent, set_type, j_type);
    }
  }

  if (options.filter == MediaFilter::ImagesAndVideos) {
    jclass str_cls = CheckedFindClass(env, "java/lang/String");
    jmethodID put_arr = CheckedGetMethodID(
        env, intent_cls, "putExtra", "(Ljava/lang/String;[Ljava/lang/String;)Landroid/content/Intent;");
    jobjectArray mimes = put_arr ? CheckedNewObjectArray(env, 2, str_cls) : nullptr;
    jstring img = mimes ? CheckedToJavaString(env, "image/*") : nullptr;
    jstring vid = img ? CheckedToJavaString(env, "video/*") : nullptr;
    jstring key = vid ? CheckedToJavaString(env, "android.intent.extra.MIME_TYPES") : nullptr;
    if (key && CheckedSetObjectArrayElement(env, mimes, 0, img) &&
        CheckedSetObjectArrayElement(env, mimes, 1, vid)) {
      (void)CheckedCallObjectMethod(env, intent, put_arr, key, mimes);
    }
  }

  if (options.max_selection != 1) {
    if (use_photo_picker) {
      const int max_limit = GetPickImagesMaxLimit(env);
      const int requested = (options.max_selection <= 0)
                                ? max_limit
                                : std::clamp(options.max_selection, 2, max_limit);
      jmethodID put_int = CheckedGetMethodID(env, intent_cls, "putExtra",
                                             "(Ljava/lang/String;I)Landroid/content/Intent;");
      jstring key =
          put_int ? CheckedToJavaString(env, "android.provider.extra.PICK_IMAGES_MAX") : nullptr;
      if (key) {
        (void)CheckedCallObjectMethod(env, intent, put_int, key, static_cast<jint>(requested));
      }
    } else {
      jmethodID put_bool = CheckedGetMethodID(env, intent_cls, "putExtra",
                                              "(Ljava/lang/String;Z)Landroid/content/Intent;");
      jstring key =
          put_bool ? CheckedToJavaString(env, "android.intent.extra.ALLOW_MULTIPLE") : nullptr;
      if (key) {
        (void)CheckedCallObjectMethod(env, intent, put_bool, key, JNI_TRUE);
      }
    }
  }

  return env->PopLocalFrame(intent);
}

std::vector<std::string> ExtractPickedUris(JNIEnv* env, jobject data, int max_selection) {
  std::vector<std::string> uris;
  if (!env || !data || env->PushLocalFrame(32) != JNI_OK) {
    if (env) android::ClearException(env);
    return uris;
  }

  jclass intent_cls = CheckedGetObjectClass(env, data);
  auto append_uri = [&](jobject uri_obj) {
    if (!uri_obj) return;
    jclass uri_cls = CheckedGetObjectClass(env, uri_obj);
    jmethodID to_str = CheckedGetMethodID(env, uri_cls, "toString", "()Ljava/lang/String;");
    auto j_str = static_cast<jstring>(CheckedCallObjectMethod(env, uri_obj, to_str));
    if (j_str) {
      std::string s = android::FromJavaString(env, j_str);
      if (!s.empty()) {
        uris.push_back(std::move(s));
      }
    }
  };

  if (intent_cls) {
    jmethodID get_clip =
        CheckedGetMethodID(env, intent_cls, "getClipData", "()Landroid/content/ClipData;");
    jobject clip = CheckedCallObjectMethod(env, data, get_clip);
    jclass clip_cls = CheckedGetObjectClass(env, clip);
    jmethodID get_count = CheckedGetMethodID(env, clip_cls, "getItemCount", "()I");
    jmethodID get_item =
        CheckedGetMethodID(env, clip_cls, "getItemAt", "(I)Landroid/content/ClipData$Item;");
    jint count = 0;
    if (get_item && CheckedCallIntMethod(env, clip, get_count, count) && count > 0) {
      for (jint i = 0; i < count; ++i) {
        if (env->PushLocalFrame(16) != JNI_OK) {
          android::ClearException(env);
          break;
        }
        jobject item = CheckedCallObjectMethod(env, clip, get_item, i);
        jclass item_cls = CheckedGetObjectClass(env, item);
        jmethodID get_uri = CheckedGetMethodID(env, item_cls, "getUri", "()Landroid/net/Uri;");
        jobject uri_obj = CheckedCallObjectMethod(env, item, get_uri);
        if (uri_obj) {
          append_uri(uri_obj);
        }
        env->PopLocalFrame(nullptr);
      }
    }

    if (uris.empty()) {
      jmethodID get_data = CheckedGetMethodID(env, intent_cls, "getData", "()Landroid/net/Uri;");
      jobject uri_obj = CheckedCallObjectMethod(env, data, get_data);
      if (uri_obj) {
        append_uri(uri_obj);
      }
    }
  }

  env->PopLocalFrame(nullptr);
  if (max_selection > 0 && uris.size() > static_cast<size_t>(max_selection)) {
    uris.resize(static_cast<size_t>(max_selection));
  }
  return uris;
}

int QueryExifOrientation(JNIEnv* env, const std::string& local_path) {
  int orientation = 1;
  if (!env || local_path.empty() || env->PushLocalFrame(16) != JNI_OK) {
    if (env) android::ClearException(env);
    return orientation;
  }
  jclass exif_cls = CheckedFindClass(env, "android/media/ExifInterface");
  jmethodID ctor = CheckedGetMethodID(env, exif_cls, "<init>", "(Ljava/lang/String;)V");
  jmethodID get_int =
      ctor ? CheckedGetMethodID(env, exif_cls, "getAttributeInt", "(Ljava/lang/String;I)I")
           : nullptr;
  jstring j_path = get_int ? CheckedToJavaString(env, local_path) : nullptr;
  jstring j_tag = j_path ? CheckedToJavaString(env, "Orientation") : nullptr;
  jobject exif = j_tag ? CheckedNewObject(env, exif_cls, ctor, j_path) : nullptr;
  jint val = 1;
  if (exif && CheckedCallIntMethod(env, exif, get_int, val, j_tag, static_cast<jint>(1)) &&
      val >= 1 && val <= 8) {
    orientation = static_cast<int>(val);
  }
  env->PopLocalFrame(nullptr);
  return orientation;
}

Size ProbeAndroidImageBounds(JNIEnv* env,
                             const std::string& local_path,
                             int* out_orientation = nullptr) {
  const int orient = QueryExifOrientation(env, local_path);
  if (out_orientation) {
    *out_orientation = orient;
  }
  if (!env || local_path.empty() || env->PushLocalFrame(16) != JNI_OK) {
    if (env) android::ClearException(env);
    return detail::ProbeImagePixelSizeFromFile(local_path);
  }
  Size result{0.0, 0.0};
  jclass bf_cls = CheckedFindClass(env, "android/graphics/BitmapFactory");
  jclass opts_cls = bf_cls ? CheckedFindClass(env, "android/graphics/BitmapFactory$Options")
                           : nullptr;
  jmethodID opts_ctor = CheckedGetMethodID(env, opts_cls, "<init>", "()V");
  jfieldID just_bounds = opts_ctor ? CheckedGetFieldID(env, opts_cls, "inJustDecodeBounds", "Z")
                                   : nullptr;
  jfieldID out_w_fid = just_bounds ? CheckedGetFieldID(env, opts_cls, "outWidth", "I") : nullptr;
  jfieldID out_h_fid = out_w_fid ? CheckedGetFieldID(env, opts_cls, "outHeight", "I") : nullptr;
  jmethodID decode_file =
      out_h_fid
          ? CheckedGetStaticMethodID(
                env, bf_cls, "decodeFile",
                "(Ljava/lang/String;Landroid/graphics/BitmapFactory$Options;)Landroid/graphics/Bitmap;")
          : nullptr;
  jobject opts = decode_file ? CheckedNewObject(env, opts_cls, opts_ctor) : nullptr;
  jstring j_path = opts ? CheckedToJavaString(env, local_path) : nullptr;
  if (j_path && CheckedSetBooleanField(env, opts, just_bounds, JNI_TRUE)) {
    // decodeFile returns nullptr when inJustDecodeBounds=true; still check for JNI exceptions.
    (void)CheckedCallStaticObjectMethod(env, bf_cls, decode_file, j_path, opts);
    jint w_i = 0;
    jint h_i = 0;
    if (CheckedGetIntField(env, opts, out_w_fid, w_i) &&
        CheckedGetIntField(env, opts, out_h_fid, h_i) && w_i > 0 && h_i > 0) {
      double w = static_cast<double>(w_i);
      double h = static_cast<double>(h_i);
      if (orient >= 5 && orient <= 8) {
        std::swap(w, h);
      }
      result = {w, h};
    }
  }
  env->PopLocalFrame(nullptr);
  if (result.width > 0.0 && result.height > 0.0) {
    return result;
  }
  return detail::ProbeImagePixelSizeFromFile(local_path);
}

void RecycleBitmap(JNIEnv* env, jobject bitmap) {
  if (!env || !bitmap) return;
  if (env->PushLocalFrame(8) != JNI_OK) {
    android::ClearException(env);
    return;
  }
  jclass cls = CheckedGetObjectClass(env, bitmap);
  jmethodID rec = CheckedGetMethodID(env, cls, "recycle", "()V");
  (void)CheckedCallVoidMethod(env, bitmap, rec);
  env->PopLocalFrame(nullptr);
}

jobject ApplyExifAndScaleBitmap(JNIEnv* env,
                                jobject src_bitmap,
                                int exif_orientation,
                                int max_dimension_px) {
  if (!env || !src_bitmap) return nullptr;
  if (env->PushLocalFrame(24) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }

  jclass bmp_cls = CheckedGetObjectClass(env, src_bitmap);
  jmethodID get_w = CheckedGetMethodID(env, bmp_cls, "getWidth", "()I");
  jmethodID get_h = get_w ? CheckedGetMethodID(env, bmp_cls, "getHeight", "()I") : nullptr;
  jint w = 0;
  jint h = 0;
  if (!get_h || !CheckedCallIntMethod(env, src_bitmap, get_w, w) ||
      !CheckedCallIntMethod(env, src_bitmap, get_h, h) || w <= 0 || h <= 0) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  jclass mat_cls = CheckedFindClass(env, "android/graphics/Matrix");
  jmethodID mat_ctor = CheckedGetMethodID(env, mat_cls, "<init>", "()V");
  jobject matrix = CheckedNewObject(env, mat_cls, mat_ctor);
  bool has_transform = false;
  if (matrix) {
    jmethodID post_rot = CheckedGetMethodID(env, mat_cls, "postRotate", "(F)Z");
    jmethodID post_scale =
        post_rot ? CheckedGetMethodID(env, mat_cls, "postScale", "(FF)Z") : nullptr;
    if (post_scale) {
      bool ignored = false;
      auto do_rot = [&](float deg) -> bool {
        return CheckedCallBooleanMethod(env, matrix, post_rot, ignored, deg);
      };
      auto do_scale = [&](float sx, float sy) -> bool {
        return CheckedCallBooleanMethod(env, matrix, post_scale, ignored, sx, sy);
      };

      switch (exif_orientation) {
        case 2:
          has_transform = do_scale(-1.0f, 1.0f);
          break;
        case 3:
          has_transform = do_rot(180.0f);
          break;
        case 4:
          has_transform = do_scale(1.0f, -1.0f);
          break;
        case 5:
          if (do_rot(90.0f) && do_scale(-1.0f, 1.0f)) {
            has_transform = true;
          }
          break;
        case 6:
          has_transform = do_rot(90.0f);
          break;
        case 7:
          if (do_rot(270.0f) && do_scale(-1.0f, 1.0f)) {
            has_transform = true;
          }
          break;
        case 8:
          has_transform = do_rot(270.0f);
          break;
        default:
          break;
      }

      const double oriented_w = (exif_orientation >= 5 && exif_orientation <= 8) ? h : w;
      const double oriented_h = (exif_orientation >= 5 && exif_orientation <= 8) ? w : h;
      const double max_edge = std::max(oriented_w, oriented_h);
      if (max_dimension_px > 0 && max_edge > static_cast<double>(max_dimension_px)) {
        const float scale = static_cast<float>(max_dimension_px) / static_cast<float>(max_edge);
        if (do_scale(scale, scale)) {
          has_transform = true;
        }
      }
    }
  }

  jobject out_bmp = nullptr;
  if (has_transform && matrix) {
    jmethodID create_bmp = CheckedGetStaticMethodID(
        env, bmp_cls, "createBitmap",
        "(Landroid/graphics/Bitmap;IIIILandroid/graphics/Matrix;Z)Landroid/graphics/Bitmap;");
    if (create_bmp) {
      out_bmp = CheckedCallStaticObjectMethod(env, bmp_cls, create_bmp, src_bitmap,
                                              static_cast<jint>(0), static_cast<jint>(0), w, h,
                                              matrix, JNI_TRUE);
    }
  }
  return env->PopLocalFrame(out_bmp);
}

jobject DecodeSubsampledAndroidBitmap(JNIEnv* env,
                                      const std::string& local_path,
                                      int max_dimension_px,
                                      int& exif_orientation_out) {
  exif_orientation_out = 1;
  const Size orig = ProbeAndroidImageBounds(env, local_path, &exif_orientation_out);
  if (orig.width <= 0.0 || orig.height <= 0.0) {
    return nullptr;
  }
  int in_sample_size = 1;
  if (max_dimension_px > 0) {
    const double max_edge = std::max(orig.width, orig.height);
    while ((max_edge / static_cast<double>(in_sample_size * 2)) >=
           static_cast<double>(max_dimension_px)) {
      in_sample_size *= 2;
    }
  }

  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }
  jobject result = nullptr;
  jclass bf_cls = CheckedFindClass(env, "android/graphics/BitmapFactory");
  jclass opts_cls = bf_cls ? CheckedFindClass(env, "android/graphics/BitmapFactory$Options")
                           : nullptr;
  jmethodID opts_ctor = CheckedGetMethodID(env, opts_cls, "<init>", "()V");
  jfieldID sample_fid = opts_ctor ? CheckedGetFieldID(env, opts_cls, "inSampleSize", "I") : nullptr;
  jmethodID decode_file =
      sample_fid
          ? CheckedGetStaticMethodID(
                env, bf_cls, "decodeFile",
                "(Ljava/lang/String;Landroid/graphics/BitmapFactory$Options;)Landroid/graphics/Bitmap;")
          : nullptr;
  jstring j_path = decode_file ? CheckedToJavaString(env, local_path) : nullptr;
  jobject opts = j_path ? CheckedNewObject(env, opts_cls, opts_ctor) : nullptr;
  if (opts && CheckedSetIntField(env, opts, sample_fid, static_cast<jint>(in_sample_size))) {
    jobject decoded = CheckedCallStaticObjectMethod(env, bf_cls, decode_file, j_path, opts);
    if (decoded) {
      jobject transformed =
          ApplyExifAndScaleBitmap(env, decoded, exif_orientation_out, max_dimension_px);
      if (transformed && !env->IsSameObject(transformed, decoded)) {
        RecycleBitmap(env, decoded);
        result = transformed;
      } else {
        result = decoded;
      }
    }
  }
  return env->PopLocalFrame(result);
}

// Writes compressed bitmap bytes to a sibling `.tmp` file and atomically renames
// over `dst_path` only on success so an encoding failure never truncates the
// original cached copy.
bool CompressBitmapToFile(JNIEnv* env,
                          jobject bitmap,
                          const std::string& dst_path,
                          bool as_png,
                          double quality) {
  if (!env || !bitmap || dst_path.empty() || env->PushLocalFrame(20) != JNI_OK) {
    if (env) android::ClearException(env);
    return false;
  }
  const std::string tmp_path = dst_path + ".tmp";
  bool compressed_ok = false;
  jclass fos_cls = CheckedFindClass(env, "java/io/FileOutputStream");
  jclass fmt_cls = fos_cls ? CheckedFindClass(env, "android/graphics/Bitmap$CompressFormat")
                           : nullptr;
  jclass bmp_cls = fmt_cls ? CheckedGetObjectClass(env, bitmap) : nullptr;
  jmethodID fos_ctor = CheckedGetMethodID(env, fos_cls, "<init>", "(Ljava/lang/String;)V");
  jmethodID fos_close = fos_ctor ? CheckedGetMethodID(env, fos_cls, "close", "()V") : nullptr;
  jfieldID fmt_fid = fos_close ? CheckedGetStaticFieldID(env, fmt_cls, as_png ? "PNG" : "JPEG",
                                                         "Landroid/graphics/Bitmap$CompressFormat;")
                               : nullptr;
  jmethodID compress =
      fmt_fid ? CheckedGetMethodID(
                    env, bmp_cls, "compress",
                    "(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z")
              : nullptr;
  jstring j_tmp = compress ? CheckedToJavaString(env, tmp_path) : nullptr;
  jobject fos = j_tmp ? CheckedNewObject(env, fos_cls, fos_ctor, j_tmp) : nullptr;
  jobject fmt = fos ? CheckedGetStaticObjectField(env, fmt_cls, fmt_fid) : nullptr;
  if (fmt) {
    const int q_int =
        as_png ? 100
               : std::clamp(static_cast<int>(detail::ClampImageQuality(quality) * 100.0 + 0.5), 1,
                            100);
    bool res = false;
    if (CheckedCallBooleanMethod(env, bitmap, compress, res, fmt, static_cast<jint>(q_int), fos)) {
      compressed_ok = res;
    }
  }
  bool closed_ok = false;
  if (fos) {
    closed_ok = CheckedCallVoidMethod(env, fos, fos_close);
  }
  env->PopLocalFrame(nullptr);

  if (compressed_ok && closed_ok) {
    std::error_code ec;
    std::filesystem::rename(std::filesystem::u8path(tmp_path), std::filesystem::u8path(dst_path),
                            ec);
    if (!ec) {
      return true;
    }
  }
  detail::RemoveMediaCacheFile(tmp_path);
  return false;
}

std::shared_ptr<Image> BitmapToNativeImage(JNIEnv* env, jobject bitmap) {
  if (!env || !bitmap || env->PushLocalFrame(20) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }
  std::shared_ptr<Image> out;
  jclass baos_cls = CheckedFindClass(env, "java/io/ByteArrayOutputStream");
  jclass fmt_cls = baos_cls ? CheckedFindClass(env, "android/graphics/Bitmap$CompressFormat")
                            : nullptr;
  jclass bmp_cls = fmt_cls ? CheckedGetObjectClass(env, bitmap) : nullptr;
  jmethodID ctor = CheckedGetMethodID(env, baos_cls, "<init>", "()V");
  jmethodID to_bytes = ctor ? CheckedGetMethodID(env, baos_cls, "toByteArray", "()[B") : nullptr;
  jfieldID png_fid = to_bytes ? CheckedGetStaticFieldID(env, fmt_cls, "PNG",
                                                        "Landroid/graphics/Bitmap$CompressFormat;")
                              : nullptr;
  jmethodID compress =
      png_fid ? CheckedGetMethodID(
                    env, bmp_cls, "compress",
                    "(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z")
              : nullptr;
  jobject baos = compress ? CheckedNewObject(env, baos_cls, ctor) : nullptr;
  jobject png = baos ? CheckedGetStaticObjectField(env, fmt_cls, png_fid) : nullptr;
  bool ok = false;
  if (png &&
      CheckedCallBooleanMethod(env, bitmap, compress, ok, png, static_cast<jint>(100), baos) &&
      ok) {
    auto arr = static_cast<jbyteArray>(CheckedCallObjectMethod(env, baos, to_bytes));
    if (arr) {
      auto bytes = android::FromJavaBytes(env, arr);
      if (!bytes.empty()) {
        const std::string b64 =
            "data:image/png;base64," + detail::Base64(bytes.data(), bytes.size());
        out = Image::FromBase64(b64);
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return out;
}

void ProbeAndroidVideoMetadata(JNIEnv* env,
                               const std::string& local_path,
                               Size& size_out,
                               double& duration_out) {
  size_out = {0.0, 0.0};
  duration_out = 0.0;
  if (!env || local_path.empty() || env->PushLocalFrame(20) != JNI_OK) {
    if (env) android::ClearException(env);
    return;
  }
  jclass mmr_cls = CheckedFindClass(env, "android/media/MediaMetadataRetriever");
  jmethodID ctor = CheckedGetMethodID(env, mmr_cls, "<init>", "()V");
  jmethodID set_ds =
      ctor ? CheckedGetMethodID(env, mmr_cls, "setDataSource", "(Ljava/lang/String;)V") : nullptr;
  jmethodID extract =
      set_ds ? CheckedGetMethodID(env, mmr_cls, "extractMetadata", "(I)Ljava/lang/String;")
             : nullptr;
  jmethodID release = extract ? CheckedGetMethodID(env, mmr_cls, "release", "()V") : nullptr;
  jobject mmr = release ? CheckedNewObject(env, mmr_cls, ctor) : nullptr;
  jstring j_path = mmr ? CheckedToJavaString(env, local_path) : nullptr;
  if (j_path) {
    if (CheckedCallVoidMethod(env, mmr, set_ds, j_path)) {
      auto get_double = [&](jint key) -> double {
        auto j_val = static_cast<jstring>(CheckedCallObjectMethod(env, mmr, extract, key));
        if (!j_val) return 0.0;
        const std::string s = android::FromJavaString(env, j_val);
        env->DeleteLocalRef(j_val);
        try {
          return s.empty() ? 0.0 : std::stod(s);
        } catch (...) {
          return 0.0;
        }
      };
      const double dur_ms = get_double(kMetadataKeyDuration);
      if (dur_ms > 0.0) {
        duration_out = dur_ms / 1000.0;
      }
      double w = get_double(kMetadataKeyVideoWidth);
      double h = get_double(kMetadataKeyVideoHeight);
      const int rot = static_cast<int>(get_double(kMetadataKeyVideoRotation));
      if (rot == 90 || rot == 270) {
        std::swap(w, h);
      }
      if (w > 0.0 && h > 0.0) {
        size_out = {w, h};
      }
    }
    (void)CheckedCallVoidMethod(env, mmr, release);
  }
  env->PopLocalFrame(nullptr);
}

std::string FindFileProviderAuthority(JNIEnv* env, jobject context) {
  const std::string pkg = GetAndroidPackageName(env, context);
  if (pkg.empty()) return {};
  if (env->PushLocalFrame(24) != JNI_OK) {
    android::ClearException(env);
    return pkg + ".fileprovider";
  }

  std::string found;
  jclass ctx_cls = CheckedGetObjectClass(env, context);
  jmethodID get_pm =
      CheckedGetMethodID(env, ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  jobject pm = CheckedCallObjectMethod(env, context, get_pm);
  jclass pm_cls = CheckedGetObjectClass(env, pm);
  jmethodID get_info = CheckedGetMethodID(
      env, pm_cls, "getPackageInfo", "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;");
  jstring j_pkg = get_info ? CheckedToJavaString(env, pkg) : nullptr;
  jobject info =
      j_pkg ? CheckedCallObjectMethod(env, pm, get_info, j_pkg, kPackageManagerGetProviders)
            : nullptr;
  jclass info_cls = CheckedGetObjectClass(env, info);
  jfieldID providers_fid =
      CheckedGetFieldID(env, info_cls, "providers", "[Landroid/content/pm/ProviderInfo;");
  auto arr = static_cast<jobjectArray>(CheckedGetObjectField(env, info, providers_fid));
  if (arr) {
    const jsize len = env->GetArrayLength(arr);
    if (!android::ClearException(env)) {
      for (jsize i = 0; i < len; ++i) {
        if (env->PushLocalFrame(12) != JNI_OK) {
          android::ClearException(env);
          break;
        }
        jobject pinfo = env->GetObjectArrayElement(arr, i);
        if (!android::ClearException(env) && pinfo) {
          jclass pinfo_cls = CheckedGetObjectClass(env, pinfo);
          jfieldID name_fid = CheckedGetFieldID(env, pinfo_cls, "name", "Ljava/lang/String;");
          jfieldID auth_fid =
              name_fid ? CheckedGetFieldID(env, pinfo_cls, "authority", "Ljava/lang/String;")
                       : nullptr;
          auto j_name = static_cast<jstring>(CheckedGetObjectField(env, pinfo, name_fid));
          auto j_auth = static_cast<jstring>(CheckedGetObjectField(env, pinfo, auth_fid));
          const std::string cls_name = j_name ? android::FromJavaString(env, j_name) : std::string{};
          const std::string auth = j_auth ? android::FromJavaString(env, j_auth) : std::string{};
          if (!auth.empty() && cls_name.find("FileProvider") != std::string::npos) {
            const size_t semi = auth.find(';');
            found = (semi == std::string::npos) ? auth : auth.substr(0, semi);
          }
        }
        env->PopLocalFrame(nullptr);
        if (!found.empty()) break;
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return found.empty() ? (pkg + ".fileprovider") : found;
}

jobject CreateFileProviderUri(JNIEnv* env, jobject context, const std::string& local_path) {
  if (!env || !context || local_path.empty() || env->PushLocalFrame(24) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }

  jclass fp_cls = LoadClassWithContextLoader(env, context, "androidx.core.content.FileProvider");
  if (!fp_cls) {
    fp_cls = LoadClassWithContextLoader(env, context, "android.support.v4.content.FileProvider");
  }
  if (!fp_cls) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  jmethodID get_uri = CheckedGetStaticMethodID(
      env, fp_cls, "getUriForFile",
      "(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;");
  jclass file_cls = get_uri ? CheckedFindClass(env, "java/io/File") : nullptr;
  jmethodID file_ctor = CheckedGetMethodID(env, file_cls, "<init>", "(Ljava/lang/String;)V");
  jstring j_path = file_ctor ? CheckedToJavaString(env, local_path) : nullptr;
  jobject j_file = j_path ? CheckedNewObject(env, file_cls, file_ctor, j_path) : nullptr;

  jobject uri_obj = nullptr;
  if (j_file) {
    const std::string discovered_auth = FindFileProviderAuthority(env, context);
    const std::string default_auth = GetAndroidPackageName(env, context) + ".fileprovider";
    std::vector<std::string> candidates;
    if (!discovered_auth.empty()) candidates.push_back(discovered_auth);
    if (!default_auth.empty() && default_auth != discovered_auth) {
      candidates.push_back(default_auth);
    }
    for (const auto& auth : candidates) {
      jstring j_auth = CheckedToJavaString(env, auth);
      if (j_auth) {
        uri_obj = CheckedCallStaticObjectMethod(env, fp_cls, get_uri, context, j_auth, j_file);
        env->DeleteLocalRef(j_auth);
        if (uri_obj) {
          break;
        }
      }
    }
  }
  return env->PopLocalFrame(uri_obj);
}

std::shared_ptr<MediaAsset> ProcessPickedUriOnWorker(JNIEnv* env,
                                                     jobject context,
                                                     const std::string& uri,
                                                     const MediaPickOptions& options,
                                                     const std::string& cache_root) {
  if (!env || !context || uri.empty() || env->PushLocalFrame(32) != JNI_OK) {
    if (env) android::ClearException(env);
    return nullptr;
  }

  android::UriMetadata meta;
  if (android::IsAndroidContentUri(uri)) {
    jobject uri_obj = android::ParseAndroidUri(env, uri);
    if (uri_obj) {
      android::QueryUriMetadata(env, context, uri_obj, uri, meta);
    }
  }
  if (meta.display_name.empty()) {
    meta.display_name = file_io::ExtractDisplayName(uri);
  }
  if (meta.mime_type.empty()) {
    meta.mime_type = detail::InferMediaMimeType(meta.display_name);
  }
  const MediaType media_type =
      detail::InferMediaTypeFromMimeOrName(meta.mime_type, meta.display_name);
  const std::string fallback_ext = (media_type == MediaType::Video) ? ".mp4" : ".jpg";
  const std::string dst_path =
      detail::GenerateMediaCacheFilePath(cache_root, meta.display_name, fallback_ext);
  if (dst_path.empty()) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  int64_t written = 0;
  FileReadTextStatus copy_status = FileReadTextStatus::IoError;
  if (android::IsAndroidContentUri(uri)) {
    copy_status = android::CopyContentUriToPath(env, context, uri, dst_path, &written);
  } else {
    copy_status =
        file_io::StreamCopyPosixFile(file_io::UriToLocalPathIfFileScheme(uri), dst_path, &written);
  }
  if (copy_status != FileReadTextStatus::Ok) {
    env->PopLocalFrame(nullptr);
    return nullptr;
  }

  Size px{0.0, 0.0};
  double duration = 0.0;
  MediaType final_type = media_type;
  std::optional<std::string> paired_video_path;
  if (media_type == MediaType::Image) {
    if (options.include_live_photo) {
      const std::string video_dst =
          detail::GenerateMediaCacheFilePath(cache_root, meta.display_name + "_live.mp4", ".mp4");
      if (!video_dst.empty() && detail::ExtractEmbeddedMotionPhotoVideo(dst_path, video_dst)) {
        paired_video_path = video_dst;
        final_type = MediaType::LivePhoto;
      }
    }
    int orient = 1;
    px = ProbeAndroidImageBounds(env, dst_path, &orient);
    if (options.max_dimension_px > 0 &&
        std::max(px.width, px.height) > static_cast<double>(options.max_dimension_px)) {
      int decoded_orient = 1;
      jobject bmp =
          DecodeSubsampledAndroidBitmap(env, dst_path, options.max_dimension_px, decoded_orient);
      if (bmp) {
        const bool as_png = (meta.mime_type == "image/png");
        if (CompressBitmapToFile(env, bmp, dst_path, as_png, options.image_quality)) {
          written = std::max<int64_t>(0, file_io::GetPosixFileSize(dst_path));
          px = ProbeAndroidImageBounds(env, dst_path);
        }
        RecycleBitmap(env, bmp);
      }
    }
  } else if (media_type == MediaType::Video) {
    ProbeAndroidVideoMetadata(env, dst_path, px, duration);
  }

  env->PopLocalFrame(nullptr);

  detail::MediaAssetData data;
  data.media_type = final_type;
  data.source_uri = uri;
  data.local_path = dst_path;
  data.file_name = meta.display_name;
  data.mime_type = meta.mime_type;
  data.byte_size = written;
  data.pixel_size = px;
  data.duration = duration;
  data.paired_video_local_path = std::move(paired_video_path);
  data.owns_local_copy = true;
  return detail::MediaPickerAccess::CreateAsset(std::move(data));
}

void LaunchCameraIntentOnMain(const CameraCaptureOptions& options,
                              detail::OnceMediaCallback<CameraCaptureResult> once) {
  if (!android::IsInitialized()) {
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Android runtime is not initialized"});
    return;
  }
  android::Environment env;
  jobject ctx = android::ApplicationContext();
  if (!env || !ctx) {
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to acquire JNIEnv or ApplicationContext"});
    return;
  }

  const bool is_video = (options.capture_type == MediaType::Video);
  const std::string cache_root = detail::ResolveMediaCacheRoot();
  const std::string ext = is_video ? ".mp4" : ".jpg";
  const std::string base_name = is_video ? "capture.mp4" : "capture.jpg";
  const std::string out_path = detail::GenerateMediaCacheFilePath(cache_root, base_name, ext);
  if (out_path.empty()) {
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to allocate temporary camera output file"});
    return;
  }

  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(40) != JNI_OK) {
    android::ClearException(jni);
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "JNI local frame allocation failed"});
    return;
  }

  jobject content_uri = CreateFileProviderUri(jni, ctx, out_path);
  if (!content_uri) {
    jni->PopLocalFrame(nullptr);
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr,
        "FileProvider is not configured; register androidx.core.content.FileProvider in AndroidManifest.xml"});
    return;
  }

  jclass intent_cls = CheckedFindClass(jni, "android/content/Intent");
  jmethodID intent_ctor = CheckedGetMethodID(jni, intent_cls, "<init>", "(Ljava/lang/String;)V");
  const char* action =
      is_video ? "android.media.action.VIDEO_CAPTURE" : "android.media.action.IMAGE_CAPTURE";
  jstring j_action = intent_ctor ? CheckedToJavaString(jni, action) : nullptr;
  jobject intent = j_action ? CheckedNewObject(jni, intent_cls, intent_ctor, j_action) : nullptr;
  if (!intent) {
    jni->PopLocalFrame(nullptr);
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to create Android camera Intent"});
    return;
  }

  jmethodID put_parcelable = CheckedGetMethodID(
      jni, intent_cls, "putExtra", "(Ljava/lang/String;Landroid/os/Parcelable;)Landroid/content/Intent;");
  jstring k_output = put_parcelable ? CheckedToJavaString(jni, "output") : nullptr;
  if (k_output) {
    (void)CheckedCallObjectMethod(jni, intent, put_parcelable, k_output, content_uri);
  }

  jmethodID add_flags =
      CheckedGetMethodID(jni, intent_cls, "addFlags", "(I)Landroid/content/Intent;");
  if (add_flags) {
    (void)CheckedCallObjectMethod(jni, intent, add_flags,
                                  kFlagGrantReadUriPermission | kFlagGrantWriteUriPermission);
  }

  // Attach ClipData so Android propagates URI read/write permissions to external camera apps.
  jobject resolver = android::GetContentResolver(jni, ctx);
  jclass clip_cls = resolver ? CheckedFindClass(jni, "android/content/ClipData") : nullptr;
  jmethodID new_uri = CheckedGetStaticMethodID(
      jni, clip_cls, "newUri",
      "(Landroid/content/ContentResolver;Ljava/lang/CharSequence;Landroid/net/Uri;)"
      "Landroid/content/ClipData;");
  jmethodID set_clip =
      new_uri ? CheckedGetMethodID(jni, intent_cls, "setClipData", "(Landroid/content/ClipData;)V")
              : nullptr;
  jstring label = set_clip ? CheckedToJavaString(jni, "nativeapi_camera") : nullptr;
  jobject clip =
      label ? CheckedCallStaticObjectMethod(jni, clip_cls, new_uri, resolver, label, content_uri)
            : nullptr;
  if (clip) {
    (void)CheckedCallVoidMethod(jni, intent, set_clip, clip);
  }

  jmethodID put_int =
      CheckedGetMethodID(jni, intent_cls, "putExtra", "(Ljava/lang/String;I)Landroid/content/Intent;");
  jmethodID put_bool =
      CheckedGetMethodID(jni, intent_cls, "putExtra", "(Ljava/lang/String;Z)Landroid/content/Intent;");
  if (is_video && options.max_video_duration_seconds > 0.0 && put_int) {
    jstring k_dur = CheckedToJavaString(jni, "android.intent.extra.durationLimit");
    if (k_dur) {
      (void)CheckedCallObjectMethod(
          jni, intent, put_int, k_dur,
          static_cast<jint>(std::max(1.0, std::floor(options.max_video_duration_seconds + 0.5))));
    }
  }

  if (options.preferred_camera == CameraDevice::Front) {
    if (put_int) {
      jstring k_facing = CheckedToJavaString(jni, "android.intent.extras.CAMERA_FACING");
      if (k_facing) {
        (void)CheckedCallObjectMethod(jni, intent, put_int, k_facing, static_cast<jint>(1));
      }
      jstring k_lens = CheckedToJavaString(jni, "android.intent.extras.LENS_FACING_FRONT");
      if (k_lens) {
        (void)CheckedCallObjectMethod(jni, intent, put_int, k_lens, static_cast<jint>(1));
      }
    }
    if (put_bool) {
      jstring k_front = CheckedToJavaString(jni, "android.intent.extra.USE_FRONT_CAMERA");
      if (k_front) {
        (void)CheckedCallObjectMethod(jni, intent, put_bool, k_front, JNI_TRUE);
      }
    }
  }

  std::string content_uri_str;
  {
    jclass uri_cls = CheckedGetObjectClass(jni, content_uri);
    jmethodID to_str = CheckedGetMethodID(jni, uri_cls, "toString", "()Ljava/lang/String;");
    auto j_str = static_cast<jstring>(CheckedCallObjectMethod(jni, content_uri, to_str));
    if (j_str) {
      content_uri_str = android::FromJavaString(jni, j_str);
    }
  }

  const int req_code = android::AllocateActivityResultRequest(
      [out_path, content_uri_str, is_video, once](JNIEnv*, int result_code, jobject) {
        if (result_code != kActivityResultOk) {
          detail::RemoveMediaCacheFile(out_path);
          once.Complete(CameraCaptureResult{MediaPickStatus::Cancelled, nullptr, {}});
          return;
        }
        std::thread([out_path, content_uri_str, is_video, once]() {
          const int64_t sz = file_io::GetPosixFileSize(out_path);
          if (sz <= 0) {
            detail::RemoveMediaCacheFile(out_path);
            once.Complete(CameraCaptureResult{
                MediaPickStatus::Failed, nullptr, "Camera capture produced an empty file"});
            return;
          }
          android::Environment worker_env;
          Size px{0.0, 0.0};
          double duration = 0.0;
          if (worker_env) {
            if (is_video) {
              ProbeAndroidVideoMetadata(worker_env.get(), out_path, px, duration);
            } else {
              px = ProbeAndroidImageBounds(worker_env.get(), out_path);
            }
          } else if (!is_video) {
            px = detail::ProbeImagePixelSizeFromFile(out_path);
          }

          detail::MediaAssetData data;
          data.media_type = is_video ? MediaType::Video : MediaType::Image;
          data.source_uri = content_uri_str.empty() ? ("file://" + out_path) : content_uri_str;
          data.local_path = out_path;
          data.file_name = file_io::ExtractDisplayName(out_path);
          data.mime_type = is_video ? "video/mp4" : "image/jpeg";
          data.byte_size = sz;
          data.pixel_size = px;
          data.duration = duration;
          data.owns_local_copy = true;
          auto asset = detail::MediaPickerAccess::CreateAsset(std::move(data));
          once.Complete(CameraCaptureResult{MediaPickStatus::Ok, std::move(asset), {}});
        }).detach();
      });

  if (req_code < 0) {
    jni->PopLocalFrame(nullptr);
    detail::RemoveMediaCacheFile(out_path);
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to allocate ActivityResult request code"});
    return;
  }

  const bool launched = android::StartActivityForResult(jni, intent, req_code);
  jni->PopLocalFrame(nullptr);
  if (!launched) {
    android::CancelActivityResultRequest(req_code);
    detail::RemoveMediaCacheFile(out_path);
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to launch Android camera Activity"});
  }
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
  return true;
}

bool MediaPicker::IsCameraSupported() {
  if (!android::IsInitialized()) {
    return false;
  }
  android::Environment env;
  jobject ctx = android::ApplicationContext();
  if (!env || !ctx) {
    return false;
  }
  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(jni);
    return false;
  }
  bool has_camera = false;
  jclass ctx_cls = CheckedGetObjectClass(jni, ctx);
  jmethodID get_pm =
      CheckedGetMethodID(jni, ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  jobject pm = CheckedCallObjectMethod(jni, ctx, get_pm);
  jclass pm_cls = CheckedGetObjectClass(jni, pm);
  jmethodID has_feat = CheckedGetMethodID(jni, pm_cls, "hasSystemFeature", "(Ljava/lang/String;)Z");
  jstring feat = has_feat ? CheckedToJavaString(jni, "android.hardware.camera.any") : nullptr;
  if (feat) {
    bool res = false;
    if (CheckedCallBooleanMethod(jni, pm, has_feat, res, feat)) {
      has_camera = res;
    }
  }
  jni->PopLocalFrame(nullptr);
  return has_camera;
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

  auto start_on_main = [options, once]() {
    if (!android::IsInitialized()) {
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Android runtime is not initialized"));
      return;
    }
    android::Environment env;
    jobject ctx = android::ApplicationContext();
    if (!env || !ctx) {
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Failed to acquire JNIEnv for MediaPicker"));
      return;
    }

    jobject intent = BuildMediaPickerIntent(env.get(), ctx, options);
    if (!intent) {
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Failed to build Android media picker Intent"));
      return;
    }

    const int req_code = android::AllocateActivityResultRequest(
        [options, once](JNIEnv* cb_env, int result_code, jobject data) {
          if (result_code != kActivityResultOk || !data || !cb_env) {
            once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
            return;
          }
          std::vector<std::string> uris = ExtractPickedUris(cb_env, data, options.max_selection);
          if (uris.empty()) {
            once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
            return;
          }

          const std::string cache_root = detail::ResolveMediaCacheRoot();
          std::thread([uris = std::move(uris), options, cache_root, once]() {
            android::Environment worker_env;
            jobject worker_ctx = android::ApplicationContext();
            if (!worker_env || !worker_ctx) {
              once.Complete(detail::MediaPickerAccess::CreateSession(
                  MediaPickStatus::Failed, {}, "Failed to attach worker thread to Android JVM"));
              return;
            }
            std::vector<std::shared_ptr<MediaAsset>> assets;
            assets.reserve(uris.size());
            for (const auto& uri : uris) {
              auto asset = ProcessPickedUriOnWorker(worker_env.get(), worker_ctx, uri, options,
                                                    cache_root);
              if (asset) {
                assets.push_back(std::move(asset));
              }
            }
            if (assets.empty()) {
              once.Complete(detail::MediaPickerAccess::CreateSession(
                  MediaPickStatus::Failed, {}, "Failed to stream selected media into cache"));
              return;
            }
            once.Complete(
                detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
          }).detach();
        });

    if (req_code < 0) {
      env.get()->DeleteLocalRef(intent);
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Failed to allocate Android ActivityResult request code"));
      return;
    }

    const bool launched = android::StartActivityForResult(env.get(), intent, req_code);
    env.get()->DeleteLocalRef(intent);
    if (!launched) {
      android::CancelActivityResultRequest(req_code);
      once.Complete(detail::MediaPickerAccess::CreateSession(
          MediaPickStatus::Failed, {}, "Failed to launch Android media picker Activity"));
    }
  };

  if (android::IsMainLooperThread() || !android::IsInitialized()) {
    start_on_main();
  } else if (!android::Post(std::move(start_on_main))) {
    once.Complete(detail::MediaPickerAccess::CreateSession(
        MediaPickStatus::Failed, {}, "Failed to dispatch media picker to Android main Looper"));
  }
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& options,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));

  auto start_on_main = [options, once]() {
    if (!android::IsInitialized()) {
      once.Complete(CameraCaptureResult{
          MediaPickStatus::Failed, nullptr, "Android runtime is not initialized"});
      return;
    }
    if (!IsCameraSupported()) {
      once.Complete(CameraCaptureResult{
          MediaPickStatus::Unsupported, nullptr, "Device has no camera hardware"});
      return;
    }

    android::Environment env;
    jobject ctx = android::ApplicationContext();
    if (!env || !ctx) {
      once.Complete(CameraCaptureResult{
          MediaPickStatus::Failed, nullptr, "Failed to acquire JNIEnv for camera capture"});
      return;
    }

    // Per Android docs, if the host declares android.permission.CAMERA in its Manifest,
    // we must have CAMERA granted before launching ACTION_IMAGE_CAPTURE / ACTION_VIDEO_CAPTURE.
    if (IsManifestPermissionDeclared(env.get(), ctx, "android.permission.CAMERA")) {
      const PermissionStatus cam_status =
          PermissionManager::GetInstance().GetStatus(Permission::Camera);
      if (cam_status != PermissionStatus::Granted) {
        PermissionManager::GetInstance().Request(
            Permission::Camera, [options, once](const PermissionResult& res) {
              if (res.status != PermissionStatus::Granted) {
                once.Complete(CameraCaptureResult{
                    MediaPickStatus::PermissionDenied, nullptr,
                    res.error_message.empty() ? "Camera permission denied" : res.error_message});
                return;
              }
              LaunchCameraIntentOnMain(options, once);
            });
        return;
      }
    }

    LaunchCameraIntentOnMain(options, once);
  };

  if (android::IsMainLooperThread() || !android::IsInitialized()) {
    start_on_main();
  } else if (!android::Post(std::move(start_on_main))) {
    once.Complete(CameraCaptureResult{
        MediaPickStatus::Failed, nullptr, "Failed to dispatch camera capture to Android main Looper"});
  }
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px) {
  if (data.local_path.empty()) {
    return nullptr;
  }
  android::Environment env;
  if (!env) {
    return nullptr;
  }
  JNIEnv* jni = env.get();
  if (jni->PushLocalFrame(24) != JNI_OK) {
    android::ClearException(jni);
    return nullptr;
  }

  std::shared_ptr<Image> result;
  if (data.media_type == MediaType::Video) {
    jclass mmr_cls = CheckedFindClass(jni, "android/media/MediaMetadataRetriever");
    jmethodID ctor = CheckedGetMethodID(jni, mmr_cls, "<init>", "()V");
    jmethodID set_ds =
        ctor ? CheckedGetMethodID(jni, mmr_cls, "setDataSource", "(Ljava/lang/String;)V") : nullptr;
    jmethodID release = set_ds ? CheckedGetMethodID(jni, mmr_cls, "release", "()V") : nullptr;
    jobject mmr = release ? CheckedNewObject(jni, mmr_cls, ctor) : nullptr;
    jstring j_path = mmr ? CheckedToJavaString(jni, data.local_path) : nullptr;
    if (j_path) {
      if (CheckedCallVoidMethod(jni, mmr, set_ds, j_path)) {
        jobject frame = nullptr;
        if (GetAndroidSdkInt(jni) >= 27) {
          jmethodID get_scaled = CheckedGetMethodID(
              jni, mmr_cls, "getScaledFrameAtTime", "(JIII)Landroid/graphics/Bitmap;");
          if (get_scaled) {
            frame = CheckedCallObjectMethod(jni, mmr, get_scaled, static_cast<jlong>(0),
                                            static_cast<jint>(2),
                                            static_cast<jint>(max_dimension_px),
                                            static_cast<jint>(max_dimension_px));
          }
        }
        if (!frame) {
          jmethodID get_frame =
              CheckedGetMethodID(jni, mmr_cls, "getFrameAtTime", "(JI)Landroid/graphics/Bitmap;");
          jobject raw = get_frame ? CheckedCallObjectMethod(jni, mmr, get_frame,
                                                            static_cast<jlong>(0),
                                                            static_cast<jint>(2))
                                  : nullptr;
          if (raw) {
            jobject scaled = ApplyExifAndScaleBitmap(jni, raw, 1, max_dimension_px);
            if (scaled && !jni->IsSameObject(scaled, raw)) {
              RecycleBitmap(jni, raw);
              frame = scaled;
            } else {
              frame = raw;
            }
          }
        }
        if (frame) {
          result = BitmapToNativeImage(jni, frame);
          RecycleBitmap(jni, frame);
        }
      }
      (void)CheckedCallVoidMethod(jni, mmr, release);
    }
  } else {
    int orient = 1;
    jobject bmp = DecodeSubsampledAndroidBitmap(jni, data.local_path, max_dimension_px, orient);
    if (bmp) {
      result = BitmapToNativeImage(jni, bmp);
      RecycleBitmap(jni, bmp);
    }
  }

  jni->PopLocalFrame(nullptr);
  return result;
}

}  // namespace detail
}  // namespace nativeapi
