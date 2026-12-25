#include "../../in_app_review.h"

#include <memory>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../in_app_review_utils.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {

std::string ResolveCurrentBundleName(napi_env env, napi_value context) {
  napi_value ability_info = nullptr;
  if (ohos::js::Property(env, context, "abilityInfo", ability_info)) {
    std::string bundle = ohos::js::StringProperty(env, ability_info, "bundleName");
    if (!bundle.empty()) {
      return bundle;
    }
  }
  napi_value app_info = nullptr;
  if (ohos::js::Property(env, context, "applicationInfo", app_info)) {
    std::string name = ohos::js::StringProperty(env, app_info, "name");
    if (!name.empty()) {
      return name;
    }
  }
  napi_value bundle_mgr = nullptr;
  napi_value bundle_info = nullptr;
  // GET_BUNDLE_INFO_WITH_APPLICATION = 1
  if (ohos::js::Module(env, "@ohos.bundle.bundleManager", bundle_mgr) &&
      ohos::js::Call(env, bundle_mgr, "getBundleInfoForSelfSync", {ohos::js::Number(env, 1)},
                     bundle_info)) {
    std::string name = ohos::js::StringProperty(env, bundle_info, "name");
    if (!name.empty()) {
      return name;
    }
  }
  return {};
}

bool LoadCommentManager(napi_env env, napi_value& comment_manager_out) {
  comment_manager_out = nullptr;
  napi_value kit_module = nullptr;
  if (ohos::js::Module(env, "@kit.AppGalleryKit", kit_module) && kit_module) {
    napi_value mgr = nullptr;
    if (ohos::js::Property(env, kit_module, "commentManager", mgr) && mgr) {
      napi_valuetype type = napi_undefined;
      if (napi_typeof(env, mgr, &type) == napi_ok &&
          (type == napi_object || type == napi_function)) {
        comment_manager_out = mgr;
        return true;
      }
    }
    // Some runtimes may expose showCommentDialog directly on the module.
    napi_value fn = nullptr;
    napi_valuetype fn_type = napi_undefined;
    if (ohos::js::Property(env, kit_module, "showCommentDialog", fn) &&
        napi_typeof(env, fn, &fn_type) == napi_ok && fn_type == napi_function) {
      comment_manager_out = kit_module;
      return true;
    }
  }
  napi_value legacy_module = nullptr;
  if (ohos::js::Module(env, "@hms.app.appgallery.commentManager", legacy_module) && legacy_module) {
    comment_manager_out = legacy_module;
    return true;
  }
  return false;
}

}  // namespace

class InAppReview::Impl {
 public:
  void RequestReview(std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    if (!ohos::IsInitialized()) {
      NATIVEAPI_LOG_WARN("InAppReview", "OpenHarmony runtime is not initialized");
      once->Resolve(false);
      return;
    }

    const bool posted = ohos::Post([once]() {
      const bool attached = ohos::WithContext([&](napi_env env, napi_value context) {
        napi_value comment_manager = nullptr;
        if (!LoadCommentManager(env, comment_manager)) {
          NATIVEAPI_LOG_WARN("InAppReview",
                             "Failed to load @kit.AppGalleryKit commentManager");
          once->Resolve(false);
          return;
        }

        napi_value promise = nullptr;
        if (!ohos::js::Call(env, comment_manager, "showCommentDialog", {context}, promise) ||
            !promise) {
          NATIVEAPI_LOG_WARN("InAppReview", "commentManager.showCommentDialog invocation failed");
          once->Resolve(false);
          return;
        }

        if (!ohos::js::IsPromise(env, promise)) {
          once->Resolve(true);
          return;
        }

        const bool bound = ohos::AttachPromiseCallbacks(
            env, promise,
            [once](napi_env, napi_value) { once->Resolve(true); },
            [once](napi_env cb_env, napi_value reason) {
              int32_t code = 0;
              (void)ohos::js::ErrorCode(cb_env, reason, code);
              const std::string msg = ohos::js::ErrorMessage(cb_env, reason);
              NATIVEAPI_LOG_WARN("InAppReview",
                                 "showCommentDialog rejected (" << code << "): " << msg);
              once->Resolve(false);
            },
            [once]() { once->Resolve(false); });
        if (!bound) {
          once->Resolve(false);
        }
      });
      if (!attached) {
        NATIVEAPI_LOG_WARN("InAppReview", "OpenHarmony UIAbilityContext is not attached");
        once->Resolve(false);
      }
    });

    if (!posted) {
      once->Resolve(false);
    }
  }

