#include <iostream>
#include "../src/foundation/dispatcher.h"
#include "nativeapi.h"

extern "C" int wasi_c_smoke_test(void);

int main() {
  using namespace nativeapi;
  auto check = [](bool condition, const char* message) {
    if (!condition)
      std::cerr << message << '\n';
    return condition;
  };
  bool ok = check(wasi_c_smoke_test(), "C ABI smoke test failed");
  ok &= check(IsMainThread(), "Single-threaded WASI must treat caller as main thread");
  const auto& files = FileManager::GetInstance();
  ok &= check(!FileManager::IsDiskSpaceSupported() && files.GetDiskMountPoints().empty() &&
                  !files.GetDiskSpaceForPath(".").success,
              "WASI must not expose host disk space");
  Window window;
  Window wrapped(reinterpret_cast<void*>(1));
  ok &= check(!window.GetNativeObject() && !wrapped.GetNativeObject() &&
                  window.GetId() == IdAllocator::kInvalidId && !window.Close() &&
                  !window.IsVisible() && !Window::IsDockingSupported(),
              "Desktop windows must remain unavailable");
  ok &= check(WindowManager::GetInstance().GetAll().empty() &&
                  DisplayManager::GetInstance().GetAll().empty(),
              "No synthetic windows or displays should be reported");
  ok &= check(!View::IsSupported() && !FileDialog::IsSupported() && !SecureStorage::IsAvailable() &&
                  !Preferences::IsSupported() && !Preferences().GetOptional("k").has_value() &&
                  !LaunchAtLogin::IsSupported() && !NotificationManager::IsSupported() &&
                  !MediaSession::IsSupported() &&
                  !AudioSession::IsSupported() && !AudioPlayer::IsSupported() &&
                  !MediaPicker::IsSupported() && !MediaPicker::IsCameraSupported() &&
                  !InAppReview::IsSupported() && !TrayManager::GetInstance().IsSupported() &&
                  !BackgroundTaskManager::IsSupported() &&
                  BackgroundTaskManager::GetInstance().BeginTask("wasi", nullptr) == 0 &&
                  !BackgroundTaskManager::GetInstance().EndTask(1) &&
                  BackgroundTaskManager::GetInstance().GetRemainingTimeMs(1) == 0,
              "Desktop services must report unavailable");
  ok &= check(!AudioSession::GetInstance().Configure(AudioSessionCategory::Playback, false) &&
                  AudioSession::GetInstance().GetCategory() == AudioSessionCategory::Ambient &&
                  !AudioSession::GetInstance().SetActive(true) &&
                  !AudioSession::GetInstance().IsActive() &&
                  !AudioSession::GetInstance().SetSpeakerphoneOn(true) &&
                  !AudioSession::GetInstance().IsSpeakerphoneOn() &&
                  AudioSession::GetInstance().GetCurrentRoute() == AudioRoute::Unknown,
              "WASI AudioSession must remain unsupported");
  {
    AudioPlayer player;
    ok &= check(!player.SetSourceFile("/test.wav") && !player.SetSourceUrl("https://example.com/a.mp3") &&
                    !player.Play() && !player.Pause() && !player.Stop() && !player.Seek(0.5) &&
                    !player.SetPlaybackRate(1.5) && player.GetState() == AudioPlayerState::Idle &&
                    !player.IsPlaying() && player.GetDuration() == 0.0 && player.GetPosition() == 0.0,
                "WASI AudioPlayer must remain unsupported");
  }
  {
    CanvasView canvas;
    ok &= check(!CanvasView::IsAntialiasingControlSupported() && canvas.IsAntialiased() &&
                    !canvas.SetAntialiased(false) && canvas.IsAntialiased() &&
                    !canvas.SetAntialiased(true) && canvas.IsAntialiased(),
                "Unsupported CanvasView must report antialiasing control unavailable and stay true");
  }
  {
    bool review_called = false;
    bool listing_called = false;
    InAppReview::GetInstance().RequestReview([&](bool ok_val) { review_called = !ok_val; });
    InAppReview::GetInstance().OpenStoreListing("123456789",
                                                [&](bool ok_val) { listing_called = !ok_val; });
    ok &= check(review_called && listing_called,
                "Unsupported InAppReview calls must complete with failure");
  }

  ok &= check(MediaSession::GetInstance().GetPlaybackState() == MediaPlaybackState::None &&
                  !MediaSession::GetInstance().IsCommandEnabled(MediaRemoteCommand::Play) &&
                  !MediaSession::GetInstance().SetActive(true) &&
                  !MediaSession::GetInstance().IsActive(),
              "WASI MediaSession must remain unsupported");
  {
    AudioRecorder recorder;
    AudioFileRecordOptions file_opts;
    file_opts.output_path = "/tmp/wasi.m4a";
    AudioStreamRecordOptions stream_opts;
    ok &= check(!AudioRecorder::IsSupported() &&
                    !AudioRecorder::IsFormatSupported(AudioRecordFormat::AacM4a) &&
                    !AudioRecorder::IsFormatSupported(AudioRecordFormat::WavPcm16) &&
                    !AudioRecorder::IsFormatSupported(AudioRecordFormat::OpusOgg) &&
                    !recorder.StartToFile(file_opts) && !recorder.StartStream(stream_opts) &&
                    !recorder.Pause() && !recorder.Resume() && !recorder.Stop() &&
                    !recorder.Cancel() && recorder.GetState() == AudioRecorderState::Idle &&
                    !recorder.IsActive() && recorder.GetDuration() == 0.0,
                "WASI AudioRecorder must remain unsupported");
  }
  {
    FileDialog dialog(FileDialogMode::OpenFile);
    bool picker_called = false;
    dialog.OpenAsync([&](bool accepted) { picker_called = !accepted; });
    ok &= check(picker_called && dialog.GetResult() == FileDialogResult::Unsupported &&
                    dialog.GetPaths().empty() && dialog.GetSelectedFileCount() == 0,
                "Unsupported file dialog async open must report Unsupported");
  }
  {
    MessageDialog dialog("Title", "Message");
    bool dialog_called = false;
    dialog.OpenAsync([&](bool presented) { dialog_called = !presented; });
    ok &= check(dialog_called && !dialog.IsOpen() &&
                    dialog.GetResult() == MessageDialogResult::None,
                "Unsupported message dialog async open must complete with false");
  }
  Menu menu;
  menu.AddItem(std::make_shared<MenuItem>("Open"));
  ok &= check(!Menu::IsBackendSupported(MenuBackend::Native) &&
                  !Menu::IsBackendSupported(MenuBackend::WinUI3) &&
                  !menu.SetBackend(MenuBackend::Native) &&
                  !menu.SetBackend(MenuBackend::WinUI3) &&
                  menu.GetBackend() == MenuBackend::Native &&
                  !menu.Open(PositioningStrategy::Absolute({10, 10})) && !menu.Close(),
              "WASI menus must report all backends unsupported and fail to open");
  bool called = false;
  Clipboard::GetInstance().ReadText(
      [&](bool success, std::optional<std::string> text) { called = !success && !text; });
  ok &= check(called, "Unsupported clipboard reads must complete with failure");
  bool write_called = false;
  Clipboard::GetInstance().WriteTextAsync("hello", [&](bool success) { write_called = !success; });
  ok &= check(write_called, "Unsupported clipboard async writes must complete with failure");
  bool url_async_called = false;
  UrlOpener::GetInstance().OpenAsync("https://example.com", [&](const UrlOpenResult& result) {
    url_async_called =
        !result.success && result.error_code == UrlOpenErrorCode::kUnsupportedPlatform;
  });
  ok &= check(url_async_called,
              "Unsupported UrlOpener::OpenAsync must complete with kUnsupportedPlatform");
  ok &= check(!WebAuthSession::IsSupported() && !WebAuthSession::IsEphemeralSupported(),
              "WASI WebAuthSession must report unsupported");
  {
    WebAuthSession auth("https://example.com/oauth", "myapp");
    bool auth_called = false;
    const bool started = auth.Start([&](const WebAuthResult& r) {
      auth_called = (r.status == WebAuthStatus::BrowserUnavailable);
    });
    ok &= check(!started && auth_called && !auth.IsActive(),
                "Unsupported WebAuthSession::Start must report BrowserUnavailable");
  }
  ok &= check(!IsMainThreadDispatchSupported() && !RunMainThreadLoopFor(1),
              "No native event loop should be advertised");
  bool dispatched = false;
  SetMainThreadDispatcher(
      [&](std::function<void()> fn) {
        fn();
        return true;
      },
      [] { return true; });
  ok &= check(RunOnMainThread([&] { dispatched = true; }) && dispatched,
              "Embedder dispatcher must remain usable");
  SetMainThreadDispatcher({}, {});
  return ok ? 0 : 1;
}
