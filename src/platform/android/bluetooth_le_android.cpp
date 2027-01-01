#include <jni.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../bluetooth_le.h"
#include "../../bluetooth_le_helpers.h"
#include "../../foundation/log.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

using ble_detail::Base64Decode;
using ble_detail::Base64Encode;
using ble_detail::BleGattOperationQueue;
using ble_detail::DeliverOnMainThread;
using ble_detail::kDefaultBleMtu;
using ble_detail::kDefaultGattOpTimeout;
using ble_detail::kPreferredBleMtu;
using ble_detail::NormalizeBleUuid;
using ble_detail::NormalizeBleUuidList;
using ble_detail::OnceCallback;

constexpr int kAndroidBluetoothStateOff = 10;
constexpr int kAndroidBluetoothStateTurningOn = 11;
constexpr int kAndroidBluetoothStateOn = 12;
constexpr int kAndroidBluetoothStateTurningOff = 13;

constexpr int kAndroidProfileConnecting = 1;
constexpr int kAndroidProfileConnected = 2;
constexpr int kAndroidProfileDisconnecting = 3;

constexpr int kAndroidGattSuccess = 0;
constexpr int kAndroidTransportLe = 2;
constexpr int kAndroidPackagePermissionGranted = 0;

class ScopedLocalFrame {
 public:
  explicit ScopedLocalFrame(JNIEnv* env, jint capacity = 32) : env_(env) {
    if (env_ && env_->PushLocalFrame(capacity) == JNI_OK) {
      pushed_ = true;
    } else if (env_) {
      android::ClearException(env_);
    }
  }
  ~ScopedLocalFrame() {
    if (pushed_ && env_) {
      env_->PopLocalFrame(nullptr);
    }
  }
  ScopedLocalFrame(const ScopedLocalFrame&) = delete;
  ScopedLocalFrame& operator=(const ScopedLocalFrame&) = delete;
  explicit operator bool() const { return pushed_; }

 private:
  JNIEnv* env_ = nullptr;
  bool pushed_ = false;
};

