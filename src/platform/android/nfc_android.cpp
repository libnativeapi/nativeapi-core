#include "../../nfc_impl.h"

#include <jni.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr jint kReaderFlags = 0x01 | 0x02 | 0x04 | 0x08;  // NFC_A | NFC_B | NFC_F | NFC_V

std::mutex g_nfc_mutex;
jclass g_helper_class = nullptr;
std::atomic<uint64_t> g_next_session_token{1};

struct AndroidNfcSession {
  uint64_t token = 0;
  std::atomic<bool> active{false};
  std::atomic<bool> stop_emitted{false};
  std::atomic<int> writes_in_flight{0};
  bool invalidate_after_first_read = true;
  bool reader_mode_enabled = false;
  std::string alert_message;
  uint64_t lifecycle_token = 0;
  NfcManager* manager = nullptr;
};

std::shared_ptr<AndroidNfcSession> g_active_session;

struct AndroidTagRef {
  jobject global_tag = nullptr;

  explicit AndroidTagRef(JNIEnv* env, jobject local_tag) {
    if (env && local_tag) {
      global_tag = env->NewGlobalRef(local_tag);
      android::ClearException(env);
    }
  }

  ~AndroidTagRef() {
    if (!global_tag)
      return;
    android::Environment env;
    if (env) {
      env.get()->DeleteGlobalRef(global_tag);
      android::ClearException(env.get());
    }
    global_tag = nullptr;
  }

  AndroidTagRef(const AndroidTagRef&) = delete;
  AndroidTagRef& operator=(const AndroidTagRef&) = delete;
};

jclass AcquireHelperClass(JNIEnv* env) {
  if (!env)
    return nullptr;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    if (g_helper_class) {
      jclass local = static_cast<jclass>(env->NewLocalRef(g_helper_class));
      if (!android::ClearException(env) && local) {
        return local;
      }
    }
  }

  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx)
    return nullptr;

  jclass ctx_cls = env->GetObjectClass(app_ctx);
  if (android::ClearException(env) || !ctx_cls)
    return nullptr;
  jmethodID get_cl = env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_cl)
    return nullptr;

  jobject class_loader = env->CallObjectMethod(app_ctx, get_cl);
  if (android::ClearException(env) || !class_loader)
    return nullptr;

  jclass cl_cls = env->GetObjectClass(class_loader);
  if (android::ClearException(env) || !cl_cls) {
    env->DeleteLocalRef(class_loader);
    return nullptr;
  }
  jmethodID load_class =
      env->GetMethodID(cl_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
  env->DeleteLocalRef(cl_cls);
  if (android::ClearException(env) || !load_class) {
    env->DeleteLocalRef(class_loader);
    return nullptr;
  }

  jstring name = android::ToJavaString(env, "dev.nativeapi.NativeApiNfcHelper");
  if (!name) {
    env->DeleteLocalRef(class_loader);
    return nullptr;
  }

  jobject loaded = env->CallObjectMethod(class_loader, load_class, name);
  env->DeleteLocalRef(name);
  env->DeleteLocalRef(class_loader);
  if (android::ClearException(env) || !loaded)
    return nullptr;

  jclass loaded_cls = static_cast<jclass>(loaded);
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    if (!g_helper_class) {
      jclass global = static_cast<jclass>(env->NewGlobalRef(loaded_cls));
      if (!android::ClearException(env) && global) {
        g_helper_class = global;
      }
    }
  }
  return loaded_cls;
}

jobject GetDefaultNfcAdapter(JNIEnv* env) {
  if (!env)
    return nullptr;
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx)
    return nullptr;

  jclass adapter_cls = env->FindClass("android/nfc/NfcAdapter");
  if (android::ClearException(env) || !adapter_cls)
    return nullptr;

  jmethodID get_default = env->GetStaticMethodID(
      adapter_cls, "getDefaultAdapter",
      "(Landroid/content/Context;)Landroid/nfc/NfcAdapter;");
  if (android::ClearException(env) || !get_default) {
    env->DeleteLocalRef(adapter_cls);
    return nullptr;
  }

  jobject adapter = env->CallStaticObjectMethod(adapter_cls, get_default, app_ctx);
  env->DeleteLocalRef(adapter_cls);
  if (android::ClearException(env))
    return nullptr;
  return adapter;
}

