#include "../../location_manager.h"
#include "../../location_manager_internal.h"
#include "../../foundation/log.h"

#include <gio/gio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace nativeapi {
namespace {

constexpr const char* kGeoClueBusName = "org.freedesktop.GeoClue2";
constexpr const char* kGeoClueManagerPath = "/org/freedesktop/GeoClue2/Manager";
constexpr const char* kGeoClueManagerIface = "org.freedesktop.GeoClue2.Manager";
constexpr const char* kGeoClueClientIface = "org.freedesktop.GeoClue2.Client";
constexpr const char* kGeoClueLocationIface = "org.freedesktop.GeoClue2.Location";
constexpr const char* kDbusPropertiesIface = "org.freedesktop.DBus.Properties";

// GeoClue2 GClueAccuracyLevel enum values.
guint32 MapGeoClueAccuracy(LocationAccuracy accuracy) {
  switch (accuracy) {
    case LocationAccuracy::Reduced:
      return 4u;  // GCLUE_ACCURACY_LEVEL_CITY
    case LocationAccuracy::HundredMeters:
      return 5u;  // GCLUE_ACCURACY_LEVEL_NEIGHBORHOOD
    case LocationAccuracy::TenMeters:
      return 6u;  // GCLUE_ACCURACY_LEVEL_STREET
    case LocationAccuracy::Best:
    case LocationAccuracy::BestForNavigation:
      return 8u;  // GCLUE_ACCURACY_LEVEL_EXACT
  }
  return 5u;
}

std::string DesktopId() {
  const char* prg = g_get_prgname();
  if (prg && *prg) {
    return std::string(prg);
  }
  return "nativeapi";
}

bool IsGeoClueAvailableOnSystemBus() {
  GError* err = nullptr;
  GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
  if (err) {
    g_error_free(err);
  }
  if (!conn) {
    return false;
  }

  bool found = false;
  GVariant* owner_res = g_dbus_connection_call_sync(
      conn, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
      "NameHasOwner", g_variant_new("(s)", kGeoClueBusName), G_VARIANT_TYPE("(b)"),
      G_DBUS_CALL_FLAGS_NONE, 500, nullptr, &err);
  if (err) {
    g_error_free(err);
    err = nullptr;
  }
  if (owner_res) {
    gboolean has_owner = FALSE;
    g_variant_get(owner_res, "(b)", &has_owner);
    g_variant_unref(owner_res);
    if (has_owner) {
      found = true;
    }
  }

  if (!found) {
    GVariant* act_res = g_dbus_connection_call_sync(
        conn, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
        "ListActivatableNames", nullptr, G_VARIANT_TYPE("(as)"), G_DBUS_CALL_FLAGS_NONE, 500,
        nullptr, &err);
    if (err) {
      g_error_free(err);
      err = nullptr;
    }
    if (act_res) {
      GVariantIter* iter = nullptr;
      g_variant_get(act_res, "(as)", &iter);
      const gchar* name = nullptr;
      while (g_variant_iter_loop(iter, "&s", &name)) {
        if (name && g_str_equal(name, kGeoClueBusName)) {
          found = true;
          break;
        }
      }
      g_variant_iter_free(iter);
      g_variant_unref(act_res);
    }
  }

  g_object_unref(conn);
  return found;
}

bool SetClientProperty(GDBusConnection* conn,
                       const std::string& client_path,
                       const char* prop_name,
                       GVariant* value,
                       std::string& error_out) {
  GError* err = nullptr;
  GVariant* reply = g_dbus_connection_call_sync(
      conn, kGeoClueBusName, client_path.c_str(), kDbusPropertiesIface, "Set",
      g_variant_new("(ssv)", kGeoClueClientIface, prop_name, value), nullptr,
      G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, &err);
  if (err) {
    error_out = err->message ? err->message : "Failed to set GeoClue2 property";
    g_error_free(err);
    return false;
  }
  if (reply) {
    g_variant_unref(reply);
  }
  return true;
}

bool ReadGeoClueLocation(GDBusConnection* conn,
                         const std::string& location_path,
                         Location& out_loc) {
  GError* err = nullptr;
  GVariant* reply = g_dbus_connection_call_sync(
      conn, kGeoClueBusName, location_path.c_str(), kDbusPropertiesIface, "GetAll",
      g_variant_new("(s)", kGeoClueLocationIface), G_VARIANT_TYPE("(a{sv})"),
      G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, &err);
  if (err) {
    g_error_free(err);
  }
  if (!reply) {
    return false;
  }

  GVariant* dict = nullptr;
  g_variant_get(reply, "(@a{sv})", &dict);
  g_variant_unref(reply);
  if (!dict) {
    return false;
  }

  Location loc;
  bool has_lat = false;
  bool has_lon = false;

  GVariantIter iter;
  const gchar* key = nullptr;
  GVariant* val = nullptr;
  g_variant_iter_init(&iter, dict);
  while (g_variant_iter_loop(&iter, "{&sv}", &key, &val)) {
    if (!key || !val) {
      continue;
    }
    if (g_str_equal(key, "Latitude") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      loc.latitude = g_variant_get_double(val);
      has_lat = true;
    } else if (g_str_equal(key, "Longitude") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      loc.longitude = g_variant_get_double(val);
      has_lon = true;
    } else if (g_str_equal(key, "Altitude") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      const double alt = g_variant_get_double(val);
      if (alt > -1e100) {
        loc.altitude = alt;
      }
    } else if (g_str_equal(key, "Accuracy") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      loc.horizontal_accuracy = g_variant_get_double(val);
    } else if (g_str_equal(key, "Speed") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      loc.speed_mps = g_variant_get_double(val);
    } else if (g_str_equal(key, "Heading") && g_variant_is_of_type(val, G_VARIANT_TYPE_DOUBLE)) {
      loc.course_degrees = g_variant_get_double(val);
    } else if (g_str_equal(key, "Timestamp") && g_variant_is_of_type(val, G_VARIANT_TYPE("(tt)"))) {
      guint64 secs = 0;
      guint64 usecs = 0;
      g_variant_get(val, "(tt)", &secs, &usecs);
      loc.timestamp_ms = static_cast<int64_t>(secs * 1000ULL + usecs / 1000ULL);
    }
  }

  g_variant_unref(dict);
  if (!has_lat || !has_lon) {
    return false;
  }
  if (loc.timestamp_ms == 0) {
    auto now = std::chrono::system_clock::now().time_since_epoch();
    loc.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
  }
  out_loc = detail::SanitizeLocation(loc);
  return true;
}

LocationStatus MapDbusError(const std::string& error_text) {
  if (error_text.find("AccessDenied") != std::string::npos ||
      error_text.find("Permission") != std::string::npos ||
      error_text.find("Unauthorized") != std::string::npos) {
    return LocationStatus::PermissionDenied;
  }
  if (error_text.find("ServiceUnknown") != std::string::npos ||
      error_text.find("Disabled") != std::string::npos) {
    return LocationStatus::ServiceDisabled;
  }
  return LocationStatus::Failed;
}

struct GeoClueSessionHandle {
  GDBusConnection* conn = nullptr;
  std::string client_path;
  guint signal_sub_id = 0;
  std::atomic<bool> stopped{false};

