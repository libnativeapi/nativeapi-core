#include "../../audio_session_impl.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_sdk_request.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

namespace nativeapi {
namespace {

// @ohos.multimedia.audio numeric enum values (API 12+).
constexpr int32_t kConcurrencyMixWithOthers = 1;
constexpr int32_t kConcurrencyDuckOthers = 2;
constexpr int32_t kConcurrencyPauseOthers = 3;

constexpr int32_t kDeviceFlagOutput = 1;
constexpr int32_t kCommDeviceSpeaker = 2;
constexpr int32_t kDeviceChangeConnect = 0;
constexpr int32_t kDeviceChangeDisconnect = 1;
constexpr int32_t kStreamUsageMusic = 1;

int32_t ConcurrencyModeFor(AudioSessionCategory category, bool duck_others) {
  switch (category) {
    case AudioSessionCategory::Ambient:
      return duck_others ? kConcurrencyDuckOthers : kConcurrencyMixWithOthers;
    case AudioSessionCategory::Playback:
      return duck_others ? kConcurrencyDuckOthers : kConcurrencyPauseOthers;
    case AudioSessionCategory::Record:
      return kConcurrencyPauseOthers;
    case AudioSessionCategory::PlayAndRecord:
      return duck_others ? kConcurrencyDuckOthers : kConcurrencyPauseOthers;
    case AudioSessionCategory::VoicePrompt:
      return kConcurrencyDuckOthers;
  }
  return kConcurrencyMixWithOthers;
}

bool LoadAudioModule(napi_env env, napi_value& audio_module, napi_value& audio_manager) {
  audio_module = nullptr;
  audio_manager = nullptr;
  if (!ohos::js::Module(env, "@ohos.multimedia.audio", audio_module) || !audio_module)
    return false;
  if (!ohos::js::Call(env, audio_module, "getAudioManager", {}, audio_manager) || !audio_manager)
    return false;
  return true;
}

int32_t ReadEnumInt(napi_env env,
                    napi_value audio_module,
                    const char* enum_name,
                    const char* member_name,
                    int32_t fallback) {
  napi_value enum_obj = nullptr;
  int32_t value = fallback;
  if (ohos::js::Property(env, audio_module, enum_name, enum_obj) && enum_obj &&
      ohos::js::Int32Property(env, enum_obj, member_name, value)) {
    return value;
  }
  return fallback;
}

AudioRoute RouteFromDescriptorArray(napi_env env, napi_value array_value, bool speakerphone_on) {
  if (speakerphone_on)
    return AudioRoute::BuiltInSpeaker;
  if (!array_value)
    return AudioRoute::Unknown;
  bool is_array = false;
  if (napi_is_array(env, array_value, &is_array) != napi_ok || !is_array)
    return AudioRoute::Unknown;
  uint32_t length = 0;
  if (napi_get_array_length(env, array_value, &length) != napi_ok)
    return AudioRoute::Unknown;

  AudioRoute best = AudioRoute::Unknown;
  int best_priority = 0;
  for (uint32_t i = 0; i < length; ++i) {
    napi_value item = nullptr;
    if (napi_get_element(env, array_value, i, &item) != napi_ok || !item)
      continue;
    int32_t device_type = 0;
    if (!ohos::js::Int32Property(env, item, "deviceType", device_type))
      continue;
    const AudioRoute candidate = audio_session_internal::ClassifyOhosDeviceType(device_type);
    const int priority = audio_session_internal::RoutePriority(candidate);
    if (priority > best_priority) {
      best = candidate;
      best_priority = priority;
    }
  }
  return best;
}

AudioRoute QueryRouteOnUi(napi_env env, bool speakerphone_on) {
  napi_value audio_module = nullptr;
  napi_value audio_manager = nullptr;
  if (!LoadAudioModule(env, audio_module, audio_manager))
    return AudioRoute::Unknown;

  napi_value routing_manager = nullptr;
  if (!ohos::js::Call(env, audio_manager, "getRoutingManager", {}, routing_manager) ||
      !routing_manager) {
    return AudioRoute::Unknown;
  }

  const int32_t output_flag =
      ReadEnumInt(env, audio_module, "DeviceFlag", "OUTPUT_DEVICES_FLAG", kDeviceFlagOutput);
  napi_value flag_val = nullptr;
  napi_create_int32(env, output_flag, &flag_val);

  napi_value descriptors = nullptr;
  if (ohos::js::Call(env, routing_manager, "getDevicesSync", {flag_val}, descriptors) &&
      descriptors) {
    return RouteFromDescriptorArray(env, descriptors, speakerphone_on);
  }
  return speakerphone_on ? AudioRoute::BuiltInSpeaker : AudioRoute::Unknown;
}

}  // namespace

struct AudioSession::Impl::Platform {
  struct MonitorState {
    AudioSession::Impl* impl = nullptr;
    std::atomic<bool> active{true};
    napi_env env = nullptr;
    uint64_t generation = 0;
    uint64_t cleanup_token = 0;
    napi_ref session_manager_ref = nullptr;
    napi_ref routing_manager_ref = nullptr;
    napi_ref deactivated_cb_ref = nullptr;
    napi_ref device_change_cb_ref = nullptr;
    napi_ref prefer_output_cb_ref = nullptr;
  };

