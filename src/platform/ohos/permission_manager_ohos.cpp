#include <napi/native_api.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../foundation/log.h"
#include "../../permission_manager.h"
#include "../../permission_manager_internal.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

constexpr int32_t kBundleFlagGetWithApplication = 0x00000001;
constexpr int32_t kOhosPermissionGranted = 0;

napi_value CreateStringArray(napi_env env, const std::vector<std::string>& values) {
  napi_value arr = nullptr;
  if (napi_create_array_with_length(env, values.size(), &arr) != napi_ok || !arr) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  for (size_t i = 0; i < values.size(); ++i) {
    napi_value item = ohos::js::CreateString(env, values[i]);
    if (!item || napi_set_element(env, arr, static_cast<uint32_t>(i), item) != napi_ok) {
      ohos::js::ClearException(env);
      return nullptr;
    }
  }
  return arr;
}

bool ReadInt32ArrayProperty(napi_env env,
                            napi_value obj,
                            const char* name,
                            std::vector<int32_t>& out) {
  out.clear();
  napi_value arr = nullptr;
  if (!ohos::js::Property(env, obj, name, arr) || !arr) {
    return false;
  }
  bool is_array = false;
  if (napi_is_array(env, arr, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return false;
  }
  uint32_t len = 0;
  if (napi_get_array_length(env, arr, &len) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  out.reserve(len);
  for (uint32_t i = 0; i < len; ++i) {
    napi_value elem = nullptr;
    int32_t val = -1;
    if (napi_get_element(env, arr, i, &elem) == napi_ok && elem &&
        napi_get_value_int32(env, elem, &val) == napi_ok) {
      out.push_back(val);
    } else {
      ohos::js::ClearException(env);
      out.push_back(-1);
    }
  }
  return true;
}

bool ReadBoolArrayProperty(napi_env env,
                           napi_value obj,
                           const char* name,
                           std::vector<bool>& out) {
  out.clear();
  napi_value arr = nullptr;
  if (!ohos::js::Property(env, obj, name, arr) || !arr) {
    return false;
  }
  bool is_array = false;
  if (napi_is_array(env, arr, &is_array) != napi_ok || !is_array) {
    ohos::js::ClearException(env);
    return false;
  }
  uint32_t len = 0;
  if (napi_get_array_length(env, arr, &len) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  out.reserve(len);
  for (uint32_t i = 0; i < len; ++i) {
    napi_value elem = nullptr;
    bool val = false;
    if (napi_get_element(env, arr, i, &elem) == napi_ok && elem &&
        napi_get_value_bool(env, elem, &val) == napi_ok) {
      out.push_back(val);
    } else {
      ohos::js::ClearException(env);
      out.push_back(false);
    }
  }
  return true;
}

bool CreateAtManager(napi_env env, napi_value& out_manager) {
  napi_value module = nullptr;
  if (!ohos::js::Module(env, "@ohos.abilityAccessCtrl", module) || !module) {
    return false;
  }
  return ohos::js::Call(env, module, "createAtManager", {}, out_manager) && out_manager != nullptr;
}

bool QueryAccessTokenId(napi_env env, uint32_t& out_token_id) {
  napi_value bundle_mgr = nullptr;
  napi_value bundle_info = nullptr;
  napi_value app_info = nullptr;
  napi_value token_val = nullptr;
  if (!ohos::js::Module(env, "@ohos.bundle.bundleManager", bundle_mgr) ||
      !ohos::js::Call(env, bundle_mgr, "getBundleInfoForSelfSync",
                      {ohos::js::Number(env, kBundleFlagGetWithApplication)}, bundle_info) ||
      !ohos::js::Property(env, bundle_info, "appInfo", app_info) ||
      !ohos::js::Property(env, app_info, "accessTokenId", token_val)) {
    return false;
  }
  uint32_t token = 0;
  if (napi_get_value_uint32(env, token_val, &token) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  out_token_id = token;
  return true;
}

bool CheckAtPermissionSync(napi_env env,
                           napi_value at_manager,
                           uint32_t token_id,
                           const std::string& perm) {
  napi_value token_arg = nullptr;
  if (napi_create_uint32(env, token_id, &token_arg) != napi_ok || !token_arg) {
    ohos::js::ClearException(env);
    return false;
  }
  napi_value perm_arg = ohos::js::CreateString(env, perm);
  if (!perm_arg) {
    return false;
  }
  napi_value result = nullptr;
  if (!ohos::js::Call(env, at_manager, "checkAccessTokenSync", {token_arg, perm_arg}, result) ||
      !result) {
    return false;
  }
  int32_t grant = -1;
  if (napi_get_value_int32(env, result, &grant) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return grant == kOhosPermissionGranted;
}

bool QueryNotificationEnabledSync(napi_env env, bool& out_enabled) {
  napi_value module = nullptr;
  napi_value result = nullptr;
  if (!ohos::js::Module(env, "@ohos.notificationManager", module) ||
      !ohos::js::Call(env, module, "isNotificationEnabledSync", {}, result) || !result) {
    return false;
  }
  bool enabled = false;
  if (napi_get_value_bool(env, result, &enabled) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  out_enabled = enabled;
  return true;
}

bool SetNamedString(napi_env env, napi_value obj, const char* key, const std::string& value) {
  napi_value str = ohos::js::CreateString(env, value);
  if (!str || napi_set_named_property(env, obj, key, str) != napi_ok) {
    ohos::js::ClearException(env);
    return false;
  }
  return true;
}

void OpenSystemSettingsAbility(napi_env env,
                               napi_value context,
                               detail::OncePermissionCallback<bool> once) {
  std::string bundle_name;
  napi_value ability_info = nullptr;
  if (ohos::js::Property(env, context, "abilityInfo", ability_info)) {
    bundle_name = ohos::js::StringProperty(env, ability_info, "bundleName");
  }

  napi_value want = nullptr;
  napi_value params = nullptr;
  if (napi_create_object(env, &want) != napi_ok || napi_create_object(env, &params) != napi_ok) {
    ohos::js::ClearException(env);
    once.Complete(false);
    return;
  }

  bool ok = SetNamedString(env, want, "bundleName", "com.huawei.hmos.settings") &&
            SetNamedString(env, want, "abilityName", "com.huawei.hmos.settings.MainAbility") &&
            SetNamedString(env, want, "uri", "application_info_entry");
  if (ok && !bundle_name.empty()) {
    ok = SetNamedString(env, params, "pushParams", bundle_name) &&
         napi_set_named_property(env, want, "parameters", params) == napi_ok;
  }
  if (!ok) {
    ohos::js::ClearException(env);
    once.Complete(false);
    return;
  }

  napi_value promise = nullptr;
  if (!ohos::js::Call(env, context, "startAbility", {want}, promise) || !promise) {
    once.Complete(false);
    return;
  }

  if (ohos::js::IsPromise(env, promise)) {
    const bool attached = ohos::AttachPromiseCallbacks(
        env, promise,
        [once](napi_env, napi_value) { once.Complete(true); },
        [once](napi_env err_env, napi_value err) {
          NATIVEAPI_LOG_WARN("PermissionManager",
                             "OHOS startAbility settings failed: "
                                 << ohos::js::ErrorMessage(err_env, err));
          once.Complete(false);
        },
        [once]() { once.Complete(false); });
    if (!attached) {
      once.Complete(false);
    }
  } else {
    once.Complete(true);
  }
}

}  // namespace

class PermissionManager::Impl {
 public:
  std::mutex mutex;
  uint64_t cached_token_generation = 0;
  uint32_t cached_token_id = 0;
  bool notifications_requested = false;
  std::unordered_set<std::string> permanently_denied_perms;
  std::unordered_set<std::string> denied_perms;

  bool GetAccessTokenId(napi_env env, uint32_t& out_token_id) {
    const uint64_t gen = ohos::EnvironmentGeneration();
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (gen != 0 && cached_token_generation == gen && cached_token_id != 0) {
        out_token_id = cached_token_id;
        return true;
      }
    }
    uint32_t token = 0;
    if (!QueryAccessTokenId(env, token)) {
      return false;
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      cached_token_generation = gen;
      cached_token_id = token;
    }
    out_token_id = token;
    return true;
  }

  void RecordRequestOutcome(const std::vector<std::string>& perms,
                            const std::vector<int32_t>& auth_results,
                            const std::vector<bool>& dialog_shown,
                            bool has_dialog_shown) {
    std::lock_guard<std::mutex> lock(mutex);
    for (size_t i = 0; i < perms.size() && i < auth_results.size(); ++i) {
      if (auth_results[i] == kOhosPermissionGranted) {
        permanently_denied_perms.erase(perms[i]);
        denied_perms.erase(perms[i]);
      } else if (auth_results[i] != 2) {
        denied_perms.insert(perms[i]);
        if (has_dialog_shown && i < dialog_shown.size() && !dialog_shown[i]) {
          permanently_denied_perms.insert(perms[i]);
        }
      }
    }
  }

  std::vector<std::string> SnapshotPermanentlyDenied() {
    std::lock_guard<std::mutex> lock(mutex);
    return std::vector<std::string>(permanently_denied_perms.begin(),
                                    permanently_denied_perms.end());
  }

  void ClearGrantedFromPermanentlyDenied(const std::vector<std::string>& perms,
                                         const std::vector<int32_t>& grant_results) {
    std::lock_guard<std::mutex> lock(mutex);
    for (size_t i = 0; i < perms.size() && i < grant_results.size(); ++i) {
      if (grant_results[i] == kOhosPermissionGranted) {
        permanently_denied_perms.erase(perms[i]);
        denied_perms.erase(perms[i]);
      }
    }
  }

  PermissionStatus CheckSpecStatusOnUi(napi_env env, Permission permission) {
    const auto spec = detail::MapOhosPermission(permission);
    if (spec.use_notification_kit) {
      bool enabled = false;
      if (!QueryNotificationEnabledSync(env, enabled)) {
        return PermissionStatus::Restricted;
      }
      if (enabled) {
        return PermissionStatus::Granted;
      }
      std::lock_guard<std::mutex> lock(mutex);
      return notifications_requested ? PermissionStatus::PermanentlyDenied
                                     : PermissionStatus::NotDetermined;
    }
    if (spec.permissions.empty()) {
      return PermissionStatus::NotDetermined;
    }

    uint32_t token_id = 0;
    napi_value at_manager = nullptr;
    if (!GetAccessTokenId(env, token_id) || !CreateAtManager(env, at_manager)) {
      return PermissionStatus::Restricted;
    }

    bool all_granted = true;
    bool any_perm_denied = false;
    bool any_denied = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (const auto& perm : spec.permissions) {
        if (!CheckAtPermissionSync(env, at_manager, token_id, perm)) {
          all_granted = false;
          if (permanently_denied_perms.find(perm) != permanently_denied_perms.end()) {
            any_perm_denied = true;
          } else if (denied_perms.find(perm) != denied_perms.end()) {
            any_denied = true;
          }
        } else {
          permanently_denied_perms.erase(perm);
          denied_perms.erase(perm);
        }
      }
    }

    if (all_granted) {
      return PermissionStatus::Granted;
    }
    if (any_perm_denied) {
      return PermissionStatus::PermanentlyDenied;
    }
    if (any_denied) {
      return PermissionStatus::Denied;
    }
    return PermissionStatus::NotDetermined;
  }

  void RequestNotificationOnUi(napi_env env,
                               napi_value context,
                               detail::OncePermissionCallback<PermissionResult> once) {
    bool enabled = false;
    if (QueryNotificationEnabledSync(env, enabled) && enabled) {
      once.Complete(PermissionResult{Permission::Notifications, PermissionStatus::Granted, {}});
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      notifications_requested = true;
    }
    napi_value module = nullptr;
    napi_value promise = nullptr;
    if (!ohos::js::Module(env, "@ohos.notificationManager", module) ||
        !ohos::js::Call(env, module, "requestEnableNotification", {context}, promise) || !promise) {
      once.Complete(PermissionResult{Permission::Notifications, PermissionStatus::Restricted,
                                     "OHOS notificationManager.requestEnableNotification unavailable"});
      return;
    }
    if (!ohos::js::IsPromise(env, promise)) {
      bool now_enabled = false;
      QueryNotificationEnabledSync(env, now_enabled);
      once.Complete(PermissionResult{
          Permission::Notifications,
          now_enabled ? PermissionStatus::Granted : PermissionStatus::PermanentlyDenied,
          {}});
      return;
    }

    const bool attached = ohos::AttachPromiseCallbacks(
        env, promise,
        [once](napi_env, napi_value) {
          once.Complete(PermissionResult{Permission::Notifications, PermissionStatus::Granted, {}});
        },
        [once](napi_env err_env, napi_value err) {
          int32_t code = 0;
          ohos::js::ErrorCode(err_env, err, code);
          std::string msg = ohos::js::ErrorMessage(err_env, err);
          if (msg.empty() && code != 0) {
            msg = "OHOS notification permission error (" + std::to_string(code) + ")";
          }
          // 1600004 = user denied notification enablement.
          PermissionStatus status = (code == 1600004) ? PermissionStatus::PermanentlyDenied
                                                      : PermissionStatus::Denied;
          once.Complete(PermissionResult{Permission::Notifications, status, std::move(msg)});
        },
        [once]() {
          once.Complete(PermissionResult{Permission::Notifications, PermissionStatus::Restricted,
                                         "OHOS UIAbility context was detached"});
        });
    if (!attached) {
      once.Complete(PermissionResult{Permission::Notifications, PermissionStatus::Restricted,
                                     "Failed to attach OHOS notification permission Promise"});
    }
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
    case Permission::PasteboardRead:
      return true;
    case Permission::Reminders:
    case Permission::Unknown:
      return false;
  }
  return false;
}

PermissionStatus PermissionManager::GetStatus(Permission permission) const {
  if (!IsPermissionSupported(permission)) {
    return PermissionStatus::NotDetermined;
  }
  if (!ohos::IsInitialized()) {
    return PermissionStatus::Restricted;
  }
  PermissionStatus result = PermissionStatus::Restricted;
  ohos::WithEnvironment([&](napi_env env) { result = pimpl_->CheckSpecStatusOnUi(env, permission); });
  return result;
}

bool PermissionManager::IsRationaleRecommended(Permission /*permission*/) const {
  return false;
}

void PermissionManager::Request(Permission permission,
                                std::function<void(const PermissionResult&)> callback) {
  detail::OncePermissionCallback<PermissionResult> once(std::move(callback));

  if (!IsPermissionSupported(permission)) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "Permission is not supported on OpenHarmony"});
    return;
  }

  if (!ohos::IsInitialized()) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "OHOS runtime is not initialized"});
    return;
  }

  const bool posted = ohos::Post([this, permission, once]() {
    const bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      const auto spec = detail::MapOhosPermission(permission);
      if (spec.use_notification_kit) {
        pimpl_->RequestNotificationOnUi(env, context, once);
        return;
      }
      if (spec.permissions.empty()) {
        once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                       "Permission has no OpenHarmony mapping"});
        return;
      }

      if (pimpl_->CheckSpecStatusOnUi(env, permission) == PermissionStatus::Granted) {
        once.Complete(PermissionResult{permission, PermissionStatus::Granted, {}});
        return;
      }

      napi_value at_manager = nullptr;
      napi_value perms_array = CreateStringArray(env, spec.permissions);
      napi_value promise = nullptr;
      if (!CreateAtManager(env, at_manager) || !perms_array ||
          !ohos::js::Call(env, at_manager, "requestPermissionsFromUser", {context, perms_array},
                          promise) ||
          !promise || !ohos::js::IsPromise(env, promise)) {
        once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                       "OHOS atManager.requestPermissionsFromUser failed"});
        return;
      }

      const auto req_perms = spec.permissions;
      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [this, permission, req_perms, once](napi_env res_env, napi_value res_val) {
            std::vector<int32_t> auth_results;
            std::vector<bool> dialog_shown;
            ReadInt32ArrayProperty(res_env, res_val, "authResults", auth_results);
            const bool has_dialog_shown =
                ReadBoolArrayProperty(res_env, res_val, "dialogShownResults", dialog_shown);
            pimpl_->RecordRequestOutcome(req_perms, auth_results, dialog_shown, has_dialog_shown);
            const PermissionStatus status =
                detail::ResolveOhosRequestStatus(auth_results, dialog_shown, has_dialog_shown);
            once.Complete(PermissionResult{permission, status, {}});
          },
          [permission, once](napi_env err_env, napi_value err) {
            std::string msg = ohos::js::ErrorMessage(err_env, err);
            if (msg.empty()) {
              int32_t code = 0;
              if (ohos::js::ErrorCode(err_env, err, code)) {
                msg = "OHOS permission request rejected (" + std::to_string(code) + ")";
              } else {
                msg = "OHOS permission request rejected";
              }
            }
            once.Complete(
                PermissionResult{permission, PermissionStatus::Restricted, std::move(msg)});
          },
          [permission, once]() {
            once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                           "OHOS UIAbility context was detached"});
          });
      if (!attached) {
        once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                       "Failed to attach OHOS permission Promise callbacks"});
      }
    });
    if (!ran) {
      once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                     "OHOS UIAbilityContext is not attached"});
    }
  });
  if (!posted) {
    once.Complete(PermissionResult{permission, PermissionStatus::Restricted,
                                   "Failed to dispatch permission request to OHOS UI thread"});
  }
}

