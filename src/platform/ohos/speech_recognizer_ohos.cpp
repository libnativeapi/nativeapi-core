#include "../../speech_recognizer_impl.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace nativeapi {
namespace {

struct OhosSpeechRecState {
  explicit OhosSpeechRecState(speech_recognizer_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  speech_recognizer_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  bool is_listening = false;
  uint64_t env_generation = 0;
  uint64_t cleanup_token = 0;
  uint64_t session_seq = 0;
  std::string active_session_id;
  std::string transcript;
  double audio_level = 0.0;
  napi_ref engine_ref = nullptr;
};

struct CallbackBox {
  std::weak_ptr<OhosSpeechRecState> state;
};

void FinalizeCallbackBox(napi_env, void* data, void*) {
  delete static_cast<CallbackBox*>(data);
}

napi_value OnOhosAsrResult(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state || argc < 2) return nullptr;

  const std::string session_id = ohos::js::String(env, argv[0]);
  const std::string text = ohos::js::StringProperty(env, argv[1], "result");
  bool is_final = false;
  ohos::js::BoolProperty(env, argv[1], "isLast", is_final);

  bool emit_partial = false;
  bool emit_final = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!session_id.empty() && state->active_session_id != session_id)) {
      return nullptr;
    }
    state->transcript = text;
    if (is_final) {
      state->is_listening = false;
      state->audio_level = 0.0;
      state->active_session_id.clear();
      emit_final = true;
    } else {
      emit_partial = true;
    }
  }
  if (emit_final && state->sink.emit_final) {
    state->sink.emit_final(text);
  } else if (emit_partial && state->sink.emit_partial) {
    state->sink.emit_partial(text);
  }
  return nullptr;
}

napi_value OnOhosAsrComplete(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value argv[2] = {nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string session_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  std::string text;
  bool emit_final = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!session_id.empty() && state->active_session_id != session_id)) {
      return nullptr;
    }
    text = state->transcript;
    if (state->is_listening) {
      state->is_listening = false;
      state->audio_level = 0.0;
      state->active_session_id.clear();
      emit_final = true;
    }
  }
  if (emit_final && state->sink.emit_final) {
    state->sink.emit_final(text);
  }
  return nullptr;
}

napi_value OnOhosAsrError(napi_env env, napi_callback_info info) {
  size_t argc = 3;
  napi_value argv[3] = {nullptr, nullptr, nullptr};
  void* data = nullptr;
  napi_get_cb_info(env, info, &argc, argv, nullptr, &data);
  auto* box = static_cast<CallbackBox*>(data);
  auto state = box ? box->state.lock() : nullptr;
  if (!state) return nullptr;

  const std::string session_id = argc > 0 ? ohos::js::String(env, argv[0]) : "";
  const std::string msg = argc > 2 ? ohos::js::String(env, argv[2]) : "OHOS speech recognition error";
  std::string partial;
  bool emit_failed = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || (!session_id.empty() && state->active_session_id != session_id)) {
      return nullptr;
    }
    partial = state->transcript;
    state->is_listening = false;
    state->audio_level = 0.0;
    state->active_session_id.clear();
    emit_failed = true;
  }
  if (emit_failed && state->sink.emit_failed) {
    state->sink.emit_failed(SpeechRecognizerErrorCode::RecognitionFailed,
                            msg.empty() ? "OHOS speech recognition error" : msg, partial);
  }
  return nullptr;
}

void AttachListenerOnUi(napi_env env,
                        napi_value engine,
                        const std::shared_ptr<OhosSpeechRecState>& state) {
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
  add_cb("onResult", OnOhosAsrResult);
  add_cb("onComplete", OnOhosAsrComplete);
  add_cb("onError", OnOhosAsrError);

  napi_value ignored = nullptr;
  ohos::js::Call(env, engine, "setListener", {listener}, ignored);
}

