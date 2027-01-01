#include "../../speech_synthesizer_impl.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nativeapi {
namespace {

struct OhosSpeechSynthState {
  explicit OhosSpeechSynthState(speech_synthesizer_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  speech_synthesizer_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  uint64_t env_generation = 0;
  uint64_t cleanup_token = 0;
  uint64_t request_seq = 0;
  std::string active_request_id;
  SpeechSynthesizerState state = SpeechSynthesizerState::Idle;
  napi_ref engine_ref = nullptr;
};

struct CallbackBox {
  std::weak_ptr<OhosSpeechSynthState> state;
};

void FinalizeCallbackBox(napi_env, void* data, void*) {
  delete static_cast<CallbackBox*>(data);
}

napi_value OnOhosTtsStart(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string req_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!req_id.empty() && state->active_request_id != req_id)) return nullptr;
    if (state->state != SpeechSynthesizerState::Speaking) {
      state->state = SpeechSynthesizerState::Speaking;
      emit_state = true;
    }
  }
  if (emit_state && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Speaking);
  }
  return nullptr;
}

napi_value OnOhosTtsComplete(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string req_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  bool emit_idle = false;
  bool emit_done = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!req_id.empty() && state->active_request_id != req_id)) return nullptr;
    state->active_request_id.clear();
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_done = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_done && state->sink.emit_completed) {
    state->sink.emit_completed();
  }
  return nullptr;
}

napi_value OnOhosTtsStop(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string req_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  bool emit_idle = false;
  bool emit_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!req_id.empty() && state->active_request_id != req_id)) return nullptr;
    state->active_request_id.clear();
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_cancelled = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_cancelled && state->sink.emit_cancelled) {
    state->sink.emit_cancelled();
  }
  return nullptr;
}

napi_value OnOhosTtsError(napi_env env, napi_callback_info info) {
  size_t argc = 3;
  napi_value argv[3] = {nullptr, nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string req_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  const std::string msg = argc > 2 ? ohos::js::String(env, argv[2]) : "OHOS TTS synthesis error";
  bool emit_idle = false;
  bool emit_failed = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!req_id.empty() && state->active_request_id != req_id)) return nullptr;
    state->active_request_id.clear();
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = true;
    }
    emit_failed = true;
  }
  if (emit_idle && state->sink.emit_state) {
    state->sink.emit_state(SpeechSynthesizerState::Idle);
  }
  if (emit_failed && state->sink.emit_failed) {
    state->sink.emit_failed(msg.empty() ? "OHOS TTS synthesis error" : msg);
  }
  return nullptr;
}

void AttachListenerOnUi(napi_env env,
                        napi_value engine,
                        const std::shared_ptr<OhosSpeechSynthState>& state) {
  napi_value listener = nullptr;
  if (napi_create_object(env, &listener) != napi_ok || !listener) {
    ohos::js::ClearException(env);
    return;
  }

  auto add_cb = [&](const char* name, napi_callback fn) {
    auto* box = new CallbackBox{state};
    napi_value cb = nullptr;
    if (napi_create_function(env, name, NAPI_AUTO_LENGTH, fn, box, &cb) == napi_ok && cb) {
      napi_add_finalizer(env, cb, box, FinalizeCallbackBox, nullptr, nullptr);
      napi_set_named_property(env, listener, name, cb);
    } else {
      delete box;
      ohos::js::ClearException(env);
    }
  };

  add_cb("onStart", OnOhosTtsStart);
  add_cb("onComplete", OnOhosTtsComplete);
  add_cb("onStop", OnOhosTtsStop);
  add_cb("onError", OnOhosTtsError);

  napi_value ignored = nullptr;
  ohos::js::Call(env, engine, "setListener", {listener}, ignored);
}

