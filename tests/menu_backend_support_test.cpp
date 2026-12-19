#include <cstdlib>
#include <iostream>
#include <memory>
#include "nativeapi.h"
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#include "gtk_test_compat.h"
#endif

namespace {
bool Check(bool condition, const char* message) {
  if (!condition)
    std::cerr << message << '\n';
  return condition;
}
}  // namespace

int main(int argc, char** argv) {
  using namespace nativeapi;
  const auto invalid_backend = static_cast<MenuBackend>(100);
  bool ok = Check(!Menu::IsBackendSupported(invalid_backend),
                  "Invalid menu backend must not be reported as supported");

#if defined(__wasi__)
  (void)argc;
  (void)argv;
  ok &= Check(!Menu::IsBackendSupported(MenuBackend::Native),
              "WASI must report MenuBackend::Native unsupported");
  ok &= Check(!Menu::IsBackendSupported(MenuBackend::WinUI3),
              "WASI must report MenuBackend::WinUI3 unsupported");

  Menu menu;
  menu.AddItem(std::make_shared<MenuItem>("Item"));
  ok &= Check(menu.GetBackend() == MenuBackend::Native,
              "WASI menu backend getter must return default Native enum value");
  ok &= Check(!menu.SetBackend(MenuBackend::Native),
              "WASI must reject Menu::SetBackend(Native)");
  ok &= Check(!menu.SetBackend(MenuBackend::WinUI3),
              "WASI must reject Menu::SetBackend(WinUI3)");
  ok &= Check(!menu.SetBackend(invalid_backend),
              "WASI must reject invalid MenuBackend");
  ok &= Check(!menu.Open(PositioningStrategy::Absolute({10, 10})),
              "WASI Menu::Open must return false");
  ok &= Check(!menu.Close(), "WASI Menu::Close must return false");
#else
  ok &= Check(Menu::IsBackendSupported(MenuBackend::Native),
              "Desktop builds must report MenuBackend::Native supported");
#if !defined(_WIN32)
  ok &= Check(!Menu::IsBackendSupported(MenuBackend::WinUI3),
              "Non-Windows desktop builds must report MenuBackend::WinUI3 unsupported");
#endif

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
  if (!GtkTestInit(&argc, &argv))
    return ok ? 0 : 1;
#else
  (void)argc;
  (void)argv;
#endif

  Menu menu;
  const bool native_supported = Menu::IsBackendSupported(MenuBackend::Native);
  const bool winui3_supported = Menu::IsBackendSupported(MenuBackend::WinUI3);
  ok &= Check(menu.SetBackend(MenuBackend::Native) == native_supported,
              "Menu::SetBackend(Native) must match IsBackendSupported(Native)");
  ok &= Check(menu.GetBackend() == MenuBackend::Native,
              "Menu::GetBackend() must reflect Native after SetBackend(Native)");
  ok &= Check(menu.SetBackend(MenuBackend::WinUI3) == winui3_supported,
              "Menu::SetBackend(WinUI3) must match IsBackendSupported(WinUI3)");
  ok &= Check(!menu.SetBackend(invalid_backend),
              "Desktop builds must reject invalid MenuBackend");
#endif

  return ok ? 0 : 1;
}
