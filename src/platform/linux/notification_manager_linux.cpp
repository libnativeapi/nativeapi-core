#include "../../foundation/dispatcher.h"
#include "../../notification_manager.h"
#include "../notification_utils.h"

#include <gio/gio.h>
#include <algorithm>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>

namespace nativeapi {
namespace {
constexpr char service[] = "org.freedesktop.Notifications";
constexpr char path[] = "/org/freedesktop/Notifications";

// Omarchy 4.5 keeps a visible snapshot after CloseNotification. Its shell
// dismiss command matches *substrings* of the summary. Never pass a title or
// an application tag: two unrelated cards may have identical text.
std::string NewDismissKey() {
  // A zero-width space prevents the variation selectors from changing
  // the presentation of the last character (e.g. emoji). Encode a fresh
  // random ID per delivery so a delayed dismiss cannot match a replacement.
  std::string key = "\u200b";
  for (int i = 0; i < 2; ++i) {
    guint32 bits = g_random_int();
    for (int j = 0; j < 8; ++j, bits >>= 4) {
      char utf8[6];
      int size = g_unichar_to_utf8(0xfe00 + (bits & 15), utf8);
      key.append(utf8, size);
    }
  }
  return key;
}

void DismissSnapshot(const std::string& key) {
  if (key.empty())
    return;
  // The D-Bus close has already succeeded. Keep shell IPC best effort and
  // off the UI thread. Only the generated key appears in the argument list.
  auto* process =
      g_subprocess_new(static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                                                     G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                       nullptr, "omarchy-shell", "notifications", "dismiss", key.c_str(), nullptr);
  if (process)
    g_object_unref(process);
}

void DispatchPermissionResult(std::function<void(const NotificationPermissionResult&)> callback,
                              NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!RunOnMainThread([callback, result] { callback(result); }))
    callback(result);
}

void DispatchBoolResult(std::function<void(bool)> callback, bool ok) {
  if (!callback)
    return;
  if (!RunOnMainThread([callback, ok] { callback(ok); }))
    callback(ok);
}
}  // namespace

class NotificationManager::Impl {
 public:
  GDBusProxy* proxy = nullptr;
  std::string app_name;
  std::string error;
  struct Entry {
    guint32 id;
    std::string dismiss_key;
    std::string payload;
  };
  std::unordered_map<std::string, Entry> ids;
  std::unordered_map<std::string, NotificationChannel> channels;
  std::unordered_map<std::string, guint> timers;
  std::optional<bool> omarchy;

  struct ScheduledPayload {
    NotificationManager* owner = nullptr;
    NotificationRequest request;
  };

  void CancelTimer(const std::string& tag) {
    auto it = timers.find(tag);
    if (it == timers.end())
      return;
    g_source_remove(it->second);
    timers.erase(it);
  }

  void CancelAllTimers() {
    for (const auto& entry : timers)
      g_source_remove(entry.second);
    timers.clear();
  }

  bool IsOmarchy() {
    if (omarchy.has_value())
      return *omarchy;
    omarchy = false;
    const char* root = g_getenv("OMARCHY_PATH");
    if (!root || !*root)
      return false;
    g_autofree gchar* command = g_find_program_in_path("omarchy-shell");
    if (!command)
      return false;
    g_autoptr(GVariant) info = g_dbus_proxy_call_sync(
        proxy, "GetServerInformation", nullptr, G_DBUS_CALL_FLAGS_NONE, 500, nullptr, nullptr);
    if (info && g_variant_is_of_type(info, G_VARIANT_TYPE("(ssss)"))) {
      const char* server = nullptr;
      g_variant_get_child(info, 0, "&s", &server);
      omarchy = g_str_equal(server, "quickshell");
    }
    return *omarchy;
  }

  bool Fail(const std::string& message) {
    error = message;
    return false;
  }

  GVariant* Call(const char* method, GVariant* args) {
    GError* failure = nullptr;
    auto* result = g_dbus_proxy_call_sync(proxy, method, args, G_DBUS_CALL_FLAGS_NONE, 5000,
                                          nullptr, &failure);
    if (failure) {
      error = failure->message;
      g_error_free(failure);
    } else {
      error.clear();
    }
    return result;
  }

