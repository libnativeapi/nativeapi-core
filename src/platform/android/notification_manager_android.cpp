#include "../../notification_manager.h"

#include <jni.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../notification_utils.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kNotificationId = 0x4e41;
constexpr const char* kDefaultChannelId = "nativeapi_default";
constexpr const char* kDefaultChannelName = "Notifications";
constexpr const char* kSilentChannelId = "nativeapi_default_silent";
constexpr const char* kSilentChannelName = "Silent Notifications";
constexpr const char* kPrefsName = "nativeapi.notifications";
constexpr const char* kPrefRequestedKey = "post_notifications_requested";
constexpr const char* kPostNotificationsPermission = "android.permission.POST_NOTIFICATIONS";

constexpr const char* kActionDeliver = "dev.nativeapi.ACTION_DELIVER_NOTIFICATION";
constexpr const char* kReceiverClassName = "dev.nativeapi.NativeApiNotificationReceiver";
constexpr const char* kReceiverClassJni = "dev/nativeapi/NativeApiNotificationReceiver";

constexpr const char* kExtraTag = "nativeapi.notification.tag";
constexpr const char* kExtraActionIndex = "nativeapi.notification.action_index";
constexpr const char* kExtraPayload = "nativeapi.notification.payload";
constexpr const char* kExtraArgument = "nativeapi.notification.argument";
constexpr const char* kExtraTitle = "nativeapi.notification.title";
constexpr const char* kExtraSubtitle = "nativeapi.notification.subtitle";
constexpr const char* kExtraBody = "nativeapi.notification.body";
constexpr const char* kExtraChannelId = "nativeapi.notification.channel_id";
constexpr const char* kExtraActions = "nativeapi.notification.actions";
constexpr const char* kExtraIsSilent = "nativeapi.notification.is_silent";
constexpr const char* kExtraBadgeNumber = "nativeapi.notification.badge_number";

constexpr jint kFlagActivitySingleTop = 0x20000000;
constexpr jint kFlagActivityClearTop = 0x04000000;
constexpr jint kFlagActivityNewTask = 0x10000000;
constexpr jint kPendingIntentUpdateCurrent = 0x08000000;
constexpr jint kPendingIntentImmutable = 0x04000000;
constexpr jint kAlarmRtcWakeup = 0;
constexpr size_t kMaxPendingActivations = 64;

struct PendingActivation {
  std::string argument;
  std::string tag;
  int action_index = -1;
  std::string payload;
};

struct FallbackTimer {
  uint64_t generation = 0;
  std::shared_ptr<std::atomic<bool>> cancelled;
};

struct AndroidNotificationHub {
  std::mutex mutex;
  bool initialized = false;
  bool initialized_once = false;
  bool permission_requested = false;
  uint64_t intent_handler_token = 0;
  uint64_t generation = 0;
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver;
  std::deque<PendingActivation> pending;
  std::unordered_map<std::string, NotificationChannel> channels;
  std::unordered_set<std::string> active_tags;
  std::unordered_set<std::string> alarm_tags;
  std::unordered_map<std::string, FallbackTimer> fallback_timers;
  std::string error;
};

AndroidNotificationHub& Hub() {
  static auto* hub = new AndroidNotificationHub;
  return *hub;
}

void SetError(const std::string& message) {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  hub.error = message;
}

void ClearError() {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  hub.error.clear();
}

void DispatchPermissionResult(std::function<void(const NotificationPermissionResult&)> callback,
                              NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!android::Post([callback, result] { callback(result); }))
    callback(result);
}

void DispatchBoolResult(std::function<void(bool)> callback, bool ok) {
  if (!callback)
    return;
  if (!android::Post([callback, ok] { callback(ok); }))
    callback(ok);
}

int GetAndroidSdkInt(JNIEnv* env) {
  if (!env)
    return 0;
  jclass version_cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !version_cls)
    return 0;
  jfieldID sdk_field = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
  if (android::ClearException(env) || !sdk_field) {
    env->DeleteLocalRef(version_cls);
    return 0;
  }
  const jint sdk = env->GetStaticIntField(version_cls, sdk_field);
  android::ClearException(env);
  env->DeleteLocalRef(version_cls);
  return static_cast<int>(sdk);
}

jobject GetSystemService(JNIEnv* env, jobject context, const char* service_name) {
  if (!env || !context)
    return nullptr;
  jclass context_cls = env->GetObjectClass(context);
  jmethodID get_service =
      context_cls ? env->GetMethodID(context_cls, "getSystemService",
                                     "(Ljava/lang/String;)Ljava/lang/Object;")
                  : nullptr;
  jstring name = android::ToJavaString(env, service_name);
  jobject service =
      (get_service && name) ? env->CallObjectMethod(context, get_service, name) : nullptr;
  const bool had_exc = android::ClearException(env);
  if (name)
    env->DeleteLocalRef(name);
  if (context_cls)
    env->DeleteLocalRef(context_cls);
  if (had_exc) {
    if (service)
      env->DeleteLocalRef(service);
    return nullptr;
  }
  return service;
}

bool AreNotificationsEnabled(JNIEnv* env, jobject context, int sdk_int) {
  if (sdk_int < 24)
    return true;
  jobject manager = GetSystemService(env, context, "notification");
  if (!manager)
    return true;
  jclass mgr_cls = env->GetObjectClass(manager);
  jmethodID method =
      mgr_cls ? env->GetMethodID(mgr_cls, "areNotificationsEnabled", "()Z") : nullptr;
  bool enabled = true;
  if (!android::ClearException(env) && method) {
    enabled = env->CallBooleanMethod(manager, method) == JNI_TRUE;
    if (android::ClearException(env))
      enabled = true;
  }
  if (mgr_cls)
    env->DeleteLocalRef(mgr_cls);
  env->DeleteLocalRef(manager);
  return enabled;
}

bool HasRequestedPermissionFlag(JNIEnv* env, jobject context) {
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    if (hub.permission_requested)
      return true;
  }
  if (!env || !context)
    return false;
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_prefs =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSharedPreferences",
                                 "(Ljava/lang/String;I)Landroid/content/SharedPreferences;")
              : nullptr;
  jstring prefs_name = android::ToJavaString(env, kPrefsName);
  jobject prefs =
      (get_prefs && prefs_name) ? env->CallObjectMethod(context, get_prefs, prefs_name, 0) : nullptr;
  bool result = false;
  if (!android::ClearException(env) && prefs) {
    jclass prefs_cls = env->GetObjectClass(prefs);
    jmethodID get_bool =
        prefs_cls ? env->GetMethodID(prefs_cls, "getBoolean", "(Ljava/lang/String;Z)Z") : nullptr;
    jstring key = android::ToJavaString(env, kPrefRequestedKey);
    if (!android::ClearException(env) && get_bool && key) {
      result = env->CallBooleanMethod(prefs, get_bool, key, JNI_FALSE) == JNI_TRUE;
      if (android::ClearException(env))
        result = false;
    }
    if (key)
      env->DeleteLocalRef(key);
    if (prefs_cls)
      env->DeleteLocalRef(prefs_cls);
    env->DeleteLocalRef(prefs);
  }
  if (prefs_name)
    env->DeleteLocalRef(prefs_name);
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);
  if (result) {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.permission_requested = true;
  }
  return result;
}

