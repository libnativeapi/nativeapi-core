#include "../src/audio_capturer_impl.h"
#include "../src/capi/audio_capturer_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/screen_capturer.h"
#if defined(__APPLE__) && !TARGET_OS_IPHONE
#include "../src/platform/macos/audio_pcm_macos.h"
#endif
#include <iostream>

#define CHECK(expr)                                                 \
  do {                                                              \
    if (!(expr)) {                                                  \
      std::cerr << #expr << " failed at line " << __LINE__ << '\n'; \
      return 1;                                                     \
    }                                                               \
  } while (0)

#if defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#include <cstdlib>
static int TestPipeWire() {
  using namespace nativeapi;
  if (!dlopen("libjson-c.so.5", RTLD_NOW))
    return 77;
  CHECK(AudioCapturer::IsSupported() && AudioCapturer::IsApplicationCaptureSupported());
  CHECK(!AudioCapturer::IsOwnAudioExclusionSupported());
  auto apps = AudioCapturer::GetRunningApplications();
  CHECK(apps.size() == 1 && apps[0]->GetProcessId() == 456 && apps[0]->GetName() == "Test");
  AudioCapturer audio;
  int callbacks = 0, stopped = 0;
  std::string last, message;
  audio.AddListener<AudioCaptureSamplesEvent>([&](const auto& event) {
    ++callbacks;
    last = event.GetPcmBase64();
  });
  audio.AddListener<AudioCaptureStoppedEvent>([&](const auto& event) {
    ++stopped;
    message = event.GetMessage();
  });
  CHECK(!audio.Start(0, true));
  CHECK(audio.Start(456, false));
  CHECK(audio.Pause() && audio.IsPaused() && !audio.Pause());
  RunMainThreadLoopFor(100);
  CHECK(!callbacks && audio.Resume());
  for (int i = 0; i < 100 && !callbacks; ++i)
    RunMainThreadLoopFor(20);
  CHECK(callbacks && last == "AAECAw==");
  CHECK(audio.Stop() && !audio.Stop());
  for (int i = 0; i < 100 && !stopped; ++i)
    RunMainThreadLoopFor(20);
  CHECK(stopped == 1 && message.empty() && !audio.IsActive() && !audio.Start(456, false));
  AudioCapturer missing;
  missing.AddListener<AudioCaptureStoppedEvent>(
      [&](const auto& event) { message = event.GetMessage(); });
  CHECK(missing.Start(457, false));
  for (int i = 0; i < 100 && message.empty(); ++i)
    RunMainThreadLoopFor(20);
  CHECK(!message.empty());
  return 0;
}
#endif

int main() {
  using namespace nativeapi;
  using namespace nativeapi::detail;
  SetMainThread();
#if defined(__linux__) && !defined(__ANDROID__)
  if (std::getenv("NATIVEAPI_TEST_PIPEWIRE_FIXTURE"))
    return TestPipeWire();
#endif
  // No permission request and no live capture in automated tests.
  (void)ScreenCapturer::HasPermission();
  for (const auto& app : AudioCapturer::GetRunningApplications()) {
    CHECK(app && app->GetProcessId() > 0);
  }
  AudioCapturer audio;
  CHECK(!audio.Start(static_cast<size_t>(-1), false));
  CHECK(!audio.IsActive() && !audio.IsPaused());
  CHECK(!audio.Pause() && !audio.Resume() && !audio.Stop());
  auto handle = native_audio_capturer_create();
  CHECK(handle && !native_audio_capturer_is_active(handle));
  native_audio_capturer_free(handle);

  std::vector<std::function<void()>> tasks;
  SetMainThreadDispatcher(
      [&](auto task) {
        tasks.emplace_back(std::move(task));
        return true;
      },
      nullptr);
  auto session = std::make_shared<AudioSession>();
  std::vector<std::string> samples;
  session->notify = [&](std::string bytes, bool) { samples.push_back(std::move(bytes)); };
  session->state = AudioState::Active;
  const unsigned char frame[] = {0, 1, 2, 3};
  session->Samples(frame, 3);
  CHECK(tasks.empty());
  session->Samples(frame, 4);
  session->state = AudioState::Paused;
  ++session->generation;
  session->Samples(frame, 4);
  session->state = AudioState::Active;
  CHECK(tasks.size() == 1);
  tasks.front()();
  tasks.clear();
  CHECK(samples.empty());
  for (int i = 0; i < 30; ++i)
    session->Samples(frame, 4);
  CHECK(tasks.size() == 16);
  tasks.front()();
  CHECK(samples.size() == 1 && samples.front() == "AAECAw==");
  session->state = AudioState::Stopping;
  for (size_t i = 1; i < tasks.size(); ++i)
    tasks[i]();
  CHECK(samples.size() == 1 && !session->pending && session->Finished());
  SetMainThreadDispatcher(nullptr, nullptr);

#if defined(__APPLE__) && !TARGET_OS_IPHONE
  AudioStreamBasicDescription format{};
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsNonInterleaved;
  format.mSampleRate = 48000;
  format.mChannelsPerFrame = 2;
  format.mBitsPerChannel = 32;
  float left[]{-1, 0.5f}, right[]{1, -0.5f};
  alignas(AudioBufferList) unsigned char storage[sizeof(AudioBufferList) + sizeof(AudioBuffer)]{};
  auto& list = *reinterpret_cast<AudioBufferList*>(storage);
  list.mNumberBuffers = 2;
  list.mBuffers[0] = {1, sizeof(left), left};
  list.mBuffers[1] = {1, sizeof(right), right};
  std::vector<int16_t> pcm;
  CHECK(ConvertAudioPCM(format, list, 2, pcm));
  CHECK((pcm == std::vector<int16_t>{-32768, 32767, 16384, -16384}));
  CHECK(!ConvertAudioPCM(format, list, 3, pcm));
#endif
  return 0;
}
