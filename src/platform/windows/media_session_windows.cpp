#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
// clang-format off
#include "../../media_session_impl.h"
#include "../../image.h"
#include "image_windows.h"
#include <windows.h>
#undef GetCurrentTime
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Storage.Streams.h>
#include "winrt_wait_windows.h"
// clang-format on

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace nativeapi {
namespace {

namespace WinMedia = winrt::Windows::Media;
namespace WinStreams = winrt::Windows::Storage::Streams;

constexpr UINT kMsgSyncState = WM_APP + 0x31;
constexpr wchar_t kWindowClassName[] = L"NativeApiMediaSessionSmtcWindow";

LRESULT CALLBACK SmtcHiddenWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

bool HasCommand(uint32_t mask, MediaRemoteCommand cmd) {
  return (mask & media_session_internal::CommandMaskBit(cmd)) != 0;
}

}  // namespace

struct MediaSession::Impl::Platform {
  std::mutex mutex;
  std::condition_variable ready_cv;
  std::atomic<bool> alive{true};
  MediaSession::Impl* owner_impl = nullptr;

  NowPlayingMetadata metadata;
  uint64_t artwork_revision = 0;
  uint64_t applied_artwork_revision = 0;
  MediaPlaybackState playback_state = MediaPlaybackState::None;
  uint32_t enabled_commands = 0;
  bool active = false;
  bool dirty_clear = false;

  std::thread sta_thread;
  DWORD sta_thread_id = 0;
  bool sta_started = false;
  bool sta_ready = false;
  bool smtc_available = false;

  bool EnsureThreadLocked(std::unique_lock<std::mutex>& lock) {
    if (sta_started) {
      ready_cv.wait(lock, [&] { return sta_ready; });
      return smtc_available;
    }
    sta_started = true;
    sta_ready = false;
    smtc_available = false;
    sta_thread = std::thread([this]() { RunStaLoop(); });
    ready_cv.wait(lock, [&] { return sta_ready; });
    return smtc_available;
  }

  void PostSyncLocked() {
    if (sta_ready && sta_thread_id != 0) {
      PostThreadMessageW(sta_thread_id, kMsgSyncState, 0, 0);
    }
  }

  void ShutdownThread() {
    DWORD tid = 0;
    bool joinable = false;
    {
      std::unique_lock<std::mutex> lock(mutex);
      alive.store(false, std::memory_order_release);
      if (sta_started) {
        ready_cv.wait(lock, [&] { return sta_ready; });
        tid = sta_thread_id;
        joinable = sta_thread.joinable();
      }
    }
    if (tid != 0) {
      PostThreadMessageW(tid, WM_QUIT, 0, 0);
    }
    if (joinable) {
      sta_thread.join();
    }
  }

  void RunStaLoop() {
    const HRESULT ro_hr = RoInitialize(RO_INIT_SINGLETHREADED);
    const bool ro_inited = SUCCEEDED(ro_hr);

    MSG peek_msg{};
    PeekMessageW(&peek_msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    HINSTANCE hinst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SmtcHiddenWndProc;
    wc.hInstance = hinst;
    wc.lpszClassName = kWindowClassName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kWindowClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                hinst, nullptr);

    WinMedia::SystemMediaTransportControls smtc{nullptr};
    winrt::event_token button_token{};
    winrt::event_token position_token{};

    if (hwnd) {
      try {
        auto interop =
            winrt::get_activation_factory<WinMedia::SystemMediaTransportControls,
                                          ISystemMediaTransportControlsInterop>();
        if (interop) {
          const HRESULT hr =
              interop->GetForWindow(hwnd,
                                    winrt::guid_of<WinMedia::SystemMediaTransportControls>(),
                                    winrt::put_abi(smtc));
          if (FAILED(hr)) {
            smtc = nullptr;
          }
        }
      } catch (...) {
        smtc = nullptr;
      }
    }

    if (smtc) {
      try {
        button_token = smtc.ButtonPressed(
            [this](WinMedia::SystemMediaTransportControls const&,
                   WinMedia::SystemMediaTransportControlsButtonPressedEventArgs const& args) {
              if (!alive.load(std::memory_order_acquire))
                return;
              uint32_t mask = 0;
              MediaSession::Impl* impl = nullptr;
              {
                std::lock_guard<std::mutex> lock(mutex);
                mask = enabled_commands;
                impl = owner_impl;
              }
              if (!impl)
                return;

              MediaRemoteCommand cmd = MediaRemoteCommand::None;
              switch (args.Button()) {
                case WinMedia::SystemMediaTransportControlsButton::Play:
                  cmd = HasCommand(mask, MediaRemoteCommand::Play)
                            ? MediaRemoteCommand::Play
                            : (HasCommand(mask, MediaRemoteCommand::TogglePlayPause)
                                   ? MediaRemoteCommand::TogglePlayPause
                                   : MediaRemoteCommand::None);
                  break;
                case WinMedia::SystemMediaTransportControlsButton::Pause:
                  cmd = HasCommand(mask, MediaRemoteCommand::Pause)
                            ? MediaRemoteCommand::Pause
                            : (HasCommand(mask, MediaRemoteCommand::TogglePlayPause)
                                   ? MediaRemoteCommand::TogglePlayPause
                                   : MediaRemoteCommand::None);
                  break;
                case WinMedia::SystemMediaTransportControlsButton::Stop:
                  if (HasCommand(mask, MediaRemoteCommand::Stop))
                    cmd = MediaRemoteCommand::Stop;
                  break;
                case WinMedia::SystemMediaTransportControlsButton::Next:
                  if (HasCommand(mask, MediaRemoteCommand::NextTrack))
                    cmd = MediaRemoteCommand::NextTrack;
                  break;
                case WinMedia::SystemMediaTransportControlsButton::Previous:
                  if (HasCommand(mask, MediaRemoteCommand::PreviousTrack))
                    cmd = MediaRemoteCommand::PreviousTrack;
                  break;
                case WinMedia::SystemMediaTransportControlsButton::FastForward:
                  if (HasCommand(mask, MediaRemoteCommand::SeekForward))
                    cmd = MediaRemoteCommand::SeekForward;
                  break;
                case WinMedia::SystemMediaTransportControlsButton::Rewind:
                  if (HasCommand(mask, MediaRemoteCommand::SeekBackward))
                    cmd = MediaRemoteCommand::SeekBackward;
                  break;
                default:
                  break;
              }
              if (cmd != MediaRemoteCommand::None) {
                impl->EmitRemoteCommand(cmd, 0.0);
              }
            });

        position_token = smtc.PlaybackPositionChangeRequested(
            [this](WinMedia::SystemMediaTransportControls const&,
                   WinMedia::PlaybackPositionChangeRequestedEventArgs const& args) {
              if (!alive.load(std::memory_order_acquire))
                return;
              uint32_t mask = 0;
              MediaSession::Impl* impl = nullptr;
              {
                std::lock_guard<std::mutex> lock(mutex);
                mask = enabled_commands;
                impl = owner_impl;
              }
              if (impl && HasCommand(mask, MediaRemoteCommand::SeekTo)) {
                const double seconds = media_session_internal::HundredNanosecondsToSeconds(
                    args.RequestedPlaybackPosition().count());
                impl->EmitRemoteCommand(MediaRemoteCommand::SeekTo, seconds);
              }
            });
      } catch (...) {
      }
    }

    {
      std::lock_guard<std::mutex> lock(mutex);
      sta_thread_id = GetCurrentThreadId();
      smtc_available = static_cast<bool>(smtc);
      sta_ready = true;
    }
    ready_cv.notify_all();

    if (smtc) {
      ApplyStateOnSta(smtc);
      MSG msg{};
      while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == kMsgSyncState) {
          ApplyStateOnSta(smtc);
        } else {
          TranslateMessage(&msg);
          DispatchMessageW(&msg);
        }
      }
      try {
        if (button_token.value != 0)
          smtc.ButtonPressed(button_token);
        if (position_token.value != 0)
          smtc.PlaybackPositionChangeRequested(position_token);
        auto updater = smtc.DisplayUpdater();
        updater.ClearAll();
        updater.Update();
        smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Closed);
        smtc.IsEnabled(false);
      } catch (...) {
      }
      smtc = nullptr;
    }

    if (hwnd) {
      DestroyWindow(hwnd);
    }
    if (ro_inited) {
      RoUninitialize();
    }
  }

  void ApplyStateOnSta(WinMedia::SystemMediaTransportControls const& smtc) {
    NowPlayingMetadata meta;
    MediaPlaybackState pb = MediaPlaybackState::None;
    uint32_t mask = 0;
    bool is_active = false;
    bool clear_now = false;
    uint64_t art_rev = 0;
    {
      std::lock_guard<std::mutex> lock(mutex);
      meta = metadata;
      pb = playback_state;
      mask = enabled_commands;
      is_active = active;
      clear_now = dirty_clear;
      dirty_clear = false;
      art_rev = artwork_revision;
    }

    try {
      auto updater = smtc.DisplayUpdater();
      if (clear_now || !is_active) {
        if (clear_now) {
          updater.ClearAll();
          updater.Update();
          applied_artwork_revision = art_rev;
        }
        smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Closed);
        smtc.IsEnabled(false);
        return;
      }

      smtc.IsEnabled(true);
      const bool toggle = HasCommand(mask, MediaRemoteCommand::TogglePlayPause);
      smtc.IsPlayEnabled(toggle || HasCommand(mask, MediaRemoteCommand::Play));
      smtc.IsPauseEnabled(toggle || HasCommand(mask, MediaRemoteCommand::Pause));
      smtc.IsStopEnabled(HasCommand(mask, MediaRemoteCommand::Stop));
      smtc.IsNextEnabled(HasCommand(mask, MediaRemoteCommand::NextTrack));
      smtc.IsPreviousEnabled(HasCommand(mask, MediaRemoteCommand::PreviousTrack));
      smtc.IsFastForwardEnabled(HasCommand(mask, MediaRemoteCommand::SeekForward));
      smtc.IsRewindEnabled(HasCommand(mask, MediaRemoteCommand::SeekBackward));

      switch (pb) {
        case MediaPlaybackState::Playing:
          smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Playing);
          break;
        case MediaPlaybackState::Paused:
          smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Paused);
          break;
        case MediaPlaybackState::Stopped:
          smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Stopped);
          break;
        case MediaPlaybackState::Buffering:
          smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Changing);
          break;
        case MediaPlaybackState::None:
        default:
          smtc.PlaybackStatus(WinMedia::MediaPlaybackStatus::Closed);
          break;
      }

      smtc.PlaybackRate(media_session_internal::EffectivePlaybackRate(pb, meta.playback_rate));

      WinMedia::SystemMediaTransportControlsTimelineProperties timeline;
      timeline.StartTime(winrt::Windows::Foundation::TimeSpan{0});
      timeline.MinSeekTime(winrt::Windows::Foundation::TimeSpan{0});
      const int64_t dur_ticks =
          media_session_internal::SecondsToHundredNanoseconds(meta.duration_seconds);
      const int64_t pos_ticks =
          media_session_internal::SecondsToHundredNanoseconds(meta.elapsed_seconds);
      timeline.EndTime(winrt::Windows::Foundation::TimeSpan{dur_ticks});
      timeline.MaxSeekTime(winrt::Windows::Foundation::TimeSpan{dur_ticks});
      timeline.Position(winrt::Windows::Foundation::TimeSpan{pos_ticks});
      smtc.UpdateTimelineProperties(timeline);

      updater.Type(WinMedia::MediaPlaybackType::Music);
      auto music = updater.MusicProperties();
      music.Title(winrt::to_hstring(meta.title));
      music.Artist(winrt::to_hstring(meta.artist));
      music.AlbumTitle(winrt::to_hstring(meta.album));

      if (applied_artwork_revision != art_rev) {
        applied_artwork_revision = art_rev;
        if (meta.artwork) {
          std::vector<uint8_t> png_bytes;
          if (detail::EncodeImageToPngBytes(*meta.artwork, png_bytes) && !png_bytes.empty()) {
            WinStreams::InMemoryRandomAccessStream stream;
            WinStreams::DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(png_bytes));
            auto store_op = writer.StoreAsync();
            WaitForWinRT(store_op);
            store_op.GetResults();
            auto flush_op = writer.FlushAsync();
            WaitForWinRT(flush_op);
            flush_op.GetResults();
            writer.DetachStream();
            stream.Seek(0);
            updater.Thumbnail(WinStreams::RandomAccessStreamReference::CreateFromStream(stream));
          } else {
            updater.Thumbnail(nullptr);
          }
        } else {
          updater.Thumbnail(nullptr);
        }
      }

      updater.Update();
    } catch (...) {
    }
  }
};

