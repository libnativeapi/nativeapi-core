#pragma once

// Internal helpers shared by PermissionManager platform implementations and
// portable host unit tests. Never added to API_HEADERS or the public C ABI.

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

#include "foundation/dispatcher.h"
#include "permission_manager.h"

namespace nativeapi::detail {

struct PermissionBatchAccess {
  static std::shared_ptr<PermissionBatchResult> Create(
      std::vector<Permission> permissions,
      std::vector<PermissionStatus> statuses,
      std::string error_message = {});
};

// Schedules `fn` on the platform main thread via RunOnMainThread(). If the
// platform has no active main-thread dispatch mechanism (e.g. WASI without a
// custom dispatcher, or an uninitialized mobile host), invokes `fn` inline so
// completion callbacks still fire exactly once.
inline void DeliverPermissionCallbackOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  auto shared_fn = std::make_shared<std::function<void()>>(std::move(fn));
  auto fired = std::make_shared<std::atomic<bool>>(false);
  auto run_once = [shared_fn, fired]() {
    if (fired->exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto local = std::move(*shared_fn);
    if (local) {
      local();
    }
  };
  if (!RunOnMainThread(run_once)) {
    run_once();
  }
}

// Wraps a callback taking Args... so that even if a native delegate fires more
// than once, the underlying user callback is delivered at most once on the
// main thread and its captures are released immediately afterward.
template <typename... Args>
class OncePermissionCallback {
 public:
  OncePermissionCallback() = default;
  explicit OncePermissionCallback(std::function<void(Args...)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  void Complete(Args... args) const {
    if (!state_) {
      return;
    }
    if (state_->fired.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (!cb) {
      return;
    }
    DeliverPermissionCallbackOnMainThread(
        [cb = std::move(cb), tup = std::make_tuple(std::move(args)...)]() mutable {
          std::apply(cb, std::move(tup));
        });
  }

  bool HasFired() const {
    return !state_ || state_->fired.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(Args...)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> fired{false};
    std::function<void(Args...)> callback;
  };

  std::shared_ptr<State> state_;
};

// Portable Android permission mapping & status state machine.
struct AndroidPermissionSpec {
  // Primary runtime permissions required for full access on this API level.
  std::vector<std::string> permissions;
  // Optional secondary permission indicating partial ("Limited") access when
  // full permissions are not all granted (e.g. API 34+ READ_MEDIA_VISUAL_USER_SELECTED
  // or ACCESS_COARSE_LOCATION for LocationWhenInUse).
  std::string limited_permission;
  // True when this permission is granted implicitly on this API level (e.g.
  // PhotosAdd on API 29+ scoped storage).
  bool implicitly_granted = false;
  // True when Notifications on API < 33 uses NotificationManager.areNotificationsEnabled().
  bool use_notification_manager_check = false;
  // True when API 30+ requires foreground location before requesting background location.
  bool requires_foreground_location_first = false;
};

AndroidPermissionSpec MapAndroidPermission(Permission permission, int sdk_int);

bool IsAndroidSpecDeclaredInManifest(
    const AndroidPermissionSpec& spec,
    const std::unordered_set<std::string>& declared_permissions,
    bool manifest_available);

std::vector<std::string> FilterDeclaredAndroidPermissions(
    const std::vector<std::string>& permissions,
    const std::unordered_set<std::string>& declared_permissions,
    bool manifest_available);

PermissionStatus ResolveAndroidPermissionStatus(bool all_granted,
                                                bool limited_granted,
                                                bool any_rationale,
                                                bool any_previously_requested,
                                                bool manifest_declared = true);

// Portable OpenHarmony permission mapping & ATManager authResult resolution.
struct OhosPermissionSpec {
  std::vector<std::string> permissions;
  bool use_notification_kit = false;
};

OhosPermissionSpec MapOhosPermission(Permission permission);

// Maps OHOS requestPermissionsFromUser results for one logical Permission:
// auth_results[i] == 0 -> GRANTED, == 2 -> INVALID/ACL-restricted, otherwise denied.
// When auth_results[i] != 0 and has_dialog_shown && !dialog_shown[i], resolves
// precisely to PermissionStatus::PermanentlyDenied.
PermissionStatus ResolveOhosRequestStatus(const std::vector<int32_t>& auth_results,
                                          const std::vector<bool>& dialog_shown_results,
                                          bool has_dialog_shown);

// Portable Apple Info.plist required usage-description keys (any one key from
// each inner vector satisfies that group; all groups must be satisfied).
std::vector<std::vector<std::string>> RequiredAppleUsageDescriptionKeys(Permission permission,
                                                                        bool is_ios);

// Helper for building a PermissionBatchResult from a deduplicated status map.
std::shared_ptr<PermissionBatchResult> BuildBatchResultFromItems(
    const std::vector<PermissionRequestItem>& items,
    const std::function<PermissionStatus(Permission)>& lookup,
    std::string error_message = {});

}  // namespace nativeapi::detail
