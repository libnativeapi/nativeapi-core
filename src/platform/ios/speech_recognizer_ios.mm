#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#import <Speech/Speech.h>

asm(".linker_option \"-framework\", \"AVFoundation\"");
asm(".linker_option \"-weak_framework\", \"Speech\"");

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "../../foundation/log.h"
#include "../../speech_recognizer_impl.h"

namespace nativeapi {
namespace {

bool HasInfoPlistKey(NSString* key) {
  id val = [[NSBundle mainBundle] objectForInfoDictionaryKey:key];
  return [val isKindOfClass:[NSString class]] && [(NSString*)val length] > 0;
}

std::string NSStringToStd(NSString* str) {
  if (!str) return {};
  const char* utf8 = [str UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

bool IsSpeechFrameworkAvailable() {
  return [SFSpeechRecognizer class] != nil;
}

SpeechAuthorizationStatus QueryCombinedAuthorizationStatus() {
  if (!IsSpeechFrameworkAvailable()) {
    return SpeechAuthorizationStatus::Unavailable;
  }

  const SFSpeechRecognizerAuthorizationStatus speech_status =
      [SFSpeechRecognizer authorizationStatus];
  if (speech_status == SFSpeechRecognizerAuthorizationStatusRestricted) {
    return SpeechAuthorizationStatus::Unavailable;
  }
  if (speech_status == SFSpeechRecognizerAuthorizationStatusDenied) {
    return SpeechAuthorizationStatus::Denied;
  }

  int mic_state = 0;  // 0 = undetermined, 1 = granted, 2 = denied
  if (@available(iOS 17.0, *)) {
    const AVAudioApplicationRecordPermission perm =
        [[AVAudioApplication sharedInstance] recordPermission];
    if (perm == AVAudioApplicationRecordPermissionGranted) {
      mic_state = 1;
    } else if (perm == AVAudioApplicationRecordPermissionDenied) {
      mic_state = 2;
    }
  } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const AVAudioSessionRecordPermission perm = [[AVAudioSession sharedInstance] recordPermission];
    if (perm == AVAudioSessionRecordPermissionGranted) {
      mic_state = 1;
    } else if (perm == AVAudioSessionRecordPermissionDenied) {
      mic_state = 2;
    }
#pragma clang diagnostic pop
  }

  if (mic_state == 2) {
    return SpeechAuthorizationStatus::Denied;
  }
  if (speech_status == SFSpeechRecognizerAuthorizationStatusAuthorized && mic_state == 1) {
    return SpeechAuthorizationStatus::Authorized;
  }
  return SpeechAuthorizationStatus::NotDetermined;
}

struct IosSpeechRecState {
  explicit IosSpeechRecState(speech_recognizer_internal::EventSink event_sink)
      : sink(std::move(event_sink)) {}

  speech_recognizer_internal::EventSink sink;
  mutable std::mutex mutex;
  bool alive = true;
  bool is_listening = false;
  uint64_t session_id = 0;
  std::string transcript;
  double audio_level = 0.0;
  std::chrono::steady_clock::time_point last_level_emit{};

  AVAudioEngine* audio_engine = nil;
  SFSpeechRecognizer* recognizer = nil;
  SFSpeechAudioBufferRecognitionRequest* request = nil;
  SFSpeechRecognitionTask* task = nil;
  id interruption_observer = nil;
  id route_change_observer = nil;
  id media_reset_observer = nil;
};

void RemoveObserversLocked(const std::shared_ptr<IosSpeechRecState>& state) {
  NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
  if (state->interruption_observer) {
    [center removeObserver:state->interruption_observer];
    state->interruption_observer = nil;
  }
  if (state->route_change_observer) {
    [center removeObserver:state->route_change_observer];
    state->route_change_observer = nil;
  }
  if (state->media_reset_observer) {
    [center removeObserver:state->media_reset_observer];
    state->media_reset_observer = nil;
  }
}

void CleanupAudioSessionLocked(const std::shared_ptr<IosSpeechRecState>& state,
                               bool cancel_task) {
  RemoveObserversLocked(state);

  if (state->audio_engine) {
    AVAudioInputNode* input = state->audio_engine.inputNode;
    if (input) {
      [input removeTapOnBus:0];
    }
    if (state->audio_engine.isRunning) {
      [state->audio_engine stop];
    }
#if !__has_feature(objc_arc)
    [state->audio_engine release];
#endif
    state->audio_engine = nil;
  }

  if (state->request) {
    [state->request endAudio];
#if !__has_feature(objc_arc)
    [state->request release];
#endif
    state->request = nil;
  }

  if (state->task) {
    if (cancel_task) {
      [state->task cancel];
    }
#if !__has_feature(objc_arc)
    [state->task release];
#endif
    state->task = nil;
  }

  if (state->recognizer) {
#if !__has_feature(objc_arc)
    [state->recognizer release];
#endif
    state->recognizer = nil;
  }

  state->is_listening = false;
  state->audio_level = 0.0;

  NSError* deactivate_err = nil;
  [[AVAudioSession sharedInstance]
        setActive:NO
      withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
            error:&deactivate_err];
}

void HandleInterruption(const std::shared_ptr<IosSpeechRecState>& state, uint64_t expected_session) {
  std::string partial;
  bool should_emit = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->alive || !state->is_listening || state->session_id != expected_session) {
      return;
    }
    partial = state->transcript;
    ++state->session_id;
    CleanupAudioSessionLocked(state, /*cancel_task=*/true);
    should_emit = true;
  }
  if (should_emit && state->sink.emit_interrupted) {
    state->sink.emit_interrupted(partial);
  }
}

}  // namespace

