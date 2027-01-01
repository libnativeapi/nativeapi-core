#include "../src/audio_capturer_impl.h"
#include "../src/capi/audio_capturer_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/screen_capturer.h"
#if defined(__APPLE__) && !TARGET_OS_IPHONE
#include "../src/platform/macos/audio_pcm_macos.h"
#endif
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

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

  // Verify raw PCM callback on audio thread + 16 kHz mono + application_identifier filtering.
  {
    AudioCapturer raw_audio;
    std::atomic<int> raw_callbacks{0};
    std::atomic<int> base64_callbacks{0};
    std::atomic<bool> saw_off_main{false};
    std::atomic<bool> payload_ok{false};
    const auto main_tid = std::this_thread::get_id();
    raw_audio.AddListener<AudioCaptureSamplesEvent>([&](const auto&) { ++base64_callbacks; });
    int raw_stopped = 0;
    std::string raw_stop_msg;
    raw_audio.AddListener<AudioCaptureStoppedEvent>([&](const auto& event) {
      ++raw_stopped;
      raw_stop_msg = event.GetMessage();
    });
    CHECK(raw_audio.SetPcmCallback([&](std::vector<uint8_t> pcm) {
      ++raw_callbacks;
      if (std::this_thread::get_id() != main_tid)
        saw_off_main = true;
      if (pcm.size() >= 4 && pcm[0] == 0 && pcm[1] == 1 && pcm[2] == 2 && pcm[3] == 3)
        payload_ok = true;
    }));
    AudioCaptureOptions options;
    options.application_identifier = "Test";
    options.sample_rate = 16000;
    options.channel_count = 1;
    options.deliver_on_audio_thread = true;
    CHECK(raw_audio.StartWithOptions(options));
    CHECK(raw_audio.GetSampleRate() == 16000 && raw_audio.GetChannelCount() == 1);
    CHECK(!raw_audio.SetPcmCallback({}));
    for (int i = 0; i < 100 && raw_callbacks.load() == 0; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(raw_callbacks.load() > 0 && payload_ok.load() && saw_off_main.load());
    CHECK(base64_callbacks.load() == 0);
    CHECK(raw_audio.Stop());
    for (int i = 0; i < 100 && !raw_stopped; ++i)
      RunMainThreadLoopFor(20);
    CHECK(raw_stopped == 1 && raw_stop_msg.empty());
  }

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
  CHECK(audio.GetSampleRate() == 48000 && audio.GetChannelCount() == 2);
  CHECK(!audio.Start(static_cast<size_t>(-1), false));
  CHECK(!audio.IsActive() && !audio.IsPaused());
  CHECK(!audio.Pause() && !audio.Resume() && !audio.Stop());

  // Options validation.
  {
    AudioCaptureOptions invalid_rate;
    invalid_rate.sample_rate = 7999;
    CHECK(!audio.StartWithOptions(invalid_rate));
    invalid_rate.sample_rate = 192001;
    CHECK(!audio.StartWithOptions(invalid_rate));

    AudioCaptureOptions invalid_channels;
    invalid_channels.channel_count = 0;
    CHECK(!audio.StartWithOptions(invalid_channels));
    invalid_channels.channel_count = 3;
    CHECK(!audio.StartWithOptions(invalid_channels));

    AudioCaptureOptions conflicting_target;
    conflicting_target.process_id = 123;
    conflicting_target.application_identifier = "com.example.App";
    CHECK(!audio.StartWithOptions(conflicting_target));

    AudioCaptureOptions whitespace_id;
    whitespace_id.application_identifier = "   ";
    CHECK(!audio.StartWithOptions(whitespace_id));

    AudioCaptureOptions nul_id;
    nul_id.application_identifier = std::string("com.example\0app", 15);
    CHECK(!audio.StartWithOptions(nul_id));
  }

  CHECK(audio.SetPcmCallback([](std::vector<uint8_t>) {}));
  CHECK(audio.ClearPcmCallback());

  auto handle = native_audio_capturer_create();
  CHECK(handle && !native_audio_capturer_is_active(handle));
  CHECK(native_audio_capturer_get_sample_rate(handle) == 48000);
  CHECK(native_audio_capturer_get_channel_count(handle) == 2);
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

  // Raw PCM callback: audio-thread direct delivery (mono 2-byte alignment, zero UI dispatch, zero Base64).
  {
    auto raw_session = std::make_shared<AudioSession>();
    int base64_count = 0;
    raw_session->notify = [&](std::string, bool) { ++base64_count; };
    std::vector<std::vector<uint8_t>> received;
    raw_session->pcm_callback = [&](std::vector<uint8_t> bytes) {
      received.push_back(std::move(bytes));
    };
    raw_session->sample_rate = 16000;
    raw_session->channel_count = 1;
    raw_session->deliver_on_audio_thread = true;
    raw_session->state = AudioState::Active;

    tasks.clear();
    const uint8_t mono_sample[] = {0x34, 0x12};
    raw_session->Samples(mono_sample, 1);  // Misaligned for mono (2 bytes/frame).
    CHECK(received.empty());
    raw_session->Samples(mono_sample, 2);
    CHECK(tasks.empty());
    CHECK(base64_count == 0);
    CHECK(received.size() == 1 && received[0] == (std::vector<uint8_t>{0x34, 0x12}));

    // Raw PCM callback with deliver_on_audio_thread = false uses main-thread dispatcher, skips Base64.
    raw_session->deliver_on_audio_thread = false;
    raw_session->Samples(mono_sample, 2);
    CHECK(tasks.size() == 1 && received.size() == 1);
    tasks.front()();
    tasks.clear();
    CHECK(base64_count == 0 && received.size() == 2 &&
          received[1] == (std::vector<uint8_t>{0x34, 0x12}));
  }

  SetMainThreadDispatcher(nullptr, nullptr);

#if defined(__APPLE__) && !TARGET_OS_IPHONE
  // 48 kHz stereo planar -> 48 kHz stereo Int16LE
  {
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

    // Downmix 48 kHz stereo -> 48 kHz mono.
    CHECK(ConvertAudioPCM(format, list, 2, pcm, 48000, 1));
    CHECK(pcm.size() == 2 && pcm[0] == 0 && pcm[1] == 0);
  }

  // 48 kHz stereo planar -> 16 kHz mono (downmix + 3x downsample)
  {
    AudioStreamBasicDescription format{};
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsNonInterleaved;
    format.mSampleRate = 48000;
    format.mChannelsPerFrame = 2;
    format.mBitsPerChannel = 32;
    float left[6]{0.5f, 0.5f, 0.5f, -0.5f, -0.5f, -0.5f};
    float right[6]{0.5f, 0.5f, 0.5f, -0.5f, -0.5f, -0.5f};
    alignas(AudioBufferList) unsigned char storage[sizeof(AudioBufferList) + sizeof(AudioBuffer)]{};
    auto& list = *reinterpret_cast<AudioBufferList*>(storage);
    list.mNumberBuffers = 2;
    list.mBuffers[0] = {1, sizeof(left), left};
    list.mBuffers[1] = {1, sizeof(right), right};
    std::vector<int16_t> pcm;
    CHECK(ConvertAudioPCM(format, list, 6, pcm, 16000, 1));
    CHECK((pcm == std::vector<int16_t>{16384, -16384}));
  }

  // 16 kHz mono -> 16 kHz mono direct
  {
    AudioStreamBasicDescription format{};
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagIsFloat;
    format.mSampleRate = 16000;
    format.mChannelsPerFrame = 1;
    format.mBitsPerChannel = 32;
    float samples[]{0.25f, -0.25f};
    AudioBufferList list{};
    list.mNumberBuffers = 1;
    list.mBuffers[0] = {1, sizeof(samples), samples};
    std::vector<int16_t> pcm;
    CHECK(ConvertAudioPCM(format, list, 2, pcm, 16000, 1));
    CHECK((pcm == std::vector<int16_t>{8192, -8192}));

    // Upmix 16 kHz mono -> 16 kHz stereo.
    CHECK(ConvertAudioPCM(format, list, 2, pcm, 16000, 2));
    CHECK((pcm == std::vector<int16_t>{8192, 8192, -8192, -8192}));
  }
#endif
  return 0;
}
