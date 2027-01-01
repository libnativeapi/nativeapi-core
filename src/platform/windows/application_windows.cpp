// clang-format off
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <wtsapi32.h>
// clang-format on
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../application.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../running_application_internal.h"
#include "../../window_manager.h"
#include "../shared/application_mobile_utils.h"
#include "application_theme_windows.h"
#include "dpi_utils_windows.h"
#include "image_windows.h"
#include "single_instance_windows.h"
#include "string_utils_windows.h"
#include "window_identity_windows.h"
#ifndef NATIVEAPI_EXCLUDE_WINDOW_TASKBAR
#include "window_taskbar_windows.h"
#endif
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
#include "../../view.h"
#include "view_winui3_windows.h"
#endif
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
#include "../../system_colors_impl.h"
#endif

#pragma comment(lib, "dwmapi.lib")

// DWMWA_USE_IMMERSIVE_DARK_MODE was 19 before Windows 10 20H1 and is 20 since.
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#define DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 19

namespace nativeapi {

// Renders a small red circle with white text, suitable for
// ITaskbarList3::SetOverlayIcon. The caller owns the returned HICON.
static HICON CreateBadgeIcon(const std::wstring& text) {
  const int size = GetSystemMetrics(SM_CXSMICON) > 0 ? GetSystemMetrics(SM_CXSMICON) : 16;

  HDC screen_dc = GetDC(nullptr);
  HDC dc = CreateCompatibleDC(screen_dc);

  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = size;
  bmi.bmiHeader.biHeight = -size;  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP color = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!color || !bits) {
    if (color)
      DeleteObject(color);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen_dc);
    return nullptr;
  }
  HGDIOBJ old_bitmap = SelectObject(dc, color);

  // Background: the DIB starts zeroed, i.e. transparent black.
  HBRUSH brush = CreateSolidBrush(RGB(0xE5, 0x39, 0x35));
  HPEN pen = static_cast<HPEN>(GetStockObject(NULL_PEN));
  HGDIOBJ old_brush = SelectObject(dc, brush);
  HGDIOBJ old_pen = SelectObject(dc, pen);
  Ellipse(dc, 0, 0, size + 1, size + 1);

  const int glyphs = static_cast<int>(text.size());
  const int font_height = -(size * (glyphs > 2 ? 5 : 7) / 10);
  HFONT font = CreateFontW(font_height, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  HGDIOBJ old_font = SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, RGB(0xFF, 0xFF, 0xFF));
  RECT text_rect = {0, 0, size, size};
  DrawTextW(dc, text.c_str(), -1, &text_rect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);

  // GDI leaves the alpha channel at zero; anything that was painted is opaque.
  uint32_t* pixels = static_cast<uint32_t*>(bits);
  for (int i = 0; i < size * size; ++i) {
    if (pixels[i] & 0x00FFFFFF) {
      pixels[i] |= 0xFF000000;
    }
  }

  SelectObject(dc, old_font);
  SelectObject(dc, old_pen);
  SelectObject(dc, old_brush);
  SelectObject(dc, old_bitmap);
  DeleteObject(font);
  DeleteObject(brush);

  HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
  ICONINFO icon_info = {};
  icon_info.fIcon = TRUE;
  icon_info.hbmMask = mask;
  icon_info.hbmColor = color;
  HICON icon = CreateIconIndirect(&icon_info);

  DeleteObject(mask);
  DeleteObject(color);
  DeleteDC(dc);
  ReleaseDC(nullptr, screen_dc);
  return icon;
}

// Reads the user's system-wide light/dark preference.
static bool SystemPrefersDark() {
  DWORD light = 1;
  DWORD size = sizeof(light);
  LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
  return status == ERROR_SUCCESS && light == 0;
}

// Posted callbacks precede native input in GetMessage's default ordering.
// A rendering callback that re-posts itself can therefore leave old wheel/key
// messages waiting even while the window keeps painting. Drain ready input
// first, with a bounded slice so continuous input cannot starve publication.
class ApplicationMessages {
 public:
  ApplicationMessages() {
    QueryPerformanceFrequency(&frequency_);
    wchar_t path[32768];
    const auto length = GetEnvironmentVariableW(L"NATIVEAPI_MESSAGE_TRACE_PATH", path, 32768);
    if (length && length < 32768) { path_.assign(path, length); records_.reserve(100000); }
  }
  ~ApplicationMessages() {
    if (path_.empty()) return;
    std::ofstream output{std::filesystem::path(path_)};
    output << "frequency," << frequency_.QuadPart << ",pid," << GetCurrentProcessId()
           << ",overflow," << overflow_ << '\n';
    output << "start_qpc,end_qpc,message,tag,queued_ms,input_first,wheel_delta\n";
    for (const auto& r : records_)
      output << r.start << ',' << r.end << ',' << r.message << ',' << r.tag << ','
             << r.queued_ms << ',' << r.input_first << ',' << r.wheel_delta << '\n';
    output << "complete\n";
  }
  BOOL Next(MSG* message) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!input_started_) input_started_ = now.QuadPart;
    if (now.QuadPart - input_started_ < frequency_.QuadPart / 250 &&
        PeekMessage(message, nullptr, 0, 0, PM_REMOVE | PM_QS_INPUT)) {
      RecordMessage(*message, now.QuadPart, true);
      return message->message == WM_QUIT ? 0 : 1;
    }
    input_started_ = 0;
    const auto result = GetMessage(message, nullptr, 0, 0);
    if (result >= 0) RecordMessage(*message, now.QuadPart, false);
    return result;
  }
 private:
  struct Record { int64_t start, end; UINT message; uint64_t tag; DWORD queued_ms; bool input_first; int wheel_delta; };
  std::wstring path_;
  std::vector<Record> records_;
  bool overflow_ = false;
  void RecordMessage(const MSG& message, int64_t start, bool input_first) {
    if (path_.empty()) return;
    if (records_.size() >= 100000) { overflow_ = true; return; }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    records_.push_back({start, now.QuadPart, message.message,
      static_cast<uint64_t>(GetMessageExtraInfo()), GetTickCount() - message.time, input_first,
      message.message == WM_MOUSEWHEEL || message.message == WM_MOUSEHWHEEL
        ? static_cast<short>(HIWORD(message.wParam)) : 0});
  }
  LARGE_INTEGER frequency_{};
  int64_t input_started_ = 0;
};

