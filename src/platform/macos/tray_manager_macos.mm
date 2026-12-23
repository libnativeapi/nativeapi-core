#include <atomic>
#include <cstring>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>

#include "../../menu.h"
#include "../../tray_icon.h"
#include "../../tray_manager.h"

// Import Cocoa headers
#import <Cocoa/Cocoa.h>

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

void RegisterMacOSTrayIcon(TrayIconId id, std::shared_ptr<TrayIcon> tray) {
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

void UnregisterMacOSTrayIcon(TrayIconId id) {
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

  // First, hide all tray icons to prevent further UI interactions
  for (auto& pair : doomed) {
    auto& tray = pair.second;
    if (tray) {
      try {
        tray->SetVisible(false);
      } catch (...) {
        // Ignore exceptions during cleanup
      }
    }
  }

  // Then, clean up all tray icon menu references to prevent circular references
  for (auto& pair : doomed) {
    auto& tray = pair.second;
    if (tray) {
      try {
        tray->SetContextMenu(nullptr);
      } catch (...) {
        // Ignore exceptions during cleanup
      }
    }
  }
}

bool TrayManager::IsSupported() {
  return true;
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
