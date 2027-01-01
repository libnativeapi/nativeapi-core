#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../src/audio_session.h"
#include "../src/audio_session_impl.h"
#include "../src/capi/audio_session_c.h"
#include "../src/foundation/dispatcher.h"

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  ++g_checks;
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
}

std::mutex g_queue_mutex;
std::vector<std::function<void()>> g_queued;

void Drain() {
  for (;;) {
    std::vector<std::function<void()>> batch;
    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      batch.swap(g_queued);
    }
    if (batch.empty())
      return;
    for (auto& fn : batch)
      fn();
  }
}

struct CEventCapture {
  int interrupted_count = 0;
  native_audio_interruption_type_t last_interruption_type = NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED;
  bool last_should_resume = false;
  int route_changed_count = 0;
  native_audio_route_change_reason_t last_reason = NATIVE_AUDIO_ROUTE_CHANGE_REASON_UNKNOWN;
  native_audio_route_t last_route = NATIVE_AUDIO_ROUTE_UNKNOWN;
  int release_count = 0;
};

void OnCEvent(const native_audio_session_event_t* event, void* user_data) {
  if (!event || !user_data)
    return;
  auto* cap = static_cast<CEventCapture*>(user_data);
  if (event->type == NATIVE_AUDIO_SESSION_EVENT_TYPE_INTERRUPTED) {
    ++cap->interrupted_count;
    cap->last_interruption_type = event->data.interrupted.interruption_type;
    cap->last_should_resume = event->data.interrupted.should_resume;
  } else if (event->type == NATIVE_AUDIO_SESSION_EVENT_TYPE_ROUTE_CHANGED) {
    ++cap->route_changed_count;
    cap->last_reason = event->data.route_changed.reason;
    cap->last_route = event->data.route_changed.current_route;
  }
}

void ReleaseCEventCapture(void* user_data) {
  if (!user_data)
    return;
  ++static_cast<CEventCapture*>(user_data)->release_count;
}

}  // namespace

