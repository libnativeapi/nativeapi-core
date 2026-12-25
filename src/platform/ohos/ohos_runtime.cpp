#include "ohos_runtime.h"

#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <unordered_map>
#include "../../foundation/dispatcher_common.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime_detail.h"

namespace nativeapi::ohos {
namespace {
std::mutex mutex;
napi_env environment = nullptr;
uint64_t generation = 0;
uint64_t ability_context_epoch = 0;
napi_ref ability_context = nullptr;
napi_threadsafe_function dispatcher = nullptr;
uint64_t next_cleanup = 0;
std::unordered_map<uint64_t, std::function<void()>> cleanups;
bool cleaning = false;

struct RuntimeHub {
  detail::ResponsibilityChain<napi_env, napi_value, bool> want_handlers;
  detail::BroadcastChain<int32_t> lifecycle_observers;
  detail::BroadcastChain<napi_env, napi_value> config_handlers;
  detail::BroadcastChain<napi_env, int32_t> memory_handlers;
  detail::PromiseRegistry<napi_env, napi_value> promises;
};

// Heap-allocated singleton avoids static initialization/destruction order
// fiascos when platform modules register handlers at static init time.
RuntimeHub& Hub() {
  static auto* hub = new RuntimeHub;
  return *hub;
}

struct PromiseReaction {
  uint64_t id = 0;
  uint64_t env_generation = 0;
  bool resolved = false;
};

void DeletePromiseReaction(napi_env, void* data, void*) {
  delete static_cast<PromiseReaction*>(data);
}

napi_value OnPromiseSettled(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value arg = nullptr;
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);

  napi_value undefined = nullptr;
  napi_get_undefined(env, &undefined);
  if (!data)
    return undefined;

  const PromiseReaction reaction = *static_cast<PromiseReaction*>(data);
  uint64_t current_generation = 0;
  uint64_t current_context_epoch = 0;
  bool env_matches = false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (!cleaning && dispatcher != nullptr && environment == env) {
      env_matches = true;
      current_generation = generation;
      current_context_epoch = ability_context_epoch;
    }
  }

  if (!env_matches || current_generation == 0 || current_generation != reaction.env_generation) {
    Hub().promises.DropIfMatches(reaction.id, reaction.env_generation);
    return undefined;
  }

  auto entry = Hub().promises.TakeIfActive(reaction.id, reaction.env_generation, current_generation,
                                           current_context_epoch);
  if (!entry)
    return undefined;

  auto callback = reaction.resolved ? std::move(entry->on_resolve) : std::move(entry->on_reject);
  // Destroy unused closures immediately before running user code.
  entry->on_resolve = {};
  entry->on_reject = {};
  entry->on_cancel = {};

  if (callback) {
    if (argc == 0 || !arg)
      arg = undefined;
    try {
      callback(env, arg);
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("OHOS", "AttachPromiseCallbacks handler threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("OHOS", "AttachPromiseCallbacks handler threw an unknown exception");
    }
    js::ClearException(env);
  }
  return undefined;
}

bool IsActiveUiEnvironment(napi_env env) {
  if (!env || !dispatcher_internal::IsMainThreadByCapturedId())
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  return !cleaning && dispatcher != nullptr && environment == env;
}

void Invoke(napi_env env, napi_value, void*, void* data) {
  std::unique_ptr<std::function<void()>> work(static_cast<std::function<void()>*>(data));
  // N-API invokes this with a null environment to dispose queued work on abort.
  if (env && work)
    (*work)();
}

void Cleanup(void*) {
  decltype(cleanups) pending;
  uint64_t dying_generation = 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    dying_generation = generation;
    if (ability_context)
      napi_delete_reference(environment, ability_context);
    ability_context = nullptr;
    environment = nullptr;
    auto function = dispatcher;
    dispatcher = nullptr;
    cleaning = true;
    pending.swap(cleanups);
    if (function)
      napi_release_threadsafe_function(function, napi_tsfn_abort);
  }
  // Invalidate pending promises before environment cleanups so late settlement
  // can never reach destroyed C++ state, and release all captured closures now.
  Hub().promises.InvalidateGeneration(dying_generation);