  void StopAndRelease() {
    if (stopped.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    if (conn) {
      if (signal_sub_id != 0) {
        g_dbus_connection_signal_unsubscribe(conn, signal_sub_id);
        signal_sub_id = 0;
      }
      if (!client_path.empty()) {
        GError* err = nullptr;
        GVariant* stop_res = g_dbus_connection_call_sync(
            conn, kGeoClueBusName, client_path.c_str(), kGeoClueClientIface, "Stop", nullptr,
            nullptr, G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, &err);
        if (err) {
          g_error_free(err);
          err = nullptr;
        }
        if (stop_res) {
          g_variant_unref(stop_res);
        }
        GVariant* del_res = g_dbus_connection_call_sync(
            conn, kGeoClueBusName, kGeoClueManagerPath, kGeoClueManagerIface, "DeleteClient",
            g_variant_new("(o)", client_path.c_str()), nullptr, G_DBUS_CALL_FLAGS_NONE, 1000,
            nullptr, &err);
        if (err) {
          g_error_free(err);
        }
        if (del_res) {
          g_variant_unref(del_res);
        }
        client_path.clear();
      }
      g_object_unref(conn);
      conn = nullptr;
    }
  }

  ~GeoClueSessionHandle() { StopAndRelease(); }
};

bool CreateAndStartGeoClueClient(const LocationOptions& options,
                                 const std::shared_ptr<GeoClueSessionHandle>& session,
                                 std::string& error_out,
                                 LocationStatus& status_out) {
  GError* err = nullptr;
  session->conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
  if (err) {
    error_out = err->message ? err->message : "System D-Bus unavailable";
    g_error_free(err);
    status_out = LocationStatus::ServiceDisabled;
    return false;
  }
  if (!session->conn) {
    error_out = "System D-Bus unavailable";
    status_out = LocationStatus::ServiceDisabled;
    return false;
  }

  GVariant* client_res = g_dbus_connection_call_sync(
      session->conn, kGeoClueBusName, kGeoClueManagerPath, kGeoClueManagerIface, "GetClient",
      nullptr, G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &err);
  if (err) {
    error_out = err->message ? err->message : "GeoClue2 GetClient failed";
    g_error_free(err);
    status_out = MapDbusError(error_out);
    return false;
  }
  if (!client_res) {
    error_out = "GeoClue2 GetClient returned null";
    status_out = LocationStatus::ServiceDisabled;
    return false;
  }

  const gchar* path_cstr = nullptr;
  g_variant_get(client_res, "(&o)", &path_cstr);
  session->client_path = path_cstr ? path_cstr : "";
  g_variant_unref(client_res);

  if (session->client_path.empty()) {
    error_out = "GeoClue2 returned empty client path";
    status_out = LocationStatus::Failed;
    return false;
  }

  std::string prop_err;
  SetClientProperty(session->conn, session->client_path, "DesktopId",
                    g_variant_new_string(DesktopId().c_str()), prop_err);
  SetClientProperty(session->conn, session->client_path, "RequestedAccuracyLevel",
                    g_variant_new_uint32(MapGeoClueAccuracy(options.accuracy)), prop_err);
  const guint32 dist =
      static_cast<guint32>(std::max(0.0, std::min(options.distance_filter_meters, 1e9)));
  SetClientProperty(session->conn, session->client_path, "DistanceThreshold",
                    g_variant_new_uint32(dist), prop_err);
  const guint32 time_sec = static_cast<guint32>(std::max<int64_t>(0, options.interval_ms / 1000));
  SetClientProperty(session->conn, session->client_path, "TimeThreshold",
                    g_variant_new_uint32(time_sec), prop_err);

  return true;
}

struct ContinuousWorkerState {
  std::atomic<bool> cancelled{false};
  std::mutex loop_mutex;
  GMainLoop* loop = nullptr;
  GeoClueSessionHandle session;
};

}  // namespace

class LocationManager::Impl {
 public:
  Impl() : tracker(std::make_shared<detail::SingleLocationRequestTracker>()) {}

