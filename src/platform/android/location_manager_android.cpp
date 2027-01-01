#include <jni.h>

#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../foundation/log.h"
#include "../../location_manager.h"
#include "../../location_manager_internal.h"
#include "android_runtime.h"

namespace nativeapi {
namespace {

constexpr const char* kLocationHelperClassName = "dev.nativeapi.NativeApiLocationHelper";
constexpr jint kPermissionGranted = 0;

struct GeocodeCallbacksState {
  std::mutex mutex;
  std::atomic<int64_t> next_id{1};
  std::unordered_map<int64_t, detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>>>
      pending;
};

GeocodeCallbacksState& GeocodeState() {
  static GeocodeCallbacksState state;
  return state;
}

struct BridgeState {
  std::mutex mutex;
  jclass helper_class = nullptr;
  bool lookup_attempted = false;
  bool natives_registered = false;
  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  std::function<void(const Location&)> on_continuous_update;
  std::function<void(LocationStatus, const std::string&)> on_continuous_failure;
};

BridgeState& GetBridgeState() {
  static BridgeState state;
  return state;
}

LocationStatus StatusFromOrdinal(jint ordinal) {
  switch (ordinal) {
    case 0:
      return LocationStatus::Ok;
    case 1:
      return LocationStatus::Cancelled;
    case 2:
      return LocationStatus::PermissionDenied;
    case 3:
      return LocationStatus::ServiceDisabled;
    case 4:
      return LocationStatus::Timeout;
    case 5:
      return LocationStatus::NetworkError;
    case 6:
      return LocationStatus::Failed;
    case 7:
      return LocationStatus::Unsupported;
    default:
      return LocationStatus::Failed;
  }
}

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

bool CheckPermission(JNIEnv* env, jobject context, const std::string& perm) {
  if (!env || !context) {
    return false;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return false;
  }
  const int sdk = GetSdkInt(env);
  const char* method_name = (sdk >= 23) ? "checkSelfPermission" : "checkCallingOrSelfPermission";
  jmethodID mid = env->GetMethodID(ctx_cls, method_name, "(Ljava/lang/String;)I");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !mid) {
    return false;
  }
  jstring jperm = android::ToJavaString(env, perm);
  if (!jperm) {
    return false;
  }
  jint res = env->CallIntMethod(context, mid, jperm);
  env->DeleteLocalRef(jperm);
  if (android::ClearException(env)) {
    return false;
  }
  return res == kPermissionGranted;
}

void JNICALL NativeOnSingleLocationSuccess(JNIEnv* /*env*/,
                                           jclass /*cls*/,
                                           jlong request_id,
                                           jdouble lat,
                                           jdouble lon,
                                           jdouble alt,
                                           jdouble h_acc,
                                           jdouble v_acc,
                                           jdouble speed,
                                           jdouble course,
                                           jlong ts_ms,
                                           jboolean is_mock) {
  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    tracker = GetBridgeState().tracker;
  }
  if (!tracker) {
    return;
  }
  LocationQueryResult res;
  res.status = LocationStatus::Ok;
  res.location.latitude = lat;
  res.location.longitude = lon;
  res.location.altitude = alt;
  res.location.horizontal_accuracy = h_acc;
  res.location.vertical_accuracy = v_acc;
  res.location.speed_mps = speed;
  res.location.course_degrees = course;
  res.location.timestamp_ms = static_cast<int64_t>(ts_ms);
  res.location.is_mock = (is_mock == JNI_TRUE);
  tracker->Complete(static_cast<LocationRequestId>(request_id), std::move(res));
}

void JNICALL NativeOnSingleLocationError(JNIEnv* env,
                                         jclass /*cls*/,
                                         jlong request_id,
                                         jint status_ordinal,
                                         jstring message) {
  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    tracker = GetBridgeState().tracker;
  }
  if (!tracker) {
    return;
  }
  LocationQueryResult res;
  res.status = StatusFromOrdinal(status_ordinal);
  res.error_message = android::FromJavaString(env, message);
  tracker->Complete(static_cast<LocationRequestId>(request_id), std::move(res));
}