void StartListeningOnUi(napi_env env,
                        napi_value engine,
                        const std::string& session_id,
                        const SpeechRecognitionOptions& options) {
  napi_value params = nullptr;
  if (napi_create_object(env, &params) != napi_ok || !params) {
    ohos::js::ClearException(env);
    return;
  }
  if (auto v = ohos::js::CreateString(env, session_id))
    napi_set_named_property(env, params, "sessionId", v);

  napi_value audio_info = nullptr;
  if (napi_create_object(env, &audio_info) == napi_ok && audio_info) {
    if (auto v = ohos::js::CreateString(env, "pcm"))
      napi_set_named_property(env, audio_info, "audioType", v);
    if (auto v = ohos::js::Number(env, 16000))
      napi_set_named_property(env, audio_info, "sampleRate", v);
    if (auto v = ohos::js::Number(env, 1))
      napi_set_named_property(env, audio_info, "soundChannel", v);
    if (auto v = ohos::js::Number(env, 16))
      napi_set_named_property(env, audio_info, "sampleBit", v);
    napi_set_named_property(env, params, "audioInfo", audio_info);
  }

  napi_value extra = nullptr;
  if (napi_create_object(env, &extra) == napi_ok && extra) {
    if (auto v = ohos::js::Number(env, 0))
      napi_set_named_property(env, extra, "recognitionMode", v);
    napi_value partial_v = nullptr;
    if (napi_get_boolean(env, options.report_partial_results, &partial_v) == napi_ok && partial_v) {
      napi_set_named_property(env, extra, "vadBegin", ohos::js::Number(env, 2000));
    }
    napi_set_named_property(env, params, "extraParams", extra);
  }

  napi_value ignored = nullptr;
  ohos::js::Call(env, engine, "startListening", {params}, ignored);
}

void ReleaseEngineOnUi(napi_env env, const std::shared_ptr<OhosSpeechRecState>& state) {
  napi_ref ref = nullptr;
  std::string sid;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    ref = state->engine_ref;
    state->engine_ref = nullptr;
    sid = state->active_session_id;
    state->active_session_id.clear();
  }
  if (!ref || !env) return;
  napi_value engine = nullptr;
  if (napi_get_reference_value(env, ref, &engine) == napi_ok && engine) {
    napi_value ignored = nullptr;
    if (!sid.empty()) {
      if (auto jsid = ohos::js::CreateString(env, sid)) {
        ohos::js::Call(env, engine, "cancel", {jsid}, ignored);
      }
    }
    ohos::js::Call(env, engine, "shutdown", {}, ignored);
  }
  napi_delete_reference(env, ref);
  ohos::js::ClearException(env);
}

bool LoadSpeechRecognizerModule(napi_env env, napi_value& out) {
  return ohos::js::Module(env, "@hms.ai.speechRecognizer", out) && out != nullptr;
}

}  // namespace

struct SpeechRecognizer::Impl::Platform {
  std::shared_ptr<OhosSpeechRecState> state;

  ~Platform() {
    if (!state) return;
    uint64_t cleanup_token = 0;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->is_listening = false;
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

bool SpeechRecognizer::IsSupported() {
  if (!ohos::IsInitialized()) return false;
  bool supported = false;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value mod = nullptr;
    supported = LoadSpeechRecognizerModule(env, mod);
  });
  return supported;
}

SpeechRecognizer::Impl::Impl(SpeechRecognizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state = std::make_shared<OhosSpeechRecState>(MakeEventSink());
}

SpeechRecognizer::Impl::~Impl() = default;