namespace {

std::mutex g_app_activation_mutex;
Application* g_app_activation_target = nullptr;
std::shared_ptr<std::atomic<bool>> g_app_activation_lifetime;
bool g_app_last_active = false;
bool g_app_has_active_state = false;


}  // namespace

class Application::Impl {
 public:
  static void CALLBACK ApplicationActivationWinEventProc(HWINEVENTHOOK,
                                                  DWORD event,
                                                  HWND,
                                                  LONG id_object,
                                                  LONG id_child,
                                                  DWORD,
                                                  DWORD) {
    if ((event != EVENT_SYSTEM_FOREGROUND && event != EVENT_OBJECT_DESTROY) ||
        id_object != OBJID_WINDOW || id_child != CHILDID_SELF) {
      return;
    }
    Application* app = nullptr;
    std::shared_ptr<std::atomic<bool>> lifetime;
    bool emit = false;
    bool became_active = false;
    {
      std::lock_guard<std::mutex> lock(g_app_activation_mutex);
      if (!g_app_activation_target || !g_app_activation_lifetime ||
          !g_app_activation_lifetime->load()) {
        return;
      }
      const bool now_active = g_app_activation_target->IsActive();
      if (!g_app_has_active_state || now_active != g_app_last_active) {
        g_app_last_active = now_active;
        g_app_has_active_state = true;
        app = g_app_activation_target;
        lifetime = g_app_activation_lifetime;
        became_active = now_active;
        emit = true;
      }
    }
    if (emit && app && lifetime && lifetime->load()) {
      if (became_active) {
        app->Emit<ApplicationActivatedEvent>();
      } else {
        app->Emit<ApplicationDeactivatedEvent>();
      }
    }
  }

  Impl(Application* app) : app_(app), hinstance_(GetModuleHandle(nullptr)) {}
  ~Impl() {
    StopEventMonitoring();
    if (big_icon_) {
      DestroyIcon(big_icon_);
    }
    if (small_icon_) {
      DestroyIcon(small_icon_);
    }
  }

  bool Initialize() {
    EnsureProcessDpiAwareness();

    // Initialize COM
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) {
      NATIVEAPI_LOG_WARN("Application", "CoInitializeEx failed, hr=0x"
                                            << std::hex << static_cast<unsigned long>(hr)
                                            << std::dec);
      return false;
    }