  ~Impl() {
    tracker->CancelAll(LocationStatus::Cancelled, "LocationManager destroyed");
    StopContinuousSession();
  }

  void StopContinuousSession() {
    updating.store(false, std::memory_order_release);
    std::shared_ptr<ContinuousWorkerState> worker;
    {
      std::lock_guard<std::mutex> lock(continuous_mutex);
      worker = std::move(active_worker);
    }
    if (!worker) {
      return;
    }
    worker->cancelled.store(true, std::memory_order_release);
    GMainLoop* loop_to_quit = nullptr;
    {
      std::lock_guard<std::mutex> loop_lock(worker->loop_mutex);
      if (worker->loop) {
        loop_to_quit = g_main_loop_ref(worker->loop);
      }
    }
    if (loop_to_quit) {
      g_main_loop_quit(loop_to_quit);
      g_main_loop_unref(loop_to_quit);
    }
  }

  std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
  std::atomic<bool> updating{false};
  std::mutex continuous_mutex;
  std::shared_ptr<ContinuousWorkerState> active_worker;
};

LocationManager::LocationManager() : pimpl_(std::make_unique<Impl>()) {}

LocationManager::~LocationManager() {
  ShutdownEmitter();
  StopUpdating();
}

LocationManager& LocationManager::GetInstance() {
  static LocationManager instance;
  return instance;
}

bool LocationManager::IsSupported() {
  return IsGeoClueAvailableOnSystemBus();
}

bool LocationManager::IsGeocodingSupported() {
  return false;
}

bool LocationManager::IsLocationServiceEnabled() const {
  GError* err = nullptr;
  GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, &err);
  if (err) {
    g_error_free(err);
  }
  if (!conn) {
    return false;
  }
  GVariant* reply = g_dbus_connection_call_sync(
      conn, kGeoClueBusName, kGeoClueManagerPath, kDbusPropertiesIface, "Get",
      g_variant_new("(ss)", kGeoClueManagerIface, "AvailableAccuracyLevel"),
      G_VARIANT_TYPE("(v)"), G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, &err);
  if (err) {
    g_error_free(err);
  }
  g_object_unref(conn);
  if (!reply) {
    return false;
  }
  GVariant* boxed = nullptr;
  g_variant_get(reply, "(v)", &boxed);
  g_variant_unref(reply);
  bool enabled = false;
  if (boxed) {
    if (g_variant_is_of_type(boxed, G_VARIANT_TYPE_UINT32)) {
      enabled = g_variant_get_uint32(boxed) > 0;
    }
    g_variant_unref(boxed);
  }
  return enabled;
}