void JNICALL NativeOnLocationUpdated(JNIEnv* /*env*/,
                                     jclass /*cls*/,
                                     jdouble lat,
                                     jdouble lon,
                                     jdouble alt,
                                     jdouble h_acc,
                                     jdouble v_acc,
                                     jdouble speed,
                                     jdouble course,
                                     jlong ts_ms,
                                     jboolean is_mock) {
  std::function<void(const Location&)> cb;
  {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    cb = GetBridgeState().on_continuous_update;
  }
  if (!cb) {
    return;
  }
  Location loc;
  loc.latitude = lat;
  loc.longitude = lon;
  loc.altitude = alt;
  loc.horizontal_accuracy = h_acc;
  loc.vertical_accuracy = v_acc;
  loc.speed_mps = speed;
  loc.course_degrees = course;
  loc.timestamp_ms = static_cast<int64_t>(ts_ms);
  loc.is_mock = (is_mock == JNI_TRUE);
  cb(detail::SanitizeLocation(loc));
}

void JNICALL NativeOnLocationFailed(JNIEnv* env,
                                    jclass /*cls*/,
                                    jint status_ordinal,
                                    jstring message) {
  std::function<void(LocationStatus, const std::string&)> cb;
  {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    cb = GetBridgeState().on_continuous_failure;
  }
  if (!cb) {
    return;
  }
  cb(StatusFromOrdinal(status_ordinal), android::FromJavaString(env, message));
}

double ParseDoubleSafe(const std::string& s) {
  if (s.empty()) {
    return 0.0;
  }
  char* end = nullptr;
  double val = std::strtod(s.c_str(), &end);
  return (end != s.c_str()) ? val : 0.0;
}

void JNICALL NativeOnGeocodeSuccess(JNIEnv* env,
                                    jclass /*cls*/,
                                    jlong geocode_id,
                                    jobjectArray flat_fields) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once;
  {
    std::lock_guard<std::mutex> lock(GeocodeState().mutex);
    auto it = GeocodeState().pending.find(static_cast<int64_t>(geocode_id));
    if (it == GeocodeState().pending.end()) {
      return;
    }
    once = std::move(it->second);
    GeocodeState().pending.erase(it);
  }

  std::vector<std::shared_ptr<GeoPlace>> places;
  if (flat_fields) {
    const jsize len = env->GetArrayLength(flat_fields);
    const jsize stride = 11;
    const jsize count = len / stride;
    places.reserve(static_cast<size_t>(count));
    for (jsize i = 0; i < count; ++i) {
      auto read_str = [env, flat_fields, base = i * stride](jsize offset) -> std::string {
        jobject elem = env->GetObjectArrayElement(flat_fields, base + offset);
        if (android::ClearException(env) || !elem) {
          return {};
        }
        std::string out = android::FromJavaString(env, static_cast<jstring>(elem));
        env->DeleteLocalRef(elem);
        return out;
      };
      detail::GeoPlaceData data;
      data.name = read_str(0);
      data.formatted_address = read_str(1);
      data.country = read_str(2);
      data.country_code = read_str(3);
      data.administrative_area = read_str(4);
      data.locality = read_str(5);
      data.sub_locality = read_str(6);
      data.thoroughfare = read_str(7);
      data.postal_code = read_str(8);
      data.latitude = ParseDoubleSafe(read_str(9));
      data.longitude = ParseDoubleSafe(read_str(10));
      places.push_back(detail::LocationInternalAccess::CreateGeoPlace(std::move(data)));
    }
  }
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {},
                                                                     std::move(places)));
}

void JNICALL NativeOnGeocodeError(JNIEnv* env,
                                  jclass /*cls*/,
                                  jlong geocode_id,
                                  jint status_ordinal,
                                  jstring message) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once;
  {
    std::lock_guard<std::mutex> lock(GeocodeState().mutex);
    auto it = GeocodeState().pending.find(static_cast<int64_t>(geocode_id));
    if (it == GeocodeState().pending.end()) {
      return;
    }
    once = std::move(it->second);
    GeocodeState().pending.erase(it);
  }
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      StatusFromOrdinal(status_ordinal), android::FromJavaString(env, message)));
}

