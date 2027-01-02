#include <gtk/gtk.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "../src/application.h"
#include "../src/capture_source.h"
#include "../src/display_manager.h"
#include "../src/platform/linux/gtk_compat_linux.h"
#include "../src/image.h"
#include "../src/menu.h"
#include "../src/screen_capturer.h"
#include "../src/screen_recorder.h"
#include "../src/window.h"
#include "../src/window_manager.h"

#ifdef GDK_WINDOWING_X11
#include "../src/platform/linux/gtk_x11_compat_linux.h"
#endif

using namespace nativeapi;

namespace {

void PumpMainContextFor(int duration_ms) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(duration_ms);
  GMainContext* ctx = g_main_context_default();
  while (std::chrono::steady_clock::now() < deadline) {
    while (g_main_context_pending(ctx)) {
      g_main_context_iteration(ctx, FALSE);
    }
    g_usleep(5000);
  }
}

bool Require(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAILED at line " << line << ": " << expr << std::endl;
    return false;
  }
  return true;
}

#define CHECK(expr)               \
  do {                            \
    if (!Require((expr), #expr, __LINE__)) return 1; \
  } while (0)

}  // namespace

int main() {
  if (!gtk_init_check() || !gdk_display_get_default()) {
    std::cout << "No GTK 4 display available; skipping." << std::endl;
    return 77;
  }

  auto& app = Application::GetInstance();

  // --- #119: Runtime libadwaita loading & brightness switching ---
  CHECK(app.SetBrightness(Brightness::Light));
  CHECK(app.SetBrightness(Brightness::Dark));
  CHECK(app.SetBrightness(Brightness::System));

  // --- #120: Application::SetMenuBar (GMenuModel) & MenuItem accelerators ---
  auto menubar = std::make_shared<Menu>();
  auto file_submenu = std::make_shared<Menu>();
  auto save_item = std::make_shared<MenuItem>("Save", MenuItemType::Normal);
  save_item->SetAccelerator(KeyboardAccelerator("S", ModifierKey::Ctrl));

  std::atomic<int> save_clicks{0};
  save_item->AddListener<MenuItemClickedEvent>(
      [&](const MenuItemClickedEvent& ev) {
        if (ev.GetItemId() == save_item->GetId()) {
          save_clicks.fetch_add(1);
        }
      });

  file_submenu->AddItem(save_item);
  auto file_item = std::make_shared<MenuItem>("File", MenuItemType::Submenu);
  file_item->SetSubmenu(file_submenu);
  menubar->AddItem(file_item);

  CHECK(app.SetMenuBar(menubar));

  GApplication* gapp = g_application_get_default();
  CHECK(gapp != nullptr && GTK_IS_APPLICATION(gapp));
  GtkApplication* gtk_app = GTK_APPLICATION(gapp);
  CHECK(gtk_application_get_menubar(gtk_app) != nullptr);

  const std::string action_name = "nativeapi-item-" + std::to_string(save_item->GetId());
  const std::string full_action = "app." + action_name;

  gchar** accels = gtk_application_get_accels_for_action(gtk_app, full_action.c_str());
  CHECK(accels != nullptr && accels[0] != nullptr && std::strcmp(accels[0], "<Control>s") == 0);
  g_strfreev(accels);

  // Dynamic accelerator update and clear
  save_item->SetAccelerator(KeyboardAccelerator("K", ModifierKey::Ctrl | ModifierKey::Shift));
  accels = gtk_application_get_accels_for_action(gtk_app, full_action.c_str());
  CHECK(accels != nullptr && accels[0] != nullptr);
  guint parsed_key = 0;
  GdkModifierType parsed_mods = static_cast<GdkModifierType>(0);
  CHECK(gtk_accelerator_parse(accels[0], &parsed_key, &parsed_mods) != FALSE);
  CHECK(parsed_key == GDK_KEY_k);
  CHECK((parsed_mods & (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) ==
        (GDK_CONTROL_MASK | GDK_SHIFT_MASK));
  g_strfreev(accels);

  save_item->SetAccelerator(std::nullopt);
  accels = gtk_application_get_accels_for_action(gtk_app, full_action.c_str());
  CHECK(accels == nullptr || accels[0] == nullptr);
  g_strfreev(accels);

  // Triggering the registered action emits MenuItemClickedEvent
  g_action_group_activate_action(G_ACTION_GROUP(gtk_app), action_name.c_str(), nullptr);
  CHECK(save_clicks.load() == 1);

  // --- #121: Window HeaderBar, TitleBarColors, Frameless, BackgroundColor, Resize ---
  auto window = std::make_shared<nativeapi::Window>();
  GtkWidget* gtk_win = static_cast<GtkWidget*>(window->GetNativeObject());
  CHECK(gtk_win != nullptr && GTK_IS_WINDOW(gtk_win));

  window->SetTitle("GTK4 Feature Test");
  CHECK(window->GetTitle() == "GTK4 Feature Test");

  CHECK(window->SetTitleBarColors(Color::FromRGBA(24, 48, 96, 255),
                                  Color::FromRGBA(255, 255, 255, 255)));
  GtkWidget* titlebar = gtk_window_get_titlebar(GTK_WINDOW(gtk_win));
  CHECK(titlebar != nullptr && GTK_IS_HEADER_BAR(titlebar));

  window->SetWindowControlButtonsVisible(false);
  CHECK(gtk_header_bar_get_show_title_buttons(GTK_HEADER_BAR(titlebar)) == FALSE);
  window->SetWindowControlButtonsVisible(true);
  CHECK(gtk_header_bar_get_show_title_buttons(GTK_HEADER_BAR(titlebar)) == TRUE);

  CHECK(window->ResetTitleBarColors());

  CHECK(window->SetFrameless(true));
  CHECK(window->IsFrameless());
  CHECK(gtk_window_get_titlebar(GTK_WINDOW(gtk_win)) == nullptr);

  CHECK(window->SetFrameless(false));
  CHECK(!window->IsFrameless());

  window->SetBackgroundColor(Color::FromRGBA(30, 120, 210, 255));
  CHECK(window->GetBackgroundColor().r == 30 && window->GetBackgroundColor().g == 120 &&
        window->GetBackgroundColor().b == 210 && window->GetBackgroundColor().a == 255);

  std::atomic<int> resize_events{0};
  Size last_resized{0, 0};
  auto listener_id = WindowManager::GetInstance().AddListener<WindowResizedEvent>(
      [&](const WindowResizedEvent& ev) {
        if (ev.GetWindowId() == window->GetId()) {
          resize_events.fetch_add(1);
          last_resized = ev.GetNewSize();
        }
      });

  window->SetSize({420, 300}, false);
  PumpMainContextFor(150);
  CHECK(resize_events.load() >= 1);
  CHECK(last_resized.width > 0 && last_resized.height > 0);
  WindowManager::GetInstance().RemoveListener(listener_id);

  // --- #122: GtkWidgetPaintable / GSK in-process Window capture ---
  CHECK(ScreenCapturer::IsSupported());
  CHECK(ScreenCapturer::IsDirectCaptureSupported(CaptureSourceType::Window));
  CHECK(ScreenCapturer::IsDirectCaptureSupported(CaptureSourceType::Display));
  CHECK(!ScreenCapturer::IsSourceSelectionSupported());
  CHECK(!ScreenRecorder::IsSupported());
  CHECK(CaptureSource::FromDisplay(nullptr) == nullptr);

  auto monitors = DisplayManager::GetInstance().GetAll();
  CHECK(!monitors.empty());
  auto desktop = CaptureSource::FromDisplay(monitors.front());
  CHECK(desktop && desktop->GetType() == CaptureSourceType::Display);
  // Never open a permission prompt in an unattended Wayland test.
  if (linux_gtk::IsX11Display(gdk_display_get_default()) && !g_getenv("WAYLAND_DISPLAY") &&
      g_strcmp0(g_getenv("XDG_SESSION_TYPE"), "wayland") != 0) {
    bool done = false;
    std::shared_ptr<Image> screenshot;
    ScreenCaptureOptions options;
    options.crop_enabled = true;
    options.crop = {0, 0, 24, 16};
    ScreenCapturer::Capture(desktop, options, [&](bool ok, std::shared_ptr<Image> image) {
      if (ok) screenshot = std::move(image);
      done = true;
    });
    for (int count = 0; count < 100 && !done; ++count) PumpMainContextFor(50);
    CHECK(done && screenshot);
    CHECK(screenshot->GetSize().width == 24 && screenshot->GetSize().height == 16);
  }

  auto source = CaptureSource::FromWindow(window);
  CHECK(source != nullptr);
  CHECK(source->GetType() == CaptureSourceType::Window);

  // Add a visible child widget so the window produces a non-empty render node.
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  GtkWidget* label = gtk_label_new("NativeAPI GTK4 Capture Test");
  gtk_box_append(GTK_BOX(box), label);
  gtk_window_set_child(GTK_WINDOW(gtk_win), box);
  // Set an icon before mapping. The client can release its image immediately.
  auto set_icon = [&](guint32 rgba) {
    GdkPixbuf* pixels = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, 16, 16);
    gdk_pixbuf_fill(pixels, rgba);
    gchar* bytes = nullptr;
    gsize size = 0;
    bool saved = gdk_pixbuf_save_to_buffer(pixels, &bytes, &size, "png", nullptr, nullptr);
    g_object_unref(pixels);
    if (!saved) return false;
    auto image = Image::FromBytes(std::vector<uint8_t>(bytes, bytes + size));
    g_free(bytes);
    return image && app.SetIconImage(image);
  };
  CHECK(set_icon(0x123456ff));
  window->Show();
  PumpMainContextFor(400);

#ifdef GDK_WINDOWING_X11
  auto* surface = gtk_native_get_surface(GTK_NATIVE(gtk_win));
  if (surface && GDK_IS_X11_SURFACE(surface)) {
    auto* display = gdk_x11_display_get_xdisplay(gdk_surface_get_display(surface));
    auto icon_pixel = [&]() -> unsigned long {
      Atom type;
      int format;
      unsigned long count, remaining;
      unsigned char* data = nullptr;
      XGetWindowProperty(display, gdk_x11_surface_get_xid(surface),
                         XInternAtom(display, "_NET_WM_ICON", False), 0, 3, False,
                         XA_CARDINAL, &type, &format, &count, &remaining, &data);
      auto* words = reinterpret_cast<unsigned long*>(data);
      unsigned long value = 0;
      if (words && format == 32 && count == 3 && words[0] == 16 && words[1] == 16) {
        value = words[2] & 0xffffffffUL;
      }
      if (data) XFree(data);
      return value;
    };
    CHECK(icon_pixel() == 0xff123456);
    CHECK(set_icon(0xabcdefff));
    CHECK(icon_pixel() == 0xffabcdef);
    CHECK(app.ResetIcon());
    CHECK(icon_pixel() == 0);
  }
#endif

  std::atomic<bool> capture_done{false};
  std::atomic<bool> capture_ok{false};
  std::shared_ptr<Image> captured_image;
  ScreenCapturer::Capture(source, {}, [&](bool ok, std::shared_ptr<Image> img) {
    captured_image = std::move(img);
    capture_ok.store(ok);
    capture_done.store(true);
  });

  auto cap_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  GMainContext* ctx = g_main_context_default();
  while (!capture_done.load() && std::chrono::steady_clock::now() < cap_deadline) {
    while (g_main_context_pending(ctx)) {
      g_main_context_iteration(ctx, FALSE);
    }
    g_usleep(5000);
  }

  CHECK(capture_done.load());
  CHECK(capture_ok.load());
  CHECK(captured_image != nullptr);
  Size img_size = captured_image->GetSize();
  CHECK(img_size.width > 0 && img_size.height > 0);

  const std::string png_path = "/tmp/nativeapi_gtk4_capture_test.png";
  std::filesystem::remove(png_path);
  CHECK(captured_image->SaveToFile(png_path));
  CHECK(std::filesystem::exists(png_path));
  CHECK(std::filesystem::file_size(png_path) > 0);
  std::filesystem::remove(png_path);

  window->Hide();
  PumpMainContextFor(50);

  std::cout << "All GTK4 feature tests (#119-#122) passed! Captured " << img_size.width << "x"
            << img_size.height << " PNG." << std::endl;
  return 0;
}