    return true;
  }

  template <typename RunFn>
  int RunWithLifecycle(RunFn&& run_fn) {
    // Run() is on the main thread by definition: prime the dispatcher here, so
    // a Quit() from a worker thread has a window to post to.
    (void)IsMainThread();
    app_->running_ = true;
    const int result = run_fn();
    app_->running_ = false;
    app_->Emit<ApplicationExitingEvent>(result);
    return result;
  }

  int Run() {
    MSG msg = {};
    ApplicationMessages messages;
    int exit_code = 0;

    while (true) {
      // Get message from the message queue
      BOOL result = messages.Next(&msg);

      if (result == -1) {
        // Error occurred
        NATIVEAPI_LOG_ERROR("Application", "GetMessage failed, error=" << GetLastError());
        exit_code = -1;
        break;
      } else if (result == 0) {
        // WM_QUIT received
        exit_code = static_cast<int>(msg.wParam);
        break;
      } else {
        // Translate and dispatch the message
        TranslateMessage(&msg);
        DispatchMessage(&msg);
      }
    }

    return exit_code;
  }

  bool terminate_after_close = true;

  static LRESULT CALLBACK PrimaryWindowQuitProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                                UINT_PTR subclass_id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, PrimaryWindowQuitProc, subclass_id);
      if (Application::GetInstance().ShouldTerminateAfterLastWindowClosed()) PostQuitMessage(0);
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
  }

  int Run(std::shared_ptr<Window> window) {
    if (!window) {
      return -1;
    }

    // Set the window as primary window
    app_->SetPrimaryWindow(window);

    // End the Run(window) loop when the primary window itself is destroyed,
    // matching Linux's gtk_application_add_window semantics without letting
    // secondary or transient windows terminate the loop.
    HWND primary_hwnd = static_cast<HWND>(window->GetNativeObject());
    struct PrimaryWindowQuitGuard {
      HWND hwnd = nullptr;
      bool installed = false;
      explicit PrimaryWindowQuitGuard(HWND target) : hwnd(target) {
        if (hwnd && IsWindow(hwnd)) {
          installed =
              SetWindowSubclass(hwnd, PrimaryWindowQuitProc,
                                reinterpret_cast<UINT_PTR>(&PrimaryWindowQuitProc), 0) != FALSE;
        }
      }
      ~PrimaryWindowQuitGuard() {
        if (installed && hwnd && IsWindow(hwnd)) {
          RemoveWindowSubclass(hwnd, PrimaryWindowQuitProc,
                               reinterpret_cast<UINT_PTR>(&PrimaryWindowQuitProc));
        }
      }
    } quit_guard(primary_hwnd);

    // Show the window
    window->Show();
    window->Focus();

    return Run();
  }

  void Quit(int exit_code) {
    if (app_->running_) {
      PostQuitMessage(exit_code);
      return;
    }
    // Someone else runs the loop (a Flutter runner, a host pumping it by
    // hand): Run() will not return to emit this, and the host ends the
    // process on WM_QUIT.
    ApplicationExitingEvent event(exit_code);
    app_->Emit(event);

    // Destroy the windows before the loop ends. Otherwise the host tears them
    // down after it, and a Flutter runner does that wrongly: ~FlutterWindow
    // destroys its view controller while the top-level window is still alive,
    // the destroyed Flutter view sends WM_PARENTNOTIFY to that window, and its
    // handler calls into the half-destroyed controller (an access violation in
    // flutter_windows.dll that skips the engine's shutdown). Destroying the
    // window first takes the runner's own path: OnDestroy releases the
    // controller, and the engine shuts down while messages are still pumped.
    // Posted rather than done inline: with merged platform and UI threads this
    // call is inside a Dart FFI call, and a Flutter engine must not be shut
    // down under its own running isolate.
    pending_exit_code_ = exit_code;
    if (quit_posted_) {
      return;
    }
    quit_posted_ = true;
    const bool posted = RunOnMainThread([this] {
      DestroyThreadWindows();
      // Last: a window procedure may post WM_QUIT with its own code when it is
      // destroyed (the Flutter runner's does, with 0), and the last one wins.
      PostQuitMessage(pending_exit_code_);
      quit_posted_ = false;
    });
    if (!posted) {
      quit_posted_ = false;
      DestroyThreadWindows();
      PostQuitMessage(exit_code);
    }
  }

  bool ApplyWindowIcons(HICON big_icon, HICON small_icon) {
    // Windows has no application-wide icon besides the executable's resource:
    // set it on every top-level window of this process.
    struct Icons {
      HICON big_icon, small_icon;
      int windows;
    } icons{big_icon, small_icon, 0};
    ::EnumWindows(
        [](HWND hwnd, LPARAM data) -> BOOL {
          DWORD process = 0;
          GetWindowThreadProcessId(hwnd, &process);
          if (process != GetCurrentProcessId() || GetWindow(hwnd, GW_OWNER)) return TRUE;
          auto* icons = reinterpret_cast<Icons*>(data);
          SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icons->big_icon));
          SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icons->small_icon));
          ++icons->windows;
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&icons));
    if (!icons.windows) {
      if (big_icon) DestroyIcon(big_icon);
      if (small_icon) DestroyIcon(small_icon);
      return false;
    }
    // The windows now hold the new icons; the ones this replaced are free.
    if (big_icon_) DestroyIcon(big_icon_);
    if (small_icon_) DestroyIcon(small_icon_);
    big_icon_ = big_icon;
    small_icon_ = small_icon;
    return true;
  }

  bool SetIcon(const std::string& icon_path) {
    if (icon_path.empty()) {
      return false;
    }
    const std::wstring path = StringToWString(icon_path);
    // The big icon is the one Alt+Tab and the taskbar use, the small one the
    // title bar's; each loaded at the size the system asks for.
    auto load = [&path](int width, int height) {
      return static_cast<HICON>(
          LoadImageW(nullptr, path.c_str(), IMAGE_ICON, width, height, LR_LOADFROMFILE));
    };
    HICON big_icon = load(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    HICON small_icon = load(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    if (!big_icon || !small_icon) {
      const DWORD err = GetLastError();
      NATIVEAPI_LOG_WARN("Application",
                         "LoadImageW failed for '" << icon_path << "', error=" << err);
      if (big_icon) DestroyIcon(big_icon);
      if (small_icon) DestroyIcon(small_icon);
      return false;
    }
    return ApplyWindowIcons(big_icon, small_icon);
  }

  bool SetIconImage(std::shared_ptr<Image> image) {
    if (!image) {
      return ResetIcon();
    }
    HICON big_icon =
        ImageToHICON(image.get(), GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    HICON small_icon =
        ImageToHICON(image.get(), GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    if (!big_icon || !small_icon) {
      if (big_icon) DestroyIcon(big_icon);
      if (small_icon) DestroyIcon(small_icon);
      return false;
    }
    return ApplyWindowIcons(big_icon, small_icon);
  }

  bool ResetIcon() {
    ::EnumWindows(
        [](HWND hwnd, LPARAM) -> BOOL {
          DWORD process = 0;
          GetWindowThreadProcessId(hwnd, &process);
          if (process != GetCurrentProcessId() || GetWindow(hwnd, GW_OWNER)) return TRUE;
          SendMessageW(hwnd, WM_SETICON, ICON_BIG, 0);
          SendMessageW(hwnd, WM_SETICON, ICON_SMALL, 0);
          return TRUE;
        },
        0);
    if (big_icon_) {
      DestroyIcon(big_icon_);
      big_icon_ = nullptr;
    }
    if (small_icon_) {
      DestroyIcon(small_icon_);
      small_icon_ = nullptr;
    }
    return true;
  }

  bool SetDockIconVisible(bool visible) {
    // Windows doesn't have a dock, so this is a no-op
    return true;
  }

  bool SetProgressBar(double progress) {
#ifdef NATIVEAPI_EXCLUDE_WINDOW_TASKBAR
    (void)progress;
    return false;
#else
    HWND hwnd = TaskbarTargetWindow();
    if (!hwnd) {
      return false;
    }
    return detail::ApplyApplicationProgressToWindow(hwnd, progress);
#endif
  }

  bool SetBadgeLabel(const std::string& label) {
#ifdef NATIVEAPI_EXCLUDE_WINDOW_TASKBAR
    (void)label;
    return false;
#else
    HWND hwnd = TaskbarTargetWindow();
    if (!hwnd) {
      return false;
    }

    HICON icon = nullptr;
    std::wstring description;
    if (!label.empty()) {
      description = StringToWString(label);
      icon = CreateBadgeIcon(description.substr(0, 3));
      if (!icon) {
        return false;
      }
    }

    const bool ok = detail::ApplyApplicationOverlayIconToWindow(hwnd, icon, description);
    if (ok) {
      badge_label_ = label;
    }
    return ok;
#endif
  }

  std::string GetBadgeLabel() const { return badge_label_; }

  std::string GetSystemLocale() const {
    wchar_t locale_name[LOCALE_NAME_MAX_LENGTH] = {0};
    if (GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) <= 0) {
      return "";
    }
    return detail::NormalizeBcp47Locale(WStringToString(locale_name));
  }

  std::vector<std::string> GetPreferredLanguages() const {
    std::vector<std::string> raw;
    ULONG num_languages = 0;
    ULONG buffer_size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_languages, nullptr, &buffer_size) &&
        buffer_size > 1) {
      std::vector<wchar_t> buffer(buffer_size, L'\0');
      if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num_languages, buffer.data(),
                                      &buffer_size)) {
        const wchar_t* cursor = buffer.data();
        const wchar_t* end =
            buffer.data() + std::min<size_t>(static_cast<size_t>(buffer_size), buffer.size());
        while (cursor < end && *cursor != L'\0') {
          const wchar_t* nul = std::find(cursor, end, L'\0');
          const size_t len = static_cast<size_t>(nul - cursor);
          if (len > 0) {
            raw.push_back(WStringToString(std::wstring(cursor, len)));
          }
          if (nul == end) {
            break;
          }
          cursor = nul + 1;
        }
      }
    }
    auto languages = detail::NormalizePreferredLanguages(raw);
    if (!languages.empty()) {
      return languages;
    }
    return detail::NormalizePreferredLanguages({}, GetSystemLocale());
  }

  bool SetBrightness(Brightness brightness) {
    application_brightness.store(brightness);
    BOOL dark;
    switch (brightness) {
      case Brightness::Light:
        dark = FALSE;
        break;
      case Brightness::Dark:
        dark = TRUE;
        break;
      case Brightness::System:
      default:
        dark = SystemPrefersDark() ? TRUE : FALSE;
        break;
    }

    struct ThemeUpdate {
      BOOL dark;
      bool ok = true;
    } update{dark};
    // Enumerate this application's actual top-level HWNDs directly. GetAll()
    // includes other processes and creates wrappers; message-only menu hosts
    // have no DWM frame and must not participate in this update.
    EnumWindows(
        [](HWND hwnd, LPARAM data) -> BOOL {
          DWORD process_id = 0;
          GetWindowThreadProcessId(hwnd, &process_id);
          if (process_id != GetCurrentProcessId())
            return TRUE;
          // Preserve per-window brightness overrides.
          if (GetWindowBrightnessOverride(hwnd) != Brightness::System)
            return TRUE;
          auto& update = *reinterpret_cast<ThemeUpdate*>(data);
          HRESULT hr = DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &update.dark,
                                             sizeof(update.dark));
          if (FAILED(hr)) {
            hr = DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1,
                                       &update.dark, sizeof(update.dark));
          }
          update.ok = update.ok && SUCCEEDED(hr);
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&update));
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
    XamlView::SyncAllWindowBrightnesses();
