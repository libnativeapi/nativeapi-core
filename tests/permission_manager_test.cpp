#include "../src/capi/permission_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"
#include "../src/permission_manager.h"
#include "../src/permission_manager_internal.h"

#include <atomic>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {

using namespace nativeapi;

int g_checks = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

class FakeMainThread {
 public:
  FakeMainThread() : main_id_(std::this_thread::get_id()) {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(mutex_);
          queue_.push_back(std::move(fn));
          return true;
        },
        [this]() { return std::this_thread::get_id() == main_id_; });
  }

  ~FakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  size_t Drain() {
    size_t ran = 0;
    while (true) {
      std::deque<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
          break;
        }
        batch.swap(queue_);
      }
      for (auto& fn : batch) {
        if (fn) {
          fn();
          ++ran;
        }
      }
    }
    return ran;
  }

  size_t Pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

void TestIdTypeTagSlot45() {
  static_assert(IdTypeTag<PermissionBatchResult>::value == 45,
                "PermissionBatchResult IdTypeTag must be slot 45");
  Check(IdTypeTag<PermissionBatchResult>::value == 45u,
        "IdTypeTag<PermissionBatchResult> equals 45");

  auto batch = detail::PermissionBatchAccess::Create({Permission::Camera},
                                                     {PermissionStatus::Granted}, {});
  const HandleValue h = HandleTable::GetInstance().Insert(batch);
  Check(h != kInvalidHandle, "PermissionBatchResult inserts into HandleTable");
  Check(HandleTable::GetInstance().GetTypeTag(h) == 45u,
        "HandleTable records tag 45 for PermissionBatchResult");
  auto resolved = HandleTable::GetInstance().Resolve<PermissionBatchResult>(h);
  Check(resolved != nullptr && resolved->IsAllGranted(),
        "HandleTable resolves PermissionBatchResult cleanly");
  Check(HandleTable::GetInstance().Release(h), "HandleTable releases PermissionBatchResult");
}

void TestBatchResultSemantics() {
  // Empty batch
  auto empty = detail::PermissionBatchAccess::Create({}, {}, {});
  Check(empty->GetPermissions().empty(), "empty batch has no permissions");
  Check(empty->GetStatuses().empty(), "empty batch has no statuses");
  Check(empty->IsAllGranted(), "empty batch without error reports IsAllGranted == true");
  Check(empty->GetStatusFor(Permission::Camera) == PermissionStatus::NotDetermined,
        "absent permission returns NotDetermined");
  Check(empty->GetErrorMessage().empty(), "empty batch has empty error message");

  // All granted
  auto all_ok = detail::PermissionBatchAccess::Create(
      {Permission::Camera, Permission::Microphone},
      {PermissionStatus::Granted, PermissionStatus::Granted}, {});
  Check(all_ok->GetPermissions().size() == 2, "two permissions preserved");
  Check(all_ok->GetStatuses().size() == 2, "two statuses preserved");
  Check(all_ok->GetStatusFor(Permission::Camera) == PermissionStatus::Granted,
        "camera status lookup");
  Check(all_ok->GetStatusFor(Permission::Microphone) == PermissionStatus::Granted,
        "microphone status lookup");
  Check(all_ok->IsAllGranted(), "all granted batch reports true");

  // Limited is NOT full Granted
  auto limited = detail::PermissionBatchAccess::Create(
      {Permission::PhotosRead, Permission::Camera},
      {PermissionStatus::Limited, PermissionStatus::Granted}, {});
  Check(!limited->IsAllGranted(), "Limited status makes IsAllGranted == false");
  Check(limited->GetStatusFor(Permission::PhotosRead) == PermissionStatus::Limited,
        "limited status preserved");

  // Error message makes IsAllGranted == false even if statuses are empty
  auto with_error = detail::PermissionBatchAccess::Create({}, {}, "runtime error");
  Check(!with_error->IsAllGranted(), "batch with error_message reports IsAllGranted == false");
  Check(with_error->GetErrorMessage() == "runtime error", "error message preserved");

  // Duplicate items preserve request order and length
  std::vector<PermissionRequestItem> dup_items = {
      {Permission::Camera},
      {Permission::Microphone},
      {Permission::Camera},
  };
  auto built = detail::BuildBatchResultFromItems(dup_items, [](Permission p) {
    return p == Permission::Camera ? PermissionStatus::Granted : PermissionStatus::Denied;
  });
  Check(built->GetPermissions().size() == 3, "duplicate items preserve length");
  Check(built->GetStatuses() == std::vector<PermissionStatus>(
                                    {PermissionStatus::Granted, PermissionStatus::Denied,
                                     PermissionStatus::Granted}),
        "duplicate items preserve aligned statuses");
}

