#include "../../background_task.h"

#include <napi/native_api.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../shared/background_task_registry.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_sdk_request.h"

namespace nativeapi {
namespace {

constexpr const char* kBackgroundTaskModule = "@ohos.resourceschedule.backgroundTaskManager";
constexpr int64_t kDefaultDelayTimeMs = 180000;

using SteadyClock = std::chrono::steady_clock;

struct OhosLease {
  int32_t request_id = 0;
  uint64_t generation = 0;
  int64_t cached_remaining_ms = kDefaultDelayTimeMs;
  SteadyClock::time_point updated_at{};
  bool refresh_in_flight = false;
};

void CancelSuspendDelayOnEnv(napi_env env, int32_t request_id) {
  if (!env || request_id <= 0) {
    return;
  }
  napi_value module = nullptr;
  if (!ohos::js::Module(env, kBackgroundTaskModule, module)) {
    return;
  }
  napi_value id_arg = nullptr;
  if (napi_create_int32(env, request_id, &id_arg) != napi_ok || !id_arg) {
    ohos::js::ClearException(env);
    return;
  }
  napi_value ignored = nullptr;
  ohos::js::Call(env, module, "cancelSuspendDelay", {id_arg}, ignored);
}

void ReleaseOhosLease(const OhosLease& lease) {
  if (lease.request_id <= 0 || lease.generation == 0) {
    return;
  }
  if (ohos::EnvironmentGeneration() != lease.generation) {
    return;
  }
  ohos::WithEnvironment([request_id = lease.request_id, gen = lease.generation](napi_env env) {
    if (ohos::EnvironmentGeneration() != gen) {
      return;
    }
    CancelSuspendDelayOnEnv(env, request_id);
  });
}

int64_t ComputeEstimatedRemainingMs(const OhosLease& lease) {
  if (lease.cached_remaining_ms <= 0) {
    return 0;
  }
  const auto elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - lease.updated_at)
          .count();
  const int64_t remaining = lease.cached_remaining_ms - std::max<int64_t>(0, elapsed);
  return remaining > 0 ? remaining : 0;
}

struct OhosSharedState {
  detail::BackgroundTaskRegistry<OhosLease> registry;
  std::mutex cleanup_mutex;
  uint64_t cleanup_generation = 0;
  uint64_t cleanup_token = 0;

  void EnsureCleanupRegistered(const std::shared_ptr<OhosSharedState>& self, uint64_t generation) {
    std::lock_guard<std::mutex> lock(cleanup_mutex);
    if (cleanup_generation == generation && cleanup_token != 0) {
      return;
    }
    if (cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(cleanup_token);
      cleanup_token = 0;
    }
    std::weak_ptr<OhosSharedState> weak_self = self;
    cleanup_token = ohos::AddEnvironmentCleanup(generation, [weak_self]() {
      if (auto state = weak_self.lock()) {
        // The ArkTS environment is tearing down: drop all leases and callbacks
        // without touching the dying napi_env.
        state->registry.ClearAll([](OhosLease) {});
      }
    });
    cleanup_generation = cleanup_token != 0 ? generation : 0;
  }
};

struct ExpireCallbackContext {
  std::weak_ptr<OhosSharedState> state;
  BackgroundTaskId task_id = 0;
  uint64_t generation = 0;
};

void DeleteExpireCallbackContext(napi_env, void* data, void*) {
  delete static_cast<ExpireCallbackContext*>(data);
}

napi_value OnSuspendDelayExpired(napi_env env, napi_callback_info info) {
  void* data = nullptr;
  napi_get_cb_info(env, info, nullptr, nullptr, nullptr, &data);

  napi_value undefined = nullptr;
  napi_get_undefined(env, &undefined);
  if (!data) {
    return undefined;
  }

  auto* ctx = static_cast<ExpireCallbackContext*>(data);
  if (ctx->generation == 0 || ctx->generation != ohos::EnvironmentGeneration()) {
    return undefined;
  }

  auto state = ctx->state.lock();
  if (!state) {
    return undefined;
  }

  // Runs on the ArkTS UI thread: invoke on_expiration, immediately destroy the
  // std::function, and unconditionally call cancelSuspendDelay(requestId) if
  // on_expiration did not already call EndTask(task_id).
  state->registry.Expire(ctx->task_id, [env](const OhosLease& lease) {
    CancelSuspendDelayOnEnv(env, lease.request_id);
  });

  return undefined;
}

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() : state_(std::make_shared<OhosSharedState>()) {}