void RecordPermissionRequestedFlag(JNIEnv* env, jobject context) {
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.permission_requested = true;
  }
  if (!env || !context)
    return;
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_prefs =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSharedPreferences",
                                 "(Ljava/lang/String;I)Landroid/content/SharedPreferences;")
              : nullptr;
  jstring prefs_name = android::ToJavaString(env, kPrefsName);
  jobject prefs =
      (get_prefs && prefs_name) ? env->CallObjectMethod(context, get_prefs, prefs_name, 0) : nullptr;
  if (!android::ClearException(env) && prefs) {
    jclass prefs_cls = env->GetObjectClass(prefs);
    jmethodID edit_m =
        prefs_cls ? env->GetMethodID(prefs_cls, "edit",
                                     "()Landroid/content/SharedPreferences$Editor;")
                  : nullptr;
    jobject editor =
        (!android::ClearException(env) && edit_m) ? env->CallObjectMethod(prefs, edit_m) : nullptr;
    if (!android::ClearException(env) && editor) {
      jclass ed_cls = env->GetObjectClass(editor);
      jmethodID put_bool =
          ed_cls ? env->GetMethodID(ed_cls, "putBoolean",
                                    "(Ljava/lang/String;Z)Landroid/content/SharedPreferences$Editor;")
                 : nullptr;
      jmethodID apply_m = ed_cls ? env->GetMethodID(ed_cls, "apply", "()V") : nullptr;
      jstring key = android::ToJavaString(env, kPrefRequestedKey);
      if (!android::ClearException(env) && put_bool && apply_m && key) {
        jobject updated = env->CallObjectMethod(editor, put_bool, key, JNI_TRUE);
        if (!android::ClearException(env))
          env->CallVoidMethod(editor, apply_m);
        android::ClearException(env);
        if (updated)
          env->DeleteLocalRef(updated);
      }
      if (key)
        env->DeleteLocalRef(key);
      if (ed_cls)
        env->DeleteLocalRef(ed_cls);
      env->DeleteLocalRef(editor);
    }
    if (prefs_cls)
      env->DeleteLocalRef(prefs_cls);
    env->DeleteLocalRef(prefs);
  }
  if (prefs_name)
    env->DeleteLocalRef(prefs_name);
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);
}

bool ShouldShowRationale(JNIEnv* env) {
  jobject activity = android::AcquireCurrentActivity(env);
  if (!activity)
    return false;
  jclass act_cls = env->GetObjectClass(activity);
  jmethodID method =
      act_cls ? env->GetMethodID(act_cls, "shouldShowRequestPermissionRationale",
                                 "(Ljava/lang/String;)Z")
              : nullptr;
  jstring perm = android::ToJavaString(env, kPostNotificationsPermission);
  bool show = false;
  if (!android::ClearException(env) && method && perm) {
    show = env->CallBooleanMethod(activity, method, perm) == JNI_TRUE;
    if (android::ClearException(env))
      show = false;
  }
  if (perm)
    env->DeleteLocalRef(perm);
  if (act_cls)
    env->DeleteLocalRef(act_cls);
  env->DeleteLocalRef(activity);
  return show;
}

NotificationPermissionStatus QueryPermissionStatus(JNIEnv* env, jobject context) {
  if (!env || !context)
    return NotificationPermissionStatus::NotDetermined;
  const int sdk = GetAndroidSdkInt(env);
  const bool enabled = AreNotificationsEnabled(env, context, sdk);
  if (sdk < 33) {
    return enabled ? NotificationPermissionStatus::Granted : NotificationPermissionStatus::Denied;
  }

  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID check_perm =
      ctx_cls ? env->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I") : nullptr;
  jstring perm = android::ToJavaString(env, kPostNotificationsPermission);
  jint grant = -1;
  if (!android::ClearException(env) && check_perm && perm) {
    grant = env->CallIntMethod(context, check_perm, perm);
    if (android::ClearException(env))
      grant = -1;
  }
  if (perm)
    env->DeleteLocalRef(perm);
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);

  if (grant == 0) {  // PackageManager.PERMISSION_GRANTED
    return enabled ? NotificationPermissionStatus::Granted : NotificationPermissionStatus::Denied;
  }
  if (ShouldShowRationale(env))
    return NotificationPermissionStatus::Denied;
  if (HasRequestedPermissionFlag(env, context))
    return NotificationPermissionStatus::PermanentlyDenied;
  return NotificationPermissionStatus::NotDetermined;
}

jint MapImportance(NotificationImportance importance) {
  switch (importance) {
    case NotificationImportance::Min:
      return 1;  // IMPORTANCE_MIN
    case NotificationImportance::Low:
      return 2;  // IMPORTANCE_LOW
    case NotificationImportance::High:
      return 4;  // IMPORTANCE_HIGH
    case NotificationImportance::Default:
    default:
      return 3;  // IMPORTANCE_DEFAULT
  }
}

bool CreateAndroidChannel(JNIEnv* env,
                          jobject context,
                          const NotificationChannel& channel,
                          std::string& error) {
  const int sdk = GetAndroidSdkInt(env);
  if (sdk < 26)
    return true;
  jobject manager = GetSystemService(env, context, "notification");
  if (!manager) {
    error = "Android NotificationManager service is unavailable";
    return false;
  }
  jclass ch_cls = env->FindClass("android/app/NotificationChannel");
  jmethodID ctor =
      ch_cls ? env->GetMethodID(ch_cls, "<init>", "(Ljava/lang/String;Ljava/lang/CharSequence;I)V")
             : nullptr;
  jstring j_id = android::ToJavaString(env, channel.id);
  jstring j_name = android::ToJavaString(env, channel.name);
  jobject j_ch = (!android::ClearException(env) && ctor && j_id && j_name)
                     ? env->NewObject(ch_cls, ctor, j_id, j_name, MapImportance(channel.importance))
                     : nullptr;
  bool ok = false;
  if (!android::ClearException(env) && j_ch) {
    if (!channel.description.empty()) {
      jmethodID set_desc = env->GetMethodID(ch_cls, "setDescription", "(Ljava/lang/String;)V");
      jstring j_desc = android::ToJavaString(env, channel.description);
      if (!android::ClearException(env) && set_desc && j_desc)
        env->CallVoidMethod(j_ch, set_desc, j_desc);
      android::ClearException(env);
      if (j_desc)
        env->DeleteLocalRef(j_desc);
    }
    jmethodID set_vib = env->GetMethodID(ch_cls, "enableVibration", "(Z)V");
    if (!android::ClearException(env) && set_vib)
      env->CallVoidMethod(j_ch, set_vib, channel.enable_vibration ? JNI_TRUE : JNI_FALSE);
    android::ClearException(env);

    jmethodID set_badge = env->GetMethodID(ch_cls, "setShowBadge", "(Z)V");
    if (!android::ClearException(env) && set_badge)
      env->CallVoidMethod(j_ch, set_badge, channel.show_badge ? JNI_TRUE : JNI_FALSE);
    android::ClearException(env);

    if (!channel.enable_sound) {
      jmethodID set_sound =
          env->GetMethodID(ch_cls, "setSound", "(Landroid/net/Uri;Landroid/media/AudioAttributes;)V");
      if (!android::ClearException(env) && set_sound)
        env->CallVoidMethod(j_ch, set_sound, nullptr, nullptr);
      android::ClearException(env);
    }

    jclass mgr_cls = env->GetObjectClass(manager);
    jmethodID create_m =
        mgr_cls ? env->GetMethodID(mgr_cls, "createNotificationChannel",
                                   "(Landroid/app/NotificationChannel;)V")
                : nullptr;
    if (!android::ClearException(env) && create_m) {
      env->CallVoidMethod(manager, create_m, j_ch);
      ok = !android::ClearException(env);
    }
    if (mgr_cls)
      env->DeleteLocalRef(mgr_cls);
    env->DeleteLocalRef(j_ch);
  }
  if (j_name)
    env->DeleteLocalRef(j_name);
  if (j_id)
    env->DeleteLocalRef(j_id);
  if (ch_cls)
    env->DeleteLocalRef(ch_cls);
  env->DeleteLocalRef(manager);
  if (!ok)
    error = "Failed to create Android NotificationChannel";
  return ok;
}

void EnsureDefaultChannel(JNIEnv* env, jobject context, bool silent) {
  NotificationChannel def;
  def.id = silent ? kSilentChannelId : kDefaultChannelId;
  def.name = silent ? kSilentChannelName : kDefaultChannelName;
  def.importance = silent ? NotificationImportance::Low : NotificationImportance::Default;
  def.enable_sound = !silent;
  def.enable_vibration = !silent;
  std::string ignored;
  CreateAndroidChannel(env, context, def, ignored);
}