std::string UppercaseAddress(std::string addr) {
  for (char& c : addr) {
    if (c >= 'a' && c <= 'f') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return addr;
}

std::string CharacteristicMatchKey(const std::string& service_uuid,
                                   const std::string& char_uuid) {
  return service_uuid + "|" + char_uuid;
}

int GetAndroidSdkInt(JNIEnv* env) {
  static std::atomic<int> cached{0};
  int sdk = cached.load(std::memory_order_acquire);
  if (sdk > 0) {
    return sdk;
  }
  jclass version_cls = env->FindClass("android/os/Build$VERSION");
  if (!version_cls || android::ClearException(env)) {
    return 0;
  }
  jfieldID sdk_field = env->GetStaticFieldID(version_cls, "SDK_INT", "I");
  if (sdk_field && !android::ClearException(env)) {
    sdk = env->GetStaticIntField(version_cls, sdk_field);
    if (!android::ClearException(env) && sdk > 0) {
      cached.store(sdk, std::memory_order_release);
    }
  }
  env->DeleteLocalRef(version_cls);
  return sdk;
}

bool HasAndroidPermission(JNIEnv* env, jobject app_context, const char* permission) {
  if (!env || !app_context || !permission) {
    return false;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool granted = false;
  jclass ctx_cls = env->GetObjectClass(app_context);
  if (ctx_cls && !android::ClearException(env)) {
    jmethodID check_self =
        env->GetMethodID(ctx_cls, "checkSelfPermission", "(Ljava/lang/String;)I");
    if (check_self && !android::ClearException(env)) {
      jstring jperm = android::ToJavaString(env, permission);
      if (jperm) {
        const jint res = env->CallIntMethod(app_context, check_self, jperm);
        if (!android::ClearException(env)) {
          granted = (res == kAndroidPackagePermissionGranted);
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return granted;
}

bool HasScanPermission(JNIEnv* env, jobject app_context) {
  const int sdk = GetAndroidSdkInt(env);
  if (sdk >= 31) {
    return HasAndroidPermission(env, app_context, "android.permission.BLUETOOTH_SCAN");
  }
  if (sdk >= 23) {
    return HasAndroidPermission(env, app_context, "android.permission.ACCESS_FINE_LOCATION");
  }
  return true;
}

bool HasConnectPermission(JNIEnv* env, jobject app_context) {
  const int sdk = GetAndroidSdkInt(env);
  if (sdk >= 31) {
    return HasAndroidPermission(env, app_context, "android.permission.BLUETOOTH_CONNECT");
  }
  return true;
}

bool HasBleHardwareFeature(JNIEnv* env, jobject app_context) {
  if (!env || !app_context) {
    return false;
  }
  if (env->PushLocalFrame(16) != JNI_OK) {
    android::ClearException(env);
    return false;
  }
  bool supported = false;
  jclass ctx_cls = env->GetObjectClass(app_context);
  jmethodID get_pm =
      ctx_cls ? env->GetMethodID(ctx_cls, "getPackageManager", "()Landroid/content/pm/PackageManager;")
              : nullptr;
  jobject pm = (get_pm && !android::ClearException(env))
                   ? env->CallObjectMethod(app_context, get_pm)
                   : nullptr;
  if (pm && !android::ClearException(env)) {
    jclass pm_cls = env->GetObjectClass(pm);
    jmethodID has_feature =
        pm_cls ? env->GetMethodID(pm_cls, "hasSystemFeature", "(Ljava/lang/String;)Z") : nullptr;
    if (has_feature && !android::ClearException(env)) {
      jstring feat = android::ToJavaString(env, "android.hardware.bluetooth_le");
      if (feat) {
        supported = env->CallBooleanMethod(pm, has_feature, feat) == JNI_TRUE;
        if (android::ClearException(env)) {
          supported = false;
        }
      }
    }
  }
  env->PopLocalFrame(nullptr);
  return supported;
}

jobject AcquireBluetoothAdapter(JNIEnv* env, jobject app_context) {
  if (!env || !app_context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(app_context);
  if (!ctx_cls || android::ClearException(env)) {
    return nullptr;
  }
  jmethodID get_svc =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (!get_svc || android::ClearException(env)) {
    return nullptr;
  }
  jstring svc_name = android::ToJavaString(env, "bluetooth");
  jobject bt_mgr = svc_name ? env->CallObjectMethod(app_context, get_svc, svc_name) : nullptr;
  if (svc_name) {
    env->DeleteLocalRef(svc_name);
  }
  if (!bt_mgr || android::ClearException(env)) {
    if (bt_mgr) env->DeleteLocalRef(bt_mgr);
    return nullptr;
  }
  jclass mgr_cls = env->GetObjectClass(bt_mgr);
  jmethodID get_adapter =
      mgr_cls ? env->GetMethodID(mgr_cls, "getAdapter", "()Landroid/bluetooth/BluetoothAdapter;")
              : nullptr;
  jobject adapter = (get_adapter && !android::ClearException(env))
                        ? env->CallObjectMethod(bt_mgr, get_adapter)
                        : nullptr;
  if (mgr_cls) env->DeleteLocalRef(mgr_cls);
  env->DeleteLocalRef(bt_mgr);
  if (android::ClearException(env)) {
    if (adapter) env->DeleteLocalRef(adapter);
    return nullptr;
  }
  return adapter;
}

BleAdapterState MapAndroidAdapterState(int android_state) {
  switch (android_state) {
    case kAndroidBluetoothStateOn:
      return BleAdapterState::PoweredOn;
    case kAndroidBluetoothStateOff:
      return BleAdapterState::PoweredOff;
    case kAndroidBluetoothStateTurningOn:
    case kAndroidBluetoothStateTurningOff:
    default:
      return BleAdapterState::Unknown;
  }
}

std::vector<std::string> ReadJavaStringArray(JNIEnv* env, jobjectArray array) {
  std::vector<std::string> out;
  if (!env || !array) {
    return out;
  }
  const jsize len = env->GetArrayLength(array);
  if (android::ClearException(env) || len <= 0) {
    return out;
  }
  out.reserve(static_cast<size_t>(len));
  for (jsize i = 0; i < len; ++i) {
    if (env->PushLocalFrame(8) != JNI_OK) {
      android::ClearException(env);
      break;
    }
    auto elem = static_cast<jstring>(env->GetObjectArrayElement(array, i));
    if (elem && !android::ClearException(env)) {
      std::string str = android::FromJavaString(env, elem);
      if (!str.empty()) {
        out.push_back(std::move(str));
      }
    }
    env->PopLocalFrame(nullptr);
  }
  return out;
}

struct AndroidPeripheralState;
struct AndroidCentralState;

std::mutex g_token_mutex;
uint64_t g_next_token = 1;
std::unordered_map<uint64_t, std::weak_ptr<AndroidPeripheralState>> g_peripheral_tokens;

std::mutex g_central_mutex;
std::weak_ptr<AndroidCentralState> g_central_weak;

std::mutex g_helper_mutex;
jclass g_helper_class = nullptr;
bool g_helper_natives_registered = false;

void JNICALL NativeOnAdapterStateChanged(JNIEnv* env, jclass, jint android_state);
void JNICALL NativeOnScanResult(JNIEnv* env,
                                jclass,
                                jstring jaddress,
                                jstring jname,
                                jint rssi,
                                jobjectArray juuids);
void JNICALL NativeOnScanFailed(JNIEnv* env, jclass, jint error_code);
void JNICALL NativeOnConnectionStateChange(JNIEnv* env,
                                           jclass,
                                           jlong native_token,
                                           jint status,
                                           jint new_state);
void JNICALL NativeOnMtuChanged(JNIEnv* env, jclass, jlong native_token, jint mtu, jint status);
void JNICALL NativeOnServicesDiscovered(JNIEnv* env,
                                        jclass,
                                        jlong native_token,
                                        jint status,
                                        jobjectArray juuids);
void JNICALL NativeOnCharacteristicRead(JNIEnv* env,
                                        jclass,
                                        jlong native_token,
                                        jstring jsvc,
                                        jstring jch,
                                        jbyteArray jval,
                                        jint status);
void JNICALL NativeOnCharacteristicWrite(JNIEnv* env,
                                         jclass,
                                         jlong native_token,
                                         jstring jsvc,
                                         jstring jch,
                                         jint status);
void JNICALL NativeOnDescriptorWrite(JNIEnv* env,
                                     jclass,
                                     jlong native_token,
                                     jstring jsvc,
                                     jstring jch,
                                     jstring jdesc,
                                     jint status);
void JNICALL NativeOnCharacteristicChanged(JNIEnv* env,
                                           jclass,
                                           jlong native_token,
                                           jstring jsvc,
                                           jstring jch,
                                           jbyteArray jval);

jclass LoadBleHelperClass(JNIEnv* env) {
  std::lock_guard<std::mutex> lock(g_helper_mutex);
  if (g_helper_class && g_helper_natives_registered) {
    return g_helper_class;
  }
  if (!env) {
    return nullptr;
  }
  jobject app_ctx = android::ApplicationContext();
  if (!app_ctx) {
    return nullptr;
  }
  if (env->PushLocalFrame(32) != JNI_OK) {
    android::ClearException(env);
    return nullptr;
  }

  jclass local_cls = nullptr;
  jclass ctx_cls = env->GetObjectClass(app_ctx);
  jmethodID get_cl =
      ctx_cls ? env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
  jobject cl = (get_cl && !android::ClearException(env))
                   ? env->CallObjectMethod(app_ctx, get_cl)
                   : nullptr;
  if (cl && !android::ClearException(env)) {
    jclass cl_cls = env->GetObjectClass(cl);
    jmethodID load_cls =
        cl_cls ? env->GetMethodID(cl_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
               : nullptr;
    if (load_cls && !android::ClearException(env)) {
      jstring cls_name = android::ToJavaString(env, "dev.nativeapi.NativeApiBleHelper");
      if (cls_name) {
        local_cls = static_cast<jclass>(env->CallObjectMethod(cl, load_cls, cls_name));
        if (android::ClearException(env)) {
          local_cls = nullptr;
        }
      }
    }
  }
  if (!local_cls) {
    local_cls = env->FindClass("dev/nativeapi/NativeApiBleHelper");
    if (android::ClearException(env)) {
      local_cls = nullptr;
    }
  }
  if (!local_cls) {
    env->PopLocalFrame(nullptr);
    NATIVEAPI_LOG_ERROR("BleCentralManager",
                        "Failed to load dev.nativeapi.NativeApiBleHelper via ApplicationContext ClassLoader");
    return nullptr;
  }

  if (!g_helper_class) {
    g_helper_class = static_cast<jclass>(env->NewGlobalRef(local_cls));
  }
  if (g_helper_class && !g_helper_natives_registered) {
    static const JNINativeMethod kMethods[] = {
        {"nativeOnAdapterStateChanged", "(I)V", reinterpret_cast<void*>(NativeOnAdapterStateChanged)},
        {"nativeOnScanResult", "(Ljava/lang/String;Ljava/lang/String;I[Ljava/lang/String;)V",
         reinterpret_cast<void*>(NativeOnScanResult)},
        {"nativeOnScanFailed", "(I)V", reinterpret_cast<void*>(NativeOnScanFailed)},
        {"nativeOnConnectionStateChange", "(JII)V",
         reinterpret_cast<void*>(NativeOnConnectionStateChange)},
        {"nativeOnMtuChanged", "(JII)V", reinterpret_cast<void*>(NativeOnMtuChanged)},
        {"nativeOnServicesDiscovered", "(JI[Ljava/lang/String;)V",
         reinterpret_cast<void*>(NativeOnServicesDiscovered)},
        {"nativeOnCharacteristicRead", "(JLjava/lang/String;Ljava/lang/String;[BI)V",
         reinterpret_cast<void*>(NativeOnCharacteristicRead)},
        {"nativeOnCharacteristicWrite", "(JLjava/lang/String;Ljava/lang/String;I)V",
         reinterpret_cast<void*>(NativeOnCharacteristicWrite)},
        {"nativeOnDescriptorWrite", "(JLjava/lang/String;Ljava/lang/String;Ljava/lang/String;I)V",
         reinterpret_cast<void*>(NativeOnDescriptorWrite)},
        {"nativeOnCharacteristicChanged", "(JLjava/lang/String;Ljava/lang/String;[B)V",
         reinterpret_cast<void*>(NativeOnCharacteristicChanged)},
    };
    const jint rc = env->RegisterNatives(
        g_helper_class, kMethods, static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0])));
    if (rc == JNI_OK && !android::ClearException(env)) {
      g_helper_natives_registered = true;
    } else {
      android::ClearException(env);
      NATIVEAPI_LOG_ERROR("BleCentralManager",
                          "RegisterNatives failed for dev.nativeapi.NativeApiBleHelper");
    }
  }
  env->PopLocalFrame(nullptr);
  return g_helper_natives_registered ? g_helper_class : nullptr;
}

uint64_t RegisterPeripheralToken(const std::shared_ptr<AndroidPeripheralState>& state) {
  std::lock_guard<std::mutex> lock(g_token_mutex);
  const uint64_t token = g_next_token++;
  g_peripheral_tokens[token] = state;
  return token;
}

void UnregisterPeripheralToken(uint64_t token) {
  if (token == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_token_mutex);
  g_peripheral_tokens.erase(token);
}

std::shared_ptr<AndroidPeripheralState> LookupPeripheralByToken(uint64_t token) {
  std::lock_guard<std::mutex> lock(g_token_mutex);
  auto it = g_peripheral_tokens.find(token);
  if (it == g_peripheral_tokens.end()) {
    return nullptr;
  }
  return it->second.lock();
}

struct AndroidPeripheralState : public std::enable_shared_from_this<AndroidPeripheralState> {
  mutable std::mutex mutex;
  std::weak_ptr<BlePeripheral> weak_owner;
  uint64_t token = 0;

  std::string identifier;  // Uppercase Bluetooth MAC address
  std::string name;
  int rssi = 0;
  BleConnectionState connection_state = BleConnectionState::Disconnected;
  int mtu = kDefaultBleMtu;

  jobject gatt_global = nullptr;  // GlobalRef<BluetoothGatt>
  std::shared_ptr<BleGattOperationQueue> gatt_queue = BleGattOperationQueue::Create(true);

  std::vector<OnceCallback<bool>> pending_connect_callbacks;

  // Active callbacks for the single in-flight serialized GATT operation.
  OnceCallback<bool, const std::vector<std::string>&> active_services_cb{nullptr};
  OnceCallback<bool, const std::string&> active_read_cb{nullptr};
  OnceCallback<bool> active_write_cb{nullptr};
  OnceCallback<bool> active_notify_cb{nullptr};

  ~AndroidPeripheralState() {
    UnregisterPeripheralToken(token);
    CloseGattAndRelease();
  }

  void CloseGattAndRelease() {
    jobject gatt_to_close = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      gatt_to_close = gatt_global;
      gatt_global = nullptr;
    }
    if (!gatt_to_close) {
      return;
    }
    android::Environment env;
    if (env) {
      ScopedLocalFrame frame(env.get(), 16);
      if (frame) {
        jclass gatt_cls = env.get()->GetObjectClass(gatt_to_close);
        if (gatt_cls && !android::ClearException(env.get())) {
          jmethodID disconnect_id = env.get()->GetMethodID(gatt_cls, "disconnect", "()V");
          if (disconnect_id && !android::ClearException(env.get())) {
            env.get()->CallVoidMethod(gatt_to_close, disconnect_id);
            android::ClearException(env.get());
          }
          jmethodID close_id = env.get()->GetMethodID(gatt_cls, "close", "()V");
          if (close_id && !android::ClearException(env.get())) {
            env.get()->CallVoidMethod(gatt_to_close, close_id);
            android::ClearException(env.get());
          }
        }
      }
      env.get()->DeleteGlobalRef(gatt_to_close);
    }
  }

  void EmitConnectionStateAsync(BleConnectionState new_state) {
    std::weak_ptr<AndroidPeripheralState> weak_self = shared_from_this();
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (connection_state == new_state) {
        return;
      }
      connection_state = new_state;
      if (new_state == BleConnectionState::Disconnected) {
        mtu = kDefaultBleMtu;
      }
    }
    DeliverOnMainThread([weak_self, new_state]() {
      auto self = weak_self.lock();
      if (!self) return;
      std::shared_ptr<BlePeripheral> target;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        target = self->weak_owner.lock();
      }
      if (target) {
        target->Emit(BleConnectionStateChangedEvent(new_state));
      }
    });
  }

  void EmitCharacteristicChangedAsync(std::string service_uuid,
                                      std::string char_uuid,
                                      std::string value_base64) {
    std::weak_ptr<AndroidPeripheralState> weak_self = shared_from_this();
    DeliverOnMainThread([weak_self, service_uuid = std::move(service_uuid),
                         char_uuid = std::move(char_uuid),
                         value_base64 = std::move(value_base64)]() {
      auto self = weak_self.lock();
      if (!self) return;
      std::shared_ptr<BlePeripheral> target;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        target = self->weak_owner.lock();
      }
      if (target) {
        target->Emit(BleCharacteristicChangedEvent(service_uuid, char_uuid, value_base64));
      }
    });
  }

  void ResolveConnectCallbacks(bool ok) {
    std::vector<OnceCallback<bool>> cbs;
    {
      std::lock_guard<std::mutex> lock(mutex);
      cbs.swap(pending_connect_callbacks);
    }
    for (auto& cb : cbs) {
      cb.InvokeOnMainThread(ok);
    }
  }

  void EnqueueAutoMtuNegotiation() {
    auto self = shared_from_this();
    BleGattOperationQueue::Operation op;
    op.tag = "mtu";
    op.timeout = std::chrono::milliseconds(5000);
    op.start = [self](uint64_t) -> bool {
      android::Environment env;
      if (!env) {
        return false;
      }
      ScopedLocalFrame frame(env.get(), 16);
      if (!frame) {
        return false;
      }
      jobject gatt_local = nullptr;
      {
        std::lock_guard<std::mutex> lock(self->mutex);
        if (self->connection_state != BleConnectionState::Connected || !self->gatt_global) {
          return false;
        }
        gatt_local = env.get()->NewLocalRef(self->gatt_global);
      }
      if (!gatt_local) {
        return false;
      }
      bool ok = false;
      jclass gatt_cls = env.get()->GetObjectClass(gatt_local);
      jmethodID req_mtu =
          gatt_cls ? env.get()->GetMethodID(gatt_cls, "requestMtu", "(I)Z") : nullptr;
      if (req_mtu && !android::ClearException(env.get())) {
        ok = env.get()->CallBooleanMethod(gatt_local, req_mtu, static_cast<jint>(kPreferredBleMtu)) ==
             JNI_TRUE;
        if (android::ClearException(env.get())) {
          ok = false;
        }
      }
      return ok;
    };
    op.fail = []() {
      // MTU negotiation failure is non-fatal; default MTU 23 remains in effect.
    };
    gatt_queue->Enqueue(std::move(op));
  }
};

struct AndroidCentralState : public std::enable_shared_from_this<AndroidCentralState> {
  mutable std::mutex mutex;
  BleCentralManager* owner = nullptr;
  bool is_scanning = false;
  bool receiver_registered = false;
  jobject scan_callback_global = nullptr;
  std::unordered_map<std::string, std::shared_ptr<BlePeripheral>> peripherals;

  ~AndroidCentralState() {
    StopScanInternal();
    UnregisterReceiverInternal();
  }

  void UnregisterReceiverInternal() {
    bool should_unregister = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      should_unregister = receiver_registered;
      receiver_registered = false;
    }
    if (!should_unregister) {
      return;
    }
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx) {
      return;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return;
    }
    jclass helper_cls = LoadBleHelperClass(env.get());
    if (!helper_cls) {
      return;
    }
    jmethodID unreg = env.get()->GetStaticMethodID(
        helper_cls, "unregisterAdapterStateReceiver", "(Landroid/content/Context;)V");
    if (unreg && !android::ClearException(env.get())) {
      env.get()->CallStaticVoidMethod(helper_cls, unreg, app_ctx);
      android::ClearException(env.get());
    }
  }

  void StopScanInternal() {
    jobject cb_to_stop = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      is_scanning = false;
      cb_to_stop = scan_callback_global;
      scan_callback_global = nullptr;
    }
    if (!cb_to_stop) {
      return;
    }
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (env && app_ctx) {
      ScopedLocalFrame frame(env.get(), 16);
      if (frame) {
        jobject adapter = AcquireBluetoothAdapter(env.get(), app_ctx);
        if (adapter) {
          jclass adapter_cls = env.get()->GetObjectClass(adapter);
          jmethodID get_scanner =
              adapter_cls
                  ? env.get()->GetMethodID(adapter_cls, "getBluetoothLeScanner",
                                           "()Landroid/bluetooth/le/BluetoothLeScanner;")
                  : nullptr;
          jobject scanner = (get_scanner && !android::ClearException(env.get()))
                                ? env.get()->CallObjectMethod(adapter, get_scanner)
                                : nullptr;
          if (scanner && !android::ClearException(env.get())) {
            jclass scanner_cls = env.get()->GetObjectClass(scanner);
            jmethodID stop_scan =
                scanner_cls
                    ? env.get()->GetMethodID(scanner_cls, "stopScan",
                                             "(Landroid/bluetooth/le/ScanCallback;)V")
                    : nullptr;
            if (stop_scan && !android::ClearException(env.get())) {
              env.get()->CallVoidMethod(scanner, stop_scan, cb_to_stop);
              android::ClearException(env.get());
            }
          }
        }
      }
      env.get()->DeleteGlobalRef(cb_to_stop);
    }
  }

  std::shared_ptr<BlePeripheral> FindOrCreatePeripheral(const std::string& raw_address,
                                                        const std::string& name,
                                                        int rssi);
  void NotifyAdapterStateAsync(BleAdapterState state);
  void NotifyPeripheralDiscoveredAsync(std::shared_ptr<BlePeripheral> peripheral,
                                       int rssi,
                                       std::vector<std::string> service_uuids);
};

}  // namespace