  ~Impl() {
    uint64_t token = 0;
    {
      std::lock_guard<std::mutex> lock(state_->cleanup_mutex);
      token = state_->cleanup_token;
      state_->cleanup_token = 0;
      state_->cleanup_generation = 0;
    }
    if (token != 0) {
      ohos::RemoveEnvironmentCleanup(token);
    }
    state_->registry.ClearAll([](const OhosLease& lease) { ReleaseOhosLease(lease); });
  }

  static bool IsSupported() {
    if (!ohos::IsInitialized()) {
      return false;
    }
    bool supported = false;
    ohos::WithEnvironment([&](napi_env env) {
      napi_value module = nullptr;
      napi_value req_fn = nullptr;
      napi_value cancel_fn = nullptr;
      napi_valuetype req_type = napi_undefined;
      napi_valuetype cancel_type = napi_undefined;
      supported = ohos::js::Module(env, kBackgroundTaskModule, module) &&
                  ohos::js::Property(env, module, "requestSuspendDelay", req_fn) &&
                  ohos::js::Property(env, module, "cancelSuspendDelay", cancel_fn) &&
                  napi_typeof(env, req_fn, &req_type) == napi_ok && req_type == napi_function &&
                  napi_typeof(env, cancel_fn, &cancel_type) == napi_ok &&
                  cancel_type == napi_function;
    });
    return supported;
  }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    if (!ohos::IsInitialized()) {
      return 0;
    }

    const BackgroundTaskId task_id = state_->registry.Reserve(std::move(on_expiration));
    const std::string effective_reason = reason.empty() ? "nativeapi.background_task" : reason;

    bool succeeded = false;
    const bool ran = ohos::WithEnvironment([&](napi_env env) {
      const uint64_t generation = ohos::EnvironmentGeneration();
      if (generation == 0) {
        return;
      }
      state_->EnsureCleanupRegistered(state_, generation);

      napi_value module = nullptr;
      if (!ohos::js::Module(env, kBackgroundTaskModule, module)) {
        return;
      }

      napi_value js_reason = ohos::js::CreateString(env, effective_reason);
      if (!js_reason) {
        return;
      }

      auto ctx = std::make_unique<ExpireCallbackContext>();
      ctx->state = state_;
      ctx->task_id = task_id;
      ctx->generation = generation;

      napi_value expire_fn = nullptr;
      if (napi_create_function(env, "nativeapi.bgTaskExpire", NAPI_AUTO_LENGTH,
                               OnSuspendDelayExpired, ctx.get(), &expire_fn) != napi_ok ||
          napi_add_finalizer(env, expire_fn, ctx.get(), DeleteExpireCallbackContext, nullptr,
                             nullptr) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }
      ctx.release();

      napi_value delay_info = nullptr;
      if (!ohos::js::Call(env, module, "requestSuspendDelay", {js_reason, expire_fn}, delay_info) ||
          !delay_info) {
        NATIVEAPI_LOG_WARN("BackgroundTask", "OHOS requestSuspendDelay failed");
        return;
      }

      int32_t request_id = 0;
      if (!ohos::js::Int32Property(env, delay_info, "requestId", request_id) || request_id <= 0) {
        NATIVEAPI_LOG_WARN("BackgroundTask", "OHOS requestSuspendDelay returned invalid requestId");
        return;
      }

      int32_t actual_delay_ms = static_cast<int32_t>(kDefaultDelayTimeMs);
      if (!ohos::js::Int32Property(env, delay_info, "actualDelayTime", actual_delay_ms) ||
          actual_delay_ms <= 0) {
        actual_delay_ms = static_cast<int32_t>(kDefaultDelayTimeMs);
      }

      OhosLease lease;
      lease.request_id = request_id;
      lease.generation = generation;
      lease.cached_remaining_ms = static_cast<int64_t>(actual_delay_ms);
      lease.updated_at = SteadyClock::now();

      if (!state_->registry.Commit(task_id, lease)) {
        // Expiration raced before Commit: release the suspend delay immediately.
        CancelSuspendDelayOnEnv(env, request_id);
        return;
      }

      succeeded = true;
    });

