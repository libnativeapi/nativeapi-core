#include "../../audio_player_impl.h"
#include "../../foundation/log.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audiosessiontypes.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfmediaengine.h>
#include <oleauto.h>
#include <wrl/client.h>

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace nativeapi {
namespace {

using Microsoft::WRL::ComPtr;

std::wstring Utf8ToWide(const std::string& utf8) {
  if (utf8.empty()) {
    return {};
  }
  const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                         nullptr, 0);
  if (needed <= 0) {
    return {};
  }
  std::wstring wide(static_cast<std::size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), needed);
  return wide;
}

struct WindowsAudioPlayerState {
  explicit WindowsAudioPlayerState(audio_player_internal::EventSink event_sink)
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

  bool ready = false;
  bool pending_play = false;
  bool has_pending_seek = false;
  double pending_seek_seconds = 0.0;

  ComPtr<IMFMediaEngine> engine;
  bool com_initialized = false;
  std::thread::id com_init_thread;
  bool mf_initialized = false;

  void TransitionLocked(AudioPlayerState next, bool& should_emit) {
    if (state != next) {
      state = next;
      should_emit = alive;
    } else {
      should_emit = false;
    }
  }
};

class MediaEngineNotify final : public IMFMediaEngineNotify {
 public:
  explicit MediaEngineNotify(std::weak_ptr<WindowsAudioPlayerState> state)
      : state_(std::move(state)) {}

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
      *ppv = static_cast<IMFMediaEngineNotify*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }

  STDMETHODIMP_(ULONG) AddRef() override {
    return ref_count_.fetch_add(1, std::memory_order_relaxed) + 1;
  }

  STDMETHODIMP_(ULONG) Release() override {
    const ULONG count = ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (count == 0) {
      delete this;
    }
    return count;
  }

  // IMFMediaEngineNotify
  STDMETHODIMP EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override {
    auto shared = state_.lock();
    if (!shared) {
      return S_OK;
    }

    switch (event) {
      case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
      case MF_MEDIA_ENGINE_EVENT_DURATIONCHANGE: {
        ComPtr<IMFMediaEngine> engine;
        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive) return S_OK;
          engine = shared->engine;
        }
        if (engine) {
          const double dur = engine->GetDuration();
          if (std::isfinite(dur) && dur > 0.0) {
            std::lock_guard<std::mutex> lock(shared->mutex);
            if (shared->alive) {
              shared->duration = dur;
            }
          }
        }
        break;
      }

      case MF_MEDIA_ENGINE_EVENT_CANPLAY:
      case MF_MEDIA_ENGINE_EVENT_CANPLAYTHROUGH: {
        ComPtr<IMFMediaEngine> engine;
        double volume = 1.0;
        double rate = 1.0;
        bool looping = false;
        bool should_play = false;
        bool has_seek = false;
        double seek_target = 0.0;
        bool emit_state = false;
        AudioPlayerState next_state = AudioPlayerState::Ready;
        std::function<void(AudioPlayerState)> emit_state_fn;

        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive || shared->ready) {
            return S_OK;
          }
          engine = shared->engine;
          if (!engine) {
            return S_OK;
          }
          const double dur = engine->GetDuration();
          if (std::isfinite(dur) && dur > 0.0) {
            shared->duration = dur;
          }
          shared->ready = true;
          volume = shared->volume;
          rate = shared->playback_rate;
          looping = shared->is_looping;
          should_play = shared->pending_play;
          shared->pending_play = false;
          if (shared->has_pending_seek) {
            has_seek = true;
            seek_target = audio_player_internal::ClampSeekPosition(shared->pending_seek_seconds,
                                                                   shared->duration);
            shared->has_pending_seek = false;
          }
          next_state = should_play ? AudioPlayerState::Playing : AudioPlayerState::Ready;
          shared->TransitionLocked(next_state, emit_state);
          if (emit_state) emit_state_fn = shared->sink.emit_state;
        }

        if (engine) {
          engine->SetVolume(volume);
          engine->SetLoop(looping ? TRUE : FALSE);
          engine->SetDefaultPlaybackRate(rate);
          if (has_seek) {
            engine->SetCurrentTime(seek_target);
          }
          if (should_play) {
            engine->Play();
            engine->SetPlaybackRate(rate);
          }
        }

        if (emit_state_fn) {
          emit_state_fn(next_state);
        }
        break;
      }

      case MF_MEDIA_ENGINE_EVENT_PLAYING: {
        bool emit_state = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive || !shared->ready) return S_OK;
          shared->TransitionLocked(AudioPlayerState::Playing, emit_state);
          if (emit_state) emit_state_fn = shared->sink.emit_state;
        }
        if (emit_state_fn) {
          emit_state_fn(AudioPlayerState::Playing);
        }
        break;
      }

      case MF_MEDIA_ENGINE_EVENT_PAUSE: {
        bool emit_state = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive || !shared->ready) return S_OK;
          if (shared->state == AudioPlayerState::Playing) {
            shared->TransitionLocked(AudioPlayerState::Paused, emit_state);
            if (emit_state) emit_state_fn = shared->sink.emit_state;
          }
        }
        if (emit_state_fn) {
          emit_state_fn(AudioPlayerState::Paused);
        }
        break;
      }

      case MF_MEDIA_ENGINE_EVENT_ENDED: {
        bool emit_state = false;
        bool emit_completed = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        std::function<void()> emit_completed_fn;
        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive || shared->is_looping) return S_OK;
          shared->TransitionLocked(AudioPlayerState::Completed, emit_state);
          emit_completed = shared->alive;
          if (emit_state) emit_state_fn = shared->sink.emit_state;
          if (emit_completed) emit_completed_fn = shared->sink.emit_completed;
        }
        if (emit_state_fn) {
          emit_state_fn(AudioPlayerState::Completed);
        }
        if (emit_completed_fn) {
          emit_completed_fn();
        }
        break;
      }

      case MF_MEDIA_ENGINE_EVENT_ERROR: {
        char hr_buf[32];
        std::snprintf(hr_buf, sizeof(hr_buf), "0x%08lX", static_cast<unsigned long>(param2));
        std::string message = "Media Foundation error (code=" + std::to_string(param1) +
                              ", hr=" + std::string(hr_buf) + ")";
        bool emit_state = false;
        std::function<void(AudioPlayerState)> emit_state_fn;
        std::function<void(const std::string&)> emit_failed_fn;
        {
          std::lock_guard<std::mutex> lock(shared->mutex);
          if (!shared->alive) return S_OK;
          shared->ready = false;
          shared->pending_play = false;
          shared->has_pending_seek = false;
          shared->TransitionLocked(AudioPlayerState::Error, emit_state);
          if (emit_state) emit_state_fn = shared->sink.emit_state;
          emit_failed_fn = shared->sink.emit_failed;
        }
        if (emit_state_fn) {
          emit_state_fn(AudioPlayerState::Error);
        }
        if (emit_failed_fn) {
          emit_failed_fn(message);
        }
        break;
      }

      default:
        break;
    }

    return S_OK;
  }

 private:
  ~MediaEngineNotify() = default;
  std::atomic<ULONG> ref_count_{1};
  std::weak_ptr<WindowsAudioPlayerState> state_;
};

}  // namespace