bool EnableReaderModeForActivity(JNIEnv* env, jobject activity, uint64_t session_token) {
  if (!env || !activity)
    return false;
  jobject adapter = GetDefaultNfcAdapter(env);
  if (!adapter)
    return false;

  jclass helper_cls = AcquireHelperClass(env);
  if (!helper_cls) {
    env->DeleteLocalRef(adapter);
    NATIVEAPI_LOG_ERROR("NFC",
                        "dev.nativeapi.NativeApiNfcHelper not found via ApplicationContext "
                        "ClassLoader");
    return false;
  }

  jmethodID enable_mid = env->GetStaticMethodID(
      helper_cls, "enableReaderMode",
      "(Landroid/app/Activity;Landroid/nfc/NfcAdapter;JI)Z");
  bool ok = false;
  if (!android::ClearException(env) && enable_mid) {
    ok = env->CallStaticBooleanMethod(helper_cls, enable_mid, activity, adapter,
                                      static_cast<jlong>(session_token), kReaderFlags) ==
         JNI_TRUE;
    if (android::ClearException(env))
      ok = false;
  }
  env->DeleteLocalRef(helper_cls);
  env->DeleteLocalRef(adapter);
  return ok;
}

void DisableReaderModeForActivity(JNIEnv* env, jobject activity) {
  if (!env || !activity)
    return;
  jobject adapter = GetDefaultNfcAdapter(env);
  if (!adapter)
    return;

  jclass helper_cls = AcquireHelperClass(env);
  if (helper_cls) {
    jmethodID disable_mid = env->GetStaticMethodID(
        helper_cls, "disableReaderMode",
        "(Landroid/app/Activity;Landroid/nfc/NfcAdapter;)Z");
    if (!android::ClearException(env) && disable_mid) {
      env->CallStaticBooleanMethod(helper_cls, disable_mid, activity, adapter);
      android::ClearException(env);
    }
    env->DeleteLocalRef(helper_cls);
  } else {
    jclass adapter_cls = env->GetObjectClass(adapter);
    if (!android::ClearException(env) && adapter_cls) {
      jmethodID disable_mid =
          env->GetMethodID(adapter_cls, "disableReaderMode", "(Landroid/app/Activity;)V");
      if (!android::ClearException(env) && disable_mid) {
        env->CallVoidMethod(adapter, disable_mid, activity);
        android::ClearException(env);
      }
      env->DeleteLocalRef(adapter_cls);
    }
  }
  env->DeleteLocalRef(adapter);
}

std::vector<uint8_t> ReadByteArray(JNIEnv* env, jbyteArray array) {
  if (!env || !array)
    return {};
  auto bytes = android::FromJavaBytes(env, array);
  return std::vector<uint8_t>(bytes.begin(), bytes.end());
}

jbyteArray MakeJavaByteArray(JNIEnv* env, const std::vector<uint8_t>& bytes) {
  std::vector<unsigned char> copy(bytes.begin(), bytes.end());
  return android::ToJavaBytes(env, copy);
}

struct ScopedLocalFrame {
  JNIEnv* env = nullptr;
  bool pushed = false;

  ScopedLocalFrame(JNIEnv* e, jint capacity) : env(e) {
    if (env && env->PushLocalFrame(capacity) == JNI_OK) {
      pushed = true;
    } else if (env) {
      android::ClearException(env);
    }
  }

  ~ScopedLocalFrame() {
    if (env && pushed) {
      env->PopLocalFrame(nullptr);
    }
  }