    if (!ran || !succeeded) {
      state_->registry.AbortReservation(task_id);
      return 0;
    }
    return task_id;
  }

  bool EndTask(BackgroundTaskId task_id) {
    return state_->registry.End(task_id, [](const OhosLease& lease) { ReleaseOhosLease(lease); });
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    OhosLease snapshot;
    const bool found =
        state_->registry.Inspect(task_id, [&](const OhosLease& lease) { snapshot = lease; });
    if (!found || snapshot.request_id <= 0 ||
        snapshot.generation != ohos::EnvironmentGeneration()) {
      return 0;
    }

    const int64_t fallback_ms = ComputeEstimatedRemainingMs(snapshot);

    if (!IsMainThread()) {
      // Worker thread: safely await the real OS Promise via SdkRequest.
      std::shared_ptr<ohos::SdkRequest> request;
      auto queried_ms = std::make_shared<int64_t>(-1);
      bool submitted = false;
      const bool ran = ohos::WithEnvironment([&](napi_env env) {
        if (ohos::EnvironmentGeneration() != snapshot.generation) {
          return;
        }
        napi_value module = nullptr;
        napi_value id_arg = nullptr;
        if (!ohos::js::Module(env, kBackgroundTaskModule, module) ||
            napi_create_int32(env, snapshot.request_id, &id_arg) != napi_ok || !id_arg) {
          ohos::js::ClearException(env);
          return;
        }
        request = std::make_shared<ohos::SdkRequest>();
        request->read_result = [queried_ms](napi_env cb_env, napi_value value) {
          int64_t ms = 0;
          if (napi_get_value_int64(cb_env, value, &ms) != napi_ok) {
            ohos::js::ClearException(cb_env);
            return false;
          }
          *queried_ms = std::max<int64_t>(0, ms);
          return true;
        };
        submitted = request->Start(env, "getRemainingDelayTime", module, {id_arg});
      });

      if (ran && request && submitted && request->Result(true) && *queried_ms >= 0) {
        const int64_t live_ms = *queried_ms;
        state_->registry.Update(task_id, [&](OhosLease& lease) {
          lease.cached_remaining_ms = live_ms;
          lease.updated_at = SteadyClock::now();
        });
        return live_ms;
      }
      return fallback_ms;
    }

    // ArkTS UI thread: never block the UI event loop on its own Promise.
    // Trigger a non-blocking refresh if one is not already in flight, and
    // return the monotonic-adjusted cached OS delay time immediately.
    bool should_refresh = false;
    state_->registry.Update(task_id, [&](OhosLease& lease) {
      if (!lease.refresh_in_flight) {
        lease.refresh_in_flight = true;
        should_refresh = true;
      }
    });

    if (should_refresh) {
      std::weak_ptr<OhosSharedState> weak_state = state_;
      ohos::WithEnvironment([weak_state, task_id, request_id = snapshot.request_id,
                             gen = snapshot.generation](napi_env env) {
        auto clear_flag = [weak_state, task_id]() {
          if (auto state = weak_state.lock()) {
            state->registry.Update(task_id, [](OhosLease& lease) {
              lease.refresh_in_flight = false;
            });
          }
        };
        if (ohos::EnvironmentGeneration() != gen) {
          clear_flag();
          return;
        }
        napi_value module = nullptr;
        napi_value id_arg = nullptr;
        napi_value promise = nullptr;
        if (!ohos::js::Module(env, kBackgroundTaskModule, module) ||
            napi_create_int32(env, request_id, &id_arg) != napi_ok || !id_arg ||
            !ohos::js::Call(env, module, "getRemainingDelayTime", {id_arg}, promise) || !promise) {
          ohos::js::ClearException(env);
          clear_flag();
          return;
        }
        const bool attached = ohos::AttachPromiseCallbacks(
            env, promise,
            [weak_state, task_id](napi_env cb_env, napi_value value) {
              int64_t ms = 0;
              const bool ok = (napi_get_value_int64(cb_env, value, &ms) == napi_ok);
              if (!ok) {
                ohos::js::ClearException(cb_env);
              }
              if (auto state = weak_state.lock()) {
                state->registry.Update(task_id, [&](OhosLease& lease) {
                  lease.refresh_in_flight = false;
                  if (ok) {
                    lease.cached_remaining_ms = std::max<int64_t>(0, ms);
                    lease.updated_at = SteadyClock::now();
                  }
                });
              }
            },
            [clear_flag](napi_env, napi_value) { clear_flag(); },
            [clear_flag]() { clear_flag(); });
        if (!attached) {
          clear_flag();
        }
      });
    }

    return fallback_ms;
  }

 private:
  std::shared_ptr<OhosSharedState> state_;
};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return Impl::IsSupported();
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string& reason,
                                                  std::function<void()> on_expiration) {
  return pimpl_->BeginTask(reason, std::move(on_expiration));
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId task_id) {
  return pimpl_->EndTask(task_id);
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId task_id) const {
  return pimpl_->GetRemainingTimeMs(task_id);
}

}  // namespace nativeapi