SpeechAuthorizationStatus SpeechRecognizer::Impl::GetAuthorizationStatus() const {
  if (!IsSupported()) return SpeechAuthorizationStatus::Unavailable;
  SpeechAuthorizationStatus status = SpeechAuthorizationStatus::NotDetermined;
  ohos::WithEnvironment([&](napi_env env) {
    napi_value bundle_mod = nullptr;
    napi_value at_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.bundle.bundleManager", bundle_mod) || !bundle_mod ||
        !ohos::js::Module(env, "@ohos.abilityAccessCtrl", at_mod) || !at_mod) {
      return;
    }
    napi_value flags = nullptr;
    int32_t flag_val = 0x00000001;
    if (ohos::js::Property(env, bundle_mod, "BundleFlag", flags) && flags) {
      ohos::js::Int32Property(env, flags, "GET_BUNDLE_INFO_WITH_APPLICATION", flag_val);
    }
    napi_value flag_arg = nullptr;
    napi_create_int32(env, flag_val, &flag_arg);
    napi_value bundle_info = nullptr;
    if (!ohos::js::Call(env, bundle_mod, "getBundleInfoForSelfSync", {flag_arg}, bundle_info) ||
        !bundle_info) {
      return;
    }
    napi_value app_info = nullptr;
    if (!ohos::js::Property(env, bundle_info, "appInfo", app_info) || !app_info) return;
    napi_value token_id = nullptr;
    if (!ohos::js::Property(env, app_info, "accessTokenId", token_id) || !token_id) return;

    napi_value at_mgr = nullptr;
    if (!ohos::js::Call(env, at_mod, "createAtManager", {}, at_mgr) || !at_mgr) return;
    napi_value perm = ohos::js::CreateString(env, "ohos.permission.MICROPHONE");
    napi_value grant = nullptr;
    if (!ohos::js::Call(env, at_mgr, "checkAccessTokenSync", {token_id, perm}, grant) || !grant) {
      return;
    }
    int32_t grant_val = -1;
    if (napi_get_value_int32(env, grant, &grant_val) == napi_ok) {
      status = (grant_val == 0) ? SpeechAuthorizationStatus::Authorized
                                : SpeechAuthorizationStatus::NotDetermined;
    } else {
      ohos::js::ClearException(env);
    }
  });
  return status;
}

void SpeechRecognizer::Impl::RequestAuthorization(
    std::function<void(const SpeechAuthorizationResult&)> callback) {
  if (!IsSupported()) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Unavailable);
    return;
  }
  auto shared_cb =
      std::make_shared<std::function<void(const SpeechAuthorizationResult&)>>(std::move(callback));
  bool requested = false;
  ohos::WithContext([&](napi_env env, napi_value context) {
    napi_value at_mod = nullptr;
    if (!ohos::js::Module(env, "@ohos.abilityAccessCtrl", at_mod) || !at_mod) return;
    napi_value at_mgr = nullptr;
    if (!ohos::js::Call(env, at_mod, "createAtManager", {}, at_mgr) || !at_mgr) return;
    napi_value perms = nullptr;
    if (napi_create_array_with_length(env, 1, &perms) != napi_ok || !perms) {
      ohos::js::ClearException(env);
      return;
    }
    napi_set_element(env, perms, 0, ohos::js::CreateString(env, "ohos.permission.MICROPHONE"));
    napi_value promise = nullptr;
    if (!ohos::js::Call(env, at_mgr, "requestPermissionsFromUser", {context, perms}, promise) ||
        !ohos::js::IsPromise(env, promise)) {
      return;
    }
    requested = ohos::AttachPromiseCallbacks(
        env, promise,
        [shared_cb](napi_env cb_env, napi_value res) {
          SpeechAuthorizationStatus status = SpeechAuthorizationStatus::Denied;
          napi_value results = nullptr;
          if (res && ohos::js::Property(cb_env, res, "authResults", results) && results) {
            napi_value first = nullptr;
            int32_t grant = -1;
            if (napi_get_element(cb_env, results, 0, &first) == napi_ok && first &&
                napi_get_value_int32(cb_env, first, &grant) == napi_ok && grant == 0) {
              status = SpeechAuthorizationStatus::Authorized;
            } else {
              ohos::js::ClearException(cb_env);
            }
          }
          speech_recognizer_internal::DeliverAuthCallbackOnMainThread(*shared_cb, status);
        },
        [shared_cb](napi_env, napi_value) {
          speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
              *shared_cb, SpeechAuthorizationStatus::Denied);
        });
  });
  if (!requested) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        *shared_cb, GetAuthorizationStatus());
  }
}

