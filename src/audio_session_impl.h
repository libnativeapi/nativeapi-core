#pragma once

// Internal platform seam for AudioSession; not part of API_HEADERS or the C ABI.
#include "audio_session.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <string>

namespace nativeapi {

class AudioSession::Impl {
 public:
  explicit Impl(AudioSession* owner);
  ~Impl();

  bool Configure(AudioSessionCategory category, bool duck_others);
  AudioSessionCategory GetCategory() const;
  bool SetActive(bool is_active);
  bool IsActive() const;
  bool SetSpeakerphoneOn(bool is_speakerphone_on);
  bool IsSpeakerphoneOn() const;
  AudioRoute GetCurrentRoute() const;
  void StartListening();
  void StopListening();

  void EmitInterrupted(AudioInterruptionType type, bool should_resume);
  void EmitRouteChanged(AudioRouteChangeReason reason, AudioRoute current_route);

  AudioSession* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

namespace audio_session_internal {

// Internal dispatch entry points for platform callbacks and portable unit tests.
void EmitInterrupted(AudioInterruptionType type, bool should_resume);
void EmitRouteChanged(AudioRouteChangeReason reason, AudioRoute current_route);

// Returns a lowercased ASCII copy of `text` for case-insensitive device matching.
inline std::string ToLowerAscii(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (unsigned char ch : text) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

// Classifies a desktop audio device from its bus/enumerator/name/port strings.
inline AudioRoute ClassifyDeviceDescription(const std::string& bus_or_enumerator,
                                            const std::string& name_or_port) {
  const std::string bus = ToLowerAscii(bus_or_enumerator);
  const std::string desc = ToLowerAscii(name_or_port);

  auto has = [](const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
  };

  if (has(bus, "bluetooth") || has(bus, "bthenum") || has(bus, "bthhf") || has(bus, "bluez") ||
      has(desc, "bluetooth") || has(desc, "bluez") || has(desc, "a2dp") || has(desc, "airpods")) {
    return AudioRoute::Bluetooth;
  }
  if (has(bus, "usb") || has(desc, "usb")) {
    return AudioRoute::Usb;
  }
  if (has(desc, "headphone") || has(desc, "headset") || has(desc, "earphone") ||
      has(desc, "lineout") || has(desc, "line-out") || has(desc, "line_out")) {
    return AudioRoute::WiredHeadset;
  }
  if (has(desc, "hdmi") || has(desc, "displayport") || has(desc, "dp-") || has(desc, "spdif") ||
      has(desc, "iec958") || has(desc, "airplay") || has(desc, "thunderbolt") ||
      has(desc, "external")) {
    return AudioRoute::External;
  }
  if (has(desc, "speaker") || has(desc, "analog-output") || has(desc, "internal")) {
    return AudioRoute::BuiltInSpeaker;
  }
  if (has(desc, "earpiece") || has(desc, "receiver") || has(desc, "handset")) {
    return AudioRoute::BuiltInEarpiece;
  }
  return AudioRoute::Unknown;
}

// Maps Android AudioDeviceInfo.TYPE_* integer constants to AudioRoute.
inline AudioRoute ClassifyAndroidDeviceType(int32_t device_type) {
  switch (device_type) {
    case 1:  // TYPE_BUILTIN_EARPIECE
      return AudioRoute::BuiltInEarpiece;
    case 2:   // TYPE_BUILTIN_SPEAKER
    case 24:  // TYPE_BUILTIN_SPEAKER_SAFE
      return AudioRoute::BuiltInSpeaker;
    case 3:  // TYPE_WIRED_HEADSET
    case 4:  // TYPE_WIRED_HEADPHONES
    case 5:  // TYPE_LINE_ANALOG
    case 6:  // TYPE_LINE_DIGITAL
      return AudioRoute::WiredHeadset;
    case 7:   // TYPE_BLUETOOTH_SCO
    case 8:   // TYPE_BLUETOOTH_A2DP
    case 23:  // TYPE_HEARING_AID
    case 26:  // TYPE_BLE_HEADSET
    case 27:  // TYPE_BLE_SPEAKER
    case 30:  // TYPE_BLE_BROADCAST
      return AudioRoute::Bluetooth;
    case 11:  // TYPE_USB_DEVICE
    case 12:  // TYPE_USB_ACCESSORY
    case 22:  // TYPE_USB_HEADSET
      return AudioRoute::Usb;
    case 9:   // TYPE_HDMI
    case 10:  // TYPE_HDMI_ARC
    case 13:  // TYPE_DOCK
    case 19:  // TYPE_AUX_LINE
    case 29:  // TYPE_HDMI_EARC
    case 31:  // TYPE_DOCK_ANALOG
      return AudioRoute::External;
    default:
      return AudioRoute::Unknown;
  }
}

// Maps OpenHarmony @ohos.multimedia.audio DeviceType constants to AudioRoute.
inline AudioRoute ClassifyOhosDeviceType(int32_t device_type) {
  switch (device_type) {
    case 1:  // EARPIECE
      return AudioRoute::BuiltInEarpiece;
    case 2:  // SPEAKER
      return AudioRoute::BuiltInSpeaker;
    case 3:  // WIRED_HEADSET
    case 4:  // WIRED_HEADPHONES
      return AudioRoute::WiredHeadset;
    case 7:   // BLUETOOTH_SCO
    case 8:   // BLUETOOTH_A2DP
    case 30:  // HEARING_AID
    case 31:  // NEARLINK
      return AudioRoute::Bluetooth;
    case 22:  // USB_HEADSET
    case 23:  // USB_ARM_HEADSET
      return AudioRoute::Usb;
    case 25:  // DP
    case 27:  // HDMI
    case 28:  // LINE_DIGITAL
    case 29:  // REMOTE_CAST
      return AudioRoute::External;
    default:
      return AudioRoute::Unknown;
  }
}

// Ranking helper when multiple output devices are attached simultaneously.
inline int RoutePriority(AudioRoute route) {
  switch (route) {
    case AudioRoute::Bluetooth:
      return 6;
    case AudioRoute::WiredHeadset:
      return 5;
    case AudioRoute::Usb:
      return 4;
    case AudioRoute::External:
      return 3;
    case AudioRoute::BuiltInSpeaker:
      return 2;
    case AudioRoute::BuiltInEarpiece:
      return 1;
    case AudioRoute::Unknown:
    default:
      return 0;
  }
}

}  // namespace audio_session_internal

}  // namespace nativeapi
