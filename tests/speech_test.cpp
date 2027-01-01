#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "../src/capi/speech_recognizer_c.h"
#include "../src/capi/speech_synthesizer_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/speech_recognizer.h"
#include "../src/speech_recognizer_impl.h"
#include "../src/speech_synthesizer.h"
#include "../src/speech_synthesizer_impl.h"

namespace {

using namespace nativeapi;

int g_failures = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  } else {
    std::cout << "  ok: " << what << std::endl;
  }
}

void TestOptionNormalization() {
  SpeechSynthesisOptions opts;
  opts.rate = -10.0;
  opts.pitch = 99.0;
  opts.volume = std::numeric_limits<double>::quiet_NaN();
  const auto normalized = speech_synthesizer_internal::NormalizeOptions(opts);
  Check(std::abs(normalized.rate - speech_synthesizer_internal::kMinRate) < 1e-9,
        "clamps low speech rate");
  Check(std::abs(normalized.pitch - speech_synthesizer_internal::kMaxPitch) < 1e-9,
        "clamps high speech pitch");
  Check(std::abs(normalized.volume - 1.0) < 1e-9, "defaults NaN volume to 1.0");

  Check(speech_recognizer_internal::NormalizeLinearRms(0.0) == 0.0,
        "zero linear RMS maps to 0.0");
  Check(speech_recognizer_internal::NormalizeLinearRms(1.0) == 1.0,
        "full-scale linear RMS maps to 1.0");
  const double mid_rms = speech_recognizer_internal::NormalizeLinearRms(0.056234);  // ~-25 dBFS
  Check(mid_rms > 0.45 && mid_rms < 0.55, "mid linear RMS maps near 0.5");
  Check(speech_recognizer_internal::NormalizeAndroidRmsDb(-2.0) == 0.0,
        "Android -2 dB maps to 0.0");
  Check(speech_recognizer_internal::NormalizeAndroidRmsDb(10.0) == 1.0,
        "Android 10 dB maps to 1.0");
}

void TestSynthesizerLifecycle() {
  auto synth = std::make_shared<SpeechSynthesizer>();
  Check(synth->GetState() == SpeechSynthesizerState::Idle, "synthesizer starts Idle");
  Check(!synth->IsSpeaking(), "synthesizer starts not speaking");
  Check(!synth->IsPaused(), "synthesizer starts not paused");
  Check(!synth->Speak(""), "rejects empty text");
  Check(!synth->Pause(), "cannot pause when idle");
  Check(!synth->Resume(), "cannot resume when idle");
  Check(!synth->Stop(), "stop returns false when idle");

  const auto voices = synth->GetAvailableVoices();
  if (!SpeechSynthesizer::IsSupported()) {
    Check(voices.empty(), "unsupported platform returns no voices");
    Check(!synth->Speak("hello"), "unsupported platform rejects Speak()");
  } else {
    // On Apple platforms, GetAvailableVoices() succeeds without crashing and
    // each returned voice exposes valid accessors.
    for (const auto& voice : voices) {
      Check(voice != nullptr, "voice entry is non-null");
      if (voice) {
        Check(!voice->GetId().empty(), "voice has non-empty id");
      }
      break;
    }
  }
}

void TestRecognizerLifecycle() {
  auto rec = std::make_shared<SpeechRecognizer>();
  Check(!rec->IsListening(), "recognizer starts not listening");
  Check(rec->GetTranscript().empty(), "recognizer starts with empty transcript");
  Check(rec->GetAudioLevel() == 0.0, "recognizer starts with 0.0 audio level");
  rec->Stop();
  rec->Cancel();

  if (!SpeechRecognizer::IsSupported()) {
    std::vector<std::function<void()>> posted;
    SetMainThreadDispatcher(
        [&posted](std::function<void()> fn) {
          posted.push_back(std::move(fn));
          return true;
        },
        []() { return true; });
    auto drain = [&posted]() {
      while (!posted.empty()) {
        auto batch = std::move(posted);
        posted.clear();
        for (auto& fn : batch) {
          fn();
        }
      }
    };

    Check(rec->GetAuthorizationStatus() == SpeechAuthorizationStatus::Unavailable,
          "unsupported platform reports Unavailable authorization");
    bool called = false;
    SpeechAuthorizationStatus received = SpeechAuthorizationStatus::Authorized;
    rec->RequestAuthorization([&](const SpeechAuthorizationResult& result) {
      called = true;
      received = result.status;
    });
    drain();
    Check(called && received == SpeechAuthorizationStatus::Unavailable,
          "unsupported platform delivers Unavailable in RequestAuthorization");
    Check(!rec->Start(), "unsupported platform rejects Start()");
    SetMainThreadDispatcher(nullptr, nullptr);
  }

  Check(native_speech_synthesizer_is_supported() == SpeechSynthesizer::IsSupported(),
        "C API speech synthesizer is_supported matches C++");
  Check(native_speech_recognizer_is_supported() == SpeechRecognizer::IsSupported(),
        "C API speech recognizer is_supported matches C++");
}

}  // namespace

int main() {
  std::cout << "speech_test" << std::endl;
  TestOptionNormalization();
  TestSynthesizerLifecycle();
  TestRecognizerLifecycle();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed" << std::endl;
    return EXIT_FAILURE;
  }
  std::cout << "all checks passed" << std::endl;
  return EXIT_SUCCESS;
}
