#include "../../audio_player_impl.h"
#include "../../foundation/log.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"
#include "ohos_sdk_request.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace nativeapi {
namespace {

int32_t ReadPlaybackSpeedEnum(napi_env env, const char* member_name) {
  napi_value media_module = nullptr;
  if (ohos::js::Module(env, "@ohos.multimedia.media", media_module) && media_module) {
    napi_value speed_enum = nullptr;
    int32_t value = 1;
    if (ohos::js::Property(env, media_module, "PlaybackSpeed", speed_enum) && speed_enum &&
        ohos::js::Int32Property(env, speed_enum, member_name, value)) {
      return value;
    }
  }
  // Standard @ohos.multimedia.media.PlaybackSpeed fallback values.
  const std::string name(member_name);
  if (name == "SPEED_FORWARD_0_75_X") return 0;
  if (name == "SPEED_FORWARD_1_00_X") return 1;
  if (name == "SPEED_FORWARD_1_25_X") return 2;
  if (name == "SPEED_FORWARD_1_75_X") return 3;
  if (name == "SPEED_FORWARD_2_00_X") return 4;
  if (name == "SPEED_FORWARD_0_50_X") return 5;
  if (name == "SPEED_FORWARD_1_50_X") return 6;
  return 1;
}

void ApplySpeedOnUi(napi_env env, napi_value player, double rate) {
  if (!env || !player) {
    return;
  }
  // Prefer continuous setPlaybackRate(rate) when exposed by newer API levels.
  napi_value set_rate_fn = nullptr;
  napi_valuetype fn_type = napi_undefined;
  if (ohos::js::Property(env, player, "setPlaybackRate", set_rate_fn) && set_rate_fn &&
      napi_typeof(env, set_rate_fn, &fn_type) == napi_ok && fn_type == napi_function) {
    napi_value rate_val = ohos::js::Number(env, rate);
    napi_value ignored = nullptr;
    if (rate_val && ohos::js::Call(env, player, "setPlaybackRate", {rate_val}, ignored)) {
      return;
    }
  }
  const char* preset_name = audio_player_internal::NearestOhosPlaybackSpeedName(rate);
  const int32_t preset_val = ReadPlaybackSpeedEnum(env, preset_name);
  napi_value arg = nullptr;
  if (napi_create_int32(env, preset_val, &arg) == napi_ok && arg) {
    napi_value ignored = nullptr;
    ohos::js::Call(env, player, "setSpeed", {arg}, ignored);
  }
}

void ApplyVolumeOnUi(napi_env env, napi_value player, double volume) {
  if (!env || !player) {
    return;
  }
  napi_value arg = ohos::js::Number(env, volume);
  if (arg) {
    napi_value ignored = nullptr;
    ohos::js::Call(env, player, "setVolume", {arg}, ignored);
  }
}

void ApplyLoopingOnUi(napi_env env, napi_value player, bool looping) {
  if (!env || !player) {
    return;
  }
  napi_value val = nullptr;
  if (napi_get_boolean(env, looping, &val) == napi_ok && val) {
    if (napi_set_named_property(env, player, "loop", val) != napi_ok) {
      ohos::js::ClearException(env);
    }
  }
}

void SeekOnUi(napi_env env, napi_value player, double seconds) {
  if (!env || !player) {
    return;
  }
  const int32_t ms = static_cast<int32_t>(std::llround(seconds * 1000.0));
  napi_value arg = nullptr;
  if (napi_create_int32(env, ms < 0 ? 0 : ms, &arg) == napi_ok && arg) {
    napi_value ignored = nullptr;
    ohos::js::Call(env, player, "seek", {arg}, ignored);
  }
}

void CallAvPlayerVoid(napi_env env, napi_value player, const char* method) {
  if (!env || !player) {
    return;
  }
  napi_value ignored = nullptr;
  ohos::js::Call(env, player, method, {}, ignored);
}

struct OhosPlayerState {
  explicit OhosPlayerState(audio_player_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  audio_player_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  uint64_t generation = 0;

  AudioPlayerState state = AudioPlayerState::Idle;
  double volume = 1.0;
  double playback_rate = 1.0;
  bool is_looping = false;
  double duration = 0.0;
  double position = 0.0;

  bool prepared = false;
  bool pending_play = false;
  bool has_pending_seek = false;
  double pending_seek_seconds = 0.0;

  int open_fd = -1;

  // UI-thread owned N-API references.
  napi_env env = nullptr;
  uint64_t cleanup_token = 0;
  napi_ref player_ref = nullptr;
  napi_ref state_cb_ref = nullptr;
  napi_ref error_cb_ref = nullptr;
  napi_ref duration_cb_ref = nullptr;
  napi_ref time_cb_ref = nullptr;

  void CloseFdLocked() {
    if (open_fd >= 0) {
      ::close(open_fd);
      open_fd = -1;
    }
  }

  void TransitionLocked(AudioPlayerState next, bool& should_emit) {
    if (state != next) {
      state = next;
      should_emit = alive;
    } else {
      should_emit = false;
    }
  }
};

struct CallbackBox {
  std::shared_ptr<OhosPlayerState> state;
  uint64_t generation = 0;
};

napi_value MakeCallback(napi_env env,
                        const char* name,
                        napi_callback fn,
                        const std::shared_ptr<OhosPlayerState>& state,
                        uint64_t generation) {
  auto box = std::make_unique<CallbackBox>(CallbackBox{state, generation});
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

void ReleasePlayerOnUi(const std::shared_ptr<OhosPlayerState>& state, bool call_release) {
  if (!state) {
    return;
  }
  napi_env env = nullptr;
  uint64_t cleanup_token = 0;
  napi_ref player_ref = nullptr;
  napi_ref state_cb_ref = nullptr;
  napi_ref error_cb_ref = nullptr;
  napi_ref duration_cb_ref = nullptr;
  napi_ref time_cb_ref = nullptr;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    env = state->env;
    cleanup_token = state->cleanup_token;
    player_ref = state->player_ref;
    state_cb_ref = state->state_cb_ref;
    error_cb_ref = state->error_cb_ref;
    duration_cb_ref = state->duration_cb_ref;
    time_cb_ref = state->time_cb_ref;
    state->cleanup_token = 0;
    state->player_ref = nullptr;
    state->state_cb_ref = nullptr;
    state->error_cb_ref = nullptr;
    state->duration_cb_ref = nullptr;
    state->time_cb_ref = nullptr;
    state->env = nullptr;
    state->CloseFdLocked();
  }
  if (cleanup_token != 0) {
    ohos::RemoveEnvironmentCleanup(cleanup_token);
  }
  if (!env) {
    return;
  }

  napi_value player = nullptr;
  if (player_ref && napi_get_reference_value(env, player_ref, &player) == napi_ok && player) {
    auto off_event = [&](const char* event_name, napi_ref cb_ref) {
      if (!cb_ref) return;
      napi_value cb = nullptr;
      if (napi_get_reference_value(env, cb_ref, &cb) == napi_ok && cb) {
        napi_value ev = ohos::js::CreateString(env, event_name);
        napi_value ignored = nullptr;
        if (ev) {
          ohos::js::Call(env, player, "off", {ev, cb}, ignored);
        }
      }
    };
    if (call_release) {
      off_event("stateChange", state_cb_ref);
      off_event("error", error_cb_ref);
      off_event("durationUpdate", duration_cb_ref);
      off_event("timeUpdate", time_cb_ref);
      CallAvPlayerVoid(env, player, "release");
    }
  }

  auto del_ref = [&](napi_ref& ref) {
    if (ref) {
      napi_delete_reference(env, ref);
      ref = nullptr;
    }
  };
  del_ref(state_cb_ref);
  del_ref(error_cb_ref);
  del_ref(duration_cb_ref);
  del_ref(time_cb_ref);
  del_ref(player_ref);
}

napi_value OnStateChange(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value arg = nullptr;
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  if (!box || !box->state || argc < 1 || !arg) {
    return nullptr;
  }

  const std::string av_state = ohos::js::String(env, arg);
  auto state = box->state;

  napi_value player = nullptr;
  double volume = 1.0;
  double rate = 1.0;
  bool looping = false;
  bool should_prepare = false;
  bool should_play = false;
  bool has_seek = false;
  double seek_seconds = 0.0;
  bool emit_state = false;
  bool emit_completed = false;
  AudioPlayerState new_state = AudioPlayerState::Idle;
  std::function<void(AudioPlayerState)> emit_state_fn;
  std::function<void()> emit_completed_fn;

  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || state->generation != box->generation) {
      return nullptr;
    }
    if (state->player_ref) {
      napi_get_reference_value(env, state->player_ref, &player);
    }
    volume = state->volume;
    rate = state->playback_rate;
    looping = state->is_looping;

