#pragma once

// Private, single-threaded window producer. Only browser reactors link the
// DOM adapter, so ordinary WASI commands need no extra imports.
#include "../../window_close_dispatch.h"

namespace nativeapi::wasi {
constexpr double kTitleHeight = 32;

struct WindowState {
  WindowId id;
  std::shared_ptr<detail::WindowCloseState> close;
  std::string title;
  Rectangle bounds;
  Rectangle restored{};
  Size minimum{};
  TitleBarStyle title_bar_style = TitleBarStyle::Normal;
  double TitleInset() const {
    return frameless || title_bar_style == TitleBarStyle::Hidden ? 0 : kTitleHeight;
  }
  bool visible = false, shown = false, minimized = false, maximized = false;
  bool resizable = true, movable = true, closable = true, frameless = false;
  bool controls = true, focusable = true;
  bool minimizable = true, maximizable = true, bottom = false, top = false;
};

struct WindowHost {
  Size size{};
  void (*present)(const WindowState&, size_t layer, bool focused) = nullptr;
  void (*remove)(WindowId) = nullptr;
  // Back to front. The registry holds one wrapper per live identity.
  std::vector<std::shared_ptr<WindowState>> stack;
  WindowId focused = 0, primary = 0;
  bool detaching = false;
  std::function<void(const WindowEvent&)> sink;
};

WindowHost& Host();
std::shared_ptr<WindowState> Find(WindowId id);
void ResizeHost(Size size);
void Destroy(WindowId id);
}  // namespace nativeapi::wasi
