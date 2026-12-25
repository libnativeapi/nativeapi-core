// Shared unsupported-platform BackgroundTaskManager stub implementation.
#include "../../../background_task.h"

namespace nativeapi {

class BackgroundTaskManager::Impl {};

BackgroundTaskManager::BackgroundTaskManager() : pimpl_(std::make_unique<Impl>()) {}

BackgroundTaskManager::~BackgroundTaskManager() = default;

bool BackgroundTaskManager::IsSupported() {
  return false;
}

BackgroundTaskId BackgroundTaskManager::BeginTask(const std::string&, std::function<void()>) {
  return 0;
}

bool BackgroundTaskManager::EndTask(BackgroundTaskId) {
  return false;
}

int64_t BackgroundTaskManager::GetRemainingTimeMs(BackgroundTaskId) const {
  return 0;
}

}  // namespace nativeapi
