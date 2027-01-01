#include <jni.h>

#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../foundation/log.h"
#include "../../permission_manager.h"
#include "../../permission_manager_internal.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr const char* kPrefsName = "nativeapi_permissions";
constexpr jint kModePrivate = 0;
constexpr jint kPermissionGranted = 0;
constexpr jint kPackageManagerGetPermissions = 0x00001000;
constexpr jint kFlagActivityNewTask = 0x10000000;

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

jobject AcquireSharedPreferences(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_prefs = env->GetMethodID(
      ctx_cls, "getSharedPreferences", "(Ljava/lang/String;I)Landroid/content/SharedPreferences;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_prefs) {
    return nullptr;
  }
  jstring name = android::ToJavaString(env, kPrefsName);
  if (!name) {
    return nullptr;
  }
  jobject prefs = env->CallObjectMethod(context, get_prefs, name, kModePrivate);
  env->DeleteLocalRef(name);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return prefs;
}

bool WasPermissionPreviouslyRequested(JNIEnv* env,
                                      jobject context,
                                      const std::string& android_perm) {
  jobject prefs = AcquireSharedPreferences(env, context);
  if (!prefs) {
    return false;
  }
  bool requested = false;
  jclass prefs_cls = env->GetObjectClass(prefs);
  jmethodID get_bool =
      prefs_cls ? env->GetMethodID(prefs_cls, "getBoolean", "(Ljava/lang/String;Z)Z") : nullptr;
  if (!android::ClearException(env) && get_bool) {
    jstring key = android::ToJavaString(env, "requested:" + android_perm);
    if (key) {
      requested = env->CallBooleanMethod(prefs, get_bool, key, JNI_FALSE) == JNI_TRUE;
      if (android::ClearException(env)) {
        requested = false;
      }
      env->DeleteLocalRef(key);
    }
  }
  if (prefs_cls) {
    env->DeleteLocalRef(prefs_cls);
  }
  env->DeleteLocalRef(prefs);
  return requested;
}

void MarkPermissionsRequested(JNIEnv* env,
                              jobject context,
                              const std::vector<std::string>& android_perms) {
  if (!env || !context || android_perms.empty()) {
    return;
  }
  jobject prefs = AcquireSharedPreferences(env, context);
  if (!prefs) {
    return;
  }
  jclass prefs_cls = env->GetObjectClass(prefs);
  jmethodID edit_method =
      prefs_cls
          ? env->GetMethodID(prefs_cls, "edit", "()Landroid/content/SharedPreferences$Editor;")
          : nullptr;
  jobject editor =
      (!android::ClearException(env) && edit_method) ? env->CallObjectMethod(prefs, edit_method)
                                                     : nullptr;
  if (!android::ClearException(env) && editor) {
    jclass editor_cls = env->GetObjectClass(editor);
    jmethodID put_bool =
        editor_cls
            ? env->GetMethodID(editor_cls, "putBoolean",
                               "(Ljava/lang/String;Z)Landroid/content/SharedPreferences$Editor;")
            : nullptr;
    jmethodID apply_method = editor_cls ? env->GetMethodID(editor_cls, "apply", "()V") : nullptr;
    if (!android::ClearException(env) && put_bool && apply_method) {
      for (const auto& perm : android_perms) {
        jstring key = android::ToJavaString(env, "requested:" + perm);
        if (key) {
          jobject ret = env->CallObjectMethod(editor, put_bool, key, JNI_TRUE);
          if (ret) {
            env->DeleteLocalRef(ret);
          }
          android::ClearException(env);
          env->DeleteLocalRef(key);
        }
      }
      env->CallVoidMethod(editor, apply_method);
      android::ClearException(env);
    }
    if (editor_cls) {
      env->DeleteLocalRef(editor_cls);
    }
    env->DeleteLocalRef(editor);
  }
  if (prefs_cls) {
    env->DeleteLocalRef(prefs_cls);
  }
  env->DeleteLocalRef(prefs);
}