struct AudioPlayer::Impl::Platform {
  explicit Platform(AudioPlayer::Impl* owner_impl)
      : state(std::make_shared<WindowsAudioPlayerState>(owner_impl->MakeEventSink())) {}

  ~Platform() {
    Shutdown();
  }

  std::shared_ptr<WindowsAudioPlayerState> state;

  bool EnsureEngineLocked() {
    if (state->engine) {
      return true;
    }
    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(co_hr)) {
      state->com_initialized = true;
      state->com_init_thread = std::this_thread::get_id();
    } else if (co_hr != RPC_E_CHANGED_MODE) {
      return false;
    }

    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_FULL))) {
      return false;
    }
    state->mf_initialized = true;

    ComPtr<IMFMediaEngineClassFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory)))) {
      return false;
    }

    ComPtr<IMFAttributes> attrs;
    if (FAILED(MFCreateAttributes(&attrs, 2))) {
      return false;
    }

    ComPtr<MediaEngineNotify> notify;
    notify.Attach(new MediaEngineNotify(state));
    if (FAILED(attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get()))) {
      return false;
    }
    attrs->SetUINT32(MF_MEDIA_ENGINE_AUDIO_CATEGORY, AudioCategory_Media);

    ComPtr<IMFMediaEngine> engine;
    if (FAILED(factory->CreateInstance(MF_MEDIA_ENGINE_AUDIOONLY, attrs.Get(), &engine)) ||
        !engine) {
      return false;
    }

    engine->SetVolume(state->volume);
    engine->SetLoop(state->is_looping ? TRUE : FALSE);
    engine->SetDefaultPlaybackRate(state->playback_rate);
    state->engine = std::move(engine);
    return true;
  }

  bool LoadWideSource(const std::wstring& wsource) {
    if (wsource.empty()) {
      return false;
    }
    ComPtr<IMFMediaEngine> engine;
    bool emit_loading = false;
    std::function<void(AudioPlayerState)> emit_loading_fn;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      if (!state->alive || !EnsureEngineLocked()) {
        return false;
      }
      ++state->generation;
      state->ready = false;
      state->pending_play = false;
      state->has_pending_seek = false;
      state->duration = 0.0;
      state->TransitionLocked(AudioPlayerState::Loading, emit_loading);
      if (emit_loading) emit_loading_fn = state->sink.emit_state;
      engine = state->engine;
    }

    BSTR bstr = SysAllocString(wsource.c_str());
    if (!bstr) {
      return false;
    }
    const HRESULT hr = engine->SetSource(bstr);
    SysFreeString(bstr);
    if (FAILED(hr)) {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->state = AudioPlayerState::Error;
      return false;
    }

    if (emit_loading_fn) {
      emit_loading_fn(AudioPlayerState::Loading);
    }
    return true;
  }

  void Shutdown() {
    ComPtr<IMFMediaEngine> engine;
    bool mf_init = false;
    bool com_init = false;
    std::thread::id com_thread;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->alive = false;
      state->sink.Reset();
      ++state->generation;
      engine = std::move(state->engine);
      mf_init = state->mf_initialized;
      com_init = state->com_initialized;
      com_thread = state->com_init_thread;
      state->mf_initialized = false;
      state->com_initialized = false;
    }
    if (engine) {
      engine->Shutdown();
      engine.Reset();
    }
    if (mf_init) {
      MFShutdown();
    }
    if (com_init && com_thread == std::this_thread::get_id()) {
      CoUninitialize();
    }
  }
};

