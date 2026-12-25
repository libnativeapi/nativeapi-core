#include "../../power_monitor.h"

#include <dirent.h>
#include <gio/gio.h>
#include <glib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../../foundation/log.h"

namespace nativeapi {
namespace {

constexpr const char* kUPowerBus = "org.freedesktop.UPower";
constexpr const char* kUPowerDisplayPath = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr const char* kUPowerDeviceIface = "org.freedesktop.UPower.Device";

constexpr const char* kPowerProfilesBus = "org.freedesktop.UPower.PowerProfiles";
constexpr const char* kPowerProfilesPath = "/org/freedesktop/UPower/PowerProfiles";
constexpr const char* kLegacyPowerProfilesBus = "net.hadess.PowerProfiles";
constexpr const char* kLegacyPowerProfilesPath = "/net/hadess/PowerProfiles";

constexpr const char* kLogin1Bus = "org.freedesktop.login1";
constexpr const char* kLogin1Path = "/org/freedesktop/login1";
constexpr const char* kLogin1ManagerIface = "org.freedesktop.login1.Manager";

constexpr const char* kDbusPropertiesIface = "org.freedesktop.DBus.Properties";

struct BatterySnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;

  bool operator==(const BatterySnapshot& other) const {
    return level == other.level && state == other.state;
  }
  bool operator!=(const BatterySnapshot& other) const { return !(*this == other); }
};

struct PowerProfilesSnapshot {
  bool available = false;
  bool power_save = false;
  ThermalState thermal = ThermalState::Unknown;
};

std::string ReadTrimmedFile(const std::string& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    return {};
  }
  std::string line;
  if (!std::getline(file, line)) {
    return {};
  }
  while (!line.empty() && (line.back() == '\n' || line.back() == '\r' || line.back() == ' ')) {
    line.pop_back();
  }
  return line;
}

bool ReadUPowerBattery(GDBusConnection* conn, BatterySnapshot& out) {
  if (!conn) {
    return false;
  }
  GVariant* reply = g_dbus_connection_call_sync(
      conn, kUPowerBus, kUPowerDisplayPath, kDbusPropertiesIface, "GetAll",
      g_variant_new("(s)", kUPowerDeviceIface), G_VARIANT_TYPE("(a{sv})"),
      G_DBUS_CALL_FLAGS_NONE, 250, nullptr, nullptr);
  if (!reply) {
    return false;
  }

  GVariant* props = nullptr;
  g_variant_get(reply, "(@a{sv})", &props);
  g_variant_unref(reply);
  if (!props) {
    return false;
  }

  guint32 device_type = 0;
  gboolean is_present = FALSE;
  const bool has_type = g_variant_lookup(props, "Type", "u", &device_type) != FALSE;
  const bool has_present = g_variant_lookup(props, "IsPresent", "b", &is_present) != FALSE;

  // UPower UpDeviceKind: 2 = Battery. DisplayDevice has Type == 0 or 1 or IsPresent == FALSE
  // when no battery is installed.
  if ((has_present && !is_present) || (has_type && device_type != 2)) {
    out.level = -1;
    out.state = BatteryState::NoBattery;
    g_variant_unref(props);
    return true;
  }

  gdouble percentage = -1.0;
  if (g_variant_lookup(props, "Percentage", "d", &percentage) && percentage >= 0.0) {
    out.level = std::clamp(static_cast<int>(std::lround(percentage)), 0, 100);
  } else {
    out.level = -1;
  }

  guint32 state = 0;
  if (g_variant_lookup(props, "State", "u", &state)) {
    switch (state) {
      case 1:  // Charging
      case 5:  // Pending charge
        out.state = BatteryState::Charging;
        break;
      case 2:  // Discharging
      case 3:  // Empty
      case 6:  // Pending discharge
        out.state = BatteryState::Unplugged;
        break;
      case 4:  // Fully charged
        out.state = BatteryState::Full;
        break;
      case 0:  // Unknown
      default:
        out.state = BatteryState::Unknown;
        break;
    }
  } else {
    out.state = BatteryState::Unknown;
  }

  g_variant_unref(props);
  return true;
}

