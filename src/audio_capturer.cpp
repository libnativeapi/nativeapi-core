#include "audio_capturer_impl.h"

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

class RunningApplication::Impl {
 public:
  detail::AudioApplication data;
};

RunningApplication::RunningApplication(detail::AudioApplication application)
    : pimpl_(std::make_unique<Impl>()) {
  pimpl_->data = std::move(application);
}
RunningApplication::~RunningApplication() = default;
size_t RunningApplication::GetProcessId() const {
  return pimpl_->data.pid;
}
std::string RunningApplication::GetIdentifier() const {
  return pimpl_->data.identifier;
}
std::string RunningApplication::GetName() const {
  return pimpl_->data.name;
}
std::shared_ptr<Image> RunningApplication::GetIcon() const {
  return pimpl_->data.icon;
}
bool RunningApplication::IsFrontmost() const {
  return pimpl_->data.frontmost;
}

void detail::AudioSession::Samples(const void* bytes, size_t length) {
  // Bound the UI backlog to 16 buffers. Never block the audio callback on UI.
  const auto epoch = generation.load();
  if (!length || length % 4 || !bytes || state != AudioState::Active)
    return;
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

bool AudioCapturer::Start(size_t pid, bool exclude) {
  auto capabilities = detail::AudioBackend();
  if (!IsMainThreadDispatchSupported() || !capabilities.authorized || pid > INT32_MAX ||
      (pid ? !capabilities.process : !capabilities.system) ||
      (exclude && (pid ? pid == capabilities.self : !capabilities.exclude_self)))
    return false;
  auto session = pimpl_->session;
  auto idle = AudioState::Idle;
  if (!session->state.compare_exchange_strong(idle, AudioState::Active))
    return false;
#if !defined(__wasi__)
  try {
    pimpl_->JoinWorker();
    std::lock_guard<std::mutex> lock(pimpl_->worker_mutex);
    pimpl_->worker = std::thread([session, pid, exclude] {
      std::string error;
      try {
        if (!session->Finished())
          error = detail::StreamAudio(session, static_cast<uint32_t>(pid), exclude);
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
}  // namespace nativeapi