void PermissionManager::RequestMultiple(
    const std::vector<PermissionRequestItem>& items,
    std::function<void(std::shared_ptr<PermissionBatchResult>)> callback) {
  detail::OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> once(std::move(callback));
  if (items.empty()) {
    once.Complete(detail::PermissionBatchAccess::Create({}, {}, {}));
    return;
  }

  if (!ohos::IsInitialized()) {
    once.Complete(detail::BuildBatchResultFromItems(
        items, [](Permission) { return PermissionStatus::Restricted; },
        "OHOS runtime is not initialized"));
    return;
  }

  const bool posted = ohos::Post([this, items, once]() {
    const bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      struct BatchCtx {
        std::vector<PermissionRequestItem> items;
        std::unordered_map<int, PermissionStatus> resolved;
        std::vector<std::string> at_perm_strings;
        std::unordered_map<int, std::vector<std::string>> perm_to_strings;
        bool wants_notifications = false;
        std::string first_error;
        detail::OncePermissionCallback<std::shared_ptr<PermissionBatchResult>> done;
      };

      auto ctx = std::make_shared<BatchCtx>(BatchCtx{items, {}, {}, {}, false, {}, once});
      std::unordered_set<std::string> seen_strings;

      for (const auto& item : items) {
        const int key = static_cast<int>(item.permission);
        if (ctx->resolved.find(key) != ctx->resolved.end()) {
          continue;
        }
        if (!IsPermissionSupported(item.permission)) {
          ctx->resolved[key] = PermissionStatus::Restricted;
          continue;
        }
        const auto spec = detail::MapOhosPermission(item.permission);
        if (spec.use_notification_kit) {
          ctx->wants_notifications = true;
          ctx->resolved[key] = PermissionStatus::NotDetermined;
        } else {
          ctx->perm_to_strings[key] = spec.permissions;
          ctx->resolved[key] = PermissionStatus::NotDetermined;
          for (const auto& s : spec.permissions) {
            if (seen_strings.insert(s).second) {
              ctx->at_perm_strings.push_back(s);
            }
          }
        }
      }

      auto finish_batch = [ctx]() {
        auto batch = detail::BuildBatchResultFromItems(
            ctx->items,
            [ctx](Permission p) {
              auto it = ctx->resolved.find(static_cast<int>(p));
              return it != ctx->resolved.end() ? it->second : PermissionStatus::NotDetermined;
            },
            ctx->first_error);
        ctx->done.Complete(std::move(batch));
      };

      auto run_notifications_step = [this, ctx, finish_batch]() {
        if (!ctx->wants_notifications) {
          finish_batch();
          return;
        }
        Request(Permission::Notifications, [ctx, finish_batch](const PermissionResult& res) {
          ctx->resolved[static_cast<int>(Permission::Notifications)] = res.status;
          if (ctx->first_error.empty() && !res.error_message.empty()) {
            ctx->first_error = res.error_message;
          }
          finish_batch();
        });
      };

      if (ctx->at_perm_strings.empty()) {
        run_notifications_step();
        return;
      }

      napi_value at_manager = nullptr;
      napi_value perms_array = CreateStringArray(env, ctx->at_perm_strings);
      napi_value promise = nullptr;
      if (!CreateAtManager(env, at_manager) || !perms_array ||
          !ohos::js::Call(env, at_manager, "requestPermissionsFromUser", {context, perms_array},
                          promise) ||
          !promise || !ohos::js::IsPromise(env, promise)) {
        if (ctx->first_error.empty()) {
          ctx->first_error = "OHOS atManager.requestPermissionsFromUser failed";
        }
        for (const auto& kv : ctx->perm_to_strings) {
          ctx->resolved[kv.first] = PermissionStatus::Restricted;
        }
        run_notifications_step();
        return;
      }

      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [this, ctx, run_notifications_step](napi_env res_env, napi_value res_val) {
            std::vector<int32_t> auth_results;
            std::vector<bool> dialog_shown;
            ReadInt32ArrayProperty(res_env, res_val, "authResults", auth_results);
            const bool has_dialog_shown =
                ReadBoolArrayProperty(res_env, res_val, "dialogShownResults", dialog_shown);
            pimpl_->RecordRequestOutcome(ctx->at_perm_strings, auth_results, dialog_shown,
                                         has_dialog_shown);

            std::unordered_map<std::string, size_t> index_by_perm;
            for (size_t i = 0; i < ctx->at_perm_strings.size(); ++i) {
              index_by_perm[ctx->at_perm_strings[i]] = i;
            }
            for (const auto& kv : ctx->perm_to_strings) {
              std::vector<int32_t> sub_auth;
              std::vector<bool> sub_dialog;
              for (const auto& p_str : kv.second) {
                auto it = index_by_perm.find(p_str);
                if (it != index_by_perm.end() && it->second < auth_results.size()) {
                  sub_auth.push_back(auth_results[it->second]);
                  if (has_dialog_shown && it->second < dialog_shown.size()) {
                    sub_dialog.push_back(dialog_shown[it->second]);
                  }
                }
              }
              ctx->resolved[kv.first] =
                  detail::ResolveOhosRequestStatus(sub_auth, sub_dialog, has_dialog_shown);
            }
            run_notifications_step();
          },
          [ctx, run_notifications_step](napi_env err_env, napi_value err) {
            if (ctx->first_error.empty()) {
              ctx->first_error = ohos::js::ErrorMessage(err_env, err);
              if (ctx->first_error.empty()) {
                ctx->first_error = "OHOS batch permission request rejected";
              }
            }
            for (const auto& kv : ctx->perm_to_strings) {
              ctx->resolved[kv.first] = PermissionStatus::Restricted;
            }
            run_notifications_step();
          },
          [ctx]() {
            if (ctx->first_error.empty()) {
              ctx->first_error = "OHOS UIAbility context was detached";
            }
            for (auto& kv : ctx->resolved) {
              kv.second = PermissionStatus::Restricted;
            }
            auto batch = detail::BuildBatchResultFromItems(
                ctx->items,
                [ctx](Permission p) {
                  auto it = ctx->resolved.find(static_cast<int>(p));
                  return it != ctx->resolved.end() ? it->second : PermissionStatus::Restricted;
                },
                ctx->first_error);
            ctx->done.Complete(std::move(batch));
          });
      if (!attached) {
        if (ctx->first_error.empty()) {
          ctx->first_error = "Failed to attach OHOS batch permission Promise";
        }
        for (const auto& kv : ctx->perm_to_strings) {
          ctx->resolved[kv.first] = PermissionStatus::Restricted;
        }
        run_notifications_step();
      }
    });

    if (!ran) {
      once.Complete(detail::BuildBatchResultFromItems(
          items, [](Permission) { return PermissionStatus::Restricted; },
          "OHOS UIAbilityContext is not attached"));
    }
  });

  if (!posted) {
    once.Complete(detail::BuildBatchResultFromItems(
        items, [](Permission) { return PermissionStatus::Restricted; },
        "Failed to dispatch batch permission request to OHOS UI thread"));
  }
}

