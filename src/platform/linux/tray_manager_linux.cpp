#include <gio/gio.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "../../foundation/log.h"
#include "../../tray_icon.h"
#include "../../tray_manager.h"

namespace nativeapi {

namespace {

struct TrayManagerHooks {
  std::mutex mutex;
  bool alive = false;
  std::function<std::shared_ptr<TrayIcon>(TrayIconId, std::shared_ptr<TrayIcon>)> register_fn;
  std::function<std::shared_ptr<TrayIcon>(TrayIconId)> unregister_fn;
};

TrayManagerHooks& Hooks() {
  static auto* hooks = new TrayManagerHooks();
  return *hooks;
}

}  // namespace

class TrayManager::Impl {
 public:
  Impl() {}
  ~Impl() {}
};

namespace detail {

void RegisterLinuxTrayIcon(TrayIconId id, std::shared_ptr<TrayIcon> tray) {
  if (id == IdAllocator::kInvalidId || !tray) {
    return;
  }
  (void)TrayManager::GetInstance();
  std::shared_ptr<TrayIcon> displaced;
  auto& hooks = Hooks();
  {
    std::lock_guard<std::mutex> lock(hooks.mutex);
    if (hooks.alive && hooks.register_fn) {
      displaced = hooks.register_fn(id, std::move(tray));
    }
  }
}

void UnregisterLinuxTrayIcon(TrayIconId id) {
  if (id == IdAllocator::kInvalidId) {
    return;
  }
  std::shared_ptr<TrayIcon> removed;
  auto& hooks = Hooks();
  {
    std::lock_guard<std::mutex> lock(hooks.mutex);
    if (hooks.alive && hooks.unregister_fn) {
      removed = hooks.unregister_fn(id);
    }
  }
}

}  // namespace detail

TrayManager::TrayManager() : pimpl_(std::make_unique<Impl>()), next_tray_id_(1) {
  auto& hooks = Hooks();
  std::lock_guard<std::mutex> lock(hooks.mutex);
  hooks.register_fn = [this](TrayIconId id, std::shared_ptr<TrayIcon> tray) {
    std::shared_ptr<TrayIcon> previous;
    std::lock_guard<std::mutex> tray_lock(mutex_);
    auto it = trays_.find(id);
    if (it != trays_.end()) {
      previous = std::move(it->second);
      it->second = std::move(tray);
    } else {
      trays_.emplace(id, std::move(tray));
    }
    return previous;
  };
  hooks.unregister_fn = [this](TrayIconId id) {
    std::shared_ptr<TrayIcon> removed;
    std::lock_guard<std::mutex> tray_lock(mutex_);
    auto it = trays_.find(id);
    if (it != trays_.end()) {
      removed = std::move(it->second);
      trays_.erase(it);
    }
    return removed;
  };
  hooks.alive = true;
}

TrayManager::~TrayManager() {
  auto& hooks = Hooks();
  {
    std::lock_guard<std::mutex> lock(hooks.mutex);
    hooks.alive = false;
    hooks.register_fn = nullptr;
    hooks.unregister_fn = nullptr;
  }
  std::unordered_map<TrayIconId, std::shared_ptr<TrayIcon>> doomed;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    doomed.swap(trays_);
  }
}

bool TrayManager::IsSupported() {
  // Cache the result: session bus availability does not change during runtime.
  static bool checked = false;
  static bool supported = false;
  if (!checked) {
    GError* error = nullptr;
    GDBusConnection* conn = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (conn) {
      g_object_unref(conn);
      supported = true;
    } else {
      NATIVEAPI_LOG_WARN("TrayManager",
                         "g_bus_get_sync failed: " << (error ? error->message : "unknown"));
    }
    g_clear_error(&error);
    checked = true;
  }
  return supported;
}

std::shared_ptr<TrayIcon> TrayManager::Get(TrayIconId id) {
  std::lock_guard<std::mutex> lock(mutex_);

  auto it = trays_.find(id);
  if (it != trays_.end()) {
    return it->second;
  }
  return nullptr;
}

std::vector<std::shared_ptr<TrayIcon>> TrayManager::GetAll() {
  std::lock_guard<std::mutex> lock(mutex_);

  std::vector<std::shared_ptr<TrayIcon>> trays;
  trays.reserve(trays_.size());
  for (const auto& pair : trays_) {
    trays.push_back(pair.second);
  }
  return trays;
}

}  // namespace nativeapi
