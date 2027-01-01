#include <iostream>
#include <limits>
#include "../src/platform/wasi/window_wasi.h"
#include "nativeapi.h"

#define CHECK(expr)                          \
  do {                                       \
    if (!(expr)) {                           \
      std::cerr << "Failed: " #expr << '\n'; \
      return 1;                              \
    }                                        \
  } while (0)

int main() {
  using namespace nativeapi;
  auto& host = wasi::Host();
  host.present = [](const wasi::WindowState&, size_t, bool) {};
  host.remove = [](WindowId) {};
  wasi::ResizeHost({800, 600});
  auto& manager = WindowManager::GetInstance();
  auto& app = Application::GetInstance();
  int created = 0, closed = 0, resized = 0, requests = 0;
  auto listener = manager.AddListener<WindowCreatedEvent>([&](auto&) { ++created; });
  Window main, panel;
  auto id = panel.GetId();
  CHECK(id && main.GetId() && main.GetId() != id);
  CHECK(!Window::IsKeyWindowSupported() && !Window::IsMainWindowSupported());
  CHECK(!main.IsKeyWindow() && !main.IsMainWindow() && !manager.GetKeyWindow() &&
        !manager.GetMainWindow());
  CHECK(!panel.IsVisible() && manager.GetAll().size() == 2 && !manager.GetCurrent() &&
        !manager.GetFocused());
  CHECK(app.GetAllWindows().size() == 2 && app.GetPrimaryWindow()->GetId() == main.GetId());
  auto token = panel.GetNativeObject();
  Window other(token);
  CHECK(other.GetId() == id && manager.Get(id) == manager.Get(id));
  other.SetTitle("Settings");
  CHECK(panel.GetTitle() == "Settings");
  main.SetAlwaysOnBottom(true);
  main.Maximize();
  main.Show();
  panel.AddListener<WindowResizedEvent>([&](auto&) { ++resized; });
  panel.SetBounds({10, 20, 300, 200});
  panel.SetSize({-1, 200}, false);
  panel.SetPosition({std::numeric_limits<double>::infinity(), 20});
  CHECK(resized == 1 && panel.GetSize().width == 300 && panel.GetPosition().x == 10);
  auto point = panel.ClientToScreen({2, 3});
  CHECK(point.x == 12 && point.y == 55 && panel.ScreenToClient(point).y == 3);
  panel.Center();
  CHECK(panel.GetPosition().x == 250 && panel.GetPosition().y == 200);
  panel.ShowInactive();
  CHECK(created == 2 && main.IsFocused() && manager.GetFocused() &&
        manager.GetFocused()->GetId() == main.GetId());
  panel.Show();
  CHECK(manager.GetCurrent()->GetId() == id && manager.GetFocused() &&
        manager.GetFocused()->GetId() == id && !main.IsFocused());
  CHECK(manager.GetWindowAtPoint({400, 300}, 0)->GetId() == id);
  CHECK(manager.GetWindowAtPoint({400, 300}, id)->GetId() == main.GetId());
  main.Focus();
  CHECK(main.IsFocused() && manager.GetWindowAtPoint({400, 300}, 0)->GetId() == id);
  panel.Focus();
  panel.SetFocusable(false);
  panel.Focus();
  CHECK(main.IsFocused() && !panel.IsFocusable());
  panel.SetFocusable(true);
  panel.Focus();
  panel.SetWindowControlButtonsVisible(false);
  CHECK(!panel.IsWindowControlButtonsVisible() && panel.IsClosable());
  panel.Maximize();
  panel.Minimize();
  CHECK(main.IsFocused() && panel.IsMinimized() && !panel.IsVisible());
  wasi::ResizeHost({900, 700});
  panel.Restore();
  CHECK(panel.IsFocused() && panel.IsMaximized() && panel.GetSize().width == 900);
  panel.Unmaximize();
  CHECK(panel.GetSize().width == 300);
  panel.Hide();
  panel.Show();
  CHECK(created == 2);
  std::shared_ptr<EventDecision> decision;
  other.AddListener<WindowCloseRequestedEvent>([&](const auto& event) {
    if (++requests == 1)
      event.GetRequest()->Cancel();
    else
      decision = event.GetRequest()->Defer();
  });
  panel.AddListener<WindowClosedEvent>([&](auto&) { ++closed; });
  CHECK(panel.Close() && requests == 1 && manager.Get(id));
  CHECK(panel.Close() && other.Close() && requests == 2 && decision && manager.Get(id));
  CHECK(decision->Accept() && closed == 1 && !manager.Get(id));
  CHECK(!panel.Close() && !other.GetNativeObject() && !Window(token).GetId());
  CHECK(main.IsFocused() && manager.GetAll().size() == 1);
  CHECK(main.Close() && !manager.GetCurrent() && !manager.GetFocused() && !app.GetPrimaryWindow());
  manager.RemoveListener(listener);
  CHECK(host.stack.empty());
  return 0;
}