jint ResolveSmallIcon(JNIEnv* env, jobject context) {
  jint icon = 0;
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_app_info =
      ctx_cls ? env->GetMethodID(ctx_cls, "getApplicationInfo",
                                 "()Landroid/content/pm/ApplicationInfo;")
              : nullptr;
  jobject app_info =
      (!android::ClearException(env) && get_app_info) ? env->CallObjectMethod(context, get_app_info)
                                                      : nullptr;
  if (!android::ClearException(env) && app_info) {
    jclass info_cls = env->GetObjectClass(app_info);
    jfieldID icon_field = info_cls ? env->GetFieldID(info_cls, "icon", "I") : nullptr;
    if (!android::ClearException(env) && icon_field) {
      icon = env->GetIntField(app_info, icon_field);
      if (android::ClearException(env))
        icon = 0;
    }
    if (info_cls)
      env->DeleteLocalRef(info_cls);
    env->DeleteLocalRef(app_info);
  }
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);
  if (icon != 0)
    return icon;

  jclass drawable_cls = env->FindClass("android/R$drawable");
  jfieldID fallback =
      drawable_cls ? env->GetStaticFieldID(drawable_cls, "ic_dialog_info", "I") : nullptr;
  if (!android::ClearException(env) && fallback) {
    icon = env->GetStaticIntField(drawable_cls, fallback);
    if (android::ClearException(env))
      icon = 0;
  }
  if (drawable_cls)
    env->DeleteLocalRef(drawable_cls);
  return icon != 0 ? icon : 0x0108009b;
}

