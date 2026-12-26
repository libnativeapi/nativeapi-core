#include "../../foundation/log.h"
#include "../../image.h"
#include "../../media_session_impl.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <multimedia/image_framework/image/pixelmap_native.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace nativeapi {
namespace {

constexpr int32_t kWantAgentOperationStartAbility = 2;
constexpr int32_t kWantAgentFlagUpdatePresent = 1;
constexpr int32_t kBackgroundModeAudioPlayback = 2;

int64_t CurrentEpochMillis() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

int32_t ReadEnumInt(napi_env env,
                    napi_value module,
                    const char* enum_name,
                    const char* member_name,
                    int32_t fallback) {
  napi_value enum_obj = nullptr;
  int32_t value = fallback;
  if (ohos::js::Property(env, module, enum_name, enum_obj) && enum_obj &&
      ohos::js::Int32Property(env, enum_obj, member_name, value)) {
    return value;
  }
  return fallback;
}

napi_value ConvertImageToNapiPixelMap(napi_env env, const std::shared_ptr<Image>& artwork) {
  if (!env || !artwork)
    return nullptr;
  auto* source = static_cast<OH_PixelmapNative*>(artwork->GetNativeObject());
  if (!source)
    return nullptr;
  OH_PixelmapNative* copy = nullptr;
  const auto scale_status = OH_PixelmapNative_CreateScaledPixelMap(source, &copy, 1.0f, 1.0f);
  if (scale_status != IMAGE_SUCCESS || !copy) {
    NATIVEAPI_LOG_WARN("MediaSession",
                       "OH_PixelmapNative_CreateScaledPixelMap failed, status=" << scale_status);
    return nullptr;
  }
  napi_value pixels = nullptr;
  const auto converted = OH_PixelmapNative_ConvertPixelmapNativeToNapi(env, copy, &pixels);
  OH_PixelmapNative_Destroy(&copy);
  if (converted != IMAGE_SUCCESS) {
    NATIVEAPI_LOG_WARN(
        "MediaSession",
        "OH_PixelmapNative_ConvertPixelmapNativeToNapi failed, status=" << converted);
    ohos::js::ClearException(env);
    return nullptr;
  }
  return pixels;
}

void IgnorePromiseResult(napi_env env, napi_value maybe_promise, const char* op_name) {
  if (!env || !maybe_promise || !ohos::js::IsPromise(env, maybe_promise))
    return;
  const std::string op(op_name ? op_name : "avsession");
  ohos::AttachPromiseCallbacks(
      env, maybe_promise,
      [](napi_env, napi_value) {},
      [op](napi_env reject_env, napi_value err) {
        int32_t code = -1;
        ohos::js::ErrorCode(reject_env, err, code);
        NATIVEAPI_LOG_WARN("MediaSession",
                           "OHOS " << op << " rejected code=" << code
                                   << " msg=" << ohos::js::ErrorMessage(reject_env, err));
      });
}

}  // namespace

struct MediaSession::Impl::Platform {
  struct SessionState {
    std::mutex mutex;
    std::atomic<bool> alive{true};
    MediaSession::Impl* impl = nullptr;

    NowPlayingMetadata metadata;
    MediaPlaybackState playback_state = MediaPlaybackState::None;
    uint32_t enabled_commands = 0;
    bool active = false;

    // UI-thread-owned N-API state:
    napi_env env = nullptr;
    uint64_t generation = 0;
    uint64_t cleanup_token = 0;
    napi_ref session_ref = nullptr;
    bool creating_session = false;
    bool bg_task_running = false;
    bool bg_task_starting = false;
    std::unordered_map<std::string, napi_ref> command_callbacks;
  };

  struct CommandCallbackBox {
    std::shared_ptr<SessionState> state;
    std::string event_name;
  };

  std::shared_ptr<SessionState> state = std::make_shared<SessionState>();

  static void DetachAllCallbacksOnUi(const std::shared_ptr<SessionState>& st,
                                     napi_env env,
                                     napi_value session,
                                     bool call_off) {
    if (!st || !env)
      return;
    for (auto& kv : st->command_callbacks) {
      if (call_off && session && kv.second) {
        napi_value cb = nullptr;
        if (napi_get_reference_value(env, kv.second, &cb) == napi_ok && cb) {
          napi_value event_name = ohos::js::CreateString(env, kv.first);
          napi_value ignored = nullptr;
          if (event_name) {
            ohos::js::Call(env, session, "off", {event_name, cb}, ignored);
          }
        }
      }
      if (kv.second) {
        napi_delete_reference(env, kv.second);
      }
    }
    st->command_callbacks.clear();
  }