  // Services may unsubscribe and re-enter runtime helpers. Never invoke their
  // continuations underneath the dispatcher mutex or in a replacement host.
  for (auto& entry : pending) {
    try {
      entry.second();
    } catch (const std::exception& e) {
      NATIVEAPI_LOG_ERROR("OHOS", "Environment cleanup callback threw: " << e.what());
    } catch (...) {
      NATIVEAPI_LOG_ERROR("OHOS", "Environment cleanup callback threw an unknown exception");
    }
  }
  std::lock_guard<std::mutex> lock(mutex);
  cleaning = false;
}
}  // namespace

bool Initialize(napi_env env) {
  if (!env)
    return false;
  std::lock_guard<std::mutex> lock(mutex);
  if (cleaning)
    return false;
  if (dispatcher)
    return environment == env && dispatcher_internal::IsMainThreadByCapturedId();
  napi_value name;
  napi_status status = napi_create_string_utf8(env, "nativeapi.dispatch", NAPI_AUTO_LENGTH, &name);
  if (status != napi_ok) {
    NATIVEAPI_LOG_ERROR("OHOS", "napi_create_string_utf8 failed during Initialize, status=" << status);
    return false;
  }
  status = napi_create_threadsafe_function(env, nullptr, nullptr, name, 0, 1, nullptr, nullptr,
                                           nullptr, Invoke, &dispatcher);
  if (status != napi_ok) {
    NATIVEAPI_LOG_ERROR("OHOS",
                        "napi_create_threadsafe_function failed during Initialize, status=" << status);
    return false;
  }
  status = napi_add_env_cleanup_hook(env, Cleanup, nullptr);
  if (status != napi_ok) {
    NATIVEAPI_LOG_ERROR("OHOS",
                        "napi_add_env_cleanup_hook failed during Initialize, status=" << status);
    napi_release_threadsafe_function(dispatcher, napi_tsfn_abort);
    dispatcher = nullptr;
    return false;
  }
  napi_unref_threadsafe_function(env, dispatcher);
  environment = env;
  ++generation;
  dispatcher_internal::CaptureCallerAsMainThread();
  return true;
}

bool AttachContext(napi_env env, napi_value context) {
  if (!env || !context || !dispatcher_internal::IsMainThreadByCapturedId())
    return false;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (cleaning || environment != env)
      return false;
  }
  napi_valuetype type;
  if (napi_typeof(env, context, &type) != napi_ok || type != napi_object)
    return false;

  // Re-attaching the same context instance is idempotent and preserves pending
  // context-bound promises. Replacing a different context invalidates the old
  // Ability's pending promises.
  bool replaced_different = false;
  uint64_t env_gen = 0;
  uint64_t replaced_epoch = 0;
  if (ability_context) {
    napi_value existing = nullptr;
    bool same = false;
    if (napi_get_reference_value(env, ability_context, &existing) == napi_ok && existing &&
        napi_strict_equals(env, existing, context, &same) == napi_ok && same) {
      return true;
    }
    replaced_different = true;
  }

  napi_ref reference = nullptr;
  if (napi_create_reference(env, context, 1, &reference) != napi_ok)
    return false;

  if (ability_context)
    napi_delete_reference(env, ability_context);
  {
    std::lock_guard<std::mutex> lock(mutex);
    ability_context = reference;
    env_gen = generation;
    if (replaced_different) {
      replaced_epoch = ability_context_epoch;
      ++ability_context_epoch;
    }
  }
  if (replaced_different)
    Hub().promises.InvalidateContextBound(env_gen, replaced_epoch);
  return true;
}