// Loads dev.nativeapi.NativeApiLocationHelper via ApplicationContext.getClassLoader().loadClass
// (safe from any attached native worker thread) and registers its JNI callbacks.
jclass AcquireLocationHelperClass(JNIEnv* env) {
  auto& bridge = GetBridgeState();
  {
    std::lock_guard<std::mutex> lock(bridge.mutex);
    if (bridge.helper_class) {
      return bridge.helper_class;
    }
    if (bridge.lookup_attempted) {
      return nullptr;
    }
  }

  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    return nullptr;
  }

  jclass local_helper_cls = nullptr;
  jclass ctx_cls = env->GetObjectClass(app_ctx);
  if (!android::ClearException(env) && ctx_cls) {
    jmethodID get_cl = env->GetMethodID(ctx_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    env->DeleteLocalRef(ctx_cls);
    if (!android::ClearException(env) && get_cl) {
      jobject class_loader = env->CallObjectMethod(app_ctx, get_cl);
      if (!android::ClearException(env) && class_loader) {
        jclass cl_cls = env->GetObjectClass(class_loader);
        if (!android::ClearException(env) && cl_cls) {
          jmethodID load_cls =
              env->GetMethodID(cl_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
          env->DeleteLocalRef(cl_cls);
          if (!android::ClearException(env) && load_cls) {
            jstring name = android::ToJavaString(env, kLocationHelperClassName);
            if (name) {
              jobject loaded = env->CallObjectMethod(class_loader, load_cls, name);
              env->DeleteLocalRef(name);
              if (!android::ClearException(env) && loaded) {
                local_helper_cls = static_cast<jclass>(loaded);
              }
            }
          }
        }
        env->DeleteLocalRef(class_loader);
      }
    }
  }

  std::lock_guard<std::mutex> lock(bridge.mutex);
  bridge.lookup_attempted = true;
  if (bridge.helper_class) {
    if (local_helper_cls) {
      env->DeleteLocalRef(local_helper_cls);
    }
    return bridge.helper_class;
  }
  if (!local_helper_cls) {
    return nullptr;
  }

  if (!bridge.natives_registered) {
    static const JNINativeMethod kMethods[] = {
        {"nativeOnSingleLocationSuccess", "(JDDDDDDDJZ)V",
         reinterpret_cast<void*>(&NativeOnSingleLocationSuccess)},
        {"nativeOnSingleLocationError", "(JILjava/lang/String;)V",
         reinterpret_cast<void*>(&NativeOnSingleLocationError)},
        {"nativeOnLocationUpdated", "(DDDDDDDJZ)V",
         reinterpret_cast<void*>(&NativeOnLocationUpdated)},
        {"nativeOnLocationFailed", "(ILjava/lang/String;)V",
         reinterpret_cast<void*>(&NativeOnLocationFailed)},
        {"nativeOnGeocodeSuccess", "(J[Ljava/lang/String;)V",
         reinterpret_cast<void*>(&NativeOnGeocodeSuccess)},
        {"nativeOnGeocodeError", "(JILjava/lang/String;)V",
         reinterpret_cast<void*>(&NativeOnGeocodeError)},
    };
    if (env->RegisterNatives(local_helper_cls, kMethods,
                             static_cast<jint>(sizeof(kMethods) / sizeof(kMethods[0]))) != 0) {
      android::ClearException(env);
      env->DeleteLocalRef(local_helper_cls);
      return nullptr;
    }
    bridge.natives_registered = true;
  }

  bridge.helper_class = static_cast<jclass>(env->NewGlobalRef(local_helper_cls));
  env->DeleteLocalRef(local_helper_cls);
  return bridge.helper_class;
}

jobject AcquireAndroidLocationManager(JNIEnv* env, jobject context) {
  if (!env || !context) {
    return nullptr;
  }
  jclass ctx_cls = env->GetObjectClass(context);
  if (android::ClearException(env) || !ctx_cls) {
    return nullptr;
  }
  jmethodID get_service =
      env->GetMethodID(ctx_cls, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
  env->DeleteLocalRef(ctx_cls);
  if (android::ClearException(env) || !get_service) {
    return nullptr;
  }
  jstring svc_name = android::ToJavaString(env, "location");
  if (!svc_name) {
    return nullptr;
  }
  jobject lm = env->CallObjectMethod(context, get_service, svc_name);
  env->DeleteLocalRef(svc_name);
  if (android::ClearException(env)) {
    return nullptr;
  }
  return lm;
}

bool QueryAndroidLocationEnabled(JNIEnv* env, jobject context) {
  jobject lm = AcquireAndroidLocationManager(env, context);
  if (!lm) {
    return false;
  }
  bool enabled = false;
  jclass lm_cls = env->GetObjectClass(lm);
  if (!android::ClearException(env) && lm_cls) {
    const int sdk = GetSdkInt(env);
    if (sdk >= 28) {
      jmethodID mid = env->GetMethodID(lm_cls, "isLocationEnabled", "()Z");
      if (!android::ClearException(env) && mid) {
        enabled = env->CallBooleanMethod(lm, mid) == JNI_TRUE;
        if (android::ClearException(env)) {
          enabled = false;
        }
      }
    } else {
      jmethodID mid = env->GetMethodID(lm_cls, "isProviderEnabled", "(Ljava/lang/String;)Z");
      if (!android::ClearException(env) && mid) {
        for (const char* prov : {"gps", "network"}) {
          jstring jprov = android::ToJavaString(env, prov);
          if (jprov) {
            jboolean res = env->CallBooleanMethod(lm, mid, jprov);
            env->DeleteLocalRef(jprov);
            if (!android::ClearException(env) && res == JNI_TRUE) {
              enabled = true;
              break;
            }
          }
        }
      }
    }
    env->DeleteLocalRef(lm_cls);
  }
  env->DeleteLocalRef(lm);
  return enabled;
}

bool QueryAndroidGeocoderPresent(JNIEnv* env) {
  if (!env) {
    return false;
  }
  jclass geo_cls = env->FindClass("android/location/Geocoder");
  if (android::ClearException(env) || !geo_cls) {
    return false;
  }
  jmethodID is_present = env->GetStaticMethodID(geo_cls, "isPresent", "()Z");
  bool present = false;
  if (!android::ClearException(env) && is_present) {
    present = env->CallStaticBooleanMethod(geo_cls, is_present) == JNI_TRUE;
    if (android::ClearException(env)) {
      present = false;
    }
  }
  env->DeleteLocalRef(geo_cls);
  return present;
}

jobject CreateJavaLocale(JNIEnv* env, const std::string& locale_tag) {
  jclass locale_cls = env->FindClass("java/util/Locale");
  if (android::ClearException(env) || !locale_cls) {
    return nullptr;
  }
  jobject result = nullptr;
  if (!locale_tag.empty()) {
    jmethodID for_tag =
        env->GetStaticMethodID(locale_cls, "forLanguageTag", "(Ljava/lang/String;)Ljava/util/Locale;");
    if (!android::ClearException(env) && for_tag) {
      jstring jtag = android::ToJavaString(env, locale_tag);
      if (jtag) {
        result = env->CallStaticObjectMethod(locale_cls, for_tag, jtag);
        env->DeleteLocalRef(jtag);
        if (android::ClearException(env)) {
          result = nullptr;
        }
      }
    }
  }
  if (!result) {
    jmethodID get_default = env->GetStaticMethodID(locale_cls, "getDefault", "()Ljava/util/Locale;");
    if (!android::ClearException(env) && get_default) {
      result = env->CallStaticObjectMethod(locale_cls, get_default);
      if (android::ClearException(env)) {
        result = nullptr;
      }
    }
  }
  env->DeleteLocalRef(locale_cls);
  return result;
}

std::vector<std::shared_ptr<GeoPlace>> ConvertJavaAddressList(JNIEnv* env, jobject list_obj) {
  std::vector<std::shared_ptr<GeoPlace>> places;
  if (!env || !list_obj) {
    return places;
  }
  jclass list_cls = env->GetObjectClass(list_obj);
  jmethodID size_mid = list_cls ? env->GetMethodID(list_cls, "size", "()I") : nullptr;
  jmethodID get_mid = list_cls ? env->GetMethodID(list_cls, "get", "(I)Ljava/lang/Object;") : nullptr;
  if (list_cls) {
    env->DeleteLocalRef(list_cls);
  }
  if (android::ClearException(env) || !size_mid || !get_mid) {
    return places;
  }

  jint count = env->CallIntMethod(list_obj, size_mid);
  if (android::ClearException(env) || count <= 0) {
    return places;
  }

  jclass addr_cls = env->FindClass("android/location/Address");
  if (android::ClearException(env) || !addr_cls) {
    return places;
  }

  jmethodID get_feature = env->GetMethodID(addr_cls, "getFeatureName", "()Ljava/lang/String;");
  jmethodID get_country = env->GetMethodID(addr_cls, "getCountryName", "()Ljava/lang/String;");
  jmethodID get_cc = env->GetMethodID(addr_cls, "getCountryCode", "()Ljava/lang/String;");
  jmethodID get_admin = env->GetMethodID(addr_cls, "getAdminArea", "()Ljava/lang/String;");
  jmethodID get_loc = env->GetMethodID(addr_cls, "getLocality", "()Ljava/lang/String;");
  jmethodID get_subloc = env->GetMethodID(addr_cls, "getSubLocality", "()Ljava/lang/String;");
  jmethodID get_street = env->GetMethodID(addr_cls, "getThoroughfare", "()Ljava/lang/String;");
  jmethodID get_substreet = env->GetMethodID(addr_cls, "getSubThoroughfare", "()Ljava/lang/String;");
  jmethodID get_postal = env->GetMethodID(addr_cls, "getPostalCode", "()Ljava/lang/String;");
  jmethodID get_max_line = env->GetMethodID(addr_cls, "getMaxAddressLineIndex", "()I");
  jmethodID get_line = env->GetMethodID(addr_cls, "getAddressLine", "(I)Ljava/lang/String;");
  jmethodID has_lat = env->GetMethodID(addr_cls, "hasLatitude", "()Z");
  jmethodID has_lon = env->GetMethodID(addr_cls, "hasLongitude", "()Z");
  jmethodID get_lat = env->GetMethodID(addr_cls, "getLatitude", "()D");
  jmethodID get_lon = env->GetMethodID(addr_cls, "getLongitude", "()D");
  android::ClearException(env);

  auto call_str = [env](jobject obj, jmethodID mid) -> std::string {
    if (!obj || !mid) {
      return {};
    }
    jobject s = env->CallObjectMethod(obj, mid);
    if (android::ClearException(env) || !s) {
      return {};
    }
    std::string out = android::FromJavaString(env, static_cast<jstring>(s));
    env->DeleteLocalRef(s);
    return out;
  };

  places.reserve(static_cast<size_t>(count));
  for (jint i = 0; i < count; ++i) {
    jobject addr = env->CallObjectMethod(list_obj, get_mid, i);
    if (android::ClearException(env) || !addr) {
      continue;
    }
    detail::GeoPlaceData data;
    data.name = call_str(addr, get_feature);
    data.country = call_str(addr, get_country);
    data.country_code = call_str(addr, get_cc);
    data.administrative_area = call_str(addr, get_admin);
    data.locality = call_str(addr, get_loc);
    data.sub_locality = call_str(addr, get_subloc);
    std::string street = call_str(addr, get_street);
    std::string sub_street = call_str(addr, get_substreet);
    if (!street.empty() && !sub_street.empty()) {
      data.thoroughfare = street + " " + sub_street;
    } else if (!street.empty()) {
      data.thoroughfare = street;
    } else {
      data.thoroughfare = sub_street;
    }
    data.postal_code = call_str(addr, get_postal);

    if (get_max_line && get_line) {
      jint max_idx = env->CallIntMethod(addr, get_max_line);
      if (!android::ClearException(env)) {
        for (jint line = 0; line <= max_idx; ++line) {
          jobject line_obj = env->CallObjectMethod(addr, get_line, line);
          if (!android::ClearException(env) && line_obj) {
            std::string part = android::FromJavaString(env, static_cast<jstring>(line_obj));
            env->DeleteLocalRef(line_obj);
            if (!part.empty()) {
              if (!data.formatted_address.empty()) {
                data.formatted_address += ", ";
              }
              data.formatted_address += part;
            }
          }
        }
      }
    }

    if (has_lat && get_lat && env->CallBooleanMethod(addr, has_lat) == JNI_TRUE &&
        !android::ClearException(env)) {
      data.latitude = env->CallDoubleMethod(addr, get_lat);
      android::ClearException(env);
    }
    if (has_lon && get_lon && env->CallBooleanMethod(addr, has_lon) == JNI_TRUE &&
        !android::ClearException(env)) {
      data.longitude = env->CallDoubleMethod(addr, get_lon);
      android::ClearException(env);
    }

    env->DeleteLocalRef(addr);
    places.push_back(detail::LocationInternalAccess::CreateGeoPlace(std::move(data)));
  }

  env->DeleteLocalRef(addr_cls);
  return places;
}

void RunDirectJniGeocodeFallback(bool is_reverse,
                                 double latitude,
                                 double longitude,
                                 const std::string& address,
                                 const std::string& locale,
                                 detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once) {
  std::thread([is_reverse, latitude, longitude, address, locale, once]() {
    android::Environment env_scope;
    JNIEnv* env = env_scope.get();
    jobject app_ctx = android::ApplicationContext();
    if (!env || !app_ctx) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Failed, "Android runtime is not initialized"));
      return;
    }
    if (!QueryAndroidGeocoderPresent(env)) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Unsupported, "Android Geocoder is not available on this device"));
      return;
    }
    jclass geo_cls = env->FindClass("android/location/Geocoder");
    if (android::ClearException(env) || !geo_cls) {
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Unsupported, "Failed to resolve android.location.Geocoder"));
      return;
    }
    jobject jlocale = CreateJavaLocale(env, locale);
    jmethodID ctor = env->GetMethodID(geo_cls, "<init>",
                                      "(Landroid/content/Context;Ljava/util/Locale;)V");
    jobject geocoder = (!android::ClearException(env) && ctor && jlocale)
                           ? env->NewObject(geo_cls, ctor, app_ctx, jlocale)
                           : nullptr;
    if (jlocale) {
      env->DeleteLocalRef(jlocale);
    }
    if (android::ClearException(env) || !geocoder) {
      env->DeleteLocalRef(geo_cls);
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::Failed, "Failed to instantiate android.location.Geocoder"));
      return;
    }

    jobject addr_list = nullptr;
    if (is_reverse) {
      jmethodID mid = env->GetMethodID(geo_cls, "getFromLocation", "(DDI)Ljava/util/List;");
      if (!android::ClearException(env) && mid) {
        addr_list = env->CallObjectMethod(geocoder, mid, latitude, longitude, 5);
      }
    } else {
      jmethodID mid = env->GetMethodID(geo_cls, "getFromLocationName",
                                       "(Ljava/lang/String;I)Ljava/util/List;");
      if (!android::ClearException(env) && mid) {
        jstring jaddr = android::ToJavaString(env, address);
        if (jaddr) {
          addr_list = env->CallObjectMethod(geocoder, mid, jaddr, 5);
          env->DeleteLocalRef(jaddr);
        }
      }
    }

    bool had_exception = android::ClearException(env);
    env->DeleteLocalRef(geocoder);
    env->DeleteLocalRef(geo_cls);

    if (had_exception) {
      if (addr_list) {
        env->DeleteLocalRef(addr_list);
      }
      once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
          LocationStatus::NetworkError, "Android Geocoder request failed"));
      return;
    }

    auto places = ConvertJavaAddressList(env, addr_list);
    if (addr_list) {
      env->DeleteLocalRef(addr_list);
    }
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(LocationStatus::Ok, {},
                                                                       std::move(places)));
  }).detach();
}

}  // namespace