    if (av_state == "initialized") {
      should_prepare = true;
    } else if (av_state == "prepared") {
      state->prepared = true;
      double dur_ms = 0.0;
      if (player && ohos::js::DoubleProperty(env, player, "duration", dur_ms) && dur_ms > 0.0) {
        state->duration = dur_ms / 1000.0;
      }
      should_play = state->pending_play;
      state->pending_play = false;
      if (state->has_pending_seek) {
        has_seek = true;
        seek_seconds =
            audio_player_internal::ClampSeekPosition(state->pending_seek_seconds, state->duration);
        state->has_pending_seek = false;
        state->position = seek_seconds;
      }
      new_state = AudioPlayerState::Ready;
      state->TransitionLocked(new_state, emit_state);
    } else if (av_state == "playing") {
      new_state = AudioPlayerState::Playing;
      state->TransitionLocked(new_state, emit_state);
    } else if (av_state == "paused") {
      if (state->state != AudioPlayerState::Ready) {
        new_state = AudioPlayerState::Paused;
        state->TransitionLocked(new_state, emit_state);
      }
    } else if (av_state == "completed") {
      if (!state->is_looping) {
        state->position = state->duration;
        new_state = AudioPlayerState::Completed;
        state->TransitionLocked(new_state, emit_state);
        emit_completed = state->alive;
      }
    } else if (av_state == "stopped") {
      state->position = 0.0;
      if (state->prepared) {
        new_state = AudioPlayerState::Ready;
        state->TransitionLocked(new_state, emit_state);
      }
    } else if (av_state == "error") {
      state->prepared = false;
      state->pending_play = false;
      new_state = AudioPlayerState::Error;
      state->TransitionLocked(new_state, emit_state);
    }
    if (emit_state) emit_state_fn = state->sink.emit_state;
    if (emit_completed) emit_completed_fn = state->sink.emit_completed;
  }