bool MediaSession::IsSupported() {
  return true;
}

MediaSession::Impl::Impl(MediaSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->owner_impl = this;
}

MediaSession::Impl::~Impl() {
  if (platform) {
    platform->ShutdownThread();
  }
}

void MediaSession::Impl::SetMetadata(const NowPlayingMetadata& metadata) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = metadata;
  ++platform->artwork_revision;
  platform->PostSyncLocked();
}

void MediaSession::Impl::SetPlaybackState(MediaPlaybackState state) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->playback_state = state;
  platform->PostSyncLocked();
}

MediaPlaybackState MediaSession::Impl::GetPlaybackState() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->playback_state;
}

void MediaSession::Impl::SetCommandEnabled(MediaRemoteCommand command, bool is_enabled) {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return;
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (is_enabled) {
    platform->enabled_commands |= bit;
  } else {
    platform->enabled_commands &= ~bit;
  }
  platform->PostSyncLocked();
}

bool MediaSession::Impl::IsCommandEnabled(MediaRemoteCommand command) const {
  const uint32_t bit = media_session_internal::CommandMaskBit(command);
  if (!bit)
    return false;
  std::lock_guard<std::mutex> lock(platform->mutex);
  return (platform->enabled_commands & bit) != 0;
}

bool MediaSession::Impl::SetActive(bool is_active) {
  std::unique_lock<std::mutex> lock(platform->mutex);
  if (is_active) {
    if (!platform->EnsureThreadLocked(lock)) {
      platform->active = false;
      return false;
    }
    platform->active = true;
    platform->PostSyncLocked();
    return true;
  }
  platform->active = false;
  platform->PostSyncLocked();
  return true;
}

bool MediaSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

void MediaSession::Impl::Clear() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->metadata = NowPlayingMetadata{};
  ++platform->artwork_revision;
  platform->playback_state = MediaPlaybackState::None;
  platform->active = false;
  platform->dirty_clear = true;
  platform->PostSyncLocked();
}

void MediaSession::Impl::StartListening() {}

void MediaSession::Impl::StopListening() {}

}  // namespace nativeapi