int main() {
  using namespace nativeapi;

  const auto ui_thread = std::this_thread::get_id();
  SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(g_queue_mutex);
        g_queued.push_back(std::move(fn));
        return true;
      },
      [ui_thread] { return std::this_thread::get_id() == ui_thread; });

  // 1. Singleton identity and default state.
  auto& session = AudioSession::GetInstance();
  Check(&session == &AudioSession::GetInstance(), "GetInstance returns same singleton");
  Check(AudioSession::IsSupported(), "AudioSession::IsSupported is true on desktop host");
  Check(native_audio_session_is_supported(), "C ABI native_audio_session_is_supported matches");
  Check(session.GetCategory() == AudioSessionCategory::Ambient, "default category is Ambient");
  Check(!session.IsActive(), "default IsActive is false");
  Check(!session.IsSpeakerphoneOn(), "default IsSpeakerphoneOn is false");

  // 2. Category configuration across all 5 enum values.
  const AudioSessionCategory categories[] = {
      AudioSessionCategory::Ambient,
      AudioSessionCategory::Playback,
      AudioSessionCategory::Record,
      AudioSessionCategory::PlayAndRecord,
      AudioSessionCategory::VoicePrompt,
  };
  for (AudioSessionCategory cat : categories) {
    Check(session.Configure(cat, false), "Configure(cat, false) succeeds on desktop");
    Check(session.GetCategory() == cat, "GetCategory reflects configured category");
    Check(session.Configure(cat, true), "Configure(cat, true) succeeds on desktop");
    Check(session.GetCategory() == cat, "GetCategory reflects configured category with ducking");
  }

  // 3. Activation toggle via C++ API and C ABI.
  Check(session.SetActive(true), "SetActive(true) succeeds");
  Check(session.IsActive(), "IsActive() is true after SetActive(true)");
  Check(native_audio_session_is_active(), "C ABI is_active reflects true");
  Check(session.SetActive(false), "SetActive(false) succeeds");
  Check(!session.IsActive(), "IsActive() is false after SetActive(false)");
  Check(!native_audio_session_is_active(), "C ABI is_active reflects false");

  Check(native_audio_session_configure(NATIVE_AUDIO_SESSION_CATEGORY_VOICE_PROMPT, true),
        "C ABI configure works");
  Check(native_audio_session_get_category() == NATIVE_AUDIO_SESSION_CATEGORY_VOICE_PROMPT,
        "C ABI get_category matches");
  Check(native_audio_session_set_active(true), "C ABI set_active(true) succeeds");
  Check(session.IsActive(), "C++ IsActive reflects C ABI set_active(true)");
  Check(native_audio_session_set_active(false), "C ABI set_active(false) succeeds");
  Check(!session.IsActive(), "C++ IsActive reflects C ABI set_active(false)");

  // 4. Speakerphone switch on desktop returns false cleanly.
  Check(!session.SetSpeakerphoneOn(true), "SetSpeakerphoneOn(true) returns false on desktop");
  Check(!session.IsSpeakerphoneOn(), "IsSpeakerphoneOn remains false on desktop");
  Check(!native_audio_session_set_speakerphone_on(true),
        "C ABI set_speakerphone_on returns false on desktop");
  Check(!native_audio_session_is_speakerphone_on(),
        "C ABI is_speakerphone_on remains false on desktop");

  // 5. Current route query returns a valid AudioRoute enum value.
  const AudioRoute route = session.GetCurrentRoute();
  Check(static_cast<int>(route) >= static_cast<int>(AudioRoute::Unknown) &&
            static_cast<int>(route) <= static_cast<int>(AudioRoute::External),
        "GetCurrentRoute returns valid AudioRoute value");
  Check(to_cpp_audio_route(native_audio_session_get_current_route()) == route,
        "C ABI get_current_route matches C++ GetCurrentRoute");

  // 6. Event value-object getters and type names.
  {
    AudioSessionInterruptedEvent began(AudioInterruptionType::Began, false);
    Check(began.GetInterruptionType() == AudioInterruptionType::Began, "Began type getter");
    Check(!began.GetShouldResume(), "Began should_resume is false");
    Check(began.GetTypeName() == "AudioSessionInterruptedEvent", "Interrupted type name");

    AudioSessionInterruptedEvent ended(AudioInterruptionType::Ended, true);
    Check(ended.GetInterruptionType() == AudioInterruptionType::Ended, "Ended type getter");
    Check(ended.GetShouldResume(), "Ended should_resume is true");

    AudioSessionRouteChangedEvent changed(AudioRouteChangeReason::OldDeviceUnavailable,
                                          AudioRoute::BuiltInSpeaker);
    Check(changed.GetReason() == AudioRouteChangeReason::OldDeviceUnavailable,
          "RouteChanged reason getter");
    Check(changed.GetCurrentRoute() == AudioRoute::BuiltInSpeaker, "RouteChanged route getter");
    Check(changed.GetTypeName() == "AudioSessionRouteChangedEvent", "RouteChanged type name");
  }

  // 7. Async listener delivery (typed + base class + C ABI + release_user_data).
  std::vector<std::pair<AudioInterruptionType, bool>> interrupted_events;
  std::vector<std::pair<AudioRouteChangeReason, AudioRoute>> route_events;
  int base_event_count = 0;

  const auto id_interrupted = session.AddListener<AudioSessionInterruptedEvent>(
      [&](const AudioSessionInterruptedEvent& e) {
        interrupted_events.emplace_back(e.GetInterruptionType(), e.GetShouldResume());
      });
  const auto id_route = session.AddListener<AudioSessionRouteChangedEvent>(
      [&](const AudioSessionRouteChangedEvent& e) {
        route_events.emplace_back(e.GetReason(), e.GetCurrentRoute());
      });
  const auto id_base =
      session.AddListener<AudioSessionEvent>([&](const AudioSessionEvent&) { ++base_event_count; });

  CEventCapture c_capture;
  const auto id_c =
      native_audio_session_add_listener(OnCEvent, &c_capture, ReleaseCEventCapture);
  Check(id_c != NATIVE_INVALID_LISTENER_ID, "C ABI add_listener returns valid id");

  audio_session_internal::EmitInterrupted(AudioInterruptionType::Began, false);
  audio_session_internal::EmitInterrupted(AudioInterruptionType::Ended, true);
  audio_session_internal::EmitRouteChanged(AudioRouteChangeReason::OldDeviceUnavailable,
                                           AudioRoute::BuiltInSpeaker);
  Check(interrupted_events.empty() && route_events.empty(), "events are delivered asynchronously");
  Drain();

  Check(interrupted_events.size() == 2, "received 2 interruption events");
  Check(interrupted_events[0].first == AudioInterruptionType::Began &&
            !interrupted_events[0].second,
        "first interruption is Began(false)");
  Check(interrupted_events[1].first == AudioInterruptionType::Ended &&
            interrupted_events[1].second,
        "second interruption is Ended(true)");
  Check(route_events.size() == 1, "received 1 route change event");
  Check(route_events[0].first == AudioRouteChangeReason::OldDeviceUnavailable &&
            route_events[0].second == AudioRoute::BuiltInSpeaker,
        "route change matches OldDeviceUnavailable -> BuiltInSpeaker");
  Check(base_event_count == 3, "base AudioSessionEvent listener received all 3 events");
  Check(c_capture.interrupted_count == 2 &&
            c_capture.last_interruption_type == NATIVE_AUDIO_INTERRUPTION_TYPE_ENDED &&
            c_capture.last_should_resume,
        "C ABI listener received interruption events");
  Check(c_capture.route_changed_count == 1 &&
            c_capture.last_reason == NATIVE_AUDIO_ROUTE_CHANGE_REASON_OLD_DEVICE_UNAVAILABLE &&
            c_capture.last_route == NATIVE_AUDIO_ROUTE_BUILT_IN_SPEAKER,
        "C ABI listener received route change event");

  // Unsubscribe & verify StopEventListening / re-subscription idempotence and user_data release.
  Check(session.RemoveListener(id_interrupted), "remove interrupted listener");
  Check(session.RemoveListener(id_route), "remove route listener");
  Check(session.RemoveListener(id_base), "remove base listener");
  Check(native_audio_session_remove_listener(id_c), "remove C ABI listener");
  Check(!native_audio_session_remove_listener(id_c), "removing same listener twice returns false");
  Drain();
  Check(c_capture.release_count == 1, "C ABI release_user_data invoked exactly once");

  // Re-subscribe after StopEventListening to verify idempotence.
  int second_round = 0;
  const auto id_again = session.AddListener<AudioSessionRouteChangedEvent>(
      [&](const AudioSessionRouteChangedEvent& e) {
        if (e.GetReason() == AudioRouteChangeReason::NewDeviceAvailable &&
            e.GetCurrentRoute() == AudioRoute::Bluetooth) {
          ++second_round;
        }
      });
  audio_session_internal::EmitRouteChanged(AudioRouteChangeReason::NewDeviceAvailable,
                                           AudioRoute::Bluetooth);
  Drain();
  Check(second_round == 1, "re-subscription after StopEventListening receives events");
  Check(session.RemoveListener(id_again), "remove second-round listener");

  // 8. Classification helpers for Android, OpenHarmony, and Desktop devices.
  Check(audio_session_internal::ClassifyAndroidDeviceType(1) == AudioRoute::BuiltInEarpiece,
        "Android earpiece");
  Check(audio_session_internal::ClassifyAndroidDeviceType(2) == AudioRoute::BuiltInSpeaker,
        "Android speaker");
  Check(audio_session_internal::ClassifyAndroidDeviceType(3) == AudioRoute::WiredHeadset,
        "Android wired headset");
  Check(audio_session_internal::ClassifyAndroidDeviceType(8) == AudioRoute::Bluetooth,
        "Android Bluetooth A2DP");
  Check(audio_session_internal::ClassifyAndroidDeviceType(22) == AudioRoute::Usb,
        "Android USB headset");
  Check(audio_session_internal::ClassifyAndroidDeviceType(9) == AudioRoute::External,
        "Android HDMI external");

  Check(audio_session_internal::ClassifyOhosDeviceType(1) == AudioRoute::BuiltInEarpiece,
        "OHOS earpiece");
  Check(audio_session_internal::ClassifyOhosDeviceType(2) == AudioRoute::BuiltInSpeaker,
        "OHOS speaker");
  Check(audio_session_internal::ClassifyOhosDeviceType(4) == AudioRoute::WiredHeadset,
        "OHOS wired headphones");
  Check(audio_session_internal::ClassifyOhosDeviceType(8) == AudioRoute::Bluetooth,
        "OHOS Bluetooth A2DP");
  Check(audio_session_internal::ClassifyOhosDeviceType(22) == AudioRoute::Usb,
        "OHOS USB headset");
  Check(audio_session_internal::ClassifyOhosDeviceType(27) == AudioRoute::External,
        "OHOS HDMI external");

  Check(audio_session_internal::ClassifyDeviceDescription("BTHENUM", "AirPods Pro") ==
            AudioRoute::Bluetooth,
        "Desktop Bluetooth classification");
  Check(audio_session_internal::ClassifyDeviceDescription("usb", "USB-C DAC") == AudioRoute::Usb,
        "Desktop USB classification");
  Check(audio_session_internal::ClassifyDeviceDescription("pci", "analog-output-headphones") ==
            AudioRoute::WiredHeadset,
        "Desktop wired headphones classification");
  Check(audio_session_internal::ClassifyDeviceDescription("pci", "HDMI / DisplayPort") ==
            AudioRoute::External,
        "Desktop HDMI classification");
  Check(audio_session_internal::ClassifyDeviceDescription("pci", "Built-in Speaker") ==
            AudioRoute::BuiltInSpeaker,
        "Desktop built-in speaker classification");
  Check(audio_session_internal::RoutePriority(AudioRoute::Bluetooth) >
            audio_session_internal::RoutePriority(AudioRoute::BuiltInSpeaker),
        "Bluetooth outranks BuiltInSpeaker");

  // Restore default category.
  session.Configure(AudioSessionCategory::Ambient, false);
  Drain();
  SetMainThreadDispatcher(nullptr, nullptr);

  std::cout << "audio_session_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
