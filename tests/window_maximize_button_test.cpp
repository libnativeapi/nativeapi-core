// SetMaximizeButtonBounds() (#70). Windows: the window answers WM_NCHITTEST
// with HTMAXBUTTON over the app's button (Windows 11 shows snap layouts on
// it), a content child steps aside there, and the non-client mouse messages
// over it reach the content as client messages. Messages are sent to the
// windows directly, so no input; the window is shown without activation at
// the bottom of the Z order, since child hit testing skips hidden windows.
// Elsewhere: unsupported.
#include "nativeapi.h"
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace nativeapi;

namespace {
int failures = 0;
void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  failures += !ok;
}
bool IsEmpty(nativeapi::Rectangle r) {
  return r.x == 0 && r.y == 0 && r.width == 0 && r.height == 0;
}

#ifdef _WIN32
struct Received {
  UINT message;
  WPARAM keys;
  int x, y;
};
std::vector<Received> received;
bool capture_on_press = false;
bool track_mouse_leave = false;
bool content_tracking_leave = false;
bool handle_setcursor = false;
int setcursor_client_hits = 0;
Window* clear_bounds_window = nullptr;
UINT clear_bounds_on_message = 0;

void PumpMouseLeaveMessages(HWND hwnd) {
  MSG msg;
  while (PeekMessageW(&msg, hwnd, WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE)) {
    if (msg.message == WM_QUIT) {
      PostQuitMessage(static_cast<int>(msg.wParam));
      break;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

LRESULT CALLBACK ContentProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  if (message == WM_MOUSEMOVE || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP ||
      message == WM_MOUSELEAVE)
    received.push_back({message, wp, static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp))});
  if (clear_bounds_window && clear_bounds_on_message == message) {
    Window* target_window = clear_bounds_window;
    clear_bounds_window = nullptr;
    clear_bounds_on_message = 0;
    target_window->SetMaximizeButtonBounds({0, 0, 0, 0});
  }
  // Flutter arms TrackMouseEvent(TME_LEAVE) on WM_MOUSEMOVE and resets on
  // WM_MOUSELEAVE. While the cursor is over HTMAXBUTTON (where the child
  // returned HTTRANSPARENT), Win32 immediately posts WM_MOUSELEAVE.
  if (track_mouse_leave && message == WM_MOUSEMOVE && !content_tracking_leave) {
    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, 0};
    content_tracking_leave = TrackMouseEvent(&tme) != FALSE;
  }
  if (message == WM_MOUSELEAVE) content_tracking_leave = false;
  if (handle_setcursor && message == WM_SETCURSOR && LOWORD(lp) == HTCLIENT) {
    ++setcursor_client_hits;
    return TRUE;
  }
  // Flutter captures on a left press and releases on up. Its pointer must
  // survive leaving the non-client maximize area during that drag.
  if (capture_on_press && message == WM_LBUTTONDOWN) SetCapture(hwnd);
  if (capture_on_press && message == WM_LBUTTONUP && GetCapture() == hwnd) ReleaseCapture();
  return DefWindowProcW(hwnd, message, wp, lp);
}

// --serve: a window for a real-pointer check (tools/gui/core_window_snap_layout_test.ps1).
// Prints the button's screen rectangle, then logs what the content receives.
LRESULT CALLBACK LoggingContentProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
  static bool serve_tracking = false;
  if (message == WM_MOUSEMOVE && !serve_tracking) {
    TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
    serve_tracking = TrackMouseEvent(&track) != FALSE;
  } else if (message == WM_MOUSELEAVE) {
    serve_tracking = false;
  }
  const char* name = message == WM_MOUSEMOVE     ? "WM_MOUSEMOVE"
                     : message == WM_MOUSELEAVE  ? "WM_MOUSELEAVE"
                     : message == WM_LBUTTONDOWN ? "WM_LBUTTONDOWN"
                     : message == WM_LBUTTONUP   ? "WM_LBUTTONUP"
                                                 : nullptr;
  // Moves in the title band (where the button is), each new point once.
  const int x = static_cast<short>(LOWORD(lp)), y = static_cast<short>(HIWORD(lp));
  static UINT last_message = 0;
  static int last_x = -1, last_y = -1;
  const bool repeat = message == last_message && x == last_x && y == last_y;
  if (name && !repeat && (message != WM_MOUSEMOVE || y < 100))
    std::cout << "CONTENT " << name << " " << x << " " << y << std::endl;
  last_message = message;
  last_x = x;
  last_y = y;
  return DefWindowProcW(hwnd, message, wp, lp);
}