  if (should_prepare) {
    // Transition initialized -> prepared asynchronously outside state->mutex.
    if (player) {
      CallAvPlayerVoid(env, player, "prepare");
    }
    return nullptr;
  }

  if (av_state == "prepared" && player) {
    ApplyVolumeOnUi(env, player, volume);
    ApplyLoopingOnUi(env, player, looping);
    if (std::fabs(rate - 1.0) > 1e-6) {
      ApplySpeedOnUi(env, player, rate);
    }
    if (has_seek) {
      SeekOnUi(env, player, seek_seconds);
    }
    if (should_play) {
      CallAvPlayerVoid(env, player, "play");
    }
  }

  if (emit_state_fn) {
    emit_state_fn(new_state);
  }
  if (emit_completed_fn) {
    emit_completed_fn();
  }
  return nullptr;
}

napi_value OnError(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value arg = nullptr;
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  if (!box || !box->state) {
    return nullptr;
  }

  std::string message = (argc >= 1 && arg) ? ohos::js::ErrorMessage(env, arg) : "";
  if (message.empty()) {
    int32_t code = -1;
    if (argc >= 1 && arg && ohos::js::ErrorCode(env, arg, code)) {
      message = "OHOS AVPlayer error code " + std::to_string(code);
    } else {
      message = "OHOS AVPlayer playback error";
    }
  }

  bool emit_state = false;
  std::function<void(AudioPlayerState)> emit_state_fn;
  std::function<void(const std::string&)> emit_failed_fn;
  {
    std::lock_guard<std::mutex> lock(box->state->mutex);
    if (!box->state->alive || box->state->generation != box->generation) {
      return nullptr;
    }
    box->state->prepared = false;
    box->state->pending_play = false;
    box->state->TransitionLocked(AudioPlayerState::Error, emit_state);
    if (emit_state) emit_state_fn = box->state->sink.emit_state;
    emit_failed_fn = box->state->sink.emit_failed;
  }

  if (emit_state_fn) {
    emit_state_fn(AudioPlayerState::Error);
  }
  if (emit_failed_fn) {
    emit_failed_fn(message);
  }
  return nullptr;
}

