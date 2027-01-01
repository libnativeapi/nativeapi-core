#include "../../system_typography_impl.h"
#include "../shared/system_typography_mobile_utils.h"
#include "display_ohos.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <algorithm>
#include <cmath>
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
  double weight_scale = 1.0;
  double display_scale = 1.0;

  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value config = nullptr;
    if (!ohos::js::Property(env, context, "config", config)) {
      return;
    }
    double fs = 0.0;
    if (ohos::js::DoubleProperty(env, config, "fontSizeScale", fs) && fs > 0.0) {
      font_scale = fs;
    }
    double ws = 0.0;
    if (ohos::js::DoubleProperty(env, config, "fontWeightScale", ws) && ws > 0.0) {
      weight_scale = ws;
    }
  });

  NativeDisplayManager_DisplayInfo* raw_primary = nullptr;
  if (OH_NativeDisplayManager_CreatePrimaryDisplay(&raw_primary) == DISPLAY_MANAGER_OK &&
      raw_primary) {
    ohos::DisplayInfo primary(raw_primary, OH_NativeDisplayManager_DestroyDisplay);
    display_scale = ohos::DisplayScale(*primary);
  }

  const int weight =
      std::clamp(static_cast<int>(std::lround(400.0 * weight_scale)), 100, 900);

  out_data.snapshot.valid = true;
  out_data.snapshot.body_font =
      SystemFontInfo{"HarmonyOS Sans", 16.0 * font_scale, weight, false};
  out_data.snapshot.label_font =
      SystemFontInfo{"HarmonyOS Sans", 14.0 * font_scale, weight, false};
  out_data.snapshot.monospace_font =
      SystemFontInfo{"monospace", 14.0 * font_scale, weight, false};
  out_data.snapshot.text_scale_factor = font_scale;
  out_data.snapshot.display_scale_factor = display_scale > 0.0 ? display_scale : 1.0;

  detail::PopulateMobileControlSizing(out_data, out_data.snapshot.body_font.size, 40.0, 36.0);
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
  platform->config_token = ohos::AddConfigurationUpdateHandler(
      [self](napi_env, napi_value) { self->NotifyPlatformChanged(); });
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
    ohos::RemoveConfigurationUpdateHandler(token);
  }
}

}  // namespace nativeapi