struct SpeechRecognizer::Impl::Platform {
  std::shared_ptr<IosSpeechRecState> state;

  ~Platform() {
    if (!state) return;
    std::lock_guard<std::mutex> lock(state->mutex);
    state->alive = false;
    ++state->session_id;
    state->sink.Reset();
    CleanupAudioSessionLocked(state, /*cancel_task=*/true);
  }
};

bool SpeechRecognizer::IsSupported() {
  return IsSpeechFrameworkAvailable();
}

SpeechRecognizer::Impl::Impl(SpeechRecognizer* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {
  platform->state = std::make_shared<IosSpeechRecState>(MakeEventSink());
}

SpeechRecognizer::Impl::~Impl() = default;

SpeechAuthorizationStatus SpeechRecognizer::Impl::GetAuthorizationStatus() const {
  return QueryCombinedAuthorizationStatus();
}

void SpeechRecognizer::Impl::RequestAuthorization(
    std::function<void(const SpeechAuthorizationResult&)> callback) {
  if (!IsSpeechFrameworkAvailable()) {
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Unavailable);
    return;
  }

  // Guard missing TCC Info.plist descriptions so we never abort under iOS TCC.
  if (!HasInfoPlistKey(@"NSSpeechRecognitionUsageDescription") ||
      !HasInfoPlistKey(@"NSMicrophoneUsageDescription")) {
    NATIVEAPI_LOG_ERROR("SpeechRecognizer",
                        "Missing NSSpeechRecognitionUsageDescription or "
                        "NSMicrophoneUsageDescription in Info.plist");
    speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
        std::move(callback), SpeechAuthorizationStatus::Denied);
    return;
  }

  auto shared_cb =
      std::make_shared<std::function<void(const SpeechAuthorizationResult&)>>(std::move(callback));

  [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus speech_status) {
    if (speech_status == SFSpeechRecognizerAuthorizationStatusRestricted) {
      speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
          *shared_cb, SpeechAuthorizationStatus::Unavailable);
      return;
    }
    if (speech_status != SFSpeechRecognizerAuthorizationStatusAuthorized) {
      speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
          *shared_cb, SpeechAuthorizationStatus::Denied);
      return;
    }

    auto finish_mic = [shared_cb](BOOL granted) {
      speech_recognizer_internal::DeliverAuthCallbackOnMainThread(
          *shared_cb,
          granted ? SpeechAuthorizationStatus::Authorized : SpeechAuthorizationStatus::Denied);
    };

    if (@available(iOS 17.0, *)) {
      [AVAudioApplication requestRecordPermissionWithCompletionHandler:^(BOOL granted) {
        finish_mic(granted);
      }];
    } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      [[AVAudioSession sharedInstance] requestRecordPermission:^(BOOL granted) {
        finish_mic(granted);
      }];
#pragma clang diagnostic pop
    }
  }];
}

