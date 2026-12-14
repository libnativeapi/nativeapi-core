// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "../../window_registry.h"
#include "window_wasi.h"

namespace nativeapi::wasi {
extern "C" {
__attribute__((import_module("nativeapi_window"), import_name("present"))) void PresentDOM(
    WindowId id,
    const char* title,
    size_t length,
    double x,
    double y,
    double width,
    double height,
    double inset,
    size_t layer,
    bool visible,
    bool focused,
    bool minimized,
    bool maximized,
    bool movable,
    bool resizable,
    bool closable,
    bool minimizable,
    bool maximizable,
    bool controls,
    bool focusable,
    double min_width,
    double min_height,
    bool custom_title_bar);
__attribute__((import_module("nativeapi_window"), import_name("remove"))) void RemoveDOM(
    WindowId id);

__attribute__((export_name("nativeapi_window_attach"))) bool nativeapi_window_attach(
    double width,
    double height) {
  auto& host = Host();
  if (host.present)
    return false;
  ResizeHost({width, height});
  if (!host.size.width)
    return false;
  host.present = [](const WindowState& s, size_t layer, bool focused) {
    auto b = s.bounds;
    PresentDOM(s.id, s.title.data(), s.title.size(), b.x, b.y, b.width, b.height, s.TitleInset(),
               layer, s.visible, focused, s.minimized, s.maximized, s.movable, s.resizable,
               s.closable, s.minimizable, s.maximizable, s.controls, s.focusable, s.minimum.width,
               s.minimum.height, !s.frameless && s.title_bar_style == TitleBarStyle::Hidden);
  };
  host.remove = RemoveDOM;
  return true;
}

__attribute__((export_name("nativeapi_window_detach"))) void nativeapi_window_detach() {
  auto& host = Host();
  if (!host.present || host.detaching)
    return;
  host.detaching = true;
  host.focused = 0;
  auto snapshot = host.stack;
  for (auto& state : snapshot)
    Destroy(state->id);
  host.present = nullptr;
  host.remove = nullptr;
  host.detaching = false;
  host.size = {};
}

__attribute__((export_name("nativeapi_window_viewport"))) void nativeapi_window_viewport(
    double width,
    double height) {
  ResizeHost({width, height});
}

__attribute__((export_name("nativeapi_window_frame"))) void nativeapi_window_frame(WindowId id,
                                                                                   double x,
                                                                                   double y,
                                                                                   double width,
                                                                                   double height) {
  auto window = WindowRegistry::GetInstance().Get(id);
  if (!window || !window->IsVisible() || window->IsMaximized())
    return;
  auto b = window->GetBounds();
  window->SetBounds({window->IsMovable() ? x : b.x, window->IsMovable() ? y : b.y,
                     window->IsResizable() ? width : b.width,
                     window->IsResizable() ? height : b.height});
}

__attribute__((export_name("nativeapi_window_focus"))) void nativeapi_window_focus(WindowId id) {
  if (auto window = WindowRegistry::GetInstance().Get(id))
    window->Focus();
}
__attribute__((export_name("nativeapi_window_close"))) void nativeapi_window_close(WindowId id) {
  if (auto window = WindowRegistry::GetInstance().Get(id); window && window->IsClosable())
    window->Close();
}
__attribute__((export_name("nativeapi_window_minimize"))) void nativeapi_window_minimize(
    WindowId id) {
  if (auto window = WindowRegistry::GetInstance().Get(id)) {
    if (window->IsMinimized())
      window->Restore();
    else
      window->Minimize();
  }
}
__attribute__((export_name("nativeapi_window_maximize"))) void nativeapi_window_maximize(
    WindowId id) {
  if (auto window = WindowRegistry::GetInstance().Get(id)) {
    if (window->IsMaximized())
      window->Unmaximize();
    else
      window->Maximize();
  }
}
}
}  // namespace nativeapi::wasi
#endif