class BlePeripheral::Impl {
 public:
  explicit Impl(std::shared_ptr<AndroidPeripheralState> state) : state_(std::move(state)) {}
  std::shared_ptr<AndroidPeripheralState> state() const { return state_; }

 private:
  std::shared_ptr<AndroidPeripheralState> state_;
};

namespace detail {
struct BlePeripheralAccess {
  static std::shared_ptr<BlePeripheral> Make(std::shared_ptr<AndroidPeripheralState> pstate) {
    auto impl = std::make_unique<BlePeripheral::Impl>(pstate);
    auto wrapped = std::shared_ptr<BlePeripheral>(new BlePeripheral(std::move(impl)));
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      pstate->weak_owner = wrapped;
    }
    return wrapped;
  }

  static std::shared_ptr<AndroidPeripheralState> StateOf(const BlePeripheral& peripheral) {
    return peripheral.pimpl_ ? peripheral.pimpl_->state() : nullptr;
  }
};
}  // namespace detail

class BleCentralManager::Impl {
 public:
  Impl() : state_(std::make_shared<AndroidCentralState>()) {}
  std::shared_ptr<AndroidCentralState> state() const { return state_; }

 private:
  std::shared_ptr<AndroidCentralState> state_;
};

namespace {

std::shared_ptr<BlePeripheral> AndroidCentralState::FindOrCreatePeripheral(
    const std::string& raw_address,
    const std::string& name,
    int rssi) {
  const std::string addr = UppercaseAddress(ble_detail::TrimAscii(raw_address));
  if (addr.empty()) {
    return nullptr;
  }
  std::shared_ptr<BlePeripheral> result;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto it = peripherals.find(addr);
    if (it != peripherals.end()) {
      result = it->second;
    } else {
      auto pstate = std::make_shared<AndroidPeripheralState>();
      pstate->identifier = addr;
      pstate->name = name;
      pstate->rssi = rssi;
      pstate->token = RegisterPeripheralToken(pstate);
      result = detail::BlePeripheralAccess::Make(pstate);
      peripherals[addr] = result;
      return result;
    }
  }
  if (result) {
    auto pstate = detail::BlePeripheralAccess::StateOf(*result);
    if (pstate) {
      std::lock_guard<std::mutex> plock(pstate->mutex);
      if (!name.empty()) {
        pstate->name = name;
      }
      if (rssi != 0) {
        pstate->rssi = rssi;
      }
    }
  }
  return result;
}