bool CheckSelfPermissionGranted(JNIEnv* env,
                                jobject context,
                                int sdk_int,
                                const std::string& android_perm) {
  if (!env || !context || android_perm.empty()) {
    return false;
  }
  jstring perm_str = android::ToJavaString(env, android_perm);
  if (!perm_str) {
    return false;
  }
  bool granted = false;
  jclass ctx_cls = env->GetObjectClass(context);
  if (!android::ClearException(env) && ctx_cls) {
    if (sdk_int >= 23) {
      jmethodID check_self =
          env->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I");
      if (!android::ClearException(env) && check_self) {
        jint result = env->CallIntMethod(context, check_self, perm_str);
        if (!android::ClearException(env)) {
          granted = (result == kPermissionGranted);
        }
      }
    } else {
      // Pre-API 23 fallback: checkCallingOrSelfPermission.
      jmethodID check_legacy =
          env->GetMethodID(ctx_cls, "checkCallingOrSelfPermission", "(Ljava/lang/String;)I");
      if (!android::ClearException(env) && check_legacy) {
        jint result = env->CallIntMethod(context, check_legacy, perm_str);
        if (!android::ClearException(env)) {
          granted = (result == kPermissionGranted);
        }
      }
    }
    env->DeleteLocalRef(ctx_cls);
  }
  env->DeleteLocalRef(perm_str);
  return granted;
}

bool ShouldShowRationaleForString(JNIEnv* env,
                                  jobject activity,
                                  int sdk_int,
                                  const std::string& android_perm) {
  if (!env || !activity || sdk_int < 23 || android_perm.empty()) {
    return false;
  }
  jclass act_cls = env->GetObjectClass(activity);
  if (android::ClearException(env) || !act_cls) {
    return false;
  }
  jmethodID rationale_method = env->GetMethodID(act_cls, "shouldShowRequestPermissionRationale",
                                                "(Ljava/lang/String;)Z");
  env->DeleteLocalRef(act_cls);
  if (android::ClearException(env) || !rationale_method) {
    return false;
  }
  jstring perm_str = android::ToJavaString(env, android_perm);
  if (!perm_str) {
    return false;
  }
  jboolean res = env->CallBooleanMethod(activity, rationale_method, perm_str);
  env->DeleteLocalRef(perm_str);
  if (android::ClearException(env)) {
    return false;
  }
  return res == JNI_TRUE;
}

bool AreNotificationsEnabledPreApi33(JNIEnv* env, jobject context, int sdk_int) {
  if (!env || !context) {
    return false;
  }
  if (sdk_int < 24) {
    return true;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  jmethodID get_service =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_service) {
    return false;
  }
  jstring service_name = android::ToJavaString(env, "notification");
  if (!service_name) {
    return false;
  }
  jobject mgr = env->CallObjectMethod(context, get_service, service_name);
  env->DeleteLocalRef(service_name);
  if (android::ClearException(env) || !mgr) {
    return false;
  }
  bool enabled = true;
  jclass mgr_cls = env->GetObjectClass(mgr);
  jmethodID are_enabled =
      mgr_cls ? env->GetMethodID(mgr_cls, "areNotificationsEnabled", "()Z") : nullptr;
  if (!android::ClearException(env) && are_enabled) {
    jboolean res = env->CallBooleanMethod(mgr, are_enabled);
    if (!android::ClearException(env)) {
      enabled = (res == JNI_TRUE);
    }
  }
  if (mgr_cls) {
    env->DeleteLocalRef(mgr_cls);
  }
  env->DeleteLocalRef(mgr);
  return enabled;
}