  bool ShowRequestNow(NotificationManager* owner, const NotificationRequest& request) {
    if (!proxy)
      return Fail("Initialize first and provide a tag");
    if (!detail::ValidateNotificationRequest(request, std::numeric_limits<size_t>::max(), error))
      return false;

    GVariantBuilder buttons, hints;
    g_variant_builder_init(&buttons, G_VARIANT_TYPE("as"));
    g_variant_builder_add(&buttons, "s", "default");
    g_variant_builder_add(&buttons, "s", "Open");
    for (size_t i = 0; i < request.actions.size(); ++i) {
      g_variant_builder_add(&buttons, "s", std::to_string(i).c_str());
      g_variant_builder_add(&buttons, "s", request.actions[i].c_str());
    }
    g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
    bool silent = request.is_silent;
    if (!request.channel_id.empty()) {
      auto ch = channels.find(request.channel_id);
      if (ch != channels.end()) {
        if (!ch->second.enable_sound)
          silent = true;
        guchar urgency = 1;  // NORMAL
        switch (ch->second.importance) {
          case NotificationImportance::Min:
          case NotificationImportance::Low:
            urgency = 0;  // LOW
            break;
          case NotificationImportance::High:
            urgency = 2;  // CRITICAL
            break;
          case NotificationImportance::Default:
          default:
            urgency = 1;
            break;
        }
        g_variant_builder_add(&hints, "{sv}", "urgency", g_variant_new_byte(urgency));
      }
    }
    if (silent)
      g_variant_builder_add(&hints, "{sv}", "suppress-sound", g_variant_new_boolean(true));

    auto old = ids.find(request.tag);
    guint32 replace = old == ids.end() ? 0 : old->second.id;
    auto dismiss_key = IsOmarchy() ? NewDismissKey() : std::string{};
    const auto summary = request.title + dismiss_key;
    auto body = request.subtitle.empty()
                    ? request.body
                    : request.subtitle + (request.body.empty() ? "" : "\n" + request.body);
    gchar* escaped = g_markup_escape_text(body.c_str(), -1);
    auto* reply = Call("Notify", g_variant_new("(susssasa{sv}i)", app_name.c_str(), replace, "",
                                               summary.c_str(), escaped, &buttons, &hints, -1));
    g_free(escaped);
    if (!reply)
      return false;
    guint32 id = 0;
    if (g_variant_is_of_type(reply, G_VARIANT_TYPE("(u)")))
      g_variant_get(reply, "(u)", &id);
    g_variant_unref(reply);
    if (!id)
      return Fail("Invalid notification ID");
    ids[request.tag] = {id, std::move(dismiss_key), request.payload};
    owner->EmitAsync<NotificationShownEvent>(request.tag);
    return true;
  }

  static gboolean OnTimeout(gpointer data) {
    auto* scheduled = static_cast<ScheduledPayload*>(data);
    auto* owner = scheduled->owner;
    const std::string tag = scheduled->request.tag;
    owner->pimpl_->timers.erase(tag);
    if (!owner->pimpl_->ShowRequestNow(owner, scheduled->request)) {
      owner->EmitAsync<NotificationFailedEvent>(tag, owner->pimpl_->error);
    }
    return G_SOURCE_REMOVE;
  }