void AndroidCentralState::NotifyAdapterStateAsync(BleAdapterState new_state) {
  std::weak_ptr<AndroidCentralState> weak_self = shared_from_this();
  DeliverOnMainThread([weak_self, new_state]() {
    auto self = weak_self.lock();
    if (!self) return;
    BleCentralManager* target = nullptr;
    {
      std::lock_guard<std::mutex> lock(self->mutex);
      target = self->owner;
    }
    if (target) {
      target->Emit(BleStateChangedEvent(new_state));
    }
  });
}

void AndroidCentralState::NotifyPeripheralDiscoveredAsync(
    std::shared_ptr<BlePeripheral> peripheral,
    int rssi,
    std::vector<std::string> service_uuids) {
  std::weak_ptr<AndroidCentralState> weak_self = shared_from_this();
  DeliverOnMainThread([weak_self, peripheral = std::move(peripheral), rssi,
                       service_uuids = std::move(service_uuids)]() {
    auto self = weak_self.lock();
    if (!self) return;
    BleCentralManager* target = nullptr;
    {
      std::lock_guard<std::mutex> lock(self->mutex);
      target = self->owner;
    }
    if (target) {
      target->Emit(BlePeripheralDiscoveredEvent(peripheral, rssi, service_uuids));
    }
  });
}

// ---------------------------------------------------------------------------
// JNI callbacks invoked by dev.nativeapi.NativeApiBleHelper
// ---------------------------------------------------------------------------

void JNICALL NativeOnAdapterStateChanged(JNIEnv*, jclass, jint android_state) {
  std::shared_ptr<AndroidCentralState> central;
  {
    std::lock_guard<std::mutex> lock(g_central_mutex);
    central = g_central_weak.lock();
  }
  if (!central) return;
  const BleAdapterState mapped = MapAndroidAdapterState(android_state);
  if (mapped != BleAdapterState::PoweredOn) {
    central->StopScanInternal();
  }
  central->NotifyAdapterStateAsync(mapped);
}

void JNICALL NativeOnScanResult(JNIEnv* env,
                                jclass,
                                jstring jaddress,
                                jstring jname,
                                jint rssi,
                                jobjectArray juuids) {
  std::shared_ptr<AndroidCentralState> central;
  {
    std::lock_guard<std::mutex> lock(g_central_mutex);
    central = g_central_weak.lock();
  }
  if (!central || !env) return;

  const std::string address = android::FromJavaString(env, jaddress);
  const std::string name = android::FromJavaString(env, jname);
  std::vector<std::string> uuids = NormalizeBleUuidList(ReadJavaStringArray(env, juuids));
  auto peripheral = central->FindOrCreatePeripheral(address, name, static_cast<int>(rssi));
  if (peripheral) {
    central->NotifyPeripheralDiscoveredAsync(std::move(peripheral), static_cast<int>(rssi),
                                             std::move(uuids));
  }
}

void JNICALL NativeOnScanFailed(JNIEnv*, jclass, jint error_code) {
  NATIVEAPI_LOG_WARN("BleCentralManager", "Android BLE scan failed with errorCode=" << error_code);
  std::shared_ptr<AndroidCentralState> central;
  {
    std::lock_guard<std::mutex> lock(g_central_mutex);
    central = g_central_weak.lock();
  }
  if (central) {
    central->StopScanInternal();
  }
}

void JNICALL NativeOnConnectionStateChange(JNIEnv*,
                                           jclass,
                                           jlong native_token,
                                           jint status,
                                           jint new_state) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate) return;

  if (status == kAndroidGattSuccess && new_state == kAndroidProfileConnected) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Connected);
    pstate->ResolveConnectCallbacks(true);
    pstate->EnqueueAutoMtuNegotiation();
    return;
  }

  if (new_state == kAndroidProfileConnecting) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);
    return;
  }
  if (new_state == kAndroidProfileDisconnecting) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnecting);
    return;
  }

  // Disconnected or connection error: flush ALL queued GATT operations with failure.
  pstate->gatt_queue->FailAllAndReset();
  pstate->CloseGattAndRelease();
  pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
  pstate->ResolveConnectCallbacks(false);
}

void JNICALL NativeOnMtuChanged(JNIEnv*, jclass, jlong native_token, jint mtu, jint status) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate) return;
  if (status == kAndroidGattSuccess && mtu > 0) {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->mtu = static_cast<int>(mtu);
  }
  pstate->gatt_queue->CompleteCurrentMatching("mtu");
}

