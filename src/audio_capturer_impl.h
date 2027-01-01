#pragma once
#include "audio_capturer.h"
#include "running_application_internal.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace nativeapi::detail {
using AudioApplication = RunningApplicationData;

struct AudioCapabilities {
  bool system = false;
  bool process = false;
  bool exclude_self = false;
  uint32_t self = 0;
  bool authorized = true;
};

struct AudioStreamConfig {
  uint32_t pid = 0;
  std::string application_identifier;
  bool exclude_own_audio = false;
  int sample_rate = 48000;
  int channel_count = 2;
};

enum class AudioState { Idle, Active, Paused, Stopping, Stopped };

// A worker and any outstanding native callbacks keep this token alive. They
// never own or dereference the public object.
struct AudioSession : std::enable_shared_from_this<AudioSession> {
  std::atomic<AudioState> state{AudioState::Idle};
  std::atomic<unsigned> pending{0};
  std::atomic<unsigned> generation{0};
  std::atomic<int> sample_rate{48000};
  std::atomic<int> channel_count{2};
  std::atomic<bool> deliver_on_audio_thread{false};
  std::function<void(std::string, bool)> notify;
  std::function<void(std::vector<uint8_t>)> pcm_callback;

  bool Finished() const { return state >= AudioState::Stopping; }
  void Samples(const void* bytes, size_t length);
};

AudioCapabilities AudioBackend();
std::vector<AudioApplication> AudioApplications();
// Runs only on the capture worker. Return a diagnostic on unexpected termination.
std::string StreamAudio(const std::shared_ptr<AudioSession>& session,
                        const AudioStreamConfig& config);
}  // namespace nativeapi::detail