  struct CallbackBox {
    std::shared_ptr<MonitorState> state;
  };

  static void CleanupMonitorOnUi(const std::shared_ptr<MonitorState>& state, bool call_off) {
    if (!state || !state->env)
      return;
    napi_env env = state->env;
    if (call_off && state->session_manager_ref && state->deactivated_cb_ref) {
      napi_value session_mgr = nullptr;
      napi_value cb = nullptr;
      if (napi_get_reference_value(env, state->session_manager_ref, &session_mgr) == napi_ok &&
          napi_get_reference_value(env, state->deactivated_cb_ref, &cb) == napi_ok && session_mgr &&
          cb) {
        napi_value event_name = ohos::js::CreateString(env, "audioSessionDeactivated");
        napi_value ignored = nullptr;
        if (event_name) {
          ohos::js::Call(env, session_mgr, "off", {event_name, cb}, ignored);
        }
      }
    }
    if (call_off && state->routing_manager_ref && state->device_change_cb_ref) {
      napi_value routing_mgr = nullptr;
      napi_value cb = nullptr;
      if (napi_get_reference_value(env, state->routing_manager_ref, &routing_mgr) == napi_ok &&
          napi_get_reference_value(env, state->device_change_cb_ref, &cb) == napi_ok &&
          routing_mgr && cb) {
        napi_value event_name = ohos::js::CreateString(env, "deviceChange");
        napi_value ignored = nullptr;
        if (event_name) {
          ohos::js::Call(env, routing_mgr, "off", {event_name, cb}, ignored);
        }
      }
    }
    if (call_off && state->routing_manager_ref && state->prefer_output_cb_ref) {
      napi_value routing_mgr = nullptr;
      napi_value cb = nullptr;
      if (napi_get_reference_value(env, state->routing_manager_ref, &routing_mgr) == napi_ok &&
          napi_get_reference_value(env, state->prefer_output_cb_ref, &cb) == napi_ok &&
          routing_mgr && cb) {
        napi_value event_name =
            ohos::js::CreateString(env, "preferOutputDeviceChangeForRendererInfo");
        napi_value ignored = nullptr;
        if (event_name) {
          ohos::js::Call(env, routing_mgr, "off", {event_name, cb}, ignored);
        }
      }
    }

    auto del_ref = [&](napi_ref& ref) {
      if (ref) {
        napi_delete_reference(env, ref);
        ref = nullptr;
      }
    };
    del_ref(state->session_manager_ref);
    del_ref(state->routing_manager_ref);
    del_ref(state->deactivated_cb_ref);
    del_ref(state->device_change_cb_ref);
    del_ref(state->prefer_output_cb_ref);
    state->env = nullptr;
  }

  static napi_value OnSessionDeactivated(napi_env env, napi_callback_info info) {
    void* data = nullptr;
    napi_get_cb_info(env, info, nullptr, nullptr, nullptr, &data);
    auto* box = static_cast<CallbackBox*>(data);
    if (!box || !box->state || !box->state->active.load(std::memory_order_acquire))
      return nullptr;
    AudioSession::Impl* impl = box->state->impl;
    {
      std::lock_guard<std::mutex> lock(impl->platform->mutex);
      impl->platform->active = false;
    }
    impl->EmitInterrupted(AudioInterruptionType::Began, false);
    impl->EmitInterrupted(AudioInterruptionType::Ended, false);
    return nullptr;
  }

