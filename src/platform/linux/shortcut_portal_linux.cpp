#include "shortcut_portal_linux.h"

#include "../../foundation/log.h"

#include <gio/gio.h>
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nativeapi::detail {
namespace {
constexpr const char* kBus = "org.freedesktop.portal.Desktop";
constexpr const char* kRoot = "/org/freedesktop/portal/desktop";
constexpr const char* kInterface = "org.freedesktop.portal.GlobalShortcuts";
constexpr const char* kRequest = "org.freedesktop.portal.Request";
constexpr const char* kSession = "org.freedesktop.portal.Session";

std::string Token() {
  gchar* value = g_uuid_string_random();
  std::string result = "nativeapi_" + std::string(value);
  g_free(value);
  std::replace(result.begin(), result.end(), '-', '_');
  return result;
}

bool Utf8(const std::string& value) {
  return g_utf8_validate(value.data(), static_cast<gssize>(value.size()), nullptr);
}
}  // namespace

struct ShortcutPortalLinux::State : std::enable_shared_from_this<State> {
  struct Entry {
    std::shared_ptr<Shortcut> shortcut;
    std::shared_ptr<std::atomic<bool>> cancelled;
    Completion completion;
    std::string trigger;
    std::string trigger_description;
    std::atomic<bool> active{false};
    bool completed = false;
    bool enqueued = false;
    // Revoked by the desktop/portal; kept until ShortcutManager::Unregister(id)
    // reclaims it, but excluded from future BindShortcuts batches and events.
    bool dead = false;
    uint64_t order = 0;
    std::mutex info_mutex;
  };

  struct SyncOp {
    std::string session_path;
    std::string request_path;
    guint session_sub = 0;
    guint request_sub = 0;
    bool session_created = false;
    bool bind_sent = false;
    bool aborted = false;
    bool recovery_only = false;
    std::vector<std::shared_ptr<Entry>> batch;
  };

  struct Rpc {
    std::weak_ptr<State> owner;
    GDBusConnection* connection = nullptr;
    std::function<void(GVariant*, GError*)> done;
  };

  enum class ConnState { Disconnected, Connecting, Ready };

  explicit State(Listener value) : listener(std::move(value)) {
    context = g_main_context_new();
    loop = g_main_loop_new(context, false);
  }
  ~State() {
    g_clear_object(&connection);
    g_clear_object(&transport);
    g_main_loop_unref(loop);
    g_main_context_unref(context);
  }

  GMainContext* context;
  GMainLoop* loop;
  Listener listener;
  std::thread worker;
  std::mutex mutex;
  std::unordered_map<ShortcutId, std::shared_ptr<Entry>> entries;
  bool started = false;
  std::atomic<bool> stopping{false};
  std::atomic<size_t> pending_posts{0};

  // Worker-context only.
  size_t outstanding = 0;
  ConnState conn_state = ConnState::Disconnected;
  GDBusConnection* connection = nullptr;
  GCancellable* transport = nullptr;
  gulong closed_handler = 0;
  std::vector<guint> global_subs;
  std::string application_id;
  std::string active_session_path;
  guint active_session_sub = 0;
  std::shared_ptr<SyncOp> sync;
  bool sync_scheduled = false;
  uint64_t next_order = 1;

  void Start() {
    std::lock_guard<std::mutex> lock(mutex);
    if (started || stopping.load()) return;
    started = true;
    worker = std::thread([self = shared_from_this()] {
      g_main_context_push_thread_default(self->context);
      g_main_loop_run(self->loop);
      g_main_context_pop_thread_default(self->context);
    });
  }

  void Post(std::function<void(State&)> fn, bool force = false,
            gint priority = G_PRIORITY_DEFAULT_IDLE) {
    if (!force && stopping.load()) return;
    ++pending_posts;
    auto weak = weak_from_this();
    auto* task = new std::function<void()>([weak, fn = std::move(fn)] {
      if (auto self = weak.lock()) {
        fn(*self);
        --self->pending_posts;
        self->MaybeQuit();
      }
    });
    // Unlike g_main_context_invoke, attaching a source never calls inline.
    GSource* source = g_idle_source_new();
    g_source_set_priority(source, priority);
    g_source_set_callback(
        source,
        [](gpointer data) -> gboolean {
          (*static_cast<std::function<void()>*>(data))();
          return G_SOURCE_REMOVE;
        },
        task, [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
    g_source_attach(source, context);
    g_source_unref(source);
  }

  void MaybeQuit() {
    if (stopping.load() && outstanding == 0 && pending_posts.load() == 0) {
      g_main_loop_quit(loop);
    }
  }

  static void RpcDone(GObject* object, GAsyncResult* result, gpointer data) {
    std::unique_ptr<Rpc> call(static_cast<Rpc*>(data));
    GError* error = nullptr;
    GVariant* reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, &error);
    if (auto self = call->owner.lock()) {
      --self->outstanding;
      if (!self->stopping.load() && self->connection == call->connection) {
        call->done(reply, error);
      }
      self->MaybeQuit();
    }
    if (reply) g_variant_unref(reply);
    g_clear_error(&error);
  }

  void Call(const char* interface_name, const char* method, GVariant* args,
            const GVariantType* expected, std::function<void(GVariant*, GError*)> done) {
    if (!connection) {
      if (args) g_variant_unref(g_variant_ref_sink(args));
      return;
    }
    ++outstanding;
    g_dbus_connection_call(connection, kBus, kRoot, interface_name, method, args, expected,
                           G_DBUS_CALL_FLAGS_NONE, 5000, transport, RpcDone,
                           new Rpc{weak_from_this(), connection, std::move(done)});
  }

  static void IgnoreClose(GDBusConnection* conn, const std::string& path,
                          const char* interface_name) {
    if (conn && !path.empty() && !g_dbus_connection_is_closed(conn)) {
      GDBusMessage* message =
          g_dbus_message_new_method_call(kBus, path.c_str(), interface_name, "Close");
      g_dbus_message_set_flags(
          message, static_cast<GDBusMessageFlags>(G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED |
                                                  G_DBUS_MESSAGE_FLAGS_NO_AUTO_START));
      g_dbus_connection_send_message(conn, message, G_DBUS_SEND_MESSAGE_FLAGS_NONE, nullptr,
                                     nullptr);
      g_object_unref(message);
    }
  }

  void CloseConnection(GDBusConnection* conn) {
    if (!conn || g_dbus_connection_is_closed(conn)) return;
    ++outstanding;
    g_dbus_connection_close(
        conn, nullptr,
        [](GObject* object, GAsyncResult* result, gpointer data) {
          std::unique_ptr<std::weak_ptr<State>> weak(static_cast<std::weak_ptr<State>*>(data));
          GError* error = nullptr;
          g_dbus_connection_close_finish(G_DBUS_CONNECTION(object), result, &error);
          g_clear_error(&error);
          if (auto self = weak->lock()) {
            --self->outstanding;
            self->MaybeQuit();
          }
        },
        new std::weak_ptr<State>(weak_from_this()));
  }

  void FlushAndClose(GDBusConnection* conn) {
    if (!conn || g_dbus_connection_is_closed(conn)) return;
    ++outstanding;
    g_dbus_connection_flush(
        conn, nullptr,
        [](GObject* object, GAsyncResult* result, gpointer data) {
          std::unique_ptr<std::weak_ptr<State>> weak(static_cast<std::weak_ptr<State>*>(data));
          GError* error = nullptr;
          g_dbus_connection_flush_finish(G_DBUS_CONNECTION(object), result, &error);
          g_clear_error(&error);
          if (auto self = weak->lock()) {
            --self->outstanding;
            self->CloseConnection(G_DBUS_CONNECTION(object));
            self->MaybeQuit();
          }
        },
        new std::weak_ptr<State>(weak_from_this()));
  }

  void Finish(const std::shared_ptr<Entry>& entry, bool success, const std::string& reason) {
    if (entry->completed) return;
    entry->completed = true;
    auto completion = std::move(entry->completion);
    if (completion) completion(success, reason);
  }

  void EraseEntry(ShortcutId id) {
    std::lock_guard<std::mutex> lock(mutex);
    entries.erase(id);
  }

  std::vector<std::shared_ptr<Entry>> SnapshotLiveEntries() {
    std::vector<std::shared_ptr<Entry>> result;
    {
      std::lock_guard<std::mutex> lock(mutex);
      result.reserve(entries.size());
      for (const auto& [id, entry] : entries) {
        if (entry->enqueued && !entry->dead) result.push_back(entry);
      }
    }
    std::sort(result.begin(), result.end(),
              [](const std::shared_ptr<Entry>& a, const std::shared_ptr<Entry>& b) {
                return a->order < b->order;
              });
    return result;
  }

  bool HasLiveEntries() {
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& [id, entry] : entries) {
      if (entry->enqueued && !entry->dead) return true;
    }
    return false;
  }

  std::string Sender() const {
    std::string sender = g_dbus_connection_get_unique_name(connection);
    sender.erase(0, 1);
    std::replace(sender.begin(), sender.end(), '.', '_');
    return sender;
  }

  using GlobalSignalFn = std::function<void(State&, const gchar*, GVariant*)>;
  struct SignalWatch {
    std::weak_ptr<State> owner;
    GDBusConnection* connection = nullptr;
    GlobalSignalFn fn;
  };

  guint WatchSignal(const char* sender, const char* interface_name, const char* member,
                    const char* path, const char* arg0, GlobalSignalFn fn) {
    auto* watch = new SignalWatch{weak_from_this(), connection, std::move(fn)};
    return g_dbus_connection_signal_subscribe(
        connection, sender, interface_name, member, path, arg0, G_DBUS_SIGNAL_FLAGS_NONE,
        [](GDBusConnection* conn, const gchar*, const gchar* object_path, const gchar*,
           const gchar*, GVariant* parameters, gpointer data) {
          auto* value = static_cast<SignalWatch*>(data);
          auto fn = value->fn;
          if (auto self = value->owner.lock()) {
            if (!self->stopping.load() && self->connection == value->connection &&
                self->connection == conn) {
              fn(*self, object_path, parameters);
            }
          }
        },
        watch, [](gpointer data) { delete static_cast<SignalWatch*>(data); });
  }

  void Unsubscribe(guint& sub) {
    if (sub && connection) {
      g_dbus_connection_signal_unsubscribe(connection, sub);
    }
    sub = 0;
  }

  void CloseActiveSession() {
    Unsubscribe(active_session_sub);
    if (!active_session_path.empty()) {
      IgnoreClose(connection, active_session_path, kSession);
      active_session_path.clear();
    }
  }

  void AbortSync() {
    if (!sync) return;
    auto op = std::move(sync);
    op->aborted = true;
    Unsubscribe(op->request_sub);
    if (!op->request_path.empty()) {
      IgnoreClose(connection, op->request_path, kRequest);
      op->request_path.clear();
    }
    if (op->session_created) {
      Unsubscribe(op->session_sub);
      if (!op->session_path.empty()) {
        IgnoreClose(connection, op->session_path, kSession);
        op->session_path.clear();
      }
    } else if (!op->session_path.empty()) {
      // CreateSession may still finish on the server after Request.Close; send
      // Session.Close proactively on the predicted handle and drop the watch.
      Unsubscribe(op->session_sub);
      IgnoreClose(connection, op->session_path, kSession);
      op->session_path.clear();
    }
  }

  void TeardownConnection() {
    AbortSync();
    CloseActiveSession();
    if (transport) {
      g_cancellable_cancel(transport);
      g_clear_object(&transport);
    }
    if (connection) {
      if (closed_handler) {
        g_signal_handler_disconnect(connection, closed_handler);
        closed_handler = 0;
      }
      for (auto id : global_subs) {
        g_dbus_connection_signal_unsubscribe(connection, id);
      }
      global_subs.clear();
      // Closing a connection discards unsent messages. Deliver Request.Close
      // and Session.Close before releasing the peer, even during shutdown.
      GDBusConnection* conn = connection;
      connection = nullptr;
      FlushAndClose(conn);
      g_object_unref(conn);
    }
    conn_state = ConnState::Disconnected;
  }

  void MaybeCleanupConnection() {
    if (HasLiveEntries()) return;
    if (conn_state != ConnState::Disconnected || connection || sync ||
        !active_session_path.empty()) {
      TeardownConnection();
    }
  }

  void RevokeAllEntries(const std::string& reason) {
    std::vector<std::shared_ptr<Entry>> pending;
    std::vector<std::shared_ptr<Entry>> active_list;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (auto it = entries.begin(); it != entries.end();) {
        auto& entry = it->second;
        if (entry->dead) {
          ++it;
          continue;
        }
        if (entry->active.load()) {
          entry->dead = true;
          active_list.push_back(entry);
          ++it;
        } else {
          pending.push_back(entry);
          it = entries.erase(it);
        }
      }
    }
    for (const auto& entry : pending) {
      Finish(entry, false, reason);
    }
    if (!stopping.load()) {
      for (const auto& entry : active_list) {
        listener(entry->shortcut->GetId(), Signal::Closed, reason);
      }
    }
  }

  void OnConnectionLost(const std::string& reason) {
    TeardownConnection();
    RevokeAllEntries(reason);
  }

  void OnActiveSessionClosed(const std::string& reason) {
    Unsubscribe(active_session_sub);
    active_session_path.clear();
    std::vector<std::shared_ptr<Entry>> active_list;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (auto& [id, entry] : entries) {
        if (!entry->dead && entry->active.load()) {
          entry->dead = true;
          active_list.push_back(entry);
        }
      }
    }
    if (!stopping.load()) {
      for (const auto& entry : active_list) {
        listener(entry->shortcut->GetId(), Signal::Closed, reason);
      }
    }
    ScheduleSync();
  }

  void PruneCancelledPending() {
    std::vector<std::shared_ptr<Entry>> cancelled_entries;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (auto it = entries.begin(); it != entries.end();) {
        auto& entry = it->second;
        if (!entry->dead && !entry->active.load() && entry->cancelled->load()) {
          cancelled_entries.push_back(entry);
          it = entries.erase(it);
        } else {
          ++it;
        }
      }
    }
    for (const auto& entry : cancelled_entries) {
      Finish(entry, false, "Registration cancelled");
    }
  }

  void ScheduleSync() {
    if (stopping.load() || sync_scheduled || sync) return;
    PruneCancelledPending();
    auto live = SnapshotLiveEntries();
    if (live.empty()) {
      MaybeCleanupConnection();
      return;
    }
    bool has_pending = false;
    bool has_active = false;
    for (const auto& entry : live) {
      if (entry->active.load())
        has_active = true;
      else
        has_pending = true;
    }
    if (!has_pending && (!has_active || !active_session_path.empty())) {
      return;
    }
    sync_scheduled = true;
    // Lower priority than Request/Cancel/Unregister posts so burst
    // registrations queued in the same tick coalesce into one BindShortcuts.
    Post(
        [](State& self) {
          self.sync_scheduled = false;
          self.RunSync();
        },
        false, G_PRIORITY_LOW);
  }

  void RunSync() {
    if (stopping.load() || sync) return;
    PruneCancelledPending();
    auto live = SnapshotLiveEntries();
    if (live.empty()) {
      MaybeCleanupConnection();
      return;
    }
    bool has_pending = false;
    bool has_active = false;
    for (const auto& entry : live) {
      if (entry->active.load())
        has_active = true;
      else
        has_pending = true;
    }
    if (!has_pending && (!has_active || !active_session_path.empty())) {
      return;
    }
    if (conn_state == ConnState::Disconnected) {
      Connect();
      return;
    }
    if (conn_state == ConnState::Connecting) {
      return;
    }

    // The XDG GlobalShortcuts spec allows BindShortcuts only once per session.
    // Close the existing session cleanly before creating a replacement session
    // that binds the complete desired shortcut set.
    CloseActiveSession();
    sync = std::make_shared<SyncOp>();
    CreateSession(sync);
  }

  void SubscribeGlobal() {
    for (const auto* member : {"Activated", "Deactivated"}) {
      const bool down = std::string(member) == "Activated";
      global_subs.push_back(WatchSignal(
          kBus, kInterface, member, kRoot, nullptr,
          [down](State& self, const gchar*, GVariant* value) {
            if (self.active_session_path.empty() ||
                !g_variant_is_of_type(value, G_VARIANT_TYPE("(osta{sv})"))) {
              return;
            }
            const gchar* session = nullptr;
            const gchar* key = nullptr;
            guint64 timestamp = 0;
            GVariant* options = nullptr;
            g_variant_get(value, "(&o&st@a{sv})", &session, &key, &timestamp, &options);
            if (self.active_session_path == session) {
              std::vector<ShortcutId> matched;
              {
                std::lock_guard<std::mutex> lock(self.mutex);
                for (const auto& [id, entry] : self.entries) {
                  if (!entry->dead && entry->active.load() &&
                      entry->shortcut->GetRegistrationKey() == key) {
                    matched.push_back(id);
                  }
                }
              }
              for (ShortcutId id : matched) {
                self.listener(id, down ? Signal::Activated : Signal::Released, "");
              }
            }
            g_variant_unref(options);
          }));
    }

    global_subs.push_back(WatchSignal(
        kBus, kInterface, "ShortcutsChanged", kRoot, nullptr,
        [](State& self, const gchar*, GVariant* value) {
          if (self.active_session_path.empty() ||
              !g_variant_is_of_type(value, G_VARIANT_TYPE("(oa(sa{sv}))"))) {
            return;
          }
          const gchar* session = nullptr;
          GVariant* bindings = nullptr;
          g_variant_get(value, "(&o@a(sa{sv}))", &session, &bindings);
          if (self.active_session_path == session) {
            GVariantIter iterator;
            const gchar* key = nullptr;
            GVariant* properties = nullptr;
            g_variant_iter_init(&iterator, bindings);
            while (g_variant_iter_next(&iterator, "(&s@a{sv})", &key, &properties)) {
              const gchar* description = "";
              g_variant_lookup(properties, "trigger_description", "&s", &description);
              const std::string label = description ? description : "";
              std::vector<std::shared_ptr<Entry>> matched;
              {
                std::lock_guard<std::mutex> lock(self.mutex);
                for (const auto& [id, entry] : self.entries) {
                  if (!entry->dead && entry->active.load() &&
                      entry->shortcut->GetRegistrationKey() == key) {
                    matched.push_back(entry);
                  }
                }
              }
              for (const auto& entry : matched) {
                {
                  std::lock_guard<std::mutex> info_lock(entry->info_mutex);
                  entry->trigger_description = label;
                }
                self.listener(entry->shortcut->GetId(), Signal::BindingChanged, label);
              }
              g_variant_unref(properties);
            }
          }
          g_variant_unref(bindings);
        }));

    global_subs.push_back(WatchSignal(
        "org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged",
        "/org/freedesktop/DBus", kBus, [](State& self, const gchar*, GVariant* value) {
          const gchar* name = nullptr;
          const gchar* old_owner = nullptr;
          const gchar* new_owner = nullptr;
          g_variant_get(value, "(&s&s&s)", &name, &old_owner, &new_owner);
          if (old_owner && *old_owner && std::string(old_owner) != (new_owner ? new_owner : "")) {
            self.OnConnectionLost("Desktop shortcut service restarted");
          }
        }));
  }

  void Connect() {
    conn_state = ConnState::Connecting;
    g_clear_object(&transport);
    transport = g_cancellable_new();
    GError* error = nullptr;
    gchar* address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, transport, &error);
    if (!address) {
      NATIVEAPI_LOG_WARN("ShortcutManager",
                         "g_dbus_address_get_for_bus_sync failed: "
                             << (error ? error->message : "unknown"));
      const std::string reason = error ? error->message : "No desktop session bus";
      g_clear_error(&error);
      OnConnectionLost(reason);
      return;
    }
    ++outstanding;
    auto* cancellable = static_cast<GCancellable*>(g_object_ref(transport));
    struct ConnectCtx {
      std::weak_ptr<State> owner;
      GCancellable* cancellable;
    };
    g_dbus_connection_new_for_address(
        address,
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, cancellable,
        [](GObject*, GAsyncResult* result, gpointer data) {
          std::unique_ptr<ConnectCtx> ctx(static_cast<ConnectCtx*>(data));
          GError* error = nullptr;
          GDBusConnection* conn = g_dbus_connection_new_for_address_finish(result, &error);
          if (auto self = ctx->owner.lock()) {
            --self->outstanding;
            const bool stale =
                self->stopping.load() || self->transport != ctx->cancellable ||
                !self->HasLiveEntries();
            if (stale || !conn) {
              if (!conn && error && !stale) {
                NATIVEAPI_LOG_WARN("ShortcutManager",
                                   "g_dbus_connection_new_for_address failed: " << error->message);
              }
              if (conn) {
                self->CloseConnection(conn);
                g_object_unref(conn);
              }
              if (!stale) {
                self->OnConnectionLost(error ? error->message : "Registration cancelled");
              } else if (self->transport == ctx->cancellable) {
                self->TeardownConnection();
              }
            } else {
              self->connection = conn;
              g_dbus_connection_set_exit_on_close(conn, false);
              // G_CONNECT_DEFAULT (0) is GLib 2.74+; older distributions have no name for it.
              self->closed_handler = g_signal_connect_data(
                  conn, "closed",
                  G_CALLBACK(+[](GDBusConnection* c, gboolean, GError*, gpointer data) {
                    auto* weak = static_cast<std::weak_ptr<State>*>(data);
                    if (auto state = weak->lock()) {
                      if (!state->stopping.load() && state->connection == c) {
                        state->OnConnectionLost("Desktop session bus disconnected");
                      }
                    }
                  }),
                  new std::weak_ptr<State>(self->weak_from_this()),
                  +[](gpointer data, GClosure*) {
                    delete static_cast<std::weak_ptr<State>*>(data);
                  },
                  static_cast<GConnectFlags>(0));
              self->SubscribeGlobal();
              self->RegisterHost();
            }
            self->MaybeQuit();
          } else if (conn) {
            g_dbus_connection_close_sync(conn, nullptr, nullptr);
            g_object_unref(conn);
          }
          g_object_unref(ctx->cancellable);
          g_clear_error(&error);
        },
        new ConnectCtx{weak_from_this(), cancellable});
    g_free(address);
  }

  void RegisterHost() {
    if (application_id.empty() || g_file_test("/.flatpak-info", G_FILE_TEST_EXISTS) ||
        g_getenv("SNAP")) {
      CheckVersion();
      return;
    }
    Call("org.freedesktop.host.portal.Registry", "Register",
         g_variant_new("(s@a{sv})", application_id.c_str(),
                       g_variant_new_array(G_VARIANT_TYPE("{sv}"), nullptr, 0)),
         G_VARIANT_TYPE("()"), [this](GVariant*, GError* error) {
           if (error) {
             gchar* name = g_dbus_error_get_remote_error(error);
             const bool old_portal =
                 name && (g_str_has_suffix(name, ".UnknownMethod") ||
                          g_str_has_suffix(name, ".UnknownInterface"));
             g_free(name);
             if (!old_portal) {
               NATIVEAPI_LOG_WARN("ShortcutManager",
                                  "Portal host registration failed: " << error->message);
               OnConnectionLost(error->message);
               return;
             }
           }
           CheckVersion();
         });
  }

  void CheckVersion() {
    Call("org.freedesktop.DBus.Properties", "Get", g_variant_new("(ss)", kInterface, "version"),
         G_VARIANT_TYPE("(v)"), [this](GVariant* reply, GError* error) {
           if (error) {
             NATIVEAPI_LOG_WARN("ShortcutManager",
                                "Portal GlobalShortcuts version query failed: " << error->message);
             OnConnectionLost(error->message);
             return;
           }
           GVariant* version = nullptr;
           g_variant_get(reply, "(v)", &version);
           const bool supported = g_variant_is_of_type(version, G_VARIANT_TYPE_UINT32) &&
                                  g_variant_get_uint32(version) >= 1;
           g_variant_unref(version);
           if (!supported) {
             OnConnectionLost("Desktop does not support global shortcuts");
             return;
           }
           conn_state = ConnState::Ready;
           ScheduleSync();
         });
  }

  void SendPortalRequest(const std::shared_ptr<SyncOp>& op, const char* method, GVariant* args,
                         std::string predicted_path,
                         std::function<void(State&, const std::shared_ptr<SyncOp>&, GVariant*)>
                             on_response) {
    op->request_path = predicted_path;
    std::weak_ptr<SyncOp> weak_op = op;
    // Subscribe before sending: the Response can precede the method reply.
    op->request_sub = WatchSignal(
        kBus, kRequest, "Response", predicted_path.c_str(), nullptr,
        [weak_op, predicted_path, on_response = std::move(on_response)](
            State& self, const gchar*, GVariant* result) {
          auto current = weak_op.lock();
          if (!current || self.sync != current || current->aborted ||
              current->request_path != predicted_path) {
            return;
          }
          self.Unsubscribe(current->request_sub);
          current->request_path.clear();
          if (!g_variant_is_of_type(result, G_VARIANT_TYPE("(ua{sv})"))) {
            self.FailSync(current, "Invalid desktop shortcut response");
            return;
          }
          on_response(self, current, result);
        });
    Call(kInterface, method, args, G_VARIANT_TYPE("(o)"),
         [this, weak_op, predicted_path](GVariant* reply, GError* error) {
           auto current = weak_op.lock();
           if (!current || sync != current || current->aborted) return;
           if (error) {
             NATIVEAPI_LOG_WARN("ShortcutManager", "Portal request failed: " << error->message);
             FailSync(current, error->message);
             return;
           }
           const gchar* path = nullptr;
           g_variant_get(reply, "(&o)", &path);
           // The handle_token contract makes this path predictable and race-free.
           if (!path || predicted_path != path) {
             FailSync(current, "Desktop returned an unexpected request handle");
           }
         });
  }

  void CreateSession(const std::shared_ptr<SyncOp>& op) {
    const auto token = Token();
    const auto session_token = Token();
    const std::string predicted_session =
        std::string(kRoot) + "/session/" + Sender() + "/" + session_token;
    op->session_path = predicted_session;
    std::weak_ptr<SyncOp> weak_op = op;
    op->session_sub = WatchSignal(
        kBus, kSession, "Closed", predicted_session.c_str(), nullptr,
        [weak_op, predicted_session](State& self, const gchar*, GVariant*) {
          if (auto current = weak_op.lock(); current && self.sync == current && !current->aborted) {
            self.FailSync(current, "Desktop closed the shortcut session");
            return;
          }
          if (self.active_session_path == predicted_session) {
            self.OnActiveSessionClosed("Desktop closed the shortcut session");
          }
        });

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    g_variant_builder_add(&options, "{sv}", "session_handle_token",
                          g_variant_new_string(session_token.c_str()));
    SendPortalRequest(
        op, "CreateSession", g_variant_new("(a{sv})", &options),
        std::string(kRoot) + "/request/" + Sender() + "/" + token,
        [](State& self, const std::shared_ptr<SyncOp>& current, GVariant* reply) {
          guint response = 0;
          GVariant* results = nullptr;
          g_variant_get(reply, "(u@a{sv})", &response, &results);
          GVariant* value = g_variant_lookup_value(results, "session_handle", nullptr);
          const bool valid = value &&
                             (g_variant_is_of_type(value, G_VARIANT_TYPE_STRING) ||
                              g_variant_is_of_type(value, G_VARIANT_TYPE_OBJECT_PATH)) &&
                             g_variant_is_object_path(g_variant_get_string(value, nullptr));
          if (response || !valid) {
            self.FailSync(current, "Desktop did not create a shortcut session");
          } else {
            const std::string actual = g_variant_get_string(value, nullptr);
            if (current->session_path != actual) {
              IgnoreClose(self.connection, actual, kSession);
              self.FailSync(current, "Desktop returned an unexpected session handle");
            } else {
              current->session_created = true;
              self.Bind(current);
            }
          }
          if (value) g_variant_unref(value);
          g_variant_unref(results);
        });
  }

  void Bind(const std::shared_ptr<SyncOp>& op) {
    PruneCancelledPending();
    op->batch = SnapshotLiveEntries();
    if (op->batch.empty()) {
      AbortSync();
      MaybeCleanupConnection();
      return;
    }

    bool has_pending = false;
    for (const auto& entry : op->batch) {
      if (!entry->active.load()) {
        has_pending = true;
        break;
      }
    }
    op->recovery_only = !has_pending;
    op->bind_sent = true;

    const auto token = Token();
    GVariantBuilder shortcuts;
    g_variant_builder_init(&shortcuts, G_VARIANT_TYPE("a(sa{sv})"));
    for (const auto& entry : op->batch) {
      GVariantBuilder properties;
      g_variant_builder_init(&properties, G_VARIANT_TYPE_VARDICT);
      g_variant_builder_add(&properties, "{sv}", "description",
                            g_variant_new_string(entry->shortcut->GetDescription().c_str()));
      g_variant_builder_add(&properties, "{sv}", "preferred_trigger",
                            g_variant_new_string(entry->trigger.c_str()));
      g_variant_builder_add(&shortcuts, "(sa{sv})",
                            entry->shortcut->GetRegistrationKey().c_str(), &properties);
    }

    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    SendPortalRequest(
        op, "BindShortcuts",
        g_variant_new("(oa(sa{sv})sa{sv})", op->session_path.c_str(), &shortcuts, "", &options),
        std::string(kRoot) + "/request/" + Sender() + "/" + token,
        [](State& self, const std::shared_ptr<SyncOp>& current, GVariant* reply) {
          guint response = 0;
          GVariant* results = nullptr;
          g_variant_get(reply, "(u@a{sv})", &response, &results);
          GVariant* bindings =
              g_variant_lookup_value(results, "shortcuts", G_VARIANT_TYPE("a(sa{sv})"));
          std::unordered_map<std::string, std::string> approved;
          if (!response && bindings) {
            GVariantIter iterator;
            const gchar* key = nullptr;
            GVariant* properties = nullptr;
            g_variant_iter_init(&iterator, bindings);
            while (g_variant_iter_next(&iterator, "(&s@a{sv})", &key, &properties)) {
              const gchar* description = nullptr;
              std::string label;
              if (g_variant_lookup(properties, "trigger_description", "&s", &description) &&
                  description) {
                label = description;
              }
              approved[key ? key : ""] = std::move(label);
              g_variant_unref(properties);
            }
          }
          if (bindings) g_variant_unref(bindings);
          g_variant_unref(results);

          if (response != 0) {
            self.FailSync(current, response == 1 ? "Shortcut approval cancelled"
                                                 : "Shortcut was not approved");
            return;
          }

          // Promote this session to active before completing callbacks so
          // TriggerDescription() and re-entrant operations see live state.
          self.active_session_path = std::move(current->session_path);
          self.active_session_sub = current->session_sub;
          current->session_sub = 0;
          self.sync.reset();

          std::vector<std::shared_ptr<Entry>> newly_approved;
          std::vector<std::pair<std::shared_ptr<Entry>, std::string>> newly_failed;
          std::vector<std::pair<ShortcutId, std::string>> binding_changed;
          std::vector<ShortcutId> revoked_active;
          bool any_live_active = false;

          {
            std::lock_guard<std::mutex> lock(self.mutex);
            for (const auto& entry : current->batch) {
              const ShortcutId id = entry->shortcut->GetId();
              auto it = self.entries.find(id);
              if (it == self.entries.end() || it->second != entry || entry->dead) {
                continue;
              }
              const auto found = approved.find(entry->shortcut->GetRegistrationKey());
              const bool was_active = entry->active.load();
              if (found == approved.end()) {
                if (was_active) {
                  entry->dead = true;
                  revoked_active.push_back(id);
                } else {
                  self.entries.erase(it);
                  newly_failed.emplace_back(entry, "Shortcut was not approved");
                }
                continue;
              }
              if (!was_active && entry->cancelled->load()) {
                self.entries.erase(it);
                newly_failed.emplace_back(entry, "Registration cancelled");
                continue;
              }
              bool label_changed = false;
              {
                std::lock_guard<std::mutex> info_lock(entry->info_mutex);
                if (was_active && !found->second.empty() &&
                    entry->trigger_description != found->second) {
                  label_changed = true;
                }
                if (!found->second.empty() || !was_active) {
                  entry->trigger_description = found->second;
                }
              }
              if (!was_active) {
                entry->active.store(true);
                newly_approved.push_back(entry);
              } else if (label_changed) {
                binding_changed.emplace_back(id, found->second);
              }
              any_live_active = true;
            }
          }

          for (const auto& entry : newly_approved) {
            self.Finish(entry, true, "");
          }
          for (const auto& [entry, reason] : newly_failed) {
            self.Finish(entry, false, reason);
          }
          if (!self.stopping.load()) {
            for (const auto& [id, label] : binding_changed) {
              self.listener(id, Signal::BindingChanged, label);
            }
            for (ShortcutId id : revoked_active) {
              self.listener(id, Signal::Closed, "Shortcut was not approved");
            }
          }

          if (!any_live_active) {
            self.CloseActiveSession();
          }
          self.ScheduleSync();
        });
  }

  void FailSync(const std::shared_ptr<SyncOp>& op, const std::string& reason) {
    if (sync != op) return;
    Unsubscribe(op->request_sub);
    if (!op->request_path.empty()) {
      IgnoreClose(connection, op->request_path, kRequest);
      op->request_path.clear();
    }
    Unsubscribe(op->session_sub);
    if (!op->session_path.empty()) {
      IgnoreClose(connection, op->session_path, kSession);
      op->session_path.clear();
    }
    sync.reset();

    // If CreateSession failed before Bind() snapshotted op->batch, fail all
    // pending entries that triggered this sync (or revoke active ones if this
    // was a recovery attempt with no pending entries).
    std::vector<std::shared_ptr<Entry>> targets =
        op->bind_sent ? op->batch : SnapshotLiveEntries();
    bool had_pending = false;
    for (const auto& entry : targets) {
      if (!entry->dead && !entry->active.load()) {
        had_pending = true;
        break;
      }
    }
    const bool recovery_failure = op->recovery_only || !had_pending;

    std::vector<std::shared_ptr<Entry>> to_fail;
    std::vector<ShortcutId> to_revoke;
    {
      std::lock_guard<std::mutex> lock(mutex);
      for (const auto& entry : targets) {
        const ShortcutId id = entry->shortcut->GetId();
        auto it = entries.find(id);
        if (it == entries.end() || it->second != entry || entry->dead) continue;
        if (!entry->active.load()) {
          to_fail.push_back(entry);
          entries.erase(it);
        } else if (recovery_failure) {
          entry->dead = true;
          to_revoke.push_back(id);
        }
      }
    }
    for (const auto& entry : to_fail) {
      Finish(entry, false, reason);
    }
    if (!stopping.load()) {
      for (ShortcutId id : to_revoke) {
        listener(id, Signal::Closed, reason);
      }
    }
    // If previously active shortcuts remain after a failed/cancelled batch,
    // ScheduleSync() will run one recovery rebind to restore their session.
    ScheduleSync();
  }

  void Enqueue(const std::shared_ptr<Entry>& entry, std::string app_id) {
    if (stopping.load() || entry->cancelled->load()) {
      EraseEntry(entry->shortcut->GetId());
      Finish(entry, false, "Registration cancelled");
      MaybeCleanupConnection();
      return;
    }
    if (!Utf8(entry->shortcut->GetRegistrationKey()) ||
        !Utf8(entry->shortcut->GetDescription())) {
      EraseEntry(entry->shortcut->GetId());
      Finish(entry, false, "Shortcut name and description must be valid UTF-8");
      MaybeCleanupConnection();
      return;
    }
    if (application_id.empty() && !app_id.empty()) {
      application_id = std::move(app_id);
    }
    entry->enqueued = true;
    ScheduleSync();
  }

  void CancelOnWorker(ShortcutId id) {
    std::shared_ptr<Entry> entry;
    {
      std::lock_guard<std::mutex> lock(mutex);
      auto it = entries.find(id);
      if (it == entries.end() || it->second->dead || it->second->active.load()) return;
      entry = it->second;
      entries.erase(it);
    }
    Finish(entry, false, "Registration cancelled");
    if (!HasLiveEntries()) {
      TeardownConnection();
      return;
    }
    if (sync && sync->bind_sent) {
      const bool in_batch =
          std::find(sync->batch.begin(), sync->batch.end(), entry) != sync->batch.end();
      if (in_batch) {
        AbortSync();
        ScheduleSync();
      }
    }
  }

  void OnUnregistered(const std::shared_ptr<Entry>& entry) {
    if (!HasLiveEntries()) {
      TeardownConnection();
      return;
    }
    if (sync && sync->bind_sent) {
      const bool in_batch =
          std::find(sync->batch.begin(), sync->batch.end(), entry) != sync->batch.end();
      if (in_batch) {
        AbortSync();
        ScheduleSync();
      }
    }
  }
};

