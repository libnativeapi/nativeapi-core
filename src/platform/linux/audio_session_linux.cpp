#include "../../audio_session_impl.h"

#include <gio/gio.h>
#include <gio/gunixinputstream.h>
#include <poll.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace nativeapi {
namespace {

bool HasPactl() {
  gchar* path = g_find_program_in_path("pactl");
  if (!path)
    return false;
  g_free(path);
  return true;
}

std::string RunPactl(const char* arg1, const char* arg2 = nullptr) {
  GSubprocess* proc = nullptr;
  const auto flags = static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                   G_SUBPROCESS_FLAGS_STDERR_SILENCE);
  if (arg2) {
    proc = g_subprocess_new(flags, nullptr, "pactl", arg1, arg2, nullptr);
  } else {
    proc = g_subprocess_new(flags, nullptr, "pactl", arg1, nullptr);
  }
  if (!proc)
    return {};
  gchar* stdout_buf = nullptr;
  const bool ok =
      g_subprocess_communicate_utf8(proc, nullptr, nullptr, &stdout_buf, nullptr, nullptr) &&
      g_subprocess_get_successful(proc);
  g_object_unref(proc);
  std::string out = (ok && stdout_buf) ? std::string(stdout_buf) : std::string();
  g_free(stdout_buf);
  return out;
}

std::string Trim(const std::string& value) {
  const auto start = value.find_first_not_of(" \t\r\n\"");
  if (start == std::string::npos)
    return {};
  const auto end = value.find_last_not_of(" \t\r\n\"");
  return value.substr(start, end - start + 1);
}

std::string QueryDefaultSinkName() {
  std::string sink = Trim(RunPactl("get-default-sink"));
  if (!sink.empty())
    return sink;
  const std::string info = RunPactl("info");
  std::istringstream stream(info);
  std::string line;
  const std::string prefix = "Default Sink:";
  while (std::getline(stream, line)) {
    if (line.rfind(prefix, 0) == 0) {
      return Trim(line.substr(prefix.size()));
    }
  }
  return {};
}

AudioRoute QueryRouteFromPactl(std::string* out_sink_name = nullptr) {
  if (!HasPactl())
    return AudioRoute::Unknown;

  const std::string default_sink = QueryDefaultSinkName();
  if (out_sink_name)
    *out_sink_name = default_sink;
  if (default_sink.empty())
    return AudioRoute::Unknown;

  const std::string sinks_output = RunPactl("list", "sinks");
  if (sinks_output.empty()) {
    return audio_session_internal::ClassifyDeviceDescription("", default_sink);
  }

  std::istringstream stream(sinks_output);
  std::string line;
  bool in_target = false;
  std::string bus;
  std::string desc;
  std::string active_port;

  while (std::getline(stream, line)) {
    const std::string trimmed = Trim(line);
    if (trimmed.rfind("Sink #", 0) == 0) {
      if (in_target)
        break;
      bus.clear();
      desc.clear();
      active_port.clear();
      continue;
    }
    if (trimmed.rfind("Name:", 0) == 0) {
      in_target = (Trim(trimmed.substr(5)) == default_sink);
      continue;
    }
    if (!in_target)
      continue;
    if (trimmed.rfind("Active Port:", 0) == 0) {
      active_port = Trim(trimmed.substr(12));
    } else if (trimmed.rfind("Description:", 0) == 0) {
      desc = Trim(trimmed.substr(12));
    } else if (trimmed.rfind("device.bus =", 0) == 0) {
      bus = Trim(trimmed.substr(12));
    } else if (trimmed.rfind("device.api =", 0) == 0 && bus.empty()) {
      bus = Trim(trimmed.substr(12));
    }
  }

  const std::string combined = default_sink + " " + active_port + " " + desc;
  return audio_session_internal::ClassifyDeviceDescription(bus, combined);
}

}  // namespace

struct AudioSession::Impl::Platform {
  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;

  std::atomic<bool> stop_requested{false};
  int wake_pipe[2] = {-1, -1};
  std::thread monitor_thread;
};

bool AudioSession::IsSupported() {
  return true;
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() {
  StopListening();
}

bool AudioSession::Impl::Configure(AudioSessionCategory category, bool duck_others) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->category = category;
  platform->duck_others = duck_others;
  return true;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->active = is_active;
  return true;
}

bool AudioSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool) {
  return false;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  return false;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  return QueryRouteFromPactl();
}

