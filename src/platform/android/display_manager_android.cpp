#include "../../display_manager.h"


namespace nativeapi {

DisplayManager::DisplayManager() {}
DisplayManager::~DisplayManager() {}

bool DisplayManager::EnumerateNativeDisplays(std::vector<NativeDisplayInfo>& natives) {
  // Stub: a single default display.
  natives = {{"android_display_0", nullptr, true}};
  return true;
}

Point DisplayManager::GetCursorPosition() {
  return Point{0, 0};
}

void DisplayManager::StartEventListening() {}
void DisplayManager::StopEventListening() {}

}  // namespace nativeapi
