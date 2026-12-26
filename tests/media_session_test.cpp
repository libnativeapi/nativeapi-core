#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../src/capi/media_session_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"
#include "../src/media_session.h"
#include "../src/media_session_impl.h"

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  ++g_checks;
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
}

bool ApproxEqual(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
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
    if (batch.empty())
      return;
    for (auto& fn : batch)
      fn();
  }
}

// Valid 1x1 red PNG as base64 data URI for testing artwork handling.
constexpr char kTinyPngBase64[] =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJg"
    "gg==";

struct CEventCapture {
  int count = 0;
  native_media_remote_command_t last_command = NATIVE_MEDIA_REMOTE_COMMAND_NONE;
  double last_seek_seconds = 0.0;
  int release_count = 0;
};

void OnCEvent(const native_media_session_event_t* event, void* user_data) {
  if (!event || !user_data)
    return;
  auto* cap = static_cast<CEventCapture*>(user_data);
  if (event->type == NATIVE_MEDIA_SESSION_EVENT_TYPE_MEDIA_REMOTE_COMMAND) {
    ++cap->count;
    cap->last_command = event->data.media_remote_command.command;
    cap->last_seek_seconds = event->data.media_remote_command.seek_position_seconds;
  }
}

void ReleaseCEventCapture(void* user_data) {
  if (!user_data)
    return;
  ++static_cast<CEventCapture*>(user_data)->release_count;
}

}  // namespace