  static napi_value OnDeviceChange(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value arg = nullptr;
    void* data = nullptr;
    napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
    auto* box = static_cast<CallbackBox*>(data);
    if (!box || !box->state || !box->state->active.load(std::memory_order_acquire))
      return nullptr;

    AudioRouteChangeReason reason = AudioRouteChangeReason::Unknown;
    if (argc >= 1 && arg) {
      int32_t change_type = -1;
      if (ohos::js::Int32Property(env, arg, "type", change_type)) {
        if (change_type == kDeviceChangeConnect) {
          reason = AudioRouteChangeReason::NewDeviceAvailable;
        } else if (change_type == kDeviceChangeDisconnect) {
          reason = AudioRouteChangeReason::OldDeviceUnavailable;
        }
      }
    }

    AudioSession::Impl* impl = box->state->impl;
    bool speaker_on = false;
    {
      std::lock_guard<std::mutex> lock(impl->platform->mutex);
      speaker_on = impl->platform->speakerphone_on;
    }
    const AudioRoute route = QueryRouteOnUi(env, speaker_on);
    impl->EmitRouteChanged(reason, route);
    return nullptr;
  }

  static napi_value OnPreferOutputChange(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value arg = nullptr;
    void* data = nullptr;
    napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
    auto* box = static_cast<CallbackBox*>(data);
    if (!box || !box->state || !box->state->active.load(std::memory_order_acquire))
      return nullptr;

    AudioSession::Impl* impl = box->state->impl;
    const AudioRoute route =
        (argc >= 1 && arg) ? RouteFromDescriptorArray(env, arg, false) : QueryRouteOnUi(env, false);
    if (route != AudioRoute::BuiltInSpeaker) {
      std::lock_guard<std::mutex> lock(impl->platform->mutex);
      impl->platform->speakerphone_on = false;
    }
    impl->EmitRouteChanged(AudioRouteChangeReason::Override, route);
    return nullptr;
  }

  static napi_value MakeJsCallback(napi_env env,
                                   const char* name,
                                   napi_callback fn,
                                   const std::shared_ptr<MonitorState>& state) {
    auto box = std::make_unique<CallbackBox>(CallbackBox{state});
    napi_value cb = nullptr;
    if (napi_create_function(env, name, NAPI_AUTO_LENGTH, fn, box.get(), &cb) != napi_ok || !cb) {
      ohos::js::ClearException(env);
      return nullptr;
    }
    if (napi_add_finalizer(
            env, cb, box.get(),
            [](napi_env, void* ptr, void*) { delete static_cast<CallbackBox*>(ptr); }, nullptr,
            nullptr) != napi_ok) {
      ohos::js::ClearException(env);
      return nullptr;
    }
    box.release();
    return cb;
  }

  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;
  bool speakerphone_on = false;
  std::shared_ptr<MonitorState> monitor;
};

bool AudioSession::IsSupported() {
  if (!ohos::IsInitialized())
    return false;
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value audio_module = nullptr;
    napi_value get_mgr = nullptr;
    supported = ohos::js::Module(env, "@ohos.multimedia.audio", audio_module) && audio_module &&
                ohos::js::Property(env, audio_module, "getAudioManager", get_mgr) && get_mgr;
  });
  return supported;
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() {
  StopListening();
}