// Reads PackageInfo.requestedPermissions once per process to detect missing
// AndroidManifest.xml declarations without false positives when unavailable.
bool QueryManifestRequestedPermissions(JNIEnv* env,
                                       jobject context,
                                       std::unordered_set<std::string>& out_perms) {
  if (!env || !context) {
    return false;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  jmethodID get_pm =
      env->GetMethodID(ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;");
  if (android::ClearException(env) || !get_pm) {
    env->DeleteLocalRef(ctx_cls);
    return false;
  }
  jmethodID get_pkg = env->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_pkg) {
    return false;
  }
  jobject pm = env->CallObjectMethod(context, get_pm);
  if (android::ClearException(env) || !pm) {
    if (pm) {
      env->DeleteLocalRef(pm);
    }
    return false;
  }
  jstring pkg = static_cast<jstring>(env->CallObjectMethod(context, get_pkg));
  if (android::ClearException(env) || !pkg) {
    env->DeleteLocalRef(pm);
    if (pkg) {
      env->DeleteLocalRef(pkg);
    }
    return false;
  }

  bool ok = false;
  jclass pm_cls = env->GetObjectClass(pm);
  jmethodID get_pkg_info =
      pm_cls ? env->GetMethodID(pm_cls, "getPackageInfo",
                                "(Ljava/lang/String;I)Landroid/content/pm/PackageInfo;")
             : nullptr;
  if (!android::ClearException(env) && get_pkg_info) {
    jobject info = env->CallObjectMethod(pm, get_pkg_info, pkg, kPackageManagerGetPermissions);
    if (!android::ClearException(env) && info) {
      jclass info_cls = env->GetObjectClass(info);
      jfieldID req_fid =
          info_cls ? env->GetFieldID(info_cls, "requestedPermissions", "[Ljava/lang/String;")
                   : nullptr;
      if (!android::ClearException(env) && req_fid) {
        auto arr = static_cast<jobjectArray>(env->GetObjectField(info, req_fid));
        if (!android::ClearException(env)) {
          if (!arr) {
            ok = true;
          } else {
            const jsize len = env->GetArrayLength(arr);
            if (!android::ClearException(env)) {
              for (jsize i = 0; i < len; ++i) {
                auto elem = static_cast<jstring>(env->GetObjectArrayElement(arr, i));
                if (!android::ClearException(env) && elem) {
                  try {
                    out_perms.insert(android::FromJavaString(env, elem));
                  } catch (...) {
                  }
                  env->DeleteLocalRef(elem);
                }
              }
              ok = true;
            }
            env->DeleteLocalRef(arr);
          }
        }
      }
      if (info_cls) {
        env->DeleteLocalRef(info_cls);
      }
      env->DeleteLocalRef(info);
    }
  }
  if (pm_cls) {
    env->DeleteLocalRef(pm_cls);
  }
  env->DeleteLocalRef(pm);
  env->DeleteLocalRef(pkg);
  return ok;
}

struct ManifestPermissionsSnapshot {
  std::unordered_set<std::string> declared;
  bool available = false;
};

ManifestPermissionsSnapshot CaptureManifestPermissionsSnapshot(JNIEnv* env, jobject context) {
  ManifestPermissionsSnapshot snapshot;
  snapshot.available = QueryManifestRequestedPermissions(env, context, snapshot.declared);
  return snapshot;
}

bool IsSpecDeclaredInManifest(const detail::AndroidPermissionSpec& spec,
                              const ManifestPermissionsSnapshot& manifest) {
  if (spec.permissions.empty()) {
    return true;
  }
  return detail::IsAndroidSpecDeclaredInManifest(spec, manifest.declared, manifest.available);
}

std::vector<std::string> FilterDeclaredPermissions(const std::vector<std::string>& perms,
                                                   const ManifestPermissionsSnapshot& manifest) {
  return detail::FilterDeclaredAndroidPermissions(perms, manifest.declared, manifest.available);
}

bool IsForegroundLocationGranted(JNIEnv* env, jobject context, int sdk_int) {
  return CheckSelfPermissionGranted(env, context, sdk_int,
                                    "android.permission.ACCESS_FINE_LOCATION") ||
         CheckSelfPermissionGranted(env, context, sdk_int,
                                    "android.permission.ACCESS_COARSE_LOCATION");
}

PermissionStatus EvaluateStatusWithEnv(
    JNIEnv* env,
    jobject context,
    jobject activity,
    int sdk_int,
    Permission permission,
    const ManifestPermissionsSnapshot* manifest = nullptr) {
  if (!PermissionManager::IsPermissionSupported(permission)) {
    return PermissionStatus::NotDetermined;
  }
  const auto spec = detail::MapAndroidPermission(permission, sdk_int);
  if (spec.implicitly_granted) {
    return PermissionStatus::Granted;
  }
  if (spec.use_notification_manager_check) {
    return AreNotificationsEnabledPreApi33(env, context, sdk_int)
               ? PermissionStatus::Granted
               : PermissionStatus::PermanentlyDenied;
  }
  if (spec.permissions.empty()) {
    return PermissionStatus::NotDetermined;
  }

  ManifestPermissionsSnapshot local_manifest;
  const ManifestPermissionsSnapshot& effective_manifest =
      manifest ? *manifest : (local_manifest = CaptureManifestPermissionsSnapshot(env, context));

  const bool manifest_declared = IsSpecDeclaredInManifest(spec, effective_manifest);
  const auto active_perms = FilterDeclaredPermissions(spec.permissions, effective_manifest);

  bool all_granted = !active_perms.empty();
  bool any_rationale = false;
  bool any_requested = false;
  for (const auto& p : active_perms) {
    if (!CheckSelfPermissionGranted(env, context, sdk_int, p)) {
      all_granted = false;
      if (ShouldShowRationaleForString(env, activity, sdk_int, p)) {
        any_rationale = true;
      }
      if (WasPermissionPreviouslyRequested(env, context, p)) {
        any_requested = true;
      }
    }
  }

  bool limited_granted = false;
  if (!all_granted && !spec.limited_permission.empty()) {
    limited_granted = CheckSelfPermissionGranted(env, context, sdk_int, spec.limited_permission);
  }

  return detail::ResolveAndroidPermissionStatus(all_granted, limited_granted, any_rationale,
                                                any_requested, manifest_declared);
}

PermissionStatus GetStatusWithManifest(Permission permission,
                                       const ManifestPermissionsSnapshot* manifest) {
  if (!PermissionManager::IsPermissionSupported(permission)) {
    return PermissionStatus::NotDetermined;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return PermissionStatus::Restricted;
  }
  const int sdk_int = GetSdkInt(env.get());
  jobject activity = android::AcquireCurrentActivity(env.get());
  const PermissionStatus status =
      EvaluateStatusWithEnv(env.get(), context, activity, sdk_int, permission, manifest);
  if (activity) {
    env.get()->DeleteLocalRef(activity);
  }
  return status;
}

}  // namespace

