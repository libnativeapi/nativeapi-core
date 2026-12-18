#include "../../notification_manager.h"
#include "../notification_utils.h"

#include <gio/gio.h>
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
}  // namespace

class NotificationManager::Impl {
 public:
  GDBusProxy* proxy = nullptr;
  std::string app_name;
  std::string error;
  struct Entry {
    guint32 id;
    std::string dismiss_key;
  };
  std::unordered_map<std::string, Entry> ids;
  std::optional<bool> omarchy;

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
        owner.EmitAsync<NotificationActivatedEvent>(
            detail::NotificationArgument(item.first, index));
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
  if (pimpl_->proxy) {
    g_signal_handlers_disconnect_by_data(pimpl_->proxy, this);
    g_clear_object(&pimpl_->proxy);
  }
  pimpl_->ids.clear();
  pimpl_->omarchy.reset();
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
  GVariantBuilder buttons, hints;
  g_variant_builder_init(&buttons, G_VARIANT_TYPE("as"));
  g_variant_builder_add(&buttons, "s", "default");
  g_variant_builder_add(&buttons, "s", "Open");
  for (size_t i = 0; i < actions.size(); ++i) {
    g_variant_builder_add(&buttons, "s", std::to_string(i).c_str());
    g_variant_builder_add(&buttons, "s", actions[i].c_str());
  }
  g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
  if (is_silent)
    g_variant_builder_add(&hints, "{sv}", "suppress-sound", g_variant_new_boolean(true));
  auto old = pimpl_->ids.find(tag);
  guint32 replace = old == pimpl_->ids.end() ? 0 : old->second.id;
  auto dismiss_key = pimpl_->IsOmarchy() ? NewDismissKey() : std::string{};
  const auto summary = title + dismiss_key;
  auto body = subtitle.empty() ? message : subtitle + (message.empty() ? "" : "\n" + message);
  gchar* escaped = g_markup_escape_text(body.c_str(), -1);
  auto* reply =
      pimpl_->Call("Notify", g_variant_new("(susssasa{sv}i)", pimpl_->app_name.c_str(), replace, "",
                                           summary.c_str(), escaped, &buttons, &hints, -1));
  g_free(escaped);
  if (!reply)
    return false;
  guint32 id = 0;
  if (g_variant_is_of_type(reply, G_VARIANT_TYPE("(u)")))
    g_variant_get(reply, "(u)", &id);
  g_variant_unref(reply);
  if (!id)
    return pimpl_->Fail("Invalid notification ID");
  pimpl_->ids[tag] = {id, std::move(dismiss_key)};
  EmitAsync<NotificationShownEvent>(tag);
  return true;
}
bool NotificationManager::Remove(const std::string& tag) {
  if (!pimpl_->proxy)
    return pimpl_->Fail("Initialize notifications first");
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
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
