#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

#include "../src/application.h"
#include "../src/audio_capturer.h"
#include "../src/capi/application_c.h"
#include "../src/capi/display_manager_c.h"
#include "../src/display_manager.h"
#include "../src/window.h"

int main() {
  using namespace nativeapi;

  // 1. DisplayManager::GetDisplayContaining / GetDisplayAtCursor
  auto& dm = DisplayManager::GetInstance();
  auto displays = dm.GetAll();
  if (!displays.empty()) {
    auto primary = dm.GetPrimary();
    assert(primary != nullptr);
    const Point pos = primary->GetPosition();
    const Size size = primary->GetSize();
    if (size.width > 1 && size.height > 1) {
      Point center{pos.x + size.width / 2.0, pos.y + size.height / 2.0};
      auto found = dm.GetDisplayContaining(center);
      assert(found != nullptr);
      assert(found->GetId() == primary->GetId());
    }
    auto nowhere = dm.GetDisplayContaining(Point{-1e9, -1e9});
    assert(nowhere == nullptr);

    auto at_cursor = dm.GetDisplayAtCursor();
    assert(at_cursor != nullptr);

    native_display_t c_disp = native_display_manager_get_display_at_cursor();
    assert(c_disp != NATIVE_INVALID_DISPLAY);
    native_display_free(c_disp);
  }

  // 2. Application::ResolveAppMetadata empty query + C ABI
  auto& app = Application::GetInstance();
  auto empty_meta = app.ResolveAppMetadata("");
  assert(empty_meta.identifier.empty());
  assert(empty_meta.name.empty());
  assert(empty_meta.icon == nullptr);

  native_application_metadata_t c_empty = native_application_resolve_app_metadata("");
  assert(c_empty.icon == NATIVE_INVALID_IMAGE);
  native_application_metadata_free(&c_empty);

  // 3. Running applications enumeration via both Application and AudioCapturer
  auto running = app.GetRunningApplications();
  for (const auto& entry : running) {
    assert(entry != nullptr);
    assert(entry->GetProcessId() > 0);
  }
  auto audio_running = AudioCapturer::GetRunningApplications();
  (void)audio_running;

  // 4. ResetIcon / SetIconImage(nullptr) safety
  (void)app.ResetIcon();
  (void)app.SetIconImage(nullptr);

  std::cout << "application_display_helpers_test passed" << std::endl;
  return 0;
}