ShortcutPortalLinux::ShortcutPortalLinux(Listener listener)
    : state_(std::make_shared<State>(std::move(listener))) {}

ShortcutPortalLinux::~ShortcutPortalLinux() { Shutdown(); }

bool ShortcutPortalLinux::IsSupported() {
  GError* error = nullptr;
  gchar* address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &error);
  if (!address) {
    g_clear_error(&error);
    return false;
  }
  GDBusConnection* bus = g_dbus_connection_new_for_address_sync(
      address,
      static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                        G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
      nullptr, nullptr, &error);
  g_free(address);
  if (!bus) {
    g_clear_error(&error);
    return false;
  }
  GVariant* reply = g_dbus_connection_call_sync(
      bus, kBus, kRoot, "org.freedesktop.DBus.Properties", "Get",
      g_variant_new("(ss)", kInterface, "version"), G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE,
      1500, nullptr, &error);
  bool supported = false;
  if (reply) {
    GVariant* version = nullptr;
    g_variant_get(reply, "(v)", &version);
    supported = g_variant_is_of_type(version, G_VARIANT_TYPE_UINT32) &&
                g_variant_get_uint32(version) >= 1;
    g_variant_unref(version);
    g_variant_unref(reply);
  }
  g_clear_error(&error);
  g_dbus_connection_close_sync(bus, nullptr, nullptr);
  g_object_unref(bus);
  return supported;
}