class PermissionManager::Impl {
 public:
  void RequestAndroidStrings(
      const std::vector<std::string>& android_perms,
      std::function<void(bool launched, std::string error)> on_done) {
    auto launch = [android_perms,
                   done_shared = std::make_shared<std::function<void(bool, std::string)>>(
                       std::move(on_done))]() {
      android::Environment env;
      jobject context = android::ApplicationContext();
      if (!env || !context) {
        if (*done_shared) {
          (*done_shared)(false, "Android runtime is not initialized");
        }
        return;
      }
      if (android_perms.empty()) {
        if (*done_shared) {
          (*done_shared)(true, {});
        }
        return;
      }

      const int request_code = android::AllocatePermissionsRequest(
          [done_shared](JNIEnv*, const std::vector<std::string>&, const std::vector<int>&) {
            if (*done_shared) {
              (*done_shared)(true, {});
            }
          });
      if (request_code < 0) {
        if (*done_shared) {
          (*done_shared)(false, "Failed to allocate Android permission request code");
        }
        return;
      }

      if (!android::RequestPermissions(env.get(), android_perms, request_code)) {
        android::CancelPermissionsRequest(request_code);
        if (*done_shared) {
          (*done_shared)(
              false, "No active Android Activity available to present permission dialog");
        }
        return;
      }

      // Only persist the requested marker after the system permission dialog
      // was actually launched, so headless / detached-Activity failures do not
      // poison subsequent GetStatus() calls into PermanentlyDenied.
      MarkPermissionsRequested(env.get(), context, android_perms);
    };

    if (android::IsInitialized() && !android::IsMainLooperThread()) {
      if (!android::Post(std::move(launch))) {
        launch();
      }
      return;
    }
    launch();
  }
};

PermissionManager::PermissionManager() : pimpl_(std::make_unique<Impl>()) {}

PermissionManager::~PermissionManager() = default;

PermissionManager& PermissionManager::GetInstance() {
  static PermissionManager instance;
  return instance;
}

bool PermissionManager::IsSupported() {
  return true;
}

bool PermissionManager::IsPermissionSupported(Permission permission) {
  switch (permission) {
    case Permission::Camera:
    case Permission::Microphone:
    case Permission::PhotosRead:
    case Permission::PhotosAdd:
    case Permission::AudioMediaRead:
    case Permission::LocationWhenInUse:
    case Permission::LocationAlways:
    case Permission::LocationCoarse:
    case Permission::Notifications:
    case Permission::Bluetooth:
    case Permission::Contacts:
    case Permission::Calendar:
    case Permission::Sensors:
      return true;
    case Permission::Reminders:
    case Permission::PasteboardRead:
    case Permission::Unknown:
      return false;
  }
  return false;
}