class LocationManager::Impl {
 public:
  Impl() : tracker(std::make_shared<detail::SingleLocationRequestTracker>()) {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    GetBridgeState().tracker = tracker;
  }

  ~Impl() {
    tracker->CancelAll(LocationStatus::Cancelled, "LocationManager destroyed");
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    GetBridgeState().on_continuous_update = nullptr;
    GetBridgeState().on_continuous_failure = nullptr;
  }

  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  std::atomic<bool> updating{false};
};

LocationManager::LocationManager() : pimpl_(std::make_unique<Impl>()) {}

LocationManager::~LocationManager() {
  ShutdownEmitter();
  StopUpdating();
}

LocationManager& LocationManager::GetInstance() {
  static LocationManager instance;
  return instance;
}

bool LocationManager::IsSupported() {
  return true;
}

bool LocationManager::IsGeocodingSupported() {
  android::Environment env_scope;
  if (!env_scope) {
    return false;
  }
  return QueryAndroidGeocoderPresent(env_scope.get());
}

bool LocationManager::IsLocationServiceEnabled() const {
  android::Environment env_scope;
  jobject app_ctx = android::ApplicationContext();
  if (!env_scope || !app_ctx) {
    return false;
  }
  return QueryAndroidLocationEnabled(env_scope.get(), app_ctx);
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& options,
    std::function<void(const LocationQueryResult&)> callback) {
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto tracker = pimpl_->tracker;
  LocationRequestId req_id = tracker->Register(std::move(callback));

  android::Environment env_scope;
  JNIEnv* env = env_scope.get();
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "Android runtime is not initialized";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  const bool has_fine = CheckPermission(env, app_ctx, "android.permission.ACCESS_FINE_LOCATION");
  const bool has_coarse =
      CheckPermission(env, app_ctx, "android.permission.ACCESS_COARSE_LOCATION");
  if (!has_fine && !has_coarse) {
    LocationQueryResult res;
    res.status = LocationStatus::PermissionDenied;
    res.error_message = "Location permission not granted";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  if (!QueryAndroidLocationEnabled(env, app_ctx)) {
    LocationQueryResult res;
    res.status = LocationStatus::ServiceDisabled;
    res.error_message = "Location services are disabled";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  jclass helper_cls = AcquireLocationHelperClass(env);
  if (!helper_cls) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message =
        "dev.nativeapi.NativeApiLocationHelper not found in application ClassLoader";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  tracker->SetCancelHook(req_id, [req_id]() {
    android::Environment cancel_env_scope;
    JNIEnv* cancel_env = cancel_env_scope.get();
    if (!cancel_env) {
      return;
    }
    jclass cls = AcquireLocationHelperClass(cancel_env);
    if (!cls) {
      return;
    }
    jmethodID cancel_mid = cancel_env->GetStaticMethodID(cls, "cancelSingleLocation", "(J)V");
    if (!android::ClearException(cancel_env) && cancel_mid) {
      cancel_env->CallStaticVoidMethod(cls, cancel_mid, static_cast<jlong>(req_id));
      android::ClearException(cancel_env);
    }
  });

  jmethodID req_mid = env->GetStaticMethodID(
      helper_cls, "requestSingleLocation", "(Landroid/content/Context;JIJ)V");
  if (android::ClearException(env) || !req_mid) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "NativeApiLocationHelper.requestSingleLocation not found";
    tracker->Complete(req_id, std::move(res));
    return req_id;
  }

  env->CallStaticVoidMethod(helper_cls, req_mid, app_ctx, static_cast<jlong>(req_id),
                            static_cast<jint>(sanitized.accuracy),
                            static_cast<jlong>(sanitized.timeout_ms));
  if (android::ClearException(env)) {
    LocationQueryResult res;
    res.status = LocationStatus::Failed;
    res.error_message = "Exception invoking NativeApiLocationHelper.requestSingleLocation";
    tracker->Complete(req_id, std::move(res));
  }
  return req_id;
}

bool LocationManager::CancelSingleLocation(LocationRequestId request_id) {
  return pimpl_->tracker->Cancel(request_id, "Single location request cancelled");
}

bool LocationManager::IsSingleLocationPending(LocationRequestId request_id) const {
  return pimpl_->tracker->IsPending(request_id);
}

bool LocationManager::StartUpdating(const LocationOptions& options) {
  android::Environment env_scope;
  JNIEnv* env = env_scope.get();
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    EmitAsync<LocationFailedEvent>(LocationStatus::Failed, "Android runtime is not initialized");
    return false;
  }

  const bool has_fine = CheckPermission(env, app_ctx, "android.permission.ACCESS_FINE_LOCATION");
  const bool has_coarse =
      CheckPermission(env, app_ctx, "android.permission.ACCESS_COARSE_LOCATION");
  if (!has_fine && !has_coarse) {
    EmitAsync<LocationFailedEvent>(LocationStatus::PermissionDenied,
                                   "Location permission not granted");
    return false;
  }

  if (!QueryAndroidLocationEnabled(env, app_ctx)) {
    EmitAsync<LocationFailedEvent>(LocationStatus::ServiceDisabled,
                                   "Location services are disabled");
    return false;
  }

  jclass helper_cls = AcquireLocationHelperClass(env);
  if (!helper_cls) {
    EmitAsync<LocationFailedEvent>(
        LocationStatus::Failed,
        "dev.nativeapi.NativeApiLocationHelper not found in application ClassLoader");
    return false;
  }

  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);

  {
    std::lock_guard<std::mutex> lock(GetBridgeState().mutex);
    GetBridgeState().on_continuous_update =
        CreateGuardedCallback(std::function<void(const Location&)>([this](const Location& loc) {
          if (pimpl_->updating.load(std::memory_order_acquire)) {
            EmitAsync<LocationUpdatedEvent>(loc);
          }
        }));
    GetBridgeState().on_continuous_failure = CreateGuardedCallback(
        std::function<void(LocationStatus, const std::string&)>(
            [this](LocationStatus status, const std::string& msg) {
              if (pimpl_->updating.load(std::memory_order_acquire)) {
                EmitAsync<LocationFailedEvent>(status, msg);
              }
            }));
  }

  jmethodID start_mid = env->GetStaticMethodID(
      helper_cls, "startUpdating", "(Landroid/content/Context;IFJ)Z");
  if (android::ClearException(env) || !start_mid) {
    EmitAsync<LocationFailedEvent>(LocationStatus::Failed,
                                   "NativeApiLocationHelper.startUpdating not found");
    return false;
  }

  pimpl_->updating.store(true, std::memory_order_release);
  jboolean ok = env->CallStaticBooleanMethod(
      helper_cls, start_mid, app_ctx, static_cast<jint>(sanitized.accuracy),
      static_cast<jfloat>(sanitized.distance_filter_meters),
      static_cast<jlong>(sanitized.interval_ms));
  if (android::ClearException(env) || ok != JNI_TRUE) {
    pimpl_->updating.store(false, std::memory_order_release);
    return false;
  }
  return true;
}

