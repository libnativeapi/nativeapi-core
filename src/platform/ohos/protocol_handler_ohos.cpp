#include <algorithm>
#include <cctype>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "../../foundation/log.h"
#include "../../protocol_handler_dispatch.h"
#include "../shared/protocol_link_utils.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

// OpenHarmony delivers inbound deep links and HTTPS App Linking URLs
// (domainVerify: true) through UIAbility.onCreate(want) (cold launch) and
// UIAbility.onNewWant(want) (warm activation) in want.uri.
//
// This module registers a Want handler with ohos::AddWantHandler() so both
// custom schemes and associated-domain HTTPS links are delivered into
// ProtocolHandlerDispatch (reusing GetInitialUrl() and the 32-entry early
// buffer queue). Register(scheme) queries bundleManager.getBundleInfoForSelfSync
// to check whether any ability in this bundle declares the scheme in
// skills[].uris.

namespace nativeapi::detail::protocol_platform {

namespace {

constexpr int32_t kFlagWithHapModule = 0x00000002;
constexpr int32_t kFlagWithAbility = 0x00000004;
constexpr int32_t kFlagWithSkill = 0x00000200;

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

bool HandleInboundWant(napi_env env, napi_value want, bool is_launch) {
  if (!env || !want)
    return false;

  const std::string trimmed = TrimUri(ohos::js::StringProperty(env, want, "uri"));
  if (!IsValidInboundUri(trimmed))
    return false;

  ProtocolHandlerDispatch::MarkHostAttached();
  ProtocolHandlerDispatch::DeliverFromRuntime(trimmed, is_launch);
  return true;
}

void RegisterProtocolWantHandlerOnce() {
  static std::once_flag once;
  std::call_once(once, [] {
    ohos::AddWantHandler([](napi_env env, napi_value want, bool is_launch) {
      return HandleInboundWant(env, want, is_launch);
    });
  });
}

const bool kOhosProtocolWantHandlerRegistered = [] {
  RegisterProtocolWantHandlerOnce();
  return true;
}();

bool SkillsContainScheme(napi_env env, napi_value skills, const std::string& normalized_scheme) {
  bool is_array = false;
  if (!skills || napi_is_array(env, skills, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return false;
  }

  uint32_t skill_count = 0;
  if (napi_get_array_length(env, skills, &skill_count) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }

  for (uint32_t i = 0; i < skill_count; ++i) {
    napi_value skill = nullptr;
    if (napi_get_element(env, skills, i, &skill) != napi_ok || !skill) {
      ohos::js::ClearException(env);
      continue;
    }

    napi_value uris = nullptr;
    bool uris_is_array = false;
    if (!ohos::js::Property(env, skill, "uris", uris) || !uris ||
        napi_is_array(env, uris, &uris_is_array) != napi_ok || !uris_is_array) {
      ohos::js::ClearException(env);
      continue;
    }

    uint32_t uri_count = 0;
    if (napi_get_array_length(env, uris, &uri_count) != napi_ok) {
      ohos::js::ClearException(env);
      continue;
    }

    for (uint32_t j = 0; j < uri_count; ++j) {
      napi_value uri = nullptr;
      if (napi_get_element(env, uris, j, &uri) != napi_ok || !uri) {
        ohos::js::ClearException(env);
        continue;
      }
      const std::string declared = ToLowerAscii(TrimUri(ohos::js::StringProperty(env, uri, "scheme")));
      if (!declared.empty() && declared == normalized_scheme) {
        return true;
      }
    }
  }
  return false;
}

bool AbilitiesContainScheme(napi_env env,
                            napi_value abilities,
                            const std::string& normalized_scheme) {
  bool is_array = false;
  if (!abilities || napi_is_array(env, abilities, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return false;
  }

  uint32_t ability_count = 0;
  if (napi_get_array_length(env, abilities, &ability_count) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }

  for (uint32_t i = 0; i < ability_count; ++i) {
    napi_value ability = nullptr;
    if (napi_get_element(env, abilities, i, &ability) != napi_ok || !ability) {
      ohos::js::ClearException(env);
      continue;
    }
    napi_value skills = nullptr;
    if (ohos::js::Property(env, ability, "skills", skills) &&
        SkillsContainScheme(env, skills, normalized_scheme)) {
      return true;
    }
  }
  return false;
}

int32_t ResolveBundleInfoFlags(napi_env env, napi_value bundle_manager) {
  int32_t with_hap = kFlagWithHapModule;
  int32_t with_ability = kFlagWithAbility;
  int32_t with_skill = kFlagWithSkill;
  napi_value flag_enum = nullptr;
  if (ohos::js::Property(env, bundle_manager, "BundleFlag", flag_enum) && flag_enum) {
    (void)ohos::js::Int32Property(env, flag_enum, "GET_BUNDLE_INFO_WITH_HAP_MODULE", with_hap);
    (void)ohos::js::Int32Property(env, flag_enum, "GET_BUNDLE_INFO_WITH_ABILITY", with_ability);
    (void)ohos::js::Int32Property(env, flag_enum, "GET_BUNDLE_INFO_WITH_SKILL", with_skill);
  }
  return with_hap | with_ability | with_skill;
}

bool HasDeclaredSkillScheme(napi_env env, const std::string& normalized_scheme) {
  napi_value bundle_manager = nullptr;
  if (!ohos::js::Module(env, "@ohos.bundle.bundleManager", bundle_manager) || !bundle_manager) {
    return false;
  }

  const int32_t flags = ResolveBundleInfoFlags(env, bundle_manager);
  napi_value bundle_info = nullptr;
  if (!ohos::js::Call(env, bundle_manager, "getBundleInfoForSelfSync",
                      {ohos::js::Number(env, static_cast<double>(flags))}, bundle_info) ||
      !bundle_info) {
    NATIVEAPI_LOG_WARN("ProtocolHandler",
                       "bundleManager.getBundleInfoForSelfSync failed while checking scheme: "
                           << normalized_scheme);
    return false;
  }

  napi_value hap_modules = nullptr;
  bool is_array = false;
  if (ohos::js::Property(env, bundle_info, "hapModulesInfo", hap_modules) && hap_modules &&
      napi_is_array(env, hap_modules, &is_array) == napi_ok && is_array) {
    uint32_t module_count = 0;
    if (napi_get_array_length(env, hap_modules, &module_count) == napi_ok) {
      for (uint32_t i = 0; i < module_count; ++i) {
        napi_value hap_module = nullptr;
        if (napi_get_element(env, hap_modules, i, &hap_module) != napi_ok || !hap_module) {
          ohos::js::ClearException(env);
          continue;
        }
        napi_value abilities = nullptr;
        if (ohos::js::Property(env, hap_module, "abilitiesInfo", abilities) &&
            AbilitiesContainScheme(env, abilities, normalized_scheme)) {
          return true;
        }
        napi_value extensions = nullptr;
        if (ohos::js::Property(env, hap_module, "extensionAbilitiesInfo", extensions) &&
            AbilitiesContainScheme(env, extensions, normalized_scheme)) {
          return true;
        }
      }
    } else {
      ohos::js::ClearException(env);
    }
  } else {
    ohos::js::ClearException(env);
  }

  // Fallback for flattened BundleInfo objects that expose skills directly.
  napi_value top_skills = nullptr;
  if (ohos::js::Property(env, bundle_info, "skills", top_skills) &&
      SkillsContainScheme(env, top_skills, normalized_scheme)) {
    return true;
  }

  return false;
}

}  // namespace

bool IsSupported() {
  (void)kOhosProtocolWantHandlerRegistered;
  return ProtocolHandlerDispatch::IsHostAttached() || ohos::IsInitialized();
}

void StartCapture() {
  RegisterProtocolWantHandlerOnce();
}

bool Register(const std::string& scheme) {
  bool declared = false;
  ohos::WithEnvironment([&](napi_env env) {
    declared = HasDeclaredSkillScheme(env, scheme);
  });
  return declared;
}

std::optional<std::string> ReadLaunchUrl() {
  return std::nullopt;
}

}  // namespace nativeapi::detail::protocol_platform