bool SpeechRecognizer::Impl::Start(const SpeechRecognitionOptions& options) {
  if (!platform || !platform->state || !IsSpeechFrameworkAvailable()) {
    return false;
  }

  const SpeechAuthorizationStatus auth = QueryCombinedAuthorizationStatus();
  if (auth != SpeechAuthorizationStatus::Authorized) {
    const SpeechRecognizerErrorCode code =
        ([SFSpeechRecognizer authorizationStatus] != SFSpeechRecognizerAuthorizationStatusAuthorized)
            ? SpeechRecognizerErrorCode::SpeechPermissionDenied
            : SpeechRecognizerErrorCode::MicrophonePermissionDenied;
    EmitFailed(code, "Speech or microphone permission not granted", "");
    return false;
  }

  auto state = platform->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (!state->alive) return false;

  // Cancel any existing session cleanly before starting the new one.
  ++state->session_id;
  CleanupAudioSessionLocked(state, /*cancel_task=*/true);
  state->transcript.clear();
  state->audio_level = 0.0;
  const uint64_t current_session = state->session_id;

  @autoreleasepool {
    NSLocale* locale = options.language.empty()
                           ? [NSLocale currentLocale]
                           : [NSLocale localeWithLocaleIdentifier:
                                           [NSString stringWithUTF8String:options.language.c_str()]];
    SFSpeechRecognizer* recognizer = [[SFSpeechRecognizer alloc] initWithLocale:locale];
    if (!recognizer) {
      EmitFailed(SpeechRecognizerErrorCode::LanguageUnsupported,
                 "Requested speech recognition language is unsupported", "");
      return false;
    }
    if (!recognizer.isAvailable) {
#if !__has_feature(objc_arc)
      [recognizer release];
#endif
      EmitFailed(SpeechRecognizerErrorCode::RecognizerUnavailable,
                 "Speech recognizer is currently unavailable", "");
      return false;
    }

    NSError* session_err = nil;
    AVAudioSession* session = [AVAudioSession sharedInstance];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const AVAudioSessionCategoryOptions session_options =
        (AVAudioSessionCategoryOptionDuckOthers |
         AVAudioSessionCategoryOptionDefaultToSpeaker |
         AVAudioSessionCategoryOptionAllowBluetooth);
#pragma clang diagnostic pop
    if (![session setCategory:AVAudioSessionCategoryPlayAndRecord
                         mode:AVAudioSessionModeMeasurement
                      options:session_options
                        error:&session_err] ||
        ![session setActive:YES
                withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                      error:&session_err]) {
#if !__has_feature(objc_arc)
      [recognizer release];
#endif
      EmitFailed(SpeechRecognizerErrorCode::AudioInputUnavailable,
                 session_err ? NSStringToStd(session_err.localizedDescription)
                             : "Failed to configure AVAudioSession",
                 "");
      return false;
    }

    AVAudioEngine* engine = [[AVAudioEngine alloc] init];
    AVAudioInputNode* input_node = engine.inputNode;
    AVAudioFormat* format = input_node ? [input_node outputFormatForBus:0] : nil;
    if (!input_node || !format || format.sampleRate <= 0.0 || format.channelCount == 0) {
#if !__has_feature(objc_arc)
      [engine release];
      [recognizer release];
#endif
      EmitFailed(SpeechRecognizerErrorCode::AudioInputUnavailable,
                 "Audio input format unavailable", "");
      return false;
    }

    SFSpeechAudioBufferRecognitionRequest* request =
        [[SFSpeechAudioBufferRecognitionRequest alloc] init];
    request.shouldReportPartialResults = options.report_partial_results ? YES : NO;

    std::weak_ptr<IosSpeechRecState> weak_state = state;
    const bool enable_level = options.enable_audio_level;
    [input_node
        installTapOnBus:0
             bufferSize:1024
                 format:format
                  block:^(AVAudioPCMBuffer* buffer, AVAudioTime* when) {
                    (void)when;
                    [request appendAudioPCMBuffer:buffer];
                    if (!enable_level || !buffer || !buffer.floatChannelData ||
                        buffer.frameLength == 0) {
                      return;
                    }
                    const float* samples = buffer.floatChannelData[0];
                    const AVAudioFrameCount frames = buffer.frameLength;
                    double sum_sq = 0.0;
                    for (AVAudioFrameCount i = 0; i < frames; ++i) {
                      const double s = static_cast<double>(samples[i]);
                      sum_sq += s * s;
                    }
                    const double rms = std::sqrt(sum_sq / static_cast<double>(frames));
                    const double level = speech_recognizer_internal::NormalizeLinearRms(rms);

                    auto locked = weak_state.lock();
                    if (!locked) return;
                    bool should_emit = false;
                    {
                      std::lock_guard<std::mutex> g(locked->mutex);
                      if (!locked->alive || !locked->is_listening ||
                          locked->session_id != current_session) {
                        return;
                      }
                      locked->audio_level = level;
                      const auto now = std::chrono::steady_clock::now();
                      if (now - locked->last_level_emit >= std::chrono::milliseconds(50)) {
                        locked->last_level_emit = now;
                        should_emit = true;
                      }
                    }
                    if (should_emit && locked->sink.emit_audio_level) {
                      locked->sink.emit_audio_level(level);
                    }
                  }];

    NSError* start_err = nil;
    [engine prepare];
    if (![engine startAndReturnError:&start_err]) {
      [input_node removeTapOnBus:0];
#if !__has_feature(objc_arc)
      [request release];
      [engine release];
      [recognizer release];
#endif
      EmitFailed(SpeechRecognizerErrorCode::StartFailed,
                 start_err ? NSStringToStd(start_err.localizedDescription)
                           : "Failed to start AVAudioEngine",
                 "");
      return false;
    }

    SFSpeechRecognitionTask* task = [recognizer
        recognitionTaskWithRequest:request
                     resultHandler:^(SFSpeechRecognitionResult* result, NSError* error) {
                       auto locked = weak_state.lock();
                       if (!locked) return;
                       if (result) {
                         const std::string text =
                             NSStringToStd(result.bestTranscription.formattedString);
                         const BOOL is_final = result.isFinal;
                         bool emit_partial = false;
                         bool emit_final = false;
                         {
                           std::lock_guard<std::mutex> g(locked->mutex);
                           if (!locked->alive || locked->session_id != current_session) return;
                           locked->transcript = text;
                           if (is_final) {
                             ++locked->session_id;
                             CleanupAudioSessionLocked(locked, /*cancel_task=*/false);
                             emit_final = true;
                           } else {
                             emit_partial = true;
                           }
                         }
                         if (emit_final && locked->sink.emit_final) {
                           locked->sink.emit_final(text);
                         } else if (emit_partial && locked->sink.emit_partial) {
                           locked->sink.emit_partial(text);
                         }
                         return;
                       }
                       if (error) {
                         std::string partial;
                         bool emit_failed = false;
                         {
                           std::lock_guard<std::mutex> g(locked->mutex);
                           if (!locked->alive || locked->session_id != current_session) return;
                           partial = locked->transcript;
                           ++locked->session_id;
                           CleanupAudioSessionLocked(locked, /*cancel_task=*/false);
                           emit_failed = true;
                         }
                         if (emit_failed && locked->sink.emit_failed) {
                           locked->sink.emit_failed(
                               SpeechRecognizerErrorCode::RecognitionFailed,
                               NSStringToStd(error.localizedDescription), partial);
                         }
                       }
                     }];

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    state->interruption_observer =
        [center addObserverForName:AVAudioSessionInterruptionNotification
                            object:session
                             queue:nil
                        usingBlock:^(NSNotification* note) {
                          NSNumber* type_num =
                              note.userInfo[AVAudioSessionInterruptionTypeKey];
                          if (type_num &&
                              type_num.unsignedIntegerValue == AVAudioSessionInterruptionTypeBegan) {
                            if (auto locked = weak_state.lock()) {
                              HandleInterruption(locked, current_session);
                            }
                          }
                        }];
    state->route_change_observer =
        [center addObserverForName:AVAudioSessionRouteChangeNotification
                            object:session
                             queue:nil
                        usingBlock:^(NSNotification* note) {
                          NSNumber* reason_num =
                              note.userInfo[AVAudioSessionRouteChangeReasonKey];
                          if (reason_num &&
                              reason_num.unsignedIntegerValue ==
                                  AVAudioSessionRouteChangeReasonOldDeviceUnavailable) {
                            if (auto locked = weak_state.lock()) {
                              HandleInterruption(locked, current_session);
                            }
                          }
                        }];
    state->media_reset_observer =
        [center addObserverForName:AVAudioSessionMediaServicesWereResetNotification
                            object:session
                             queue:nil
                        usingBlock:^(NSNotification*) {
                          if (auto locked = weak_state.lock()) {
                            HandleInterruption(locked, current_session);
                          }
                        }];

    state->recognizer = recognizer;
    state->audio_engine = engine;
    state->request = request;
#if !__has_feature(objc_arc)
    state->task = [task retain];
#else
    state->task = task;
#endif
    state->is_listening = true;
    return true;
  }
}