  static void StopBackgroundTaskOnUi(const std::shared_ptr<SessionState>& st,
                                     napi_env env,
                                     napi_value context) {
    if (!st || !env || !context)
      return;
    if (!st->bg_task_running && !st->bg_task_starting)
      return;
    st->bg_task_running = false;
    st->bg_task_starting = false;
    napi_value bg_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.resourceschedule.backgroundTaskManager", bg_mod) ||
        !bg_mod) {
      return;
    }
    napi_value promise = nullptr;
    if (ohos::js::Call(env, bg_mod, "stopBackgroundRunning", {context}, promise)) {
      IgnorePromiseResult(env, promise, "stopBackgroundRunning");
    }
  }

  static void UpdateBackgroundTaskOnUi(const std::shared_ptr<SessionState>& st,
                                       napi_env env,
                                       napi_value context) {
    if (!st || !env || !context)
      return;

    bool want_running = false;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      want_running = st->active && st->playback_state == MediaPlaybackState::Playing;
    }

    if (!want_running) {
      StopBackgroundTaskOnUi(st, env, context);
      return;
    }
    if (st->bg_task_running || st->bg_task_starting)
      return;

    napi_value bg_mod = nullptr;
    napi_value want_agent_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.resourceschedule.backgroundTaskManager", bg_mod) ||
        !bg_mod || !ohos::js::Module(env, "@ohos.app.ability.wantAgent", want_agent_mod) ||
        !want_agent_mod) {
      return;
    }

    napi_value ability_info = nullptr;
    if (!ohos::js::Property(env, context, "abilityInfo", ability_info) || !ability_info)
      return;
    const std::string bundle_name = ohos::js::StringProperty(env, ability_info, "bundleName");
    const std::string ability_name = ohos::js::StringProperty(env, ability_info, "name");
    if (bundle_name.empty() || ability_name.empty())
      return;

    napi_value want_obj = nullptr;
    napi_value wants_arr = nullptr;
    napi_value flags_arr = nullptr;
    napi_value info_obj = nullptr;
    if (napi_create_object(env, &want_obj) != napi_ok ||
        napi_create_array_with_length(env, 1, &wants_arr) != napi_ok ||
        napi_create_array_with_length(env, 1, &flags_arr) != napi_ok ||
        napi_create_object(env, &info_obj) != napi_ok) {
      ohos::js::ClearException(env);
      return;
    }

    napi_set_named_property(env, want_obj, "bundleName", ohos::js::CreateString(env, bundle_name));
    napi_set_named_property(env, want_obj, "abilityName",
                            ohos::js::CreateString(env, ability_name));
    napi_set_element(env, wants_arr, 0, want_obj);

    const int32_t op_type = ReadEnumInt(env, want_agent_mod, "OperationType", "START_ABILITY",
                                        kWantAgentOperationStartAbility);
    const int32_t flag_val = ReadEnumInt(env, want_agent_mod, "WantAgentFlags",
                                         "UPDATE_PRESENT_FLAG", kWantAgentFlagUpdatePresent);
    napi_value js_op = nullptr;
    napi_value js_req = nullptr;
    napi_value js_flag = nullptr;
    napi_create_int32(env, op_type, &js_op);
    napi_create_int32(env, 0, &js_req);
    napi_create_int32(env, flag_val, &js_flag);
    napi_set_element(env, flags_arr, 0, js_flag);

    napi_set_named_property(env, info_obj, "wants", wants_arr);
    napi_set_named_property(env, info_obj, "actionType", js_op);
    napi_set_named_property(env, info_obj, "requestCode", js_req);
    napi_set_named_property(env, info_obj, "actionFlags", flags_arr);

    napi_value agent_promise = nullptr;
    if (!ohos::js::Call(env, want_agent_mod, "getWantAgent", {info_obj}, agent_promise) ||
        !ohos::js::IsPromise(env, agent_promise)) {
      return;
    }

    st->bg_task_starting = true;
    std::weak_ptr<SessionState> weak_st = st;
    ohos::AttachPromiseCallbacks(
        env, agent_promise,
        [weak_st](napi_env, napi_value want_agent) {
          auto locked = weak_st.lock();
          if (!locked || !locked->alive.load(std::memory_order_acquire))
            return;
          bool still_want = false;
          {
            std::lock_guard<std::mutex> lock(locked->mutex);
            still_want = locked->active && locked->playback_state == MediaPlaybackState::Playing;
          }
          if (!still_want) {
            locked->bg_task_starting = false;
            return;
          }
          ohos::WithContext([locked, want_agent](napi_env ctx_env, napi_value ctx) {
            napi_value bg = nullptr;
            if (!ohos::js::Module(ctx_env, "@ohos.resourceschedule.backgroundTaskManager", bg) ||
                !bg) {
              locked->bg_task_starting = false;
              return;
            }
            const int32_t audio_mode = ReadEnumInt(ctx_env, bg, "BackgroundMode", "AUDIO_PLAYBACK",
                                                   kBackgroundModeAudioPlayback);
            napi_value js_mode = nullptr;
            napi_create_int32(ctx_env, audio_mode, &js_mode);
            napi_value start_promise = nullptr;
            if (!ohos::js::Call(ctx_env, bg, "startBackgroundRunning",
                                {ctx, js_mode, want_agent}, start_promise) ||
                !ohos::js::IsPromise(ctx_env, start_promise)) {
              locked->bg_task_starting = false;
              return;
            }
            std::weak_ptr<SessionState> weak_inner = locked;
            ohos::AttachPromiseCallbacks(
                ctx_env, start_promise,
                [weak_inner](napi_env, napi_value) {
                  if (auto s = weak_inner.lock()) {
                    s->bg_task_starting = false;
                    bool keep = false;
                    {
                      std::lock_guard<std::mutex> lock(s->mutex);
                      keep = s->active && s->playback_state == MediaPlaybackState::Playing;
                    }
                    s->bg_task_running = true;
                    if (!keep) {
                      ohos::WithContext([s](napi_env cenv, napi_value cval) {
                        StopBackgroundTaskOnUi(s, cenv, cval);
                      });
                    }
                  }
                },
                [weak_inner](napi_env rej_env, napi_value err) {
                  if (auto s = weak_inner.lock()) {
                    s->bg_task_starting = false;
                    s->bg_task_running = false;
                  }
                  int32_t code = -1;
                  ohos::js::ErrorCode(rej_env, err, code);
                  // Permission ohos.permission.KEEP_BACKGROUND_RUNNING is optional; log and continue.
                  NATIVEAPI_LOG_INFO(
                      "MediaSession",
                      "OHOS startBackgroundRunning(AUDIO_PLAYBACK) not granted/failed code="
                          << code);
                },
                [weak_inner]() {
                  if (auto s = weak_inner.lock()) {
                    s->bg_task_starting = false;
                  }
                });
          });
        },
        [weak_st](napi_env, napi_value) {
          if (auto s = weak_st.lock()) {
            s->bg_task_starting = false;
          }
        },
        [weak_st]() {
          if (auto s = weak_st.lock()) {
            s->bg_task_starting = false;
          }
        });
  }

  static napi_value OnCommandCallback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value arg = nullptr;
    void* data = nullptr;
    if (napi_get_cb_info(env, info, &argc, &arg, nullptr, &data) != napi_ok || !data)
      return nullptr;

    auto* box = static_cast<CommandCallbackBox*>(data);
    if (!box->state || !box->state->alive.load(std::memory_order_acquire))
      return nullptr;

    uint32_t mask = 0;
    MediaSession::Impl* impl = nullptr;
    {
      std::lock_guard<std::mutex> lock(box->state->mutex);
      mask = box->state->enabled_commands;
      impl = box->state->impl;
    }
    if (!impl)
      return nullptr;

    const std::string& ev = box->event_name;
    MediaRemoteCommand cmd = MediaRemoteCommand::None;
    double seek_seconds = 0.0;

    auto has = [mask](MediaRemoteCommand c) {
      return (mask & media_session_internal::CommandMaskBit(c)) != 0;
    };

    if (ev == "play") {
      if (has(MediaRemoteCommand::Play)) {
        cmd = MediaRemoteCommand::Play;
      } else if (has(MediaRemoteCommand::TogglePlayPause)) {
        cmd = MediaRemoteCommand::TogglePlayPause;
      }
    } else if (ev == "pause") {
      if (has(MediaRemoteCommand::Pause)) {
        cmd = MediaRemoteCommand::Pause;
      } else if (has(MediaRemoteCommand::TogglePlayPause)) {
        cmd = MediaRemoteCommand::TogglePlayPause;
      }
    } else if (ev == "stop") {
      if (has(MediaRemoteCommand::Stop))
        cmd = MediaRemoteCommand::Stop;
    } else if (ev == "playNext") {
      if (has(MediaRemoteCommand::NextTrack))
        cmd = MediaRemoteCommand::NextTrack;
    } else if (ev == "playPrevious") {
      if (has(MediaRemoteCommand::PreviousTrack))
        cmd = MediaRemoteCommand::PreviousTrack;
    } else if (ev == "fastForward") {
      if (has(MediaRemoteCommand::SeekForward)) {
        cmd = MediaRemoteCommand::SeekForward;
        if (argc >= 1 && arg) {
          double secs = 0.0;
          if (napi_get_value_double(env, arg, &secs) == napi_ok) {
            seek_seconds = secs;
          } else {
            ohos::js::ClearException(env);
          }
        }
      }
    } else if (ev == "rewind") {
      if (has(MediaRemoteCommand::SeekBackward)) {
        cmd = MediaRemoteCommand::SeekBackward;
        if (argc >= 1 && arg) {
          double secs = 0.0;
          if (napi_get_value_double(env, arg, &secs) == napi_ok) {
            seek_seconds = secs;
          } else {
            ohos::js::ClearException(env);
          }
        }
      }
    } else if (ev == "seek") {
      if (has(MediaRemoteCommand::SeekTo)) {
        cmd = MediaRemoteCommand::SeekTo;
        if (argc >= 1 && arg) {
          double ms = 0.0;
          if (napi_get_value_double(env, arg, &ms) == napi_ok) {
            seek_seconds = ms > 0.0 ? ms / 1000.0 : 0.0;
          } else {
            ohos::js::ClearException(env);
          }
        }
      }
    }

    if (cmd != MediaRemoteCommand::None) {
      impl->EmitRemoteCommand(cmd, seek_seconds);
    }
    return nullptr;
  }

  static void SyncCommandsOnUi(const std::shared_ptr<SessionState>& st,
                               napi_env env,
                               napi_value session) {
    if (!st || !env || !session)
      return;
    uint32_t mask = 0;
    bool active = false;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      mask = st->enabled_commands;
      active = st->active;
    }

    auto has = [mask](MediaRemoteCommand c) {
      return (mask & media_session_internal::CommandMaskBit(c)) != 0;
    };

    const std::pair<const char*, bool> bindings[] = {
        {"play", active && (has(MediaRemoteCommand::Play) || has(MediaRemoteCommand::TogglePlayPause))},
        {"pause", active && (has(MediaRemoteCommand::Pause) || has(MediaRemoteCommand::TogglePlayPause))},
        {"stop", active && has(MediaRemoteCommand::Stop)},
        {"playNext", active && has(MediaRemoteCommand::NextTrack)},
        {"playPrevious", active && has(MediaRemoteCommand::PreviousTrack)},
        {"fastForward", active && has(MediaRemoteCommand::SeekForward)},
        {"rewind", active && has(MediaRemoteCommand::SeekBackward)},
        {"seek", active && has(MediaRemoteCommand::SeekTo)},
    };

    for (const auto& entry : bindings) {
      const std::string name(entry.first);
      const bool want = entry.second;
      auto it = st->command_callbacks.find(name);
      if (want && it == st->command_callbacks.end()) {
        auto box = std::make_unique<CommandCallbackBox>(CommandCallbackBox{st, name});
        napi_value cb = nullptr;
        if (napi_create_function(env, name.c_str(), NAPI_AUTO_LENGTH, OnCommandCallback, box.get(),
                                 &cb) != napi_ok ||
            napi_add_finalizer(
                env, cb, box.get(),
                [](napi_env, void* p, void*) { delete static_cast<CommandCallbackBox*>(p); },
                nullptr, nullptr) != napi_ok) {
          ohos::js::ClearException(env);
          continue;
        }
        box.release();
        napi_value event_name = ohos::js::CreateString(env, name);
        napi_value ignored = nullptr;
        if (event_name && ohos::js::Call(env, session, "on", {event_name, cb}, ignored)) {
          napi_ref ref = nullptr;
          if (napi_create_reference(env, cb, 1, &ref) == napi_ok && ref) {
            st->command_callbacks.emplace(name, ref);
          }
        }
      } else if (!want && it != st->command_callbacks.end()) {
        napi_value cb = nullptr;
        if (it->second && napi_get_reference_value(env, it->second, &cb) == napi_ok && cb) {
          napi_value event_name = ohos::js::CreateString(env, name);
          napi_value ignored = nullptr;
          if (event_name) {
            ohos::js::Call(env, session, "off", {event_name, cb}, ignored);
          }
        }
        if (it->second) {
          napi_delete_reference(env, it->second);
        }
        st->command_callbacks.erase(it);
      }
    }
  }

  static void PushMetadataOnUi(const std::shared_ptr<SessionState>& st,
                               napi_env env,
                               napi_value session) {
    if (!st || !env || !session)
      return;
    NowPlayingMetadata meta;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      meta = st->metadata;
    }

    napi_value obj = nullptr;
    if (napi_create_object(env, &obj) != napi_ok || !obj) {
      ohos::js::ClearException(env);
      return;
    }
    napi_set_named_property(env, obj, "assetId",
                            ohos::js::CreateString(env, "nativeapi.now_playing"));
    if (!meta.title.empty()) {
      napi_set_named_property(env, obj, "title", ohos::js::CreateString(env, meta.title));
    }
    if (!meta.artist.empty()) {
      napi_set_named_property(env, obj, "artist", ohos::js::CreateString(env, meta.artist));
    }
    if (!meta.album.empty()) {
      napi_set_named_property(env, obj, "album", ohos::js::CreateString(env, meta.album));
    }
    if (meta.duration_seconds > 0.0) {
      napi_value dur = nullptr;
      napi_create_int64(env, media_session_internal::SecondsToMilliseconds(meta.duration_seconds),
                        &dur);
      if (dur)
        napi_set_named_property(env, obj, "duration", dur);
    }
    if (meta.artwork) {
      napi_value pixelmap = ConvertImageToNapiPixelMap(env, meta.artwork);
      if (pixelmap) {
        napi_set_named_property(env, obj, "mediaImage", pixelmap);
      }
    }

    napi_value promise = nullptr;
    if (ohos::js::Call(env, session, "setAVMetadata", {obj}, promise)) {
      IgnorePromiseResult(env, promise, "setAVMetadata");
    }
  }

  static void PushPlaybackStateOnUi(const std::shared_ptr<SessionState>& st,
                                    napi_env env,
                                    napi_value session) {
    if (!st || !env || !session)
      return;
    NowPlayingMetadata meta;
    MediaPlaybackState pb = MediaPlaybackState::None;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      meta = st->metadata;
      pb = st->playback_state;
    }

    napi_value obj = nullptr;
    napi_value pos_obj = nullptr;
    if (napi_create_object(env, &obj) != napi_ok ||
        napi_create_object(env, &pos_obj) != napi_ok) {
      ohos::js::ClearException(env);
      return;
    }

    napi_value js_state = nullptr;
    napi_create_int32(env, media_session_internal::OhosPlaybackStateCode(pb), &js_state);
    if (js_state)
      napi_set_named_property(env, obj, "state", js_state);

    napi_value js_speed = ohos::js::Number(
        env, media_session_internal::EffectivePlaybackRate(pb, meta.playback_rate));
    if (js_speed)
      napi_set_named_property(env, obj, "speed", js_speed);

    napi_value js_elapsed = nullptr;
    napi_value js_updated = nullptr;
    napi_create_int64(env, media_session_internal::SecondsToMilliseconds(meta.elapsed_seconds),
                      &js_elapsed);
    napi_create_int64(env, CurrentEpochMillis(), &js_updated);
    if (js_elapsed)
      napi_set_named_property(env, pos_obj, "elapsedTime", js_elapsed);
    if (js_updated)
      napi_set_named_property(env, pos_obj, "updateTime", js_updated);
    napi_set_named_property(env, obj, "position", pos_obj);

    if (meta.duration_seconds > 0.0) {
      napi_value js_dur = nullptr;
      napi_create_int64(env, media_session_internal::SecondsToMilliseconds(meta.duration_seconds),
                        &js_dur);
      if (js_dur)
        napi_set_named_property(env, obj, "duration", js_dur);
    }

    napi_value promise = nullptr;
    if (ohos::js::Call(env, session, "setAVPlaybackState", {obj}, promise)) {
      IgnorePromiseResult(env, promise, "setAVPlaybackState");
    }
  }

  static void PushActiveOnUi(const std::shared_ptr<SessionState>& st,
                             napi_env env,
                             napi_value session) {
    if (!st || !env || !session)
      return;
    bool active = false;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      active = st->active;
    }
    napi_value promise = nullptr;
    const char* method = active ? "activate" : "deactivate";
    if (ohos::js::Call(env, session, method, {}, promise)) {
      IgnorePromiseResult(env, promise, method);
    }
  }

  static void FlushAllOnUi(const std::shared_ptr<SessionState>& st,
                           napi_env env,
                           napi_value context) {
    if (!st || !env || !st->session_ref)
      return;
    napi_value session = nullptr;
    if (napi_get_reference_value(env, st->session_ref, &session) != napi_ok || !session)
      return;
    SyncCommandsOnUi(st, env, session);
    PushMetadataOnUi(st, env, session);
    PushPlaybackStateOnUi(st, env, session);
    PushActiveOnUi(st, env, session);
    if (context) {
      UpdateBackgroundTaskOnUi(st, env, context);
    }
  }

  static void CleanupEnvironmentOnUi(const std::shared_ptr<SessionState>& st, bool destroy_session) {
    if (!st)
      return;
    napi_env env = st->env;
    if (env) {
      napi_value session = nullptr;
      if (st->session_ref) {
        napi_get_reference_value(env, st->session_ref, &session);
      }
      DetachAllCallbacksOnUi(st, env, session, destroy_session);
      if (destroy_session && session) {
        napi_value promise = nullptr;
        if (ohos::js::Call(env, session, "destroy", {}, promise)) {
          IgnorePromiseResult(env, promise, "destroy");
        }
      }
      if (st->session_ref) {
        napi_delete_reference(env, st->session_ref);
        st->session_ref = nullptr;
      }
    }
    st->env = nullptr;
    st->generation = 0;
    st->cleanup_token = 0;
    st->creating_session = false;
    st->bg_task_running = false;
    st->bg_task_starting = false;
  }

  static void EnsureSessionAndSyncOnUi(const std::shared_ptr<SessionState>& st,
                                       napi_env env,
                                       napi_value context) {
    if (!st || !env || !context || !st->alive.load(std::memory_order_acquire))
      return;

    const uint64_t gen = ohos::EnvironmentGeneration();
    if (st->generation != 0 && st->generation != gen) {
      CleanupEnvironmentOnUi(st, /*destroy_session=*/false);
    }

    if (st->session_ref) {
      FlushAllOnUi(st, env, context);
      return;
    }
    if (st->creating_session)
      return;

    napi_value av_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.multimedia.avsession", av_mod) || !av_mod)
      return;

    napi_value tag = ohos::js::CreateString(env, "nativeapi.media_session");
    napi_value type = ohos::js::CreateString(env, "audio");
    napi_value promise = nullptr;
    if (!tag || !type ||
        !ohos::js::Call(env, av_mod, "createAVSession", {context, tag, type}, promise) ||
        !ohos::js::IsPromise(env, promise)) {
      return;
    }

    st->env = env;
    st->generation = gen;
    st->creating_session = true;
    if (st->cleanup_token == 0 && gen != 0) {
      std::weak_ptr<SessionState> weak_cleanup = st;
      st->cleanup_token = ohos::AddEnvironmentCleanup(gen, [weak_cleanup]() {
        if (auto s = weak_cleanup.lock()) {
          CleanupEnvironmentOnUi(s, /*destroy_session=*/false);
        }
      });
    }

    std::weak_ptr<SessionState> weak_st = st;
    ohos::AttachPromiseCallbacks(
        env, promise,
        [weak_st](napi_env res_env, napi_value created_session) {
          auto locked = weak_st.lock();
          if (!locked)
            return;
          locked->creating_session = false;
          if (!locked->alive.load(std::memory_order_acquire) || !created_session) {
            if (created_session) {
              napi_value p = nullptr;
              if (ohos::js::Call(res_env, created_session, "destroy", {}, p)) {
                IgnorePromiseResult(res_env, p, "destroy");
              }
            }
            return;
          }
          napi_ref ref = nullptr;
          if (napi_create_reference(res_env, created_session, 1, &ref) != napi_ok || !ref) {
            ohos::js::ClearException(res_env);
            return;
          }
          locked->session_ref = ref;
          ohos::WithContext([locked](napi_env ctx_env, napi_value ctx) {
            FlushAllOnUi(locked, ctx_env, ctx);
          });
        },
        [weak_st](napi_env rej_env, napi_value err) {
          if (auto locked = weak_st.lock()) {
            locked->creating_session = false;
          }
          int32_t code = -1;
          ohos::js::ErrorCode(rej_env, err, code);
          NATIVEAPI_LOG_WARN("MediaSession",
                             "OHOS createAVSession rejected code=" << code);
        },
        [weak_st]() {
          if (auto locked = weak_st.lock()) {
            locked->creating_session = false;
          }
        });
  }
};

