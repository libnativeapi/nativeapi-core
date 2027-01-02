#pragma once

#include "../../display.h"
#include "../../display_manager.h"
#include "../../screen_capture_backend.h"
#include "display_screenshot_portal_linux.h"
#include "gtk_x11_compat_linux.h"

namespace nativeapi::detail {

namespace {

bool UseDesktopPortal(GdkDisplay* display) {
  const char* session = g_getenv("XDG_SESSION_TYPE");
  const char* wayland = g_getenv("WAYLAND_DISPLAY");
  return !linux_gtk::IsX11Display(display) || (wayland && *wayland) ||
         (session && g_ascii_strcasecmp(session, "wayland") == 0);
}

#ifdef GDK_WINDOWING_X11
// Use an independent worker connection. Never touch the GDK connection or
// read a borrowed monitor from the capture worker.
std::shared_ptr<CaptureFrame> CaptureX11Display(const std::string& name, const Rectangle& rect,
                                                double scale, std::string& error) {
  std::unique_ptr<::Display, decltype(&XCloseDisplay)> connection(
      XOpenDisplay(name.c_str()), XCloseDisplay);
  if (!connection) {
    error = "Unable to open the X display";
    return nullptr;
  }
  auto* display = connection.get();
  const auto screen = DefaultScreen(display);
  const auto x = std::lround(rect.x * scale);
  const auto y = std::lround(rect.y * scale);
  const auto width = std::lround(rect.width * scale);
  const auto height = std::lround(rect.height * scale);
  if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
      x + width > DisplayWidth(display, screen) || y + height > DisplayHeight(display, screen)) {
    error = "Monitor is outside the X screen";
    return nullptr;
  }
  auto destroy = [](XImage* image) { XDestroyImage(image); };
  std::unique_ptr<XImage, decltype(destroy)> image(
      XGetImage(display, RootWindow(display, screen), x, y, width, height, AllPlanes, ZPixmap),
      destroy);
  if (!image || !image->red_mask || !image->green_mask || !image->blue_mask) {
    error = "Unable to read an RGB screen image";
    return nullptr;
  }
  auto channel = [](unsigned long pixel, unsigned long mask) -> uint8_t {
    const unsigned shift = __builtin_ctzl(mask);
    return static_cast<uint8_t>(((pixel & mask) >> shift) * 255 / (mask >> shift));
  };
  auto frame = std::make_shared<CaptureFrame>();
  frame->time = CaptureClock::now();
  frame->width = width;
  frame->height = height;
  frame->pixels.resize(static_cast<size_t>(width) * height * 4);
  auto* out = frame->pixels.data();
  for (int row = 0; row < height; ++row) {
    for (int col = 0; col < width; ++col) {
      const auto pixel = XGetPixel(image.get(), col, row);
      *out++ = channel(pixel, image->blue_mask);
      *out++ = channel(pixel, image->green_mask);
      *out++ = channel(pixel, image->red_mask);
      *out++ = 255;
    }
  }
  return frame;
}
#endif

class DisplaySnapshotStream final : public CaptureStream {
 public:
  explicit DisplaySnapshotStream(std::shared_ptr<CaptureFrame> frame) : frame_(std::move(frame)) {}
  std::shared_ptr<CaptureFrame> NextFrame(int, std::string&) override { return std::move(frame_); }
  bool Stop(std::string&) override {
    frame_.reset();
    return true;
  }

 private:
  std::shared_ptr<CaptureFrame> frame_;
};

class LinuxDisplayCaptureTarget final : public CaptureTarget {
 public:
  LinuxDisplayCaptureTarget(const Display& display, GdkDisplay* backend)
      : name_(display.GetName()), scale_(display.GetScaleFactor()) {
    const auto point = display.GetPosition();
    const auto size = display.GetSize();
    monitor_ = {point.x, point.y, size.width, size.height};
#ifdef GDK_WINDOWING_X11
    if (!UseDesktopPortal(backend)) {
      x_display_ = gdk_display_get_name(backend);
      return;
    }
#endif
    desktop_ = monitor_;
    for (const auto& other : DisplayManager::GetInstance().GetAll()) {
      const auto origin = other->GetPosition();
      const auto extent = other->GetSize();
      if (extent.width <= 0 || extent.height <= 0) continue;
      const double right = std::max(desktop_.x + desktop_.width, origin.x + extent.width);
      const double bottom = std::max(desktop_.y + desktop_.height, origin.y + extent.height);
      desktop_.x = std::min(desktop_.x, origin.x);
      desktop_.y = std::min(desktop_.y, origin.y);
      desktop_.width = right - desktop_.x;
      desktop_.height = bottom - desktop_.y;
    }
  }
  CaptureSourceType Type() const override { return CaptureSourceType::Display; }
  std::string Name() const override { return name_; }

  std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions& options, double,
                                      const std::atomic<bool>& cancel, std::string& error) override {
    if (cancel.load()) return nullptr;
    if (options.include_cursor) {
      error = "Display screenshots do not support cursor capture";
      return nullptr;
    }
    std::shared_ptr<CaptureFrame> frame;
#ifdef GDK_WINDOWING_X11
    if (!x_display_.empty()) {
      frame = CaptureX11Display(x_display_, monitor_, scale_, error);
    } else
#endif
    {
      frame = CapturePortalDisplay(monitor_, desktop_, cancel, error);
    }
    if (!frame || cancel.load()) return nullptr;
    return std::make_unique<DisplaySnapshotStream>(std::move(frame));
  }

 private:
  std::string name_, x_display_;
  double scale_;
  Rectangle monitor_{}, desktop_{};
};

}  // namespace
}  // namespace nativeapi::detail