void LocationManager::StopUpdating() {
  if (!pimpl_->updating.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
  android::Environment env_scope;
  JNIEnv* env = env_scope.get();
  if (!env) {
    return;
  }
  jclass helper_cls = AcquireLocationHelperClass(env);
  if (!helper_cls) {
    return;
  }
  jmethodID stop_mid = env->GetStaticMethodID(helper_cls, "stopUpdating", "()V");
  if (!android::ClearException(env) && stop_mid) {
    env->CallStaticVoidMethod(helper_cls, stop_mid);
    android::ClearException(env);
  }
}

bool LocationManager::IsUpdating() const {
  return pimpl_->updating.load(std::memory_order_acquire);
}

void LocationManager::ReverseGeocode(
    double latitude,
    double longitude,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (!detail::IsValidCoordinate(latitude, longitude)) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Invalid latitude or longitude"));
    return;
  }

  android::Environment env_scope;
  JNIEnv* env = env_scope.get();
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Android runtime is not initialized"));
    return;
  }

  jclass helper_cls = AcquireLocationHelperClass(env);
  if (helper_cls) {
    jmethodID rev_mid = env->GetStaticMethodID(
        helper_cls, "reverseGeocode", "(Landroid/content/Context;JDDLjava/lang/String;)V");
    if (!android::ClearException(env) && rev_mid) {
      const int64_t geo_id = GeocodeState().next_id.fetch_add(1, std::memory_order_relaxed);
      {
        std::lock_guard<std::mutex> lock(GeocodeState().mutex);
        GeocodeState().pending.emplace(geo_id, once);
      }
      jstring jlocale = android::ToJavaString(env, locale);
      env->CallStaticVoidMethod(helper_cls, rev_mid, app_ctx, static_cast<jlong>(geo_id), latitude,
                                longitude, jlocale);
      if (jlocale) {
        env->DeleteLocalRef(jlocale);
      }
      if (!android::ClearException(env)) {
        return;
      }
      {
        std::lock_guard<std::mutex> lock(GeocodeState().mutex);
        GeocodeState().pending.erase(geo_id);
      }
    }
  }

  RunDirectJniGeocodeFallback(/*is_reverse=*/true, latitude, longitude, {}, locale, once);
}