  static void Signal(GDBusProxy*, const char*, const char* name, GVariant* args, gpointer data) {
    auto& owner = *static_cast<NotificationManager*>(data);
    auto& ids = owner.pimpl_->ids;
    guint32 id, reason;
    const char* action = nullptr;
    if (g_str_equal(name, "ActionInvoked") && g_variant_is_of_type(args, G_VARIANT_TYPE("(us)"))) {
      g_variant_get(args, "(u&s)", &id, &action);
    } else if (g_str_equal(name, "NotificationClosed") &&
               g_variant_is_of_type(args, G_VARIANT_TYPE("(uu)"))) {
      g_variant_get(args, "(uu)", &id, &reason);
    } else {
      return;
    }
    for (const auto& item : ids) {
      if (item.second.id != id)
        continue;
      if (action) {
        int index = -1;
        if (!g_str_equal(action, "default")) {
          char* end = nullptr;
          auto number = g_ascii_strtoull(action, &end, 10);
          if (!*action || *end || number > G_MAXINT)
            return;
          index = static_cast<int>(number);
        }
        owner.EmitAsync(detail::MakeActivatedEvent(item.first, index, item.second.payload));
      } else {
        owner.EmitAsync<NotificationClosedEvent>(
            item.first, reason == 1   ? NotificationCloseReason::TimedOut
                        : reason == 2 ? NotificationCloseReason::UserCanceled
                                      : NotificationCloseReason::Unknown);
        ids.erase(item.first);
      }
      return;
    }
  }
};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {}
NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}
NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}
bool NotificationManager::IsSupported() {
  return true;
}
bool NotificationManager::Initialize() {
  auto* name = g_get_application_name();
  return InitializeForApp(name ? name : "nativeapi", NotificationShortcutPolicy::Ignore);
}
bool NotificationManager::InitializeForApp(const std::string& app_name,
                                           NotificationShortcutPolicy) {
  pimpl_->app_name = app_name;
  pimpl_->error.clear();
  if (pimpl_->proxy)
    return true;
  GError* failure = nullptr;
  pimpl_->proxy =
      g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SESSION, G_DBUS_PROXY_FLAGS_DO_NOT_LOAD_PROPERTIES,
                                    nullptr, service, path, service, nullptr, &failure);
  if (!pimpl_->proxy) {
    pimpl_->error = failure->message;
    g_error_free(failure);
    return false;
  }
  g_signal_connect(pimpl_->proxy, "g-signal", G_CALLBACK(Impl::Signal), this);
  // A restarted server may assign our old IDs to unrelated clients.
  g_signal_connect(pimpl_->proxy, "notify::g-name-owner",
                   G_CALLBACK(+[](GObject*, GParamSpec*, gpointer data) {
                     auto& impl = *static_cast<NotificationManager*>(data)->pimpl_;
                     impl.ids.clear();
                     impl.omarchy.reset();
                   }),
                   this);
  return true;
}
void NotificationManager::Shutdown() {
  pimpl_->CancelAllTimers();
  if (pimpl_->proxy) {
    g_signal_handlers_disconnect_by_data(pimpl_->proxy, this);
    g_clear_object(&pimpl_->proxy);
  }
  pimpl_->ids.clear();
  pimpl_->omarchy.reset();
}
void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  DispatchPermissionResult(std::move(callback), NotificationPermissionStatus::Granted);
}
void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions&,
    std::function<void(const NotificationPermissionResult&)> callback) {
  GetPermissionStatusAsync(std::move(callback));
}
bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  if (!detail::ValidateNotificationChannel(channel, pimpl_->error))
    return false;
  pimpl_->channels[channel.id] = channel;
  pimpl_->error.clear();
  return true;
}
void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  if (!detail::ValidateNotificationRequest(request, std::numeric_limits<size_t>::max(),
                                           pimpl_->error)) {
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  if (!pimpl_->proxy) {
    pimpl_->Fail("Initialize notifications first");
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  pimpl_->CancelTimer(request.tag);
  if (request.delay_ms == 0) {
    const bool ok = pimpl_->ShowRequestNow(this, request);
    DispatchBoolResult(std::move(callback), ok);
    return;
  }
  auto* scheduled = new Impl::ScheduledPayload{this, request};
  const guint delay = static_cast<guint>(
      std::min<int64_t>(request.delay_ms, static_cast<int64_t>(G_MAXUINT)));
  guint source_id = g_timeout_add_full(
      G_PRIORITY_DEFAULT, delay, Impl::OnTimeout, scheduled,
      [](gpointer data) { delete static_cast<Impl::ScheduledPayload*>(data); });
  pimpl_->timers[request.tag] = source_id;
  pimpl_->error.clear();
  DispatchBoolResult(std::move(callback), true);
}
bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button) {
  return ShowLocal(tag, title, "", message, false, detail::NotificationButtons(button));
}
bool NotificationManager::ShowLocal(const std::string& tag,
                                    const std::string& title,
                                    const std::string& subtitle,
                                    const std::string& message,
                                    bool is_silent,
                                    const std::vector<std::string>& actions) {
  if (!pimpl_->proxy || tag.empty())
    return pimpl_->Fail("Initialize first and provide a tag");
  pimpl_->CancelTimer(tag);
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.subtitle = subtitle;
  request.body = message;
  request.is_silent = is_silent;
  request.actions = actions;
  return pimpl_->ShowRequestNow(this, request);
}
bool NotificationManager::Remove(const std::string& tag) {
  if (!pimpl_->proxy)
    return pimpl_->Fail("Initialize notifications first");
  pimpl_->CancelTimer(tag);
  auto it = pimpl_->ids.find(tag);
  if (it == pimpl_->ids.end())
    return true;
  auto* reply = pimpl_->Call("CloseNotification", g_variant_new("(u)", it->second.id));
  if (!reply)
    return false;
  g_variant_unref(reply);
  DismissSnapshot(it->second.dismiss_key);
  pimpl_->ids.erase(it);
  EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}
bool NotificationManager::RemoveAll() {
  if (!pimpl_->proxy)
    return pimpl_->Fail("Initialize notifications first");
  pimpl_->CancelAllTimers();
  bool all_ok = true;
  auto snapshot = std::move(pimpl_->ids);
  pimpl_->ids.clear();
  for (const auto& entry : snapshot) {
    auto* reply = pimpl_->Call("CloseNotification", g_variant_new("(u)", entry.second.id));
    if (!reply) {
      all_ok = false;
      continue;
    }
    g_variant_unref(reply);
    DismissSnapshot(entry.second.dismiss_key);
    EmitAsync<NotificationClosedEvent>(entry.first, NotificationCloseReason::Unknown);
  }
  return all_ok;
}
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
