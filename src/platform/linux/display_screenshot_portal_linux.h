#pragma once

#include "../../screen_capture_backend.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>

namespace nativeapi::detail {
namespace screenshot_portal {

using Pixbuf = std::shared_ptr<GdkPixbuf>;

// Screenshot returns a desktop image, not a stream or a permanent permission.
// Only accept a local file handed back by the portal. It owns the file.
inline Pixbuf LoadScreenshot(GVariant* response, std::string& error) {
  guint status = 0;
  g_autoptr(GVariant) results = nullptr;
  g_variant_get(response, "(u@a{sv})", &status, &results);
  const char* uri = nullptr;
  if (status != 0 || !g_variant_lookup(results, "uri", "&s", &uri)) {
    error = status == 1 ? "Screenshot cancelled" : "Screenshot portal denied capture";
    return {};
  }
  g_autofree gchar* host = nullptr;
  g_autofree gchar* path = g_filename_from_uri(uri, &host, nullptr);
  if (!path || (host && *host && g_ascii_strcasecmp(host, "localhost") != 0) ||
      !g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
    error = "Screenshot portal did not return a local image";
    return {};
  }
  int width = 0, height = 0;
  if (!gdk_pixbuf_get_file_info(path, &width, &height) || width <= 0 || height <= 0 ||
      width > 32768 || height > 32768 || int64_t(width) * height > 128 * 1024 * 1024) {
    error = "Invalid portal screenshot dimensions";
    return {};
  }
  auto* image = gdk_pixbuf_new_from_file(path, nullptr);
  if (!image) {
    error = "Could not decode the portal screenshot";
    return {};
  }
  return Pixbuf(image, g_object_unref);
}

// Called only from the capture worker. Dispatch the response on a private
// context so an open permission dialog never blocks or pumps the app's UI.
inline Pixbuf Request(const std::atomic<bool>& cancel, std::string& error) {
  constexpr auto bus = "org.freedesktop.portal.Desktop";
  constexpr auto root = "/org/freedesktop/portal/desktop";
  constexpr auto request = "org.freedesktop.portal.Request";
  g_autoptr(GDBusConnection) connection = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!connection || !g_dbus_connection_get_unique_name(connection)) {
    error = "No desktop session bus available for screenshots";
    return {};
  }
  if (cancel.load()) return {};
  std::string sender = g_dbus_connection_get_unique_name(connection) + 1;
  std::replace(sender.begin(), sender.end(), '.', '_');
  g_autofree gchar* uuid = g_uuid_string_random();
  std::string token = std::string("nativeapi_") + uuid;
  std::replace(token.begin(), token.end(), '-', '_');
  const std::string path = std::string(root) + "/request/" + sender + "/" + token;

  g_autoptr(GMainContext) context = g_main_context_new();
  g_main_context_push_thread_default(context);
  // A fast compositor may send Response before the method returns its path.
  g_autoptr(GVariant) response = nullptr;
  const guint sub = g_dbus_connection_signal_subscribe(
      connection, bus, request, "Response", path.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NONE,
      [](GDBusConnection*, const gchar*, const gchar*, const gchar*, const gchar*,
         GVariant* params, gpointer data) {
        auto& result = *static_cast<GVariant**>(data);
        if (!result && g_variant_is_of_type(params, G_VARIANT_TYPE("(ua{sv})"))) {
          result = g_variant_ref(params);
        }
      },
      &response, nullptr);
  GVariantBuilder options;
  g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
  // The application presents its own selection UI after the desktop is frozen.
  g_variant_builder_add(&options, "{sv}", "interactive", g_variant_new_boolean(FALSE));
  g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
      connection, bus, root, "org.freedesktop.portal.Screenshot", "Screenshot",
      g_variant_new("(sa{sv})", "", &options), G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE,
      5000, nullptr, nullptr);
  const char* handle = nullptr;
  if (reply) g_variant_get(reply, "(&o)", &handle);
  if (handle && path == handle) {
    g_autoptr(GSource) tick = g_timeout_source_new(100);
    g_source_set_callback(tick, [](gpointer) -> gboolean { return G_SOURCE_CONTINUE; },
                          nullptr, nullptr);
    g_source_attach(tick, context);
    const auto deadline = CaptureClock::now() + std::chrono::seconds(60);
    while (!response && !cancel.load() && !g_dbus_connection_is_closed(connection) &&
           CaptureClock::now() < deadline) {
      g_main_context_iteration(context, TRUE);
    }
    g_source_destroy(tick);
  }
  g_dbus_connection_signal_unsubscribe(connection, sub);
  g_main_context_pop_thread_default(context);
  if (!response) {
    g_dbus_connection_call(connection, bus, path.c_str(), request, "Close", nullptr, nullptr,
                           G_DBUS_CALL_FLAGS_NONE, 1000, nullptr, nullptr, nullptr);
    if (!cancel.load()) error = "Screenshot portal unavailable or timed out";
    return {};
  }
  if (cancel.load()) return {};
  return LoadScreenshot(response, error);
}