bool MediaSession::IsSupported() {
  if (!ohos::IsInitialized())
    return false;
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value av_mod = nullptr;
    napi_value create_fn = nullptr;
    supported = ohos::js::Module(env, "@ohos.multimedia.avsession", av_mod) && av_mod &&
                ohos::js::Property(env, av_mod, "createAVSession", create_fn) && create_fn;
  });
  return supported;
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state->impl = this;
}

MediaSession::Impl::~Impl() {
  if (!platform || !platform->state)
    return;
  auto st = platform->state;
  st->alive.store(false, std::memory_order_release);
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->impl = nullptr;
    st->active = false;
  }
  if (st->cleanup_token != 0) {
    ohos::RemoveEnvironmentCleanup(st->cleanup_token);
    st->cleanup_token = 0;
  }
  ohos::WithContext([st](napi_env env, napi_value ctx) {
    Platform::StopBackgroundTaskOnUi(st, env, ctx);
    Platform::CleanupEnvironmentOnUi(st, /*destroy_session=*/true);
  });
}

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata& metadata) {
  auto st = platform->state;
  bool should_sync = false;
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->metadata = metadata;
    should_sync = st->active;
  }
  if (should_sync) {
    ohos::WithContext([st](napi_env env, napi_value ctx) {
      Platform::EnsureSessionAndSyncOnUi(st, env, ctx);
    });
  }
}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState playback_state) {
  auto st = platform->state;
  bool should_sync = false;
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->playback_state = playback_state;
    should_sync = st->active;
  }
  if (should_sync) {
    ohos::WithContext([st](napi_env env, napi_value ctx) {
      Platform::EnsureSessionAndSyncOnUi(st, env, ctx);
    });
  }
}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_state;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return;
  auto st = platform->state;
  bool should_sync = false;
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    if (is_enabled) {
      st->enabled_commands |= bit;
    } else {
      st->enabled_commands &= ~bit;
    }
    should_sync = st->active;
  }
  if (should_sync) {
    ohos::WithContext([st](napi_env env, napi_value ctx) {
      Platform::EnsureSessionAndSyncOnUi(st, env, ctx);
    });
  }
}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand command) const {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return false;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return (platform->state->enabled_commands & bit) != 0;
}