void PermissionManager::OpenAppSettingsAsync(std::function<void(bool)> callback) {
  detail::OncePermissionCallback<bool> once(std::move(callback));
  if (!ohos::IsInitialized()) {
    once.Complete(false);
    return;
  }

  const bool posted = ohos::Post([this, once]() {
    const bool ran = ohos::WithContext([&](napi_env env, napi_value context) {
      const auto denied = pimpl_->SnapshotPermanentlyDenied();
      if (!denied.empty()) {
        napi_value at_manager = nullptr;
        napi_value req_fn = nullptr;
        napi_valuetype fn_type = napi_undefined;
        if (CreateAtManager(env, at_manager) &&
            ohos::js::Property(env, at_manager, "requestPermissionOnSetting", req_fn) &&
            napi_typeof(env, req_fn, &fn_type) == napi_ok && fn_type == napi_function) {
          napi_value perms_array = CreateStringArray(env, denied);
          napi_value promise = nullptr;
          if (perms_array &&
              ohos::js::Call(env, at_manager, "requestPermissionOnSetting",
                             {context, perms_array}, promise) &&
              promise && ohos::js::IsPromise(env, promise)) {
            const bool attached = ohos::AttachPromiseCallbacks(
                env, promise,
                [this, denied, once](napi_env res_env, napi_value res_arr) {
                  std::vector<int32_t> grants;
                  bool is_array = false;
                  if (napi_is_array(res_env, res_arr, &is_array) == napi_ok && is_array) {
                    uint32_t len = 0;
                    if (napi_get_array_length(res_env, res_arr, &len) == napi_ok) {
                      for (uint32_t i = 0; i < len; ++i) {
                        napi_value elem = nullptr;
                        int32_t val = -1;
                        if (napi_get_element(res_env, res_arr, i, &elem) == napi_ok && elem &&
                            napi_get_value_int32(res_env, elem, &val) == napi_ok) {
                          grants.push_back(val);
                        } else {
                          ohos::js::ClearException(res_env);
                          grants.push_back(-1);
                        }
                      }
                    }
                  }
                  pimpl_->ClearGrantedFromPermanentlyDenied(denied, grants);
                  once.Complete(true);
                },
                [once](napi_env err_env, napi_value err) {
                  NATIVEAPI_LOG_WARN("PermissionManager",
                                     "requestPermissionOnSetting rejected, falling back to Settings: "
                                         << ohos::js::ErrorMessage(err_env, err));
                  if (!ohos::WithContext([&](napi_env ctx_env, napi_value ctx_val) {
                        OpenSystemSettingsAbility(ctx_env, ctx_val, once);
                      })) {
                    once.Complete(false);
                  }
                },
                [once]() { once.Complete(false); });
            if (attached) {
              return;
            }
          }
        }
      }

      OpenSystemSettingsAbility(env, context, once);
    });
    if (!ran) {
      once.Complete(false);
    }
  });
  if (!posted) {
    once.Complete(false);
  }
}

}  // namespace nativeapi
