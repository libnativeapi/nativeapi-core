#include <iostream>
#include <string>
#include <vector>

#include "../src/capi/notification_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/notification_manager.h"
#include "../src/platform/notification_utils.h"

using namespace nativeapi;

#define CHECK(condition)                                                              \
  do {                                                                                \
    if (!(condition)) {                                                               \
      std::cerr << "Failed: " #condition << " at line " << __LINE__ << " ("           \
                << manager.GetLastError() << ")\n";                                   \
      return 1;                                                                       \
    }                                                                                 \
  } while (false)

int main(int argc, char** argv) {
  auto& manager = NotificationManager::GetInstance();
  CHECK(!manager.ShowLocal("id", "title", "", "", false, {}));
  CHECK(!manager.GetLastError().empty());
  CHECK(detail::NotificationArgument("a +&%") == "tag=a%20%2B%26%25&action=open");
  CHECK(detail::NotificationArgument("id", 0) == "tag=id&action=button");
  CHECK(detail::NotificationArgument("id", 2) == "tag=id&action=button&index=2");

  // Legacy single-argument constructor parses tag and action_index accurately.
  {
    NotificationActivatedEvent open_ev("tag=a%20%2B%26%25&action=open");
    CHECK(open_ev.GetTag() == "a +&%");
    CHECK(open_ev.GetActionIndex() == -1);
    CHECK(open_ev.GetPayload().empty());

    NotificationActivatedEvent btn0_ev("tag=id&action=button");
    CHECK(btn0_ev.GetTag() == "id");
    CHECK(btn0_ev.GetActionIndex() == 0);

    NotificationActivatedEvent btn2_ev("tag=id&action=button&index=2");
    CHECK(btn2_ev.GetTag() == "id");
    CHECK(btn2_ev.GetActionIndex() == 2);

    NotificationActivatedEvent semi_ev("tag=win_tag;action=button;index=1");
    CHECK(semi_ev.GetTag() == "win_tag");
    CHECK(semi_ev.GetActionIndex() == 1);
  }

  // Structured NotificationActivatedEvent + C ABI round-trip.
  native_notification_event_t event{};
  const std::string json_payload = R"({"route":"/chat/42","urgent":true})";
  auto structured = detail::MakeActivatedEvent("chat_42", 1, json_payload);
  CHECK(structured->GetTag() == "chat_42");
  CHECK(structured->GetActionIndex() == 1);
  CHECK(structured->GetPayload() == json_payload);
  CHECK(structured->GetArgument() == "tag=chat_42&action=button&index=1");
  CHECK(to_c_notification_event(*structured, &event));
  CHECK(event.type == NATIVE_NOTIFICATION_EVENT_TYPE_ACTIVATED);
  CHECK(std::string(event.data.activated.argument) == "tag=chat_42&action=button&index=1");
  CHECK(std::string(event.data.activated.tag) == "chat_42");
  CHECK(event.data.activated.action_index == 1);
  CHECK(std::string(event.data.activated.payload) == json_payload);
  free_c_notification_event(&event);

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

  // Value-struct C ABI round-trip tests.
  {
    NotificationPermissionOptions opts;
    opts.allow_alert = true;
    opts.allow_sound = false;
    opts.allow_badge = true;
    opts.allow_provisional = true;
    auto c_opts = to_c_notification_permission_options(opts);
    auto cpp_opts = to_cpp_notification_permission_options(c_opts);
    CHECK(cpp_opts.allow_alert && !cpp_opts.allow_sound && cpp_opts.allow_badge &&
          cpp_opts.allow_provisional);
    native_notification_permission_options_free(&c_opts);

    NotificationPermissionResult res{NotificationPermissionStatus::Provisional};
    auto c_res = to_c_notification_permission_result(res);
    auto cpp_res = to_cpp_notification_permission_result(c_res);
    CHECK(cpp_res.status == NotificationPermissionStatus::Provisional);
    native_notification_permission_result_free(&c_res);

    NotificationChannel ch;
    ch.id = "alerts";
    ch.name = "Alerts";
    ch.description = "Urgent alerts";
    ch.importance = NotificationImportance::High;
    ch.enable_sound = true;
    ch.enable_vibration = false;
    ch.show_badge = true;
    auto c_ch = to_c_notification_channel(ch);
    auto cpp_ch = to_cpp_notification_channel(c_ch);
    CHECK(cpp_ch.id == "alerts" && cpp_ch.name == "Alerts" && cpp_ch.description == "Urgent alerts" &&
          cpp_ch.importance == NotificationImportance::High && cpp_ch.enable_sound &&
          !cpp_ch.enable_vibration && cpp_ch.show_badge);
    native_notification_channel_free(&c_ch);

    NotificationRequest req;
    req.tag = "order_99";
    req.title = "Order shipped";
    req.subtitle = "Express";
    req.body = "Arriving tomorrow";
    req.channel_id = "alerts";
    req.payload = json_payload;
    req.actions = {"Track", "Mute"};
    req.is_silent = true;
    req.badge_number = 3;
    req.delay_ms = 3000;
    auto c_req = to_c_notification_request(req);
    auto cpp_req = to_cpp_notification_request(c_req);
    CHECK(cpp_req.tag == "order_99" && cpp_req.title == "Order shipped" &&
          cpp_req.subtitle == "Express" && cpp_req.body == "Arriving tomorrow" &&
          cpp_req.channel_id == "alerts" && cpp_req.payload == json_payload &&
          cpp_req.actions == std::vector<std::string>({"Track", "Mute"}) && cpp_req.is_silent &&
          cpp_req.badge_number == 3 && cpp_req.delay_ms == 3000);
    native_notification_request_free(&c_req);
  }

  // Channel & request validation helpers.
  {
    std::string err;
    NotificationChannel bad_ch;
    CHECK(!detail::ValidateNotificationChannel(bad_ch, err));
    bad_ch.id = "valid_id";
    CHECK(!detail::ValidateNotificationChannel(bad_ch, err));
    bad_ch.name = "Valid Name";
    CHECK(detail::ValidateNotificationChannel(bad_ch, err));

    NotificationRequest bad_req;
    CHECK(!detail::ValidateNotificationRequest(bad_req, 4, err));
    bad_req.tag = "ok";
    bad_req.delay_ms = -1;
    CHECK(!detail::ValidateNotificationRequest(bad_req, 4, err));
    bad_req.delay_ms = 0;
    bad_req.badge_number = -2;
    CHECK(!detail::ValidateNotificationRequest(bad_req, 4, err));
    bad_req.badge_number = -1;
    bad_req.actions = {"a", ""};
    CHECK(!detail::ValidateNotificationRequest(bad_req, 4, err));
    bad_req.actions = {"1", "2", "3", "4", "5"};
    CHECK(!detail::ValidateNotificationRequest(bad_req, 4, err));
    bad_req.actions = {"One", "Two"};
    CHECK(detail::ValidateNotificationRequest(bad_req, 4, err));
  }

  // RegisterChannel validation & uninitialized RemoveAll / PostAsync behavior.
  {
    NotificationChannel invalid;
    CHECK(!manager.RegisterChannel(invalid));
    CHECK(!manager.GetLastError().empty());

    NotificationChannel valid;
    valid.id = "general";
    valid.name = "General";
    valid.importance = NotificationImportance::High;
    CHECK(manager.RegisterChannel(valid));
    CHECK(!manager.RemoveAll());

    bool post_called = false;
    bool post_ok = true;
    NotificationRequest invalid_req;
    manager.PostAsync(invalid_req, [&](bool ok) {
      post_called = true;
      post_ok = ok;
    });
    for (int i = 0; i < 20 && !post_called; ++i)
      RunMainThreadLoopFor(10);
    CHECK(post_called && !post_ok);

    bool perm_called = false;
    NotificationPermissionStatus perm_status = NotificationPermissionStatus::NotDetermined;
    manager.GetPermissionStatusAsync([&](const NotificationPermissionResult& result) {
      perm_called = true;
      perm_status = result.status;
    });
    for (int i = 0; i < 20 && !perm_called; ++i)
      RunMainThreadLoopFor(10);
    CHECK(perm_called);
#ifdef __APPLE__
    CHECK(perm_status == NotificationPermissionStatus::Unsupported);
#endif
  }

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
  std::string last_payload;
  int last_action_index = -99;
  std::string last_tag;
  auto id = manager.AddListener<NotificationEvent>([&](const NotificationEvent& e) {
    if (auto* shown = dynamic_cast<const NotificationShownEvent*>(&e))
      events.push_back(shown->GetTag());
    if (auto* activated = dynamic_cast<const NotificationActivatedEvent*>(&e)) {
      events.push_back(activated->GetArgument());
      last_tag = activated->GetTag();
      last_action_index = activated->GetActionIndex();
      last_payload = activated->GetPayload();
    }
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
  CHECK(last_tag == "a&b" && last_action_index == 1);
  CHECK(manager.Show("title", "body", "new", ""));
  CHECK(manager.Remove("new"));
  RunMainThreadLoopFor(100);
  CHECK(events.size() == 7 && events[5] == "new" && events[6] == "closed");

  // Exercise PostAsync with payload & RemoveAll on Linux D-Bus.
  NotificationRequest req;
  req.tag = "async_tag";
  req.title = "Async";
  req.body = "Body";
  req.channel_id = "general";
  req.payload = json_payload;
  req.actions = {"Accept", "Decline"};
  bool async_posted = false;
  manager.PostAsync(req, [&](bool ok) { async_posted = ok; });
  for (int i = 0; i < 50 && !async_posted; ++i)
    RunMainThreadLoopFor(20);
  CHECK(async_posted);
  CHECK(manager.RemoveAll());
  RunMainThreadLoopFor(100);

  manager.RemoveListener(id);
  manager.Shutdown();
  CHECK(!manager.Show("title", "body", "new", ""));
  return 0;
}