// Capture starts one worker per monitor. Share only an in-flight request,
// including denial, never a previous screenshot or permission decision.
inline Pixbuf Desktop(const std::atomic<bool>& cancel, std::string& error) {
  struct Batch {
    std::condition_variable ready;
    bool done = false;
    Pixbuf image;
    std::string failure;
  };
  static std::mutex mutex;
  static std::shared_ptr<Batch> pending;
  std::unique_lock<std::mutex> lock(mutex);
  auto batch = pending;
  if (!batch) {
    pending = batch = std::make_shared<Batch>();
    lock.unlock();
    try {
      batch->image = Request(cancel, batch->failure);
    } catch (...) {
      batch->failure = "Could not request a desktop screenshot";
    }
    lock.lock();
    pending.reset();
    batch->done = true;
    batch->ready.notify_all();
  } else {
    while (!batch->done && !cancel.load()) {
      batch->ready.wait_for(lock, std::chrono::milliseconds(100));
    }
  }
  if (cancel.load()) return {};
  error = batch->failure;
  return batch->image;
}

}  // namespace screenshot_portal

inline std::shared_ptr<CaptureFrame> CapturePortalDisplay(const Rectangle& monitor,
                                                          const Rectangle& desktop,
                                                          const std::atomic<bool>& cancel,
                                                          std::string& error) {
  if (cancel.load()) return {};
  const auto valid = [](const Rectangle& r) {
    return std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.width) &&
           std::isfinite(r.height) && r.width > 0 && r.height > 0;
  };
  const double x = monitor.x - desktop.x, y = monitor.y - desktop.y;
  if (!valid(monitor) || !valid(desktop) || x < 0 || y < 0 ||
      x + monitor.width > desktop.width || y + monitor.height > desktop.height) {
    error = "Display is outside the desktop";
    return {};
  }
  auto image = screenshot_portal::Desktop(cancel, error);
  if (!image) return {};

  // Portal images cover the logical desktop union at the compositor's output
  // scale. Round shared edges once, including on fractional and negative layouts.
  const int width = gdk_pixbuf_get_width(image.get()), height = gdk_pixbuf_get_height(image.get());
  const double sx = width / desktop.width, sy = height / desktop.height;
  if (!std::isfinite(sx) || !std::isfinite(sy) ||
      std::abs(sx - sy) * std::min(desktop.width, desktop.height) > 1.0) {
    error = "Screenshot does not match the desktop layout";
    return {};
  }
  const int left = std::lround(x * sx), top = std::lround(y * sy);
  const int right = std::lround((x + monitor.width) * sx);
  const int bottom = std::lround((y + monitor.height) * sy);
  if (left < 0 || top < 0 || right > width || bottom > height || left >= right || top >= bottom) {
    error = "Invalid monitor bounds in screenshot";
    return {};
  }
  auto frame = std::make_shared<CaptureFrame>();
  frame->width = right - left;
  frame->height = bottom - top;
  frame->time = CaptureClock::now();
  frame->pixels.resize(size_t(frame->width) * frame->height * 4);
  const auto* pixels = gdk_pixbuf_read_pixels(image.get());
  const int stride = gdk_pixbuf_get_rowstride(image.get());
  const int channels = gdk_pixbuf_get_n_channels(image.get());
  auto* out = frame->pixels.data();
  for (int row = top; row < bottom; ++row) {
    if (cancel.load()) return {};
    const auto* src = pixels + size_t(row) * stride + left * channels;
    for (int col = left; col < right; ++col, src += channels) {
      const int alpha = channels == 4 ? src[3] : 255;
      *out++ = (src[2] * alpha + 127) / 255;
      *out++ = (src[1] * alpha + 127) / 255;
      *out++ = (src[0] * alpha + 127) / 255;
      *out++ = alpha;
    }
  }
  return frame;
}

}  // namespace nativeapi::detail