void SpeakWithEngineOnUi(napi_env env,
                         napi_value engine,
                         const std::shared_ptr<OhosSpeechSynthState>& state,
                         const std::string& text,
                         const SpeechSynthesisOptions& options,
                         const std::string& request_id) {
  napi_value speak_params = nullptr;
  if (napi_create_object(env, &speak_params) != napi_ok || !speak_params) {
    ohos::js::ClearException(env);
    return;
  }
  napi_value jreq = ohos::js::CreateString(env, request_id);
  if (jreq) napi_set_named_property(env, speak_params, "requestId", jreq);

  napi_value extra = nullptr;
  if (napi_create_object(env, &extra) == napi_ok && extra) {
    // Map normalized rate [0.25, 4.0] -> OHOS speed [0.5, 2.0] and volume [0.0, 1.0] -> [0.0, 2.0].
    const double ohos_speed = std::clamp(options.rate, 0.5, 2.0);
    const double ohos_pitch = std::clamp(options.pitch, 0.5, 2.0);
    const double ohos_volume = std::clamp(options.volume * 2.0, 0.0, 2.0);
    if (auto v = ohos::js::Number(env, ohos_speed))
      napi_set_named_property(env, extra, "speed", v);
    if (auto v = ohos::js::Number(env, ohos_pitch))
      napi_set_named_property(env, extra, "pitch", v);
    if (auto v = ohos::js::Number(env, ohos_volume))
      napi_set_named_property(env, extra, "volume", v);
    napi_set_named_property(env, speak_params, "extraParams", extra);
  }

  napi_value jtext = ohos::js::CreateString(env, text);
  if (!jtext) return;
  napi_value ignored = nullptr;
  ohos::js::Call(env, engine, "speak", {jtext, speak_params}, ignored);
}

void ReleaseEngineOnUi(napi_env env, const std::shared_ptr<OhosSpeechSynthState>& state) {
  napi_ref ref = nullptr;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    ref = state->engine_ref;
    state->engine_ref = nullptr;
  }
  if (!ref || !env) return;
  napi_value engine = nullptr;
  if (napi_get_reference_value(env, ref, &engine) == napi_ok && engine) {
    napi_value ignored = nullptr;
    ohos::js::Call(env, engine, "stop", {}, ignored);
    ohos::js::Call(env, engine, "shutdown", {}, ignored);
  }
  napi_delete_reference(env, ref);
  ohos::js::ClearException(env);
}

}  // namespace

struct SpeechSynthesizer::Impl::Platform {
  std::shared_ptr<OhosSpeechSynthState> state;

  ~Platform() {
    if (!state) return;
    uint64_t cleanup_token = 0;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->sink.Reset();
      cleanup_token = state->cleanup_token;
      state->cleanup_token = 0;
    }
    if (cleanup_token != 0) {
      ohos::RemoveEnvironmentCleanup(cleanup_token);
    }
    auto captured = state;
    ohos::WithEnvironment([captured](napi_env env) { ReleaseEngineOnUi(env, captured); });
  }
};

bool SpeechSynthesizer::IsSupported() {
  if (!ohos::IsInitialized()) return false;
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value mod = nullptr;
    supported = ohos::js::Module(env, "@ohos.ai.textToSpeech", mod) && mod != nullptr;
  });
  return supported;
}

SpeechSynthesizer::Impl::Impl(SpeechSynthesizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state = std::make_shared<OhosSpeechSynthState>(MakeEventSink());
}

SpeechSynthesizer::Impl::~Impl() = default;