napi_value OnDurationUpdate(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value arg = nullptr;
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  if (!box || !box->state || argc < 1 || !arg) {
    return nullptr;
  }
  double dur_ms = 0.0;
  if (napi_get_value_double(env, arg, &dur_ms) != napi_ok || !std::isfinite(dur_ms) || dur_ms < 0.0) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(box->state->mutex);
  if (box->state->alive && box->state->generation == box->generation) {
    box->state->duration = dur_ms / 1000.0;
  }
  return nullptr;
}

napi_value OnTimeUpdate(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value arg = nullptr;
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, &arg, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  if (!box || !box->state || argc < 1 || !arg) {
    return nullptr;
  }
  double pos_ms = 0.0;
  if (napi_get_value_double(env, arg, &pos_ms) != napi_ok || !std::isfinite(pos_ms) || pos_ms < 0.0) {
    ohos::js::ClearException(env);
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(box->state->mutex);
  if (box->state->alive && box->state->generation == box->generation) {
    box->state->position = pos_ms / 1000.0;
  }
  return nullptr;
}

}  // namespace

struct AudioPlayer::Impl::Platform {
  explicit Platform(AudioPlayer::Impl* owner_impl)
      : state(std::make_shared<OhosPlayerState>(owner_impl->MakeEventSink())) {}

  ~Platform() {
    Shutdown();
  }

  std::shared_ptr<OhosPlayerState> state;

