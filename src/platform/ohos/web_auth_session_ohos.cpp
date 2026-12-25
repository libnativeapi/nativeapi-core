#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../../web_auth_session_dispatch.h"
#include "../shared/web_auth_session_utils.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

// OpenHarmony WebAuthSession implementation:
// - Launches the system browser via uiAbilityContext.openLink(auth_url, { appLinkingOnly: false })
//   (falling back to startAbility with ohos.want.action.viewData if openLink is unavailable).
// - Registers a priority Want handler at the very front of ohos::HandleAbilityWant() so
//   matching OAuth callback URIs (custom scheme or HTTPS host+path) are consumed without
//   propagating to ProtocolHandler.
// - Observes UIAbility lifecycle (onBackground -> onForeground) and arms a 150ms grace
//   timer upon returning to foreground; if no matching Want arrives, deterministically
//   settles WebAuthStatus::UserCanceled.

namespace nativeapi::detail::web_auth_platform {
namespace {

constexpr int32_t kAbilityForeground = 1;
constexpr int32_t kAbilityBackground = 2;
constexpr int32_t kAbilityDestroy = 3;

struct OhosSessionContext {
  WebAuthCallbackTarget target;
  std::shared_ptr<WebAuthActiveRun> run;
  uint64_t want_token = 0;
  uint64_t lifecycle_token = 0;
  uint64_t cleanup_token = 0;
  std::atomic<bool> browser_launched{false};
  std::atomic<bool> saw_background{false};
  std::atomic<bool> cleaned{false};
  WebAuthCancelableGraceTimer foreground_timer;
};

void CleanupOhosSession(const std::shared_ptr<OhosSessionContext>& ctx) {
  if (!ctx || ctx->cleaned.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  ctx->foreground_timer.Cancel();
  if (ctx->want_token != 0) {
    ohos::UnregisterWantHandler(ctx->want_token);
    ctx->want_token = 0;
  }
  if (ctx->lifecycle_token != 0) {
    ohos::RemoveAbilityLifecycleObserver(ctx->lifecycle_token);
    ctx->lifecycle_token = 0;
  }
  if (ctx->cleanup_token != 0) {
    ohos::RemoveEnvironmentCleanup(ctx->cleanup_token);
    ctx->cleanup_token = 0;
  }
}

bool HasFunctionProperty(napi_env env, napi_value object, const char* name, napi_value& out) {
  napi_valuetype type = napi_undefined;
  if (!ohos::js::Property(env, object, name, out) || !out ||
      napi_typeof(env, out, &type) != napi_ok || type != napi_function) {
    ohos::js::ClearException(env);
    out = nullptr;
    return false;
  }
  return true;
}

napi_value CreateText(napi_env env, const std::string& text) {
  napi_value value = nullptr;
  napi_create_string_utf8(env, text.data(), text.size(), &value);
  return value;
}

std::string FormatOhosError(napi_env env, napi_value value) {
  if (!env || !value) {
    return "OpenHarmony openLink failed.";
  }
  std::string message = ohos::js::ErrorMessage(env, value);
  return message.empty() ? "OpenHarmony openLink failed." : message;
}

}  // namespace

bool IsSupported() {
  bool supported = false;
  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value method = nullptr;
    supported = HasFunctionProperty(env, context, "openLink", method) ||
                HasFunctionProperty(env, context, "startAbility", method);
  });
  return supported;
}

bool IsEphemeralSupported() {
  return false;
}