PermissionStatus PermissionManager::GetStatus(Permission permission) const {
  return GetStatusWithManifest(permission, nullptr);
}

bool PermissionManager::IsRationaleRecommended(Permission permission) const {
  if (!IsPermissionSupported(permission)) {
    return false;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return false;
  }
  const int sdk_int = GetSdkInt(env.get());
  if (sdk_int < 23) {
    return false;
  }
  const auto spec = detail::MapAndroidPermission(permission, sdk_int);
  if (spec.implicitly_granted || spec.use_notification_manager_check || spec.permissions.empty()) {
    return false;
  }
  jobject activity = android::AcquireCurrentActivity(env.get());
  if (!activity) {
    return false;
  }
  bool recommended = false;
  const ManifestPermissionsSnapshot manifest =
      CaptureManifestPermissionsSnapshot(env.get(), context);
  const auto active_perms = FilterDeclaredPermissions(spec.permissions, manifest);
  for (const auto& p : active_perms) {
    if (!CheckSelfPermissionGranted(env.get(), context, sdk_int, p) &&
        ShouldShowRationaleForString(env.get(), activity, sdk_int, p)) {
      recommended = true;
      break;
    }
  }
  env.get()->DeleteLocalRef(activity);
  return recommended;
}

void PermissionManager::Request(Permission permission,
                                std::function<void(const PermissionResult&)> callback) {
  detail::OncePermissionCallback<PermissionResult> once(std::move(callback));

  if (!IsPermissionSupported(permission)) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "Permission is not supported on Android"});
    return;
  }

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "Android runtime is not initialized"});
    return;
  }

  const int sdk_int = GetSdkInt(env.get());
  const auto spec = detail::MapAndroidPermission(permission, sdk_int);

  if (spec.implicitly_granted) {
    once.Complete(PermissionResult{permission, PermissionStatus::Granted, {}});
    return;
  }

  if (spec.use_notification_manager_check) {
    const bool enabled = AreNotificationsEnabledPreApi33(env.get(), context, sdk_int);
    once.Complete(PermissionResult{
        permission, enabled ? PermissionStatus::Granted : PermissionStatus::PermanentlyDenied, {}});
    return;
  }

  auto manifest = std::make_shared<const ManifestPermissionsSnapshot>(
      CaptureManifestPermissionsSnapshot(env.get(), context));

  if (!IsSpecDeclaredInManifest(spec, *manifest)) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "Required Android permission is not declared in AndroidManifest.xml"});
    return;
  }

  // Android 11+ (API 30+) two-step background location rule: foreground location
  // MUST already be granted before requesting ACCESS_BACKGROUND_LOCATION.
  if (spec.requires_foreground_location_first &&
      !IsForegroundLocationGranted(env.get(), context, sdk_int)) {
    once.Complete(PermissionResult{
        permission, PermissionStatus::Denied,
        "LocationWhenInUse must be granted before requesting LocationAlways on Android 11+ (API 30+)"});
    return;
  }

  jobject activity = android::AcquireCurrentActivity(env.get());
  const PermissionStatus current =
      EvaluateStatusWithEnv(env.get(), context, activity, sdk_int, permission, manifest.get());
  if (activity) {
    env.get()->DeleteLocalRef(activity);
  }
  if (current == PermissionStatus::Granted) {
    once.Complete(PermissionResult{permission, current, {}});
    return;
  }

  const auto to_request = FilterDeclaredPermissions(spec.permissions, *manifest);
  if (to_request.empty()) {
    // Spec is already verified as declared in AndroidManifest.xml (e.g. via
    // limited_permission such as READ_MEDIA_VISUAL_USER_SELECTED), so there are
    // no active primary permissions to prompt for. Return the current status
    // unchanged without error and without invoking the Java request flow.
    once.Complete(PermissionResult{permission, current, {}});
    return;
  }
  pimpl_->RequestAndroidStrings(
      to_request,
      [permission, manifest = std::move(manifest), once](bool launched, std::string error) {
        const PermissionStatus status = GetStatusWithManifest(permission, manifest.get());
        if (!launched) {
          once.Complete(PermissionResult{permission, status, std::move(error)});
          return;
        }
        once.Complete(PermissionResult{permission, status, {}});
      });
}