#endif
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
    detail::NotifySystemColorsApplicationAppearanceChanged();
#endif
    return update.ok;
  }

  Brightness GetSystemBrightness() const {
    return SystemPrefersDark() ? Brightness::Dark : Brightness::Light;
  }

  void StartEventMonitoring() {
    if (monitoring_started_) {
      return;
    }
    monitoring_started_ = true;
    last_system_brightness_ = GetSystemBrightness();
    last_system_locale_ = GetSystemLocale();
    const wchar_t* kClassName = L"NativeApiApplicationThemeWindow";
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ThemeWndProc;
    wc.hInstance = hinstance_;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
    // Top-level hidden window (not HWND_MESSAGE) so it receives broadcast
    // WM_SETTINGCHANGE, WM_QUERYENDSESSION, and WM_WTSSESSION_CHANGE.
    theme_hwnd_ = CreateWindowExW(0, kClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                                  hinstance_, this);
    if (!theme_hwnd_) {
      NATIVEAPI_LOG_WARN("Application",
                         "CreateWindowExW for theme monitor failed, error=" << GetLastError());
    } else {
      detail::MarkInternalWindow(theme_hwnd_);
      RegisterSessionNotifications();
    }

    auto lifetime = std::make_shared<std::atomic<bool>>(true);
    {
      std::lock_guard<std::mutex> lock(g_app_activation_mutex);
      activation_lifetime_ = lifetime;
      g_app_activation_target = app_;
      g_app_activation_lifetime = lifetime;
      g_app_last_active = app_->IsActive();
      g_app_has_active_state = true;
    }
    // System-wide foreground hook detects transitions both into and out of this
    // process; process-scoped destroy hook catches the case where the last
    // foreground window of this process is destroyed without a foreground swap.
    foreground_hook_ =
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                        ApplicationActivationWinEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    destroy_hook_ =
        SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_DESTROY, nullptr,
                        ApplicationActivationWinEventProc, GetCurrentProcessId(), 0,
                        WINEVENT_OUTOFCONTEXT);
  }

  void StopEventMonitoring() {
    if (!monitoring_started_) {
      return;
    }
    monitoring_started_ = false;
    {
      std::lock_guard<std::mutex> lock(g_app_activation_mutex);
      if (activation_lifetime_) {
        activation_lifetime_->store(false);
        activation_lifetime_.reset();
      }
      if (g_app_activation_target == app_) {
        g_app_activation_target = nullptr;
        g_app_activation_lifetime.reset();
        g_app_last_active = false;
        g_app_has_active_state = false;
      }
    }
    if (foreground_hook_) {
      UnhookWinEvent(foreground_hook_);
      foreground_hook_ = nullptr;
    }
    if (destroy_hook_) {
      UnhookWinEvent(destroy_hook_);
      destroy_hook_ = nullptr;
    }
    UnregisterSessionNotifications();
    if (theme_hwnd_) {
      DestroyWindow(theme_hwnd_);
      theme_hwnd_ = nullptr;
    }
  }

  bool SetMenuBar(std::shared_ptr<Menu> menu) {
    if (!menu) {
      return false;
    }

    // Get the primary window
    auto primary_window = app_->GetPrimaryWindow();
    if (!primary_window) {
      return false;
    }

    // Get the native window handle
    HWND hwnd = static_cast<HWND>(primary_window->GetNativeObject());
    if (!hwnd) {
      return false;
    }

    // Get the native menu handle
    HMENU hmenu = static_cast<HMENU>(menu->GetNativeObject());
    if (!hmenu) {
      return false;
    }

    // Set the menu for the window
    SetMenu(hwnd, hmenu);

    return true;
  }

  void CleanupEventMonitoring() {
    StopEventMonitoring();
    // Clean up Windows-specific event monitoring
    single_instance_.ReleaseLock();

    CoUninitialize();
  }

  bool RequestSingleInstanceLock(const std::string& identifier,
                                 const std::vector<std::string>& arguments) {
    return single_instance_.RequestLock(
        identifier, arguments,
        [this](std::vector<std::string> args, std::string cwd) {
          app_->NotifySecondInstance(std::move(args), std::move(cwd));
        });
  }

  bool HasSingleInstanceLock() const { return single_instance_.HasLock(); }

  void ReleaseSingleInstanceLock() { single_instance_.ReleaseLock(); }

 private:
  static LRESULT CALLBACK ThemeWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return DefWindowProcW(hwnd, msg, wp, lp);
    }
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && msg == WM_SETTINGCHANGE) {
      const wchar_t* section = reinterpret_cast<const wchar_t*>(lp);
      if (!section || _wcsicmp(section, L"ImmersiveColorSet") == 0) {
        Brightness current = self->GetSystemBrightness();
        if (current != self->last_system_brightness_) {
          self->last_system_brightness_ = current;
          if (application_brightness.load() == Brightness::System) {
            self->SetBrightness(Brightness::System);
          }
          self->app_->Emit<ApplicationSystemBrightnessChangedEvent>(current);
        }
      }
      if (!section || _wcsicmp(section, L"intl") == 0) {
        std::string current_locale = self->GetSystemLocale();
        if (!current_locale.empty() && current_locale != self->last_system_locale_) {
          self->last_system_locale_ = current_locale;
          self->app_->Emit<ApplicationLocaleChangedEvent>(std::move(current_locale));
        }
      }
    } else if (self && msg == WM_QUERYENDSESSION) {
      const SystemShutdownReason reason =
          (lp & ENDSESSION_LOGOFF) != 0 ? SystemShutdownReason::Logoff
                                        : SystemShutdownReason::Shutdown;
      self->app_->Emit<ApplicationSystemShutdownEvent>(reason);
      return DefWindowProcW(hwnd, msg, wp, lp);
    } else if (self && msg == WM_WTSSESSION_CHANGE) {
      static constexpr std::pair<WPARAM, SystemSessionChangeReason> kReasons[] = {
          {WTS_CONSOLE_CONNECT, SystemSessionChangeReason::ConsoleConnect},
          {WTS_CONSOLE_DISCONNECT, SystemSessionChangeReason::ConsoleDisconnect},
          {WTS_REMOTE_CONNECT, SystemSessionChangeReason::RemoteConnect},
          {WTS_REMOTE_DISCONNECT, SystemSessionChangeReason::RemoteDisconnect},
          {WTS_SESSION_LOGON, SystemSessionChangeReason::SessionLogon},
          {WTS_SESSION_LOGOFF, SystemSessionChangeReason::SessionLogoff},
          {WTS_SESSION_LOCK, SystemSessionChangeReason::SessionLock},
          {WTS_SESSION_UNLOCK, SystemSessionChangeReason::SessionUnlock},
          {WTS_SESSION_REMOTE_CONTROL, SystemSessionChangeReason::RemoteControl},
      };
      SystemSessionChangeReason reason = SystemSessionChangeReason::Unknown;
      for (const auto& [code, mapped] : kReasons) {
        if (wp == code) {
          reason = mapped;
          break;
        }
      }
      self->app_->Emit<ApplicationSystemSessionChangedEvent>(reason, static_cast<int>(lp));
      return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  void RegisterSessionNotifications() {
    if (!theme_hwnd_ || wts_registered_) {
      return;
    }
    if (!wtsapi32_) {
      wtsapi32_ = LoadLibraryW(L"wtsapi32.dll");
    }
    if (!wtsapi32_) {
      NATIVEAPI_LOG_WARN("Application",
                         "LoadLibraryW(wtsapi32.dll) failed, error=" << GetLastError());
      return;
    }
    using RegisterFn = BOOL(WINAPI*)(HWND, DWORD);
    auto fn = reinterpret_cast<RegisterFn>(
        GetProcAddress(wtsapi32_, "WTSRegisterSessionNotification"));
    if (!fn) {
      NATIVEAPI_LOG_WARN("Application", "WTSRegisterSessionNotification not found in wtsapi32.dll");
      return;
    }
    if (fn(theme_hwnd_, NOTIFY_FOR_THIS_SESSION)) {
      wts_registered_ = true;
    } else {
      NATIVEAPI_LOG_WARN("Application",
                         "WTSRegisterSessionNotification failed, error=" << GetLastError());
    }
  }

  void UnregisterSessionNotifications() {
    if (wts_registered_ && theme_hwnd_ && wtsapi32_) {
      using UnregisterFn = BOOL(WINAPI*)(HWND);
      auto fn = reinterpret_cast<UnregisterFn>(
          GetProcAddress(wtsapi32_, "WTSUnRegisterSessionNotification"));
      if (fn) {
        fn(theme_hwnd_);
      }
    }
    wts_registered_ = false;
    if (wtsapi32_) {
      FreeLibrary(wtsapi32_);
      wtsapi32_ = nullptr;
    }
  }

  Application* app_;
  HINSTANCE hinstance_;
  detail::SingleInstanceWindows single_instance_;
  bool monitoring_started_ = false;
  HWND theme_hwnd_ = nullptr;
  HMODULE wtsapi32_ = nullptr;
  bool wts_registered_ = false;
  HWINEVENTHOOK foreground_hook_ = nullptr;
  HWINEVENTHOOK destroy_hook_ = nullptr;
  std::shared_ptr<std::atomic<bool>> activation_lifetime_;
  Brightness last_system_brightness_ = Brightness::System;
  std::string last_system_locale_;
  std::string badge_label_;
  // SetIcon()'s icons, held by the windows they were set on.
  HICON big_icon_ = nullptr;
  HICON small_icon_ = nullptr;
  bool quit_posted_ = false;
  int pending_exit_code_ = 0;

  // Destroys the calling thread's top-level windows. DestroyWindow, not
  // WM_CLOSE: a close handler must not veto a quit.
  // Message-only windows (the dispatcher's, the menu and shortcut hosts) are
  // not enumerated and stay.
  static void DestroyThreadWindows() {
    std::vector<HWND> windows;
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND hwnd, LPARAM data) -> BOOL {
          reinterpret_cast<std::vector<HWND>*>(data)->push_back(hwnd);
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    // Destroying an owner takes its owned windows with it; the rest may be gone
    // by the time their turn comes.
    for (HWND hwnd : windows) {
      if (IsWindow(hwnd)) {
        DestroyWindow(hwnd);
      }
    }
  }

  // Taskbar progress and overlays are per window; use the primary window, or
  // the first known window when none has been designated.
  HWND TaskbarTargetWindow() {
    auto window = app_->GetPrimaryWindow();
    if (!window) {
      auto all = WindowManager::GetInstance().GetAll();
      if (!all.empty()) {
        window = all.front();
      }
    }
    if (!window) {
      return nullptr;
    }
    HWND hwnd = static_cast<HWND>(window->GetNativeObject());
    return (hwnd && IsWindow(hwnd)) ? hwnd : nullptr;
  }
};

