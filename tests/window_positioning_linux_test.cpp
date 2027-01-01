#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include <gtk/gtk.h>

#include "../src/display_manager.h"
#include "../src/platform/linux/gtk_compat_linux.h"
#include "../src/window.h"

using namespace nativeapi;

#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      fprintf(stderr, "Failure at %d: %s\n", __LINE__, #cond); \
      return 1;                                                \
    }                                                          \
  } while (0)

static void PumpMainLoop(int iterations = 25) {
  GMainContext* ctx = g_main_context_default();
  for (int i = 0; i < iterations; ++i) {
    while (g_main_context_pending(ctx)) {
      g_main_context_iteration(ctx, FALSE);
    }
    g_usleep(10000);
  }
}

int main() {
  if (!linux_gtk::InitCheck()) {
    // Headless environment without DISPLAY/WAYLAND_DISPLAY: verify session env heuristic
    // without failing CI.
    (void)Window::IsPositioningSupported();
    return 77;
  }

  auto primary = DisplayManager::GetInstance().GetPrimary();
  if (primary) {
    const Size size = primary->GetSize();
    const Rectangle wa = primary->GetWorkArea();
    CHECK(wa.width > 0 && wa.height > 0);
    CHECK(wa.width <= size.width + 1.0 && wa.height <= size.height + 1.0);
  }

  if (!Window::IsPositioningSupported()) {
    // Native Wayland session: positioning is unsupported by protocol.
    return 0;
  }

  auto window = std::make_shared<Window>();
  window->SetSize({240, 160}, false);

  // 1. Pre-show SetPosition must be persisted before and across initial map.
  const Point initial_pos{140, 160};
  window->SetPosition(initial_pos);
  CHECK(std::fabs(window->GetPosition().x - initial_pos.x) < 1.0);
  CHECK(std::fabs(window->GetPosition().y - initial_pos.y) < 1.0);

  window->Show();
  PumpMainLoop(30);
  const Point after_show = window->GetPosition();
  CHECK(std::fabs(after_show.x - initial_pos.x) <= 40.0);
  CHECK(std::fabs(after_show.y - initial_pos.y) <= 80.0);

  // 2. Hide -> Show round-trip must preserve the last live position.
  window->Hide();
  PumpMainLoop(15);
  const Point while_hidden = window->GetPosition();
  CHECK(std::fabs(while_hidden.x - after_show.x) <= 2.0);
  CHECK(std::fabs(while_hidden.y - after_show.y) <= 2.0);

  window->Show();
  PumpMainLoop(30);
  const Point after_reshow = window->GetPosition();
  CHECK(std::fabs(after_reshow.x - after_show.x) <= 40.0);
  CHECK(std::fabs(after_reshow.y - after_show.y) <= 80.0);

  // 3. SetPosition while hidden must take effect on next Show.
  window->Hide();
  PumpMainLoop(15);
  const Point moved_pos{220, 210};
  window->SetPosition(moved_pos);
  CHECK(std::fabs(window->GetPosition().x - moved_pos.x) < 1.0);
  CHECK(std::fabs(window->GetPosition().y - moved_pos.y) < 1.0);
  window->Show();
  PumpMainLoop(30);
  const Point after_move_show = window->GetPosition();
  CHECK(std::fabs(after_move_show.x - moved_pos.x) <= 40.0);
  CHECK(std::fabs(after_move_show.y - moved_pos.y) <= 80.0);

  window->Close();
  PumpMainLoop(10);
  return 0;
}