void PermissionManager::RequestMultiple(
    const std::vector<PermissionRequestItem>& items,
    std::function<void(std::shared_ptr<PermissionBatchResult>)> callback) {
  detail::OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> once(std::move(callback));
  if (items.empty()) {
    once.Complete(detail::PermissionBatchAccess::Create({}, {}, {}));
    return;
  }

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    once.Complete(detail::BuildBatchResultFromItems(
        items, [](Permission) { return PermissionStatus::Restricted; },
        "Android runtime is not initialized"));
    return;
  }

  const int sdk_int = GetSdkInt(env.get());
  auto manifest = std::make_shared<const ManifestPermissionsSnapshot>(
      CaptureManifestPermissionsSnapshot(env.get(), context));
  std::vector<std::string> primary_perms;
  std::unordered_set<std::string> seen_strings;
  bool wants_background_location = false;
  std::string first_error;

  for (const auto& item : items) {
    if (!IsPermissionSupported(item.permission)) {
      continue;
    }
    const auto spec = detail::MapAndroidPermission(item.permission, sdk_int);
    if (spec.implicitly_granted || spec.use_notification_manager_check ||
        spec.permissions.empty()) {
      continue;
    }
    if (!IsSpecDeclaredInManifest(spec, *manifest)) {
      if (first_error.empty()) {
        first_error = "One or more permissions are not declared in AndroidManifest.xml";
      }
      continue;
    }
    // API 30+: NEVER mix ACCESS_BACKGROUND_LOCATION into the same requestPermissions
    // call as foreground permissions (Android silently drops the entire request).
    if (spec.requires_foreground_location_first) {
      wants_background_location = true;
      continue;
    }
    const auto active = FilterDeclaredPermissions(spec.permissions, *manifest);
    for (const auto& p : active) {
      if (!CheckSelfPermissionGranted(env.get(), context, sdk_int, p) &&
          seen_strings.insert(p).second) {
        primary_perms.push_back(p);
      }
    }
  }

  auto finish_with_background = [this, items, sdk_int, wants_background_location, first_error,
                                 manifest = std::move(manifest),
                                 once](std::string primary_err) mutable {
    std::string combined_err = first_error.empty() ? primary_err : first_error;
    auto finalize = [items, manifest, once](std::string err,
                                            bool override_bg_denied,
                                            std::string bg_err) {
      if (err.empty() && !bg_err.empty()) {
        err = std::move(bg_err);
      }
      auto batch = detail::BuildBatchResultFromItems(
          items,
          [&manifest, override_bg_denied](Permission p) {
            if (!IsPermissionSupported(p)) {
              return PermissionStatus::Restricted;
            }
            if (override_bg_denied && p == Permission::LocationAlways) {
              return PermissionStatus::Denied;
            }
            return GetStatusWithManifest(p, manifest.get());
          },
          std::move(err));
      once.Complete(std::move(batch));
    };

    if (!wants_background_location) {
      finalize(std::move(combined_err), false, {});
      return;
    }

    android::Environment bg_env;
    jobject bg_ctx = android::ApplicationContext();
    if (!bg_env || !bg_ctx) {
      finalize(std::move(combined_err), false, "Android runtime is not initialized");
      return;
    }
    if (!IsForegroundLocationGranted(bg_env.get(), bg_ctx, sdk_int)) {
      finalize(std::move(combined_err), true,
               "LocationWhenInUse must be granted before requesting LocationAlways on Android 11+ (API 30+)");
      return;
    }
    if (CheckSelfPermissionGranted(bg_env.get(), bg_ctx, sdk_int,
                                   "android.permission.ACCESS_BACKGROUND_LOCATION")) {
      finalize(std::move(combined_err), false, {});
      return;
    }
    pimpl_->RequestAndroidStrings(
        {"android.permission.ACCESS_BACKGROUND_LOCATION"},
        [finalize, combined_err](bool launched, std::string err) mutable {
          finalize(std::move(combined_err), false, launched ? std::string() : std::move(err));
        });
  };

  if (primary_perms.empty()) {
    finish_with_background({});
    return;
  }

  pimpl_->RequestAndroidStrings(
      primary_perms, [finish_with_background](bool launched, std::string err) mutable {
        finish_with_background(launched ? std::string() : std::move(err));
      });
}

