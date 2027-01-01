#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../src/audio_player.h"
#include "../src/audio_player_impl.h"
#include "../src/capi/audio_player_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/id_allocator.h"

namespace {

static_assert(nativeapi::IdTypeTag<nativeapi::AudioPlayer>::value == 52,
              "AudioPlayer IdTypeTag must be fixed at slot 52");

int g_checks = 0;

void Check(bool condition, const char* message) {
  ++g_checks;
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
}

std::mutex g_queue_mutex;
std::vector<std::function<void()>> g_queued;

void Drain() {
  for (;;) {
    std::vector<std::function<void()>> batch;
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      batch.swap(g_queued);
    }
    if (batch.empty()) {
      return;
    }
    for (auto& fn : batch) {
      fn();
    }
  }
}

bool g_use_fake_dispatcher = false;

void PumpLoop(int timeout_ms) {
  if (g_use_fake_dispatcher) {
    Drain();
    if (timeout_ms > 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
    }
    Drain();
    return;
  }
  nativeapi::RunMainThreadLoopFor(timeout_ms);
}

template <typename Pred>
bool WaitUntil(Pred&& pred, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    PumpLoop(15);
    if (pred()) {
      return true;
    }
  }
  PumpLoop(5);
  return pred();
}

void WriteLe16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>(v & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void WriteLe32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>(v & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

bool WriteSilentWavFile(const std::string& path, double duration_seconds, uint32_t sample_rate = 44100) {
  const uint16_t channels = 1;
  const uint16_t bits_per_sample = 16;
  const uint32_t num_samples = static_cast<uint32_t>(std::llround(duration_seconds * sample_rate));
  const uint32_t data_size = num_samples * channels * (bits_per_sample / 8);
  const uint32_t riff_size = 36 + data_size;

  std::vector<uint8_t> bytes;
  bytes.reserve(44 + data_size);

  auto write_tag = [&](const char tag[4]) {
    bytes.insert(bytes.end(), tag, tag + 4);
  };
  write_tag("RIFF");
  WriteLe32(bytes, riff_size);
  write_tag("WAVE");
  write_tag("fmt ");
  WriteLe32(bytes, 16);  // PCM fmt chunk size
  WriteLe16(bytes, 1);   // PCM format
  WriteLe16(bytes, channels);
  WriteLe32(bytes, sample_rate);
  WriteLe32(bytes, sample_rate * channels * (bits_per_sample / 8));
  WriteLe16(bytes, channels * (bits_per_sample / 8));
  WriteLe16(bytes, bits_per_sample);
  write_tag("data");
  WriteLe32(bytes, data_size);
  bytes.resize(44 + data_size, 0);  // Silent PCM samples

  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    return false;
  }
  ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return ofs.good();
}

bool WriteCorruptFile(const std::string& path) {
  std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
  if (!ofs) {
    return false;
  }
  const char garbage[] = "NOT_A_VALID_AUDIO_FILE_HEADER_1234567890";
  ofs.write(garbage, sizeof(garbage) - 1);
  return ofs.good();
}

struct TempFileGuard {
  std::vector<std::string> paths;
  ~TempFileGuard() {
    for (const auto& p : paths) {
      std::remove(p.c_str());
    }
  }
};

struct CEventCapture {
  std::atomic<int> state_events{0};
  std::atomic<int> completed_events{0};
  std::atomic<int> failed_events{0};
  std::atomic<int> release_count{0};
  std::atomic<int> last_state{NATIVE_AUDIO_PLAYER_STATE_IDLE};
};

void OnCEvent(const native_audio_player_event_t* event, void* user_data) {
  if (!event || !user_data) {
    return;
  }
  auto* cap = static_cast<CEventCapture*>(user_data);
  if (event->type == NATIVE_AUDIO_PLAYER_EVENT_TYPE_STATE_CHANGED) {
    cap->state_events.fetch_add(1);
    cap->last_state.store(static_cast<int>(event->data.state_changed.state));
  } else if (event->type == NATIVE_AUDIO_PLAYER_EVENT_TYPE_COMPLETED) {
    cap->completed_events.fetch_add(1);
  } else if (event->type == NATIVE_AUDIO_PLAYER_EVENT_TYPE_FAILED) {
    cap->failed_events.fetch_add(1);
  }
}

void OnReleaseCEvent(void* user_data) {
  if (!user_data) {
    return;
  }
  static_cast<CEventCapture*>(user_data)->release_count.fetch_add(1);
}

std::string TempDir() {
#ifdef _WIN32
  const char* tmp = std::getenv("TEMP");
  return tmp ? std::string(tmp) + "\\" : std::string(".\\");
#else
  const char* tmp = std::getenv("TMPDIR");
  if (tmp && tmp[0] != '\0') {
    std::string dir(tmp);
    if (dir.back() != '/') dir.push_back('/');
    return dir;
  }
  return "/tmp/";
#endif
}

}  // namespace