void TestOnceCallbackAndMainThreadDelivery() {
  FakeMainThread fake_main;
  std::atomic<int> count{0};
  std::thread::id delivered_thread;
  int delivered_val = 0;

  detail::OncePermissionCallback<int> once([&](int val) {
    ++count;
    delivered_thread = std::this_thread::get_id();
    delivered_val = val;
  });

  // Calling Complete twice from a background thread must only queue/fire once.
  std::thread worker([&]() {
    once.Complete(42);
    once.Complete(99);
  });
  worker.join();

  Check(count.load() == 0, "callback did not run synchronously on worker thread");
  Check(fake_main.Pending() == 1, "exactly one main-thread task queued");
  Check(fake_main.Drain() == 1, "drained one task");
  Check(count.load() == 1, "callback invoked exactly once");
  Check(delivered_val == 42, "first payload preserved");
  Check(delivered_thread == std::this_thread::get_id(), "callback ran on main thread");
}

void TestAndroidMappingAndStateMachine() {
  // SDK 34 PhotosRead -> READ_MEDIA_IMAGES + READ_MEDIA_VIDEO + visual user selected limited
  auto photos34 = detail::MapAndroidPermission(Permission::PhotosRead, 34);
  Check(photos34.permissions.size() == 2 &&
            photos34.permissions[0] == "android.permission.READ_MEDIA_IMAGES" &&
            photos34.permissions[1] == "android.permission.READ_MEDIA_VIDEO" &&
            photos34.limited_permission == "android.permission.READ_MEDIA_VISUAL_USER_SELECTED",
        "Android API 34 PhotosRead mapping");

  // SDK 32 PhotosRead -> READ_EXTERNAL_STORAGE
  auto photos32 = detail::MapAndroidPermission(Permission::PhotosRead, 32);
  Check(photos32.permissions == std::vector<std::string>({"android.permission.READ_EXTERNAL_STORAGE"}) &&
            photos32.limited_permission.empty(),
        "Android API 32 PhotosRead fallback");

  // SDK 33 AudioMediaRead -> READ_MEDIA_AUDIO
  auto audio33 = detail::MapAndroidPermission(Permission::AudioMediaRead, 33);
  Check(audio33.permissions == std::vector<std::string>({"android.permission.READ_MEDIA_AUDIO"}),
        "Android API 33 AudioMediaRead mapping");

  // SDK 33 vs 32 Notifications
  auto notif33 = detail::MapAndroidPermission(Permission::Notifications, 33);
  Check(notif33.permissions == std::vector<std::string>({"android.permission.POST_NOTIFICATIONS"}) &&
            !notif33.use_notification_manager_check,
        "Android API 33 Notifications mapping");
  auto notif32 = detail::MapAndroidPermission(Permission::Notifications, 32);
  Check(notif32.use_notification_manager_check && notif32.permissions.empty(),
        "Android API <33 Notifications uses NotificationManager check");

  // SDK 31 Bluetooth -> BLUETOOTH_SCAN + BLUETOOTH_CONNECT
  auto bt31 = detail::MapAndroidPermission(Permission::Bluetooth, 31);
  Check(bt31.permissions.size() == 2 &&
            bt31.permissions[0] == "android.permission.BLUETOOTH_SCAN" &&
            bt31.permissions[1] == "android.permission.BLUETOOTH_CONNECT",
        "Android API 31+ Bluetooth mapping");

  // SDK 30+ LocationAlways requires foreground location first
  auto loc30 = detail::MapAndroidPermission(Permission::LocationAlways, 30);
  Check(loc30.requires_foreground_location_first &&
            loc30.permissions ==
                std::vector<std::string>({"android.permission.ACCESS_BACKGROUND_LOCATION"}),
        "Android API 30+ LocationAlways two-step prerequisite");

  // SDK >= 29 Sensors maps to BODY_SENSORS + ACTIVITY_RECOGNITION
  auto sensors29 = detail::MapAndroidPermission(Permission::Sensors, 29);
  Check(sensors29.permissions ==
            std::vector<std::string>({"android.permission.BODY_SENSORS",
                                      "android.permission.ACTIVITY_RECOGNITION"}),
        "Android API 29 Sensors mapping includes BODY_SENSORS and ACTIVITY_RECOGNITION");
  auto sensors34 = detail::MapAndroidPermission(Permission::Sensors, 34);
  Check(sensors34.permissions ==
            std::vector<std::string>({"android.permission.BODY_SENSORS",
                                      "android.permission.ACTIVITY_RECOGNITION"}),
        "Android API 34 Sensors mapping includes BODY_SENSORS and ACTIVITY_RECOGNITION");

  // SDK < 29 Sensors preserves previous BODY_SENSORS-only mapping
  auto sensors28 = detail::MapAndroidPermission(Permission::Sensors, 28);
  Check(sensors28.permissions == std::vector<std::string>({"android.permission.BODY_SENSORS"}),
        "Android API <29 Sensors mapping preserves BODY_SENSORS only");

  // Manifest filtering for Sensors on API >= 29:
  // - Host declares only ACTIVITY_RECOGNITION (step counter/detector)
  const std::unordered_set<std::string> only_activity = {
      "android.permission.ACTIVITY_RECOGNITION",
  };
  Check(detail::IsAndroidSpecDeclaredInManifest(sensors29, only_activity, true),
        "Android Sensors declared when only ACTIVITY_RECOGNITION is in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, only_activity, true) ==
            std::vector<std::string>({"android.permission.ACTIVITY_RECOGNITION"}),
        "Android Sensors filtering keeps only ACTIVITY_RECOGNITION when declared alone");

  // - Host declares only BODY_SENSORS
  const std::unordered_set<std::string> only_body = {
      "android.permission.BODY_SENSORS",
  };
  Check(detail::IsAndroidSpecDeclaredInManifest(sensors29, only_body, true),
        "Android Sensors declared when only BODY_SENSORS is in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, only_body, true) ==
            std::vector<std::string>({"android.permission.BODY_SENSORS"}),
        "Android Sensors filtering keeps only BODY_SENSORS when declared alone");

  // - Host declares both BODY_SENSORS and ACTIVITY_RECOGNITION
  const std::unordered_set<std::string> both_sensors = {
      "android.permission.BODY_SENSORS",
      "android.permission.ACTIVITY_RECOGNITION",
  };
  Check(detail::IsAndroidSpecDeclaredInManifest(sensors29, both_sensors, true),
        "Android Sensors declared when both permissions are in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, both_sensors, true) ==
            std::vector<std::string>({"android.permission.BODY_SENSORS",
                                      "android.permission.ACTIVITY_RECOGNITION"}),
        "Android Sensors filtering keeps both permissions when both are declared");

  // - Host declares neither sensor permission (e.g. only CAMERA)
  const std::unordered_set<std::string> neither_sensor = {
      "android.permission.CAMERA",
  };
  Check(!detail::IsAndroidSpecDeclaredInManifest(sensors29, neither_sensor, true),
        "Android Sensors not declared when neither permission is in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, neither_sensor, true)
            .empty(),
        "Android Sensors filtering returns empty when neither permission is declared");

  // - Known empty manifest (manifest_available=true, declared_permissions={})
  //   must treat permissions as undeclared and filter to empty (never fall back).
  const std::unordered_set<std::string> known_empty = {};
  Check(!detail::IsAndroidSpecDeclaredInManifest(sensors29, known_empty, true),
        "Android Sensors not declared when manifest is available and empty");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, known_empty, true)
            .empty(),
        "Android Sensors filtering returns empty when manifest is available and empty");
  auto camera34 = detail::MapAndroidPermission(Permission::Camera, 34);
  Check(!detail::IsAndroidSpecDeclaredInManifest(camera34, known_empty, true),
        "Android Camera not declared when manifest is available and empty");
  Check(detail::FilterDeclaredAndroidPermissions(camera34.permissions, known_empty, true)
            .empty(),
        "Android Camera filtering returns empty when manifest is available and empty");

  // - Manifest unavailable (unknown) falls back to full mapped permissions
  Check(detail::IsAndroidSpecDeclaredInManifest(sensors29, {}, false),
        "Android Sensors assumes declared when manifest is unavailable");
  Check(detail::FilterDeclaredAndroidPermissions(sensors29.permissions, {}, false) ==
            sensors29.permissions,
        "Android Sensors filtering falls back to all mapped permissions when manifest unavailable");

  // - Limited-permission-only manifest (API 34 PhotosRead with only
  //   READ_MEDIA_VISUAL_USER_SELECTED): spec is declared via limited_permission,
  //   primary active permissions filter to empty, and empty active permissions
  //   must not accidentally resolve to Granted.
  const std::unordered_set<std::string> only_visual_selected = {
      "android.permission.READ_MEDIA_VISUAL_USER_SELECTED",
  };
  Check(detail::IsAndroidSpecDeclaredInManifest(photos34, only_visual_selected, true),
        "Android API 34 PhotosRead declared when only limited_permission is in manifest");
  const auto photos34_active =
      detail::FilterDeclaredAndroidPermissions(photos34.permissions, only_visual_selected, true);
  Check(photos34_active.empty(),
        "Android API 34 PhotosRead primary active permissions empty when only limited_permission "
        "is declared");
  Check(detail::ResolveAndroidPermissionStatus(!photos34_active.empty(), false, false, false,
                                               true) == PermissionStatus::NotDetermined,
        "Android empty active permissions with limited not granted does not accidentally grant");
  Check(detail::ResolveAndroidPermissionStatus(!photos34_active.empty(), true, false, false,
                                               true) == PermissionStatus::Limited,
        "Android empty active permissions with limited granted resolves to Limited");

  // - Older SDK (< 29) with only ACTIVITY_RECOGNITION in manifest is not declared
  Check(!detail::IsAndroidSpecDeclaredInManifest(sensors28, only_activity, true),
        "Android API <29 Sensors not declared when only ACTIVITY_RECOGNITION is in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors28.permissions, only_activity, true)
            .empty(),
        "Android API <29 Sensors filtering excludes undeclared BODY_SENSORS");
  Check(detail::IsAndroidSpecDeclaredInManifest(sensors28, only_body, true),
        "Android API <29 Sensors declared when BODY_SENSORS is in manifest");
  Check(detail::FilterDeclaredAndroidPermissions(sensors28.permissions, only_body, true) ==
            std::vector<std::string>({"android.permission.BODY_SENSORS"}),
        "Android API <29 Sensors filtering keeps BODY_SENSORS when declared");

  // State machine transitions:
  // 1. First query: !requested && !rationale -> NotDetermined
  Check(detail::ResolveAndroidPermissionStatus(false, false, false, false, true) ==
            PermissionStatus::NotDetermined,
        "Android first query -> NotDetermined");
  // 2. First denial: requested && rationale -> Denied
  Check(detail::ResolveAndroidPermissionStatus(false, false, true, true, true) ==
            PermissionStatus::Denied,
        "Android first denial with rationale -> Denied");
  // 3. Second denial / Don't ask again: requested && !rationale -> PermanentlyDenied
  Check(detail::ResolveAndroidPermissionStatus(false, false, false, true, true) ==
            PermissionStatus::PermanentlyDenied,
        "Android post-denial without rationale -> PermanentlyDenied");
  // 4. API 34 partial photos -> Limited
  Check(detail::ResolveAndroidPermissionStatus(false, true, false, true, true) ==
            PermissionStatus::Limited,
        "Android partial visual selection -> Limited");
  // 5. Missing manifest declaration -> Restricted
  Check(detail::ResolveAndroidPermissionStatus(false, false, false, false, false) ==
            PermissionStatus::Restricted,
        "Android undeclared manifest permission -> Restricted");
  // 6. All granted -> Granted
  Check(detail::ResolveAndroidPermissionStatus(true, false, false, true, true) ==
            PermissionStatus::Granted,
        "Android all granted -> Granted");
}

