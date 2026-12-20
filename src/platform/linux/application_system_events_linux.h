#pragma once

#include <gio/gio.h>
#include <glib.h>
#include <unistd.h>

#include <climits>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../../application.h"

namespace nativeapi::detail {

// Parses a non-negative base-10 session ID string (e.g. "2") into an int, or -1 if non-numeric.
inline int ParseLinuxSessionId(const char* value) {
  if (!value || value[0] == '\0') {
    return -1;
  }
  char* end = nullptr;
  long parsed = std::strtol(value, &end, 10);
  if (end == value || *end != '\0' || parsed < 0 || parsed > INT_MAX) {
    return -1;
  }
  return static_cast<int>(parsed);
}

// Subscribes to systemd-logind (system bus) and desktop ScreenSaver (session bus)
// D-Bus signals and translates them into ApplicationSystemShutdownEvent and
// ApplicationSystemSessionChangedEvent callbacks.
class LinuxSystemEventMonitor {
 public:
  using ShutdownCallback = std::function<void(SystemShutdownReason)>;
  using SessionChangeCallback = std::function<void(SystemSessionChangeReason, int)>;

  LinuxSystemEventMonitor(ShutdownCallback on_shutdown, SessionChangeCallback on_session_change)
      : on_shutdown_(std::move(on_shutdown)), on_session_change_(std::move(on_session_change)) {}

  ~LinuxSystemEventMonitor() { Stop(); }

  LinuxSystemEventMonitor(const LinuxSystemEventMonitor&) = delete;
  LinuxSystemEventMonitor& operator=(const LinuxSystemEventMonitor&) = delete;

  void Start(GDBusConnection* system_bus,
             GDBusConnection* session_bus,
             const std::string& session_path_override = {},
             int session_id_override = -1) {
    Stop();

    session_id_ = session_id_override;
    if (session_id_ < 0) {
      session_id_ = ParseLinuxSessionId(std::getenv("XDG_SESSION_ID"));
    }

    if (system_bus) {
      system_bus_ = static_cast<GDBusConnection*>(g_object_ref(system_bus));
      system_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
          system_bus_, "org.freedesktop.login1", "org.freedesktop.login1.Manager",
          "PrepareForShutdown", "/org/freedesktop/login1", nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
          OnPrepareForShutdown, this, nullptr));