  ScopedLocalFrame(const ScopedLocalFrame&) = delete;
  ScopedLocalFrame& operator=(const ScopedLocalFrame&) = delete;
};

jclass SafeFindClass(JNIEnv* env, const char* name) {
  if (!env || !name)
    return nullptr;
  jclass cls = env->FindClass(name);
  if (android::ClearException(env))
    return nullptr;
  return cls;
}

jmethodID SafeGetMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig)
    return nullptr;
  jmethodID mid = env->GetMethodID(cls, name, sig);
  if (android::ClearException(env))
    return nullptr;
  return mid;
}

jmethodID SafeGetStaticMethodID(JNIEnv* env, jclass cls, const char* name, const char* sig) {
  if (!env || !cls || !name || !sig)
    return nullptr;
  jmethodID mid = env->GetStaticMethodID(cls, name, sig);
  if (android::ClearException(env))
    return nullptr;
  return mid;
}

std::vector<NfcNdefRecord> ParseAndroidNdefMessage(JNIEnv* env, jobject ndef_message) {
  std::vector<NfcNdefRecord> records;
  if (!env || !ndef_message)
    return records;

  ScopedLocalFrame frame(env, 32);
  jclass msg_cls = env->GetObjectClass(ndef_message);
  if (android::ClearException(env) || !msg_cls)
    return records;
  jmethodID get_records =
      SafeGetMethodID(env, msg_cls, "getRecords", "()[Landroid/nfc/NdefRecord;");
  env->DeleteLocalRef(msg_cls);
  if (!get_records)
    return records;

  auto* rec_array = static_cast<jobjectArray>(env->CallObjectMethod(ndef_message, get_records));
  if (android::ClearException(env) || !rec_array)
    return records;

  jclass rec_cls = SafeFindClass(env, "android/nfc/NdefRecord");
  if (!rec_cls) {
    env->DeleteLocalRef(rec_array);
    return records;
  }

  jmethodID get_tnf = SafeGetMethodID(env, rec_cls, "getTnf", "()S");
  jmethodID get_type = get_tnf ? SafeGetMethodID(env, rec_cls, "getType", "()[B") : nullptr;
  jmethodID get_id = get_type ? SafeGetMethodID(env, rec_cls, "getId", "()[B") : nullptr;
  jmethodID get_payload = get_id ? SafeGetMethodID(env, rec_cls, "getPayload", "()[B") : nullptr;
  env->DeleteLocalRef(rec_cls);

  if (get_tnf && get_type && get_id && get_payload) {
    const jsize count = env->GetArrayLength(rec_array);
    for (jsize i = 0; i < count; ++i) {
      jobject rec_obj = env->GetObjectArrayElement(rec_array, i);
      if (android::ClearException(env) || !rec_obj)
        continue;

      const jshort tnf = env->CallShortMethod(rec_obj, get_tnf);
      bool ok = !android::ClearException(env);

      jbyteArray type_arr = nullptr;
      jbyteArray id_arr = nullptr;
      jbyteArray payload_arr = nullptr;
      if (ok) {
        type_arr = static_cast<jbyteArray>(env->CallObjectMethod(rec_obj, get_type));
        ok = !android::ClearException(env);
      }
      if (ok) {
        id_arr = static_cast<jbyteArray>(env->CallObjectMethod(rec_obj, get_id));
        ok = !android::ClearException(env);
      }
      if (ok) {
        payload_arr = static_cast<jbyteArray>(env->CallObjectMethod(rec_obj, get_payload));
        ok = !android::ClearException(env);
      }

      if (ok) {
        records.push_back(nfc_internal::MakeNdefRecord(
            nfc_internal::TnfFromByte(static_cast<uint8_t>(tnf)),
            ReadByteArray(env, type_arr), ReadByteArray(env, id_arr),
            ReadByteArray(env, payload_arr)));
      }

      if (type_arr)
        env->DeleteLocalRef(type_arr);
      if (id_arr)
        env->DeleteLocalRef(id_arr);
      if (payload_arr)
        env->DeleteLocalRef(payload_arr);
      env->DeleteLocalRef(rec_obj);
    }
  }

  env->DeleteLocalRef(rec_array);
  return records;
}

