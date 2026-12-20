#include "accessibility_manager.h"

namespace nativeapi {

AccessibilityManager& AccessibilityManager::GetInstance() {
  static AccessibilityManager instance;
  return instance;
}

}  // namespace nativeapi