jobject BuildLaunchPendingIntent(JNIEnv* env,
                                 jobject context,
                                 int sdk_int,
                                 const std::string& tag,
                                 int action_index,
                                 const std::string& payload) {
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_pm =
      ctx_cls ? env->GetMethodID(ctx_cls, "getPackageManager",
                                 "()Landroid/content/pm/PackageManager;")
              : nullptr;
  jmethodID get_pkg =
      ctx_cls ? env->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;") : nullptr;
  jobject pm = (!android::ClearException(env) && get_pm) ? env->CallObjectMethod(context, get_pm)
                                                         : nullptr;
  jobject pkg =
      (!android::ClearException(env) && get_pkg) ? env->CallObjectMethod(context, get_pkg)
                                                 : nullptr;
  jobject intent = nullptr;
  if (!android::ClearException(env) && pm && pkg) {
    jclass pm_cls = env->GetObjectClass(pm);
    jmethodID get_launch =
        pm_cls ? env->GetMethodID(pm_cls, "getLaunchIntentForPackage",
                                  "(Ljava/lang/String;)Landroid/content/Intent;")
               : nullptr;
    if (!android::ClearException(env) && get_launch) {
      intent = env->CallObjectMethod(pm, get_launch, pkg);
      android::ClearException(env);
    }
    if (pm_cls)
      env->DeleteLocalRef(pm_cls);
  }
  if (!intent) {
    jobject activity = android::AcquireCurrentActivity(env);
    if (activity) {
      jclass act_cls = env->GetObjectClass(activity);
      jclass intent_cls = env->FindClass("android/content/Intent");
      jmethodID ctor = intent_cls ? env->GetMethodID(intent_cls, "<init>",
                                                     "(Landroid/content/Context;Ljava/lang/Class;)V")
                                  : nullptr;
      if (!android::ClearException(env) && ctor && act_cls) {
        intent = env->NewObject(intent_cls, ctor, context, act_cls);
        android::ClearException(env);
      }
      if (intent_cls)
        env->DeleteLocalRef(intent_cls);
      if (act_cls)
        env->DeleteLocalRef(act_cls);
      env->DeleteLocalRef(activity);
    }
  }

  jobject pending = nullptr;
  if (intent) {
    jclass intent_cls = env->GetObjectClass(intent);
    jmethodID set_flags = env->GetMethodID(intent_cls, "setFlags", "(I)Landroid/content/Intent;");
    jmethodID set_data =
        env->GetMethodID(intent_cls, "setData", "(Landroid/net/Uri;)Landroid/content/Intent;");
    jmethodID put_str = env->GetMethodID(
        intent_cls, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;");
    jmethodID put_int =
        env->GetMethodID(intent_cls, "putExtra", "(Ljava/lang/String;I)Landroid/content/Intent;");
    jclass uri_cls = env->FindClass("android/net/Uri");
    jmethodID uri_parse =
        uri_cls ? env->GetStaticMethodID(uri_cls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;")
                : nullptr;

    const std::string argument = detail::NotificationArgument(tag, action_index);
    if (!android::ClearException(env) && set_flags && set_data && put_str && put_int && uri_parse) {
      jobject r1 = env->CallObjectMethod(
          intent, set_flags, kFlagActivitySingleTop | kFlagActivityClearTop | kFlagActivityNewTask);
      if (r1)
        env->DeleteLocalRef(r1);
      jstring uri_str = android::ToJavaString(env, "nativeapi-notification://activate?" + argument);
      jobject uri = uri_str ? env->CallStaticObjectMethod(uri_cls, uri_parse, uri_str) : nullptr;
      if (uri) {
        jobject r2 = env->CallObjectMethod(intent, set_data, uri);
        if (r2)
          env->DeleteLocalRef(r2);
        env->DeleteLocalRef(uri);
      }
      if (uri_str)
        env->DeleteLocalRef(uri_str);

      auto put_string_extra = [&](const char* key, const std::string& val) {
        jstring jk = android::ToJavaString(env, key);
        jstring jv = android::ToJavaString(env, val);
        if (jk && jv) {
          jobject r = env->CallObjectMethod(intent, put_str, jk, jv);
          if (r)
            env->DeleteLocalRef(r);
        }
        android::ClearException(env);
        if (jk)
          env->DeleteLocalRef(jk);
        if (jv)
          env->DeleteLocalRef(jv);
      };
      put_string_extra(kExtraTag, tag);
      put_string_extra(kExtraPayload, payload);
      put_string_extra(kExtraArgument, argument);
      jstring idx_key = android::ToJavaString(env, kExtraActionIndex);
      if (idx_key) {
        jobject r = env->CallObjectMethod(intent, put_int, idx_key, static_cast<jint>(action_index));
        if (r)
          env->DeleteLocalRef(r);
        env->DeleteLocalRef(idx_key);
      }
      android::ClearException(env);

      jclass pi_cls = env->FindClass("android/app/PendingIntent");
      jmethodID get_activity =
          pi_cls ? env->GetStaticMethodID(
                       pi_cls, "getActivity",
                       "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;")
                 : nullptr;
      if (!android::ClearException(env) && get_activity) {
        jint flags = kPendingIntentUpdateCurrent;
        if (sdk_int >= 23)
          flags |= kPendingIntentImmutable;
        const jint req_code = detail::NotificationHashId(tag + "#" + std::to_string(action_index));
        pending = env->CallStaticObjectMethod(pi_cls, get_activity, context, req_code, intent, flags);
        if (android::ClearException(env)) {
          if (pending)
            env->DeleteLocalRef(pending);
          pending = nullptr;
        }
      }
      if (pi_cls)
        env->DeleteLocalRef(pi_cls);
    }
    if (uri_cls)
      env->DeleteLocalRef(uri_cls);
    env->DeleteLocalRef(intent_cls);
    env->DeleteLocalRef(intent);
  }
  if (pkg)
    env->DeleteLocalRef(pkg);
  if (pm)
    env->DeleteLocalRef(pm);
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);
  return pending;
}

bool PostImmediate(JNIEnv* env,
                   jobject context,
                   const NotificationRequest& request,
                   std::string& error) {
  if (!env || !context) {
    error = "Android runtime is not initialized";
    return false;
  }
  const int sdk = GetAndroidSdkInt(env);
  const std::string channel_id =
      !request.channel_id.empty()
          ? request.channel_id
          : (request.is_silent ? kSilentChannelId : kDefaultChannelId);
  if (sdk >= 26 && (channel_id == kDefaultChannelId || channel_id == kSilentChannelId)) {
    EnsureDefaultChannel(env, context, channel_id == kSilentChannelId);
  }

  jobject manager = GetSystemService(env, context, "notification");
  if (!manager) {
    error = "Android NotificationManager service is unavailable";
    return false;
  }

  jclass builder_cls = env->FindClass("android/app/Notification$Builder");
  jobject builder = nullptr;
  if (!android::ClearException(env) && builder_cls) {
    if (sdk >= 26) {
      jmethodID ctor =
          env->GetMethodID(builder_cls, "<init>", "(Landroid/content/Context;Ljava/lang/String;)V");
      jstring j_ch = android::ToJavaString(env, channel_id);
      if (!android::ClearException(env) && ctor && j_ch)
        builder = env->NewObject(builder_cls, ctor, context, j_ch);
      if (j_ch)
        env->DeleteLocalRef(j_ch);
    } else {
      jmethodID ctor = env->GetMethodID(builder_cls, "<init>", "(Landroid/content/Context;)V");
      if (!android::ClearException(env) && ctor)
        builder = env->NewObject(builder_cls, ctor, context);
    }
    android::ClearException(env);
  }
  if (!builder) {
    if (builder_cls)
      env->DeleteLocalRef(builder_cls);
    env->DeleteLocalRef(manager);
    error = "Failed to construct Android Notification.Builder";
    return false;
  }

  auto call_builder_str = [&](const char* name, const std::string& val) {
    jmethodID m =
        env->GetMethodID(builder_cls, name, "(Ljava/lang/CharSequence;)Landroid/app/Notification$Builder;");
    jstring js = android::ToJavaString(env, val);
    if (!android::ClearException(env) && m && js) {
      jobject r = env->CallObjectMethod(builder, m, js);
      if (r)
        env->DeleteLocalRef(r);
    }
    android::ClearException(env);
    if (js)
      env->DeleteLocalRef(js);
  };

  jmethodID set_icon =
      env->GetMethodID(builder_cls, "setSmallIcon", "(I)Landroid/app/Notification$Builder;");
  if (!android::ClearException(env) && set_icon) {
    jobject r = env->CallObjectMethod(builder, set_icon, ResolveSmallIcon(env, context));
    if (r)
      env->DeleteLocalRef(r);
  }
  android::ClearException(env);

  call_builder_str("setContentTitle", request.title);
  call_builder_str("setContentText", request.body);
  if (!request.subtitle.empty())
    call_builder_str("setSubText", request.subtitle);

  jmethodID set_auto =
      env->GetMethodID(builder_cls, "setAutoCancel", "(Z)Landroid/app/Notification$Builder;");
  if (!android::ClearException(env) && set_auto) {
    jobject r = env->CallObjectMethod(builder, set_auto, JNI_TRUE);
    if (r)
      env->DeleteLocalRef(r);
  }
  android::ClearException(env);

  if (request.badge_number >= 0) {
    jmethodID set_num =
        env->GetMethodID(builder_cls, "setNumber", "(I)Landroid/app/Notification$Builder;");
    if (!android::ClearException(env) && set_num) {
      jobject r =
          env->CallObjectMethod(builder, set_num, static_cast<jint>(request.badge_number));
      if (r)
        env->DeleteLocalRef(r);
    }
    android::ClearException(env);
  }

  if (request.is_silent) {
    jmethodID set_once =
        env->GetMethodID(builder_cls, "setOnlyAlertOnce", "(Z)Landroid/app/Notification$Builder;");
    if (!android::ClearException(env) && set_once) {
      jobject r = env->CallObjectMethod(builder, set_once, JNI_TRUE);
      if (r)
        env->DeleteLocalRef(r);
    }
    android::ClearException(env);
    if (sdk < 26) {
      jmethodID set_sound = env->GetMethodID(builder_cls, "setSound",
                                             "(Landroid/net/Uri;)Landroid/app/Notification$Builder;");
      if (!android::ClearException(env) && set_sound) {
        jobject r = env->CallObjectMethod(builder, set_sound, nullptr);
        if (r)
          env->DeleteLocalRef(r);
      }
      android::ClearException(env);
      jmethodID set_defaults =
          env->GetMethodID(builder_cls, "setDefaults", "(I)Landroid/app/Notification$Builder;");
      if (!android::ClearException(env) && set_defaults) {
        jobject r = env->CallObjectMethod(builder, set_defaults, static_cast<jint>(0));
        if (r)
          env->DeleteLocalRef(r);
      }
      android::ClearException(env);
    }
  }

  jobject content_pi =
      BuildLaunchPendingIntent(env, context, sdk, request.tag, -1, request.payload);
  if (content_pi) {
    jmethodID set_content_intent = env->GetMethodID(
        builder_cls, "setContentIntent", "(Landroid/app/PendingIntent;)Landroid/app/Notification$Builder;");
    if (!android::ClearException(env) && set_content_intent) {
      jobject r = env->CallObjectMethod(builder, set_content_intent, content_pi);
      if (r)
        env->DeleteLocalRef(r);
    }
    android::ClearException(env);
    env->DeleteLocalRef(content_pi);
  }

  jmethodID add_action = env->GetMethodID(
      builder_cls, "addAction",
      "(ILjava/lang/CharSequence;Landroid/app/PendingIntent;)Landroid/app/Notification$Builder;");
  android::ClearException(env);
  for (size_t i = 0; add_action && i < request.actions.size(); ++i) {
    jobject action_pi = BuildLaunchPendingIntent(env, context, sdk, request.tag,
                                                 static_cast<int>(i), request.payload);
    jstring label = android::ToJavaString(env, request.actions[i]);
    if (action_pi && label) {
      jobject r = env->CallObjectMethod(builder, add_action, static_cast<jint>(0), label, action_pi);
      if (r)
        env->DeleteLocalRef(r);
      android::ClearException(env);
    }
    if (label)
      env->DeleteLocalRef(label);
    if (action_pi)
      env->DeleteLocalRef(action_pi);
  }

  jmethodID build_m = env->GetMethodID(builder_cls, "build", "()Landroid/app/Notification;");
  jobject notification =
      (!android::ClearException(env) && build_m) ? env->CallObjectMethod(builder, build_m) : nullptr;
  bool ok = false;
  if (!android::ClearException(env) && notification) {
    jclass mgr_cls = env->GetObjectClass(manager);
    jmethodID notify_m =
        mgr_cls ? env->GetMethodID(mgr_cls, "notify",
                                   "(Ljava/lang/String;ILandroid/app/Notification;)V")
                : nullptr;
    jstring j_tag = android::ToJavaString(env, request.tag);
    if (!android::ClearException(env) && notify_m && j_tag) {
      env->CallVoidMethod(manager, notify_m, j_tag, kNotificationId, notification);
      ok = !android::ClearException(env);
    }
    if (j_tag)
      env->DeleteLocalRef(j_tag);
    if (mgr_cls)
      env->DeleteLocalRef(mgr_cls);
    env->DeleteLocalRef(notification);
  }
  env->DeleteLocalRef(builder);
  env->DeleteLocalRef(builder_cls);
  env->DeleteLocalRef(manager);

  if (!ok)
    error = "Failed to post Android notification";
  return ok;
}

jclass LoadAppClass(JNIEnv* env, jobject context, const char* dotted_name, const char* jni_name) {
  if (!env)
    return nullptr;
  if (context) {
    jclass ctx_cls = env->GetObjectClass(context);
    jmethodID get_cl =
        ctx_cls ? env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
    jobject cl =
        (!android::ClearException(env) && get_cl) ? env->CallObjectMethod(context, get_cl) : nullptr;
    if (ctx_cls)
      env->DeleteLocalRef(ctx_cls);
    if (!android::ClearException(env) && cl) {
      jclass cl_cls = env->GetObjectClass(cl);
      jmethodID load_m =
          cl_cls ? env->GetMethodID(cl_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
                 : nullptr;
      jstring jname = android::ToJavaString(env, dotted_name);
      jobject loaded = (!android::ClearException(env) && load_m && jname)
                           ? env->CallObjectMethod(cl, load_m, jname)
                           : nullptr;
      const bool had_exc = android::ClearException(env);
      if (jname)
        env->DeleteLocalRef(jname);
      if (cl_cls)
        env->DeleteLocalRef(cl_cls);
      env->DeleteLocalRef(cl);
      if (!had_exc && loaded)
        return static_cast<jclass>(loaded);
      if (loaded)
        env->DeleteLocalRef(loaded);
    }
  }
  jclass cls = env->FindClass(jni_name);
  if (android::ClearException(env)) {
    if (cls)
      env->DeleteLocalRef(cls);
    return nullptr;
  }
  return cls;
}

jobject BuildAlarmPendingIntent(JNIEnv* env,
                                jobject context,
                                int sdk_int,
                                const std::string& tag,
                                const NotificationRequest* request,
                                bool& receiver_available) {
  receiver_available = false;
  jclass receiver_cls = LoadAppClass(env, context, kReceiverClassName, kReceiverClassJni);
  if (!receiver_cls)
    return nullptr;

  jclass intent_cls = env->FindClass("android/content/Intent");
  jmethodID ctor_action =
      intent_cls ? env->GetMethodID(intent_cls, "<init>", "(Ljava/lang/String;)V") : nullptr;
  jstring action_str = android::ToJavaString(env, kActionDeliver);
  jobject intent = (!android::ClearException(env) && ctor_action && action_str)
                       ? env->NewObject(intent_cls, ctor_action, action_str)
                       : nullptr;
  if (action_str)
    env->DeleteLocalRef(action_str);
  if (android::ClearException(env) || !intent) {
    if (intent_cls)
      env->DeleteLocalRef(intent_cls);
    env->DeleteLocalRef(receiver_cls);
    return nullptr;
  }

  // Always set a unique URI keyed by tag so AlarmManager.cancel() matches cleanly.
  jclass uri_cls = env->FindClass("android/net/Uri");
  jmethodID uri_parse =
      uri_cls ? env->GetStaticMethodID(uri_cls, "parse", "(Ljava/lang/String;)Landroid/net/Uri;")
              : nullptr;
  jmethodID set_data =
      env->GetMethodID(intent_cls, "setData", "(Landroid/net/Uri;)Landroid/content/Intent;");
  jmethodID set_pkg =
      env->GetMethodID(intent_cls, "setPackage", "(Ljava/lang/String;)Landroid/content/Intent;");
  jmethodID set_class_name = env->GetMethodID(
      intent_cls, "setClassName",
      "(Landroid/content/Context;Ljava/lang/String;)Landroid/content/Intent;");

  if (!android::ClearException(env) && uri_parse && set_data) {
    jstring uri_s =
        android::ToJavaString(env, "nativeapi-notification://alarm?" + detail::NotificationArgument(tag));
    jobject uri = uri_s ? env->CallStaticObjectMethod(uri_cls, uri_parse, uri_s) : nullptr;
    if (uri) {
      jobject r = env->CallObjectMethod(intent, set_data, uri);
      if (r)
        env->DeleteLocalRef(r);
      env->DeleteLocalRef(uri);
    }
    if (uri_s)
      env->DeleteLocalRef(uri_s);
    android::ClearException(env);
  }
  if (uri_cls)
    env->DeleteLocalRef(uri_cls);

  // Check if manifest declares NativeApiNotificationReceiver; if not, ensure dynamic registration.
  bool manifest_registered = false;
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_pm =
      ctx_cls ? env->GetMethodID(ctx_cls, "getPackageManager",
                                 "()Landroid/content/pm/PackageManager;")
              : nullptr;
  jmethodID get_pkg =
      ctx_cls ? env->GetMethodID(ctx_cls, "getPackageName", "()Ljava/lang/String;") : nullptr;
  jobject pm = (!android::ClearException(env) && get_pm) ? env->CallObjectMethod(context, get_pm)
                                                         : nullptr;
  jobject pkg =
      (!android::ClearException(env) && get_pkg) ? env->CallObjectMethod(context, get_pkg)
                                                 : nullptr;
  if (pkg && set_pkg) {
    jobject r = env->CallObjectMethod(intent, set_pkg, pkg);
    if (r)
      env->DeleteLocalRef(r);
    android::ClearException(env);
  }
  if (pm && set_class_name) {
    jstring cls_name = android::ToJavaString(env, kReceiverClassName);
    if (cls_name) {
      jobject probe = env->CallObjectMethod(intent, set_class_name, context, cls_name);
      if (probe)
        env->DeleteLocalRef(probe);
      env->DeleteLocalRef(cls_name);
    }
    jclass pm_cls = env->GetObjectClass(pm);
    jmethodID query_m =
        pm_cls ? env->GetMethodID(pm_cls, "queryBroadcastReceivers",
                                  "(Landroid/content/Intent;I)Ljava/util/List;")
               : nullptr;
    jobject list = (!android::ClearException(env) && query_m)
                       ? env->CallObjectMethod(pm, query_m, intent, 0)
                       : nullptr;
    if (!android::ClearException(env) && list) {
      jclass list_cls = env->FindClass("java/util/List");
      jmethodID size_m = list_cls ? env->GetMethodID(list_cls, "size", "()I") : nullptr;
      if (!android::ClearException(env) && size_m) {
        manifest_registered = env->CallIntMethod(list, size_m) > 0;
        android::ClearException(env);
      }
      if (list_cls)
        env->DeleteLocalRef(list_cls);
      env->DeleteLocalRef(list);
    }
    if (pm_cls)
      env->DeleteLocalRef(pm_cls);
  }
  if (!manifest_registered) {
    // Clear explicit component so dynamic BroadcastReceiver matching action + scheme receives it.
    jmethodID set_comp = env->GetMethodID(
        intent_cls, "setComponent", "(Landroid/content/ComponentName;)Landroid/content/Intent;");
    if (!android::ClearException(env) && set_comp) {
      jobject r = env->CallObjectMethod(intent, set_comp, nullptr);
      if (r)
        env->DeleteLocalRef(r);
    }
    android::ClearException(env);
    jmethodID ensure_dyn = env->GetStaticMethodID(receiver_cls, "ensureDynamicReceiver",
                                                  "(Landroid/content/Context;)V");
    if (!android::ClearException(env) && ensure_dyn) {
      env->CallStaticVoidMethod(receiver_cls, ensure_dyn, context);
      android::ClearException(env);
    }
  }
  if (pkg)
    env->DeleteLocalRef(pkg);
  if (pm)
    env->DeleteLocalRef(pm);
  if (ctx_cls)
    env->DeleteLocalRef(ctx_cls);

  if (request) {
    jmethodID put_str = env->GetMethodID(
        intent_cls, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;");
    jmethodID put_int =
        env->GetMethodID(intent_cls, "putExtra", "(Ljava/lang/String;I)Landroid/content/Intent;");
    jmethodID put_bool =
        env->GetMethodID(intent_cls, "putExtra", "(Ljava/lang/String;Z)Landroid/content/Intent;");
    jmethodID put_arr = env->GetMethodID(
        intent_cls, "putExtra", "(Ljava/lang/String;[Ljava/lang/String;)Landroid/content/Intent;");
    auto put_s = [&](const char* k, const std::string& v) {
      if (!put_str)
        return;
      jstring jk = android::ToJavaString(env, k);
      jstring jv = android::ToJavaString(env, v);
      if (jk && jv) {
        jobject r = env->CallObjectMethod(intent, put_str, jk, jv);
        if (r)
          env->DeleteLocalRef(r);
      }
      android::ClearException(env);
      if (jk)
        env->DeleteLocalRef(jk);
      if (jv)
        env->DeleteLocalRef(jv);
    };
    put_s(kExtraTag, request->tag);
    put_s(kExtraTitle, request->title);
    put_s(kExtraSubtitle, request->subtitle);
    put_s(kExtraBody, request->body);
    put_s(kExtraChannelId, request->channel_id);
    put_s(kExtraPayload, request->payload);
    if (put_bool) {
      jstring jk = android::ToJavaString(env, kExtraIsSilent);
      if (jk) {
        jobject r =
            env->CallObjectMethod(intent, put_bool, jk, request->is_silent ? JNI_TRUE : JNI_FALSE);
        if (r)
          env->DeleteLocalRef(r);
        env->DeleteLocalRef(jk);
      }
      android::ClearException(env);
    }
    if (put_int) {
      jstring jk = android::ToJavaString(env, kExtraBadgeNumber);
      if (jk) {
        jobject r =
            env->CallObjectMethod(intent, put_int, jk, static_cast<jint>(request->badge_number));
        if (r)
          env->DeleteLocalRef(r);
        env->DeleteLocalRef(jk);
      }
      android::ClearException(env);
    }
    if (put_arr && !request->actions.empty()) {
      jclass str_cls = env->FindClass("java/lang/String");
      jobjectArray arr = str_cls ? env->NewObjectArray(static_cast<jsize>(request->actions.size()),
                                                       str_cls, nullptr)
                                 : nullptr;
      if (!android::ClearException(env) && arr) {
        for (size_t i = 0; i < request->actions.size(); ++i) {
          jstring elem = android::ToJavaString(env, request->actions[i]);
          if (elem) {
            env->SetObjectArrayElement(arr, static_cast<jsize>(i), elem);
            env->DeleteLocalRef(elem);
          }
        }
        jstring jk = android::ToJavaString(env, kExtraActions);
        if (jk) {
          jobject r = env->CallObjectMethod(intent, put_arr, jk, arr);
          if (r)
            env->DeleteLocalRef(r);
          env->DeleteLocalRef(jk);
        }
        android::ClearException(env);
        env->DeleteLocalRef(arr);
      }
      if (str_cls)
        env->DeleteLocalRef(str_cls);
    }
  }

  jclass pi_cls = env->FindClass("android/app/PendingIntent");
  jmethodID get_broadcast =
      pi_cls ? env->GetStaticMethodID(
                   pi_cls, "getBroadcast",
                   "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;")
             : nullptr;
  jobject pending = nullptr;
  if (!android::ClearException(env) && get_broadcast) {
    jint flags = kPendingIntentUpdateCurrent;
    if (sdk_int >= 23)
      flags |= kPendingIntentImmutable;
    const jint req_code = detail::NotificationHashId("alarm:" + tag);
    pending = env->CallStaticObjectMethod(pi_cls, get_broadcast, context, req_code, intent, flags);
    if (android::ClearException(env)) {
      if (pending)
        env->DeleteLocalRef(pending);
      pending = nullptr;
    } else if (pending) {
      receiver_available = true;
    }
  }
  if (pi_cls)
    env->DeleteLocalRef(pi_cls);
  env->DeleteLocalRef(intent);
  env->DeleteLocalRef(intent_cls);
  env->DeleteLocalRef(receiver_cls);
  return pending;
}

bool ScheduleAlarm(JNIEnv* env,
                   jobject context,
                   const NotificationRequest& request,
                   bool& receiver_available,
                   std::string& error) {
  const int sdk = GetAndroidSdkInt(env);
  jobject pending =
      BuildAlarmPendingIntent(env, context, sdk, request.tag, &request, receiver_available);
  if (!receiver_available || !pending) {
    if (pending)
      env->DeleteLocalRef(pending);
    return false;
  }

  jobject alarm_mgr = GetSystemService(env, context, "alarm");
  if (!alarm_mgr) {
    env->DeleteLocalRef(pending);
    error = "Android AlarmManager service is unavailable";
    return false;
  }

  jclass sys_cls = env->FindClass("java/lang/System");
  jmethodID now_m = sys_cls ? env->GetStaticMethodID(sys_cls, "currentTimeMillis", "()J") : nullptr;
  const jlong now_ms = (!android::ClearException(env) && now_m)
                           ? env->CallStaticLongMethod(sys_cls, now_m)
                           : 0;
  if (sys_cls)
    env->DeleteLocalRef(sys_cls);

  const jlong trigger_at = now_ms + static_cast<jlong>(request.delay_ms);
  jclass alarm_cls = env->GetObjectClass(alarm_mgr);
  jmethodID set_method = nullptr;
  if (sdk >= 23) {
    set_method =
        env->GetMethodID(alarm_cls, "setAndAllowWhileIdle", "(IJLandroid/app/PendingIntent;)V");
    android::ClearException(env);
  }
  if (!set_method) {
    set_method = env->GetMethodID(alarm_cls, "set", "(IJLandroid/app/PendingIntent;)V");
    android::ClearException(env);
  }
  bool ok = false;
  if (set_method) {
    env->CallVoidMethod(alarm_mgr, set_method, kAlarmRtcWakeup, trigger_at, pending);
    ok = !android::ClearException(env);
  }
  env->DeleteLocalRef(alarm_cls);
  env->DeleteLocalRef(alarm_mgr);
  env->DeleteLocalRef(pending);
  if (!ok)
    error = "Failed to schedule notification via Android AlarmManager";
  return ok;
}

void CancelAlarmForTag(JNIEnv* env, jobject context, const std::string& tag) {
  if (!env || !context)
    return;
  const int sdk = GetAndroidSdkInt(env);
  bool available = false;
  jobject pending = BuildAlarmPendingIntent(env, context, sdk, tag, nullptr, available);
  if (!pending)
    return;
  jobject alarm_mgr = GetSystemService(env, context, "alarm");
  if (alarm_mgr) {
    jclass alarm_cls = env->GetObjectClass(alarm_mgr);
    jmethodID cancel_m =
        alarm_cls ? env->GetMethodID(alarm_cls, "cancel", "(Landroid/app/PendingIntent;)V")
                  : nullptr;
    if (!android::ClearException(env) && cancel_m) {
      env->CallVoidMethod(alarm_mgr, cancel_m, pending);
      android::ClearException(env);
    }
    if (alarm_cls)
      env->DeleteLocalRef(alarm_cls);
    env->DeleteLocalRef(alarm_mgr);
  }
  jclass pi_cls = env->GetObjectClass(pending);
  jmethodID pi_cancel = pi_cls ? env->GetMethodID(pi_cls, "cancel", "()V") : nullptr;
  if (!android::ClearException(env) && pi_cancel) {
    env->CallVoidMethod(pending, pi_cancel);
    android::ClearException(env);
  }
  if (pi_cls)
    env->DeleteLocalRef(pi_cls);
  env->DeleteLocalRef(pending);
}

void CancelFallbackTimerLocked(const std::string& tag) {
  auto& hub = Hub();
  auto it = hub.fallback_timers.find(tag);
  if (it == hub.fallback_timers.end())
    return;
  if (it->second.cancelled)
    it->second.cancelled->store(true, std::memory_order_release);
  hub.fallback_timers.erase(it);
}

bool HandleNotificationIntent(JNIEnv* env, jobject intent, bool /*is_launch*/) {
  if (!env || !intent)
    return false;
  jclass intent_cls = env->GetObjectClass(intent);
  if (android::ClearException(env) || !intent_cls)
    return false;

  jmethodID has_extra = env->GetMethodID(intent_cls, "hasExtra", "(Ljava/lang/String;)Z");
  jmethodID get_str =
      env->GetMethodID(intent_cls, "getStringExtra", "(Ljava/lang/String;)Ljava/lang/String;");
  jmethodID get_int = env->GetMethodID(intent_cls, "getIntExtra", "(Ljava/lang/String;I)I");
  jmethodID remove_extra = env->GetMethodID(intent_cls, "removeExtra", "(Ljava/lang/String;)V");
  if (android::ClearException(env) || !has_extra || !get_str || !get_int) {
    env->DeleteLocalRef(intent_cls);
    return false;
  }

  jstring tag_key = android::ToJavaString(env, kExtraTag);
  const bool has_tag = tag_key && env->CallBooleanMethod(intent, has_extra, tag_key) == JNI_TRUE;
  if (android::ClearException(env) || !has_tag) {
    if (tag_key)
      env->DeleteLocalRef(tag_key);
    env->DeleteLocalRef(intent_cls);
    return false;
  }

  auto read_string_extra = [&](const char* key) -> std::string {
    jstring jk = android::ToJavaString(env, key);
    if (!jk)
      return {};
    auto jval = static_cast<jstring>(env->CallObjectMethod(intent, get_str, jk));
    env->DeleteLocalRef(jk);
    if (android::ClearException(env) || !jval)
      return {};
    std::string out;
    try {
      out = android::FromJavaString(env, jval);
    } catch (...) {
      out.clear();
    }
    env->DeleteLocalRef(jval);
    return out;
  };

  const std::string tag = read_string_extra(kExtraTag);
  const std::string payload = read_string_extra(kExtraPayload);
  std::string argument = read_string_extra(kExtraArgument);
  int action_index = -1;
  jstring idx_key = android::ToJavaString(env, kExtraActionIndex);
  if (idx_key) {
    action_index = static_cast<int>(env->CallIntMethod(intent, get_int, idx_key, static_cast<jint>(-1)));
    if (android::ClearException(env))
      action_index = -1;
    env->DeleteLocalRef(idx_key);
  }
  if (argument.empty())
    argument = detail::NotificationArgument(tag, action_index);

  // Consume extras so activity recreation / rotation does not re-emit the same activation.
  if (remove_extra) {
    for (const char* key : {kExtraTag, kExtraActionIndex, kExtraPayload, kExtraArgument}) {
      jstring jk = android::ToJavaString(env, key);
      if (jk) {
        env->CallVoidMethod(intent, remove_extra, jk);
        android::ClearException(env);
        env->DeleteLocalRef(jk);
      }
    }
  }
  env->DeleteLocalRef(tag_key);
  env->DeleteLocalRef(intent_cls);

  if (tag.empty())
    return false;

  std::function<void(std::unique_ptr<NotificationEvent>)> deliver_copy;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.active_tags.erase(tag);
    if (hub.deliver) {
      deliver_copy = hub.deliver;
    } else if (!hub.initialized_once) {
      if (hub.pending.size() >= kMaxPendingActivations)
        hub.pending.pop_front();
      hub.pending.push_back(PendingActivation{argument, tag, action_index, payload});
    }
  }
  if (deliver_copy) {
    deliver_copy(
        std::make_unique<NotificationActivatedEvent>(argument, tag, action_index, payload));
  }
  return true;
}

void EnsureIntentHandlerRegisteredLocked() {
  auto& hub = Hub();
  if (hub.intent_handler_token == 0) {
    hub.intent_handler_token = android::RegisterNewIntentHandler(HandleNotificationIntent);
  }
}

const bool kAndroidIntentHandlerRegistered = [] {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  EnsureIntentHandlerRegisteredLocked();
  return true;
}();

}  // namespace

class NotificationManager::Impl {};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {
  (void)kAndroidIntentHandlerRegistered;
}

NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}

NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}

bool NotificationManager::IsSupported() {
  return true;
}

bool NotificationManager::Initialize() {
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Initialize android runtime before NotificationManager::Initialize()");
    return false;
  }
  std::deque<PendingActivation> to_flush;
  std::function<void(std::unique_ptr<NotificationEvent>)> deliver_copy;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    EnsureIntentHandlerRegisteredLocked();
    hub.error.clear();
    if (hub.initialized)
      return true;
    hub.initialized = true;
    hub.initialized_once = true;
    hub.deliver = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
        [this](auto event) { EmitAsync(std::move(event)); }));
    deliver_copy = hub.deliver;
    to_flush.swap(hub.pending);
  }
  for (const auto& item : to_flush) {
    if (deliver_copy) {
      deliver_copy(std::make_unique<NotificationActivatedEvent>(
          item.argument, item.tag, item.action_index, item.payload));
    }
  }
  return true;
}

bool NotificationManager::InitializeForApp(const std::string&, NotificationShortcutPolicy) {
  return Initialize();
}

void NotificationManager::Shutdown() {
  uint64_t token = 0;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.initialized = false;
    hub.deliver = {};
    hub.pending.clear();
    for (auto& entry : hub.fallback_timers) {
      if (entry.second.cancelled)
        entry.second.cancelled->store(true, std::memory_order_release);
    }
    hub.fallback_timers.clear();
    token = hub.intent_handler_token;
    hub.intent_handler_token = 0;
  }
  if (token != 0)
    android::RemoveNewIntentHandler(token);
}