bool WriteNdefToAndroidTag(jobject global_tag,
                           const std::vector<nfc_internal::RawNdefRecord>& raw_records) {
  android::Environment env_guard;
  JNIEnv* env = env_guard.get();
  if (!env || !global_tag || raw_records.empty())
    return false;

  jclass rec_cls = SafeFindClass(env, "android/nfc/NdefRecord");
  if (!rec_cls)
    return false;
  jclass msg_cls = SafeFindClass(env, "android/nfc/NdefMessage");
  if (!msg_cls)
    return false;

  jmethodID rec_ctor = SafeGetMethodID(env, rec_cls, "<init>", "(S[B[B[B)V");
  if (!rec_ctor)
    return false;
  jmethodID msg_ctor =
      SafeGetMethodID(env, msg_cls, "<init>", "([Landroid/nfc/NdefRecord;)V");
  if (!msg_ctor)
    return false;

  jobjectArray rec_array =
      env->NewObjectArray(static_cast<jsize>(raw_records.size()), rec_cls, nullptr);
  if (android::ClearException(env) || !rec_array)
    return false;

  for (size_t i = 0; i < raw_records.size(); ++i) {
    const auto& raw = raw_records[i];
    jbyteArray type_arr = MakeJavaByteArray(env, raw.type);
    jbyteArray id_arr = type_arr ? MakeJavaByteArray(env, raw.id) : nullptr;
    jbyteArray payload_arr = id_arr ? MakeJavaByteArray(env, raw.payload) : nullptr;
    if (!type_arr || !id_arr || !payload_arr) {
      if (type_arr)
        env->DeleteLocalRef(type_arr);
      if (id_arr)
        env->DeleteLocalRef(id_arr);
      if (payload_arr)
        env->DeleteLocalRef(payload_arr);
      return false;
    }

    jobject rec_obj = env->NewObject(
        rec_cls, rec_ctor, static_cast<jshort>(nfc_internal::TnfToByte(raw.tnf)),
        type_arr, id_arr, payload_arr);
    env->DeleteLocalRef(type_arr);
    env->DeleteLocalRef(id_arr);
    env->DeleteLocalRef(payload_arr);
    if (android::ClearException(env) || !rec_obj)
      return false;

    env->SetObjectArrayElement(rec_array, static_cast<jsize>(i), rec_obj);
    env->DeleteLocalRef(rec_obj);
    if (android::ClearException(env))
      return false;
  }

  jobject ndef_msg = env->NewObject(msg_cls, msg_ctor, rec_array);
  env->DeleteLocalRef(rec_array);
  if (android::ClearException(env) || !ndef_msg)
    return false;

  // Try standard Ndef technology first.
  jclass ndef_cls = SafeFindClass(env, "android/nfc/tech/Ndef");
  if (ndef_cls) {
    jmethodID get_mid = SafeGetStaticMethodID(
        env, ndef_cls, "get", "(Landroid/nfc/Tag;)Landroid/nfc/tech/Ndef;");
    jobject ndef = get_mid ? env->CallStaticObjectMethod(ndef_cls, get_mid, global_tag) : nullptr;
    if (!android::ClearException(env) && ndef) {
      jmethodID connect_mid = SafeGetMethodID(env, ndef_cls, "connect", "()V");
      jmethodID write_mid =
          connect_mid ? SafeGetMethodID(env, ndef_cls, "writeNdefMessage",
                                        "(Landroid/nfc/NdefMessage;)V")
                      : nullptr;
      jmethodID close_mid =
          write_mid ? SafeGetMethodID(env, ndef_cls, "close", "()V") : nullptr;
      bool ok = false;
      if (connect_mid && write_mid && close_mid) {
        env->CallVoidMethod(ndef, connect_mid);
        if (!android::ClearException(env)) {
          env->CallVoidMethod(ndef, write_mid, ndef_msg);
          ok = !android::ClearException(env);
        }
        env->CallVoidMethod(ndef, close_mid);
        android::ClearException(env);
      }
      env->DeleteLocalRef(ndef);
      env->DeleteLocalRef(ndef_cls);
      env->DeleteLocalRef(ndef_msg);
      return ok;
    }
    env->DeleteLocalRef(ndef_cls);
  }

  // Fallback for blank tags that require NdefFormatable.format().
  jclass fmt_cls = SafeFindClass(env, "android/nfc/tech/NdefFormatable");
  if (fmt_cls) {
    jmethodID get_mid = SafeGetStaticMethodID(
        env, fmt_cls, "get", "(Landroid/nfc/Tag;)Landroid/nfc/tech/NdefFormatable;");
    jobject fmt = get_mid ? env->CallStaticObjectMethod(fmt_cls, get_mid, global_tag) : nullptr;
    if (!android::ClearException(env) && fmt) {
      jmethodID connect_mid = SafeGetMethodID(env, fmt_cls, "connect", "()V");
      jmethodID format_mid =
          connect_mid
              ? SafeGetMethodID(env, fmt_cls, "format", "(Landroid/nfc/NdefMessage;)V")
              : nullptr;
      jmethodID close_mid =
          format_mid ? SafeGetMethodID(env, fmt_cls, "close", "()V") : nullptr;
      bool ok = false;
      if (connect_mid && format_mid && close_mid) {
        env->CallVoidMethod(fmt, connect_mid);
        if (!android::ClearException(env)) {
          env->CallVoidMethod(fmt, format_mid, ndef_msg);
          ok = !android::ClearException(env);
        }
        env->CallVoidMethod(fmt, close_mid);
        android::ClearException(env);
      }
      env->DeleteLocalRef(fmt);
      env->DeleteLocalRef(fmt_cls);
      env->DeleteLocalRef(ndef_msg);
      return ok;
    }
    env->DeleteLocalRef(fmt_cls);
  }

  env->DeleteLocalRef(ndef_msg);
  return false;
}