bool AudioSession::Impl::Configure(AudioSessionCategory category, bool duck_others) {
  bool was_active = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->category = category;
    platform->duck_others = duck_others;
    was_active = platform->active;
  }
  if (was_active) {
    return SetActive(true);
  }
  return true;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  AudioSessionCategory category;
  bool duck_others = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    category = platform->category;
    duck_others = platform->duck_others;
  }

  auto request = std::make_shared<ohos::SdkRequest>();
  request->completed = [this, is_active](bool ok) {
    if (ok) {
      std::lock_guard<std::mutex> lock(platform->mutex);
      platform->active = is_active;
    }
  };

  bool submitted = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value audio_module = nullptr;
    napi_value audio_manager = nullptr;
    if (!LoadAudioModule(env, audio_module, audio_manager))
      return;

    napi_value session_manager = nullptr;
    if (!ohos::js::Call(env, audio_manager, "getSessionManager", {}, session_manager) ||
        !session_manager) {
      return;
    }

    if (is_active) {
      napi_value strategy = nullptr;
      if (napi_create_object(env, &strategy) != napi_ok || !strategy)
        return;
      const int32_t mode = ConcurrencyModeFor(category, duck_others);
      napi_value mode_val = nullptr;
      napi_create_int32(env, mode, &mode_val);
      napi_set_named_property(env, strategy, "concurrencyMode", mode_val);
      submitted = request->Start(env, "activateAudioSession", session_manager, {strategy});
    } else {
      submitted = request->Start(env, "deactivateAudioSession", session_manager, {});
    }
  });

  const bool ok = request->Result(submitted);
  if (ok) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->active = is_active;
  }
  return ok;
}

bool AudioSession::Impl::IsActive() const {
  bool result = false;
  bool queried = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value audio_module = nullptr;
    napi_value audio_manager = nullptr;
    napi_value session_manager = nullptr;
    napi_value activated = nullptr;
    if (LoadAudioModule(env, audio_module, audio_manager) &&
        ohos::js::Call(env, audio_manager, "getSessionManager", {}, session_manager) &&
        session_manager &&
        ohos::js::Call(env, session_manager, "isAudioSessionActivated", {}, activated) &&
        activated) {
      bool value = false;
      if (napi_get_value_bool(env, activated, &value) == napi_ok) {
        result = value;
        queried = true;
      }
    }
  });
  if (queried)
    return result;
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool is_speakerphone_on) {
  auto request = std::make_shared<ohos::SdkRequest>();
  request->completed = [this, is_speakerphone_on](bool ok) {
    if (ok) {
      std::lock_guard<std::mutex> lock(platform->mutex);
      platform->speakerphone_on = is_speakerphone_on;
    }
  };

  bool submitted = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value audio_module = nullptr;
    napi_value audio_manager = nullptr;
    if (!LoadAudioModule(env, audio_module, audio_manager))
      return;
    napi_value routing_manager = nullptr;
    if (!ohos::js::Call(env, audio_manager, "getRoutingManager", {}, routing_manager) ||
        !routing_manager) {
      return;
    }

    const int32_t speaker_enum =
        ReadEnumInt(env, audio_module, "CommunicationDeviceType", "SPEAKER", kCommDeviceSpeaker);
    napi_value device_type = nullptr;
    napi_value active_val = nullptr;
    napi_create_int32(env, speaker_enum, &device_type);
    napi_get_boolean(env, is_speakerphone_on, &active_val);
    submitted = request->Start(env, "setCommunicationDevice", routing_manager,
                               {device_type, active_val});
  });

  const bool ok = request->Result(submitted);
  if (ok) {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->speakerphone_on = is_speakerphone_on;
  }
  return ok;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  bool result = false;
  bool queried = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value audio_module = nullptr;
    napi_value audio_manager = nullptr;
    napi_value routing_manager = nullptr;
    if (!LoadAudioModule(env, audio_module, audio_manager) ||
        !ohos::js::Call(env, audio_manager, "getRoutingManager", {}, routing_manager) ||
        !routing_manager) {
      return;
    }
    const int32_t speaker_enum =
        ReadEnumInt(env, audio_module, "CommunicationDeviceType", "SPEAKER", kCommDeviceSpeaker);
    napi_value device_type = nullptr;
    napi_create_int32(env, speaker_enum, &device_type);
    napi_value active_val = nullptr;
    if (ohos::js::Call(env, routing_manager, "isCommunicationDeviceActiveSync", {device_type},
                       active_val) &&
        active_val) {
      bool value = false;
      if (napi_get_value_bool(env, active_val, &value) == napi_ok) {
        result = value;
        queried = true;
      }
    }
  });
  if (queried)
    return result;
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->speakerphone_on;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  bool speaker_on = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    speaker_on = platform->speakerphone_on;
  }
  AudioRoute route = AudioRoute::Unknown;
  ohos::WithEnvironment([&](napi_env env) { route = QueryRouteOnUi(env, speaker_on); });
  return route;
}

