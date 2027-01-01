#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <memory>
#include <mutex>

#include "../../audio_session_impl.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

template <typename T>
T Retain(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void Release(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

AudioRoute RouteFromPortType(AVAudioSessionPort port_type) {
  if (!port_type)
    return AudioRoute::Unknown;
  if ([port_type isEqualToString:AVAudioSessionPortBuiltInReceiver])
    return AudioRoute::BuiltInEarpiece;
  if ([port_type isEqualToString:AVAudioSessionPortBuiltInSpeaker])
    return AudioRoute::BuiltInSpeaker;
  if ([port_type isEqualToString:AVAudioSessionPortHeadphones] ||
      [port_type isEqualToString:AVAudioSessionPortLineOut])
    return AudioRoute::WiredHeadset;
  if ([port_type isEqualToString:AVAudioSessionPortBluetoothA2DP] ||
      [port_type isEqualToString:AVAudioSessionPortBluetoothLE] ||
      [port_type isEqualToString:AVAudioSessionPortBluetoothHFP])
    return AudioRoute::Bluetooth;
  if ([port_type isEqualToString:AVAudioSessionPortUSBAudio])
    return AudioRoute::Usb;
  if ([port_type isEqualToString:AVAudioSessionPortHDMI] ||
      [port_type isEqualToString:AVAudioSessionPortAirPlay] ||
      [port_type isEqualToString:AVAudioSessionPortCarAudio])
    return AudioRoute::External;
  return AudioRoute::Unknown;
}

AudioRoute QueryCurrentRoute() {
  @autoreleasepool {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    NSArray<AVAudioSessionPortDescription*>* outputs = session.currentRoute.outputs;
    AudioRoute best = AudioRoute::Unknown;
    int best_priority = 0;
    for (AVAudioSessionPortDescription* desc in outputs) {
      const AudioRoute candidate = RouteFromPortType(desc.portType);
      const int priority = audio_session_internal::RoutePriority(candidate);
      if (priority > best_priority) {
        best = candidate;
        best_priority = priority;
      }
    }
    return best;
  }
}

AudioRouteChangeReason ReasonFromNative(NSUInteger raw_reason) {
  switch (static_cast<AVAudioSessionRouteChangeReason>(raw_reason)) {
    case AVAudioSessionRouteChangeReasonNewDeviceAvailable:
      return AudioRouteChangeReason::NewDeviceAvailable;
    case AVAudioSessionRouteChangeReasonOldDeviceUnavailable:
      return AudioRouteChangeReason::OldDeviceUnavailable;
    case AVAudioSessionRouteChangeReasonCategoryChange:
      return AudioRouteChangeReason::CategoryChange;
    case AVAudioSessionRouteChangeReasonOverride:
      return AudioRouteChangeReason::Override;
    default:
      return AudioRouteChangeReason::Unknown;
  }
}

}  // namespace

struct AudioSession::Impl::Platform {
  struct Watch {
    AudioSession::Impl* impl = nullptr;
    std::atomic<bool> active{true};
  };

  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;
  bool speakerphone_on = false;

  std::shared_ptr<Watch> watch;
  id interruption_observer = nil;
  id route_change_observer = nil;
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
  @autoreleasepool {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    AVAudioSessionCategory av_category = AVAudioSessionCategoryAmbient;
    AVAudioSessionMode av_mode = AVAudioSessionModeDefault;
    AVAudioSessionCategoryOptions av_options = 0;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    const AVAudioSessionCategoryOptions kBluetoothOptions =
        AVAudioSessionCategoryOptionAllowBluetooth | AVAudioSessionCategoryOptionAllowBluetoothA2DP;
#pragma clang diagnostic pop

    switch (category) {
      case AudioSessionCategory::Ambient:
        av_category = AVAudioSessionCategoryAmbient;
        av_mode = AVAudioSessionModeDefault;
        av_options = 0;
        break;
      case AudioSessionCategory::Playback:
        av_category = AVAudioSessionCategoryPlayback;
        av_mode = AVAudioSessionModeDefault;
        if (duck_others) {
          av_options |= AVAudioSessionCategoryOptionDuckOthers;
        }
        break;
      case AudioSessionCategory::Record:
        av_category = AVAudioSessionCategoryRecord;
        av_mode = AVAudioSessionModeDefault;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        av_options |= AVAudioSessionCategoryOptionAllowBluetooth;
#pragma clang diagnostic pop
        break;
      case AudioSessionCategory::PlayAndRecord:
        av_category = AVAudioSessionCategoryPlayAndRecord;
        av_mode = AVAudioSessionModeDefault;
        av_options |= kBluetoothOptions;
        if (duck_others) {
          av_options |= AVAudioSessionCategoryOptionDuckOthers;
        }
        break;
      case AudioSessionCategory::VoicePrompt:
        av_category = AVAudioSessionCategoryPlayback;
        if (@available(iOS 12.0, *)) {
          av_mode = AVAudioSessionModeVoicePrompt;
        } else {
          av_mode = AVAudioSessionModeSpokenAudio;
        }
        av_options |= AVAudioSessionCategoryOptionDuckOthers;
        break;
    }

    NSError* error = nil;
    BOOL ok = [session setCategory:av_category mode:av_mode options:av_options error:&error];
    if (!ok) {
      NATIVEAPI_LOG_ERROR("AudioSession",
                          "AVAudioSession setCategory failed: "
                              << (error.localizedDescription ? [error.localizedDescription UTF8String]
                                                             : "unknown"));
      return false;
    }

    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->category = category;
    platform->duck_others = duck_others;
    return true;
  }
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  @autoreleasepool {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    AVAudioSessionSetActiveOptions options =
        is_active ? 0 : AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation;
    NSError* error = nil;
    BOOL ok = [session setActive:(is_active ? YES : NO) withOptions:options error:&error];
    if (!ok) {
      NATIVEAPI_LOG_ERROR("AudioSession",
                          "AVAudioSession setActive failed: "
                              << (error.localizedDescription ? [error.localizedDescription UTF8String]
                                                             : "unknown"));
      return false;
    }

    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->active = is_active;
    return true;
  }
}

bool AudioSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool is_speakerphone_on) {
  @autoreleasepool {
    AVAudioSession* session = [AVAudioSession sharedInstance];
    AVAudioSessionPortOverride port_override =
        is_speakerphone_on ? AVAudioSessionPortOverrideSpeaker : AVAudioSessionPortOverrideNone;
    NSError* error = nil;
    BOOL ok = [session overrideOutputAudioPort:port_override error:&error];
    if (!ok) {
      NATIVEAPI_LOG_ERROR("AudioSession",
                          "AVAudioSession overrideOutputAudioPort failed: "
                              << (error.localizedDescription ? [error.localizedDescription UTF8String]
                                                             : "unknown"));
      return false;
    }

    std::lock_guard<std::mutex> lock(platform->mutex);
    platform->speakerphone_on = is_speakerphone_on;
    return true;
  }
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->speakerphone_on;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  return QueryCurrentRoute();
}

