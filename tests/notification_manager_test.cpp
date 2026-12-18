#include <iostream>
#include <string>
#include <vector>

#include "../src/capi/notification_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/notification_manager.h"
#include "../src/platform/notification_utils.h"

using namespace nativeapi;

#define CHECK(condition)                                                           \
  do {                                                                             \
    if (!(condition)) {                                                            \
      std::cerr << "Failed: " #condition << " " << manager.GetLastError() << '\n'; \
      return 1;                                                                    \
    }                                                                              \
  } while (false)

int main(int argc, char** argv) {
  auto& manager = NotificationManager::GetInstance();
  CHECK(!manager.ShowLocal("id", "title", "", "", false, {}));
  CHECK(!manager.GetLastError().empty());
  CHECK(detail::NotificationArgument("a +&%") == "tag=a%20%2B%26%25&action=open");
  CHECK(detail::NotificationArgument("id", 0) == "tag=id&action=button");
  CHECK(detail::NotificationArgument("id", 2) == "tag=id&action=button&index=2");

  native_notification_event_t event{};
  CHECK(to_c_notification_event(NotificationClosedEvent("id", NotificationCloseReason::TimedOut),
                                &event));
  CHECK(event.type == NATIVE_NOTIFICATION_EVENT_TYPE_CLOSED);
  CHECK(event.data.closed.reason == NATIVE_NOTIFICATION_CLOSE_REASON_TIMED_OUT);
  CHECK(std::string(event.data.closed.tag) == "id");
  free_c_notification_event(&event);
  CHECK(to_c_notification_event(NotificationFailedEvent("id", "denied"), &event));
  CHECK(event.type == NATIVE_NOTIFICATION_EVENT_TYPE_FAILED);
  CHECK(std::string(event.data.failed.message) == "denied");
  free_c_notification_event(&event);
#ifdef _WIN32
  CHECK(!manager.InitializeForApp("invalid/path", NotificationShortcutPolicy::RequireCreate));
  CHECK(!manager.InitializeForApp("NativeApiMissingTestShortcut",
                                  NotificationShortcutPolicy::RequireNoCreate));
  manager.Shutdown();
#endif
  if (argc < 2 || std::string(argv[1]) != "--private-bus")
    return 0;

  // The Linux test service supplies button clicks and an expiry signal.
  std::vector<std::string> events;
  auto id = manager.AddListener<NotificationEvent>([&](const NotificationEvent& e) {
    if (auto* shown = dynamic_cast<const NotificationShownEvent*>(&e))
      events.push_back(shown->GetTag());
    if (auto* activated = dynamic_cast<const NotificationActivatedEvent*>(&e))
      events.push_back(activated->GetArgument());
    if (auto* closed = dynamic_cast<const NotificationClosedEvent*>(&e))
      events.push_back(closed->GetReason() == NotificationCloseReason::TimedOut ? "expired"
                                                                                : "closed");
  });
  CHECK(manager.InitializeForApp("test", NotificationShortcutPolicy::Ignore));
  CHECK(manager.ShowLocal("a&b", "title", "sub", "<body>", true, {"One", "Two"}));
  CHECK(manager.ShowLocal("a&b", "title", "sub", "<body>", true, {"One", "Two"}));
  for (int i = 0; i < 100 && events.size() < 5; ++i)
    RunMainThreadLoopFor(20);
  CHECK(events == std::vector<std::string>({"a&b", "a&b", "tag=a%26b&action=open",
                                            "tag=a%26b&action=button&index=1", "expired"}));
  CHECK(manager.Show("title", "body", "new", ""));
  CHECK(manager.Remove("new"));
  RunMainThreadLoopFor(100);
  CHECK(events.size() == 7 && events[5] == "new" && events[6] == "closed");
  manager.RemoveListener(id);
  manager.Shutdown();
  CHECK(!manager.Show("title", "body", "new", ""));
  return 0;
}