void AudioSession::Impl::StartListening() {
  if (!ohos::IsInitialized())
    return;

  std::shared_ptr<Platform::MonitorState> state;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->monitor)
      return;
    state = std::make_shared<Platform::MonitorState>();
    state->impl = this;
    state->generation = ohos::EnvironmentGeneration();
    platform->monitor = state;
  }

  state->cleanup_token = ohos::AddEnvironmentCleanup(state->generation, [this, state]() {
    state->active.store(false, std::memory_order_release);
    Platform::CleanupMonitorOnUi(state, false);
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->monitor == state) {
      platform->monitor.reset();
    }
  });

  ohos::WithEnvironment([state](napi_env env) {
    if (!state->active.load(std::memory_order_acquire))
      return;
    napi_value audio_module = nullptr;
    napi_value audio_manager = nullptr;
    if (!LoadAudioModule(env, audio_module, audio_manager))
      return;

    state->env = env;

    napi_value session_manager = nullptr;
    if (ohos::js::Call(env, audio_manager, "getSessionManager", {}, session_manager) &&
        session_manager) {
      napi_create_reference(env, session_manager, 1, &state->session_manager_ref);
      napi_value cb = Platform::MakeJsCallback(env, "nativeapi.audioSessionDeactivated",
                                               Platform::OnSessionDeactivated, state);
      if (cb) {
        napi_value event_name = ohos::js::CreateString(env, "audioSessionDeactivated");
        napi_value ignored = nullptr;
        if (event_name && ohos::js::Call(env, session_manager, "on", {event_name, cb}, ignored)) {
          napi_create_reference(env, cb, 1, &state->deactivated_cb_ref);
        }
      }
    }

    napi_value routing_manager = nullptr;
    if (ohos::js::Call(env, audio_manager, "getRoutingManager", {}, routing_manager) &&
        routing_manager) {
      napi_create_reference(env, routing_manager, 1, &state->routing_manager_ref);

      const int32_t output_flag =
          ReadEnumInt(env, audio_module, "DeviceFlag", "OUTPUT_DEVICES_FLAG", kDeviceFlagOutput);
      napi_value flag_val = nullptr;
      napi_create_int32(env, output_flag, &flag_val);

      napi_value dev_cb =
          Platform::MakeJsCallback(env, "nativeapi.deviceChange", Platform::OnDeviceChange, state);
      if (dev_cb) {
        napi_value event_name = ohos::js::CreateString(env, "deviceChange");
        napi_value ignored = nullptr;
        if (event_name &&
            ohos::js::Call(env, routing_manager, "on", {event_name, flag_val, dev_cb}, ignored)) {
          napi_create_reference(env, dev_cb, 1, &state->device_change_cb_ref);
        }
      }

      napi_value prefer_cb = Platform::MakeJsCallback(env, "nativeapi.preferOutputChange",
                                                      Platform::OnPreferOutputChange, state);
      if (prefer_cb) {
        napi_value renderer_info = nullptr;
        if (napi_create_object(env, &renderer_info) == napi_ok && renderer_info) {
          napi_value usage_val = nullptr;
          napi_value flags_val = nullptr;
          napi_create_int32(env, kStreamUsageMusic, &usage_val);
          napi_create_int32(env, 0, &flags_val);
          napi_set_named_property(env, renderer_info, "usage", usage_val);
          napi_set_named_property(env, renderer_info, "rendererFlags", flags_val);
          napi_value event_name =
              ohos::js::CreateString(env, "preferOutputDeviceChangeForRendererInfo");
          napi_value ignored = nullptr;
          if (event_name &&
              ohos::js::Call(env, routing_manager, "on", {event_name, renderer_info, prefer_cb},
                             ignored)) {
            napi_create_reference(env, prefer_cb, 1, &state->prefer_output_cb_ref);
          }
        }
      }
    }
  });
}

void AudioSession::Impl::StopListening() {
  std::shared_ptr<Platform::MonitorState> state;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    state = std::move(platform->monitor);
  }
  if (!state)
    return;
  state->active.store(false, std::memory_order_release);
  if (state->cleanup_token) {
    ohos::RemoveEnvironmentCleanup(state->cleanup_token);
    state->cleanup_token = 0;
  }
  ohos::WithEnvironment([state](napi_env) { Platform::CleanupMonitorOnUi(state, true); });
}

}  // namespace nativeapi