bool SpeechRecognizer::Impl::Start(const SpeechRecognitionOptions& options) {
  if (!platform || !platform->state || !IsSupported()) return false;
  auto state = platform->state;
  std::string session_id;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    session_id = "ntap_asr_" + std::to_string(++state->session_seq);
    state->active_session_id = session_id;
    state->transcript.clear();
    state->audio_level = 0.0;
    state->is_listening = true;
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
        StartListeningOnUi(env, engine, session_id, options);
        dispatched = true;
        return;
      }
    }

    napi_value asr_mod = nullptr;
    if (!LoadSpeechRecognizerModule(env, asr_mod)) return;

    napi_value init_params = nullptr;
    if (napi_create_object(env, &init_params) != napi_ok || !init_params) {
      ohos::js::ClearException(env);
      return;
    }
    const std::string lang = options.language.empty() ? "zh-CN" : options.language;
    if (auto v = ohos::js::CreateString(env, lang))
      napi_set_named_property(env, init_params, "language", v);
    if (auto v = ohos::js::Number(env, 1))
      napi_set_named_property(env, init_params, "online", v);

    napi_value promise = nullptr;
    if (!ohos::js::Call(env, asr_mod, "createEngine", {init_params}, promise) ||
        !ohos::js::IsPromise(env, promise)) {
      return;
    }
    dispatched = ohos::AttachPromiseCallbacks(
        env, promise,
        [state, gen, session_id, options](napi_env cb_env, napi_value engine) {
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
              std::weak_ptr<OhosSpeechRecState> weak_state = state;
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
            if (!state->alive || state->active_session_id != session_id) return;
          }
          StartListeningOnUi(cb_env, engine, session_id, options);
        },
        [state, session_id](napi_env cb_env, napi_value err) {
          const std::string msg = ohos::js::ErrorMessage(cb_env, err);
          bool emit_failed = false;
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (!state->alive || state->active_session_id != session_id) return;
            state->is_listening = false;
            state->active_session_id.clear();
            emit_failed = true;
          }
          if (emit_failed && state->sink.emit_failed) {
            state->sink.emit_failed(
                SpeechRecognizerErrorCode::StartFailed,
                msg.empty() ? "Failed to create OHOS speech recognizer engine" : msg, "");
          }
        });
  });

  if (!dispatched) {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->active_session_id == session_id) {
      state->active_session_id.clear();
      state->is_listening = false;
    }
    return false;
  }
  return true;
}

void SpeechRecognizer::Impl::Stop() {
  if (!platform || !platform->state) return;
  auto state = platform->state;
  std::string sid;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    sid = state->active_session_id;
    state->is_listening = false;
    state->audio_level = 0.0;
  }
  if (sid.empty()) return;
  ohos::WithEnvironment([state, sid](napi_env env) {
    napi_ref ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      ref = state->engine_ref;
    }
    if (!ref) return;
    napi_value engine = nullptr;
    if (napi_get_reference_value(env, ref, &engine) == napi_ok && engine) {
      if (auto jsid = ohos::js::CreateString(env, sid)) {
        napi_value ignored = nullptr;
        ohos::js::Call(env, engine, "finish", {jsid}, ignored);
      }
    }
  });
}

void SpeechRecognizer::Impl::Cancel() {
  if (!platform || !platform->state) return;
  auto state = platform->state;
  std::string sid;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    sid = state->active_session_id;
    state->active_session_id.clear();
    state->is_listening = false;
    state->audio_level = 0.0;
  }
  if (sid.empty()) return;
  ohos::WithEnvironment([state, sid](napi_env env) {
    napi_ref ref = nullptr;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      ref = state->engine_ref;
    }
    if (!ref) return;
    napi_value engine = nullptr;
    if (napi_get_reference_value(env, ref, &engine) == napi_ok && engine) {
      if (auto jsid = ohos::js::CreateString(env, sid)) {
        napi_value ignored = nullptr;
        ohos::js::Call(env, engine, "cancel", {jsid}, ignored);
      }
    }
  });
}

bool SpeechRecognizer::Impl::IsListening() const {
  if (!platform || !platform->state) return false;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_listening;
}

std::string SpeechRecognizer::Impl::GetTranscript() const {
  if (!platform || !platform->state) return {};
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->transcript;
}

double SpeechRecognizer::Impl::GetAudioLevel() const {
  if (!platform || !platform->state) return 0.0;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->audio_level;
}

}  // namespace nativeapi