void JNICALL NativeOnServicesDiscovered(JNIEnv* env,
                                        jclass,
                                        jlong native_token,
                                        jint status,
                                        jobjectArray juuids) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate) return;
  const bool ok = (status == kAndroidGattSuccess);
  std::vector<std::string> uuids =
      ok ? NormalizeBleUuidList(ReadJavaStringArray(env, juuids)) : std::vector<std::string>{};

  pstate->gatt_queue->CompleteCurrentMatching(
      "discover_services", "",
      [pstate, ok, uuids = std::move(uuids)]() {
        OnceCallback<bool, const std::vector<std::string>&> cb{nullptr};
        {
          std::lock_guard<std::mutex> lock(pstate->mutex);
          cb = std::move(pstate->active_services_cb);
        }
        cb.InvokeOnMainThread(ok, uuids);
      });
}

void JNICALL NativeOnCharacteristicRead(JNIEnv* env,
                                        jclass,
                                        jlong native_token,
                                        jstring jsvc,
                                        jstring jch,
                                        jbyteArray jval,
                                        jint status) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate || !env) return;
  const std::string norm_svc = NormalizeBleUuid(android::FromJavaString(env, jsvc));
  const std::string norm_ch = NormalizeBleUuid(android::FromJavaString(env, jch));
  const bool ok = (status == kAndroidGattSuccess);
  std::string b64;
  if (ok && jval) {
    auto bytes = android::FromJavaBytes(env, jval);
    b64 = Base64Encode(bytes.data(), bytes.size());
  }

  pstate->gatt_queue->CompleteCurrentMatching(
      "read", CharacteristicMatchKey(norm_svc, norm_ch),
      [pstate, ok, b64 = std::move(b64)]() {
        OnceCallback<bool, const std::string&> cb{nullptr};
        {
          std::lock_guard<std::mutex> lock(pstate->mutex);
          cb = std::move(pstate->active_read_cb);
        }
        cb.InvokeOnMainThread(ok, ok ? b64 : std::string());
      });
}

void JNICALL NativeOnCharacteristicWrite(JNIEnv* env,
                                         jclass,
                                         jlong native_token,
                                         jstring jsvc,
                                         jstring jch,
                                         jint status) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate || !env) return;
  const std::string norm_svc = NormalizeBleUuid(android::FromJavaString(env, jsvc));
  const std::string norm_ch = NormalizeBleUuid(android::FromJavaString(env, jch));
  const bool ok = (status == kAndroidGattSuccess);

  pstate->gatt_queue->CompleteCurrentMatching(
      "write", CharacteristicMatchKey(norm_svc, norm_ch), [pstate, ok]() {
        OnceCallback<bool> cb{nullptr};
        {
          std::lock_guard<std::mutex> lock(pstate->mutex);
          cb = std::move(pstate->active_write_cb);
        }
        cb.InvokeOnMainThread(ok);
      });
}

void JNICALL NativeOnDescriptorWrite(JNIEnv* env,
                                     jclass,
                                     jlong native_token,
                                     jstring jsvc,
                                     jstring jch,
                                     jstring /*jdesc*/,
                                     jint status) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate || !env) return;
  const std::string norm_svc = NormalizeBleUuid(android::FromJavaString(env, jsvc));
  const std::string norm_ch = NormalizeBleUuid(android::FromJavaString(env, jch));
  const bool ok = (status == kAndroidGattSuccess);

  pstate->gatt_queue->CompleteCurrentMatching(
      "notify", CharacteristicMatchKey(norm_svc, norm_ch), [pstate, ok]() {
        OnceCallback<bool> cb{nullptr};
        {
          std::lock_guard<std::mutex> lock(pstate->mutex);
          cb = std::move(pstate->active_notify_cb);
        }
        cb.InvokeOnMainThread(ok);
      });
}

void JNICALL NativeOnCharacteristicChanged(JNIEnv* env,
                                           jclass,
                                           jlong native_token,
                                           jstring jsvc,
                                           jstring jch,
                                           jbyteArray jval) {
  auto pstate = LookupPeripheralByToken(static_cast<uint64_t>(native_token));
  if (!pstate || !env) return;
  const std::string norm_svc = NormalizeBleUuid(android::FromJavaString(env, jsvc));
  const std::string norm_ch = NormalizeBleUuid(android::FromJavaString(env, jch));
  std::string b64;
  if (jval) {
    auto bytes = android::FromJavaBytes(env, jval);
    b64 = Base64Encode(bytes.data(), bytes.size());
  }
  pstate->EmitCharacteristicChangedAsync(norm_svc, norm_ch, std::move(b64));
}

}  // namespace

// ---------------------------------------------------------------------------
// BlePeripheral
// ---------------------------------------------------------------------------

BlePeripheral::BlePeripheral(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

BlePeripheral::~BlePeripheral() {
  ShutdownEmitter();
  if (!pimpl_) {
    return;
  }
  auto pstate = pimpl_->state();
  if (!pstate) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    pstate->weak_owner.reset();
  }
  UnregisterPeripheralToken(pstate->token);
  pstate->gatt_queue->Shutdown();
  pstate->ResolveConnectCallbacks(false);
  pstate->CloseGattAndRelease();
}

std::string BlePeripheral::GetIdentifier() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->identifier;
}

std::string BlePeripheral::GetName() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->name;
}

int BlePeripheral::GetRssi() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->rssi;
}

BleConnectionState BlePeripheral::GetConnectionState() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->connection_state;
}

int BlePeripheral::GetMtu() const {
  auto pstate = pimpl_->state();
  std::lock_guard<std::mutex> lock(pstate->mutex);
  return pstate->mtu;
}

void BlePeripheral::Connect(std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  auto pstate = pimpl_->state();

  android::Environment env;
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx || !HasConnectPermission(env.get(), app_ctx)) {
    once.InvokeOnMainThread(false);
    return;
  }
  ScopedLocalFrame frame(env.get(), 32);
  if (!frame) {
    once.InvokeOnMainThread(false);
    return;
  }

  std::string address;
  uint64_t token = 0;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->connection_state == BleConnectionState::Connected) {
      once.InvokeOnMainThread(true);
      return;
    }
    pstate->pending_connect_callbacks.push_back(once);
    if (pstate->connection_state == BleConnectionState::Connecting && pstate->gatt_global) {
      return;
    }
    address = pstate->identifier;
    token = pstate->token;
  }

  jclass helper_cls = LoadBleHelperClass(env.get());
  jobject adapter = AcquireBluetoothAdapter(env.get(), app_ctx);
  if (!helper_cls || !adapter) {
    pstate->ResolveConnectCallbacks(false);
    return;
  }

  jclass adapter_cls = env.get()->GetObjectClass(adapter);
  jmethodID get_remote =
      adapter_cls ? env.get()->GetMethodID(adapter_cls, "getRemoteDevice",
                                           "(Ljava/lang/String;)Landroid/bluetooth/BluetoothDevice;")
                  : nullptr;
  jstring jaddr = android::ToJavaString(env.get(), address);
  jobject device = (get_remote && jaddr && !android::ClearException(env.get()))
                       ? env.get()->CallObjectMethod(adapter, get_remote, jaddr)
                       : nullptr;
  if (!device || android::ClearException(env.get())) {
    pstate->ResolveConnectCallbacks(false);
    return;
  }

  jmethodID create_cb = env.get()->GetStaticMethodID(
      helper_cls, "createGattCallback", "(J)Landroid/bluetooth/BluetoothGattCallback;");
  jobject gatt_cb = (create_cb && !android::ClearException(env.get()))
                        ? env.get()->CallStaticObjectMethod(helper_cls, create_cb,
                                                            static_cast<jlong>(token))
                        : nullptr;
  if (!gatt_cb || android::ClearException(env.get())) {
    pstate->ResolveConnectCallbacks(false);
    return;
  }

  jclass dev_cls = env.get()->GetObjectClass(device);
  jobject gatt = nullptr;
  if (GetAndroidSdkInt(env.get()) >= 23) {
    jmethodID connect_gatt = env.get()->GetMethodID(
        dev_cls, "connectGatt",
        "(Landroid/content/Context;ZLandroid/bluetooth/BluetoothGattCallback;I)"
        "Landroid/bluetooth/BluetoothGatt;");
    if (connect_gatt && !android::ClearException(env.get())) {
      gatt = env.get()->CallObjectMethod(device, connect_gatt, app_ctx, JNI_FALSE, gatt_cb,
                                         static_cast<jint>(kAndroidTransportLe));
    }
  } else {
    jmethodID connect_gatt = env.get()->GetMethodID(
        dev_cls, "connectGatt",
        "(Landroid/content/Context;ZLandroid/bluetooth/BluetoothGattCallback;)"
        "Landroid/bluetooth/BluetoothGatt;");
    if (connect_gatt && !android::ClearException(env.get())) {
      gatt = env.get()->CallObjectMethod(device, connect_gatt, app_ctx, JNI_FALSE, gatt_cb);
    }
  }

  if (!gatt || android::ClearException(env.get())) {
    pstate->ResolveConnectCallbacks(false);
    return;
  }

  jobject global_gatt = env.get()->NewGlobalRef(gatt);
  jobject old_gatt = nullptr;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    old_gatt = pstate->gatt_global;
    pstate->gatt_global = global_gatt;
  }
  if (old_gatt) {
    env.get()->DeleteGlobalRef(old_gatt);
  }
  pstate->EmitConnectionStateAsync(BleConnectionState::Connecting);
}