  void OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
    auto once = std::make_shared<detail::in_app_review::OnceCallback>(std::move(callback));
    if (!ohos::IsInitialized()) {
      NATIVEAPI_LOG_WARN("InAppReview", "OpenHarmony runtime is not initialized");
      once->Resolve(false);
      return;
    }

    const std::string trimmed = detail::in_app_review::TrimWhitespace(app_id);
    if (!trimmed.empty() && !detail::in_app_review::IsValidOhosStoreId(trimmed)) {
      NATIVEAPI_LOG_WARN("InAppReview", "Invalid OpenHarmony store identifier");
      once->Resolve(false);
      return;
    }

    const bool posted = ohos::Post([trimmed, once]() {
      const bool attached = ohos::WithContext([&](napi_env env, napi_value context) {
        const std::string bundle_id =
            trimmed.empty() ? ResolveCurrentBundleName(env, context) : trimmed;
        const std::string store_uri = detail::in_app_review::BuildOhosStoreListingUrl(bundle_id);
        if (store_uri.empty()) {
          NATIVEAPI_LOG_WARN("InAppReview",
                             "Unable to resolve valid OpenHarmony bundleName for AppGallery");
          once->Resolve(false);
          return;
        }

        napi_value want = nullptr;
        napi_value uri_val = ohos::js::CreateString(env, store_uri);
        if (!uri_val || napi_create_object(env, &want) != napi_ok ||
            napi_set_named_property(env, want, "uri", uri_val) != napi_ok) {
          ohos::js::ClearException(env);
          once->Resolve(false);
          return;
        }

        napi_value promise = nullptr;
        if (!ohos::js::Call(env, context, "startAbility", {want}, promise)) {
          NATIVEAPI_LOG_WARN("InAppReview", "UIAbilityContext.startAbility call failed");
          once->Resolve(false);
          return;
        }

        if (!promise || !ohos::js::IsPromise(env, promise)) {
          once->Resolve(true);
          return;
        }

        const bool bound = ohos::AttachPromiseCallbacks(
            env, promise,
            [once](napi_env, napi_value) { once->Resolve(true); },
            [once](napi_env cb_env, napi_value reason) {
              int32_t code = 0;
              (void)ohos::js::ErrorCode(cb_env, reason, code);
              const std::string msg = ohos::js::ErrorMessage(cb_env, reason);
              NATIVEAPI_LOG_WARN("InAppReview",
                                 "AppGallery startAbility rejected (" << code << "): " << msg);
              once->Resolve(false);
            },
            [once]() { once->Resolve(false); });
        if (!bound) {
          once->Resolve(false);
        }
      });
      if (!attached) {
        NATIVEAPI_LOG_WARN("InAppReview", "OpenHarmony UIAbilityContext is not attached");
        once->Resolve(false);
      }
    });

    if (!posted) {
      once->Resolve(false);
    }
  }
};

InAppReview::InAppReview() : pimpl_(std::make_unique<Impl>()) {}

InAppReview::~InAppReview() = default;

bool InAppReview::IsSupported() {
  return true;
}

void InAppReview::RequestReview(std::function<void(bool)> callback) {
  pimpl_->RequestReview(std::move(callback));
}

void InAppReview::OpenStoreListing(const std::string& app_id, std::function<void(bool)> callback) {
  pimpl_->OpenStoreListing(app_id, std::move(callback));
}

}  // namespace nativeapi
