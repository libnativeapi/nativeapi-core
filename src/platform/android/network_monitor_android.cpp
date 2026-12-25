#include "../../foundation/log.h"
#include "../../network_monitor_impl.h"
#include "android_runtime.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace nativeapi {
namespace {

constexpr jint kNetCapabilityNotMetered = 11;
constexpr jint kNetCapabilityInternet = 12;
constexpr jint kNetCapabilityValidated = 16;
constexpr jint kNetCapabilityCaptivePortal = 17;

constexpr jint kTransportCellular = 0;
constexpr jint kTransportWifi = 1;
constexpr jint kTransportBluetooth = 2;
constexpr jint kTransportEthernet = 3;
constexpr jint kTransportVpn = 4;

constexpr jint kRestrictBackgroundStatusEnabled = 3;
constexpr jint kPermissionGranted = 0;

struct AndroidSnapshot {
  NetworkState state;
  std::vector<NetworkTransport> transports;
};

struct ActiveAndroidObservation {
  std::atomic<bool> active{true};
  std::function<void(const NetworkState&)> notify;
};

struct AndroidMonitorRegistry {
  std::mutex mutex;
  std::shared_ptr<ActiveAndroidObservation> current;
};

AndroidMonitorRegistry& Registry() {
  static AndroidMonitorRegistry registry;
  return registry;
}

int QuerySdkInt(JNIEnv* env) {
  jclass cls = env->FindClass("android/os/Build$VERSION");
  if (android::ClearException(env) || !cls) {
    return 0;
  }
  jfieldID field = env->GetStaticFieldID(cls, "SDK_INT", "I");
  int level = (!android::ClearException(env) && field) ? env->GetStaticIntField(cls, field) : 0;
  android::ClearException(env);
  env->DeleteLocalRef(cls);
  return level;
}

jobject GetSystemService(JNIEnv* env, jobject context, const char* service_name) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  jmethodID get_svc =
      ctx_cls ? env->GetMethodID(ctx_cls, "getSystemService",
                                 "(Ljava/lang/String;)Ljava/lang/Object;")
              : nullptr;
  jstring name = (!android::ClearException(env) && get_svc)
                     ? env->NewStringUTF(service_name)
                     : nullptr;
  jobject service = name ? env->CallObjectMethod(context, get_svc, name) : nullptr;
  if (name) {
    env->DeleteLocalRef(name);
  }
  if (ctx_cls) {
    env->DeleteLocalRef(ctx_cls);
  }
  if (android::ClearException(env)) {
    return nullptr;
  }
  return service;
}

bool HasSelfPermission(JNIEnv* env, jobject context, const char* permission, int sdk_int) {
  if (!env || !context || !permission) {
    return false;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  const char* method_name =
      sdk_int >= 23 ? "checkSelfPermission" : "checkCallingOrSelfPermission";
  jmethodID check_method = env->GetMethodID(ctx_cls, method_name, "(Ljava/lang/String;)I");
  jstring perm_str =
      (!android::ClearException(env) && check_method) ? env->NewStringUTF(permission) : nullptr;
  jint granted = -1;
  if (perm_str) {
    granted = env->CallIntMethod(context, check_method, perm_str);
    env->DeleteLocalRef(perm_str);
  }
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env)) {
    return false;
  }
  return granted == kPermissionGranted;
}

// Privacy redline: NEVER request READ_PHONE_STATE. Only read TelephonyManager when
// the host process has ALREADY been granted READ_PHONE_STATE.
CellularGeneration QueryAndroidCellularGeneration(JNIEnv* env, jobject context, int sdk_int) {
  if (sdk_int < 24 || !HasSelfPermission(env, context, "android.permission.READ_PHONE_STATE", sdk_int)) {
    return CellularGeneration::Unknown;
  }
  jobject telephony = GetSystemService(env, context, "phone");
  if (!telephony) {
    return CellularGeneration::Unknown;
  }
  jclass tm_cls = env->GetObjectClass(telephony);
  jmethodID get_type = tm_cls ? env->GetMethodID(tm_cls, "getDataNetworkType", "()I") : nullptr;
  jint network_type = 0;
  if (!android::ClearException(env) && get_type) {
    network_type = env->CallIntMethod(telephony, get_type);
  }
  const bool failed = android::ClearException(env);
  if (tm_cls) {
    env->DeleteLocalRef(tm_cls);
  }
  env->DeleteLocalRef(telephony);
  if (failed) {
    return CellularGeneration::Unknown;
  }
  return network_monitor_internal::MapAndroidTelephonyNetworkType(static_cast<int>(network_type));
}