void BlePeripheral::Disconnect() {
  auto pstate = pimpl_->state();
  pstate->gatt_queue->FailAllAndReset();
  pstate->ResolveConnectCallbacks(false);

  android::Environment env;
  ScopedLocalFrame frame(env.get(), 16);
  jobject gatt_local = nullptr;
  {
    std::lock_guard<std::mutex> lock(pstate->mutex);
    if (pstate->gatt_global && env && frame) {
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
  }
  if (gatt_local && env) {
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnecting);
    jclass gatt_cls = env.get()->GetObjectClass(gatt_local);
    jmethodID disconnect_id =
        gatt_cls ? env.get()->GetMethodID(gatt_cls, "disconnect", "()V") : nullptr;
    if (disconnect_id && !android::ClearException(env.get())) {
      env.get()->CallVoidMethod(gatt_local, disconnect_id);
      android::ClearException(env.get());
    }
  } else {
    pstate->EmitConnectionStateAsync(BleConnectionState::Disconnected);
  }
}

void BlePeripheral::DiscoverServices(
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  auto pstate = pimpl_->state();

  BleGattOperationQueue::Operation op;
  op.tag = "discover_services";
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, once](uint64_t) -> bool {
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx || !HasConnectPermission(env.get(), app_ctx)) {
      return false;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return false;
    }
    jobject gatt_local = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->gatt_global) {
        return false;
      }
      pstate->active_services_cb = once;
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
    if (!gatt_local) {
      return false;
    }
    jclass gatt_cls = env.get()->GetObjectClass(gatt_local);
    jmethodID discover =
        gatt_cls ? env.get()->GetMethodID(gatt_cls, "discoverServices", "()Z") : nullptr;
    if (!discover || android::ClearException(env.get())) {
      return false;
    }
    const bool ok = env.get()->CallBooleanMethod(gatt_local, discover) == JNI_TRUE;
    return ok && !android::ClearException(env.get());
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::vector<std::string>{}); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::DiscoverCharacteristics(
    const std::string& service_uuid,
    std::function<void(bool, const std::vector<std::string>&)> callback) {
  OnceCallback<bool, const std::vector<std::string>&> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  if (norm_svc.empty()) {
    once.InvokeOnMainThread(false, std::vector<std::string>{});
    return;
  }

  auto pstate = pimpl_->state();
  BleGattOperationQueue::Operation op;
  op.tag = "discover_characteristics";
  op.match_key = norm_svc;
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, once](uint64_t op_id) -> bool {
    android::Environment env;
    if (!env) {
      return false;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return false;
    }
    jobject gatt_local = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->gatt_global) {
        return false;
      }
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
    jclass helper_cls = LoadBleHelperClass(env.get());
    if (!gatt_local || !helper_cls) {
      return false;
    }
    jmethodID get_chars = env.get()->GetStaticMethodID(
        helper_cls, "getServiceCharacteristicUuids",
        "(Landroid/bluetooth/BluetoothGatt;Ljava/lang/String;)[Ljava/lang/String;");
    if (!get_chars || android::ClearException(env.get())) {
      return false;
    }
    jstring jsvc = android::ToJavaString(env.get(), norm_svc);
    auto jarr = static_cast<jobjectArray>(
        env.get()->CallStaticObjectMethod(helper_cls, get_chars, gatt_local, jsvc));
    if (!jarr || android::ClearException(env.get())) {
      return false;
    }
    std::vector<std::string> uuids = NormalizeBleUuidList(ReadJavaStringArray(env.get(), jarr));
    pstate->gatt_queue->Complete(
        op_id, [once, uuids = std::move(uuids)]() { once.InvokeOnMainThread(true, uuids); });
    return true;
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::vector<std::string>{}); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::ReadCharacteristicBase64(
    const std::string& service_uuid,
    const std::string& characteristic_uuid,
    std::function<void(bool, const std::string&)> callback) {
  OnceCallback<bool, const std::string&> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  if (norm_svc.empty() || norm_ch.empty()) {
    once.InvokeOnMainThread(false, std::string());
    return;
  }

  auto pstate = pimpl_->state();
  BleGattOperationQueue::Operation op;
  op.tag = "read";
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, once](uint64_t) -> bool {
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx || !HasConnectPermission(env.get(), app_ctx)) {
      return false;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return false;
    }
    jobject gatt_local = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->gatt_global) {
        return false;
      }
      pstate->active_read_cb = once;
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
    jclass helper_cls = LoadBleHelperClass(env.get());
    if (!gatt_local || !helper_cls) {
      return false;
    }
    jmethodID read_fn = env.get()->GetStaticMethodID(
        helper_cls, "readCharacteristicCompat",
        "(Landroid/bluetooth/BluetoothGatt;Ljava/lang/String;Ljava/lang/String;)Z");
    if (!read_fn || android::ClearException(env.get())) {
      return false;
    }
    jstring jsvc = android::ToJavaString(env.get(), norm_svc);
    jstring jch = android::ToJavaString(env.get(), norm_ch);
    const bool ok =
        env.get()->CallStaticBooleanMethod(helper_cls, read_fn, gatt_local, jsvc, jch) == JNI_TRUE;
    return ok && !android::ClearException(env.get());
  };
  op.fail = [once]() { once.InvokeOnMainThread(false, std::string()); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::WriteCharacteristicBase64(const std::string& service_uuid,
                                              const std::string& characteristic_uuid,
                                              const std::string& value_base64,
                                              bool with_response,
                                              std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  std::vector<uint8_t> decoded;
  if (norm_svc.empty() || norm_ch.empty() || !Base64Decode(value_base64, decoded)) {
    once.InvokeOnMainThread(false);
    return;
  }

  auto pstate = pimpl_->state();
  BleGattOperationQueue::Operation op;
  op.tag = "write";
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, decoded = std::move(decoded), with_response,
              once](uint64_t) -> bool {
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx || !HasConnectPermission(env.get(), app_ctx)) {
      return false;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return false;
    }
    jobject gatt_local = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->gatt_global) {
        return false;
      }
      pstate->active_write_cb = once;
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
    jclass helper_cls = LoadBleHelperClass(env.get());
    if (!gatt_local || !helper_cls) {
      return false;
    }
    jmethodID write_fn = env.get()->GetStaticMethodID(
        helper_cls, "writeCharacteristicCompat",
        "(Landroid/bluetooth/BluetoothGatt;Ljava/lang/String;Ljava/lang/String;[BZ)Z");
    if (!write_fn || android::ClearException(env.get())) {
      return false;
    }
    jstring jsvc = android::ToJavaString(env.get(), norm_svc);
    jstring jch = android::ToJavaString(env.get(), norm_ch);
    std::vector<unsigned char> ubytes(decoded.begin(), decoded.end());
    jbyteArray jval = android::ToJavaBytes(env.get(), ubytes);
    const bool ok = env.get()->CallStaticBooleanMethod(
                        helper_cls, write_fn, gatt_local, jsvc, jch, jval,
                        with_response ? JNI_TRUE : JNI_FALSE) == JNI_TRUE;
    // Android triggers onCharacteristicWrite for both WRITE_TYPE_DEFAULT and WRITE_TYPE_NO_RESPONSE.
    return ok && !android::ClearException(env.get());
  };
  op.fail = [once]() { once.InvokeOnMainThread(false); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

void BlePeripheral::SetCharacteristicNotification(const std::string& service_uuid,
                                                  const std::string& characteristic_uuid,
                                                  bool enabled,
                                                  std::function<void(bool)> callback) {
  OnceCallback<bool> once(std::move(callback));
  const std::string norm_svc = NormalizeBleUuid(service_uuid);
  const std::string norm_ch = NormalizeBleUuid(characteristic_uuid);
  if (norm_svc.empty() || norm_ch.empty()) {
    once.InvokeOnMainThread(false);
    return;
  }

  auto pstate = pimpl_->state();
  BleGattOperationQueue::Operation op;
  op.tag = "notify";
  op.match_key = CharacteristicMatchKey(norm_svc, norm_ch);
  op.timeout = kDefaultGattOpTimeout;
  op.start = [pstate, norm_svc, norm_ch, enabled, once](uint64_t op_id) -> bool {
    android::Environment env;
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx || !HasConnectPermission(env.get(), app_ctx)) {
      return false;
    }
    ScopedLocalFrame frame(env.get(), 16);
    if (!frame) {
      return false;
    }
    jobject gatt_local = nullptr;
    {
      std::lock_guard<std::mutex> lock(pstate->mutex);
      if (pstate->connection_state != BleConnectionState::Connected || !pstate->gatt_global) {
        return false;
      }
      pstate->active_notify_cb = once;
      gatt_local = env.get()->NewLocalRef(pstate->gatt_global);
    }
    jclass helper_cls = LoadBleHelperClass(env.get());
    if (!gatt_local || !helper_cls) {
      return false;
    }
    jmethodID notify_fn = env.get()->GetStaticMethodID(
        helper_cls, "setCharacteristicNotificationCompat",
        "(Landroid/bluetooth/BluetoothGatt;Ljava/lang/String;Ljava/lang/String;Z)I");
    if (!notify_fn || android::ClearException(env.get())) {
      return false;
    }
    jstring jsvc = android::ToJavaString(env.get(), norm_svc);
    jstring jch = android::ToJavaString(env.get(), norm_ch);
    const jint result = env.get()->CallStaticIntMethod(
        helper_cls, notify_fn, gatt_local, jsvc, jch, enabled ? JNI_TRUE : JNI_FALSE);
    if (android::ClearException(env.get()) || result == 0) {
      return false;
    }
    if (result == 2) {
      // No CCCD descriptor exists; local notification flag succeeded immediately.
      pstate->gatt_queue->Complete(op_id, [once]() { once.InvokeOnMainThread(true); });
    }
    return true;
  };
  op.fail = [once]() { once.InvokeOnMainThread(false); };
  pstate->gatt_queue->Enqueue(std::move(op));
}