  bool LoadSourceUrl(const std::string& av_url, int fd_to_own) {
    if (!ohos::IsInitialized()) {
      if (fd_to_own >= 0) {
        ::close(fd_to_own);
      }
      return false;
    }

    uint64_t new_gen = 0;
    bool emit_loading = false;
    std::function<void(AudioPlayerState)> emit_loading_fn;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->alive) {
        if (fd_to_own >= 0) {
          ::close(fd_to_own);
        }
        return false;
      }
      new_gen = ++state->generation;
      state->prepared = false;
      state->pending_play = false;
      state->has_pending_seek = false;
      state->duration = 0.0;
      state->position = 0.0;
      state->TransitionLocked(AudioPlayerState::Loading, emit_loading);
      if (emit_loading) emit_loading_fn = state->sink.emit_state;
    }

    if (emit_loading_fn) {
      emit_loading_fn(AudioPlayerState::Loading);
    }

    auto st = state;
    bool dispatched = ohos::WithEnvironment([st, av_url, fd_to_own, new_gen](napi_env env) {
      // Tear down any previous AVPlayer instance cleanly before creating a fresh one.
      ReleasePlayerOnUi(st, true);

      {
        std::lock_guard<std::mutex> lock(st->mutex);
        if (!st->alive || st->generation != new_gen) {
          if (fd_to_own >= 0) {
            ::close(fd_to_own);
          }
          return;
        }
        st->open_fd = fd_to_own;
      }

      napi_value media_module = nullptr;
      if (!ohos::js::Module(env, "@ohos.multimedia.media", media_module) || !media_module) {
        bool emit_err = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        std::function<void(const std::string&)> emit_failed_fn;
        {
          std::lock_guard<std::mutex> lock(st->mutex);
          if (st->alive && st->generation == new_gen) {
            st->CloseFdLocked();
            st->TransitionLocked(AudioPlayerState::Error, emit_err);
            if (emit_err) emit_state_fn = st->sink.emit_state;
            emit_failed_fn = st->sink.emit_failed;
          }
        }
        if (emit_state_fn) emit_state_fn(AudioPlayerState::Error);
        if (emit_failed_fn) emit_failed_fn("Failed to load @ohos.multimedia.media");
        return;
      }

      auto req = std::make_shared<ohos::SdkRequest>();
      req->read_result = [st, av_url, new_gen](napi_env cb_env, napi_value av_player) -> bool {
        if (!av_player) {
          return false;
        }
        {
          std::lock_guard<std::mutex> lock(st->mutex);
          if (!st->alive || st->generation != new_gen) {
            CallAvPlayerVoid(cb_env, av_player, "release");
            return false;
          }
        }

        napi_ref player_ref = nullptr;
        if (napi_create_reference(cb_env, av_player, 1, &player_ref) != napi_ok || !player_ref) {
          ohos::js::ClearException(cb_env);
          CallAvPlayerVoid(cb_env, av_player, "release");
          return false;
        }

        auto attach_listener = [&](const char* event_name, napi_callback fn, napi_ref& out_ref) {
          napi_value cb = MakeCallback(cb_env, event_name, fn, st, new_gen);
          if (!cb) return;
          if (napi_create_reference(cb_env, cb, 1, &out_ref) != napi_ok) {
            ohos::js::ClearException(cb_env);
            out_ref = nullptr;
            return;
          }
          napi_value ev = ohos::js::CreateString(cb_env, event_name);
          napi_value ignored = nullptr;
          if (ev) {
            ohos::js::Call(cb_env, av_player, "on", {ev, cb}, ignored);
          }
        };

        napi_ref state_cb_ref = nullptr;
        napi_ref error_cb_ref = nullptr;
        napi_ref duration_cb_ref = nullptr;
        napi_ref time_cb_ref = nullptr;
        attach_listener("stateChange", OnStateChange, state_cb_ref);
        attach_listener("error", OnError, error_cb_ref);
        attach_listener("durationUpdate", OnDurationUpdate, duration_cb_ref);
        attach_listener("timeUpdate", OnTimeUpdate, time_cb_ref);

        const uint64_t env_gen = ohos::EnvironmentGeneration();
        std::weak_ptr<OhosPlayerState> weak_st = st;
        const uint64_t cleanup_token = ohos::AddEnvironmentCleanup(env_gen, [weak_st]() {
          if (auto locked = weak_st.lock()) {
            ReleasePlayerOnUi(locked, false);
          }
        });

        bool committed = false;
        {
          std::lock_guard<std::mutex> lock(st->mutex);
          if (cleanup_token != 0 && st->alive && st->generation == new_gen) {
            st->env = cb_env;
            st->cleanup_token = cleanup_token;
            st->player_ref = player_ref;
            st->state_cb_ref = state_cb_ref;
            st->error_cb_ref = error_cb_ref;
            st->duration_cb_ref = duration_cb_ref;
            st->time_cb_ref = time_cb_ref;
            committed = true;
          }
        }

        if (!committed) {
          if (cleanup_token != 0) {
            ohos::RemoveEnvironmentCleanup(cleanup_token);
          }
          auto rollback_off = [&](const char* event_name, napi_ref& ref) {
            if (!ref) return;
            napi_value cb = nullptr;
            if (napi_get_reference_value(cb_env, ref, &cb) == napi_ok && cb) {
              napi_value ev = ohos::js::CreateString(cb_env, event_name);
              napi_value ignored = nullptr;
              if (ev) ohos::js::Call(cb_env, av_player, "off", {ev, cb}, ignored);
            }
            napi_delete_reference(cb_env, ref);
            ref = nullptr;
          };
          rollback_off("stateChange", state_cb_ref);
          rollback_off("error", error_cb_ref);
          rollback_off("durationUpdate", duration_cb_ref);
          rollback_off("timeUpdate", time_cb_ref);
          CallAvPlayerVoid(cb_env, av_player, "release");
          napi_delete_reference(cb_env, player_ref);
          return false;
        }

        // Setting avPlayer.url transitions AVPlayer from idle -> initialized asynchronously.
        napi_value url_val = ohos::js::CreateString(cb_env, av_url);
        if (!url_val || napi_set_named_property(cb_env, av_player, "url", url_val) != napi_ok) {
          ohos::js::ClearException(cb_env);
          ReleasePlayerOnUi(st, true);
          return false;
        }
        return true;
      };

      req->completed = [st, new_gen](bool ok) {
        if (ok) {
          return;
        }
        bool emit_err = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        std::function<void(const std::string&)> emit_failed_fn;
        {
          std::lock_guard<std::mutex> lock(st->mutex);
          if (st->alive && st->generation == new_gen && st->state == AudioPlayerState::Loading) {
            st->CloseFdLocked();
            st->TransitionLocked(AudioPlayerState::Error, emit_err);
            if (emit_err) emit_state_fn = st->sink.emit_state;
            emit_failed_fn = st->sink.emit_failed;
          }
        }
        if (emit_state_fn) emit_state_fn(AudioPlayerState::Error);
        if (emit_failed_fn) emit_failed_fn("OHOS createAVPlayer failed");
      };

      req->Start(env, "createAVPlayer", media_module, {});
    });

    if (!dispatched) {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (fd_to_own >= 0 && state->open_fd != fd_to_own) {
        ::close(fd_to_own);
      }
      state->state = AudioPlayerState::Idle;
      return false;
    }
    return true;
  }

  void Shutdown() {
    uint64_t pending_cleanup = 0;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->sink.Reset();
      ++state->generation;
    }
    auto st = state;
    if (ohos::IsInitialized()) {
      ohos::WithEnvironment([st](napi_env) { ReleasePlayerOnUi(st, true); });
    } else {
      std::lock_guard<std::mutex> lock(state->mutex);
      pending_cleanup = state->cleanup_token;
      state->cleanup_token = 0;
      state->CloseFdLocked();
    }
    if (pending_cleanup != 0) {
      ohos::RemoveEnvironmentCleanup(pending_cleanup);
    }
  }
};