void SpeechRecognizer::Impl::Stop() {
  if (!platform || !platform->state) return;
  auto state = platform->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (!state->is_listening) return;

  if (state->audio_engine) {
    AVAudioInputNode* input = state->audio_engine.inputNode;
    if (input) {
      [input removeTapOnBus:0];
    }
    if (state->audio_engine.isRunning) {
      [state->audio_engine stop];
    }
  }
  if (state->request) {
    [state->request endAudio];
  }
  state->is_listening = false;
  state->audio_level = 0.0;
}

void SpeechRecognizer::Impl::Cancel() {
  if (!platform || !platform->state) return;
  auto state = platform->state;
  std::lock_guard<std::mutex> lock(state->mutex);
  ++state->session_id;
  CleanupAudioSessionLocked(state, /*cancel_task=*/true);
}

bool SpeechRecognizer::Impl::IsListening() const {
  if (!platform || !platform->state) return false;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->is_listening;
}

std::string SpeechRecognizer::Impl::GetTranscript() const {
  if (!platform || !platform->state) return {};
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->transcript;
}

double SpeechRecognizer::Impl::GetAudioLevel() const {
  if (!platform || !platform->state) return 0.0;
  std::lock_guard<std::mutex> lock(platform->state->mutex);
  return platform->state->audio_level;
}

}  // namespace nativeapi
