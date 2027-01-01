#include "audio_capturer_impl.h"

#include <cctype>
#include <limits>
#if !defined(__wasi__)
#include <mutex>
#include <thread>
#endif

#include "foundation/base64.h"
#include "foundation/dispatcher.h"
#include "image.h"

namespace nativeapi {
using detail::AudioState;

namespace {
constexpr int kMinSampleRate = 8000;
constexpr int kMaxSampleRate = 192000;

std::string TrimIdentifier(const std::string& raw) {
  size_t begin = 0;
  while (begin < raw.size() && std::isspace(static_cast<unsigned char>(raw[begin])))
    ++begin;
  size_t end = raw.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(raw[end - 1])))
    --end;
  return raw.substr(begin, end - begin);
}
}  // namespace

void detail::AudioSession::Samples(const void* bytes, size_t length) {
  const auto epoch = generation.load();
  const int channels = channel_count.load();
  const size_t frame_bytes =
      channels > 0 ? static_cast<size_t>(channels) * sizeof(int16_t) : 0;
  if (!length || !bytes || frame_bytes == 0 || (length % frame_bytes) != 0 ||
      state != AudioState::Active)
    return;

  if (pcm_callback) {
    const auto* raw = static_cast<const uint8_t*>(bytes);
    if (deliver_on_audio_thread.load()) {
      // Deliver raw PCM bytes directly on the capture/audio thread without
      // Base64 encoding or UI thread dispatch.
      try {
        pcm_callback(std::vector<uint8_t>(raw, raw + length));
      } catch (...) {
      }
      return;
    }
    // Bound the UI backlog to 16 buffers. Never block the audio callback on UI.
    if (pending.fetch_add(1) >= 16) {
      --pending;
      return;
    }
    std::vector<uint8_t> chunk(raw, raw + length);
    if (!RunOnMainThread([self = shared_from_this(), epoch, chunk = std::move(chunk)]() mutable {
          --self->pending;
          if (self->generation == epoch && self->state == AudioState::Active &&
              self->pcm_callback) {
            try {
              self->pcm_callback(std::move(chunk));
            } catch (...) {
            }
          }
        }))
      --pending;
    return;
  }

  // Bound the UI backlog to 16 buffers. Never block the audio callback on UI.
  if (pending.fetch_add(1) >= 16) {
    --pending;
    return;
  }
  auto data = Base64(static_cast<const unsigned char*>(bytes), length);
  if (!RunOnMainThread([self = shared_from_this(), epoch, data = std::move(data)]() mutable {
        --self->pending;
        if (self->generation == epoch && self->state == AudioState::Active)
          self->notify(std::move(data), false);
      }))
    --pending;
}

class AudioCapturer::Impl {
 public:
  std::shared_ptr<detail::AudioSession> session = std::make_shared<detail::AudioSession>();
#if !defined(__wasi__)
  std::mutex config_mutex;
  std::mutex worker_mutex;
  std::thread worker;

  void JoinWorker() {
    std::thread to_join;
    {
      std::lock_guard<std::mutex> lock(worker_mutex);
      to_join.swap(worker);
    }
    if (to_join.joinable()) {
      if (to_join.get_id() == std::this_thread::get_id()) {
        to_join.detach();
      } else {
        to_join.join();
      }
    }
  }
#else
  void JoinWorker() {}
#endif
};

AudioCapturer::AudioCapturer() : pimpl_(std::make_unique<Impl>()) {
  std::function<void(std::string, bool)> notify = [this](std::string data, bool stopped) {
    if (stopped)
      Emit<AudioCaptureStoppedEvent>(std::move(data));
    else
      Emit<AudioCaptureSamplesEvent>(std::move(data));
  };
  pimpl_->session->notify = CreateGuardedCallback(std::move(notify));
}

AudioCapturer::~AudioCapturer() {
  ShutdownEmitter();
  Stop();
  pimpl_->JoinWorker();
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(pimpl_->config_mutex);
#endif
  pimpl_->session->pcm_callback = {};
}

bool AudioCapturer::IsSupported() {
  return IsMainThreadDispatchSupported() && detail::AudioBackend().system;
}
bool AudioCapturer::IsApplicationCaptureSupported() {
  return IsMainThreadDispatchSupported() && detail::AudioBackend().process;
}
bool AudioCapturer::IsOwnAudioExclusionSupported() {
#if defined(__linux__) && !defined(__ANDROID__)
  // Linux PipeWire backend never sets exclude_self; avoid triggering a pw-dump probe.
  return false;
#else
  return IsMainThreadDispatchSupported() && detail::AudioBackend().exclude_self;
#endif
}

std::vector<std::shared_ptr<RunningApplication>> AudioCapturer::GetRunningApplications() try {
  std::vector<std::shared_ptr<RunningApplication>> result;
  for (auto& app : detail::AudioApplications())
    result.emplace_back(new RunningApplication(std::move(app)));
  return result;
} catch (...) {
  return {};
}