void StopSessionLockedAndEmit(const std::shared_ptr<AndroidNfcSession>& session,
                              NfcSessionStopReason reason,
                              std::string message) {
  if (!session)
    return;
  session->active.store(false, std::memory_order_release);

  uint64_t lifecycle_token = 0;
  NfcManager* mgr = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    lifecycle_token = session->lifecycle_token;
    session->lifecycle_token = 0;
    session->reader_mode_enabled = false;
    mgr = session->manager;
    if (g_active_session == session) {
      g_active_session.reset();
    }
  }

  if (lifecycle_token != 0) {
    android::RemoveActivityLifecycleHandler(lifecycle_token);
  }

  android::Environment env_guard;
  if (env_guard) {
    jobject activity = android::AcquireCurrentActivity(env_guard.get());
    if (activity) {
      DisableReaderModeForActivity(env_guard.get(), activity);
      env_guard.get()->DeleteLocalRef(activity);
    }
  }

  if (!session->stop_emitted.exchange(true, std::memory_order_acq_rel) && mgr) {
    nfc_internal::Access::EmitSessionStoppedAsync(mgr, reason, std::move(message));
  }
}

}  // namespace

struct NfcManager::Impl::Platform {};

bool NfcManager::IsSupported() {
  if (!android::IsInitialized())
    return false;
  android::Environment env_guard;
  if (!env_guard)
    return false;
  jobject adapter = GetDefaultNfcAdapter(env_guard.get());
  if (!adapter)
    return false;
  env_guard.get()->DeleteLocalRef(adapter);
  return true;
}

bool NfcManager::IsNdefWriteSupported() {
  return IsSupported();
}