std::optional<std::string> Application::GetEnvironmentValue(const std::string& name) const {
  if (name.empty() || name.find_first_of("=\0", 0, 2) != std::string::npos) return std::nullopt;
  const auto key = StringToWString(name);
  if (key.empty()) return std::nullopt;
  std::wstring value(256, L'\0');
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    const DWORD size = GetEnvironmentVariableW(key.c_str(), value.data(),
                                                static_cast<DWORD>(value.size()));
    if (size == 0 && GetLastError() != ERROR_SUCCESS) return std::nullopt;
    if (size < value.size()) {
      value.resize(size);
      return WideToUtf8(value);
    }
    value.resize(size);
  }
}

bool Application::SetIdentifier(const std::string& identifier) {
  constexpr size_t kMaxAumidUtf16Length = 128;
  // Guard empty, embedded NUL, ASCII space, and oversized UTF-8 inputs before conversion.
  if (identifier.empty() || identifier.find('\0') != std::string::npos ||
      identifier.find(' ') != std::string::npos ||
      identifier.size() > kMaxAumidUtf16Length * 4) {
    return false;
  }

  const int wide_len = MultiByteToWideChar(
      CP_UTF8, MB_ERR_INVALID_CHARS, identifier.data(),
      static_cast<int>(identifier.size()), nullptr, 0);
  if (wide_len <= 0 || static_cast<size_t>(wide_len) > kMaxAumidUtf16Length) {
    return false;
  }

  std::wstring wide(static_cast<size_t>(wide_len), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, identifier.data(),
                          static_cast<int>(identifier.size()), wide.data(),
                          wide_len) != wide_len) {
    return false;
  }

  return SUCCEEDED(SetCurrentProcessExplicitAppUserModelID(wide.c_str()));
}