bool AudioPlayer::IsSupported() {
  if (!ohos::IsInitialized()) {
    return false;
  }
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value media_module = nullptr;
    napi_value create_fn = nullptr;
    supported = ohos::js::Module(env, "@ohos.multimedia.media", media_module) && media_module &&
                ohos::js::Property(env, media_module, "createAVPlayer", create_fn) && create_fn;
  });
  return supported;
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}

AudioPlayer::Impl::~Impl() = default;

bool AudioPlayer::Impl::SetSourceFile(const std::string& file_path) {
  if (audio_player_internal::StartsWithCaseInsensitive(file_path, "fd://")) {
    return platform->LoadSourceUrl(file_path, -1);
  }
  std::string local_path = file_path;
  if (audio_player_internal::StartsWithCaseInsensitive(local_path, "file://")) {
    local_path = local_path.substr(7);
  }
  struct stat st {};
  if (stat(local_path.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) {
    return false;
  }
  const int fd = ::open(local_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return false;
  }
  return platform->LoadSourceUrl("fd://" + std::to_string(fd), fd);
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string& url) {
  return platform->LoadSourceUrl(url, -1);
}

bool AudioPlayer::Impl::Play() {
  bool restart = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (!s.alive || s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading || !s.prepared) {
      s.pending_play = true;
      return true;
    }
    if (s.state == AudioPlayerState::Playing) {
      return true;
    }
    restart = (s.state == AudioPlayerState::Completed);
  }

  auto st = platform->state;
  return ohos::WithEnvironment([st, restart](napi_env env) {
    napi_value player = nullptr;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      if (st->player_ref) {
        napi_get_reference_value(env, st->player_ref, &player);
      }
    }
    if (!player) {
      return;
    }
    if (restart) {
      SeekOnUi(env, player, 0.0);
    }
    CallAvPlayerVoid(env, player, "play");
  });
}

bool AudioPlayer::Impl::Pause() {
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    s.pending_play = false;
    if (s.state == AudioPlayerState::Paused) {
      return true;
    }
    if (s.state != AudioPlayerState::Playing) {
      return false;
    }
  }

  auto st = platform->state;
  return ohos::WithEnvironment([st](napi_env env) {
    napi_value player = nullptr;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      if (st->player_ref) {
        napi_get_reference_value(env, st->player_ref, &player);
      }
    }
    if (player) {
      CallAvPlayerVoid(env, player, "pause");
    }
  });
}