      session_path_ = session_path_override.empty() ? ResolveLogindSessionPath(system_bus_)
                                                    : session_path_override;
      if (!session_path_.empty()) {
        if (session_id_ < 0) {
          session_id_ = QueryLogindSessionId(system_bus_, session_path_);
        }
        system_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
            system_bus_, "org.freedesktop.login1", "org.freedesktop.login1.Session", "Lock",
            session_path_.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE, OnLogindSessionLock, this,
            nullptr));
        system_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
            system_bus_, "org.freedesktop.login1", "org.freedesktop.login1.Session", "Unlock",
            session_path_.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE, OnLogindSessionUnlock, this,
            nullptr));
        system_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
            system_bus_, "org.freedesktop.login1", "org.freedesktop.DBus.Properties",
            "PropertiesChanged", session_path_.c_str(), "org.freedesktop.login1.Session",
            G_DBUS_SIGNAL_FLAGS_NONE, OnLogindSessionPropertiesChanged, this, nullptr));
      }
    }

    if (session_bus) {
      session_bus_ = static_cast<GDBusConnection*>(g_object_ref(session_bus));
      // Match both /org/freedesktop/ScreenSaver and /ScreenSaver (KDE Plasma).
      session_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
          session_bus_, "org.freedesktop.ScreenSaver", "org.freedesktop.ScreenSaver",
          "ActiveChanged", nullptr, nullptr, G_DBUS_SIGNAL_FLAGS_NONE, OnScreenSaverActiveChanged,
          this, nullptr));
      session_signal_ids_.push_back(g_dbus_connection_signal_subscribe(
          session_bus_, "org.gnome.ScreenSaver", "org.gnome.ScreenSaver", "ActiveChanged",
          "/org/gnome/ScreenSaver", nullptr, G_DBUS_SIGNAL_FLAGS_NONE, OnScreenSaverActiveChanged,
          this, nullptr));
    }
  }

  void Stop() {
    if (system_bus_) {
      for (guint id : system_signal_ids_) {
        if (id != 0) {
          g_dbus_connection_signal_unsubscribe(system_bus_, id);
        }
      }
      system_signal_ids_.clear();
      g_object_unref(system_bus_);
      system_bus_ = nullptr;
    }
    if (session_bus_) {
      for (guint id : session_signal_ids_) {
        if (id != 0) {
          g_dbus_connection_signal_unsubscribe(session_bus_, id);
        }
      }
      session_signal_ids_.clear();
      g_object_unref(session_bus_);
      session_bus_ = nullptr;
    }
    session_path_.clear();
    session_id_ = -1;
    last_locked_.reset();
    last_active_.reset();
    closing_emitted_ = false;
  }

 private:
  static std::string ResolveLogindSessionPath(GDBusConnection* bus) {
    if (!bus) {
      return {};
    }
    GVariant* reply = g_dbus_connection_call_sync(
        bus, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
        "GetSessionByPID", g_variant_new("(u)", static_cast<guint32>(getpid())),
        G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, 200, nullptr, nullptr);
    if (!reply) {
      const char* env_id = std::getenv("XDG_SESSION_ID");
      const char* lookup_id = (env_id && env_id[0] != '\0') ? env_id : "auto";
      reply = g_dbus_connection_call_sync(
          bus, "org.freedesktop.login1", "/org/freedesktop/login1",
          "org.freedesktop.login1.Manager", "GetSession", g_variant_new("(s)", lookup_id),
          G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, 200, nullptr, nullptr);
    }
    if (!reply) {
      return {};
    }
    const gchar* path = nullptr;
    g_variant_get(reply, "(&o)", &path);
    std::string result = path ? path : "";
    g_variant_unref(reply);
    return result;
  }

  static int QueryLogindSessionId(GDBusConnection* bus, const std::string& session_path) {
    if (!bus || session_path.empty()) {
      return -1;
    }
    GVariant* reply = g_dbus_connection_call_sync(
        bus, "org.freedesktop.login1", session_path.c_str(), "org.freedesktop.DBus.Properties",
        "Get", g_variant_new("(ss)", "org.freedesktop.login1.Session", "Id"),
        G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 200, nullptr, nullptr);
    if (!reply) {
      return -1;
    }
    int parsed = -1;
    GVariant* value = nullptr;
    g_variant_get(reply, "(v)", &value);
    if (value) {
      if (g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) {
        parsed = ParseLinuxSessionId(g_variant_get_string(value, nullptr));
      }
      g_variant_unref(value);
    }
    g_variant_unref(reply);
    return parsed;
  }

  void EmitLockState(bool locked) {
    if (last_locked_.has_value() && *last_locked_ == locked) {
      return;
    }
    last_locked_ = locked;
    if (on_session_change_) {
      on_session_change_(
          locked ? SystemSessionChangeReason::SessionLock : SystemSessionChangeReason::SessionUnlock,
          session_id_);
    }
  }

  void EmitActiveState(bool active) {
    if (last_active_.has_value() && *last_active_ == active) {
      return;
    }
    last_active_ = active;
    if (on_session_change_) {
      on_session_change_(active ? SystemSessionChangeReason::ConsoleConnect
                                : SystemSessionChangeReason::ConsoleDisconnect,
                         session_id_);
    }
  }

  static void OnPrepareForShutdown(GDBusConnection*,
                                   const gchar*,
                                   const gchar*,
                                   const gchar*,
                                   const gchar*,
                                   GVariant* parameters,
                                   gpointer user_data) {
    auto* self = static_cast<LinuxSystemEventMonitor*>(user_data);
    if (!self || !parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)"))) {
      return;
    }
    gboolean active = FALSE;
    g_variant_get(parameters, "(b)", &active);
    if (active && self->on_shutdown_) {
      self->on_shutdown_(SystemShutdownReason::Shutdown);
    }
  }

  static void OnLogindSessionLock(GDBusConnection*,
                                  const gchar*,
                                  const gchar*,
                                  const gchar*,
                                  const gchar*,
                                  GVariant*,
                                  gpointer user_data) {
    auto* self = static_cast<LinuxSystemEventMonitor*>(user_data);
    if (self) {
      self->EmitLockState(true);
    }
  }

  static void OnLogindSessionUnlock(GDBusConnection*,
                                    const gchar*,
                                    const gchar*,
                                    const gchar*,
                                    const gchar*,
                                    GVariant*,
                                    gpointer user_data) {
    auto* self = static_cast<LinuxSystemEventMonitor*>(user_data);
    if (self) {
      self->EmitLockState(false);
    }
  }

  static void OnLogindSessionPropertiesChanged(GDBusConnection*,
                                               const gchar*,
                                               const gchar*,
                                               const gchar*,
                                               const gchar*,
                                               GVariant* parameters,
                                               gpointer user_data) {
    auto* self = static_cast<LinuxSystemEventMonitor*>(user_data);
    if (!self || !parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(sa{sv}as)"))) {
      return;
    }
    const gchar* interface_name = nullptr;
    GVariant* changed = nullptr;
    g_variant_get(parameters, "(&s@a{sv}@as)", &interface_name, &changed, nullptr);
    if (changed) {
      if (interface_name && std::strcmp(interface_name, "org.freedesktop.login1.Session") == 0) {
        GVariantIter iter;
        const gchar* key = nullptr;
        GVariant* val = nullptr;
        g_variant_iter_init(&iter, changed);
        while (g_variant_iter_next(&iter, "{&sv}", &key, &val)) {
          if (key && val) {
            if (std::strcmp(key, "LockedHint") == 0 &&
                g_variant_is_of_type(val, G_VARIANT_TYPE_BOOLEAN)) {
              self->EmitLockState(g_variant_get_boolean(val) != FALSE);
            } else if (std::strcmp(key, "Active") == 0 &&
                       g_variant_is_of_type(val, G_VARIANT_TYPE_BOOLEAN)) {
              self->EmitActiveState(g_variant_get_boolean(val) != FALSE);
            } else if (std::strcmp(key, "State") == 0 &&
                       g_variant_is_of_type(val, G_VARIANT_TYPE_STRING)) {
              const gchar* state = g_variant_get_string(val, nullptr);
              if (state && std::strcmp(state, "closing") == 0 && !self->closing_emitted_) {
                self->closing_emitted_ = true;
                if (self->on_shutdown_) {
                  self->on_shutdown_(SystemShutdownReason::Logoff);
                }
              }
            }
          }
          if (val) {
            g_variant_unref(val);
          }
        }
      }
      g_variant_unref(changed);
    }
  }

  static void OnScreenSaverActiveChanged(GDBusConnection*,
                                         const gchar*,
                                         const gchar*,
                                         const gchar*,
                                         const gchar*,
                                         GVariant* parameters,
                                         gpointer user_data) {
    auto* self = static_cast<LinuxSystemEventMonitor*>(user_data);
    if (!self || !parameters || !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)"))) {
      return;
    }
    gboolean active = FALSE;
    g_variant_get(parameters, "(b)", &active);
    self->EmitLockState(active != FALSE);
  }

  ShutdownCallback on_shutdown_;
  SessionChangeCallback on_session_change_;
  GDBusConnection* system_bus_ = nullptr;
  GDBusConnection* session_bus_ = nullptr;
  std::vector<guint> system_signal_ids_;
  std::vector<guint> session_signal_ids_;
  std::string session_path_;
  int session_id_ = -1;
  std::optional<bool> last_locked_;
  std::optional<bool> last_active_;
  bool closing_emitted_ = false;
};

}  // namespace nativeapi::detail
