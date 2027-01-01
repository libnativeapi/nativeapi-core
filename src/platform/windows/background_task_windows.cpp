#include "../../background_task.h"

#include <windows.h>

#include <memory>
#include <string>
#include <utility>

#include "../../foundation/log.h"
#include "../shared/background_task_registry.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

struct WindowsLease {
  HANDLE handle = nullptr;
  POWER_REQUEST_TYPE request_type = PowerRequestExecutionRequired;
};

void ReleasePowerRequest(const WindowsLease& lease) {
  if (!lease.handle || lease.handle == INVALID_HANDLE_VALUE) {
    return;
  }
  PowerClearRequest(lease.handle, lease.request_type);
  CloseHandle(lease.handle);
}

}  // namespace

class BackgroundTaskManager::Impl {
 public:
  Impl() = default;

  ~Impl() {
    registry_.ClearAll([](const WindowsLease& lease) { ReleasePowerRequest(lease); });
  }

  static bool IsSupported() { return true; }

  BackgroundTaskId BeginTask(const std::string& reason, std::function<void()> on_expiration) {
    std::wstring wide_reason =
        StringToWString(reason.empty() ? "nativeapi.background_task" : reason);
    if (wide_reason.empty()) {
      wide_reason = L"nativeapi.background_task";
    }

    REASON_CONTEXT context{};
    context.Version = POWER_REQUEST_CONTEXT_VERSION;
    context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    context.Reason.SimpleReasonString = wide_reason.data();

    HANDLE request = PowerCreateRequest(&context);
    if (!request || request == INVALID_HANDLE_VALUE) {
      NATIVEAPI_LOG_WARN("BackgroundTask",
                         "PowerCreateRequest failed, err=" << GetLastError());
      return 0;
    }

    POWER_REQUEST_TYPE active_type = PowerRequestExecutionRequired;
    if (!PowerSetRequest(request, PowerRequestExecutionRequired)) {
      // Fallback for older Windows environments where PowerRequestExecutionRequired
      // is unavailable.
      if (!PowerSetRequest(request, PowerRequestSystemRequired)) {
        NATIVEAPI_LOG_WARN("BackgroundTask",
                           "PowerSetRequest failed, err=" << GetLastError());
        CloseHandle(request);
        return 0;
      }
      active_type = PowerRequestSystemRequired;
    }

    WindowsLease lease;
    lease.handle = request;
    lease.request_type = active_type;
    return registry_.Insert(lease, std::move(on_expiration));
  }

  bool EndTask(BackgroundTaskId task_id) {
    return registry_.End(task_id, [](const WindowsLease& lease) { ReleasePowerRequest(lease); });
  }

  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const {
    return registry_.Contains(task_id) ? -1 : 0;
  }

 private:
  detail::BackgroundTaskRegistry<WindowsLease> registry_;
};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return Impl::IsSupported();
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string& reason,
                                                  std::function<void()> on_expiration) {
  return pimpl_->BeginTask(reason, std::move(on_expiration));
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId task_id) {
  return pimpl_->EndTask(task_id);
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId task_id) const {
  return pimpl_->GetRemainingTimeMs(task_id);
}

}  // namespace nativeapi