NfcManager::Impl::Impl(NfcManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

NfcManager::Impl::~Impl() {
  StopTagSession();
}

bool NfcManager::Impl::IsEnabled() const {
  if (!android::IsInitialized())
    return false;
  android::Environment env_guard;
  JNIEnv* env = env_guard.get();
  if (!env)
    return false;
  jobject adapter = GetDefaultNfcAdapter(env);
  if (!adapter)
    return false;
  jclass cls = env->GetObjectClass(adapter);
  bool enabled = false;
  if (!android::ClearException(env) && cls) {
    jmethodID is_enabled = env->GetMethodID(cls, "isEnabled", "()Z");
    if (!android::ClearException(env) && is_enabled) {
      enabled = env->CallBooleanMethod(adapter, is_enabled) == JNI_TRUE;
      if (android::ClearException(env))
        enabled = false;
    }
    env->DeleteLocalRef(cls);
  }
  env->DeleteLocalRef(adapter);
  return enabled;
}

bool NfcManager::Impl::StartTagSession(const std::string& alert_message,
                                       bool invalidate_after_first_read) {
  if (!IsEnabled())
    return false;

  android::Environment env_guard;
  JNIEnv* env = env_guard.get();
  if (!env)
    return false;

  jobject activity = android::AcquireCurrentActivity(env);
  if (!activity)
    return false;

  std::shared_ptr<AndroidNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    if (g_active_session && g_active_session->active.load(std::memory_order_acquire)) {
      env->DeleteLocalRef(activity);
      return false;
    }
    session = std::make_shared<AndroidNfcSession>();
    session->token = g_next_session_token.fetch_add(1, std::memory_order_relaxed);
    session->active.store(true, std::memory_order_release);
    session->invalidate_after_first_read = invalidate_after_first_read;
    session->alert_message = alert_message;
    session->manager = owner;
    g_active_session = session;
  }

  const bool enabled = EnableReaderModeForActivity(env, activity, session->token);
  env->DeleteLocalRef(activity);
  if (!enabled) {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    session->active.store(false, std::memory_order_release);
    if (g_active_session == session) {
      g_active_session.reset();
    }
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    session->reader_mode_enabled = true;
  }

  const uint64_t lifecycle_token = android::AddActivityLifecycleHandler(
      [session](JNIEnv* cb_env, jobject cb_activity, android::ActivityLifecycle event) {
        if (!session->active.load(std::memory_order_acquire) || !cb_env || !cb_activity)
          return;
        if (event == android::ActivityLifecycle::Paused) {
          bool should_disable = false;
          {
            std::lock_guard<std::mutex> lock(g_nfc_mutex);
            if (session->reader_mode_enabled) {
              session->reader_mode_enabled = false;
              should_disable = true;
            }
          }
          if (should_disable) {
            DisableReaderModeForActivity(cb_env, cb_activity);
          }
        } else if (event == android::ActivityLifecycle::Resumed) {
          bool should_enable = false;
          {
            std::lock_guard<std::mutex> lock(g_nfc_mutex);
            if (session->active.load(std::memory_order_acquire) &&
                !session->reader_mode_enabled) {
              should_enable = true;
            }
          }
          if (should_enable && EnableReaderModeForActivity(cb_env, cb_activity, session->token)) {
            std::lock_guard<std::mutex> lock(g_nfc_mutex);
            session->reader_mode_enabled = true;
          }
        } else if (event == android::ActivityLifecycle::Destroyed) {
          std::lock_guard<std::mutex> lock(g_nfc_mutex);
          session->reader_mode_enabled = false;
        }
      });

  bool remove_lifecycle_immediately = false;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    if (session->active.load(std::memory_order_acquire)) {
      session->lifecycle_token = lifecycle_token;
    } else if (lifecycle_token != 0) {
      remove_lifecycle_immediately = true;
    }
  }
  if (remove_lifecycle_immediately) {
    android::RemoveActivityLifecycleHandler(lifecycle_token);
  }
  return true;
}