LocationRequestId LocationManager::RequestSingleLocation(
    const LocationOptions& options,
    std::function<void(const LocationQueryResult&)> callback) {
  if (!IsSupported()) {
    detail::OnceLocationCallback<LocationQueryResult> once(std::move(callback));
    LocationQueryResult res;
    res.status = LocationStatus::Unsupported;
    res.error_message = "GeoClue2 service is not available on this Linux system";
    once.Complete(std::move(res));
    return 0;
  }

  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto tracker = pimpl_->tracker;
  LocationRequestId req_id = tracker->Register(std::move(callback));

  struct SingleCtx {
    std::shared_ptr<detail::SingleLocationRequestTracker> tracker;
    LocationRequestId req_id = 0;
    std::shared_ptr<GeoClueSessionHandle> session = std::make_shared<GeoClueSessionHandle>();
    GMainContext* main_ctx = nullptr;
    GMainLoop* loop = nullptr;
    std::mutex loop_mutex;
  };
  auto ctx = std::make_shared<SingleCtx>();
  ctx->tracker = tracker;
  ctx->req_id = req_id;

  tracker->SetCancelHook(req_id, [ctx]() {
    GMainLoop* loop_to_quit = nullptr;
    {
      std::lock_guard<std::mutex> lock(ctx->loop_mutex);
      if (ctx->loop) {
        loop_to_quit = g_main_loop_ref(ctx->loop);
      }
    }
    if (loop_to_quit) {
      g_main_loop_quit(loop_to_quit);
      g_main_loop_unref(loop_to_quit);
    }
  });

  std::thread([ctx, sanitized]() {
    ctx->main_ctx = g_main_context_new();
    g_main_context_push_thread_default(ctx->main_ctx);
    {
      std::lock_guard<std::mutex> lock(ctx->loop_mutex);
      ctx->loop = g_main_loop_new(ctx->main_ctx, FALSE);
    }

    if (!ctx->tracker->IsPending(ctx->req_id)) {
      std::lock_guard<std::mutex> lock(ctx->loop_mutex);
      g_main_loop_unref(ctx->loop);
      ctx->loop = nullptr;
      g_main_context_pop_thread_default(ctx->main_ctx);
      g_main_context_unref(ctx->main_ctx);
      ctx->main_ctx = nullptr;
      return;
    }

    std::string err_msg;
    LocationStatus err_status = LocationStatus::Failed;
    if (!CreateAndStartGeoClueClient(sanitized, ctx->session, err_msg, err_status)) {
      ctx->session->StopAndRelease();
      LocationQueryResult res;
      res.status = err_status;
      res.error_message = err_msg;
      ctx->tracker->Complete(ctx->req_id, std::move(res));
    } else {
      auto* raw_ctx = new std::shared_ptr<SingleCtx>(ctx);
      ctx->session->signal_sub_id = g_dbus_connection_signal_subscribe(
          ctx->session->conn, kGeoClueBusName, kGeoClueClientIface, "LocationUpdated",
          ctx->session->client_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
          [](GDBusConnection* conn, const gchar*, const gchar*, const gchar*, const gchar*,
             GVariant* params, gpointer user_data) {
            auto* holder = static_cast<std::shared_ptr<SingleCtx>*>(user_data);
            if (!holder || !*holder || !params) {
              return;
            }
            const gchar* old_path = nullptr;
            const gchar* new_path = nullptr;
            if (!g_variant_is_of_type(params, G_VARIANT_TYPE("(oo)"))) {
              return;
            }
            g_variant_get(params, "(&o&o)", &old_path, &new_path);
            if (new_path && *new_path) {
              Location loc;
              if (ReadGeoClueLocation(conn, new_path, loc)) {
                LocationQueryResult res;
                res.status = LocationStatus::Ok;
                res.location = loc;
                (*holder)->tracker->Complete((*holder)->req_id, std::move(res));
                std::lock_guard<std::mutex> lock((*holder)->loop_mutex);
                if ((*holder)->loop) {
                  g_main_loop_quit((*holder)->loop);
                }
              }
            }
          },
          raw_ctx,
          [](gpointer user_data) { delete static_cast<std::shared_ptr<SingleCtx>*>(user_data); });

      GError* start_err = nullptr;
      GVariant* start_res = g_dbus_connection_call_sync(
          ctx->session->conn, kGeoClueBusName, ctx->session->client_path.c_str(),
          kGeoClueClientIface, "Start", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
          &start_err);
      if (start_err) {
        std::string msg = start_err->message ? start_err->message : "GeoClue2 Start failed";
        g_error_free(start_err);
        LocationQueryResult res;
        res.status = MapDbusError(msg);
        res.error_message = msg;
        ctx->tracker->Complete(ctx->req_id, std::move(res));
      } else {
        if (start_res) {
          g_variant_unref(start_res);
        }
        GSource* timeout_src =
            g_timeout_source_new(static_cast<guint>(std::min<int64_t>(sanitized.timeout_ms, 3600000)));
        auto* timeout_holder = new std::shared_ptr<SingleCtx>(ctx);
        g_source_set_callback(
            timeout_src,
            [](gpointer user_data) -> gboolean {
              auto* holder = static_cast<std::shared_ptr<SingleCtx>*>(user_data);
              if (holder && *holder) {
                (*holder)->tracker->Timeout((*holder)->req_id,
                                            "Single location request timed out");
                std::lock_guard<std::mutex> lock((*holder)->loop_mutex);
                if ((*holder)->loop) {
                  g_main_loop_quit((*holder)->loop);
                }
              }
              return G_SOURCE_REMOVE;
            },
            timeout_holder,
            [](gpointer user_data) { delete static_cast<std::shared_ptr<SingleCtx>*>(user_data); });
        g_source_attach(timeout_src, ctx->main_ctx);
        g_source_unref(timeout_src);

        if (ctx->tracker->IsPending(ctx->req_id)) {
          g_main_loop_run(ctx->loop);
        }
      }
      ctx->session->StopAndRelease();
    }

    {
      std::lock_guard<std::mutex> lock(ctx->loop_mutex);
      if (ctx->loop) {
        g_main_loop_unref(ctx->loop);
        ctx->loop = nullptr;
      }
    }
    g_main_context_pop_thread_default(ctx->main_ctx);
    g_main_context_unref(ctx->main_ctx);
    ctx->main_ctx = nullptr;
  }).detach();

  return req_id;
}