AndroidSnapshot QueryAndroidSnapshot(JNIEnv* env) {
  AndroidSnapshot snap;
  jobject context = android::ApplicationContext();
  if (!env || !context) {
    return snap;
  }

  const int sdk_int = QuerySdkInt(env);
  if (sdk_int < 23) {
    return snap;
  }

  jobject cm = GetSystemService(env, context, "connectivity");
  if (!cm) {
    return snap;
  }
  jclass cm_cls = env->GetObjectClass(cm);
  if (android::ClearException(env) || !cm_cls) {
    env->DeleteLocalRef(cm);
    return snap;
  }

  jmethodID get_active =
      env->GetMethodID(cm_cls, "getActiveNetwork", "()Landroid/net/Network;");
  if (android::ClearException(env) || !get_active) {
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  jobject active_network = env->CallObjectMethod(cm, get_active);
  if (android::ClearException(env)) {
    // Missing android.permission.ACCESS_NETWORK_STATE throws SecurityException -> Unknown.
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  if (!active_network) {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
    snap.state.primary_transport = NetworkTransport::None;
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  jmethodID get_caps = env->GetMethodID(
      cm_cls, "getNetworkCapabilities", "(Landroid/net/Network;)Landroid/net/NetworkCapabilities;");
  jobject caps =
      (!android::ClearException(env) && get_caps)
          ? env->CallObjectMethod(cm, get_caps, active_network)
          : nullptr;
  env->DeleteLocalRef(active_network);
  if (android::ClearException(env)) {
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  if (!caps) {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
    snap.state.primary_transport = NetworkTransport::None;
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  jclass caps_cls = env->GetObjectClass(caps);
  jmethodID has_cap = caps_cls ? env->GetMethodID(caps_cls, "hasCapability", "(I)Z") : nullptr;
  jmethodID has_transport =
      caps_cls ? env->GetMethodID(caps_cls, "hasTransport", "(I)Z") : nullptr;
  if (android::ClearException(env) || !has_cap || !has_transport) {
    if (caps_cls) {
      env->DeleteLocalRef(caps_cls);
    }
    env->DeleteLocalRef(caps);
    env->DeleteLocalRef(cm_cls);
    env->DeleteLocalRef(cm);
    return snap;
  }

  auto check_cap = [&](jint cap) -> bool {
    const jboolean v = env->CallBooleanMethod(caps, has_cap, cap);
    return !android::ClearException(env) && v == JNI_TRUE;
  };
  auto check_transport = [&](jint tr) -> bool {
    const jboolean v = env->CallBooleanMethod(caps, has_transport, tr);
    return !android::ClearException(env) && v == JNI_TRUE;
  };

  const bool has_internet = check_cap(kNetCapabilityInternet);
  const bool is_validated = check_cap(kNetCapabilityValidated);
  const bool not_metered = check_cap(kNetCapabilityNotMetered);
  const bool captive_portal = check_cap(kNetCapabilityCaptivePortal);

  if (is_validated && !captive_portal) {
    snap.state.connectivity = NetworkConnectivity::Validated;
    snap.state.is_online = true;
  } else if (has_internet) {
    snap.state.connectivity = NetworkConnectivity::Local;
    snap.state.is_online = true;
  } else {
    snap.state.connectivity = NetworkConnectivity::None;
    snap.state.is_online = false;
  }

  snap.state.is_metered = !not_metered;

  if (sdk_int >= 24) {
    jmethodID get_restrict = env->GetMethodID(cm_cls, "getRestrictBackgroundStatus", "()I");
    if (!android::ClearException(env) && get_restrict) {
      const jint status = env->CallIntMethod(cm, get_restrict);
      if (!android::ClearException(env)) {
        snap.state.is_constrained = (status == kRestrictBackgroundStatusEnabled);
      }
    }
  }

  std::vector<NetworkTransport> transports;
  if (check_transport(kTransportEthernet)) {
    transports.push_back(NetworkTransport::Ethernet);
  }
  if (check_transport(kTransportWifi)) {
    transports.push_back(NetworkTransport::Wifi);
  }
  if (check_transport(kTransportCellular)) {
    transports.push_back(NetworkTransport::Cellular);
  }
  if (check_transport(kTransportBluetooth)) {
    transports.push_back(NetworkTransport::Bluetooth);
  }
  if (check_transport(kTransportVpn)) {
    transports.push_back(NetworkTransport::Vpn);
    snap.state.is_vpn_active = true;
  }
  if (transports.empty() && snap.state.is_online) {
    transports.push_back(NetworkTransport::Other);
  }

  env->DeleteLocalRef(caps_cls);
  env->DeleteLocalRef(caps);
  env->DeleteLocalRef(cm_cls);
  env->DeleteLocalRef(cm);

  snap.transports = network_monitor_internal::NormalizeTransports(std::move(transports));
  snap.state.primary_transport = network_monitor_internal::ChoosePrimaryTransport(snap.transports);

  if (snap.state.is_online &&
      network_monitor_internal::HasTransport(snap.transports, NetworkTransport::Cellular)) {
    snap.state.cellular_generation = QueryAndroidCellularGeneration(env, context, sdk_int);
  }

  return snap;
}

AndroidSnapshot QueryCurrentSnapshot() {
  if (!android::IsInitialized()) {
    return AndroidSnapshot{};
  }
  android::Environment scope;
  if (!scope) {
    return AndroidSnapshot{};
  }
  return QueryAndroidSnapshot(scope.get());
}

void HandleAndroidNetworkCallback(JNIEnv* env) {
  std::shared_ptr<ActiveAndroidObservation> obs;
  {
    std::lock_guard<std::mutex> lock(Registry().mutex);
    obs = Registry().current;
  }
  if (!obs || !obs->active.load(std::memory_order_acquire) || !obs->notify) {
    return;
  }
  AndroidSnapshot snap = env ? QueryAndroidSnapshot(env) : QueryCurrentSnapshot();
  if (!obs->active.load(std::memory_order_acquire)) {
    return;
  }
  obs->notify(snap.state);
}

}  // namespace

struct NetworkMonitor::Impl::Platform {
  bool callback_registered = false;
  uint64_t lifecycle_token = 0;
  std::shared_ptr<ActiveAndroidObservation> observation;
};

NetworkMonitor::Impl::Impl(NetworkMonitor* owner)
    : owner_(owner), platform_(std::make_unique<Platform>()) {
  (void)Registry();
}

NetworkMonitor::Impl::~Impl() {
  Stop();
}

bool NetworkMonitor::IsSupported() {
  return android::IsInitialized();
}

NetworkState NetworkMonitor::Impl::GetState() const {
  return QueryCurrentSnapshot().state;
}

std::vector<NetworkTransport> NetworkMonitor::Impl::GetActiveTransports() const {
  return QueryCurrentSnapshot().transports;
}

bool NetworkMonitor::Impl::Start() {
  if (!android::IsInitialized()) {
    return false;
  }

  // Seed deduplicator with current state before registering callback so
  // Android's immediate initial callback does not emit a spurious change event.
  SeedBaseline(QueryCurrentSnapshot().state);

  auto obs = std::make_shared<ActiveAndroidObservation>();
  Impl* self = this;
  obs->notify = [self](const NetworkState& state) { self->NotifyStateChanged(state); };
  {
    std::lock_guard<std::mutex> lock(Registry().mutex);
    Registry().current = obs;
  }
  platform_->observation = obs;

  bool registered = false;
  {
    android::Environment scope;
    jobject context = android::ApplicationContext();
    if (scope && context) {
      jclass host_cls = android::AcquireHostClass(scope.get());
      if (host_cls) {
        jmethodID reg_method = scope.get()->GetStaticMethodID(
            host_cls, "registerDefaultNetworkCallback", "(Landroid/content/Context;)Z");
        if (!android::ClearException(scope.get()) && reg_method) {
          const jboolean ok =
              scope.get()->CallStaticBooleanMethod(host_cls, reg_method, context);
          if (!android::ClearException(scope.get()) && ok == JNI_TRUE) {
            registered = true;
          }
        }
        scope.get()->DeleteLocalRef(host_cls);
      }
    }
  }

  platform_->callback_registered = registered;
  if (!registered) {
    NATIVEAPI_LOG_WARN(
        "NetworkMonitor",
        "NativeApiHost.registerDefaultNetworkCallback unavailable; "
        "falling back to Activity resume state checks");
    std::weak_ptr<ActiveAndroidObservation> weak_obs = obs;
    platform_->lifecycle_token = android::AddActivityLifecycleHandler(
        [weak_obs](JNIEnv* env, jobject, android::ActivityLifecycle event) {
          if (event != android::ActivityLifecycle::Resumed) {
            return;
          }
          auto locked = weak_obs.lock();
          if (!locked || !locked->active.load(std::memory_order_acquire) || !locked->notify) {
            return;
          }
          AndroidSnapshot snap = QueryAndroidSnapshot(env);
          locked->notify(snap.state);
        });
  }

  return true;
}

void NetworkMonitor::Impl::Stop() {
  if (platform_->observation) {
    platform_->observation->active.store(false, std::memory_order_release);
    {
      std::lock_guard<std::mutex> lock(Registry().mutex);
      if (Registry().current == platform_->observation) {
        Registry().current.reset();
      }
    }
    platform_->observation.reset();
  }

  if (platform_->lifecycle_token != 0) {
    android::RemoveActivityLifecycleHandler(platform_->lifecycle_token);
    platform_->lifecycle_token = 0;
  }

  if (platform_->callback_registered) {
    platform_->callback_registered = false;
    android::Environment scope;
    jobject context = android::ApplicationContext();
    if (scope && context) {
      jclass host_cls = android::AcquireHostClass(scope.get());
      if (host_cls) {
        jmethodID unreg_method = scope.get()->GetStaticMethodID(
            host_cls, "unregisterDefaultNetworkCallback", "(Landroid/content/Context;)V");
        if (!android::ClearException(scope.get()) && unreg_method) {
          scope.get()->CallStaticVoidMethod(host_cls, unreg_method, context);
          android::ClearException(scope.get());
        }
        scope.get()->DeleteLocalRef(host_cls);
      }
    }
  }
}

}  // namespace nativeapi

extern "C" JNIEXPORT void JNICALL
Java_dev_nativeapi_NativeApiHost_nativeOnNetworkChanged(JNIEnv* env, jclass) {
  nativeapi::HandleAndroidNetworkCallback(env);
}
