#include "../../notification_manager.h"
#include "../notification_utils.h"

#include <gio/gio.h>
#include <unordered_map>

namespace nativeapi {
namespace {
constexpr char service[] = "org.freedesktop.Notifications";
constexpr char path[] = "/org/freedesktop/Notifications";
}  // namespace

class NotificationManager::Impl {
 public:
  GDBusProxy* proxy = nullptr;
  std::string app_name;
  std::string error;
  std::unordered_map<std::string, guint32> ids;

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
      if (item.second != id)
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
                     static_cast<NotificationManager*>(data)->pimpl_->ids.clear();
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
  guint32 replace = old == pimpl_->ids.end() ? 0 : old->second;
  auto body = subtitle.empty() ? message : subtitle + (message.empty() ? "" : "\n" + message);
  gchar* escaped = g_markup_escape_text(body.c_str(), -1);
  auto* reply =
      pimpl_->Call("Notify", g_variant_new("(susssasa{sv}i)", pimpl_->app_name.c_str(), replace, "",
                                           title.c_str(), escaped, &buttons, &hints, -1));
  g_free(escaped);
  if (!reply)
    return false;
  guint32 id = 0;
  if (g_variant_is_of_type(reply, G_VARIANT_TYPE("(u)")))
    g_variant_get(reply, "(u)", &id);
  g_variant_unref(reply);
  if (!id)
    return pimpl_->Fail("Invalid notification ID");
  pimpl_->ids[tag] = id;
  EmitAsync<NotificationShownEvent>(tag);
  return true;
}
bool NotificationManager::Remove(const std::string& tag) {
  if (!pimpl_->proxy)
    return pimpl_->Fail("Initialize notifications first");
  auto it = pimpl_->ids.find(tag);
  if (it == pimpl_->ids.end())
    return true;
  auto* reply = pimpl_->Call("CloseNotification", g_variant_new("(u)", it->second));
  if (!reply)
    return false;
  g_variant_unref(reply);
  pimpl_->ids.erase(it);
  EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
  return true;
}
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