int Serve() {
  SetProcessDPIAware();
  Window window;
  window.SetTitle("nativeapi snap layout");
  window.SetBounds({200, 200, 720, 420});
  window.SetTitleBarStyle(TitleBarStyle::Hidden);
  auto root = static_cast<HWND>(window.GetNativeObject());
  WNDCLASSW cls = {};
  cls.lpfnWndProc = LoggingContentProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
  cls.hbrBackground = static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH));
  cls.lpszClassName = L"NativeApiSnapLayoutContent";
  RegisterClassW(&cls);
  RECT client;
  GetClientRect(root, &client);
  CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, client.right,
                  client.bottom, root, nullptr, cls.hInstance, nullptr);
  window.Show();
  const double scale = GetDpiForWindow(root) / 96.0;
  const nativeapi::Rectangle button = {client.right / scale - 146, 0, 46, 32};
  if (!window.SetMaximizeButtonBounds(button)) {
    std::cout << "FAIL SetMaximizeButtonBounds" << std::endl;
    return 1;
  }
  POINT origin = {0, 0};
  ClientToScreen(root, &origin);
  // The button in the content window's own (physical) coordinates, which its
  // log uses.
  std::cout << "BUTTON_CONTENT " << std::lround(button.x * scale) << " "
            << std::lround(button.y * scale) << " " << std::lround(button.width * scale) << " "
            << std::lround(button.height * scale) << std::endl;
  std::cout << "READY " << std::lround(origin.x + button.x * scale) << " "
            << std::lround(origin.y + button.y * scale) << " " << std::lround(button.width * scale)
            << " " << std::lround(button.height * scale) << std::endl;
  const auto end = GetTickCount64() + 60000;
  while (GetTickCount64() < end && IsWindow(root)) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    std::cout << std::flush;
    Sleep(10);
  }
  return 0;
}

LPARAM ScreenPoint(HWND root, double scale, double x, double y) {
  POINT p = {static_cast<LONG>(std::lround(x * scale)), static_cast<LONG>(std::lround(y * scale))};
  ClientToScreen(root, &p);
  return MAKELPARAM(p.x, p.y);
}
#endif
}  // namespace