void ShortcutPortalLinux::Request(std::shared_ptr<Shortcut> shortcut, std::string trigger,
                                  std::shared_ptr<std::atomic<bool>> cancelled,
                                  Completion completion) {
  auto entry = std::make_shared<State::Entry>();
  entry->shortcut = std::move(shortcut);
  entry->trigger = std::move(trigger);
  entry->cancelled = std::move(cancelled);
  entry->completion = std::move(completion);
  std::string app_id;
  if (GApplication* app = g_application_get_default()) {
    const gchar* id = g_application_get_application_id(app);
    if (id) app_id = id;
  }
  bool stopping;
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    stopping = state_->stopping.load();
    if (!stopping) {
      entry->order = state_->next_order++;
      state_->entries.emplace(entry->shortcut->GetId(), entry);
    }
  }
  if (stopping) {
    entry->completion(false, "Shortcut provider is stopping");
    return;
  }
  state_->Start();
  state_->Post([entry, app_id = std::move(app_id)](State& self) mutable {
    self.Enqueue(entry, std::move(app_id));
  });
}

void ShortcutPortalLinux::Cancel(ShortcutId id) {
  state_->Post([id](State& self) { self.CancelOnWorker(id); });
}

bool ShortcutPortalLinux::Unregister(ShortcutId id) {
  std::shared_ptr<State::Entry> entry;
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    auto it = state_->entries.find(id);
    if (it == state_->entries.end() || !it->second->active.load()) return false;
    entry = it->second;
    state_->entries.erase(it);
    entry->active.store(false);
  }
  state_->Post([entry](State& self) { self.OnUnregistered(entry); });
  return true;
}