bool WithEnvironment(const std::function<void(napi_env)>& work) {
  bool invoked = false;
  try {
    RunSync([&] {
      napi_env env;
      {
        std::lock_guard<std::mutex> lock(mutex);
        env = environment;
      }
      if (!env)
        return;
      napi_handle_scope scope = nullptr;
      const napi_status status = napi_open_handle_scope(env, &scope);
      if (status != napi_ok) {
        NATIVEAPI_LOG_ERROR("OHOS", "napi_open_handle_scope failed, status=" << status);
        return;
      }
      try {
        work(env);
        invoked = true;
      } catch (...) {
        napi_close_handle_scope(env, scope);
        throw;
      }
      napi_close_handle_scope(env, scope);
    });
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("OHOS", "WithEnvironment threw: " << e.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("OHOS", "WithEnvironment threw an unknown exception");
  }
  return invoked;
}

bool DetachContext(napi_env env, napi_value context) {
  if (!env || !context || !dispatcher_internal::IsMainThreadByCapturedId())
    return false;
  bool detached = false;
  uint64_t env_gen = 0;
  uint64_t detached_epoch = 0;
  WithContext([&](napi_env current_env, napi_value current) {
    bool same = false;
    if (env == current_env && napi_strict_equals(env, current, context, &same) == napi_ok && same) {
      napi_delete_reference(env, ability_context);
      std::lock_guard<std::mutex> lock(mutex);
      ability_context = nullptr;
      env_gen = generation;
      detached_epoch = ability_context_epoch;
      ++ability_context_epoch;
      detached = true;
    }
  });
  if (detached)
    Hub().promises.InvalidateContextBound(env_gen, detached_epoch);
  return detached;
}

bool WithContext(const std::function<void(napi_env, napi_value)>& work) {
  bool invoked = false;
  WithEnvironment([&](napi_env env) {
    napi_value context = nullptr;
    if (ability_context && napi_get_reference_value(env, ability_context, &context) == napi_ok &&
        context) {
      work(env, context);
      invoked = true;
    }
  });
  return invoked;
}

uint64_t EnvironmentGeneration() {
  std::lock_guard<std::mutex> lock(mutex);
  return environment ? generation : 0;
}

uint64_t AddEnvironmentCleanup(uint64_t expected_generation, std::function<void()> work) {
  std::lock_guard<std::mutex> lock(mutex);
  if (!dispatcher || !work || generation != expected_generation)
    return 0;
  const auto token = ++next_cleanup;
  cleanups.emplace(token, std::move(work));
  return token;
}

void RemoveEnvironmentCleanup(uint64_t token) {
  std::function<void()> removed;
  {
    std::lock_guard<std::mutex> lock(mutex);
    auto found = cleanups.find(token);
    if (found == cleanups.end())
      return;
    removed = std::move(found->second);
    cleanups.erase(found);
  }
}

bool IsInitialized() {
  std::lock_guard<std::mutex> lock(mutex);
  return dispatcher != nullptr;
}

bool Post(std::function<void()> work) {
  if (!work)
    return true;
  auto data = std::make_unique<std::function<void()>>(std::move(work));
  std::lock_guard<std::mutex> lock(mutex);
  if (!dispatcher)
    return false;
  const napi_status status =
      napi_call_threadsafe_function(dispatcher, data.get(), napi_tsfn_nonblocking);
  if (status != napi_ok) {
    NATIVEAPI_LOG_ERROR("OHOS", "napi_call_threadsafe_function failed, status=" << status);
    return false;
  }
  data.release();
  return true;
}

bool RunSync(std::function<void()> work) {
  if (!IsInitialized())
    return false;
  if (dispatcher_internal::IsMainThreadByCapturedId()) {
    work();
    return true;
  }
  auto completion = std::make_shared<std::promise<void>>();
  auto result = completion->get_future();
  if (!Post([completion, work = std::move(work)] {
        try {
          work();
          completion->set_value();
        } catch (...) {
          completion->set_exception(std::current_exception());
        }
      }))
    return false;
  completion.reset();
  try {
    result.get();
    return true;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("OHOS", "RunSync task threw: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("OHOS", "RunSync task threw an unknown exception");
    return false;
  }
}

void AddWantHandler(WantHandler handler) {
  (void)RegisterWantHandler(std::move(handler));
}

uint64_t RegisterWantHandler(WantHandler handler) {
  return Hub().want_handlers.Add(std::move(handler));
}

uint64_t PrependWantHandler(WantHandler handler) {
  return Hub().want_handlers.Prepend(std::move(handler));
}

void UnregisterWantHandler(uint64_t token) {
  Hub().want_handlers.Remove(token);
}

bool HandleAbilityWant(napi_env env, napi_value want, bool is_launch) {
  if (!want || !IsActiveUiEnvironment(env))
    return false;
  return Hub().want_handlers.Dispatch(env, want, is_launch);
}

uint64_t AddAbilityLifecycleObserver(AbilityLifecycleObserver observer) {
  return Hub().lifecycle_observers.Add(std::move(observer));
}

void RemoveAbilityLifecycleObserver(uint64_t token) {
  Hub().lifecycle_observers.Remove(token);
}

void NotifyAbilityLifecycleObserver(int32_t event) {
  Hub().lifecycle_observers.Dispatch(event);
}

uint64_t AddConfigurationUpdateHandler(ConfigurationUpdateHandler handler) {
  return Hub().config_handlers.Add(std::move(handler));
}

void RemoveConfigurationUpdateHandler(uint64_t token) {
  Hub().config_handlers.Remove(token);
}

void HandleConfigurationUpdate(napi_env env, napi_value new_config) {
  if (!new_config || !IsActiveUiEnvironment(env))
    return;
  Hub().config_handlers.Dispatch(env, new_config);
}

uint64_t AddMemoryLevelHandler(MemoryLevelHandler handler) {
  return Hub().memory_handlers.Add(std::move(handler));
}

void RemoveMemoryLevelHandler(uint64_t token) {
  Hub().memory_handlers.Remove(token);
}

void HandleMemoryLevel(napi_env env, int32_t level) {
  if (!IsActiveUiEnvironment(env))
    return;
  Hub().memory_handlers.Dispatch(env, level);
}

bool AttachPromiseCallbacks(napi_env env,
                            napi_value promise,
                            std::function<void(napi_env, napi_value)> on_resolve,
                            std::function<void(napi_env, napi_value)> on_reject) {
  return AttachPromiseCallbacks(env, promise, std::move(on_resolve), std::move(on_reject), {});
}

bool AttachPromiseCallbacks(napi_env env,
                            napi_value promise,
                            std::function<void(napi_env, napi_value)> on_resolve,
                            std::function<void(napi_env, napi_value)> on_reject,
                            std::function<void()> on_cancel) {
  if (!env || !promise || !dispatcher_internal::IsMainThreadByCapturedId())
    return false;

  uint64_t env_gen = 0;
  bool context_bound = false;
  uint64_t ctx_epoch = 0;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (cleaning || !dispatcher || environment != env || generation == 0)
      return false;
    env_gen = generation;
    context_bound = (ability_context != nullptr);
    ctx_epoch = context_bound ? ability_context_epoch : 0;
  }

  if (!js::IsPromise(env, promise))
    return false;

  const uint64_t id = Hub().promises.Register(env_gen, context_bound, ctx_epoch,
                                              std::move(on_resolve), std::move(on_reject),
                                              std::move(on_cancel));
  if (id == 0)
    return false;

  auto make_reaction = [&](bool resolved, napi_value& out) -> bool {
    auto reaction = std::make_unique<PromiseReaction>(PromiseReaction{id, env_gen, resolved});
    if (napi_create_function(env, resolved ? "nativeapi.resolve" : "nativeapi.reject",
                             NAPI_AUTO_LENGTH, OnPromiseSettled, reaction.get(), &out) != napi_ok) {
      js::ClearException(env);
      return false;
    }
    if (napi_add_finalizer(env, out, reaction.get(), DeletePromiseReaction, nullptr, nullptr) !=
        napi_ok) {
      js::ClearException(env);
      return false;
    }
    reaction.release();
    return true;
  };

  napi_value resolve_fn = nullptr;
  napi_value reject_fn = nullptr;
  if (!make_reaction(true, resolve_fn) || !make_reaction(false, reject_fn)) {
    Hub().promises.CancelWithoutNotify(id);
    return false;
  }

  napi_value ignored = nullptr;
  if (!js::Call(env, promise, "then", {resolve_fn, reject_fn}, ignored)) {
    Hub().promises.CancelWithoutNotify(id);
    return false;
  }
  return true;
}

}  // namespace nativeapi::ohos
