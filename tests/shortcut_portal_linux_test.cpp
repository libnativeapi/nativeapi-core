// An isolated protocol service, not the user's desktop. Generates no input.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <gio/gio.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <iostream>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../src/platform/linux/shortcut_portal_linux.h"
#ifdef NATIVEAPI_PORTAL_MANAGER_TEST
#include "../src/shortcut_manager.h"
#endif

namespace {
constexpr const char* bus_name = "org.freedesktop.portal.Desktop";
constexpr const char* root = "/org/freedesktop/portal/desktop";
constexpr const char* portal = "org.freedesktop.portal.GlobalShortcuts";
const char* xml = R"(<node>
<interface name='org.freedesktop.portal.GlobalShortcuts'>
<property name='version' type='u' access='read'/>
<method name='CreateSession'><arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method>
<method name='BindShortcuts'><arg type='o' direction='in'/><arg type='a(sa{sv})' direction='in'/><arg type='s' direction='in'/><arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method>
</interface>
<interface name='org.freedesktop.portal.Session'><method name='Close'/></interface>
<interface name='org.freedesktop.portal.Request'><method name='Close'/></interface>
</node>)";

template <class Predicate>
void Wait(Predicate predicate) {
  auto until = std::chrono::steady_clock::now() + std::chrono::seconds(8);
  while (!predicate() && std::chrono::steady_clock::now() < until) {
    while (g_main_context_iteration(nullptr, false)) {}
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  assert(predicate());
}

struct Server {
  struct BoundItem {
    std::string key;
    std::string description;
    std::string trigger;
  };
  struct Session {
    std::string owner;
    std::vector<BoundItem> items;
    std::string request;
    guint object = 0;
    bool bound = false;
  };
  GMainContext* context = g_main_context_new();
  GMainLoop* loop = g_main_loop_new(context, false);
  GDBusConnection* connection = nullptr;
  GDBusNodeInfo* info = g_dbus_node_info_new_for_xml(xml, nullptr);
  std::thread thread;
  std::atomic<bool> ready{false};
  std::atomic<int> bind_count{0}, sessions_count{0}, closed_count{0};
  std::atomic<int> max_concurrent_sessions{0};
  std::atomic<int> explicit_session_closes{0};
  std::atomic<bool> deny{false};
  std::atomic<bool> deny_once{false};
  std::atomic<bool> auto_approve{false};
  std::atomic<bool> strict_single_legacy_check{true};
  std::mutex state_mutex;
  std::vector<std::string> last_bind_keys;
  // Models GNOME 48 dconf storage: each BindShortcuts replaces the whole list.
  std::vector<std::string> persisted_keys;
  std::set<std::string> reject_keys;
  guint root_object = 0, owner_watch = 0;
  std::unordered_map<std::string, Session> sessions;
  std::unordered_map<std::string, guint> requests;

  static GVariant* Property(GDBusConnection*, const gchar*, const gchar*, const gchar*,
                            const gchar*, GError**, gpointer) {
    return g_variant_new_uint32(2);
  }
  static void Method(GDBusConnection*, const gchar* sender, const gchar* path, const gchar*,
                     const gchar* method, GVariant* args, GDBusMethodInvocation* invocation,
                     gpointer data) {
    static_cast<Server*>(data)->Call(sender, path, method, args, invocation);
  }
  const GDBusInterfaceVTable table{Method, Property, nullptr, {nullptr}};

  Server() {
    thread = std::thread([this] {
      g_main_context_push_thread_default(context);
      gchar* address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
      connection = g_dbus_connection_new_for_address_sync(
          address,
          static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                            G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
          nullptr, nullptr, nullptr);
      g_free(address);
      assert(connection);
      root_object = g_dbus_connection_register_object(connection, root, info->interfaces[0], &table,
                                                      this, nullptr, nullptr);
      Name("RequestName");
      owner_watch = g_dbus_connection_signal_subscribe(
          connection, "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
          "/org/freedesktop/DBus", nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
          [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
             GVariant* args, gpointer data) {
            const gchar *name, *old_owner, *new_owner;
            g_variant_get(args, "(&s&s&s)", &name, &old_owner, &new_owner);
            if (*name == ':' && *old_owner && !*new_owner) {
              auto* self = static_cast<Server*>(data);
              for (auto it = self->sessions.begin(); it != self->sessions.end();) {
                if (it->second.owner != name) {
                  ++it;
                  continue;
                }
                g_dbus_connection_unregister_object(self->connection, it->second.object);
                it = self->sessions.erase(it);
                --self->sessions_count;
                ++self->closed_count;
              }
            }
          },
          this, nullptr);
      ready.store(true);
      g_main_loop_run(loop);
      g_dbus_connection_signal_unsubscribe(connection, owner_watch);
      g_dbus_connection_unregister_object(connection, root_object);
      for (auto& item : sessions) g_dbus_connection_unregister_object(connection, item.second.object);
      for (auto& item : requests) g_dbus_connection_unregister_object(connection, item.second);
      g_dbus_connection_close_sync(connection, nullptr, nullptr);
      g_clear_object(&connection);
      g_main_context_pop_thread_default(context);
    });
    Wait([&] { return ready.load(); });
  }

  ~Server() {
    Post([this] { g_main_loop_quit(loop); });
    thread.join();
    g_dbus_node_info_unref(info);
    g_main_loop_unref(loop);
    g_main_context_unref(context);
  }

  void Post(std::function<void()> fn) {
    auto* value = new std::function<void()>(std::move(fn));
    auto* source = g_idle_source_new();
    g_source_set_callback(
        source,
        [](gpointer data) -> gboolean {
          (*static_cast<std::function<void()>*>(data))();
          return G_SOURCE_REMOVE;
        },
        value, [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
    g_source_attach(source, context);
    g_source_unref(source);
  }

  void Name(const char* method) {
    GVariant* args = std::string(method) == "RequestName" ? g_variant_new("(su)", bus_name, 0u)
                                                          : g_variant_new("(s)", bus_name);
    GVariant* reply = g_dbus_connection_call_sync(
        connection, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", method,
        args, nullptr, G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, nullptr);
    assert(reply);
    g_variant_unref(reply);
  }

  std::string Path(const char* sender, const char* kind, const char* token) {
    std::string name = sender + 1;
    for (char& c : name)
      if (c == '.') c = '_';
    return std::string(root) + "/" + kind + "/" + name + "/" + token;
  }

  void Response(const std::string& owner, const std::string& path, guint code, GVariant* dict) {
    assert(g_dbus_connection_emit_signal(connection, owner.c_str(), path.c_str(),
                                         "org.freedesktop.portal.Request", "Response",
                                         g_variant_new("(u@a{sv})", code, dict), nullptr));
  }

  std::vector<std::string> LastBindKeys() {
    std::lock_guard<std::mutex> lock(state_mutex);
    return last_bind_keys;
  }

  std::vector<std::string> PersistedKeys() {
    std::lock_guard<std::mutex> lock(state_mutex);
    return persisted_keys;
  }

  void SetRejectKeys(std::set<std::string> keys) {
    std::lock_guard<std::mutex> lock(state_mutex);
    reject_keys = std::move(keys);
  }

  void Call(const char* sender, const char* path, const char* method, GVariant* args,
            GDBusMethodInvocation* invocation) {
    if (std::string(method) == "Close") {
      if (std::string(path).find("/session/") != std::string::npos) ++explicit_session_closes;
      auto it = sessions.find(path);
      if (it != sessions.end()) {
        g_dbus_connection_unregister_object(connection, it->second.object);
        sessions.erase(it);
        --sessions_count;
        ++closed_count;
      }
      g_dbus_method_invocation_return_value(invocation, nullptr);
      return;
    }
    GVariant* options = nullptr;
    if (std::string(method) == "CreateSession") {
      g_variant_get(args, "(@a{sv})", &options);
      const gchar *token, *session_token;
      assert(g_variant_lookup(options, "handle_token", "&s", &token));
      assert(g_variant_lookup(options, "session_handle_token", "&s", &session_token));
      const auto request = Path(sender, "request", token);
      const auto session = Path(sender, "session", session_token);
      auto id = g_dbus_connection_register_object(connection, session.c_str(), info->interfaces[1],
                                                  &table, this, nullptr, nullptr);
      sessions.emplace(session, Session{sender, {}, "", id, false});
      int count = ++sessions_count;
      int prev_max = max_concurrent_sessions.load();
      while (count > prev_max && !max_concurrent_sessions.compare_exchange_weak(prev_max, count)) {}
      GVariantBuilder result;
      g_variant_builder_init(&result, G_VARIANT_TYPE_VARDICT);
      g_variant_builder_add(&result, "{sv}", "session_handle",
                            g_variant_new_string(session.c_str()));
      // Intentionally respond before the method reply to test subscription order.
      Response(sender, request, 0, g_variant_builder_end(&result));
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", request.c_str()));
    } else {
      const gchar *session_path, *parent;
      GVariant* shortcuts;
      g_variant_get(args, "(&o@a(sa{sv})&s@a{sv})", &session_path, &shortcuts, &parent, &options);
      auto& session = sessions.at(session_path);
      assert(!session.bound);
      session.bound = true;  // Bind once per session.
      const gsize n = g_variant_n_children(shortcuts);
      assert(n >= 1);
      std::vector<std::string> keys;
      session.items.clear();
      for (gsize i = 0; i < n; ++i) {
        GVariant* pair = g_variant_get_child_value(shortcuts, i);
        const gchar* key = nullptr;
        GVariant* properties = nullptr;
        g_variant_get(pair, "(&s@a{sv})", &key, &properties);
        const gchar* description = nullptr;
        const gchar* trigger = nullptr;
        assert(g_variant_lookup(properties, "description", "&s", &description));
        assert(g_variant_lookup(properties, "preferred_trigger", "&s", &trigger));
        if (strict_single_legacy_check.load()) {
          assert(n == 1);
          assert(std::string(description) == "User-facing action");
          assert(std::string(trigger) == "CTRL+F19");
        }
        session.items.push_back(BoundItem{key, description, trigger});
        keys.emplace_back(key);
        g_variant_unref(properties);
        g_variant_unref(pair);
      }
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        last_bind_keys = keys;
      }
      const gchar* token;
      assert(g_variant_lookup(options, "handle_token", "&s", &token));
      session.request = Path(sender, "request", token);
      const auto& request = session.request;
      requests[request] = g_dbus_connection_register_object(
          connection, request.c_str(), info->interfaces[2], &table, this, nullptr, nullptr);
      g_dbus_method_invocation_return_value(invocation, g_variant_new("(o)", request.c_str()));
      ++bind_count;
      if (deny.load() || deny_once.exchange(false)) {
        Approve(session, 1);
      } else if (auto_approve.load()) {
        Approve(session, 0);
      }
      g_variant_unref(shortcuts);
    }
    g_variant_unref(options);
  }

  void Approve(Session& session, guint code = 0) {
    std::set<std::string> rejected;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      rejected = reject_keys;
    }
    GVariantBuilder dict, bindings;
    g_variant_builder_init(&dict, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_init(&bindings, G_VARIANT_TYPE("a(sa{sv})"));
    std::vector<std::string> persisted;
    for (const auto& item : session.items) {
      if (code == 0 && rejected.count(item.key)) continue;
      GVariantBuilder properties;
      g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
      const std::string label =
          item.key.empty() || item.key == "stable-action"
              ? "Ctrl+F17 (desktop choice)"
              : ("Bound " + item.key);
      g_variant_builder_add(&properties, "{sv}", "trigger_description",
                            g_variant_new_string(label.c_str()));
      g_variant_builder_add(&bindings, "(sa{sv})", item.key.c_str(), &properties);
      persisted.push_back(item.key);
    }
    if (code == 0) {
      std::lock_guard<std::mutex> lock(state_mutex);
      persisted_keys = std::move(persisted);
    }
    g_variant_builder_add(&dict, "{sv}", "shortcuts", g_variant_builder_end(&bindings));
    Response(session.owner, session.request, code, g_variant_builder_end(&dict));
  }

  void ApproveAll() {
    Post([this] {
      for (auto& item : sessions)
        if (item.second.bound) Approve(item.second);
    });
  }

  void Activate(bool foreign, bool down = true, std::string target_key = "") {
    Post([this, foreign, down, target_key = std::move(target_key)] {
      for (auto& item : sessions) {
        const auto& session = item.second;
        for (const auto& bound : session.items) {
          if (!target_key.empty() && bound.key != target_key) continue;
          assert(g_dbus_connection_emit_signal(
              connection, session.owner.c_str(), root, portal, down ? "Activated" : "Deactivated",
              g_variant_new("(ost@a{sv})", foreign ? "/wrong/session" : item.first.c_str(),
                            bound.key.c_str(), static_cast<guint64>(1),
                            g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
              nullptr));
        }
      }
    });
  }

  void ChangeBinding(std::string target_key = "", std::string label = "Ctrl+F16 (changed)") {
    Post([this, target_key = std::move(target_key), label = std::move(label)] {
      for (auto& item : sessions) {
        GVariantBuilder bindings;
        g_variant_builder_init(&bindings, G_VARIANT_TYPE("a(sa{sv})"));
        for (const auto& bound : item.second.items) {
          if (!target_key.empty() && bound.key != target_key) continue;
          GVariantBuilder properties;
          g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
          g_variant_builder_add(&properties, "{sv}", "trigger_description",
                                g_variant_new_string(label.c_str()));
          g_variant_builder_add(&bindings, "(sa{sv})", bound.key.c_str(), &properties);
        }
        assert(g_dbus_connection_emit_signal(
            connection, item.second.owner.c_str(), root, portal, "ShortcutsChanged",
            g_variant_new("(oa(sa{sv}))", item.first.c_str(), &bindings), nullptr));
      }
    });
  }
};
}  // namespace

int main() {
  using nativeapi::detail::ShortcutPortalLinux;
  GTestDBus* bus = g_test_dbus_new(G_TEST_DBUS_NONE);
  g_test_dbus_up(bus);
  {
    Server server;
    std::atomic<int> succeeded{0}, failed{0}, activated{0}, revoked{0};
    ShortcutPortalLinux client([&](auto, auto signal, const auto&) {
      if (signal == ShortcutPortalLinux::Signal::Activated) ++activated;
      if (signal == ShortcutPortalLinux::Signal::Closed) ++revoked;
    });
    assert(ShortcutPortalLinux::IsSupported());
    std::cout << "PASS: isolated capability query" << std::endl;
    nativeapi::ShortcutOptions options;
    options.accelerator = "Ctrl+F19";
    options.description = "User-facing action";
    // A manager normally assigns the stable key; this fixture uses a real
    // synchronous manager-independent Shortcut with an empty key for transport.
    auto shortcut = std::make_shared<nativeapi::Shortcut>(101, options);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto completion = [&](bool ok, const auto&) {
      if (ok)
        ++succeeded;
      else
        ++failed;
    };
    client.Request(shortcut, "CTRL+F19", cancel, completion);
    Wait([&] { return server.bind_count.load() == 1; });
    assert(succeeded.load() == 0 && failed.load() == 0);  // Approval remains pending.
    server.ApproveAll();
    Wait([&] { return succeeded.load() == 1; });
    assert(client.TriggerDescription(101) == "Ctrl+F17 (desktop choice)");
    std::cout << "PASS: early response, pending approval and desktop choice" << std::endl;
    server.Activate(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    assert(activated.load() == 0);
    server.Activate(false);
    Wait([&] { return activated.load() == 1; });
    assert(client.Unregister(101));
    Wait([&] { return server.sessions_count.load() == 0; });
    Wait([&] { return server.explicit_session_closes.load() != 0; });
    assert(revoked.load() == 0);  // Explicit unregistration is not a provider failure.
    std::cout << "PASS: event filtering and explicit cleanup" << std::endl;

    client.Request(std::make_shared<nativeapi::Shortcut>(102, options), "CTRL+F19", cancel,
                   completion);
    Wait([&] { return server.bind_count.load() == 2; });
    cancel->store(true);
    client.Cancel(102);
    Wait([&] { return failed.load() == 1 && server.sessions_count.load() == 0; });
    server.deny.store(true);
    client.Request(std::make_shared<nativeapi::Shortcut>(103, options), "CTRL+F19",
                   std::make_shared<std::atomic<bool>>(false), completion);
    Wait([&] { return failed.load() == 2 && server.sessions_count.load() == 0; });
    server.deny.store(false);
    std::cout << "PASS: cancellation and rejection release sessions" << std::endl;
    client.Request(std::make_shared<nativeapi::Shortcut>(104, options), "CTRL+F19",
                   std::make_shared<std::atomic<bool>>(false), completion);
    Wait([&] { return server.bind_count.load() == 4; });
    server.ApproveAll();
    Wait([&] { return succeeded.load() == 2; });
    server.Post([&] { server.Name("ReleaseName"); });
    Wait([&] { return revoked.load() == 1; });
    assert(client.Unregister(104));
    client.Shutdown();
    std::cout << "PASS: service loss and transport shutdown" << std::endl;
#ifdef NATIVEAPI_PORTAL_MANAGER_TEST
    // Exercise the real manager, platform selection, parser, dispatcher and
    // public metadata against the same private D-Bus protocol service.
    g_setenv("WAYLAND_DISPLAY", "nativeapi-test", true);
    g_unsetenv("DISPLAY");
    server.Post([&] { server.Name("RequestName"); });
    Wait([&] { return ShortcutPortalLinux::IsSupported(); });
    auto& manager = nativeapi::ShortcutManager::GetInstance();
    std::atomic<int> registered{0}, rejected{0}, downs{0}, ups{0}, callbacks{0};
    auto listener = manager.AddListener<nativeapi::ShortcutEvent>([&](const auto& event) {
      if (dynamic_cast<const nativeapi::ShortcutRegisteredEvent*>(&event)) ++registered;
      if (dynamic_cast<const nativeapi::ShortcutRegistrationFailedEvent*>(&event)) ++rejected;
      if (dynamic_cast<const nativeapi::ShortcutActivatedEvent*>(&event)) ++downs;
      if (dynamic_cast<const nativeapi::ShortcutReleasedEvent*>(&event)) ++ups;
    });
    options.callback = [&] { ++callbacks; };
    // Raw X11 keysyms used by the legacy Dart API must become XDG key names.
    options.accelerator = "Ctrl+NativeKey65488";
    int expected_bindings = server.bind_count.load() + 1;
    auto id = manager.RequestRegistration(options, "stable-action");
    assert(id && manager.IsRegistrationPending(id) && !manager.Get(id));
    Wait([&] { return server.bind_count.load() == expected_bindings; });
    server.ApproveAll();
    Wait([&] { return registered.load() == 1; });
    auto handle = manager.Get(id);
    assert(handle && handle->GetRegistrationKey() == "stable-action");
    assert(handle->GetTriggerDescription() == "Ctrl+F17 (desktop choice)");
    assert(handle->GetAccelerator() == "Ctrl+NativeKey65488");
    server.Activate(false);
    Wait([&] { return downs.load() == 1 && callbacks.load() == 1; });
    server.Activate(false, false);
    Wait([&] { return ups.load() == 1; });
    server.ChangeBinding();
    Wait([&] { return handle->GetTriggerDescription() == "Ctrl+F16 (changed)"; });
    assert(manager.Unregister(id));
    Wait([&] { return server.sessions_count.load() == 0; });
    assert(!manager.Get(id) && !handle->GetCallback());
    ++expected_bindings;
    auto cancelled_id = manager.RequestRegistration(options, "stable-action");
    Wait([&] { return server.bind_count.load() == expected_bindings; });
    assert(manager.CancelRegistration(cancelled_id));
    Wait([&] { return rejected.load() == 1 && server.sessions_count.load() == 0; });
    ++expected_bindings;
    auto lost = manager.RequestRegistration(options, "stable-action");
    Wait([&] { return server.bind_count.load() == expected_bindings; });
    server.ApproveAll();
    Wait([&] { return registered.load() == 2; });
    server.Post([&] { server.Name("ReleaseName"); });
    Wait([&] { return !manager.Get(lost); });

    // Regression (#92): registering multiple shortcuts (both burst and sequential)
    // must use a single active session and submit the full desired set to
    // BindShortcuts so GNOME 48+ does not overwrite earlier shortcuts.
    server.strict_single_legacy_check.store(false);
    server.max_concurrent_sessions.store(0);
    server.Post([&] { server.Name("RequestName"); });
    Wait([&] { return ShortcutPortalLinux::IsSupported(); });

    // 1. Burst registration of 5 shortcuts coalesces into one BindShortcuts call.
    std::atomic<int> burst_callbacks[5]{};
    const char* burst_keys[5] = {"play_pause", "next_track", "prev_track", "volume_up",
                                 "volume_down"};
    const char* burst_accels[5] = {"Ctrl+Alt+P", "Ctrl+Alt+Right", "Ctrl+Alt+Left", "Ctrl+Alt+Up",
                                   "Ctrl+Alt+Down"};
    nativeapi::ShortcutId burst_ids[5]{};
    const int binds_before_burst = server.bind_count.load();
    const int reg_before_burst = registered.load();
    for (int i = 0; i < 5; ++i) {
      nativeapi::ShortcutOptions opt;
      opt.accelerator = burst_accels[i];
      opt.description = std::string("Action ") + burst_keys[i];
      opt.callback = [&burst_callbacks, i] { ++burst_callbacks[i]; };
      burst_ids[i] = manager.RequestRegistration(opt, burst_keys[i]);
      assert(burst_ids[i] != 0);
    }
    Wait([&] { return server.bind_count.load() == binds_before_burst + 1; });
    assert(server.max_concurrent_sessions.load() == 1);
    const auto burst_sent = server.LastBindKeys();
    assert(burst_sent.size() == 5);
    for (int i = 0; i < 5; ++i) assert(burst_sent[i] == burst_keys[i]);
    server.ApproveAll();
    Wait([&] { return registered.load() == reg_before_burst + 5; });
    assert(server.PersistedKeys().size() == 5);
    for (int i = 0; i < 5; ++i) {
      auto s = manager.Get(burst_ids[i]);
      assert(s && s->GetTriggerDescription() == std::string("Bound ") + burst_keys[i]);
      server.Activate(false, true, burst_keys[i]);
      Wait([&] { return burst_callbacks[i].load() == 1; });
    }
    server.ChangeBinding("next_track", "Custom Next");
    Wait([&] { return manager.Get(burst_ids[1])->GetTriggerDescription() == "Custom Next"; });
    assert(manager.Get(burst_ids[0])->GetTriggerDescription() == "Bound play_pause");
    assert(manager.UnregisterAll() == 5);
    Wait([&] { return server.sessions_count.load() == 0; });
    std::cout << "PASS: burst multi-shortcut coalescing and routing" << std::endl;

    // 2. Sequential await-style registration accumulates the full set without overwriting.
    std::atomic<int> seq_callbacks[5]{};
    const int keysyms[] = {112, 65363, 65361, 65362, 65364};
    std::vector<std::string> seq_keys;
    nativeapi::ShortcutId seq_ids[5]{};
    server.max_concurrent_sessions.store(0);
    for (int i = 0; i < 5; ++i) {
      const int prev_binds = server.bind_count.load();
      const int prev_reg = registered.load();
      nativeapi::ShortcutOptions opt;
      opt.accelerator = "Alt+Ctrl+NativeKey" + std::to_string(keysyms[i]);
      opt.description = burst_keys[i];
      opt.callback = [&seq_callbacks, i] { ++seq_callbacks[i]; };
      seq_keys.push_back("hotkey_manager:" + opt.accelerator);
      seq_ids[i] = manager.RequestRegistration(opt, seq_keys.back());
      assert(seq_ids[i] != 0);
      Wait([&] { return server.bind_count.load() == prev_binds + 1; });
      assert(server.max_concurrent_sessions.load() == 1);
      assert(server.LastBindKeys() == seq_keys);
      server.ApproveAll();
      Wait([&] { return registered.load() == prev_reg + 1; });
      assert(server.PersistedKeys() == seq_keys);
    }
    for (int i = 0; i < 5; ++i) {
      server.Activate(false, true, seq_keys[i]);
      Wait([&] { return seq_callbacks[i].load() == 1; });
    }
    std::cout << "PASS: sequential multi-shortcut registration preserves prior bindings" << std::endl;

    // 3. Denied new shortcut fails only the new request and recovers existing active shortcuts.
    {
      const int prev_rejected = rejected.load();
      const int prev_binds = server.bind_count.load();
      server.deny_once.store(true);
      nativeapi::ShortcutOptions opt;
      opt.accelerator = "Ctrl+Shift+4";
      opt.description = "Seq denied";
      auto denied_id = manager.RequestRegistration(opt, "seq_denied");
      assert(denied_id != 0);
      Wait([&] { return rejected.load() == prev_rejected + 1; });
      // Recovery rebind for the 5 existing shortcuts must be issued automatically.
      Wait([&] { return server.bind_count.load() == prev_binds + 2; });
      assert(server.LastBindKeys() == seq_keys);
      server.ApproveAll();
      Wait([&] { return server.PersistedKeys() == seq_keys; });
      server.Activate(false, true, seq_keys[0]);
      Wait([&] { return seq_callbacks[0].load() == 2; });
    }
    std::cout << "PASS: denied addition preserves and recovers active shortcuts" << std::endl;

    std::atomic<int> ok_cb{0};
    // 4. Partial approval approves granted keys and rejects only omitted ones.
    {
      const int prev_reg = registered.load();
      const int prev_rej = rejected.load();
      const int prev_binds = server.bind_count.load();
      server.SetRejectKeys({"partial_reject"});
      nativeapi::ShortcutOptions opt_ok;
      opt_ok.accelerator = "Ctrl+Shift+5";
      opt_ok.description = "Partial ok";
      opt_ok.callback = [&] { ++ok_cb; };
      nativeapi::ShortcutOptions opt_no;
      opt_no.accelerator = "Ctrl+Shift+6";
      opt_no.description = "Partial reject";
      auto id_ok = manager.RequestRegistration(opt_ok, "partial_ok");
      auto id_no = manager.RequestRegistration(opt_no, "partial_reject");
      assert(id_ok != 0 && id_no != 0);
      Wait([&] { return server.bind_count.load() == prev_binds + 1; });
      server.ApproveAll();
      Wait([&] { return registered.load() == prev_reg + 1 && rejected.load() == prev_rej + 1; });
      assert(manager.Get(id_ok) != nullptr && manager.Get(id_no) == nullptr);
      server.Activate(false, true, "partial_ok");
      Wait([&] { return ok_cb.load() == 1; });
      server.SetRejectKeys({});
    }
    std::cout << "PASS: partial approval updates active set accurately" << std::endl;

    // 5. Removing one key must release its desktop grab and preserve the others.
    {
      const int binds_before = server.bind_count.load();
      const int closes_before = server.explicit_session_closes.load();
      const int reg_before = registered.load();
      assert(manager.Unregister(seq_ids[0]));
      assert(!manager.Get(seq_ids[0]));
      Wait([&] { return server.bind_count.load() == binds_before + 1; });
      assert(server.explicit_session_closes.load() == closes_before + 1);
      assert(server.sessions_count.load() == 1 && server.max_concurrent_sessions.load() == 1);
      std::vector<std::string> remaining(seq_keys.begin() + 1, seq_keys.end());
      remaining.push_back("partial_ok");
      assert(server.LastBindKeys() == remaining);
      server.ApproveAll();
      Wait([&] { return server.PersistedKeys() == remaining; });
      for (int i = 1; i < 5; ++i) {
        assert(manager.Get(seq_ids[i]));
        server.Activate(false, true, seq_keys[i]);
        Wait([&] { return seq_callbacks[i].load() == 2; });
      }
      server.Activate(false, true, "partial_ok");
      Wait([&] { return ok_cb.load() == 2; });
      assert(registered.load() == reg_before);

      // Remove another key while a replacement BindShortcuts is awaiting approval.
      assert(manager.Unregister(seq_ids[1]));
      Wait([&] { return server.bind_count.load() == binds_before + 2; });
      assert(manager.Unregister(seq_ids[2]));
      Wait([&] { return server.bind_count.load() == binds_before + 3; });
      assert(server.explicit_session_closes.load() == closes_before + 3);
      assert(server.sessions_count.load() == 1 && server.max_concurrent_sessions.load() == 1);
      remaining.erase(remaining.begin(), remaining.begin() + 2);
      assert(server.LastBindKeys() == remaining);
      server.ApproveAll();
      Wait([&] { return server.PersistedKeys() == remaining; });
      server.Activate(false, true, seq_keys[3]);
      Wait([&] { return seq_callbacks[3].load() == 3; });
      assert(manager.UnregisterAll() == 3);
      Wait([&] { return server.sessions_count.load() == 0; });
    }
    std::cout << "PASS: partial unregister releases the removed key and rebinds only siblings"
              << std::endl;

    manager.RemoveListener(listener);
    assert(manager.UnregisterAll() == 0);
    std::cout << "PASS: real manager requests, metadata updates, down/up dispatch, cancellation "
                 "and service loss"
              << std::endl;
#endif
  }
  std::cout << "PASS: server shutdown" << std::endl;
  g_test_dbus_down(bus);
  g_object_unref(bus);
  std::cout << "isolated GlobalShortcuts protocol checks passed\n";
}