bool Start(const WebAuthStartRequest& request,
           std::shared_ptr<WebAuthActiveRun> run,
           WebAuthResult& sync_failure_result) {
  if (!ohos::IsInitialized()) {
    sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
    sync_failure_result.error_message = "OpenHarmony UI host runtime is not initialized.";
    return false;
  }

  auto ctx = std::make_shared<OhosSessionContext>();
  ctx->target = request.callback_target;
  ctx->run = run;

  bool launched = false;
  const bool attached = ohos::WithContext([&](napi_env env, napi_value context) {
    // Register priority Want handler at the front of HandleAbilityWant so OAuth
    // redirects are intercepted before ProtocolHandler.
    ctx->want_token = ohos::PrependWantHandler(
        [ctx](napi_env want_env, napi_value want, bool) -> bool {
          if (ctx->run->IsSettled() || !want_env || !want) {
            return false;
          }
          const std::string uri = TrimUri(ohos::js::StringProperty(want_env, want, "uri"));
          if (uri.empty() || !MatchesWebAuthCallback(uri, ctx->target)) {
            return false;
          }
          CleanupOhosSession(ctx);
          WebAuthResult result;
          result.status = WebAuthStatus::Completed;
          result.callback_url = uri;
          ctx->run->Complete(std::move(result), /*invoke_platform_cancel=*/false,
                             /*prefer_async_delivery=*/true);
          return true;
        });

    ctx->lifecycle_token = ohos::AddAbilityLifecycleObserver([ctx](int32_t event) {
      if (ctx->run->IsSettled()) {
        return;
      }
      if (event == kAbilityBackground) {
        ctx->saw_background.store(true, std::memory_order_release);
      } else if (event == kAbilityForeground) {
        if (ctx->browser_launched.load(std::memory_order_acquire) ||
            ctx->saw_background.load(std::memory_order_acquire)) {
          ctx->foreground_timer.Arm(std::chrono::milliseconds(150), [ctx]() {
            if (ctx->run->IsSettled()) {
              return;
            }
            CleanupOhosSession(ctx);
            WebAuthResult canceled;
            canceled.status = WebAuthStatus::UserCanceled;
            canceled.error_message =
                "UIAbility returned to foreground without an OAuth callback Want.";
            ctx->run->Complete(std::move(canceled), /*invoke_platform_cancel=*/false,
                               /*prefer_async_delivery=*/true);
          });
        }
      } else if (event == kAbilityDestroy) {
        CleanupOhosSession(ctx);
        WebAuthResult canceled;
        canceled.status = WebAuthStatus::UserCanceled;
        canceled.error_message = "UIAbility was destroyed while authentication was active.";
        ctx->run->Complete(std::move(canceled), /*invoke_platform_cancel=*/false,
                           /*prefer_async_delivery=*/false);
      }
    });

    const uint64_t env_gen = ohos::EnvironmentGeneration();
    if (env_gen != 0) {
      ctx->cleanup_token = ohos::AddEnvironmentCleanup(env_gen, [ctx]() {
        if (ctx->run->IsSettled()) {
          return;
        }
        CleanupOhosSession(ctx);
        WebAuthResult canceled;
        canceled.status = WebAuthStatus::UserCanceled;
        canceled.error_message = "OpenHarmony UI environment was torn down.";
        ctx->run->Complete(std::move(canceled), /*invoke_platform_cancel=*/false,
                           /*prefer_async_delivery=*/false);
      });
    }

    run->SetPlatformCancel([ctx]() { CleanupOhosSession(ctx); });

    napi_value open_link_method = nullptr;
    napi_value promise = nullptr;
    if (HasFunctionProperty(env, context, "openLink", open_link_method)) {
      napi_value url_val = CreateText(env, request.auth_url);
      napi_value options = nullptr;
      napi_value false_val = nullptr;
      if (napi_create_object(env, &options) != napi_ok ||
          napi_get_boolean(env, false, &false_val) != napi_ok ||
          napi_set_named_property(env, options, "appLinkingOnly", false_val) != napi_ok) {
        ohos::js::ClearException(env);
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::Failed;
        sync_failure_result.error_message = "Failed to construct openLink options.";
        return;
      }
      napi_value argv[] = {url_val, options};
      if (napi_call_function(env, context, open_link_method, 2, argv, &promise) != napi_ok) {
        bool pending = false;
        napi_value exc = nullptr;
        if (napi_is_exception_pending(env, &pending) == napi_ok && pending &&
            napi_get_and_clear_last_exception(env, &exc) == napi_ok && exc) {
          sync_failure_result.error_message = FormatOhosError(env, exc);
        } else {
          ohos::js::ClearException(env);
          sync_failure_result.error_message = "UIAbilityContext.openLink invocation failed.";
        }
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
        return;
      }
    } else {
      napi_value start_ability_method = nullptr;
      if (!HasFunctionProperty(env, context, "startAbility", start_ability_method)) {
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
        sync_failure_result.error_message =
            "Neither UIAbilityContext.openLink nor startAbility is available.";
        return;
      }
      napi_value want = nullptr;
      if (napi_create_object(env, &want) != napi_ok ||
          napi_set_named_property(env, want, "uri", CreateText(env, request.auth_url)) != napi_ok ||
          napi_set_named_property(env, want, "action",
                                  CreateText(env, "ohos.want.action.viewData")) != napi_ok) {
        ohos::js::ClearException(env);
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::Failed;
        sync_failure_result.error_message = "Failed to construct Want for browser launch.";
        return;
      }
      napi_value argv[] = {want};
      if (napi_call_function(env, context, start_ability_method, 1, argv, &promise) != napi_ok) {
        ohos::js::ClearException(env);
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::BrowserUnavailable;
        sync_failure_result.error_message = "UIAbilityContext.startAbility failed to open browser.";
        return;
      }
    }

    if (ohos::js::IsPromise(env, promise)) {
      const bool ok = ohos::AttachPromiseCallbacks(
          env, promise,
          [ctx](napi_env, napi_value) {
            ctx->browser_launched.store(true, std::memory_order_release);
          },
          [ctx](napi_env reject_env, napi_value reason) {
            if (ctx->run->IsSettled()) {
              return;
            }
            const std::string detail = FormatOhosError(reject_env, reason);
            NATIVEAPI_LOG_WARN("WebAuthSession", "OHOS browser launch rejected: " << detail);
            CleanupOhosSession(ctx);
            WebAuthResult failed;
            failed.status = WebAuthStatus::BrowserUnavailable;
            failed.error_message = detail;
            ctx->run->Complete(std::move(failed), /*invoke_platform_cancel=*/false,
                               /*prefer_async_delivery=*/true);
          },
          [ctx]() {
            if (ctx->run->IsSettled()) {
              return;
            }
            CleanupOhosSession(ctx);
            WebAuthResult canceled;
            canceled.status = WebAuthStatus::UserCanceled;
            canceled.error_message = "OpenHarmony browser launch was canceled.";
            ctx->run->Complete(std::move(canceled), /*invoke_platform_cancel=*/false,
                               /*prefer_async_delivery=*/false);
          });
      if (!ok) {
        CleanupOhosSession(ctx);
        sync_failure_result.status = WebAuthStatus::Failed;
        sync_failure_result.error_message =
            "Failed to attach Promise callbacks for OpenHarmony openLink.";
        return;
      }
    } else {
      ctx->browser_launched.store(true, std::memory_order_release);
    }

    launched = true;
  });

  if (!attached) {
    CleanupOhosSession(ctx);
    sync_failure_result.status = WebAuthStatus::PresentationContextMissing;
    sync_failure_result.error_message = "OpenHarmony UIAbilityContext is not attached.";
    return false;
  }

  return launched;
}

}  // namespace nativeapi::detail::web_auth_platform
