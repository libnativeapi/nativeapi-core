#import <CoreAudio/CoreAudio.h>
#import <CoreFoundation/CoreFoundation.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../audio_session_impl.h"

namespace nativeapi {
namespace {

AudioDeviceID GetDefaultOutputDevice() {
  AudioDeviceID device_id = kAudioObjectUnknown;
  UInt32 size = sizeof(device_id);
  AudioObjectPropertyAddress addr = {
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr, &size, &device_id) !=
      noErr) {
    return kAudioObjectUnknown;
  }
  return device_id;
}

std::vector<AudioDeviceID> GetAllAudioDevices() {
  std::vector<AudioDeviceID> devices;
  AudioObjectPropertyAddress addr = {
      kAudioHardwarePropertyDevices,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  UInt32 size = 0;
  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &addr, 0, nullptr, &size) != noErr ||
      size == 0) {
    return devices;
  }
  const size_t count = size / sizeof(AudioDeviceID);
  devices.resize(count);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, nullptr, &size,
                                 devices.data()) != noErr) {
    devices.clear();
  }
  return devices;
}

bool DeviceExists(AudioDeviceID target) {
  if (target == kAudioObjectUnknown)
    return false;
  for (AudioDeviceID id : GetAllAudioDevices()) {
    if (id == target)
      return true;
  }
  return false;
}

std::string GetDeviceName(AudioDeviceID device_id) {
  if (device_id == kAudioObjectUnknown)
    return {};
  CFStringRef cf_name = nullptr;
  UInt32 size = sizeof(cf_name);
  AudioObjectPropertyAddress addr = {
      kAudioObjectPropertyName,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  if (AudioObjectGetPropertyData(device_id, &addr, 0, nullptr, &size, &cf_name) != noErr ||
      !cf_name) {
    return {};
  }
  std::string result;
  @autoreleasepool {
    NSString* str = (__bridge NSString*)cf_name;
    if (str.UTF8String) {
      result = str.UTF8String;
    }
  }
  CFRelease(cf_name);
  return result;
}

AudioRoute QueryRouteForDevice(AudioDeviceID device_id) {
  if (device_id == kAudioObjectUnknown)
    return AudioRoute::Unknown;

  UInt32 transport = 0;
  UInt32 size = sizeof(transport);
  AudioObjectPropertyAddress transport_addr = {
      kAudioDevicePropertyTransportType,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  const bool has_transport =
      AudioObjectGetPropertyData(device_id, &transport_addr, 0, nullptr, &size, &transport) ==
      noErr;

  if (has_transport) {
    switch (transport) {
      case kAudioDeviceTransportTypeBluetooth:
      case kAudioDeviceTransportTypeBluetoothLE:
        return AudioRoute::Bluetooth;
      case kAudioDeviceTransportTypeUSB:
        return AudioRoute::Usb;
      case kAudioDeviceTransportTypeHDMI:
      case kAudioDeviceTransportTypeDisplayPort:
      case kAudioDeviceTransportTypeAirPlay:
      case kAudioDeviceTransportTypeThunderbolt:
      case kAudioDeviceTransportTypeFireWire:
      case kAudioDeviceTransportTypeAVB:
      case kAudioDeviceTransportTypePCI:
      case kAudioDeviceTransportTypeVirtual:
        return AudioRoute::External;
      case kAudioDeviceTransportTypeBuiltIn: {
        UInt32 data_source = 0;
        UInt32 ds_size = sizeof(data_source);
        AudioObjectPropertyAddress ds_addr = {
            kAudioDevicePropertyDataSource,
            kAudioDevicePropertyScopeOutput,
            kAudioObjectPropertyElementMain,
        };
        if (AudioObjectGetPropertyData(device_id, &ds_addr, 0, nullptr, &ds_size, &data_source) ==
            noErr) {
          // 'hdpn' (headphones) or 'line' (line-out).
          if (data_source == 'hdpn' || data_source == 'line') {
            return AudioRoute::WiredHeadset;
          }
          if (data_source == 'ispk') {
            return AudioRoute::BuiltInSpeaker;
          }
        }
        const AudioRoute by_name =
            audio_session_internal::ClassifyDeviceDescription("", GetDeviceName(device_id));
        return by_name != AudioRoute::Unknown ? by_name : AudioRoute::BuiltInSpeaker;
      }
      default:
        break;
    }
  }

  return audio_session_internal::ClassifyDeviceDescription("", GetDeviceName(device_id));
}

}  // namespace

struct AudioSession::Impl::Platform {
  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;

  bool listening = false;
  AudioDeviceID observed_device = kAudioObjectUnknown;
  AudioDeviceID last_device = kAudioObjectUnknown;
  AudioRoute last_route = AudioRoute::Unknown;

  static OSStatus SystemPropertyCallback(AudioObjectID,
                                         UInt32,
                                         const AudioObjectPropertyAddress*,
                                         void* client_data);
  static OSStatus DeviceDataSourceCallback(AudioObjectID,
                                           UInt32,
                                           const AudioObjectPropertyAddress*,
                                           void* client_data);

  void AttachDataSourceListenerLocked(AudioDeviceID device_id, AudioSession::Impl* impl) {
    if (observed_device == device_id)
      return;
    DetachDataSourceListenerLocked(impl);
    if (device_id == kAudioObjectUnknown)
      return;
    AudioObjectPropertyAddress ds_addr = {
        kAudioDevicePropertyDataSource,
        kAudioDevicePropertyScopeOutput,
        kAudioObjectPropertyElementMain,
    };
    if (AudioObjectHasProperty(device_id, &ds_addr)) {
      if (AudioObjectAddPropertyListener(device_id, &ds_addr, DeviceDataSourceCallback, impl) ==
          noErr) {
        observed_device = device_id;
      }
    }
  }

  void DetachDataSourceListenerLocked(AudioSession::Impl* impl) {
    if (observed_device == kAudioObjectUnknown)
      return;
    AudioObjectPropertyAddress ds_addr = {
        kAudioDevicePropertyDataSource,
        kAudioDevicePropertyScopeOutput,
        kAudioObjectPropertyElementMain,
    };
    AudioObjectRemovePropertyListener(observed_device, &ds_addr, DeviceDataSourceCallback, impl);
    observed_device = kAudioObjectUnknown;
  }

  void HandleRouteUpdate(AudioSession::Impl* impl, bool is_data_source_change) {
    const AudioDeviceID current_device = GetDefaultOutputDevice();
    const AudioRoute current_route = QueryRouteForDevice(current_device);

    AudioRouteChangeReason reason = AudioRouteChangeReason::Unknown;
    bool should_emit = false;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!listening)
        return;

      if (current_device != observed_device) {
        AttachDataSourceListenerLocked(current_device, impl);
      }

      if (current_device != last_device || current_route != last_route) {
        should_emit = true;
        if (current_device != last_device) {
          if (last_device != kAudioObjectUnknown && !DeviceExists(last_device)) {
            reason = AudioRouteChangeReason::OldDeviceUnavailable;
          } else if (current_device != kAudioObjectUnknown) {
            reason = AudioRouteChangeReason::NewDeviceAvailable;
          } else {
            reason = AudioRouteChangeReason::OldDeviceUnavailable;
          }
        } else if (is_data_source_change) {
          if (last_route == AudioRoute::WiredHeadset &&
              current_route == AudioRoute::BuiltInSpeaker) {
            reason = AudioRouteChangeReason::OldDeviceUnavailable;
          } else if (current_route == AudioRoute::WiredHeadset) {
            reason = AudioRouteChangeReason::NewDeviceAvailable;
          } else {
            reason = AudioRouteChangeReason::Override;
          }
        } else {
          reason = AudioRouteChangeReason::Override;
        }
        last_device = current_device;
        last_route = current_route;
      }
    }

    if (should_emit) {
      impl->EmitRouteChanged(reason, current_route);
    }
  }
};

