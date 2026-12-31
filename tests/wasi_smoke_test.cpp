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
                  !LaunchAtLogin::IsSupported() && !NotificationManager::IsSupported() &&
                  !AudioSession::IsSupported() && !AudioPlayer::IsSupported() &&
                  !TrayManager::GetInstance().IsSupported(),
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
    FileDialog dialog(FileDialogMode::OpenFile);
    bool picker_called = false;
    dialog.OpenAsync([&](bool accepted) { picker_called = !accepted; });
    ok &= check(picker_called && dialog.GetResult() == FileDialogResult::Unsupported &&
                    dialog.GetPaths().empty() && dialog.GetSelectedFileCount() == 0,
                "Unsupported file dialog async open must report Unsupported");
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
