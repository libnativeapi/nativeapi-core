#include "background_task.h"

namespace nativeapi {

BackgroundTaskManager& BackgroundTaskManager::GetInstance() {
  static BackgroundTaskManager instance;
  return instance;
}

}  // namespace nativeapi