void AudioSession::Impl::StartListening() {
  @autoreleasepool {
    std::lock_guard<std::mutex> lock(platform->mutex);
    if (platform->watch)
      return;

    auto watch = std::make_shared<Platform::Watch>();
    watch->impl = this;
    platform->watch = watch;

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    AVAudioSession* session = [AVAudioSession sharedInstance];

    id interruption_token = [center
        addObserverForName:AVAudioSessionInterruptionNotification
                    object:session
                     queue:nil
                usingBlock:^(NSNotification* note) {
                  if (!watch->active.load(std::memory_order_acquire))
                    return;
                  NSDictionary* info = note.userInfo;
                  NSNumber* type_num = info[AVAudioSessionInterruptionTypeKey];
                  if (!type_num)
                    return;
                  const NSUInteger raw_type = type_num.unsignedIntegerValue;
                  if (raw_type == AVAudioSessionInterruptionTypeBegan) {
                    watch->impl->EmitInterrupted(AudioInterruptionType::Began, false);
                  } else if (raw_type == AVAudioSessionInterruptionTypeEnded) {
                    NSNumber* option_num = info[AVAudioSessionInterruptionOptionKey];
                    const bool should_resume =
                        option_num &&
                        ((option_num.unsignedIntegerValue &
                          AVAudioSessionInterruptionOptionShouldResume) != 0);
                    watch->impl->EmitInterrupted(AudioInterruptionType::Ended, should_resume);
                  }
                }];

    id route_token = [center
        addObserverForName:AVAudioSessionRouteChangeNotification
                    object:session
                     queue:nil
                usingBlock:^(NSNotification* note) {
                  if (!watch->active.load(std::memory_order_acquire))
                    return;
                  NSDictionary* info = note.userInfo;
                  NSNumber* reason_num = info[AVAudioSessionRouteChangeReasonKey];
                  const AudioRouteChangeReason reason =
                      reason_num ? ReasonFromNative(reason_num.unsignedIntegerValue)
                                 : AudioRouteChangeReason::Unknown;
                  const AudioRoute route = QueryCurrentRoute();
                  if (route != AudioRoute::BuiltInSpeaker) {
                    std::lock_guard<std::mutex> inner_lock(watch->impl->platform->mutex);
                    watch->impl->platform->speakerphone_on = false;
                  }
                  watch->impl->EmitRouteChanged(reason, route);
                }];

    platform->interruption_observer = Retain(interruption_token);
    platform->route_change_observer = Retain(route_token);
  }
}

void AudioSession::Impl::StopListening() {
  @autoreleasepool {
    id interruption_token = nil;
    id route_token = nil;
    std::shared_ptr<Platform::Watch> watch;
    {
      std::lock_guard<std::mutex> lock(platform->mutex);
      watch = std::move(platform->watch);
      if (watch) {
        watch->active.store(false, std::memory_order_release);
      }
      interruption_token = platform->interruption_observer;
      route_token = platform->route_change_observer;
      platform->interruption_observer = nil;
      platform->route_change_observer = nil;
    }

    NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
    if (interruption_token) {
      [center removeObserver:interruption_token];
      Release(interruption_token);
    }
    if (route_token) {
      [center removeObserver:route_token];
      Release(route_token);
    }
  }
}

}  // namespace nativeapi