void TestOhosMappingAndStatusResolution() {
  auto pasteboard = detail::MapOhosPermission(Permission::PasteboardRead);
  Check(pasteboard.permissions == std::vector<std::string>({"ohos.permission.READ_PASTEBOARD"}),
        "OHOS PasteboardRead maps to READ_PASTEBOARD");

  auto notif = detail::MapOhosPermission(Permission::Notifications);
  Check(notif.use_notification_kit && notif.permissions.empty(),
        "OHOS Notifications routes to NotificationKit");

  Check(detail::ResolveOhosRequestStatus({0}, {true}, true) == PermissionStatus::Granted,
        "OHOS authResult 0 -> Granted");
  Check(detail::ResolveOhosRequestStatus({-1}, {true}, true) == PermissionStatus::Denied,
        "OHOS authResult -1 with dialogShown=true -> Denied");
  Check(detail::ResolveOhosRequestStatus({-1}, {false}, true) ==
            PermissionStatus::PermanentlyDenied,
        "OHOS authResult -1 with dialogShown=false -> PermanentlyDenied");
  Check(detail::ResolveOhosRequestStatus({2}, {false}, true) == PermissionStatus::Restricted,
        "OHOS authResult 2 (INVALID/ACL) -> Restricted");
}

void TestAppleInfoPlistGuardKeys() {
  auto cam_ios = detail::RequiredAppleUsageDescriptionKeys(Permission::Camera, true);
  Check(cam_ios.size() == 1 && cam_ios[0][0] == "NSCameraUsageDescription",
        "iOS Camera requires NSCameraUsageDescription");

  auto always_ios = detail::RequiredAppleUsageDescriptionKeys(Permission::LocationAlways, true);
  Check(always_ios.size() == 2, "iOS LocationAlways requires both WhenInUse and AlwaysAndWhenInUse");

  auto photos_add = detail::RequiredAppleUsageDescriptionKeys(Permission::PhotosAdd, true);
  Check(photos_add.size() == 1 && photos_add[0].size() == 2,
        "iOS PhotosAdd accepts AddUsageDescription or PhotoLibraryUsageDescription");
}

