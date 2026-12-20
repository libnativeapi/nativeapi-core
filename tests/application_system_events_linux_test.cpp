// Regression test for Linux Application system shutdown and user session change events
// (libnativeapi/nativeapi#96) over a private GTestDBus daemon.
#include <gio/gio.h>
#include <glib.h>

#include <cstdlib>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "../src/platform/linux/application_system_events_linux.h"
#include "nativeapi.h"

using namespace nativeapi;

namespace {

void Require(bool ok, const char* what) {
  std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
  if (!ok) {
    std::exit(1);
  }
}

void PumpMainContext(int ms = 50) {
  GMainContext* ctx = g_main_context_default();
  gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
  while (g_get_monotonic_time() < deadline) {
    while (g_main_context_iteration(ctx, FALSE)) {
    }
    g_usleep(2000);
  }
  while (g_main_context_iteration(ctx, FALSE)) {
  }
}

bool AcquireBusName(GDBusConnection* conn, const char* name) {
  GError* error = nullptr;
  GVariant* reply = g_dbus_connection_call_sync(
      conn, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
      "RequestName", g_variant_new("(su)", name, 0u), G_VARIANT_TYPE("(u)"),
      G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, &error);
  if (!reply) {
    std::cerr << "RequestName(" << name << ") failed: "
              << (error ? error->message : "unknown") << std::endl;
    g_clear_error(&error);
    return false;
  }
  guint32 result = 0;
  g_variant_get(reply, "(u)", &result);
  g_variant_unref(reply);
  return result == 1 || result == 4;  // PRIMARY_OWNER or ALREADY_OWNER
}

void EmitSignal(GDBusConnection* conn,
                const char* path,
                const char* iface,
                const char* signal_name,
                GVariant* params) {
  GError* error = nullptr;
  gboolean ok = g_dbus_connection_emit_signal(conn, nullptr, path, iface, signal_name, params,
                                              &error);
  if (!ok) {
    std::cerr << "emit_signal(" << iface << "." << signal_name << ") failed: "
              << (error ? error->message : "unknown") << std::endl;
    g_clear_error(&error);
    std::exit(1);
  }
  g_dbus_connection_flush_sync(conn, nullptr, nullptr);
  PumpMainContext(40);
}

GVariant* MakePropsChanged(const char* key, GVariant* value) {
  GVariantBuilder changed;
  g_variant_builder_init(&changed, G_VARIANT_TYPE("a{sv}"));
  g_variant_builder_add(&changed, "{sv}", key, value);
  GVariantBuilder invalidated;
  g_variant_builder_init(&invalidated, G_VARIANT_TYPE("as"));
  return g_variant_new("(sa{sv}as)", "org.freedesktop.login1.Session", &changed, &invalidated);
}

}  // namespace