std::string Application::GetIdentifier() const {
  PWSTR app_id = nullptr;
  const HRESULT hr = GetCurrentProcessExplicitAppUserModelID(&app_id);
  if (FAILED(hr) || !app_id) {
    if (app_id) {
      CoTaskMemFree(app_id);
    }
    return "";
  }
  std::string result = WideToUtf8(app_id);
  CoTaskMemFree(app_id);
  return result;
}

Application::Application()
    : initialized_(true), running_(false), exit_code_(0), pimpl_(std::make_unique<Impl>(this)) {
  // Perform platform-specific initialization automatically
  pimpl_->Initialize();

  // Emit application started event
  Emit<ApplicationStartedEvent>();
}

Application::~Application() {
  ReleaseSingleInstanceLock();
  ShutdownEmitter();
  InvalidateQuitRequest();
  // Release the primary window (and any WinUI 3 XAML Island / view tree it
  // owns) before CleanupEventMonitoring() calls CoUninitialize().
  primary_window_.reset();
  // Clean up platform-specific event monitoring
  pimpl_->CleanupEventMonitoring();
}

int Application::Run() {
  return pimpl_->RunWithLifecycle([this] { return pimpl_->Run(); });
}

int Application::Run(std::shared_ptr<Window> window) {
  if (!window) {
    return -1;
  }
  return pimpl_->RunWithLifecycle([this, window = std::move(window)] {
    return pimpl_->Run(window);
  });
}