int main() {
  using namespace nativeapi;

  const auto ui_thread = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queued.push_back(std::move(fn));
        return true;
      },
      [ui_thread] { return std::this_thread::get_id() == ui_thread; });

  // 1. Singleton identity and default state.
  auto& session = MediaSession::GetInstance();
  Check(&session == &MediaSession::GetInstance(), "GetInstance returns same singleton");
  Check(MediaSession::IsSupported(), "MediaSession::IsSupported is true on desktop host");
  Check(native_media_session_is_supported(), "C ABI native_media_session_is_supported matches");
  Check(session.GetPlaybackState() == MediaPlaybackState::None, "default playback state is None");
  Check(!session.IsActive(), "default IsActive is false");
  Check(!session.IsCommandEnabled(MediaRemoteCommand::None), "None command is never enabled");
  Check(!session.IsCommandEnabled(MediaRemoteCommand::Play), "Play command is disabled by default");

  // 2. Command enable/disable across all remote commands.
  const MediaRemoteCommand all_commands[] = {
      MediaRemoteCommand::Play,        MediaRemoteCommand::Pause,
      MediaRemoteCommand::TogglePlayPause, MediaRemoteCommand::Stop,
      MediaRemoteCommand::NextTrack,   MediaRemoteCommand::PreviousTrack,
      MediaRemoteCommand::SeekForward, MediaRemoteCommand::SeekBackward,
      MediaRemoteCommand::SeekTo,
  };
  session.SetCommandEnabled(MediaRemoteCommand::None, true);
  Check(!session.IsCommandEnabled(MediaRemoteCommand::None),
        "SetCommandEnabled(None, true) is ignored");
  for (MediaRemoteCommand cmd : all_commands) {
    session.SetCommandEnabled(cmd, true);
    Check(session.IsCommandEnabled(cmd), "command enabled after SetCommandEnabled(true)");
    Check(native_media_session_is_command_enabled(to_c_media_remote_command(cmd)),
          "C ABI reflects enabled command");
    session.SetCommandEnabled(cmd, false);
    Check(!session.IsCommandEnabled(cmd), "command disabled after SetCommandEnabled(false)");
  }

  // Enable several commands via C ABI and verify via C++.
  native_media_session_set_command_enabled(NATIVE_MEDIA_REMOTE_COMMAND_PLAY, true);
  native_media_session_set_command_enabled(NATIVE_MEDIA_REMOTE_COMMAND_PAUSE, true);
  native_media_session_set_command_enabled(NATIVE_MEDIA_REMOTE_COMMAND_NEXT_TRACK, true);
  native_media_session_set_command_enabled(NATIVE_MEDIA_REMOTE_COMMAND_SEEK_TO, true);
  Check(session.IsCommandEnabled(MediaRemoteCommand::Play), "C++ sees Play enabled from C ABI");
  Check(session.IsCommandEnabled(MediaRemoteCommand::SeekTo),
        "C++ sees SeekTo enabled from C ABI");
  Check(!session.IsCommandEnabled(MediaRemoteCommand::Stop), "Stop remains disabled");

  // 3. Playback state transitions via C++ and C ABI.
  const MediaPlaybackState states[] = {
      MediaPlaybackState::None,    MediaPlaybackState::Stopped, MediaPlaybackState::Paused,
      MediaPlaybackState::Playing, MediaPlaybackState::Buffering,
  };
  for (MediaPlaybackState st : states) {
    session.SetPlaybackState(st);
    Check(session.GetPlaybackState() == st, "GetPlaybackState matches SetPlaybackState");
    Check(to_cpp_media_playback_state(native_media_session_get_playback_state()) == st,
          "C ABI get_playback_state matches C++");
  }
  native_media_session_set_playback_state(NATIVE_MEDIA_PLAYBACK_STATE_PLAYING);
  Check(session.GetPlaybackState() == MediaPlaybackState::Playing,
        "C ABI set_playback_state updates C++ state");

  // 4. Metadata with and without artwork + C ABI round-trip + activation/clear.
  auto artwork = Image::FromBase64(kTinyPngBase64);
  Check(artwork != nullptr, "test artwork Image::FromBase64 succeeds");

  NowPlayingMetadata meta;
  meta.title = "Nocturne Op. 9 No. 2";
  meta.artist = "Frederic Chopin";
  meta.album = "Nocturnes";
  meta.duration_seconds = 270.5;
  meta.elapsed_seconds = 42.25;
  meta.playback_rate = 1.0;
  meta.artwork = artwork;
  session.SetMetadata(meta);

  Check(session.SetActive(true), "SetActive(true) succeeds on macOS/desktop");
  Check(session.IsActive(), "IsActive() is true after SetActive(true)");
  Check(native_media_session_is_active(), "C ABI is_active reflects true");

  // C ABI set_metadata round-trip with artwork handle.
  {
    native_now_playing_metadata_t c_meta = to_c_now_playing_metadata(meta);
    Check(c_meta.artwork != 0, "to_c_now_playing_metadata inserts artwork handle");
    native_media_session_set_metadata(c_meta);
    native_now_playing_metadata_free(&c_meta);
    Check(c_meta.artwork == 0, "native_now_playing_metadata_free releases artwork handle");
  }

  // Negative/NaN metadata values are safely sanitized without throwing.
  {
    NowPlayingMetadata bad;
    bad.title = "Sanitized";
    bad.duration_seconds = -10.0;
    bad.elapsed_seconds = std::numeric_limits<double>::quiet_NaN();
    bad.playback_rate = -2.5;
    session.SetMetadata(bad);
  }

  // Clear resets playback state and active flag.
  session.Clear();
  Check(!session.IsActive(), "Clear resets IsActive to false");
  Check(session.GetPlaybackState() == MediaPlaybackState::None,
        "Clear resets playback state to None");
  Check(native_media_session_set_active(true), "C ABI set_active(true) succeeds after Clear");
  Check(session.IsActive(), "C++ IsActive reflects C ABI set_active(true)");
  native_media_session_clear();
  Check(!session.IsActive(), "C ABI clear resets IsActive to false");

  // 5. Event value object getters and type names.
  {
    MediaRemoteCommandEvent play_ev(MediaRemoteCommand::Play);
    Check(play_ev.GetCommand() == MediaRemoteCommand::Play, "Play command getter");
    Check(ApproxEqual(play_ev.GetSeekPositionSeconds(), 0.0), "default seek position is 0.0");
    Check(play_ev.GetTypeName() == "MediaRemoteCommandEvent", "event type name");

    MediaRemoteCommandEvent seek_ev(MediaRemoteCommand::SeekTo, 123.45);
    Check(seek_ev.GetCommand() == MediaRemoteCommand::SeekTo, "SeekTo command getter");
    Check(ApproxEqual(seek_ev.GetSeekPositionSeconds(), 123.45), "SeekTo position getter");
  }

  // 6. Async listener delivery (typed + base class + C ABI + release_user_data).
  std::vector<std::pair<MediaRemoteCommand, double>> received;
  int base_count = 0;

  const auto id_typed = session.AddListener<MediaRemoteCommandEvent>(
      [&](const MediaRemoteCommandEvent& e) {
        received.emplace_back(e.GetCommand(), e.GetSeekPositionSeconds());
      });
  const auto id_base =
      session.AddListener<MediaSessionEvent>([&](const MediaSessionEvent&) { ++base_count; });

  CEventCapture c_capture;
  const auto id_c = native_media_session_add_listener(OnCEvent, &c_capture, ReleaseCEventCapture);
  Check(id_c != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener returns valid id");

  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::None, 5.0);
  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::NextTrack, 0.0);
  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::TogglePlayPause, 0.0);
  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::SeekTo, 95.5);
  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::SeekTo, -4.0);
  Check(received.empty(), "events are delivered asynchronously");
  Drain();

  Check(received.size() == 4, "None is ignored; 4 valid command events received");
  Check(received[0].first == MediaRemoteCommand::NextTrack && ApproxEqual(received[0].second, 0.0),
        "first event is NextTrack");
  Check(received[1].first == MediaRemoteCommand::TogglePlayPause,
        "second event is TogglePlayPause");
  Check(received[2].first == MediaRemoteCommand::SeekTo && ApproxEqual(received[2].second, 95.5),
        "third event is SeekTo(95.5)");
  Check(received[3].first == MediaRemoteCommand::SeekTo && ApproxEqual(received[3].second, 0.0),
        "negative seek position clamped to 0.0");
  Check(base_count == 4, "base MediaSessionEvent listener received all 4 events");
  Check(c_capture.count == 4 && c_capture.last_command == NATIVE_MEDIA_REMOTE_COMMAND_SEEK_TO &&
            ApproxEqual(c_capture.last_seek_seconds, 0.0),
        "C ABI listener received all 4 events");

  // Remove listeners and check release_user_data + re-subscription idempotence.
  Check(session.RemoveListener(id_typed), "remove typed listener");
  Check(session.RemoveListener(id_base), "remove base listener");
  Check(native_media_session_remove_listener(id_c), "remove C ABI listener");
  Check(!native_media_session_remove_listener(id_c), "removing listener twice returns false");
  Drain();
  Check(c_capture.release_count == 1, "C ABI release_user_data invoked once");

  int second_round = 0;
  const auto id_again = session.AddListener<MediaRemoteCommandEvent>(
      [&](const MediaRemoteCommandEvent& e) {
        if (e.GetCommand() == MediaRemoteCommand::PreviousTrack) {
          ++second_round;
        }
      });
  media_session_internal::EmitRemoteCommand(MediaRemoteCommand::PreviousTrack, 0.0);
  Drain();
  Check(second_round == 1, "re-subscription after StopEventListening receives events");
  Check(session.RemoveListener(id_again), "remove second-round listener");

  // 7. Portable platform mapping helpers (Android, OpenHarmony, Windows, Linux MPRIS2).
  Check(media_session_internal::SanitizeNonNegativeSeconds(-5.0) == 0.0, "clamp negative seconds");
  Check(media_session_internal::SanitizeNonNegativeSeconds(std::numeric_limits<double>::infinity()) ==
            0.0,
        "clamp infinite seconds");
  Check(ApproxEqual(media_session_internal::EffectivePlaybackRate(MediaPlaybackState::Playing, 1.5),
                    1.5),
        "effective rate when Playing");
  Check(ApproxEqual(media_session_internal::EffectivePlaybackRate(MediaPlaybackState::Paused, 1.5),
                    0.0),
        "effective rate is 0 when Paused");

  Check(media_session_internal::SecondsToMilliseconds(12.345) == 12345, "sec->ms");
  Check(ApproxEqual(media_session_internal::MillisecondsToSeconds(12345), 12.345), "ms->sec");
  Check(media_session_internal::SecondsToMicroseconds(1.5) == 1500000, "sec->us");
  Check(ApproxEqual(media_session_internal::MicrosecondsToSeconds(1500000), 1.5), "us->sec");
  Check(media_session_internal::SecondsToHundredNanoseconds(2.0) == 20000000LL, "sec->100ns");
  Check(ApproxEqual(media_session_internal::HundredNanosecondsToSeconds(20000000LL), 2.0),
        "100ns->sec");

  Check(media_session_internal::AndroidPlaybackStateCode(MediaPlaybackState::None) == 0,
        "Android STATE_NONE");
  Check(media_session_internal::AndroidPlaybackStateCode(MediaPlaybackState::Stopped) == 1,
        "Android STATE_STOPPED");
  Check(media_session_internal::AndroidPlaybackStateCode(MediaPlaybackState::Paused) == 2,
        "Android STATE_PAUSED");
  Check(media_session_internal::AndroidPlaybackStateCode(MediaPlaybackState::Playing) == 3,
        "Android STATE_PLAYING");
  Check(media_session_internal::AndroidPlaybackStateCode(MediaPlaybackState::Buffering) == 6,
        "Android STATE_BUFFERING");

  const uint32_t mask =
      media_session_internal::CommandMaskBit(MediaRemoteCommand::Play) |
      media_session_internal::CommandMaskBit(MediaRemoteCommand::NextTrack) |
      media_session_internal::CommandMaskBit(MediaRemoteCommand::SeekTo);
  const uint64_t android_actions = media_session_internal::AndroidPlaybackActionsMask(mask);
  Check((android_actions & (1ULL << 2)) != 0, "Android ACTION_PLAY");
  Check((android_actions & (1ULL << 5)) != 0, "Android ACTION_SKIP_TO_NEXT");
  Check((android_actions & (1ULL << 8)) != 0, "Android ACTION_SEEK_TO");
  Check((android_actions & (1ULL << 0)) == 0, "Android ACTION_STOP unset");

  Check(media_session_internal::OhosPlaybackStateCode(MediaPlaybackState::None) == 0,
        "OHOS PLAYBACK_STATE_INITIAL");
  Check(media_session_internal::OhosPlaybackStateCode(MediaPlaybackState::Playing) == 2,
        "OHOS PLAYBACK_STATE_PLAY");
  Check(media_session_internal::OhosPlaybackStateCode(MediaPlaybackState::Paused) == 3,
        "OHOS PLAYBACK_STATE_PAUSE");
  Check(media_session_internal::OhosPlaybackStateCode(MediaPlaybackState::Stopped) == 4,
        "OHOS PLAYBACK_STATE_STOP");
  Check(media_session_internal::OhosPlaybackStateCode(MediaPlaybackState::Buffering) == 6,
        "OHOS PLAYBACK_STATE_BUFFERING");

  Check(std::string(media_session_internal::MprisPlaybackStatus(MediaPlaybackState::Playing)) ==
            "Playing",
        "MPRIS Playing");
  Check(std::string(media_session_internal::MprisPlaybackStatus(MediaPlaybackState::Paused)) ==
            "Paused",
        "MPRIS Paused");
  Check(std::string(media_session_internal::MprisPlaybackStatus(MediaPlaybackState::Buffering)) ==
            "Paused",
        "MPRIS Buffering->Paused");
  Check(std::string(media_session_internal::MprisPlaybackStatus(MediaPlaybackState::Stopped)) ==
            "Stopped",
        "MPRIS Stopped");
  Check(media_session_internal::SanitizeMprisBusSuffix("My App 2.0") == "My_App_2_0",
        "MPRIS bus suffix sanitization");
  Check(media_session_internal::SanitizeMprisBusSuffix("123player") == "a123player",
        "MPRIS digit-prefixed bus suffix");
  Check(media_session_internal::SanitizeMprisBusSuffix("!!!") == "nativeapi",
        "MPRIS empty fallback suffix");

  // Clean up commands and session state.
  for (MediaRemoteCommand cmd : all_commands) {
    session.SetCommandEnabled(cmd, false);
  }
  session.Clear();
  Drain();
  SetMainThreadDispatcher(nullptr, nullptr);

  std::cout << "media_session_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