int main() {
  // 1. Session ID parsing helper.
  Require(detail::ParseLinuxSessionId("2") == 2, "ParseLinuxSessionId parses '2'");
  Require(detail::ParseLinuxSessionId("0") == 0, "ParseLinuxSessionId parses '0'");
  Require(detail::ParseLinuxSessionId("c1") == -1, "ParseLinuxSessionId rejects 'c1'");
  Require(detail::ParseLinuxSessionId("-1") == -1, "ParseLinuxSessionId rejects '-1'");
  Require(detail::ParseLinuxSessionId("") == -1, "ParseLinuxSessionId rejects empty");
  Require(detail::ParseLinuxSessionId(nullptr) == -1, "ParseLinuxSessionId rejects nullptr");

  // 2. Real private D-Bus daemon via GTestDBus.
  gchar* dbus_daemon = g_find_program_in_path("dbus-daemon");
  if (!dbus_daemon) {
    std::cout << "SKIP dbus-daemon not found in PATH" << std::endl;
    return 77;
  }
  g_free(dbus_daemon);

  GTestDBus* dbus = g_test_dbus_new(G_TEST_DBUS_NONE);
  g_test_dbus_up(dbus);
  const gchar* address = g_test_dbus_get_bus_address(dbus);
  Require(address != nullptr && address[0] != '\0', "GTestDBus started");

  GError* error = nullptr;
  GDBusConnection* server = g_dbus_connection_new_for_address_sync(
      address,
      static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
      nullptr, nullptr, &error);
  Require(server != nullptr, "server D-Bus connection created");

  GDBusConnection* client = g_dbus_connection_new_for_address_sync(
      address,
      static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
      nullptr, nullptr, &error);
  Require(client != nullptr, "client D-Bus connection created");

  Require(AcquireBusName(server, "org.freedesktop.login1"), "acquired org.freedesktop.login1");
  Require(AcquireBusName(server, "org.freedesktop.ScreenSaver"),
          "acquired org.freedesktop.ScreenSaver");
  Require(AcquireBusName(server, "org.gnome.ScreenSaver"), "acquired org.gnome.ScreenSaver");

  std::vector<SystemShutdownReason> shutdowns;
  std::vector<std::pair<SystemSessionChangeReason, int>> sessions;

  detail::LinuxSystemEventMonitor monitor(
      [&](SystemShutdownReason reason) { shutdowns.push_back(reason); },
      [&](SystemSessionChangeReason reason, int session_id) {
        sessions.emplace_back(reason, session_id);
      });

  const std::string session_path = "/org/freedesktop/login1/session/_342";
  monitor.Start(client, client, session_path, 42);
  g_dbus_connection_flush_sync(client, nullptr, nullptr);
  PumpMainContext(40);

  // 2a. PrepareForShutdown(false) is ignored; PrepareForShutdown(true) emits Shutdown.
  EmitSignal(server, "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
             "PrepareForShutdown", g_variant_new("(b)", FALSE));
  Require(shutdowns.empty(), "PrepareForShutdown(false) ignored");

  EmitSignal(server, "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
             "PrepareForShutdown", g_variant_new("(b)", TRUE));
  Require(shutdowns.size() == 1 && shutdowns[0] == SystemShutdownReason::Shutdown,
          "PrepareForShutdown(true) emits Shutdown");

  // 2b. logind Lock + duplicate ScreenSaver/LockedHint deduplication + Unlock.
  EmitSignal(server, session_path.c_str(), "org.freedesktop.login1.Session", "Lock", nullptr);
  EmitSignal(server, "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver",
             "ActiveChanged", g_variant_new("(b)", TRUE));
  EmitSignal(server, session_path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
             MakePropsChanged("LockedHint", g_variant_new_boolean(TRUE)));
  Require(sessions.size() == 1 &&
              sessions[0].first == SystemSessionChangeReason::SessionLock &&
              sessions[0].second == 42,
          "Lock deduplicated across logind, ScreenSaver, and LockedHint");

  EmitSignal(server, session_path.c_str(), "org.freedesktop.login1.Session", "Unlock", nullptr);
  Require(sessions.size() == 2 &&
              sessions[1].first == SystemSessionChangeReason::SessionUnlock &&
              sessions[1].second == 42,
          "logind Unlock emits SessionUnlock");

  // 2c. GNOME ScreenSaver lock + KDE /ScreenSaver unlock.
  EmitSignal(server, "/org/gnome/ScreenSaver", "org.gnome.ScreenSaver", "ActiveChanged",
             g_variant_new("(b)", TRUE));
  EmitSignal(server, "/ScreenSaver", "org.freedesktop.ScreenSaver", "ActiveChanged",
             g_variant_new("(b)", FALSE));
  Require(sessions.size() == 4 &&
              sessions[2].first == SystemSessionChangeReason::SessionLock &&
              sessions[3].first == SystemSessionChangeReason::SessionUnlock,
          "GNOME and KDE ScreenSaver ActiveChanged emit SessionLock/SessionUnlock");

  // 2d. Session Active property transitions -> ConsoleDisconnect / ConsoleConnect.
  EmitSignal(server, session_path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
             MakePropsChanged("Active", g_variant_new_boolean(FALSE)));
  EmitSignal(server, session_path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
             MakePropsChanged("Active", g_variant_new_boolean(TRUE)));
  Require(sessions.size() == 6 &&
              sessions[4].first == SystemSessionChangeReason::ConsoleDisconnect &&
              sessions[5].first == SystemSessionChangeReason::ConsoleConnect,
          "Active property changes emit ConsoleDisconnect/ConsoleConnect");

  // 2e. Session State="closing" emits Logoff once.
  EmitSignal(server, session_path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
             MakePropsChanged("State", g_variant_new_string("closing")));
  EmitSignal(server, session_path.c_str(), "org.freedesktop.DBus.Properties", "PropertiesChanged",
             MakePropsChanged("State", g_variant_new_string("closing")));
  Require(shutdowns.size() == 2 && shutdowns[1] == SystemShutdownReason::Logoff,
          "State='closing' emits Logoff once");

  // 2f. Stop() unsubscribes all signals cleanly.
  monitor.Stop();
  g_dbus_connection_flush_sync(client, nullptr, nullptr);
  EmitSignal(server, "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
             "PrepareForShutdown", g_variant_new("(b)", TRUE));
  EmitSignal(server, session_path.c_str(), "org.freedesktop.login1.Session", "Lock", nullptr);
  Require(shutdowns.size() == 2 && sessions.size() == 6,
          "no events emitted after monitor Stop()");

  g_object_unref(client);
  g_object_unref(server);
  g_test_dbus_down(dbus);
  g_object_unref(dbus);

  // 3. Application listener lifecycle smoke check.
  auto& app = Application::GetInstance();
  const size_t s1 = app.AddListener<ApplicationSystemShutdownEvent>(
      [](const ApplicationSystemShutdownEvent&) {});
  const size_t s2 = app.AddListener<ApplicationSystemSessionChangedEvent>(
      [](const ApplicationSystemSessionChangedEvent&) {});
  app.RemoveListener(s1);
  app.RemoveListener(s2);
  Require(true, "Application listener add/remove lifecycle succeeded");

  return 0;
}