void AudioSession::Impl::StartListening() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (platform->monitor_thread.joinable())
    return;
  if (!HasPactl())
    return;
  if (pipe(platform->wake_pipe) != 0) {
    platform->wake_pipe[0] = -1;
    platform->wake_pipe[1] = -1;
    return;
  }

  platform->stop_requested.store(false, std::memory_order_release);
  const int wake_read_fd = platform->wake_pipe[0];

  platform->monitor_thread = std::thread([this, wake_read_fd]() {
    std::string last_sink;
    AudioRoute last_route = QueryRouteFromPactl(&last_sink);

    GSubprocess* proc = g_subprocess_new(
        static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                      G_SUBPROCESS_FLAGS_STDERR_SILENCE),
        nullptr, "pactl", "subscribe", nullptr);
    if (!proc)
      return;

    GInputStream* stream = g_subprocess_get_stdout_pipe(proc);
    const int stdout_fd =
        G_IS_UNIX_INPUT_STREAM(stream) ? g_unix_input_stream_get_fd(G_UNIX_INPUT_STREAM(stream))
                                       : -1;
    if (stdout_fd < 0) {
      g_subprocess_force_exit(proc);
      g_object_unref(proc);
      return;
    }

    std::string buffer;
    char chunk[512];
    while (!platform->stop_requested.load(std::memory_order_acquire)) {
      pollfd fds[2];
      fds[0].fd = wake_read_fd;
      fds[0].events = POLLIN;
      fds[0].revents = 0;
      fds[1].fd = stdout_fd;
      fds[1].events = POLLIN;
      fds[1].revents = 0;

      const int ready = poll(fds, 2, -1);
      if (ready < 0) {
        if (errno == EINTR)
          continue;
        break;
      }
      if (fds[0].revents & POLLIN) {
        break;
      }
      if (fds[1].revents & (POLLIN | POLLHUP)) {
        const ssize_t n = read(stdout_fd, chunk, sizeof(chunk));
        if (n <= 0)
          break;
        buffer.append(chunk, static_cast<size_t>(n));
        size_t pos = 0;
        while ((pos = buffer.find('\n')) != std::string::npos) {
          const std::string line = buffer.substr(0, pos);
          buffer.erase(0, pos + 1);
          if (line.find("sink") == std::string::npos && line.find("server") == std::string::npos) {
            continue;
          }
          std::string current_sink;
          const AudioRoute current_route = QueryRouteFromPactl(&current_sink);
          if (current_sink != last_sink || current_route != last_route) {
            AudioRouteChangeReason reason = AudioRouteChangeReason::Override;
            if (line.find("'remove'") != std::string::npos) {
              reason = AudioRouteChangeReason::OldDeviceUnavailable;
            } else if (line.find("'new'") != std::string::npos) {
              reason = AudioRouteChangeReason::NewDeviceAvailable;
            } else if (last_route == AudioRoute::WiredHeadset &&
                       current_route == AudioRoute::BuiltInSpeaker) {
              reason = AudioRouteChangeReason::OldDeviceUnavailable;
            } else if (current_route != AudioRoute::Unknown && last_route != current_route) {
              reason = AudioRouteChangeReason::NewDeviceAvailable;
            }
            last_sink = current_sink;
            last_route = current_route;
            if (!platform->stop_requested.load(std::memory_order_acquire)) {
              EmitRouteChanged(reason, current_route);
            }
          }
        }
      }
    }

    g_subprocess_force_exit(proc);
    g_subprocess_wait(proc, nullptr, nullptr);
    g_object_unref(proc);
  });
}

void AudioSession::Impl::StopListening() {
  std::thread thread_to_join;
  int read_fd = -1;
  int write_fd = -1;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->stop_requested.store(true, std::memory_order_release);
    if (platform->wake_pipe[1] >= 0) {
      const char byte = 1;
      (void)write(platform->wake_pipe[1], &byte, 1);
    }
    thread_to_join = std::move(platform->monitor_thread);
    read_fd = platform->wake_pipe[0];
    write_fd = platform->wake_pipe[1];
    platform->wake_pipe[0] = -1;
    platform->wake_pipe[1] = -1;
  }

  if (thread_to_join.joinable()) {
    thread_to_join.join();
  }
  if (read_fd >= 0)
    close(read_fd);
  if (write_fd >= 0)
    close(write_fd);
}

}  // namespace nativeapi
