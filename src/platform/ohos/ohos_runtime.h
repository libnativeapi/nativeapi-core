#pragma once

#include <napi/native_api.h>
#include <cstdint>
#include <functional>

namespace nativeapi::ohos {
// Call once from the UIAbility's N-API module initializer, on its ArkTS UI
// thread, before using asynchronous services. The Ability owns the event loop.
// An environment cleanup hook stops dispatch when that environment is destroyed.
bool Initialize(napi_env env);
// Attach the owning UIAbilityContext on the same UI thread (e.g. onCreate).
// This enables metadata/resources and other context-bound public SDK services.
bool AttachContext(napi_env env, napi_value context);
// Release only the matching owning context, from its onDestroy callback.
bool DetachContext(napi_env env, napi_value context);
bool WithEnvironment(const std::function<void(napi_env)>& work);
bool WithContext(const std::function<void(napi_env, napi_value)>& work);
bool IsInitialized();
// Nonzero identity of the currently initialized UI environment; zero after cleanup.
uint64_t EnvironmentGeneration();
// Thread-safe native cleanup registration for services that may first be used
// by a worker. Callbacks run on the owning UI thread after dispatch is stopped.
// Unlike WithEnvironment, registration never waits for the UI thread.
uint64_t AddEnvironmentCleanup(uint64_t expected_generation, std::function<void()> work);
void RemoveEnvironmentCleanup(uint64_t token);
bool Post(std::function<void()> work);
bool RunSync(std::function<void()> work);

// Unified UIAbility.onCreate(want) / onNewWant(want) responsibility chain.
// Handlers run in registration order on the UI thread; the first handler
// returning true claims the Want and stops further dispatch.
using WantHandler = std::function<bool(napi_env env, napi_value want, bool is_launch)>;
void AddWantHandler(WantHandler handler);
uint64_t RegisterWantHandler(WantHandler handler);
uint64_t PrependWantHandler(WantHandler handler);
void UnregisterWantHandler(uint64_t token);
bool HandleAbilityWant(napi_env env, napi_value want, bool is_launch);

// UIAbility lifecycle broadcast observers (0=Create, 1=Foreground, 2=Background, 3=Destroy).
using AbilityLifecycleObserver = std::function<void(int32_t event)>;
uint64_t AddAbilityLifecycleObserver(AbilityLifecycleObserver observer);
void RemoveAbilityLifecycleObserver(uint64_t token);
void NotifyAbilityLifecycleObserver(int32_t event);

// UIAbility.onConfigurationUpdate(newConfig) observer chain (color mode,
// language, font scale, etc.). Runs on the UI thread.
using ConfigurationUpdateHandler = std::function<void(napi_env env, napi_value new_config)>;
uint64_t AddConfigurationUpdateHandler(ConfigurationUpdateHandler handler);
void RemoveConfigurationUpdateHandler(uint64_t token);
void HandleConfigurationUpdate(napi_env env, napi_value new_config);

// UIAbility.onMemoryLevel(level) observer chain. Runs on the UI thread.
using MemoryLevelHandler = std::function<void(napi_env env, int32_t level)>;
uint64_t AddMemoryLevelHandler(MemoryLevelHandler handler);
void RemoveMemoryLevelHandler(uint64_t token);
void HandleMemoryLevel(napi_env env, int32_t level);

// Non-blocking UI-thread Promise .then/.catch helper bound to the active
// EnvironmentGeneration() (and owning Ability context epoch when attached).
// Returns true iff callbacks were attached to `promise`. If the N-API
// environment tears down or the owning Ability context is detached before the
// Promise settles, pending callbacks are discarded (or `on_cancel` is invoked)
// and closures are destroyed immediately so late settlement never accesses
// freed C++ objects.
bool AttachPromiseCallbacks(
    napi_env env,
    napi_value promise,
    std::function<void(napi_env, napi_value)> on_resolve,
    std::function<void(napi_env, napi_value)> on_reject);
bool AttachPromiseCallbacks(
    napi_env env,
    napi_value promise,
    std::function<void(napi_env, napi_value)> on_resolve,
    std::function<void(napi_env, napi_value)> on_reject,
    std::function<void()> on_cancel);
}  // namespace nativeapi::ohos