bool AudioPlayer::IsSupported() {
  return true;
}

AudioPlayer::Impl::Impl(AudioPlayer* owner)
    : owner(owner), platform(std::make_unique<Platform>(this)) {}

AudioPlayer::Impl::~Impl() = default;

bool AudioPlayer::Impl::SetSourceFile(const std::string& file_path) {
  std::string path = file_path;
  if (audio_player_internal::StartsWithCaseInsensitive(path, "file:///")) {
    path = path.substr(8);
  }
  const std::wstring wpath = Utf8ToWide(path);
  if (wpath.empty()) {
    return false;
  }
  const DWORD attrs = GetFileAttributesW(wpath.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
    return false;
  }
  return platform->LoadWideSource(wpath);
}

bool AudioPlayer::Impl::SetSourceUrl(const std::string& url) {
  const std::wstring wurl = Utf8ToWide(url);
  if (wurl.empty()) {
    return false;
  }
  return platform->LoadWideSource(wurl);
}

bool AudioPlayer::Impl::Play() {
  ComPtr<IMFMediaEngine> engine;
  bool restart = false;
  double volume = 1.0;
  double rate = 1.0;
  bool emit_state = false;

  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (!s.alive || s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading || !s.ready) {
      s.pending_play = true;
      return true;
    }
    if (s.state == AudioPlayerState::Playing) {
      return true;
    }
    restart = (s.state == AudioPlayerState::Completed);
    engine = s.engine;
    volume = s.volume;
    rate = s.playback_rate;
    s.TransitionLocked(AudioPlayerState::Playing, emit_state);
  }

  if (!engine) {
    return false;
  }
  if (restart) {
    engine->SetCurrentTime(0.0);
  }
  engine->SetVolume(volume);
  engine->SetDefaultPlaybackRate(rate);
  if (FAILED(engine->Play())) {
    return false;
  }
  engine->SetPlaybackRate(rate);

  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Playing);
  }
  return true;
}

bool AudioPlayer::Impl::Pause() {
  ComPtr<IMFMediaEngine> engine;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    s.pending_play = false;
    if (s.state == AudioPlayerState::Paused) {
      return true;
    }
    if (s.state != AudioPlayerState::Playing || !s.engine) {
      return false;
    }
    engine = s.engine;
    s.TransitionLocked(AudioPlayerState::Paused, emit_state);
  }
  engine->Pause();
  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