void Application::Quit(int exit_code) {
  RequestQuit(exit_code);
}

void Application::PerformQuit(int exit_code) {
  pimpl_->Quit(exit_code);
}

bool Application::IsRunning() const {
  return running_;
}

bool Application::IsSingleInstance() const {
  return HasSingleInstanceLock();
}

bool Application::RequestSingleInstanceLock(const std::string& identifier,
                                            const std::vector<std::string>& arguments) {
  return pimpl_->RequestSingleInstanceLock(identifier, arguments);
}

bool Application::HasSingleInstanceLock() const {
  return pimpl_->HasSingleInstanceLock();
}

void Application::ReleaseSingleInstanceLock() {
  pimpl_->ReleaseSingleInstanceLock();
}

// No application-level hiding here; see Application::Hide().
bool Application::Show() {
  return false;
}

bool Application::Hide() {
  return false;
}

bool Application::IsVisible() const {
  return true;
}

bool Application::SetIcon(const std::string& icon_path) {
  return pimpl_->SetIcon(icon_path);
}

bool Application::SetIconImage(std::shared_ptr<Image> image) {
  return pimpl_->SetIconImage(std::move(image));
}

bool Application::ResetIcon() {
  return pimpl_->ResetIcon();
}

bool Application::SetTerminateAfterLastWindowClosed(bool is_enabled) {
  pimpl_->terminate_after_close = is_enabled;
  return true;
}

bool Application::ShouldTerminateAfterLastWindowClosed() const {
  return pimpl_->terminate_after_close;
}

bool Application::IsActive() const {
  DWORD process = 0;
  HWND window = GetForegroundWindow();
  return window && GetWindowThreadProcessId(window, &process) && process == GetCurrentProcessId();
}

ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  return IsActive() ? ApplicationLifecyclePhase::Active : ApplicationLifecyclePhase::Inactive;
}

bool Application::Deactivate() { return false; }

bool Application::SetDockIconVisible(bool visible) {
  return pimpl_->SetDockIconVisible(visible);
}

bool Application::SetProgressBar(double progress) {
  return pimpl_->SetProgressBar(progress);
}

bool Application::SetBadgeLabel(const std::string& label) {
  return pimpl_->SetBadgeLabel(label);
}

std::string Application::GetBadgeLabel() const {
  return pimpl_->GetBadgeLabel();
}

bool Application::SetBrightness(Brightness brightness) {
  return pimpl_->SetBrightness(brightness);
}

Brightness Application::GetSystemBrightness() const {
  return pimpl_->GetSystemBrightness();
}

std::string Application::GetSystemLocale() const {
  return pimpl_->GetSystemLocale();
}

std::vector<std::string> Application::GetPreferredLanguages() const {
  return pimpl_->GetPreferredLanguages();
}

bool Application::SetMenuBar(std::shared_ptr<Menu> menu) {
  return pimpl_->SetMenuBar(menu);
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return primary_window_;
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  primary_window_ = window;
}

std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  auto& window_manager = WindowManager::GetInstance();
  return window_manager.GetAll();
}

FrontmostApplication Application::GetFrontmostApplication() const {
  FrontmostApplication info;
  HWND foreground = GetForegroundWindow();
  if (!foreground) {
    return info;
  }
  DWORD pid = 0;
  GetWindowThreadProcessId(foreground, &pid);
  if (pid == 0) {
    return info;
  }
  info.process_id = static_cast<size_t>(pid);
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (process) {
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    if (QueryFullProcessImageNameW(process, 0, path.data(), &size) && size > 0) {
      path.resize(size);
      std::filesystem::path image_path(path);
      info.identifier = WStringToString(image_path.filename().wstring());
      info.name = WStringToString(image_path.stem().wstring());
    }
    CloseHandle(process);
  }
  return info;
}

namespace {

std::shared_ptr<Image> IconHandleToImage(HICON hicon) {
  if (!hicon) return nullptr;
  const int width = GetSystemMetrics(SM_CXICON);
  const int height = GetSystemMetrics(SM_CYICON);
  if (width <= 0 || height <= 0) return nullptr;

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;  // top-down BGRA
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  HDC screen_dc = GetDC(nullptr);
  HDC mem_dc = CreateCompatibleDC(screen_dc);
  HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (screen_dc) ReleaseDC(nullptr, screen_dc);
  if (!mem_dc || !dib || !bits) {
    if (dib) DeleteObject(dib);
    if (mem_dc) DeleteDC(mem_dc);
    return nullptr;
  }
  std::memset(bits, 0, static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
  HGDIOBJ old = SelectObject(mem_dc, dib);
  DrawIconEx(mem_dc, 0, 0, hicon, width, height, 0, nullptr, DI_NORMAL);
  SelectObject(mem_dc, old);
  auto img = detail::CreateImageFromBgraPixels(static_cast<const uint8_t*>(bits), width, height,
                                               width * 4, "PNG");
  DeleteObject(dib);
  DeleteDC(mem_dc);
  return img;
}

std::shared_ptr<Image> ExtractShellIconForPath(const std::wstring& path) {
  if (path.empty()) return nullptr;
  SHFILEINFOW sfi{};
  if (!SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) ||
      !sfi.hIcon) {
    return nullptr;
  }
  auto img = IconHandleToImage(sfi.hIcon);
  DestroyIcon(sfi.hIcon);
  return img;
}

std::string ReadFileDisplayName(const std::wstring& path) {
  DWORD handle = 0;
  const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
  if (size > 0) {
    std::vector<BYTE> buf(size);
    if (GetFileVersionInfoW(path.c_str(), 0, size, buf.data())) {
      struct LangCodePage {
        WORD language;
        WORD code_page;
      };
      LangCodePage* translate = nullptr;
      UINT translate_len = 0;
      if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation",
                         reinterpret_cast<LPVOID*>(&translate), &translate_len) &&
          translate && translate_len >= sizeof(LangCodePage)) {
        for (const wchar_t* field : {L"FileDescription", L"ProductName"}) {
          wchar_t subblock[128]{};
          swprintf(subblock, 128, L"\\StringFileInfo\\%04x%04x\\%ls", translate[0].language,
                   translate[0].code_page, field);
          wchar_t* val = nullptr;
          UINT val_len = 0;
          if (VerQueryValueW(buf.data(), subblock, reinterpret_cast<LPVOID*>(&val), &val_len) &&
              val && val_len > 1) {
            std::string str = WStringToString(std::wstring(val));
            if (!str.empty()) return str;
          }
        }
      }
    }
  }
  std::filesystem::path p(path);
  return WStringToString(p.stem().wstring());
}