bool AudioPlayer::Impl::Stop() {
  bool cancel_loading = false;
  bool emit_state = false;
  AudioPlayerState next_state = AudioPlayerState::Ready;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle) {
      return false;
    }
    s.pending_play = false;
    s.has_pending_seek = false;
    if (s.state == AudioPlayerState::Loading || s.state == AudioPlayerState::Error || !s.prepared) {
      cancel_loading = true;
      ++s.generation;
      s.prepared = false;
      s.duration = 0.0;
      s.position = 0.0;
      next_state = AudioPlayerState::Idle;
      s.TransitionLocked(next_state, emit_state);
    } else {
      s.position = 0.0;
      next_state = AudioPlayerState::Ready;
      s.TransitionLocked(next_state, emit_state);
    }
  }

  auto st = platform->state;
  ohos::WithEnvironment([st, cancel_loading](napi_env env) {
    if (cancel_loading) {
      ReleasePlayerOnUi(st, true);
      return;
    }
    napi_value player = nullptr;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      if (st->player_ref) {
        napi_get_reference_value(env, st->player_ref, &player);
      }
    }
    if (player) {
      CallAvPlayerVoid(env, player, "pause");
      SeekOnUi(env, player, 0.0);
    }
  });

  if (emit_state) {
    EmitStateChanged(next_state);
  }
  return true;
}

bool AudioPlayer::Impl::Seek(double position_seconds) {
  double clamped = position_seconds;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading || !s.prepared) {
      s.has_pending_seek = true;
      s.pending_seek_seconds = position_seconds;
      return true;
    }
    clamped = audio_player_internal::ClampSeekPosition(position_seconds, s.duration);
    s.position = clamped;
    if (s.state == AudioPlayerState::Completed) {
      s.TransitionLocked(AudioPlayerState::Paused, emit_state);
    }
  }

  auto st = platform->state;
  ohos::WithEnvironment([st, clamped](napi_env env) {
    napi_value player = nullptr;
    {
      std::lock_guard<std::mutex> lock(st->mutex);
      if (st->player_ref) {
        napi_get_reference_value(env, st->player_ref, &player);
      }
    }
    if (player) {
      SeekOnUi(env, player, clamped);
    }
  });

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

void AudioPlayer::Impl::SetVolume(double volume) {
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->volume = volume;
  }
  auto st = platform->state;
  if (ohos::IsInitialized()) {
    ohos::WithEnvironment([st, volume](napi_env env) {
      napi_value player = nullptr;
      {
        std::lock_guard<std::mutex> lock(st->mutex);
        if (st->prepared && st->player_ref) {
          napi_get_reference_value(env, st->player_ref, &player);
        }
      }
      if (player) {
        ApplyVolumeOnUi(env, player, volume);
      }
    });
  }
}

double AudioPlayer::Impl::GetVolume() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->volume;
}

bool AudioPlayer::Impl::SetPlaybackRate(double rate) {
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->playback_rate = rate;
  }
  auto st = platform->state;
  if (ohos::IsInitialized()) {
    ohos::WithEnvironment([st, rate](napi_env env) {
      napi_value player = nullptr;
      {
        std::lock_guard<std::mutex> lock(st->mutex);
        if (st->prepared && st->player_ref) {
          napi_get_reference_value(env, st->player_ref, &player);
        }
      }
      if (player) {
        ApplySpeedOnUi(env, player, rate);
      }
    });
  }
  return true;
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_rate;
}

void AudioPlayer::Impl::SetLooping(bool is_looping) {
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->is_looping = is_looping;
  }
  auto st = platform->state;
  if (ohos::IsInitialized()) {
    ohos::WithEnvironment([st, is_looping](napi_env env) {
      napi_value player = nullptr;
      {
        std::lock_guard<std::mutex> lock(st->mutex);
        if (st->prepared && st->player_ref) {
          napi_get_reference_value(env, st->player_ref, &player);
        }
      }
      if (player) {
        ApplyLoopingOnUi(env, player, is_looping);
      }
    });
  }
}

bool AudioPlayer::Impl::IsLooping() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_looping;
}

double AudioPlayer::Impl::GetDuration() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->duration;
}

double AudioPlayer::Impl::GetPosition() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  const auto& s = *platform->state;
  if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
    return 0.0;
  }
  if (s.state == AudioPlayerState::Loading || !s.prepared) {
    return s.has_pending_seek ? s.pending_seek_seconds : 0.0;
  }
  if (s.state == AudioPlayerState::Completed) {
    return s.duration;
  }
  return s.position;
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

}  // namespace nativeapi