bool AudioPlayer::Impl::Stop() {
  ComPtr<IMFMediaEngine> engine;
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
    engine = s.engine;
    if (s.state == AudioPlayerState::Loading || s.state == AudioPlayerState::Error || !s.ready) {
      cancel_loading = true;
      ++s.generation;
      s.ready = false;
      s.duration = 0.0;
      next_state = AudioPlayerState::Idle;
      s.TransitionLocked(next_state, emit_state);
    } else {
      next_state = AudioPlayerState::Ready;
      s.TransitionLocked(next_state, emit_state);
    }
  }

  if (engine) {
    engine->Pause();
    if (cancel_loading) {
      engine->SetSource(nullptr);
    } else {
      engine->SetCurrentTime(0.0);
    }
  }

  if (emit_state) {
    EmitStateChanged(next_state);
  }
  return true;
}

bool AudioPlayer::Impl::Seek(double position_seconds) {
  ComPtr<IMFMediaEngine> engine;
  double clamped = position_seconds;
  bool emit_state = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return false;
    }
    if (s.state == AudioPlayerState::Loading || !s.ready) {
      s.has_pending_seek = true;
      s.pending_seek_seconds = position_seconds;
      return true;
    }
    clamped = audio_player_internal::ClampSeekPosition(position_seconds, s.duration);
    engine = s.engine;
    if (s.state == AudioPlayerState::Completed) {
      s.TransitionLocked(AudioPlayerState::Paused, emit_state);
    }
  }

  if (!engine || FAILED(engine->SetCurrentTime(clamped))) {
    return false;
  }
  if (emit_state) {
    EmitStateChanged(AudioPlayerState::Paused);
  }
  return true;
}

void AudioPlayer::Impl::SetVolume(double volume) {
  ComPtr<IMFMediaEngine> engine;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->volume = volume;
    engine = platform->state->engine;
  }
  if (engine) {
    engine->SetVolume(volume);
  }
}

double AudioPlayer::Impl::GetVolume() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->volume;
}

bool AudioPlayer::Impl::SetPlaybackRate(double rate) {
  ComPtr<IMFMediaEngine> engine;
  bool playing = false;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->playback_rate = rate;
    playing = (platform->state->state == AudioPlayerState::Playing);
    engine = platform->state->engine;
  }
  if (engine) {
    engine->SetDefaultPlaybackRate(rate);
    if (playing) {
      engine->SetPlaybackRate(rate);
    }
  }
  return true;
}

double AudioPlayer::Impl::GetPlaybackRate() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->playback_rate;
}

void AudioPlayer::Impl::SetLooping(bool is_looping) {
  ComPtr<IMFMediaEngine> engine;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    platform->state->is_looping = is_looping;
    engine = platform->state->engine;
  }
  if (engine) {
    engine->SetLoop(is_looping ? TRUE : FALSE);
  }
}

bool AudioPlayer::Impl::IsLooping() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_looping;
}

double AudioPlayer::Impl::GetDuration() const {
  ComPtr<IMFMediaEngine> engine;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    if (platform->state->duration > 0.0) {
      return platform->state->duration;
    }
    engine = platform->state->engine;
  }
  if (engine) {
    const double dur = engine->GetDuration();
    if (std::isfinite(dur) && dur > 0.0) {
      std::lock_guard<std::mutex> lock(platform->state->mutex);
      platform->state->duration = dur;
      return dur;
    }
  }
  return 0.0;
}

double AudioPlayer::Impl::GetPosition() const {
  ComPtr<IMFMediaEngine> engine;
  double duration = 0.0;
  {
    std::lock_guard<std::mutex> lock(platform->state->mutex);
    const auto& s = *platform->state;
    if (s.state == AudioPlayerState::Idle || s.state == AudioPlayerState::Error) {
      return 0.0;
    }
    if (s.state == AudioPlayerState::Loading || !s.ready) {
      return s.has_pending_seek ? s.pending_seek_seconds : 0.0;
    }
    if (s.state == AudioPlayerState::Completed) {
      return s.duration;
    }
    duration = s.duration;
    engine = s.engine;
  }
  if (!engine) {
    return 0.0;
  }
  double pos = engine->GetCurrentTime();
  if (!std::isfinite(pos) || pos < 0.0) {
    return 0.0;
  }
  if (duration > 0.0 && pos > duration) {
    pos = duration;
  }
  return pos;
}

AudioPlayerState AudioPlayer::Impl::GetState() const {
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->state;
}

}  // namespace nativeapi