bool AudioCapturer::SetPcmCallback(std::function<void(std::vector<uint8_t>)> callback) {
#if !defined(__wasi__)
  std::lock_guard<std::mutex> lock(pimpl_->config_mutex);
#endif
  if (pimpl_->session->state.load() != AudioState::Idle)
    return false;
  pimpl_->session->pcm_callback = std::move(callback);
  return true;
}

bool AudioCapturer::ClearPcmCallback() {
  return SetPcmCallback({});
}

bool AudioCapturer::Start(size_t pid, bool exclude) {
  AudioCaptureOptions options;
  options.process_id = pid;
  options.exclude_own_audio = exclude;
  return StartWithOptions(options);
}

bool AudioCapturer::StartWithOptions(const AudioCaptureOptions& options) {
  if (options.sample_rate < kMinSampleRate || options.sample_rate > kMaxSampleRate)
    return false;
  if (options.channel_count != 1 && options.channel_count != 2)
    return false;
  if (options.process_id > static_cast<size_t>(std::numeric_limits<int32_t>::max()))
    return false;
  if (options.application_identifier.find('\0') != std::string::npos)
    return false;

  const std::string app_id = TrimIdentifier(options.application_identifier);
  if (!options.application_identifier.empty() && app_id.empty())
    return false;
  if (options.process_id != 0 && !app_id.empty())
    return false;

  const bool targeting_app = (options.process_id != 0) || !app_id.empty();
  auto capabilities = detail::AudioBackend();
  if (!capabilities.authorized || (targeting_app ? !capabilities.process : !capabilities.system))
    return false;
  if (options.exclude_own_audio &&
      (options.process_id ? options.process_id == capabilities.self
                          : (!targeting_app && !capabilities.exclude_self)))
    return false;

  auto session = pimpl_->session;
  {
#if !defined(__wasi__)
    std::lock_guard<std::mutex> lock(pimpl_->config_mutex);
#endif
    const bool direct_pcm = options.deliver_on_audio_thread && static_cast<bool>(session->pcm_callback);
    if (!direct_pcm && !IsMainThreadDispatchSupported())
      return false;

    auto idle = AudioState::Idle;
    if (!session->state.compare_exchange_strong(idle, AudioState::Active))
      return false;

    session->sample_rate.store(options.sample_rate);
    session->channel_count.store(options.channel_count);
    session->deliver_on_audio_thread.store(options.deliver_on_audio_thread);
  }

  detail::AudioStreamConfig config;
  config.pid = static_cast<uint32_t>(options.process_id);
  config.application_identifier = app_id;
  config.exclude_own_audio = options.exclude_own_audio;
  config.sample_rate = options.sample_rate;
  config.channel_count = options.channel_count;

#if !defined(__wasi__)
  try {
    pimpl_->JoinWorker();
    std::lock_guard<std::mutex> lock(pimpl_->worker_mutex);
    pimpl_->worker = std::thread([session, config = std::move(config)] {
      std::string error;
      try {
        if (!session->Finished())
          error = detail::StreamAudio(session, config);
      } catch (...) {
        error = "Audio capture failed";
      }
      if (session->state.exchange(AudioState::Stopped) == AudioState::Stopping)
        error.clear();
      else if (error.empty())
        error = "Audio stream ended unexpectedly";
      if (!RunOnMainThread([session, error]() mutable {
            session->notify(std::move(error), true);
          })) {
        if (!IsMainThreadDispatchSupported()) {
          session->notify(std::move(error), true);
        }
      }
    });
    return true;
  } catch (...) {
  }
#endif
  session->state = AudioState::Idle;
  return false;
}

bool AudioCapturer::Pause() {
  auto expected = AudioState::Active;
  if (!pimpl_->session->state.compare_exchange_strong(expected, AudioState::Paused))
    return false;
  ++pimpl_->session->generation;
  return true;
}
bool AudioCapturer::Resume() {
  auto expected = AudioState::Paused;
  return pimpl_->session->state.compare_exchange_strong(expected, AudioState::Active);
}
bool AudioCapturer::Stop() {
  auto& state = pimpl_->session->state;
  auto current = state.load();
  while (current == AudioState::Active || current == AudioState::Paused) {
    if (state.compare_exchange_weak(current, AudioState::Stopping))
      return true;
  }
  return false;
}
bool AudioCapturer::IsActive() const {
  auto current = pimpl_->session->state.load();
  return current == AudioState::Active || current == AudioState::Paused;
}
bool AudioCapturer::IsPaused() const {
  return pimpl_->session->state == AudioState::Paused;
}
int AudioCapturer::GetSampleRate() const {
  return pimpl_->session->sample_rate.load();
}
int AudioCapturer::GetChannelCount() const {
  return pimpl_->session->channel_count.load();
}
}  // namespace nativeapi