void PermissionManager::OpenAppSettingsAsync(std::function<void(bool)> callback) {
  detail::OncePermissionCallback<bool> once(std::move(callback));
  detail::DeliverPermissionCallbackOnMainThread([once]() {
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx) {
      once.Complete(false);
      return;
    }
    JNIEnv* jni = env.get();
    jobject activity = android::AcquireCurrentActivity(jni);
    jobject launcher = activity ? activity : app_ctx;

    bool opened = false;
    jclass ctx_cls = jni->GetObjectClass(launcher);
    if (android::ClearException(jni)) {
      ctx_cls = nullptr;
    }
    jmethodID get_pkg = nullptr;
    jmethodID start_act = nullptr;
    if (ctx_cls) {
      get_pkg = jni->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;");
      if (android::ClearException(jni)) {
        get_pkg = nullptr;
      }
      start_act = jni->GetMethodID(ctx_cls, "startActivity", "(Landroid/content/Intent;)V");
      if (android::ClearException(jni)) {
        start_act = nullptr;
      }
    }
    jclass uri_cls = jni->FindClass("android/net/Uri");
    if (android::ClearException(jni)) {
      uri_cls = nullptr;
    }
    jmethodID from_parts = nullptr;
    if (uri_cls) {
      from_parts = jni->GetStaticMethodID(
          uri_cls, "fromParts",
          "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
      if (android::ClearException(jni)) {
        from_parts = nullptr;
      }
    }
    jclass intent_cls = jni->FindClass("android/content/Intent");
    if (android::ClearException(jni)) {
      intent_cls = nullptr;
    }
    jmethodID intent_ctor = nullptr;
    jmethodID add_flags = nullptr;
    if (intent_cls) {
      intent_ctor =
          jni->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
      if (android::ClearException(jni)) {
        intent_ctor = nullptr;
      }
      add_flags = jni->GetMethodID(intent_cls, "addFlags", "(I)Landroid/content/Intent;");
      if (android::ClearException(jni)) {
        add_flags = nullptr;
      }
    }

    if (get_pkg && start_act && from_parts && intent_ctor && add_flags) {
      jstring pkg = static_cast<jstring>(jni->CallObjectMethod(launcher, get_pkg));
      if (android::ClearException(jni)) {
        pkg = nullptr;
      }
      jstring scheme = pkg ? android::ToJavaString(jni, "package") : nullptr;
      jstring action =
          scheme ? android::ToJavaString(jni, "android.settings.APPLICATION_DETAILS_SETTINGS")
                 : nullptr;
      if (pkg && scheme && action) {
        jobject uri = jni->CallStaticObjectMethod(uri_cls, from_parts, scheme, pkg, nullptr);
        if (!android::ClearException(jni) && uri) {
          jobject intent = jni->NewObject(intent_cls, intent_ctor, action, uri);
          if (!android::ClearException(jni) && intent) {
            jobject ret = jni->CallObjectMethod(intent, add_flags, kFlagActivityNewTask);
            if (ret) {
              jni->DeleteLocalRef(ret);
            }
            if (!android::ClearException(jni)) {
              jni->CallVoidMethod(launcher, start_act, intent);
              opened = !android::ClearException(jni);
            }
            jni->DeleteLocalRef(intent);
          }
          jni->DeleteLocalRef(uri);
        }
      }
      if (pkg) {
        jni->DeleteLocalRef(pkg);
      }
      if (scheme) {
        jni->DeleteLocalRef(scheme);
      }
      if (action) {
        jni->DeleteLocalRef(action);
      }
    }

    if (intent_cls) {
      jni->DeleteLocalRef(intent_cls);
    }
    if (uri_cls) {
      jni->DeleteLocalRef(uri_cls);
    }
    if (ctx_cls) {
      jni->DeleteLocalRef(ctx_cls);
    }
    if (activity) {
      jni->DeleteLocalRef(activity);
    }
    once.Complete(opened);
  });
}

}  // namespace nativeapi