int main(int argc, char** argv) {
  Application::GetInstance();
#ifdef _WIN32
  if (argc > 1 && std::string(argv[1]) == "--serve") return Serve();
#else
  (void)argc;
  (void)argv;
#endif
#ifndef _WIN32
  Window window;
  Check(!Window::IsMaximizeButtonBoundsSupported(), "unsupported on this platform");
  Check(!window.SetMaximizeButtonBounds({10, 0, 46, 32}), "SetMaximizeButtonBounds returns false");
  Check(IsEmpty(window.GetMaximizeButtonBounds()), "GetMaximizeButtonBounds stays empty");
#else
  SetProcessDPIAware();
  Check(Window::IsMaximizeButtonBoundsSupported(), "supported on Windows");
  Window window;
  window.SetBounds({100, 100, 640, 400});
  window.SetTitleBarStyle(TitleBarStyle::Hidden);
  auto root = static_cast<HWND>(window.GetNativeObject());
  const double scale = GetDpiForWindow(root) / 96.0;

  // A content window covering the client area, as a Flutter view does.
  WNDCLASSW cls = {};
  cls.lpfnWndProc = ContentProc;
  cls.hInstance = GetModuleHandleW(nullptr);
  cls.lpszClassName = L"NativeApiMaximizeButtonContent";
  RegisterClassW(&cls);
  RECT client;
  GetClientRect(root, &client);
  HWND content = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0,
                                 client.right, client.bottom, root, nullptr, cls.hInstance, nullptr);
  ShowWindow(root, SW_SHOWNOACTIVATE);  // Child hit testing skips hidden windows.
  SetWindowPos(root, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

  // Logical content coordinates: a 46 x 32 button 100 px from the right edge.
  const double width = client.right / scale;
  const nativeapi::Rectangle button = {width - 146, 0, 46, 32};
  const LPARAM inside = ScreenPoint(root, scale, button.x + 20, 16);
  const LPARAM outside = ScreenPoint(root, scale, button.x - 40, 16);
  const LPARAM top_edge = ScreenPoint(root, scale, button.x + 20, 1);

  Check(SendMessageW(root, WM_NCHITTEST, 0, inside) != HTMAXBUTTON, "no button before it is set");
  Check(window.SetMaximizeButtonBounds(button), "SetMaximizeButtonBounds accepts the button");
  const nativeapi::Rectangle stored = window.GetMaximizeButtonBounds();
  Check(stored.x == button.x && stored.y == button.y && stored.width == button.width &&
            stored.height == button.height,
        "GetMaximizeButtonBounds returns it");
  Window other(root);
  Check(other.GetMaximizeButtonBounds().width == button.width, "shared by every wrapper");

  Check(SendMessageW(root, WM_NCHITTEST, 0, inside) == HTMAXBUTTON, "HTMAXBUTTON over the button");
  Check(SendMessageW(root, WM_NCHITTEST, 0, outside) != HTMAXBUTTON, "not beside it");
  Check(SendMessageW(root, WM_NCHITTEST, 0, top_edge) == HTTOP, "the resize border wins on top");
  Check(SendMessageW(content, WM_NCHITTEST, 0, inside) == HTTRANSPARENT,
        "the content window steps aside over the button");
  Check(SendMessageW(content, WM_NCHITTEST, 0, outside) == HTCLIENT,
        "the content window keeps the rest");

  // Non-client messages over the button reach the content as client ones.
  POINT expected = {static_cast<short>(LOWORD(inside)), static_cast<short>(HIWORD(inside))};
  ScreenToClient(content, &expected);
  received.clear();
  Check(SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside) == 0, "hover is handled");
  Check(received.size() == 1 && received[0].message == WM_MOUSEMOVE && received[0].x == expected.x &&
            received[0].y == expected.y,
        "hover reaches the content at the same point");
  received.clear();
  SendMessageW(root, WM_NCLBUTTONDOWN, HTMAXBUTTON, inside);
  Check(received.size() == 1 && received[0].message == WM_LBUTTONDOWN &&
            (received[0].keys & MK_LBUTTON),
        "a press reaches the content as WM_LBUTTONDOWN");
  received.clear();
  SendMessageW(root, WM_NCLBUTTONUP, HTMAXBUTTON, inside);
  Check(received.size() == 1 && received[0].message == WM_LBUTTONUP,
        "the release reaches the content as WM_LBUTTONUP");
  Check(!IsZoomed(root), "the system does not maximize on its own: the app's click does");
  received.clear();
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE,
        "leaving the button reaches the content as WM_MOUSELEAVE");

  capture_on_press = true;
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  SendMessageW(root, WM_NCLBUTTONDOWN, HTMAXBUTTON, inside);
  Check(GetCapture() == content, "the content captures the forwarded press");
  received.clear();
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(received.empty(), "leaving the button during capture does not remove the content pointer");
  // With capture, Windows delivers client move/up directly to the content,
  // even beyond the maximize button and the window's client bounds.
  SendMessageW(content, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-20, 100));
  SendMessageW(content, WM_LBUTTONUP, 0, MAKELPARAM(-20, 100));
  Check(received.size() == 2 && received[0].message == WM_MOUSEMOVE &&
            received[1].message == WM_LBUTTONUP && GetCapture() != content,
        "the captured drag completes with a move and release, without a premature leave");
  SendMessageW(content, WM_MOUSELEAVE, 0, 0);
  Check(received.size() == 3 && received[2].message == WM_MOUSELEAVE,
        "the content's own leave still arrives after release");
  capture_on_press = false;
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  received.clear();
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE,
        "hover-only leave forwarding resumes after the drag");

  // Issue #259: Flutter arms TrackMouseEvent(TME_LEAVE) when it receives a
  // forwarded WM_MOUSEMOVE. Because the content window returned HTTRANSPARENT
  // over HTMAXBUTTON, Windows immediately posts WM_MOUSELEAVE to it; that
  // synthetic leave must be suppressed while hovering the maximize button so
  // the button keeps its hover state until the pointer actually leaves.
  track_mouse_leave = true;
  content_tracking_leave = false;
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  Check(received.size() == 1 && received[0].message == WM_MOUSEMOVE,
        "TrackMouseEvent(TME_LEAVE) on forwarded hover does not cancel hover");
  // Moving again inside the button still keeps hover without spurious leaves.
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  Check(received.size() == 2 && received[0].message == WM_MOUSEMOVE &&
            received[1].message == WM_MOUSEMOVE,
        "continued hover over maximize button stays hovered");
  // WM_SETCURSOR over HTMAXBUTTON reaches the content as HTCLIENT so widget
  // cursors (e.g. TextButton's click cursor) are preserved.
  handle_setcursor = true;
  setcursor_client_hits = 0;
  Check(SendMessageW(root, WM_SETCURSOR, reinterpret_cast<WPARAM>(root),
                     MAKELPARAM(HTMAXBUTTON, WM_NCMOUSEMOVE)) == TRUE &&
            setcursor_client_hits == 1,
        "WM_SETCURSOR over HTMAXBUTTON forwards as HTCLIENT to the content");
  handle_setcursor = false;
  // Leaving HTMAXBUTTON to outside the window forwards WM_MOUSELEAVE and resets
  // the content's own leave tracking.
  received.clear();
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "leaving the maximize button still delivers WM_MOUSELEAVE once");

  // Moving from HTMAXBUTTON to another non-client area (e.g. top resize edge)
  // does not fire WM_NCMOUSELEAVE on root, so WM_NCMOUSEMOVE with a different
  // hit-test code must end the maximize button hover.
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTTOP, top_edge);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "moving from HTMAXBUTTON to HTTOP clears hover");

  // Moving from HTMAXBUTTON directly into client content: if client
  // WM_MOUSEMOVE arrives before root's WM_NCMOUSELEAVE, the delayed
  // WM_NCMOUSELEAVE must not kill hover on the adjacent client widget, and
  // client TME_LEAVE must be re-armed so a later exit still delivers leave.
  POINT outside_client = {static_cast<short>(LOWORD(outside)), static_cast<short>(HIWORD(outside))};
  ScreenToClient(content, &outside_client);
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  Check(content_tracking_leave, "content still believes client leave tracking is armed");
  received.clear();
  SendMessageW(content, WM_MOUSEMOVE, 0, MAKELPARAM(outside_client.x, outside_client.y));
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(received.size() == 1 && received[0].message == WM_MOUSEMOVE,
        "delayed WM_NCMOUSELEAVE after client move does not cancel client hover");
  // Re-armed TME_LEAVE fires once the pointer is outside the content window.
  received.clear();
  PumpMouseLeaveMessages(content);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "re-armed client TME_LEAVE still fires when leaving the content window");
  track_mouse_leave = false;

  // Maximize-button transitions must not drain WM_QUIT or child window
  // WM_MOUSELEAVE messages via PeekMessage filtering.
  HWND nested_child = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD | WS_VISIBLE, 0, 0, 16,
                                      16, content, nullptr, cls.hInstance, nullptr);
  Check(nested_child != nullptr, "a nested child window is created");
  if (nested_child) {
    SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
    PostMessageW(nested_child, WM_MOUSELEAVE, 0, 0);
    Check(PostThreadMessageW(GetCurrentThreadId(), WM_QUIT, 42, 0) != FALSE,
          "WM_QUIT is queued on the current thread");
    SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
    MSG quit_msg = {};
    const bool kept_quit = PeekMessageW(&quit_msg, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE) != FALSE &&
                           quit_msg.message == WM_QUIT && quit_msg.wParam == 42;
    Check(kept_quit, "WM_NCMOUSELEAVE does not swallow WM_QUIT");
    MSG nested_msg = {};
    const bool kept_child_leave =
        PeekMessageW(&nested_msg, nested_child, WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE) != FALSE &&
        nested_msg.hwnd == nested_child && nested_msg.message == WM_MOUSELEAVE;
    Check(kept_child_leave, "WM_NCMOUSELEAVE does not swallow a child window's WM_MOUSELEAVE");
    DestroyWindow(nested_child);
  }

  // Reentrant SetMaximizeButtonBounds clear during forwarded messages must not
  // dereference freed MaximizeButtonArea state.
  clear_bounds_window = &window;
  clear_bounds_on_message = WM_MOUSEMOVE;
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  Check(IsEmpty(window.GetMaximizeButtonBounds()),
        "reentrant bounds clear during forwarded WM_MOUSEMOVE is safe");
  Check(window.SetMaximizeButtonBounds(button), "bounds restore after reentrant move clear");

  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  clear_bounds_window = &window;
  clear_bounds_on_message = WM_MOUSELEAVE;
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  Check(IsEmpty(window.GetMaximizeButtonBounds()),
        "reentrant bounds clear during forwarded WM_MOUSELEAVE is safe");
  Check(window.SetMaximizeButtonBounds(button), "bounds restore after reentrant leave clear");

  // A separate background window both owns unrelated capture and exercises
  // applications whose content lives directly in the root HWND.
  HWND standalone = CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"", WS_POPUP,
                                    100, 100, 640, 400, nullptr, nullptr, cls.hInstance, nullptr);
  Check(standalone != nullptr, "a standalone content window is created");
  if (standalone) {
    ShowWindow(standalone, SW_SHOWNOACTIVATE);
    SetWindowPos(standalone, HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
    SetCapture(standalone);
    Check(GetCapture() == standalone, "a different window owns capture");
    received.clear();
    SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
    Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE,
          "capture by another window does not suppress the content's leave");
    Check(GetCapture() == standalone, "leave forwarding preserves the other window's capture");
    if (GetCapture() == standalone) ReleaseCapture();

    Window standalone_window(standalone);
    Check(standalone_window.SetMaximizeButtonBounds({10, 0, 46, 32}),
          "maximize bounds work without a content child");
    const double standalone_scale = GetDpiForWindow(standalone) / 96.0;
    const LPARAM standalone_inside = ScreenPoint(standalone, standalone_scale, 30, 16);
    capture_on_press = true;
    SendMessageW(standalone, WM_NCMOUSEMOVE, HTMAXBUTTON, standalone_inside);
    received.clear();
    SendMessageW(standalone, WM_NCLBUTTONDOWN, HTMAXBUTTON, standalone_inside);
    Check(received.size() == 1 && received[0].message == WM_LBUTTONDOWN &&
              GetCapture() == standalone,
          "the root content captures its forwarded press");
    received.clear();
    SendMessageW(standalone, WM_NCMOUSELEAVE, 0, 0);
    Check(received.empty(), "non-client leave preserves the captured root content pointer");
    SendMessageW(standalone, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-20, 100));
    SendMessageW(standalone, WM_LBUTTONUP, 0, MAKELPARAM(-20, 100));
    Check(received.size() == 2 && received[0].message == WM_MOUSEMOVE &&
              received[1].message == WM_LBUTTONUP && GetCapture() != standalone,
          "a root content drag completes without a premature leave");
    capture_on_press = false;
    SendMessageW(standalone, WM_NCMOUSEMOVE, HTMAXBUTTON, standalone_inside);
    received.clear();
    SendMessageW(standalone, WM_NCMOUSELEAVE, 0, 0);
    Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE,
          "root content receives hover leave again after release");

    track_mouse_leave = true;
    content_tracking_leave = false;
    received.clear();
    SendMessageW(standalone, WM_NCMOUSEMOVE, HTMAXBUTTON, standalone_inside);
    PumpMouseLeaveMessages(standalone);
    Check(received.size() == 1 && received[0].message == WM_MOUSEMOVE,
          "root content TrackMouseEvent(TME_LEAVE) on forwarded hover does not cancel hover");
    received.clear();
    SendMessageW(standalone, WM_NCMOUSELEAVE, 0, 0);
    Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
          "root content receives WM_MOUSELEAVE once when leaving HTMAXBUTTON");
    received.clear();
    SendMessageW(standalone, WM_NCMOUSEMOVE, HTMAXBUTTON, standalone_inside);
    PumpMouseLeaveMessages(standalone);
    received.clear();
    SendMessageW(standalone, WM_NCMOUSEMOVE, HTTOP, standalone_inside);
    Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
          "root content clears hover when moving from HTMAXBUTTON to HTTOP");
    track_mouse_leave = false;
    DestroyWindow(standalone);
  }

  const double nan = std::numeric_limits<double>::quiet_NaN();
  Check(!window.SetMaximizeButtonBounds({nan, 0, 46, 32}), "a rectangle that is not finite is refused");
  Check(window.GetMaximizeButtonBounds().width == button.width, "and leaves the button as it was");
  // Dragging out of HTMAXBUTTON with capture and releasing without another
  // move still re-arms client TME_LEAVE so leaving the window fires leave.
  capture_on_press = true;
  track_mouse_leave = true;
  content_tracking_leave = false;
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  SendMessageW(root, WM_NCLBUTTONDOWN, HTMAXBUTTON, inside);
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  received.clear();
  SendMessageW(content, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
  PumpMouseLeaveMessages(content);
  Check(received.size() == 2 && received[0].message == WM_LBUTTONUP &&
            received[1].message == WM_MOUSELEAVE && !content_tracking_leave,
        "releasing a captured drag re-arms client TME_LEAVE");

  // External capture loss (WM_CAPTURECHANGED without WM_LBUTTONUP) also
  // re-arms client TME_LEAVE.
  content_tracking_leave = false;
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  SendMessageW(root, WM_NCLBUTTONDOWN, HTMAXBUTTON, inside);
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  received.clear();
  ReleaseCapture();
  PumpMouseLeaveMessages(content);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "losing capture via WM_CAPTURECHANGED re-arms client TME_LEAVE");

  // Reentrant bounds clear during capture-release WM_LBUTTONUP is safe and
  // still re-arms client TME_LEAVE.
  content_tracking_leave = false;
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  SendMessageW(root, WM_NCLBUTTONDOWN, HTMAXBUTTON, inside);
  SendMessageW(root, WM_NCMOUSELEAVE, 0, 0);
  clear_bounds_window = &window;
  clear_bounds_on_message = WM_LBUTTONUP;
  SendMessageW(content, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
  Check(IsEmpty(window.GetMaximizeButtonBounds()) && GetCapture() != content,
        "reentrant bounds clear during capture release is safe");
  received.clear();
  PumpMouseLeaveMessages(content);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "reentrant bounds clear during capture release re-arms client TME_LEAVE");
  Check(window.SetMaximizeButtonBounds(button), "bounds restore after capture release clear");
  capture_on_press = false;

  // Clearing maximize button bounds while hovered with suppressed leave
  // re-arms client TME_LEAVE so the content does not stay stuck hovered.
  content_tracking_leave = false;
  received.clear();
  SendMessageW(root, WM_NCMOUSEMOVE, HTMAXBUTTON, inside);
  PumpMouseLeaveMessages(content);
  Check(content_tracking_leave, "hover armed client leave before clearing bounds");
  Check(window.SetMaximizeButtonBounds({0, 0, 0, 0}), "an empty rectangle clears it");
  received.clear();
  PumpMouseLeaveMessages(content);
  Check(received.size() == 1 && received[0].message == WM_MOUSELEAVE && !content_tracking_leave,
        "clearing bounds while hovered re-arms client TME_LEAVE");
  track_mouse_leave = false;
  Check(IsEmpty(window.GetMaximizeButtonBounds()), "GetMaximizeButtonBounds is empty again");
  Check(SendMessageW(root, WM_NCHITTEST, 0, inside) != HTMAXBUTTON, "no HTMAXBUTTON once cleared");
  Check(SendMessageW(content, WM_NCHITTEST, 0, inside) == HTCLIENT,
        "the content window keeps the point again");
  DestroyWindow(root);
#endif
  std::cout << (failures ? "FAILED" : "OK") << std::endl;
  return failures ? 1 : 0;
}