void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    DispatchPermissionResult(std::move(callback), NotificationPermissionStatus::NotDetermined);
    return;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  const auto status = (env && context) ? QueryPermissionStatus(env.get(), context)
                                       : NotificationPermissionStatus::NotDetermined;
  DispatchPermissionResult(std::move(callback), status);
}

void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions&,
    std::function<void(const NotificationPermissionResult&)> callback) {
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Initialize android runtime before requesting notification permission");
    DispatchPermissionResult(std::move(callback), NotificationPermissionStatus::NotDetermined);
    return;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("JNI environment unavailable");
    DispatchPermissionResult(std::move(callback), NotificationPermissionStatus::NotDetermined);
    return;
  }

  const int sdk = GetAndroidSdkInt(env.get());
  if (sdk < 33) {
    const auto status = QueryPermissionStatus(env.get(), context);
    DispatchPermissionResult(std::move(callback), status);
    return;
  }

  const auto current = QueryPermissionStatus(env.get(), context);
  if (current == NotificationPermissionStatus::Granted) {
    DispatchPermissionResult(std::move(callback), current);
    return;
  }

  RecordPermissionRequestedFlag(env.get(), context);

  auto shared_cb =
      std::make_shared<std::function<void(const NotificationPermissionResult&)>>(std::move(callback));
  const int request_code = android::AllocatePermissionsRequest(
      [shared_cb](JNIEnv* cb_env,
                  const std::vector<std::string>& permissions,
                  const std::vector<int>& grant_results) {
        bool granted = false;
        for (size_t i = 0; i < permissions.size() && i < grant_results.size(); ++i) {
          if (permissions[i] == kPostNotificationsPermission) {
            granted = (grant_results[i] == 0);
            break;
          }
        }
        NotificationPermissionStatus status = NotificationPermissionStatus::Denied;
        jobject ctx = android::ApplicationContext();
        if (granted) {
          const int cb_sdk = GetAndroidSdkInt(cb_env);
          status = AreNotificationsEnabled(cb_env, ctx, cb_sdk)
                       ? NotificationPermissionStatus::Granted
                       : NotificationPermissionStatus::Denied;
        } else {
          status = ShouldShowRationale(cb_env) ? NotificationPermissionStatus::Denied
                                               : NotificationPermissionStatus::PermanentlyDenied;
        }
        DispatchPermissionResult(*shared_cb, status);
      });

  if (request_code < 0) {
    SetError("Failed to allocate Android permission request code");
    DispatchPermissionResult(*shared_cb, current);
    return;
  }

  if (!android::RequestPermissions(env.get(), {kPostNotificationsPermission}, request_code)) {
    android::CancelPermissionsRequest(request_code);
    SetError("Failed to launch Android POST_NOTIFICATIONS permission request (no active Activity)");
    DispatchPermissionResult(*shared_cb, current);
  }
}

bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  std::string err;
  if (!detail::ValidateNotificationChannel(channel, err)) {
    SetError(err);
    return false;
  }
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.channels[channel.id] = channel;
  }
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Initialize android runtime before registering a notification channel");
    return false;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("JNI environment unavailable");
    return false;
  }
  if (!CreateAndroidChannel(env.get(), context, channel, err)) {
    SetError(err);
    return false;
  }
  ClearError();
  return true;
}

void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  std::string err;
  if (!detail::ValidateNotificationRequest(request, std::numeric_limits<size_t>::max(), err)) {
    SetError(err);
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Initialize android runtime before posting notifications");
    DispatchBoolResult(std::move(callback), false);
    return;
  }

  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    CancelFallbackTimerLocked(request.tag);
  }

  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("JNI environment unavailable");
    DispatchBoolResult(std::move(callback), false);
    return;
  }

  CancelAlarmForTag(env.get(), context, request.tag);

  if (request.delay_ms == 0) {
    const bool ok = PostImmediate(env.get(), context, request, err);
    if (ok) {
      {
        auto& hub = Hub();
        std::lock_guard<std::mutex> lock(hub.mutex);
        hub.active_tags.insert(request.tag);
        hub.alarm_tags.erase(request.tag);
        hub.error.clear();
      }
      EmitAsync<NotificationShownEvent>(request.tag);
    } else {
      SetError(err);
      EmitAsync<NotificationFailedEvent>(request.tag, err);
    }
    DispatchBoolResult(std::move(callback), ok);
    return;
  }

  // Delayed delivery: prefer AlarmManager.setAndAllowWhileIdle with NativeApiNotificationReceiver.
  bool receiver_available = false;
  const bool scheduled = ScheduleAlarm(env.get(), context, request, receiver_available, err);
  if (receiver_available) {
    if (scheduled) {
      {
        auto& hub = Hub();
        std::lock_guard<std::mutex> lock(hub.mutex);
        hub.alarm_tags.insert(request.tag);
        hub.active_tags.insert(request.tag);
        hub.error.clear();
      }
      DispatchBoolResult(std::move(callback), true);
    } else {
      SetError(err);
      EmitAsync<NotificationFailedEvent>(request.tag, err);
      DispatchBoolResult(std::move(callback), false);
    }
    return;
  }

  // Pure-C++ host without NativeApiNotificationReceiver.class: fall back to a cancellable timer.
  auto cancelled = std::make_shared<std::atomic<bool>>(false);
  uint64_t gen = 0;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    gen = ++hub.generation;
    hub.fallback_timers[request.tag] = FallbackTimer{gen, cancelled};
    hub.active_tags.insert(request.tag);
    hub.error.clear();
  }
  auto emit_event = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
      [this](auto event) { EmitAsync(std::move(event)); }));
  std::thread([request, cancelled, gen, emit_event = std::move(emit_event)] {
    std::this_thread::sleep_for(std::chrono::milliseconds(request.delay_ms));
    if (cancelled->load(std::memory_order_acquire))
      return;
    android::Post([request, cancelled, gen, emit_event] {
      if (cancelled->load(std::memory_order_acquire))
        return;
      {
        auto& hub = Hub();
        std::lock_guard<std::mutex> lock(hub.mutex);
        auto it = hub.fallback_timers.find(request.tag);
        if (it == hub.fallback_timers.end() || it->second.generation != gen)
          return;
        hub.fallback_timers.erase(it);
      }
      android::Environment env;
      jobject ctx = android::ApplicationContext();
      std::string post_err;
      if (env && ctx && PostImmediate(env.get(), ctx, request, post_err)) {
        emit_event(std::make_unique<NotificationShownEvent>(request.tag));
      } else {
        if (post_err.empty())
          post_err = "Failed to post delayed Android notification";
        SetError(post_err);
        emit_event(std::make_unique<NotificationFailedEvent>(request.tag, post_err));
      }
    });
  }).detach();
  DispatchBoolResult(std::move(callback), true);
}

bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button_label) {
  return ShowLocal(tag, title, "", message, false, detail::NotificationButtons(button_label));
}

bool NotificationManager::ShowLocal(const std::string& tag,
                                    const std::string& title,
                                    const std::string& subtitle,
                                    const std::string& message,
                                    bool is_silent,
                                    const std::vector<std::string>& actions) {
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    if (!hub.initialized) {
      hub.error = "Initialize notifications first";
      return false;
    }
  }
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.subtitle = subtitle;
  request.body = message;
  request.is_silent = is_silent;
  request.actions = actions;
  std::string err;
  if (!detail::ValidateNotificationRequest(request, std::numeric_limits<size_t>::max(), err)) {
    SetError(err);
    return false;
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("Android runtime is not initialized");
    return false;
  }
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    CancelFallbackTimerLocked(tag);
  }
  CancelAlarmForTag(env.get(), context, tag);
  if (!PostImmediate(env.get(), context, request, err)) {
    SetError(err);
    return false;
  }
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    hub.active_tags.insert(tag);
    hub.alarm_tags.erase(tag);
    hub.error.clear();
  }
  EmitAsync<NotificationShownEvent>(tag);
  return true;
}

bool NotificationManager::Remove(const std::string& tag) {
  if (tag.empty() || detail::HasEmbeddedNul(tag)) {
    SetError("Notification tag must be non-empty without NUL characters");
    return false;
  }
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Android runtime is not initialized");
    return false;
  }
  bool was_active = false;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    CancelFallbackTimerLocked(tag);
    was_active = hub.active_tags.erase(tag) > 0;
    hub.alarm_tags.erase(tag);
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("JNI environment unavailable");
    return false;
  }
  CancelAlarmForTag(env.get(), context, tag);

  jobject manager = GetSystemService(env.get(), context, "notification");
  if (!manager) {
    SetError("Android NotificationManager service is unavailable");
    return false;
  }
  JNIEnv* jni = env.get();
  jclass mgr_cls = jni->GetObjectClass(manager);
  jmethodID cancel_m =
      mgr_cls ? jni->GetMethodID(mgr_cls, "cancel", "(Ljava/lang/String;I)V") : nullptr;
  jstring j_tag = android::ToJavaString(jni, tag);
  bool ok = false;
  if (!android::ClearException(jni) && cancel_m && j_tag) {
    jni->CallVoidMethod(manager, cancel_m, j_tag, kNotificationId);
    ok = !android::ClearException(jni);
  }
  if (j_tag)
    jni->DeleteLocalRef(j_tag);
  if (mgr_cls)
    jni->DeleteLocalRef(mgr_cls);
  jni->DeleteLocalRef(manager);

  if (!ok) {
    SetError("Failed to cancel Android notification");
    return false;
  }
  ClearError();
  if (was_active)
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}

bool NotificationManager::RemoveAll() {
  if (!android::IsInitialized() || !android::ApplicationContext()) {
    SetError("Android runtime is not initialized");
    return false;
  }
  std::unordered_set<std::string> closed_tags;
  std::unordered_set<std::string> alarms_to_cancel;
  {
    auto& hub = Hub();
    std::lock_guard<std::mutex> lock(hub.mutex);
    for (auto& entry : hub.fallback_timers) {
      if (entry.second.cancelled)
        entry.second.cancelled->store(true, std::memory_order_release);
    }
    hub.fallback_timers.clear();
    closed_tags.swap(hub.active_tags);
    alarms_to_cancel.swap(hub.alarm_tags);
  }
  android::Environment env;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    SetError("JNI environment unavailable");
    return false;
  }
  for (const auto& tag : alarms_to_cancel) {
    CancelAlarmForTag(env.get(), context, tag);
  }

  jobject manager = GetSystemService(env.get(), context, "notification");
  if (!manager) {
    SetError("Android NotificationManager service is unavailable");
    return false;
  }
  JNIEnv* jni = env.get();
  jclass mgr_cls = jni->GetObjectClass(manager);
  jmethodID cancel_all = mgr_cls ? jni->GetMethodID(mgr_cls, "cancelAll", "()V") : nullptr;
  bool ok = false;
  if (!android::ClearException(jni) && cancel_all) {
    jni->CallVoidMethod(manager, cancel_all);
    ok = !android::ClearException(jni);
  }
  if (mgr_cls)
    jni->DeleteLocalRef(mgr_cls);
  jni->DeleteLocalRef(manager);

  if (!ok) {
    SetError("Failed to cancel all Android notifications");
    return false;
  }
  ClearError();
  for (const auto& tag : closed_tags)
    EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}

std::string NotificationManager::GetLastError() const {
  auto& hub = Hub();
  std::lock_guard<std::mutex> lock(hub.mutex);
  return hub.error;
}

}  // namespace nativeapi