std::string ShortcutPortalLinux::TriggerDescription(ShortcutId id) const {
  std::lock_guard<std::mutex> lock(state_->mutex);
  auto it = state_->entries.find(id);
  if (it == state_->entries.end() || it->second->dead) return "";
  std::lock_guard<std::mutex> info_lock(it->second->info_mutex);
  return it->second->trigger_description;
}

void ShortcutPortalLinux::Shutdown() {
  bool started;
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    if (state_->stopping.exchange(true)) return;
    started = state_->started;
  }
  if (!started) {
    std::vector<std::shared_ptr<State::Entry>> entries;
    {
      std::lock_guard<std::mutex> lock(state_->mutex);
      for (auto& item : state_->entries) entries.push_back(item.second);
      state_->entries.clear();
    }
    for (auto& item : entries) state_->Finish(item, false, "Shortcut provider stopped");
    return;
  }
  state_->Post(
      [](State& self) {
        std::vector<std::shared_ptr<State::Entry>> entries;
        {
          std::lock_guard<std::mutex> lock(self.mutex);
          for (auto& item : self.entries) entries.push_back(item.second);
          self.entries.clear();
        }
        self.TeardownConnection();
        for (auto& item : entries) {
          if (!item->active.load()) self.Finish(item, false, "Shortcut provider stopped");
        }
        self.MaybeQuit();
      },
      true);
  if (state_->worker.joinable()) state_->worker.join();
}

}  // namespace nativeapi::detail