OSStatus AudioSession::Impl::Platform::SystemPropertyCallback(AudioObjectID,
                                                              UInt32,
                                                              const AudioObjectPropertyAddress*,
                                                              void* client_data) {
  auto* impl = static_cast<AudioSession::Impl*>(client_data);
  if (impl && impl->platform) {
    impl->platform->HandleRouteUpdate(impl, false);
  }
  return noErr;
}

OSStatus AudioSession::Impl::Platform::DeviceDataSourceCallback(AudioObjectID,
                                                                UInt32,
                                                                const AudioObjectPropertyAddress*,
                                                                void* client_data) {
  auto* impl = static_cast<AudioSession::Impl*>(client_data);
  if (impl && impl->platform) {
    impl->platform->HandleRouteUpdate(impl, true);
  }
  return noErr;
}

bool AudioSession::IsSupported() {
  return true;
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() {
  StopListening();
}

bool AudioSession::Impl::Configure(AudioSessionCategory category, bool duck_others) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->category = category;
  platform->duck_others = duck_others;
  return true;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->active = is_active;
  return true;
}

bool AudioSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool) {
  return false;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  return false;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  return QueryRouteForDevice(GetDefaultOutputDevice());
}

void AudioSession::Impl::StartListening() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (platform->listening)
    return;

  platform->last_device = GetDefaultOutputDevice();
  platform->last_route = QueryRouteForDevice(platform->last_device);

  AudioObjectPropertyAddress default_addr = {
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectPropertyAddress devices_addr = {
      kAudioHardwarePropertyDevices,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };

  AudioObjectAddPropertyListener(kAudioObjectSystemObject, &default_addr,
                                 Platform::SystemPropertyCallback, this);
  AudioObjectAddPropertyListener(kAudioObjectSystemObject, &devices_addr,
                                 Platform::SystemPropertyCallback, this);
  platform->AttachDataSourceListenerLocked(platform->last_device, this);
  platform->listening = true;
}

void AudioSession::Impl::StopListening() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (!platform->listening)
    return;

  platform->listening = false;
  platform->DetachDataSourceListenerLocked(this);

  AudioObjectPropertyAddress default_addr = {
      kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };
  AudioObjectPropertyAddress devices_addr = {
      kAudioHardwarePropertyDevices,
      kAudioObjectPropertyScopeGlobal,
      kAudioObjectPropertyElementMain,
  };

  AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &default_addr,
                                    Platform::SystemPropertyCallback, this);
  AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &devices_addr,
                                    Platform::SystemPropertyCallback, this);
}

}  // namespace nativeapi