// ---------------------------------------------------------------------------
// BleCentralManager
// ---------------------------------------------------------------------------

BleCentralManager::BleCentralManager() : pimpl_(std::make_unique<Impl>()) {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state()->mutex);
    pimpl_->state()->owner = this;
  }
  {
    std::lock_guard<std::mutex> lock(g_central_mutex);
    g_central_weak = pimpl_->state();
  }
}

BleCentralManager::~BleCentralManager() {
  ShutdownEmitter();
  if (!pimpl_) {
    return;
  }
  auto state = pimpl_->state();
  if (state) {
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->owner = nullptr;
    }
    state->StopScanInternal();
    state->UnregisterReceiverInternal();
  }
}

BleCentralManager& BleCentralManager::GetInstance() {
  static BleCentralManager instance;
  return instance;
}

bool BleCentralManager::IsSupported() {
  android::Environment env;
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    return true;
  }
  return HasBleHardwareFeature(env.get(), app_ctx);
}

BleAdapterState BleCentralManager::GetState() const {
  android::Environment env;
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    return BleAdapterState::Unknown;
  }
  ScopedLocalFrame frame(env.get(), 16);
  if (!frame) {
    return BleAdapterState::Unknown;
  }
  if (!HasBleHardwareFeature(env.get(), app_ctx)) {
    return BleAdapterState::Unsupported;
  }
  if (!HasScanPermission(env.get(), app_ctx) && !HasConnectPermission(env.get(), app_ctx)) {
    return BleAdapterState::Unauthorized;
  }
  jobject adapter = AcquireBluetoothAdapter(env.get(), app_ctx);
  if (!adapter) {
    return BleAdapterState::Unsupported;
  }
  jclass adapter_cls = env.get()->GetObjectClass(adapter);
  jmethodID get_state =
      adapter_cls ? env.get()->GetMethodID(adapter_cls, "getState", "()I") : nullptr;
  if (!get_state || android::ClearException(env.get())) {
    return BleAdapterState::Unknown;
  }
  const jint st = env.get()->CallIntMethod(adapter, get_state);
  if (android::ClearException(env.get())) {
    return BleAdapterState::Unauthorized;
  }
  return MapAndroidAdapterState(static_cast<int>(st));
}