int main() {
  using namespace nativeapi;

  const auto ui_thread = std::this_thread::get_id();
  if (!IsMainThreadDispatchSupported()) {
    g_use_fake_dispatcher = true;
    SetMainThreadDispatcher(
        [](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(g_queue_mutex);
          g_queued.push_back(std::move(fn));
          return true;
        },
        [ui_thread] { return std::this_thread::get_id() == ui_thread; });
  }

  // 1. Portable internal helper validation.
  Check(audio_player_internal::ClampVolume(-0.5) == 0.0, "ClampVolume clamps negative to 0.0");
  Check(audio_player_internal::ClampVolume(2.5) == 1.0, "ClampVolume clamps >1.0 to 1.0");
  Check(std::fabs(audio_player_internal::ClampVolume(0.42) - 0.42) < 1e-9,
        "ClampVolume preserves valid volume");
  Check(!audio_player_internal::IsValidVolume(std::numeric_limits<double>::quiet_NaN()),
        "NaN volume is rejected");
  Check(!audio_player_internal::IsValidVolume(std::numeric_limits<double>::infinity()),
        "Inf volume is rejected");

  Check(audio_player_internal::IsValidPlaybackRate(0.5), "0.5x rate is valid");
  Check(audio_player_internal::IsValidPlaybackRate(1.5), "1.5x rate is valid");
  Check(audio_player_internal::IsValidPlaybackRate(2.0), "2.0x rate is valid");
  Check(!audio_player_internal::IsValidPlaybackRate(0.49), "0.49x rate is invalid");
  Check(!audio_player_internal::IsValidPlaybackRate(2.01), "2.01x rate is invalid");
  Check(!audio_player_internal::IsValidPlaybackRate(std::numeric_limits<double>::quiet_NaN()),
        "NaN rate is invalid");

  Check(audio_player_internal::IsValidSeekPosition(0.0), "0.0 seek is valid");
  Check(!audio_player_internal::IsValidSeekPosition(-0.1), "negative seek is invalid");
  Check(!audio_player_internal::IsValidSeekPosition(std::numeric_limits<double>::quiet_NaN()),
        "NaN seek is invalid");
  Check(std::fabs(audio_player_internal::ClampSeekPosition(10.0, 3.0) - 3.0) < 1e-9,
        "ClampSeekPosition clamps to duration");

  Check(audio_player_internal::IsValidStreamingUrl("https://example.com/audio.mp3"),
        "HTTPS URL is valid");
  Check(audio_player_internal::IsValidStreamingUrl("http://127.0.0.1:8080/live"),
        "HTTP URL is valid");
  Check(!audio_player_internal::IsValidStreamingUrl(""), "empty URL is invalid");
  Check(!audio_player_internal::IsValidStreamingUrl("not-a-url"), "schemeless URL is invalid");
  Check(!audio_player_internal::IsValidStreamingUrl("https://bad url.com/a.mp3"),
        "whitespace URL is invalid");
  Check(std::string(audio_player_internal::NearestOhosPlaybackSpeedName(1.5)) ==
            "SPEED_FORWARD_1_50_X",
        "OHOS speed maps 1.5x accurately");

  // 2. Default state & validation without loaded source.
  const bool supported = AudioPlayer::IsSupported();
  Check(native_audio_player_is_supported() == supported,
        "C ABI native_audio_player_is_supported matches C++");

  {
    AudioPlayer player;
    Check(player.GetState() == AudioPlayerState::Idle, "initial state is Idle");
    Check(!player.IsPlaying(), "initial IsPlaying is false");
    Check(std::fabs(player.GetVolume() - 1.0) < 1e-9, "initial volume is 1.0");
    Check(std::fabs(player.GetPlaybackRate() - 1.0) < 1e-9, "initial playback rate is 1.0");
    Check(!player.IsLooping(), "initial looping is false");
    Check(player.GetDuration() == 0.0, "initial duration is 0.0");
    Check(player.GetPosition() == 0.0, "initial position is 0.0");

    Check(!player.Play(), "Play() returns false when Idle");
    Check(!player.Pause(), "Pause() returns false when Idle");
    Check(!player.Stop(), "Stop() returns false when Idle");
    Check(!player.Seek(0.5), "Seek() returns false when Idle");
    Check(!player.SetSourceFile(""), "SetSourceFile empty returns false");
    Check(!player.SetSourceFile("/definitely/nonexistent/nativeapi_missing_168.wav"),
          "SetSourceFile missing file returns false");
    Check(!player.SetSourceUrl(""), "SetSourceUrl empty returns false");
    Check(!player.SetSourceUrl("invalid-url"), "SetSourceUrl malformed returns false");

    player.SetVolume(0.35);
    Check(std::fabs(player.GetVolume() - 0.35) < 1e-6, "SetVolume updates GetVolume");
    player.SetVolume(-1.0);
    Check(std::fabs(player.GetVolume() - 0.0) < 1e-6, "SetVolume clamps negative to 0.0");
    player.SetVolume(5.0);
    Check(std::fabs(player.GetVolume() - 1.0) < 1e-6, "SetVolume clamps >1.0 to 1.0");
    player.SetVolume(std::numeric_limits<double>::quiet_NaN());
    Check(std::fabs(player.GetVolume() - 1.0) < 1e-6, "SetVolume ignores NaN");

    Check(!player.SetPlaybackRate(0.2), "SetPlaybackRate rejects <0.5");
    Check(!player.SetPlaybackRate(3.0), "SetPlaybackRate rejects >2.0");
    Check(!player.SetPlaybackRate(std::numeric_limits<double>::quiet_NaN()),
          "SetPlaybackRate rejects NaN");
    Check(std::fabs(player.GetPlaybackRate() - 1.0) < 1e-6,
          "rejected SetPlaybackRate preserves previous rate");

    player.SetLooping(true);
    Check(player.IsLooping(), "SetLooping(true) sets looping");
    player.SetLooping(false);
    Check(!player.IsLooping(), "SetLooping(false) clears looping");
  }

  // 3. Real playback verification on supported host platforms.
  if (supported) {
    TempFileGuard temp_files;
    const std::string base = TempDir() + "nativeapi_audio_player_test_";
    const std::string short_wav = base + "short.wav";
    const std::string medium_wav = base + "medium.wav";
    const std::string corrupt_wav = base + "corrupt.wav";
    temp_files.paths = {short_wav, medium_wav, corrupt_wav};

    Check(WriteSilentWavFile(short_wav, 0.35), "write short temp WAV");
    Check(WriteSilentWavFile(medium_wav, 1.50), "write medium temp WAV");
    Check(WriteCorruptFile(corrupt_wav), "write corrupt temp WAV");

    // 3a. State transitions, duration, seek, pause/resume, stop, volume, 1.5x rate, completion.
    {
      AudioPlayer player;
      std::vector<AudioPlayerState> observed_states;
      int completed_count = 0;
      int failed_count = 0;

      player.AddListener<AudioPlayerStateChangedEvent>(
          [&](const AudioPlayerStateChangedEvent& e) { observed_states.push_back(e.GetState()); });
      player.AddListener<AudioPlayerCompletedEvent>(
          [&](const AudioPlayerCompletedEvent&) { ++completed_count; });
      player.AddListener<AudioPlayerFailedEvent>(
          [&](const AudioPlayerFailedEvent&) { ++failed_count; });

      Check(player.SetSourceFile(medium_wav), "SetSourceFile(medium_wav) succeeds");
      const bool became_ready =
          WaitUntil([&] { return player.GetState() == AudioPlayerState::Ready; }, 5000);
      Check(became_ready, "player transitions asynchronously to Ready");
      Check(failed_count == 0, "no failure event on valid WAV");

      const double dur = player.GetDuration();
      Check(dur > 1.2 && dur < 1.8, "GetDuration reports ~1.5s for medium WAV");

      player.SetVolume(0.25);
      Check(std::fabs(player.GetVolume() - 0.25) < 1e-6, "volume set to 0.25");
      Check(player.SetPlaybackRate(1.5), "SetPlaybackRate(1.5) succeeds");
      Check(std::fabs(player.GetPlaybackRate() - 1.5) < 1e-6, "GetPlaybackRate returns 1.5");

      Check(player.Seek(0.6), "Seek(0.6) succeeds");
      Check(player.GetPosition() >= 0.45 && player.GetPosition() <= 0.9,
            "GetPosition reflects seek target");

      Check(player.Play(), "Play() succeeds from Ready");
      Check(player.GetState() == AudioPlayerState::Playing, "state is Playing after Play()");
      Check(player.IsPlaying(), "IsPlaying() is true");

      PumpLoop(120);

      Check(player.Pause(), "Pause() succeeds while Playing");
      Check(player.GetState() == AudioPlayerState::Paused, "state is Paused after Pause()");
      Check(!player.IsPlaying(), "IsPlaying() is false when Paused");

      Check(player.Play(), "Play() resumes from Paused");
      Check(player.GetState() == AudioPlayerState::Playing, "state is Playing after resume");

      Check(player.Stop(), "Stop() succeeds");
      Check(player.GetState() == AudioPlayerState::Ready, "Stop() returns prepared player to Ready");
      Check(player.GetPosition() <= 0.15, "Stop() resets position to 0.0");

      // Now load short WAV and play to completion at 1.5x speed.
      Check(player.SetSourceFile(short_wav), "SetSourceFile(short_wav) succeeds");
      Check(WaitUntil([&] { return player.GetState() == AudioPlayerState::Ready; }, 5000),
            "short WAV becomes Ready");
      Check(player.GetDuration() > 0.2 && player.GetDuration() < 0.6,
            "short WAV duration is ~0.35s");
      Check(player.Play(), "Play() short WAV succeeds");
      Check(WaitUntil([&] {
              return completed_count >= 1 && player.GetState() == AudioPlayerState::Completed;
            }, 5000),
            "short WAV completes and emits AudioPlayerCompletedEvent");
      Check(!player.IsPlaying(), "IsPlaying() is false after Completed");

      // Replaying from Completed restarts from 0 and completes again.
      Check(player.Play(), "Play() from Completed restarts playback");
      Check(WaitUntil([&] {
              return completed_count >= 2 && player.GetState() == AudioPlayerState::Completed;
            }, 5000),
            "replayed short WAV completes a second time");
    }

    // 3b. Looping prevents Completed and keeps playing past track duration.
    {
      AudioPlayer player;
      int completed_count = 0;
      player.AddListener<AudioPlayerCompletedEvent>(
          [&](const AudioPlayerCompletedEvent&) { ++completed_count; });

      player.SetLooping(true);
      Check(player.IsLooping(), "looping enabled");
      Check(player.SetSourceFile(short_wav), "SetSourceFile(short_wav) for looping");
      Check(player.Play(), "Play() queued while Loading starts automatically when Ready");
      Check(WaitUntil([&] { return player.GetState() == AudioPlayerState::Playing; }, 5000),
            "queued Play() enters Playing state");

      // Wait longer than 1.5x track duration (0.35s * 2 = 0.7s).
      const auto end_wait = std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
      while (std::chrono::steady_clock::now() < end_wait) {
        PumpLoop(20);
      }
      Check(completed_count == 0, "looping playback does not emit AudioPlayerCompletedEvent");
      Check(player.GetState() == AudioPlayerState::Playing, "looping player stays Playing");
      Check(player.Stop(), "Stop() ends looping playback");
    }

    // 3c. Corrupt file emits AudioPlayerFailedEvent and enters Error state.
    {
      AudioPlayer player;
      std::string error_msg;
      player.AddListener<AudioPlayerFailedEvent>(
          [&](const AudioPlayerFailedEvent& e) { error_msg = e.GetMessage(); });

      if (player.SetSourceFile(corrupt_wav)) {
        const bool failed = WaitUntil([&] {
          return player.GetState() == AudioPlayerState::Error && !error_msg.empty();
        }, 5000);
        Check(failed, "corrupt file transitions to Error and emits AudioPlayerFailedEvent");
      }
    }

    // 3d. Multi-instance isolation: 2 concurrent players with independent state & settings.
    {
      AudioPlayer p1;
      AudioPlayer p2;
      p1.SetVolume(0.2);
      p2.SetVolume(0.8);
      Check(p1.SetPlaybackRate(0.75), "p1 rate 0.75");
      Check(p2.SetPlaybackRate(1.75), "p2 rate 1.75");
      p1.SetLooping(true);
      p2.SetLooping(false);

      Check(p1.SetSourceFile(medium_wav), "p1 loads medium_wav");
      Check(p2.SetSourceFile(short_wav), "p2 loads short_wav");
      Check(p1.Play(), "p1 plays");
      Check(p2.Play(), "p2 plays");

      Check(WaitUntil([&] {
              return p1.GetState() == AudioPlayerState::Playing &&
                     p2.GetState() == AudioPlayerState::Playing;
            }, 5000),
            "both instances play concurrently");

      Check(p1.Pause(), "p1 pauses independently");
      Check(p1.GetState() == AudioPlayerState::Paused, "p1 is Paused");
      Check(p2.GetState() == AudioPlayerState::Playing ||
                p2.GetState() == AudioPlayerState::Completed,
            "p2 is unaffected by p1 Pause()");

      Check(std::fabs(p1.GetVolume() - 0.2) < 1e-6 && std::fabs(p2.GetVolume() - 0.8) < 1e-6,
            "volumes remain isolated across instances");
      Check(std::fabs(p1.GetPlaybackRate() - 0.75) < 1e-6 &&
                std::fabs(p2.GetPlaybackRate() - 1.75) < 1e-6,
            "playback rates remain isolated across instances");
      Check(p1.IsLooping() && !p2.IsLooping(), "looping flags remain isolated across instances");
    }

    // 3e. C ABI lifecycle, events, user_data release, and clean destruction while playing.
    {
      CEventCapture cap;
      native_audio_player_t handle = native_audio_player_create();
      Check(handle != NATIVE_INVALID_AUDIO_PLAYER, "C ABI create returns valid handle");
      const native_listener_id_t lid =
          native_audio_player_add_listener(handle, OnCEvent, &cap, OnReleaseCEvent);
      Check(lid != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener succeeds");

      native_audio_player_set_volume(handle, 0.5);
      Check(std::fabs(native_audio_player_get_volume(handle) - 0.5) < 1e-6,
            "C ABI volume round-trip");
      Check(native_audio_player_set_playback_rate(handle, 1.25),
            "C ABI set_playback_rate succeeds");
      Check(std::fabs(native_audio_player_get_playback_rate(handle) - 1.25) < 1e-6,
            "C ABI playback rate round-trip");

      Check(native_audio_player_set_source_file(handle, medium_wav.c_str()),
            "C ABI set_source_file succeeds");
      Check(native_audio_player_play(handle), "C ABI play succeeds");
      Check(WaitUntil([&] {
              return native_audio_player_get_state(handle) == NATIVE_AUDIO_PLAYER_STATE_PLAYING;
            }, 5000),
            "C ABI reaches PLAYING state");
      Check(native_audio_player_is_playing(handle), "C ABI is_playing is true");

      // Destroy while actively playing to verify ShutdownEmitter() + clean teardown.
      native_audio_player_free(handle);
      Check(WaitUntil([&] { return cap.release_count.load() == 1; }, 2000),
            "C ABI released user_data exactly once");
      Check(cap.state_events.load() >= 1, "C ABI delivered state change events");
    }
  }

  if (g_use_fake_dispatcher) {
    SetMainThreadDispatcher({}, {});
  }
  std::cout << "PASS: audio_player_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