void NfcManager::Impl::SetSessionAlertMessage(const std::string& alert_message) {
  std::lock_guard<std::mutex> lock(g_nfc_mutex);
  if (g_active_session) {
    g_active_session->alert_message = alert_message;
  }
}

void NfcManager::Impl::StopTagSession() {
  std::shared_ptr<AndroidNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    session = g_active_session;
  }
  if (!session || !session->active.load(std::memory_order_acquire))
    return;
  StopSessionLockedAndEmit(session, NfcSessionStopReason::Completed, "");
}

bool NfcManager::Impl::IsSessionActive() const {
  std::lock_guard<std::mutex> lock(g_nfc_mutex);
  return g_active_session && g_active_session->active.load(std::memory_order_acquire);
}

}  // namespace nativeapi

extern "C" __attribute__((visibility("default"))) JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiNfcHelper_nativeOnTagDiscovered(JNIEnv* env,
                                                            jclass,
                                                            jlong session_token,
                                                            jobject tag_obj) {
  using namespace nativeapi;
  if (!env || !tag_obj)
    return;

  std::shared_ptr<AndroidNfcSession> session;
  {
    std::lock_guard<std::mutex> lock(g_nfc_mutex);
    if (g_active_session &&
        g_active_session->active.load(std::memory_order_acquire) &&
        g_active_session->token == static_cast<uint64_t>(session_token)) {
      session = g_active_session;
    }
  }
  if (!session)
    return;

  ScopedLocalFrame frame(env, 64);

  // Read tag UID.
  std::string uid_hex;
  jclass tag_cls = env->GetObjectClass(tag_obj);
  if (!android::ClearException(env) && tag_cls) {
    jmethodID get_id = SafeGetMethodID(env, tag_cls, "getId", "()[B");
    if (get_id) {
      auto* uid_arr = static_cast<jbyteArray>(env->CallObjectMethod(tag_obj, get_id));
      if (!android::ClearException(env) && uid_arr) {
        uid_hex = nfc_internal::BytesToUpperHex(ReadByteArray(env, uid_arr));
        env->DeleteLocalRef(uid_arr);
      }
    }
    env->DeleteLocalRef(tag_cls);
  }

  bool writable = false;
  int max_capacity = 0;
  std::vector<NfcNdefRecord> records;

  // Inspect Ndef technology.
  jclass ndef_cls = SafeFindClass(env, "android/nfc/tech/Ndef");
  bool found_ndef = false;
  if (ndef_cls) {
    jmethodID get_mid = SafeGetStaticMethodID(
        env, ndef_cls, "get", "(Landroid/nfc/Tag;)Landroid/nfc/tech/Ndef;");
    jobject ndef = get_mid ? env->CallStaticObjectMethod(ndef_cls, get_mid, tag_obj) : nullptr;
    if (!android::ClearException(env) && ndef) {
      found_ndef = true;
      jmethodID is_writable = SafeGetMethodID(env, ndef_cls, "isWritable", "()Z");
      jmethodID get_max_size = SafeGetMethodID(env, ndef_cls, "getMaxSize", "()I");
      jmethodID get_cached = SafeGetMethodID(
          env, ndef_cls, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;");
      jmethodID connect_mid = SafeGetMethodID(env, ndef_cls, "connect", "()V");
      jmethodID get_msg =
          SafeGetMethodID(env, ndef_cls, "getNdefMessage", "()Landroid/nfc/NdefMessage;");
      jmethodID close_mid = SafeGetMethodID(env, ndef_cls, "close", "()V");

      if (is_writable) {
        writable = env->CallBooleanMethod(ndef, is_writable) == JNI_TRUE;
        if (android::ClearException(env))
          writable = false;
      }
      if (get_max_size) {
        max_capacity = static_cast<int>(env->CallIntMethod(ndef, get_max_size));
        if (android::ClearException(env) || max_capacity < 0)
          max_capacity = 0;
      }

      jobject message = get_cached ? env->CallObjectMethod(ndef, get_cached) : nullptr;
      if (android::ClearException(env))
        message = nullptr;

      if (!message && connect_mid && get_msg && close_mid) {
        env->CallVoidMethod(ndef, connect_mid);
        if (!android::ClearException(env)) {
          message = env->CallObjectMethod(ndef, get_msg);
          if (android::ClearException(env))
            message = nullptr;
        }
        env->CallVoidMethod(ndef, close_mid);
        android::ClearException(env);
      }

      if (message) {
        records = ParseAndroidNdefMessage(env, message);
        env->DeleteLocalRef(message);
      }
      env->DeleteLocalRef(ndef);
    }
    env->DeleteLocalRef(ndef_cls);
  }

  // Fallback check for blank NdefFormatable tags.
  if (!found_ndef) {
    jclass fmt_cls = SafeFindClass(env, "android/nfc/tech/NdefFormatable");
    if (fmt_cls) {
      jmethodID get_mid = SafeGetStaticMethodID(
          env, fmt_cls, "get", "(Landroid/nfc/Tag;)Landroid/nfc/tech/NdefFormatable;");
      jobject fmt = get_mid ? env->CallStaticObjectMethod(fmt_cls, get_mid, tag_obj) : nullptr;
      if (!android::ClearException(env) && fmt) {
        writable = true;
        env->DeleteLocalRef(fmt);
      }
      env->DeleteLocalRef(fmt_cls);
    }
  }

  auto tag_ref = std::make_shared<AndroidTagRef>(env, tag_obj);
  auto writer = [session, tag_ref](const std::vector<NfcNdefRecord>& to_write,
                                   std::function<void(bool)> callback) {
    std::vector<nfc_internal::RawNdefRecord> raw_records;
    if (!tag_ref || !tag_ref->global_tag ||
        !nfc_internal::ResolveRecordsBytes(to_write, raw_records)) {
      nfc_internal::DeliverWriteCallback(std::move(callback), false);
      return;
    }

    session->writes_in_flight.fetch_add(1, std::memory_order_acq_rel);
    auto shared_cb = std::make_shared<std::function<void(bool)>>(std::move(callback));

    try {
      std::thread([session, tag_ref, raw_records = std::move(raw_records), shared_cb]() {
        const bool ok = WriteNdefToAndroidTag(tag_ref->global_tag, raw_records);
        const int remaining =
            session->writes_in_flight.fetch_sub(1, std::memory_order_acq_rel) - 1;
        nfc_internal::DeliverWriteCallback(
            [shared_cb](bool result) {
              if (shared_cb && *shared_cb) {
                (*shared_cb)(result);
              }
            },
            ok);
        if (session->invalidate_after_first_read && remaining <= 0 &&
            session->active.load(std::memory_order_acquire)) {
          RunOnMainThread([session]() {
            if (session->active.load(std::memory_order_acquire)) {
              StopSessionLockedAndEmit(session, NfcSessionStopReason::Completed, "");
            }
          });
        }
      }).detach();
    } catch (...) {
      session->writes_in_flight.fetch_sub(1, std::memory_order_acq_rel);
      nfc_internal::DeliverWriteCallback(
          [shared_cb](bool result) {
            if (shared_cb && *shared_cb) {
              (*shared_cb)(result);
            }
          },
          false);
    }
  };

  auto tag = nfc_internal::Access::CreateTag(uid_hex, writable, max_capacity,
                                             std::move(records), std::move(writer));

  RunOnMainThread([session, tag = std::move(tag)]() mutable {
    if (!session->active.load(std::memory_order_acquire))
      return;
    if (session->manager) {
      nfc_internal::Access::EmitTagDiscoveredSync(session->manager, std::move(tag));
    }
    if (session->invalidate_after_first_read &&
        session->writes_in_flight.load(std::memory_order_acquire) == 0 &&
        session->active.load(std::memory_order_acquire)) {
      StopSessionLockedAndEmit(session, NfcSessionStopReason::Completed, "");
    }
  });
}