BatterySnapshot ReadSysfsBattery() {
  BatterySnapshot snapshot;
  DIR* dir = opendir("/sys/class/power_supply");
  if (!dir) {
    return snapshot;
  }

  bool found_battery = false;
  struct dirent* entry = nullptr;
  while ((entry = readdir(dir)) != nullptr) {
    if (entry->d_name[0] == '.') {
      continue;
    }
    const std::string base = std::string("/sys/class/power_supply/") + entry->d_name;
    if (ReadTrimmedFile(base + "/type") != "Battery") {
      continue;
    }

    found_battery = true;
    const std::string present_str = ReadTrimmedFile(base + "/present");
    if (present_str == "0") {
      snapshot.level = -1;
      snapshot.state = BatteryState::NoBattery;
      break;
    }

    const std::string cap_str = ReadTrimmedFile(base + "/capacity");
    if (!cap_str.empty()) {
      try {
        snapshot.level = std::clamp(std::stoi(cap_str), 0, 100);
      } catch (...) {
        snapshot.level = -1;
      }
    }

    const std::string status_str = ReadTrimmedFile(base + "/status");
    if (status_str == "Charging") {
      snapshot.state = BatteryState::Charging;
    } else if (status_str == "Discharging") {
      snapshot.state = BatteryState::Unplugged;
    } else if (status_str == "Full") {
      snapshot.state = BatteryState::Full;
    } else if (status_str == "Not charging") {
      snapshot.state = (snapshot.level >= 100) ? BatteryState::Full : BatteryState::Unplugged;
    } else {
      snapshot.state = BatteryState::Unknown;
    }
    break;
  }
  closedir(dir);

  if (!found_battery) {
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
  }
  return snapshot;
}

BatterySnapshot ReadLinuxBattery(GDBusConnection* existing_conn = nullptr) {
  BatterySnapshot snapshot;
  if (existing_conn) {
    if (ReadUPowerBattery(existing_conn, snapshot)) {
      return snapshot;
    }
  } else if (GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr)) {
    const bool ok = ReadUPowerBattery(conn, snapshot);
    g_object_unref(conn);
    if (ok) {
      return snapshot;
    }
  }
  return ReadSysfsBattery();
}

bool QueryPowerProfilesOnBus(GDBusConnection* conn,
                             const char* bus_name,
                             const char* object_path,
                             const char* iface_name,
                             PowerProfilesSnapshot& out) {
  if (!conn) {
    return false;
  }
  GVariant* reply = g_dbus_connection_call_sync(
      conn, bus_name, object_path, kDbusPropertiesIface, "GetAll",
      g_variant_new("(s)", iface_name), G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NONE, 250,
      nullptr, nullptr);
  if (!reply) {
    return false;
  }

  GVariant* props = nullptr;
  g_variant_get(reply, "(@a{sv})", &props);
  g_variant_unref(reply);
  if (!props) {
    return false;
  }

  out.available = true;
  const gchar* active_profile = nullptr;
  if (g_variant_lookup(props, "ActiveProfile", "&s", &active_profile) && active_profile) {
    out.power_save = (std::string(active_profile) == "power-saver");
  }

  const gchar* degraded = nullptr;
  if (g_variant_lookup(props, "PerformanceDegraded", "&s", &degraded) && degraded) {
    const std::string reason(degraded);
    if (reason == "high-operating-temperature") {
      out.thermal = ThermalState::Serious;
    } else if (reason == "lap-detected") {
      out.thermal = ThermalState::Fair;
    } else if (reason.empty()) {
      out.thermal = ThermalState::Nominal;
    } else {
      out.thermal = ThermalState::Fair;
    }
  } else {
    out.thermal = ThermalState::Unknown;
  }

  g_variant_unref(props);
  return true;
}

