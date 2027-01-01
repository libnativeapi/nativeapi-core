#include <cstdio>
#include <memory>

#include "../src/capi/window_c.h"
#include "../src/foundation/color.h"
#include "../src/image.h"
#include "../src/view.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#include <gtk/gtk.h>
#include "../src/platform/linux/gtk_compat_linux.h"
#elif defined(_WIN32)
#include <windows.h>
#endif

using namespace nativeapi;

#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      fprintf(stderr, "Failure at %d: %s\n", __LINE__, #cond); \
      return 1;                                                \
    }                                                          \
  } while (0)

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
static void PumpGtkLoop(int iterations = 20) {
  GMainContext* ctx = g_main_context_default();
  for (int i = 0; i < iterations; ++i) {
    while (g_main_context_pending(ctx)) {
      g_main_context_iteration(ctx, FALSE);
    }
    g_usleep(10000);
  }
}
#elif defined(_WIN32)
static void PumpWin32Messages(int iterations = 20) {
  for (int i = 0; i < iterations; ++i) {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(10);
  }
}
#endif

int main() {
  // Invalid C ABI handle always returns 0.
  CHECK(native_window_capture_content_image(0) == 0);

#if defined(__wasi__)
  auto window = std::make_shared<Window>();
  CHECK(window->CaptureContentImage() == nullptr);
  return 0;
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
  if (!linux_gtk::InitCheck()) {
    return 77;
  }
  auto window = std::make_shared<Window>();
  window->SetSize({220, 140}, false);
  auto root = window->GetContentView();
  if (root) {
    auto box = std::make_shared<View>();
    box->SetFrame({0, 0, 220, 140});
    box->SetBackgroundColor(Color::FromRGBA(220, 40, 30, 255));
    root->AddSubview(box);
  }
  window->Show();
  PumpGtkLoop(25);

  auto image = window->CaptureContentImage();
  CHECK(image != nullptr);
  const Size size = image->GetSize();
  CHECK(size.width > 0.0 && size.height > 0.0);
  const ImageRGBABuffer rgba = image->DecodeOrientedRGBA();
  CHECK(rgba.width > 0 && rgba.height > 0);
  CHECK(rgba.pixels.size() == static_cast<size_t>(rgba.width) * static_cast<size_t>(rgba.height) * 4);

  window->Hide();
  PumpGtkLoop(10);
  return 0;
#elif defined(_WIN32)
  auto window = std::make_shared<Window>();
  window->SetContentSize({220, 140});
  window->SetBackgroundColor(Color::FromRGBA(220, 40, 30, 255));
  auto root = window->GetContentView();
  if (root) {
    auto box = std::make_shared<View>();
    box->SetFrame({0, 0, 220, 140});
    box->SetBackgroundColor(Color::FromRGBA(220, 40, 30, 255));
    root->AddSubview(box);
  }
  window->Show();
  PumpWin32Messages(25);

  auto image = window->CaptureContentImage();
  CHECK(image != nullptr);
  const Size size = image->GetSize();
  CHECK(size.width > 0.0 && size.height > 0.0);
  const ImageRGBABuffer rgba = image->DecodeOrientedRGBA();
  CHECK(rgba.width > 0 && rgba.height > 0);
  CHECK(rgba.pixels.size() == static_cast<size_t>(rgba.width) * static_cast<size_t>(rgba.height) * 4);

  HWND hwnd = static_cast<HWND>(window->GetNativeObject());
  if (hwnd) {
    DestroyWindow(hwnd);
  }
  PumpWin32Messages(10);
  CHECK(window->CaptureContentImage() == nullptr);
  return 0;
#else
  return 0;
#endif
}