void LocationManager::GeocodeAddress(
    const std::string& address,
    const std::string& locale,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  if (address.empty()) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Address must not be empty"));
    return;
  }

  android::Environment env_scope;
  JNIEnv* env = env_scope.get();
  jobject app_ctx = android::ApplicationContext();
  if (!env || !app_ctx) {
    once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
        LocationStatus::Failed, "Android runtime is not initialized"));
    return;
  }

  jclass helper_cls = AcquireLocationHelperClass(env);
  if (helper_cls) {
    jmethodID fwd_mid = env->GetStaticMethodID(
        helper_cls, "geocodeAddress",
        "(Landroid/content/Context;JLjava/lang/String;Ljava/lang/String;)V");
    if (!android::ClearException(env) && fwd_mid) {
      const int64_t geo_id = GeocodeState().next_id.fetch_add(1, std::memory_order_relaxed);
      {
        std::lock_guard<std::mutex> lock(GeocodeState().mutex);
        GeocodeState().pending.emplace(geo_id, once);
      }
      jstring jaddr = android::ToJavaString(env, address);
      jstring jlocale = android::ToJavaString(env, locale);
      env->CallStaticVoidMethod(helper_cls, fwd_mid, app_ctx, static_cast<jlong>(geo_id), jaddr,
                                jlocale);
      if (jaddr) {
        env->DeleteLocalRef(jaddr);
      }
      if (jlocale) {
        env->DeleteLocalRef(jlocale);
      }
      if (!android::ClearException(env)) {
        return;
      }
      {
        std::lock_guard<std::mutex> lock(GeocodeState().mutex);
        GeocodeState().pending.erase(geo_id);
      }
    }
  }

  RunDirectJniGeocodeFallback(/*is_reverse=*/false, 0.0, 0.0, address, locale, once);
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