std::wstring LowerWide(std::wstring s) {
  std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return towlower(c); });
  return s;
}

}  // namespace

std::vector<std::shared_ptr<RunningApplication>> Application::GetRunningApplications() const {
  struct Collector {
    DWORD foreground = 0;
    std::unordered_set<DWORD> seen;
    std::vector<std::shared_ptr<RunningApplication>> apps;
  } collector;
  if (HWND fg = GetForegroundWindow()) {
    GetWindowThreadProcessId(fg, &collector.foreground);
  }
  ::EnumWindows(
      [](HWND hwnd, LPARAM param) -> BOOL {
        auto& col = *reinterpret_cast<Collector*>(param);
        if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) ||
            (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
          return TRUE;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        wchar_t title[512]{};
        if (!pid || !GetWindowTextW(hwnd, title, 512) || !col.seen.insert(pid).second) {
          return TRUE;
        }
        detail::RunningApplicationData data;
        data.pid = static_cast<uint32_t>(pid);
        data.name = WStringToString(title);
        data.frontmost = (pid == col.foreground);
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process) {
          std::wstring path(32768, L'\0');
          DWORD sz = static_cast<DWORD>(path.size());
          if (QueryFullProcessImageNameW(process, 0, path.data(), &sz) && sz > 0) {
            path.resize(sz);
            std::filesystem::path fs_path(path);
            data.identifier = WStringToString(fs_path.filename().wstring());
            data.icon = ExtractShellIconForPath(path);
          }
          CloseHandle(process);
        }
        col.apps.push_back(MakeRunningApplication(std::move(data)));
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&collector));
  return collector.apps;
}

ApplicationMetadata Application::ResolveAppMetadata(const std::string& identifier_or_path) const {
  ApplicationMetadata meta;
  if (identifier_or_path.empty()) return meta;

  std::wstring winput = StringToWString(identifier_or_path);
  std::wstring resolved_path;

  if (GetFileAttributesW(winput.c_str()) != INVALID_FILE_ATTRIBUTES) {
    resolved_path = winput;
  } else {
    // Search running processes for a matching executable filename or path.
    struct SearchState {
      std::wstring target_lower;
      std::wstring found_path;
    } state{LowerWide(winput), {}};
    ::EnumWindows(
        [](HWND hwnd, LPARAM param) -> BOOL {
          auto& st = *reinterpret_cast<SearchState*>(param);
          if (!st.found_path.empty()) return FALSE;
          DWORD pid = 0;
          GetWindowThreadProcessId(hwnd, &pid);
          if (!pid) return TRUE;
          HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
          if (!proc) return TRUE;
          std::wstring path(32768, L'\0');
          DWORD sz = static_cast<DWORD>(path.size());
          if (QueryFullProcessImageNameW(proc, 0, path.data(), &sz) && sz > 0) {
            path.resize(sz);
            std::filesystem::path p(path);
            if (LowerWide(path) == st.target_lower ||
                LowerWide(p.filename().wstring()) == st.target_lower ||
                LowerWide(p.stem().wstring()) == st.target_lower) {
              st.found_path = path;
              CloseHandle(proc);
              return FALSE;
            }
          }
          CloseHandle(proc);
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&state));
    if (!state.found_path.empty()) {
      resolved_path = state.found_path;
    } else {
      wchar_t searched[32768]{};
      if (SearchPathW(nullptr, winput.c_str(), L".exe", 32768, searched, nullptr) > 0) {
        resolved_path = searched;
      }
    }
  }

  if (resolved_path.empty()) {
    return meta;
  }
  std::filesystem::path fs_path(resolved_path);
  meta.identifier = WStringToString(fs_path.filename().wstring());
  meta.name = ReadFileDisplayName(resolved_path);
  meta.icon = ExtractShellIconForPath(resolved_path);
  return meta;
}

static void ScheduleMonitoringSync(Application* app, bool start, std::function<void()> fn) {
  if (IsMainThread()) {
    fn();
  } else {
    (void)RunOnMainThread(std::move(fn));
  }
  (void)app;
  (void)start;
}

void Application::StartEventListening() {
  ScheduleMonitoringSync(
      this, true, CreateGuardedCallback<>(std::function<void()>([this] {
        if (pimpl_ && GetTotalListenerCount() > 0) pimpl_->StartEventMonitoring();
      })));
}

void Application::StopEventListening() {
  ScheduleMonitoringSync(
      this, false, CreateGuardedCallback<>(std::function<void()>([this] {
        if (pimpl_ && GetTotalListenerCount() == 0) pimpl_->StopEventMonitoring();
      })));
}

}  // namespace nativeapi