bool BleCentralManager::StartScan(const std::vector<std::string>& service_uuids) {
  android::Environment env;
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx || !HasBleHardwareFeature(env.get(), app_ctx) ||
      !HasScanPermission(env.get(), app_ctx)) {
    return false;
  }
  ScopedLocalFrame frame(env.get(), 48);
  if (!frame) {
    return false;
  }

  std::vector<std::string> normalized = NormalizeBleUuidList(service_uuids);
  if (!service_uuids.empty() && normalized.empty()) {
    return false;
  }

  jclass helper_cls = LoadBleHelperClass(env.get());
  jobject adapter = AcquireBluetoothAdapter(env.get(), app_ctx);
  if (!helper_cls || !adapter) {
    return false;
  }

  jclass adapter_cls = env.get()->GetObjectClass(adapter);
  jmethodID get_scanner =
      adapter_cls ? env.get()->GetMethodID(adapter_cls, "getBluetoothLeScanner",
                                           "()Landroid/bluetooth/le/BluetoothLeScanner;")
                  : nullptr;
  jobject scanner = (get_scanner && !android::ClearException(env.get()))
                        ? env.get()->CallObjectMethod(adapter, get_scanner)
                        : nullptr;
  if (!scanner || android::ClearException(env.get())) {
    return false;
  }

  // Stop any existing scan cleanly first.
  auto state = pimpl_->state();
  state->StopScanInternal();

  jmethodID create_cb = env.get()->GetStaticMethodID(
      helper_cls, "createScanCallback", "()Landroid/bluetooth/le/ScanCallback;");
  jobject scan_cb = (create_cb && !android::ClearException(env.get()))
                        ? env.get()->CallStaticObjectMethod(helper_cls, create_cb)
                        : nullptr;
  if (!scan_cb || android::ClearException(env.get())) {
    return false;
  }

  // Build List<ScanFilter>
  jclass list_cls = env.get()->FindClass("java/util/ArrayList");
  jmethodID list_ctor = list_cls ? env.get()->GetMethodID(list_cls, "<init>", "()V") : nullptr;
  jmethodID list_add =
      list_cls ? env.get()->GetMethodID(list_cls, "add", "(Ljava/lang/Object;)Z") : nullptr;
  jobject filter_list = (list_ctor && !android::ClearException(env.get()))
                            ? env.get()->NewObject(list_cls, list_ctor)
                            : nullptr;
  if (!filter_list || android::ClearException(env.get())) {
    return false;
  }

  if (!normalized.empty()) {
    jclass filter_builder_cls = env.get()->FindClass("android/bluetooth/le/ScanFilter$Builder");
    jmethodID fb_ctor =
        filter_builder_cls ? env.get()->GetMethodID(filter_builder_cls, "<init>", "()V") : nullptr;
    jmethodID fb_set_uuid =
        filter_builder_cls
            ? env.get()->GetMethodID(
                  filter_builder_cls, "setServiceUuid",
                  "(Landroid/os/ParcelUuid;)Landroid/bluetooth/le/ScanFilter$Builder;")
            : nullptr;
    jmethodID fb_build =
        filter_builder_cls
            ? env.get()->GetMethodID(filter_builder_cls, "build",
                                     "()Landroid/bluetooth/le/ScanFilter;")
            : nullptr;
    jclass parcel_uuid_cls = env.get()->FindClass("android/os/ParcelUuid");
    jmethodID pu_from_str =
        parcel_uuid_cls
            ? env.get()->GetStaticMethodID(parcel_uuid_cls, "fromString",
                                           "(Ljava/lang/String;)Landroid/os/ParcelUuid;")
            : nullptr;
    if (!fb_ctor || !fb_set_uuid || !fb_build || !pu_from_str ||
        android::ClearException(env.get())) {
      return false;
    }

    for (const auto& uuid_str : normalized) {
      if (env.get()->PushLocalFrame(16) != JNI_OK) {
        android::ClearException(env.get());
        return false;
      }
      jstring juuid = android::ToJavaString(env.get(), uuid_str);
      jobject pu =
          juuid ? env.get()->CallStaticObjectMethod(parcel_uuid_cls, pu_from_str, juuid) : nullptr;
      jobject builder =
          (pu && !android::ClearException(env.get()))
              ? env.get()->NewObject(filter_builder_cls, fb_ctor)
              : nullptr;
      if (builder && !android::ClearException(env.get())) {
        env.get()->CallObjectMethod(builder, fb_set_uuid, pu);
        if (!android::ClearException(env.get())) {
          jobject filter = env.get()->CallObjectMethod(builder, fb_build);
          if (filter && !android::ClearException(env.get())) {
            env.get()->CallBooleanMethod(filter_list, list_add, filter);
          }
        }
      }
      const bool had_exc = android::ClearException(env.get());
      env.get()->PopLocalFrame(nullptr);
      if (had_exc) {
        return false;
      }
    }
  }

  // Build ScanSettings (SCAN_MODE_LOW_LATENCY = 2).
  jclass settings_builder_cls = env.get()->FindClass("android/bluetooth/le/ScanSettings$Builder");
  jmethodID sb_ctor =
      settings_builder_cls ? env.get()->GetMethodID(settings_builder_cls, "<init>", "()V")
                           : nullptr;
  jmethodID sb_set_mode =
      settings_builder_cls
          ? env.get()->GetMethodID(settings_builder_cls, "setScanMode",
                                   "(I)Landroid/bluetooth/le/ScanSettings$Builder;")
          : nullptr;
  jmethodID sb_build =
      settings_builder_cls
          ? env.get()->GetMethodID(settings_builder_cls, "build",
                                   "()Landroid/bluetooth/le/ScanSettings;")
          : nullptr;
  jobject settings_builder = (sb_ctor && !android::ClearException(env.get()))
                                 ? env.get()->NewObject(settings_builder_cls, sb_ctor)
                                 : nullptr;
  if (!settings_builder || !sb_set_mode || !sb_build || android::ClearException(env.get())) {
    return false;
  }
  env.get()->CallObjectMethod(settings_builder, sb_set_mode, static_cast<jint>(2));
  if (android::ClearException(env.get())) {
    return false;
  }
  jobject settings = env.get()->CallObjectMethod(settings_builder, sb_build);
  if (!settings || android::ClearException(env.get())) {
    return false;
  }

  jclass scanner_cls = env.get()->GetObjectClass(scanner);
  jmethodID start_scan =
      scanner_cls
          ? env.get()->GetMethodID(
                scanner_cls, "startScan",
                "(Ljava/util/List;Landroid/bluetooth/le/ScanSettings;"
                "Landroid/bluetooth/le/ScanCallback;)V")
          : nullptr;
  if (!start_scan || android::ClearException(env.get())) {
    return false;
  }

  jobject global_cb = env.get()->NewGlobalRef(scan_cb);
  env.get()->CallVoidMethod(scanner, start_scan, filter_list, settings, global_cb);
  if (android::ClearException(env.get())) {
    env.get()->DeleteGlobalRef(global_cb);
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    state->scan_callback_global = global_cb;
    state->is_scanning = true;
  }
  return true;
}

void BleCentralManager::StopScan() {
  pimpl_->state()->StopScanInternal();
}

bool BleCentralManager::IsScanning() const {
  auto state = pimpl_->state();
  std::lock_guard<std::mutex> lock(state->mutex);
  return state->is_scanning;
}

std::shared_ptr<BlePeripheral> BleCentralManager::GetPeripheral(
    const std::string& identifier) const {
  const std::string addr = UppercaseAddress(ble_detail::TrimAscii(identifier));
  if (addr.empty()) {
    return nullptr;
  }
  auto state = pimpl_->state();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    auto it = state->peripherals.find(addr);
    if (it != state->peripherals.end()) {
      return it->second;
    }
  }

  uint64_t parsed = 0;
  if (!ble_detail::ParseBluetoothAddress(addr, parsed)) {
    return nullptr;
  }
  return state->FindOrCreatePeripheral(ble_detail::FormatBluetoothAddress(parsed), "", 0);
}

std::vector<std::shared_ptr<BlePeripheral>> BleCentralManager::GetConnectedPeripherals() const {
  auto state = pimpl_->state();
  std::vector<std::shared_ptr<BlePeripheral>> all;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    all.reserve(state->peripherals.size());
    for (const auto& entry : state->peripherals) {
      if (entry.second) {
        all.push_back(entry.second);
      }
    }
  }
  std::vector<std::shared_ptr<BlePeripheral>> connected;
  for (auto& peripheral : all) {
    if (peripheral->GetConnectionState() == BleConnectionState::Connected) {
      connected.push_back(std::move(peripheral));
    }
  }
  return connected;
}

void BleCentralManager::StartEventListening() {
  auto state = pimpl_->state();
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->receiver_registered) {
      return;
    }
  }
  android::Environment env;
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    return;
  }
  ScopedLocalFrame frame(env.get(), 16);
  if (!frame) {
    return;
  }
  jclass helper_cls = LoadBleHelperClass(env.get());
  if (!helper_cls) {
    return;
  }
  jmethodID reg = env.get()->GetStaticMethodID(
      helper_cls, "registerAdapterStateReceiver", "(Landroid/content/Context;)Z");
  if (reg && !android::ClearException(env.get())) {
    const bool ok = env.get()->CallStaticBooleanMethod(helper_cls, reg, app_ctx) == JNI_TRUE;
    if (ok && !android::ClearException(env.get())) {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->receiver_registered = true;
    }
  }
}

void BleCentralManager::StopEventListening() {
  pimpl_->state()->UnregisterReceiverInternal();
}

}  // namespace nativeapi
