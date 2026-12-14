#pragma once
#include "audio_capturer.h"

#include <atomic>
#include <cstdint>
#include <functional>

namespace nativeapi::detail {
struct AudioApplication {
  uint32_t pid;
  std::string identifier;
  std::string name;
  std::shared_ptr<Image> icon;
  bool frontmost;
};

struct AudioCapabilities {
  bool system = false;
  bool process = false;
  bool exclude_self = false;
  uint32_t self = 0;
  bool authorized = true;
};

enum class AudioState { Idle, Active, Paused, Stopping, Stopped };

// A worker and any outstanding native callbacks keep this token alive. They
// never own or dereference the public object.
struct AudioSession : std::enable_shared_from_this<AudioSession> {
  std::atomic<AudioState> state{AudioState::Idle};
  std::atomic<unsigned> pending{0};
  std::atomic<unsigned> generation{0};
  std::function<void(std::string, bool)> notify;

  bool Finished() const { return state >= AudioState::Stopping; }
  void Samples(const void* bytes, size_t length);
};

AudioCapabilities AudioBackend();
std::vector<AudioApplication> AudioApplications();
// Runs only on the capture worker. Return a diagnostic on unexpected termination.
std::string StreamAudio(const std::shared_ptr<AudioSession>& session, uint32_t pid, bool exclude);
}  // namespace nativeapi::detail