bool LocationManager::CancelSingleLocation(LocationRequestId request_id) {
  return pimpl_->tracker->Cancel(request_id, "Single location request cancelled");
}

bool LocationManager::IsSingleLocationPending(LocationRequestId request_id) const {
  return pimpl_->tracker->IsPending(request_id);
}

bool LocationManager::StartUpdating(const LocationOptions& options) {
  if (!IsSupported()) {
    EmitAsync<LocationFailedEvent>(LocationStatus::Unsupported,
                                   "GeoClue2 service is not available on this Linux system");
    return false;
  }

  StopUpdating();
  const LocationOptions sanitized = detail::SanitizeLocationOptions(options);
  auto worker = std::make_shared<ContinuousWorkerState>();
  {
    std::lock_guard<std::mutex> lock(pimpl_->continuous_mutex);
    pimpl_->active_worker = worker;
  }
  pimpl_->updating.store(true, std::memory_order_release);

  auto guarded_update = CreateGuardedCallback(
      std::function<void(const Location&)>([this, worker](const Location& loc) {
        if (!worker->cancelled.load(std::memory_order_acquire) &&
            pimpl_->updating.load(std::memory_order_acquire)) {
          EmitAsync<LocationUpdatedEvent>(loc);
        }
      }));
  auto guarded_failure = CreateGuardedCallback(
      std::function<void(LocationStatus, const std::string&)>(
          [this, worker](LocationStatus status, const std::string& msg) {
            if (!worker->cancelled.load(std::memory_order_acquire) &&
                pimpl_->updating.load(std::memory_order_acquire)) {
              EmitAsync<LocationFailedEvent>(status, msg);
            }
          }));

  std::thread([sanitized, worker, guarded_update, guarded_failure]() {
    GMainContext* main_ctx = g_main_context_new();
    g_main_context_push_thread_default(main_ctx);
    GMainLoop* loop = g_main_loop_new(main_ctx, FALSE);
    {
      std::lock_guard<std::mutex> lock(worker->loop_mutex);
      if (worker->cancelled.load(std::memory_order_acquire)) {
        g_main_loop_unref(loop);
        g_main_context_pop_thread_default(main_ctx);
        g_main_context_unref(main_ctx);
        return;
      }
      worker->loop = loop;
    }

    auto session_handle = std::shared_ptr<GeoClueSessionHandle>(worker, &worker->session);
    std::string err_msg;
    LocationStatus err_status = LocationStatus::Failed;
    if (worker->cancelled.load(std::memory_order_acquire)) {
      // Cancelled before D-Bus setup.
    } else if (!CreateAndStartGeoClueClient(sanitized, session_handle, err_msg, err_status)) {
      worker->session.StopAndRelease();
      if (!worker->cancelled.load(std::memory_order_acquire)) {
        guarded_failure(err_status, err_msg);
      }
    } else if (!worker->cancelled.load(std::memory_order_acquire)) {
      struct SubData {
        std::shared_ptr<ContinuousWorkerState> worker;
        std::function<void(const Location&)> on_update;
      };
      auto* sub_data = new SubData{worker, guarded_update};
      worker->session.signal_sub_id = g_dbus_connection_signal_subscribe(
          worker->session.conn, kGeoClueBusName, kGeoClueClientIface, "LocationUpdated",
          worker->session.client_path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
          [](GDBusConnection* conn, const gchar*, const gchar*, const gchar*, const gchar*,
             GVariant* params, gpointer user_data) {
            auto* data = static_cast<SubData*>(user_data);
            if (!data || data->worker->cancelled.load(std::memory_order_acquire) || !params ||
                !g_variant_is_of_type(params, G_VARIANT_TYPE("(oo)"))) {
              return;
            }
            const gchar* old_path = nullptr;
            const gchar* new_path = nullptr;
            g_variant_get(params, "(&o&o)", &old_path, &new_path);
            if (new_path && *new_path) {
              Location loc;
              if (ReadGeoClueLocation(conn, new_path, loc) && data->on_update) {
                data->on_update(loc);
              }
            }
          },
          sub_data, [](gpointer user_data) { delete static_cast<SubData*>(user_data); });

      if (!worker->cancelled.load(std::memory_order_acquire)) {
        GError* start_err = nullptr;
        GVariant* start_res = g_dbus_connection_call_sync(
            worker->session.conn, kGeoClueBusName, worker->session.client_path.c_str(),
            kGeoClueClientIface, "Start", nullptr, nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
            &start_err);
        if (start_err) {
          std::string msg = start_err->message ? start_err->message : "GeoClue2 Start failed";
          g_error_free(start_err);
          if (!worker->cancelled.load(std::memory_order_acquire)) {
            guarded_failure(MapDbusError(msg), msg);
          }
        } else {
          if (start_res) {
            g_variant_unref(start_res);
          }
          if (!worker->cancelled.load(std::memory_order_acquire)) {
            g_main_loop_run(loop);
          }
        }
      }
      worker->session.StopAndRelease();
    } else {
      worker->session.StopAndRelease();
    }

    {
      std::lock_guard<std::mutex> lock(worker->loop_mutex);
      worker->loop = nullptr;
    }
    g_main_loop_unref(loop);
    g_main_context_pop_thread_default(main_ctx);
    g_main_context_unref(main_ctx);
  }).detach();

  return true;
}

void LocationManager::StopUpdating() {
  pimpl_->StopContinuousSession();
}

bool LocationManager::IsUpdating() const {
  return pimpl_->updating.load(std::memory_order_acquire);
}

void LocationManager::ReverseGeocode(
    double /*latitude*/,
    double /*longitude*/,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Geocoding is not supported on Linux"));
}

void LocationManager::GeocodeAddress(
    const std::string& /*address*/,
    const std::string& /*locale*/,
    std::function<void(std::shared_ptr<GeocodeSession>)> callback) {
  detail::OnceLocationCallback<std::shared_ptr<GeocodeSession>> once(std::move(callback));
  once.Complete(detail::LocationInternalAccess::CreateGeocodeSession(
      LocationStatus::Unsupported, "Geocoding is not supported on Linux"));
}

void LocationManager::StartEventListening() {}

void LocationManager::StopEventListening() {}

}  // namespace nativeapi