PowerProfilesSnapshot ReadLinuxPowerProfiles(GDBusConnection* existing_conn = nullptr) {
  PowerProfilesSnapshot snapshot;
  GDBusConnection* conn = existing_conn;
  bool owned = false;
  if (!conn) {
    conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr);
    owned = (conn != nullptr);
  }
  if (!conn) {
    return snapshot;
  }

  if (!QueryPowerProfilesOnBus(conn, kPowerProfilesBus, kPowerProfilesPath, kPowerProfilesBus,
                               snapshot)) {
    QueryPowerProfilesOnBus(conn, kLegacyPowerProfilesBus, kLegacyPowerProfilesPath,
                            kLegacyPowerProfilesBus, snapshot);
  }

  if (owned) {
    g_object_unref(conn);
  }
  return snapshot;
}

}  // namespace

class PowerMonitor::Impl {
 public:
  explicit Impl(PowerMonitor* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (session_) {
      return;
    }

    auto session = std::make_shared<Session>(owner_);
    if (!session->context || !session->loop) {
      return;
    }
    session_ = session;
    worker_ = std::thread([session]() { WorkerMain(session); });
  }

  void Stop() {
    std::thread to_join;
    std::shared_ptr<Session> session;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!session_) {
        return;
      }
      session = std::move(session_);
      session->active.store(false, std::memory_order_release);
      to_join = std::move(worker_);
    }

    if (session && session->loop && session->context) {
      GSource* quit_source = g_idle_source_new();
      g_source_set_callback(
          quit_source,
          [](gpointer data) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(data));
            return G_SOURCE_REMOVE;
          },
          session->loop, nullptr);
      g_source_attach(quit_source, session->context);
      g_source_unref(quit_source);
    }

    if (to_join.joinable()) {
      to_join.join();
    }
    // `session` drops out of scope here, unreffing its own GMainLoop and
    // GMainContext strictly after WorkerMain has exited.
  }

 private:
  struct Session {
    explicit Session(PowerMonitor* owner_ptr)
        : owner(owner_ptr),
          context(g_main_context_new()),
          loop(context ? g_main_loop_new(context, FALSE) : nullptr) {}

    ~Session() {
      if (loop) {
        g_main_loop_unref(loop);
        loop = nullptr;
      }
      if (context) {
        g_main_context_unref(context);
        context = nullptr;
      }
    }

    PowerMonitor* owner = nullptr;
    std::atomic<bool> active{true};
    std::mutex state_mutex;
    GMainContext* context = nullptr;
    GMainLoop* loop = nullptr;
    BatterySnapshot last_battery;
    PowerProfilesSnapshot last_profiles;
  };

  static void WorkerMain(std::shared_ptr<Session> session) {
    g_main_context_push_thread_default(session->context);

    GError* error = nullptr;
    GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &error);
    if (!conn) {
      if (error) {
        NATIVEAPI_LOG_WARN("PowerMonitor", "Failed to connect to system D-Bus: " << error->message);
        g_clear_error(&error);
      }
      g_main_context_pop_thread_default(session->context);
      return;
    }

    {
      std::lock_guard<std::mutex> lock(session->state_mutex);
      session->last_battery = ReadLinuxBattery(conn);
      session->last_profiles = ReadLinuxPowerProfiles(conn);
    }

    std::vector<guint> subs;
    subs.push_back(g_dbus_connection_signal_subscribe(
        conn, kUPowerBus, kDbusPropertiesIface, "PropertiesChanged", kUPowerDisplayPath,
        kUPowerDeviceIface, G_DBUS_SIGNAL_FLAGS_NONE, OnUPowerChanged, session.get(), nullptr));

    subs.push_back(g_dbus_connection_signal_subscribe(
        conn, kPowerProfilesBus, kDbusPropertiesIface, "PropertiesChanged", kPowerProfilesPath,
        kPowerProfilesBus, G_DBUS_SIGNAL_FLAGS_NONE, OnPowerProfilesChanged, session.get(),
        nullptr));

    subs.push_back(g_dbus_connection_signal_subscribe(
        conn, kLegacyPowerProfilesBus, kDbusPropertiesIface, "PropertiesChanged",
        kLegacyPowerProfilesPath, kLegacyPowerProfilesBus, G_DBUS_SIGNAL_FLAGS_NONE,
        OnPowerProfilesChanged, session.get(), nullptr));

    subs.push_back(g_dbus_connection_signal_subscribe(
        conn, kLogin1Bus, kLogin1ManagerIface, "PrepareForSleep", kLogin1Path, nullptr,
        G_DBUS_SIGNAL_FLAGS_NONE, OnPrepareForSleep, session.get(), nullptr));

    if (session->active.load(std::memory_order_acquire)) {
      g_main_loop_run(session->loop);
    }

    for (guint sub : subs) {
      if (sub != 0) {
        g_dbus_connection_signal_unsubscribe(conn, sub);
      }
    }
    g_object_unref(conn);
    g_main_context_pop_thread_default(session->context);
  }

  static void OnUPowerChanged(GDBusConnection* conn,
                              const gchar*,
                              const gchar*,
                              const gchar*,
                              const gchar*,
                              GVariant*,
                              gpointer user_data) {
    auto* session = static_cast<Session*>(user_data);
    if (!session || !session->active.load(std::memory_order_acquire)) {
      return;
    }
    const BatterySnapshot current = ReadLinuxBattery(conn);
    bool changed = false;
    {
      std::lock_guard<std::mutex> lock(session->state_mutex);
      if (current != session->last_battery) {
        session->last_battery = current;
        changed = true;
      }
    }
    if (changed) {
      session->owner->EmitAsync<PowerBatteryChangedEvent>(current.level, current.state);
    }
  }

  static void OnPowerProfilesChanged(GDBusConnection* conn,
                                     const gchar*,
                                     const gchar*,
                                     const gchar*,
                                     const gchar*,
                                     GVariant*,
                                     gpointer user_data) {
    auto* session = static_cast<Session*>(user_data);
    if (!session || !session->active.load(std::memory_order_acquire)) {
      return;
    }
    const PowerProfilesSnapshot current = ReadLinuxPowerProfiles(conn);
    bool power_save_changed = false;
    bool thermal_changed = false;
    {
      std::lock_guard<std::mutex> lock(session->state_mutex);
      if (current.power_save != session->last_profiles.power_save) {
        session->last_profiles.power_save = current.power_save;
        power_save_changed = true;
      }
      if (current.thermal != session->last_profiles.thermal) {
        session->last_profiles.thermal = current.thermal;
        thermal_changed = true;
      }
    }
    if (power_save_changed) {
      session->owner->EmitAsync<PowerSaveModeChangedEvent>(current.power_save);
    }
    if (thermal_changed) {
      session->owner->EmitAsync<PowerThermalStateChangedEvent>(current.thermal);
    }
  }

  static void OnPrepareForSleep(GDBusConnection* conn,
                                const gchar*,
                                const gchar*,
                                const gchar*,
                                const gchar*,
                                GVariant* parameters,
                                gpointer user_data) {
    auto* session = static_cast<Session*>(user_data);
    if (!session || !session->active.load(std::memory_order_acquire) || !parameters ||
        !g_variant_is_of_type(parameters, G_VARIANT_TYPE("(b)"))) {
      return;
    }
    gboolean going_to_sleep = FALSE;
    g_variant_get(parameters, "(b)", &going_to_sleep);
    if (going_to_sleep) {
      session->owner->EmitAsync<SystemSuspendedEvent>();
    } else {
      session->owner->EmitAsync<SystemResumedEvent>();
      OnUPowerChanged(conn, nullptr, nullptr, nullptr, nullptr, nullptr, user_data);
    }
  }

  PowerMonitor* owner_;
  std::mutex mutex_;
  std::shared_ptr<Session> session_;
  std::thread worker_;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return true;
}

int PowerMonitor::GetBatteryLevel() const {
  return ReadLinuxBattery().level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return ReadLinuxBattery().state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return ReadLinuxPowerProfiles().power_save;
}

ThermalState PowerMonitor::GetThermalState() const {
  return ReadLinuxPowerProfiles().thermal;
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