bool SpeechSynthesizer::Impl::Speak(const std::string& text,
                                    const SpeechSynthesisOptions& options) {
  if (!platform || !platform->state || !ohos::IsInitialized()) return false;

  auto state = platform->state;
  std::string request_id;
  bool emit_speaking = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    request_id = "ntap_tts_" + std::to_string(++state->request_seq);
    state->active_request_id = request_id;
    if (state->state != SpeechSynthesizerState::Speaking) {
      state->state = SpeechSynthesizerState::Speaking;
      emit_speaking = state->alive;
    }
  }

  bool dispatched = false;
  ohos::WithEnvironment([&](napi_env env) {
    const uint64_t gen = ohos::EnvironmentGeneration();
    napi_ref existing_ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (state->env_generation == gen && state->engine_ref) {
        existing_ref = state->engine_ref;
      }
    }
    if (existing_ref) {
      napi_value engine = nullptr;
      if (napi_get_reference_value(env, existing_ref, &engine) == napi_ok && engine) {
        napi_value ignored = nullptr;
        ohos::js::Call(env, engine, "stop", {}, ignored);
        SpeakWithEngineOnUi(env, engine, state, text, options, request_id);
        dispatched = true;
        return;
      }
    }

    napi_value tts_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.ai.textToSpeech", tts_mod) || !tts_mod) {
      return;
    }
    napi_value init_params = nullptr;
    if (napi_create_object(env, &init_params) != napi_ok || !init_params) {
      ohos::js::ClearException(env);
      return;
    }
    const std::string lang = options.language.empty() ? "zh-CN" : options.language;
    if (auto v = ohos::js::CreateString(env, lang))
      napi_set_named_property(env, init_params, "language", v);
    if (auto v = ohos::js::Number(env, 0))
      napi_set_named_property(env, init_params, "person", v);
    if (auto v = ohos::js::Number(env, 1))
      napi_set_named_property(env, init_params, "online", v);

    napi_value promise = nullptr;
    if (!ohos::js::Call(env, tts_mod, "createEngine", {init_params}, promise) ||
        !ohos::js::IsPromise(env, promise)) {
      return;
    }

    dispatched = ohos::AttachPromiseCallbacks(
        env, promise,
        [state, gen, text, options, request_id](napi_env cb_env, napi_value engine) {
          if (!engine) return;
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->alive) return;
            if (state->engine_ref) {
              napi_delete_reference(cb_env, state->engine_ref);
              state->engine_ref = nullptr;
            }
            napi_create_reference(cb_env, engine, 1, &state->engine_ref);
            state->env_generation = gen;
            if (state->cleanup_token == 0) {
              std::weak_ptr<OhosSpeechSynthState> weak_state = state;
              state->cleanup_token = ohos::AddEnvironmentCleanup(gen, [weak_state]() {
                if (auto locked = weak_state.lock()) {
                  std::lock_guard<std::mutex> g(locked->mutex);
                  locked->engine_ref = nullptr;
                  locked->env_generation = 0;
                  locked->cleanup_token = 0;
                }
              });
            }
          }
          AttachListenerOnUi(cb_env, engine, state);
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->alive || state->active_request_id != request_id) return;
          }
          SpeakWithEngineOnUi(cb_env, engine, state, text, options, request_id);
        },
        [state, request_id](napi_env cb_env, napi_value err) {
          const std::string msg = ohos::js::ErrorMessage(cb_env, err);
          bool emit_idle = false;
          bool emit_failed = false;
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->alive || state->active_request_id != request_id) return;
            state->active_request_id.clear();
            if (state->state != SpeechSynthesizerState::Idle) {
              state->state = SpeechSynthesizerState::Idle;
              emit_idle = true;
            }
            emit_failed = true;
          }
          if (emit_idle && state->sink.emit_state) {
            state->sink.emit_state(SpeechSynthesizerState::Idle);
          }
          if (emit_failed && state->sink.emit_failed) {
            state->sink.emit_failed(msg.empty() ? "Failed to create OHOS TTS engine" : msg);
          }
        });
  });

  if (!dispatched) {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->active_request_id == request_id) {
      state->active_request_id.clear();
      state->state = SpeechSynthesizerState::Idle;
    }
    return false;
  }
  if (emit_speaking) {
    EmitStateChanged(SpeechSynthesizerState::Speaking);
  }
  return true;
}

bool SpeechSynthesizer::Impl::Stop() {
  if (!platform || !platform->state) return false;
  auto state = platform->state;
  bool was_active = false;
  bool emit_idle = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    was_active = state->state != SpeechSynthesizerState::Idle || !state->active_request_id.empty();
    state->active_request_id.clear();
    if (state->state != SpeechSynthesizerState::Idle) {
      state->state = SpeechSynthesizerState::Idle;
      emit_idle = state->alive;
    }
  }
  ohos::WithEnvironment([state](napi_env env) {
    napi_ref ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      ref = state->engine_ref;
    }
    if (!ref) return;
    napi_value engine = nullptr;
    if (napi_get_reference_value(env, ref, &engine) == napi_ok && engine) {
      napi_value ignored = nullptr;
      ohos::js::Call(env, engine, "stop", {}, ignored);
    }
  });
  if (emit_idle) {
    EmitStateChanged(SpeechSynthesizerState::Idle);
    EmitCancelled();
  }
  return was_active;
}

bool SpeechSynthesizer::Impl::Pause() {
  // @ohos.ai.textToSpeech does not expose pause/resume.
  return false;
}

bool SpeechSynthesizer::Impl::Resume() {
  return false;
}

SpeechSynthesizerState SpeechSynthesizer::Impl::GetState() const {
  if (!platform || !platform->state) return SpeechSynthesizerState::Idle;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

std::vector<std::shared_ptr<SpeechVoice>> SpeechSynthesizer::Impl::GetAvailableVoices() const {
  // OHOS listVoices is Promise-based; synchronous queries return currently known defaults
  // without blocking the UI thread.
  return {};
}

}  // namespace nativeapi