void TestHostPlatformBehaviorAndCAbi() {
  FakeMainThread fake_main;
  auto& pm = PermissionManager::GetInstance();

#if defined(__APPLE__) || defined(_WIN32)
  Check(PermissionManager::IsSupported(), "IsSupported() is true on macOS/Windows");
  Check(native_permission_manager_is_supported(), "C ABI is_supported matches C++");
  Check(PermissionManager::IsPermissionSupported(Permission::Camera),
        "Camera permission supported on macOS/Windows");
#else
  Check(!PermissionManager::IsSupported(), "IsSupported() is false on Linux/WASI");
  Check(!native_permission_manager_is_supported(), "C ABI is_supported is false on Linux/WASI");
#endif

  Check(!PermissionManager::IsPermissionSupported(Permission::Unknown),
        "Unknown permission is never supported");
  Check(!pm.IsRationaleRecommended(Permission::Camera),
        "IsRationaleRecommended is false on non-Android hosts");

  // Requesting Unknown must never block, must run callback asynchronously on main thread once.
  int single_calls = 0;
  PermissionResult single_res;
  pm.Request(Permission::Unknown, [&](const PermissionResult& res) {
    ++single_calls;
    single_res = res;
  });
  Check(single_calls == 0, "Request does not invoke callback synchronously on caller stack");
  Check(fake_main.Drain() >= 1, "Request queued callback on main thread");
  Check(single_calls == 1, "Request callback fired exactly once");
  Check(single_res.permission == Permission::Unknown, "Request result echoes permission");
  Check(single_res.status == PermissionStatus::Restricted ||
            single_res.status == PermissionStatus::NotDetermined,
        "Unknown permission yields Restricted or NotDetermined");

#if defined(__APPLE__)
  // Unbundled macOS test executable lacks Info.plist keys: TCC guard must return
  // Restricted cleanly without triggering SIGABRT or presenting system prompts!
  Check(pm.GetStatus(Permission::Camera) == PermissionStatus::Restricted,
        "Unbundled macOS test returns Restricted for Camera without Info.plist key");
  Check(pm.GetStatus(Permission::Notifications) == PermissionStatus::Restricted,
        "Unbundled macOS test returns Restricted for Notifications without .app bundle");

  int batch_calls = 0;
  std::shared_ptr<PermissionBatchResult> batch_res;
  pm.RequestMultiple({{Permission::Camera}, {Permission::Contacts}, {Permission::Notifications}},
                     [&](std::shared_ptr<PermissionBatchResult> batch) {
                       ++batch_calls;
                       batch_res = std::move(batch);
                     });
  Check(batch_calls == 0, "RequestMultiple is non-blocking");
  Check(fake_main.Drain() >= 1, "RequestMultiple drained callbacks on main thread");
  Check(batch_calls == 1 && batch_res != nullptr, "RequestMultiple fired once with valid batch");
  Check(batch_res->GetPermissions().size() == 3, "Batch contains all 3 items");
  Check(batch_res->GetStatusFor(Permission::Camera) == PermissionStatus::Restricted,
        "Batch Camera safely guarded as Restricted");
  Check(batch_res->GetStatusFor(Permission::Contacts) == PermissionStatus::Restricted,
        "Batch Contacts safely guarded as Restricted");
  Check(batch_res->GetStatusFor(Permission::Notifications) == PermissionStatus::Restricted,
        "Batch Notifications safely guarded as Restricted");
  Check(!batch_res->IsAllGranted(), "Restricted batch is not all granted");
#endif

  // Empty RequestMultiple completes asynchronously with empty granted batch.
  int empty_calls = 0;
  std::shared_ptr<PermissionBatchResult> empty_batch;
  pm.RequestMultiple({}, [&](std::shared_ptr<PermissionBatchResult> batch) {
    ++empty_calls;
    empty_batch = std::move(batch);
  });
  Check(empty_calls == 0, "Empty RequestMultiple is asynchronous");
  fake_main.Drain();
  Check(empty_calls == 1 && empty_batch != nullptr && empty_batch->IsAllGranted(),
        "Empty RequestMultiple completes once with empty granted batch");

  // Exercise C ABI RequestMultiple with empty list and release callback user_data.
  struct CState {
    int calls = 0;
    int released = 0;
    bool all_granted = false;
  } cstate;
  native_permission_manager_request_multiple(
      nullptr, 0,
      [](native_permission_batch_result_t batch_handle, native_event_delivery_t delivery,
         void* ud) {
        auto* st = static_cast<CState*>(ud);
        ++st->calls;
        st->all_granted = native_permission_batch_result_is_all_granted(batch_handle);
        native_event_delivery_complete(delivery, false);
      },
      &cstate,
      [](void* ud) { ++static_cast<CState*>(ud)->released; });
  fake_main.Drain();
  Check(cstate.calls == 1 && cstate.all_granted, "C ABI request_multiple callback succeeded");
  Check(cstate.released == 1, "C ABI request_multiple released user_data exactly once");
}

}  // namespace

int main() {
  TestIdTypeTagSlot45();
  TestBatchResultSemantics();
  TestOnceCallbackAndMainThreadDelivery();
  TestAndroidMappingAndStateMachine();
  TestOhosMappingAndStatusResolution();
  TestAppleInfoPlistGuardKeys();
  TestHostPlatformBehaviorAndCAbi();
  std::cout << "permission_manager_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