bool MediaSession::Impl::SetActive(bool is_active) {
  if (!MediaSession::IsSupported())
    return false;
  auto st = platform->state;
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->active = is_active;
  }
  bool dispatched = ohos::WithContext([st, is_active](napi_env env, napi_value ctx) {
    if (is_active) {
      Platform::EnsureSessionAndSyncOnUi(st, env, ctx);
    } else {
      if (st->session_ref) {
        Platform::FlushAllOnUi(st, env, ctx);
      } else {
        Platform::StopBackgroundTaskOnUi(st, env, ctx);
      }
    }
  });
  if (!dispatched && is_active) {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->active = false;
    return false;
  }
  return true;
}

bool MediaSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->active;
}

void MediaSession::Impl::Clear() {
  auto st = platform->state;
  {
    std::lock_guard<std::mutex> lock(st->mutex);
    st->metadata = NowPlayingMetadata{};
    st->playback_state = MediaPlaybackState::None;
    st->active = false;
  }
  ohos::WithContext([st](napi_env env, napi_value ctx) {
    Platform::StopBackgroundTaskOnUi(st, env, ctx);
    if (st->session_ref) {
      Platform::FlushAllOnUi(st, env, ctx);
    }
  });
}

void MediaSession::Impl::StartListening() {}

void MediaSession::Impl::StopListening() {}

}  // namespace nativeapi
