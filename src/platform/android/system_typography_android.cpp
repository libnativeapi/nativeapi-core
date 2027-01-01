#include "../../system_typography_impl.h"
#include "../shared/system_typography_mobile_utils.h"
#include "android_runtime.h"

#include <android/api-level.h>
#include <jni.h>

#include <algorithm>
#include <mutex>

namespace nativeapi {

struct SystemTypography::Impl::Platform {
  std::mutex mutex;
  uint64_t config_token = 0;
};

SystemTypography::Impl::Impl(SystemTypography* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

SystemTypography::Impl::~Impl() {
  StopNativeListening();
}

bool SystemTypography::Impl::IsNativeSupported() {
  return true;
}

bool SystemTypography::Impl::QueryNativeTypography(NativeTypographyData& out_data) {
  double font_scale = 1.0;
  double density = 1.0;
  int weight = 400;

  android::Environment env;
  if (env) {
    if (jobject context = android::ApplicationContext()) {
      jclass ctx_cls = env.get()->GetObjectClass(context);
      jmethodID get_res =
          ctx_cls ? env.get()->GetMethodID(ctx_cls, "getResources",
                                           "()Landroid/content/res/Resources;")
                  : nullptr;
      if (ctx_cls) env.get()->DeleteLocalRef(ctx_cls);
      if (!android::ClearException(env.get()) && get_res) {
        jobject res = env.get()->CallObjectMethod(context, get_res);
        if (!android::ClearException(env.get()) && res) {
          jclass res_cls = env.get()->GetObjectClass(res);
          jmethodID get_cfg =
              res_cls ? env.get()->GetMethodID(res_cls, "getConfiguration",
                                               "()Landroid/content/res/Configuration;")
                      : nullptr;
          jmethodID get_dm =
              res_cls ? env.get()->GetMethodID(res_cls, "getDisplayMetrics",
                                               "()Landroid/util/DisplayMetrics;")
                      : nullptr;
          if (res_cls) env.get()->DeleteLocalRef(res_cls);

          if (!android::ClearException(env.get()) && get_cfg) {
            jobject cfg = env.get()->CallObjectMethod(res, get_cfg);
            if (!android::ClearException(env.get()) && cfg) {
              jclass cfg_cls = env.get()->GetObjectClass(cfg);
              jfieldID f_scale = cfg_cls ? env.get()->GetFieldID(cfg_cls, "fontScale", "F")
                                         : nullptr;
              if (!android::ClearException(env.get()) && f_scale) {
                const jfloat fs = env.get()->GetFloatField(cfg, f_scale);
                if (!android::ClearException(env.get()) && fs > 0.0f) {
                  font_scale = static_cast<double>(fs);
                }
              }
              if (android_get_device_api_level() >= 31 && cfg_cls) {
                jfieldID f_weight_adj =
                    env.get()->GetFieldID(cfg_cls, "fontWeightAdjustment", "I");
                if (!android::ClearException(env.get()) && f_weight_adj) {
                  const jint adj = env.get()->GetIntField(cfg, f_weight_adj);
                  if (!android::ClearException(env.get()) && adj != 0x7fffffff) {
                    weight = std::clamp(400 + static_cast<int>(adj), 100, 900);
                  }
                }
              }
              if (cfg_cls) env.get()->DeleteLocalRef(cfg_cls);
              env.get()->DeleteLocalRef(cfg);
            }
          }

          if (!android::ClearException(env.get()) && get_dm) {
            jobject dm = env.get()->CallObjectMethod(res, get_dm);
            if (!android::ClearException(env.get()) && dm) {
              jclass dm_cls = env.get()->GetObjectClass(dm);
              jfieldID f_density = dm_cls ? env.get()->GetFieldID(dm_cls, "density", "F") : nullptr;
              if (dm_cls) env.get()->DeleteLocalRef(dm_cls);
              if (!android::ClearException(env.get()) && f_density) {
                const jfloat d = env.get()->GetFloatField(dm, f_density);
                if (!android::ClearException(env.get()) && d > 0.0f) {
                  density = static_cast<double>(d);
                }
              }
              env.get()->DeleteLocalRef(dm);
            }
          }

          env.get()->DeleteLocalRef(res);
        }
      }
    }
  }

  out_data.snapshot.valid = true;
  out_data.snapshot.body_font = SystemFontInfo{"Roboto", 14.0 * font_scale, weight, false};
  out_data.snapshot.label_font = SystemFontInfo{"Roboto", 12.0 * font_scale, weight, false};
  out_data.snapshot.monospace_font = SystemFontInfo{"monospace", 14.0 * font_scale, weight, false};
  out_data.snapshot.text_scale_factor = font_scale;
  out_data.snapshot.display_scale_factor = density;

  detail::PopulateMobileControlSizing(out_data, out_data.snapshot.body_font.size, 48.0, 40.0);
  return true;
}

void SystemTypography::Impl::StartNativeListening() {
  if (!platform) {
    return;
  }
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (platform->config_token != 0) {
    return;
  }
  SystemTypography::Impl* self = this;
  platform->config_token = android::AddConfigurationChangedHandler(
      [self](JNIEnv*, jobject) { self->NotifyPlatformChanged(); });
}

void SystemTypography::Impl::StopNativeListening() {
  if (!platform) {
    return;
  }
  uint64_t token = 0;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    token = platform->config_token;
    platform->config_token = 0;
  }
  if (token != 0) {
    android::RemoveConfigurationChangedHandler(token);
  }
}

}  // namespace nativeapi
