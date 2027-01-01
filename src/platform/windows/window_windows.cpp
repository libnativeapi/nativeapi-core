#ifdef NATIVEAPI_ENABLE_WINUI3
#include "window_winui3_windows.h"
#ifndef NATIVEAPI_EXCLUDE_VIEW
#include "../../view.h"
#include "view_winui3_windows.h"
#endif
#endif
#include <dwmapi.h>
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <mutex>
#include <optional>
#include <unordered_map>
#include "../../foundation/id_allocator.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#include "../../pixel_rounding.h"
#include "../../window.h"
#include "../../window_close_dispatch.h"
#include "../../window_mobile_helpers.h"
#include "../../window_shape.h"
#include "../../window_manager.h"
#include "../../window_registry.h"
#include "application_theme_windows.h"
#include "dpi_utils_windows.h"
#include "image_windows.h"
#include "string_utils_windows.h"
#include "ui_thread_windows.h"
#include "window_frame_drag_windows.h"
#include "window_identity_windows.h"
#include "window_message_dispatcher.h"
#include "../../window_property_dispatch.h"
#include "window_shape_shadow_windows.h"
#include "window_snapshot_windows.h"
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
#include "../../system_colors_impl.h"
#endif

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")

#include "window_docking_windows.h"

namespace nativeapi {

static const wchar_t* kControlPolicyProperty = L"NativeAPIControlButtonPolicy";
struct ControlButtonPolicy {
  bool visible = true;
  bool closable = true;
};

// Property name for storing window ID in HWND
static const wchar_t* kWindowIdProperty = detail::kWindowIdProperty;

namespace detail {

WindowId GetOrAssignWindowId(HWND hwnd, bool* newly_assigned) {
  if (newly_assigned) {
    *newly_assigned = false;
  }
  if (!hwnd || !IsWindow(hwnd)) {
    return IdAllocator::kInvalidId;
  }
  static auto* mutex = new std::mutex();  // Outlives exit.
  std::lock_guard<std::mutex> lock(*mutex);
  if (!IsWindow(hwnd)) {
    return IdAllocator::kInvalidId;
  }
  HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
  WindowId id = prop_handle ? static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle))
                            : IdAllocator::kInvalidId;
  if (id != IdAllocator::kInvalidId && id != 0) {
    return id;
  }
  id = IdAllocator::Allocate<Window>();
  if (id == IdAllocator::kInvalidId) {
    return IdAllocator::kInvalidId;
  }
  if (!SetPropW(hwnd, kWindowIdProperty, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(id)))) {
    return IdAllocator::kInvalidId;
  }
  if (newly_assigned) {
    *newly_assigned = true;
  }
  return id;
}

}  // namespace detail
// Set while the title bar is hidden. Kept on the HWND, like the style itself, so every
// wrapper of the window agrees and the frame handling below outlives any one wrapper.
static const wchar_t* kTitleBarHiddenProperty = L"NativeAPITitleBarHidden";
// The other two window flags the system cannot be asked about afterwards, kept on the
// HWND for the same reason.
static const wchar_t* kNoShadowProperty = L"NativeAPINoShadow";
// Set while a window with a hidden title bar has no compositor-drawn frame: its client
// area then covers the whole window (WM_NCCALCSIZE), because the sizing frame left
// without the compositor is painted in the classic theme.
static const wchar_t* kExplicitFramelessProperty = L"NativeAPIExplicitFrameless";
static const wchar_t* kFramelessClientProperty = L"NativeAPIFramelessClient";
// Set while a shape applied with SetShape is in force. The window region alone does not
// tell: without the compositor's frame the visual style puts a region of its own on a
// window (the rounded corners of the classic frame).
static const wchar_t* kShapedProperty = L"NativeAPIShaped";
static const wchar_t* kHiddenFromTaskbarProperty = L"NativeAPIHiddenFromTaskbar";
// Policies belong to the HWND so wrapped host windows and later wrappers agree.
static const wchar_t* kNonFocusableProperty = L"NativeAPINonFocusable";
static const wchar_t* kNonActivatingProperty = L"NativeAPINonActivating";
static const wchar_t* kMouseInputPolicyProperty = L"NativeAPIMouseInputPolicy";
// Set while DWM has detached non-client rendering (WM_DWMNCRENDERINGCHANGED with
// wParam == FALSE, such as during borderless fullscreen and until dwm.exe
// asynchronously re-attaches after leaving fullscreen). Unlike
// DwmGetWindowAttribute(DWMWA_NCRENDERING_ENABLED), which flips to TRUE the
// instant WS_CAPTION is restored in user mode, this tracks dwm.exe's actual state.
static const wchar_t* kDwmNcDisabledProperty = L"NativeAPIDwmNcDisabled";
// Set when a fullscreen transition has scheduled a deferred client/surface sync
// (after the caller's synchronous FFI/thread call returns) or awaits dwm.exe's
// asynchronous WM_DWMNCRENDERINGCHANGED notification.
static const wchar_t* kFullScreenSyncPendingProperty = L"NativeAPIFullScreenSyncPending";
static const wchar_t* kFullScreenDwmSyncProperty = L"NativeAPIFullScreenDwmSync";

static UINT SyncFullScreenClientMessage() {
  static const UINT message = RegisterWindowMessageW(L"NativeAPISyncFullScreenClient");
  return message;
}
static UINT ApplyFullScreenMessage() {
  static const UINT message = RegisterWindowMessageW(L"NativeAPIApplyFullScreen");
  return message;
}
static void SyncFullScreenClientArea(HWND hwnd, bool schedule_deferred = false);
static bool EnterFullScreen(HWND hwnd);
static bool ExitFullScreen(HWND hwnd, bool restore_maximized, bool sync_client);

// For windows hosting a FLUTTERVIEW child, Flutter 3.29+ merges the platform
// and Dart UI threads onto the Win32 UI thread. Executing SetWindowPos /
// SetWindowPlacement / WM_SIZE synchronously inside SetFullScreen causes
// FlutterWindowsView::OnResize() to synchronously re-enter
// PlatformDispatcher._drawFrame() while Dart is still inside the FFI call
// (crashing SchedulerBinding.handleDrawFrame when called from
// addPostFrameCallback and stalling ResizeSynchronizer on NVIDIA DWM
// transitions). Defer the Win32 transition to the next message-loop turn while
// reporting the desired state immediately from IsFullScreen().
static std::unordered_map<HWND, bool> g_pending_full_screen_target;

struct MouseInputPolicy {
  bool forward = false;
  bool added_layered = false;
  bool added_transparent = false;
  UINT_PTR timer = 0;
  HWND target = nullptr;
  POINT last = {};
};

static HWND MouseContentAt(HWND window, POINT screen) {
  HWND result = window;
  for (int depth = 0; depth < 64; ++depth) {
    // Native hit testing deliberately ignores this layered transparent window.
    // Walk the content's geometry in Z order instead of asking the OS for its
    // actual input target (which belongs to the application underneath).
    HWND target = nullptr;
    for (HWND child = GetWindow(result, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
      RECT bounds = {};
      if (IsWindowVisible(child) && IsWindowEnabled(child) &&
          !(GetWindowLongPtrW(child, GWL_EXSTYLE) & WS_EX_TRANSPARENT) &&
          GetWindowRect(child, &bounds) && PtInRect(&bounds, screen)) {
        target = child;
        break;
      }
    }
    if (!target) break;
    result = target;
  }
  return result;
}

static void CALLBACK ForwardMouseMovement(HWND window, UINT, UINT_PTR timer, DWORD) {
  auto* policy = static_cast<MouseInputPolicy*>(GetPropW(window, kMouseInputPolicyProperty));
  if (!policy || !policy->forward || policy->timer != timer) return;
  POINT screen = {};
  if (!GetCursorPos(&screen)) return;
  POINT local = screen;
  ScreenToClient(window, &local);
  RECT client = {};
  GetClientRect(window, &client);
  HWND target = IsWindowVisible(window) && !IsIconic(window) && PtInRect(&client, local)
                    ? MouseContentAt(window, screen) : nullptr;
  if (target != policy->target && IsWindow(policy->target))
    PostMessageW(policy->target, WM_MOUSELEAVE, 0, 0);
  if (target) {
    local = screen;
    ScreenToClient(target, &local);
    if (target != policy->target || local.x != policy->last.x || local.y != policy->last.y) {
      const WPARAM keys = ((GetKeyState(VK_SHIFT) & 0x8000) ? MK_SHIFT : 0) |
                          ((GetKeyState(VK_CONTROL) & 0x8000) ? MK_CONTROL : 0);
      PostMessageW(target, WM_MOUSEMOVE, keys, MAKELPARAM(local.x, local.y));
    }
  }
  policy->target = target;
  policy->last = local;
}

static LRESULT CALLBACK MouseInputPolicySubclass(HWND window, UINT message, WPARAM wparam,
                                                 LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
  if (message == WM_NCDESTROY) {
    auto* policy = reinterpret_cast<MouseInputPolicy*>(data);
    if (policy->timer) KillTimer(window, policy->timer);
    RemovePropW(window, kMouseInputPolicyProperty);
    RemoveWindowSubclass(window, MouseInputPolicySubclass, id);
    delete policy;
  }
  return DefSubclassProc(window, message, wparam, lparam);
}

static const wchar_t* kLightDismissProperty = L"NativeAPILightDismissPolicy";

struct LightDismissPolicy {
  HWND hwnd = nullptr;
  bool enabled = false;
  ULONGLONG armed_tick = 0;
};

struct LightDismissThreadState {
  HHOOK hook = nullptr;
  std::vector<HWND> windows;
};

static LightDismissThreadState& GetLightDismissThreadState() {
  thread_local LightDismissThreadState state;
  return state;
}

static bool IsOwnedDescendantHwnd(HWND ancestor, HWND candidate) {
  if (!ancestor || !candidate) return false;
  HWND current = GetAncestor(candidate, GA_ROOT);
  if (!current) current = candidate;
  for (int depth = 0; current && depth < 64; ++depth) {
    if (current == ancestor) return true;
    HWND owner = GetWindow(current, GW_OWNER);
    if (owner == current) break;
    current = owner;
  }
  return false;
}

static bool HasVisibleLightDismissChildHwnd(HWND ancestor) {
  const auto& windows = GetLightDismissThreadState().windows;
  for (HWND candidate : windows) {
    if (candidate && candidate != ancestor && IsWindow(candidate) && IsWindowVisible(candidate) &&
        IsOwnedDescendantHwnd(ancestor, candidate)) {
      return true;
    }
  }
  return false;
}

static void EmitLightDismissForHwnd(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return;
  HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
  if (!prop_handle) return;
  const WindowId id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle));
  if (id == IdAllocator::kInvalidId) return;
  detail::EmitObservedWindowEvent(WindowDismissRequestedEvent(id));
}

static LRESULT CALLBACK LightDismissGetMsgProc(int code, WPARAM wparam, LPARAM lparam) {
  auto& state = GetLightDismissThreadState();
  HHOOK hook = state.hook;
  if (code >= 0 && wparam == PM_REMOVE && lparam) {
    const MSG* msg = reinterpret_cast<const MSG*>(lparam);
    const UINT message = msg->message;
    constexpr UINT kWmNcPointerDown = 0x0242;
    constexpr UINT kWmPointerDown = 0x0246;
    const bool is_click = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
                          message == WM_MBUTTONDOWN || message == WM_NCLBUTTONDOWN ||
                          message == WM_NCRBUTTONDOWN || message == WM_NCMBUTTONDOWN ||
                          message == kWmPointerDown || message == kWmNcPointerDown;
    const bool is_escape = message == WM_KEYDOWN && msg->wParam == VK_ESCAPE;
    if (is_click || is_escape) {
      std::vector<HWND> snapshot = state.windows;
      if (is_click) {
        for (HWND popup : snapshot) {
          if (!popup || !IsWindow(popup) || !IsWindowVisible(popup)) continue;
          auto* policy = static_cast<LightDismissPolicy*>(GetPropW(popup, kLightDismissProperty));
          if (!policy || !policy->enabled) continue;
          if (!IsOwnedDescendantHwnd(popup, msg->hwnd)) {
            EmitLightDismissForHwnd(popup);
          }
        }
      } else if (is_escape) {
        for (auto it = snapshot.rbegin(); it != snapshot.rend(); ++it) {
          HWND popup = *it;
          if (!popup || !IsWindow(popup) || !IsWindowVisible(popup)) continue;
          auto* policy = static_cast<LightDismissPolicy*>(GetPropW(popup, kLightDismissProperty));
          if (!policy || !policy->enabled) continue;
          if (!HasVisibleLightDismissChildHwnd(popup)) {
            EmitLightDismissForHwnd(popup);
            break;
          }
        }
      }
    }
  }
  return CallNextHookEx(hook, code, wparam, lparam);
}

static void RegisterLightDismissHwnd(HWND hwnd) {
  auto& state = GetLightDismissThreadState();
  if (std::find(state.windows.begin(), state.windows.end(), hwnd) == state.windows.end()) {
    state.windows.push_back(hwnd);
  }
  if (!state.hook) {
    state.hook =
        SetWindowsHookExW(WH_GETMESSAGE, LightDismissGetMsgProc, nullptr, GetCurrentThreadId());
  }
}

static void UnregisterLightDismissHwnd(HWND hwnd) {
  auto& state = GetLightDismissThreadState();
  state.windows.erase(std::remove(state.windows.begin(), state.windows.end(), hwnd),
                      state.windows.end());
  if (state.windows.empty() && state.hook) {
    UnhookWindowsHookEx(state.hook);
    state.hook = nullptr;
  }
}

static LRESULT CALLBACK LightDismissSubclass(HWND window, UINT message, WPARAM wparam,
                                             LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
  auto* policy = reinterpret_cast<LightDismissPolicy*>(data);
  if (message == WM_NCDESTROY) {
    UnregisterLightDismissHwnd(window);
    if (GetPropW(window, kLightDismissProperty) == policy) {
      RemovePropW(window, kLightDismissProperty);
    }
    RemoveWindowSubclass(window, LightDismissSubclass, id);
    delete policy;
    return DefSubclassProc(window, message, wparam, lparam);
  }
  if (message == WM_SHOWWINDOW && wparam == TRUE && policy) {
    policy->armed_tick = GetTickCount64();
  }
  if (policy && policy->enabled && IsWindowVisible(window)) {
    if (message == WM_ACTIVATE && LOWORD(wparam) == WA_INACTIVE) {
      HWND activated = reinterpret_cast<HWND>(lparam);
      HWND owner = GetWindow(window, GW_OWNER);
      const bool startup_owner_return =
          owner && activated == owner && (GetTickCount64() - policy->armed_tick) < 250;
      if (!startup_owner_return && !IsOwnedDescendantHwnd(window, activated)) {
        EmitLightDismissForHwnd(window);
      }
    } else if (message == WM_ACTIVATEAPP && wparam == FALSE) {
      EmitLightDismissForHwnd(window);
    }
  }
  return DefSubclassProc(window, message, wparam, lparam);
}
static const wchar_t* kFocusReturnWindowProperty = L"NativeAPIFocusReturnWindow";
// The window that was in the foreground before Focus() or Show() took it; Blur()
// hands the foreground back to it. Distinct from the focus-policy property above,
// which only a no-activate window uses and its policy change clears.
static const wchar_t* kBlurReturnWindowProperty = L"NativeAPIBlurReturnWindow";
// Maximize() on a window that is not shown yet: shown later by anyone - a
// Flutter runner's first-frame ShowWindow(SW_SHOWNORMAL) - it appears maximized.
static const wchar_t* kShowMaximizedProperty = L"NativeAPIShowMaximized";
static UINT ShowMaximizedMessage() {
  static const UINT message = RegisterWindowMessageW(L"NativeAPIShowMaximized");
  return message;
}
// The app-drawn maximize button (MaximizeButtonArea), owned by the HWND.
static const wchar_t* kMaximizeButtonProperty = L"NativeAPIMaximizeButton";
struct MaximizeButtonArea {
  static uint64_t NextId() {
    static std::atomic<uint64_t> next_id{0};
    return next_id.fetch_add(1, std::memory_order_relaxed) + 1;
  }

  uint64_t id = NextId();
  Rectangle bounds;                 // Content-area logical coordinates.
  bool tracking_leave = false;      // TME_NONCLIENT | TME_LEAVE is armed on root.
  HWND hovered = nullptr;           // Content window currently hovered via HTMAXBUTTON.
  HWND suppressed_leave = nullptr;  // Content window whose client WM_MOUSELEAVE was swallowed.
  bool forwarding_client = false;   // True while forwarding a synthetic client message to content.
  bool forwarding_leave = false;    // True while forwarding a synthetic WM_MOUSELEAVE to content.
};
// The translucent background color of the window, as 0x1AARRGGBB (the leading 1 tells
// a transparent black from "no property"). Set while the window is see-through.
static const wchar_t* kTranslucentBackgroundProperty = L"NativeAPITranslucentBackground";
// The visual effect in force, as the VisualEffect value (None is "no property"). On the
// HWND like the flags above, and because WindowProc has to see it.
static const wchar_t* kVisualEffectProperty = L"NativeAPIVisualEffect";
// DWM's corner preference is a set-only attribute. Remember the accepted
// policy on the native window so wrappers share it, independently of rendering.
static const wchar_t* kCornerPreferenceProperty = L"NativeAPICornerPreference";
// The opaque background color of a window of the library's own class, as 0x1RRGGBB.
// WindowProc paints it: the class brush would be every such window's background at once.
static const wchar_t* kBackgroundColorProperty = L"NativeAPIBackgroundColor";
// Cached HBRUSH for kBackgroundColorProperty so WM_ERASEBKGND does not create/delete
// a GDI brush on every paint.
static const wchar_t* kBackgroundBrushProperty = L"NativeAPIBackgroundBrush";

static void ClearCachedBackgroundBrush(HWND hwnd) {
  if (HBRUSH old = static_cast<HBRUSH>(RemovePropW(hwnd, kBackgroundBrushProperty))) {
    DeleteObject(old);
  }
}

// SetWindowCompositionAttribute is how the shell itself makes windows see-through. It is
// exported by user32 but not declared in the SDK.
namespace {

enum AccentState {
  kAccentDisabled = 0,
  kAccentEnableGradient = 1,
  kAccentEnableTransparentGradient = 2,
  kAccentEnableBlurBehind = 3,
  kAccentEnableAcrylicBlurBehind = 4,
};

struct AccentPolicy {
  int accent_state;
  int accent_flags;
  DWORD gradient_color;  // 0xAABBGGRR
  int animation_id;
};

struct WindowCompositionAttributeData {
  int attribute;
  PVOID data;
  SIZE_T size;
};

constexpr int kWcaAccentPolicy = 19;

// accent_flags 2 has the gradient color drawn, which is all a see-through background is.
// The blur-behind accents come out nearly black with it and want 0.
bool SetAccentPolicy(HWND hwnd, AccentState state, DWORD gradient_color, int accent_flags = 2) {
  using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WindowCompositionAttributeData*);
  static const auto set_attribute = reinterpret_cast<SetWindowCompositionAttributeFn>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
  if (!set_attribute) {
    return false;
  }
  AccentPolicy policy = {state, accent_flags, gradient_color, 0};
  WindowCompositionAttributeData data = {kWcaAccentPolicy, &policy, sizeof(policy)};
  return set_attribute(hwnd, &data) != FALSE;
}

// The accent a see-through background color asks for. A visual effect takes the accent
// over while it is active, and hands it back through here.
void ApplyBackgroundAccent(HWND hwnd) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if ((GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0) {
    // On a DirectComposition (WS_EX_NOREDIRECTIONBITMAP) WinUI 3 window,
    // DesktopWindowXamlSource's TransparentSystemBackdrop composites per-pixel
    // alpha directly; ACCENT_ENABLE_TRANSPARENTGRADIENT with alpha=0 would
    // instead paint an opaque black slab on Windows 11.
    SetAccentPolicy(hwnd, kAccentDisabled, 0);
    return;
  }
#endif
  const auto stored = reinterpret_cast<uintptr_t>(GetPropW(hwnd, kTranslucentBackgroundProperty));
  if (!stored) {
    SetAccentPolicy(hwnd, kAccentDisabled, 0);
    return;
  }
  // 0x1AARRGGBB to 0xAABBGGRR
  const DWORD gradient = static_cast<DWORD>((stored & 0xFF000000) | ((stored & 0xFF) << 16) |
                                            (stored & 0xFF00) | ((stored >> 16) & 0xFF));
  SetAccentPolicy(hwnd, kAccentEnableTransparentGradient, gradient);
}

// DWMWA_SYSTEMBACKDROP_TYPE and DWM_SYSTEMBACKDROP_TYPE, which SDKs before 10.0.22621
// do not declare.
constexpr DWORD kDwmwaSystemBackdropType = 38;
enum SystemBackdrop : int {
  kBackdropNone = 1,
  kBackdropMica = 2,
  kBackdropAcrylic = 3,
  kBackdropMicaAlt = 4,
};

constexpr DWORD kBuildAcrylicAccent = 17134;   // Windows 10 1803
constexpr DWORD kBuildSystemBackdrop = 22621;  // Windows 11 22H2
constexpr DWORD kBuildCornerPreference = 22000;  // Windows 11
// Older SDKs do not declare DWMWA_WINDOW_CORNER_PREFERENCE or its enum.
constexpr DWORD kDwmwaWindowCornerPreference = 33;

// GetVersionExW lies to manifest-less processes; RtlGetVersion reports the real build.
DWORD WindowsBuildNumber() {
  static const DWORD build = [] {
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto rtl_get_version =
        ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
    RTL_OSVERSIONINFOW info = {};
    info.dwOSVersionInfoSize = sizeof(info);
    if (!rtl_get_version || rtl_get_version(&info) != 0) {
      return DWORD{0};
    }
    return info.dwBuildNumber;
  }();
  return build;
}

// How an effect is drawn on the version that is running: as one of the compositor's
// system backdrops, as an accent, or not at all (both zero).
struct VisualEffectRecipe {
  SystemBackdrop backdrop = kBackdropNone;
  AccentState accent = kAccentDisabled;
  bool IsAvailable() const { return backdrop != kBackdropNone || accent != kAccentDisabled; }
};

VisualEffectRecipe RecipeFor(VisualEffect effect) {
  const DWORD build = WindowsBuildNumber();
  VisualEffectRecipe recipe;
  switch (effect) {
    case VisualEffect::None:
      break;
    case VisualEffect::Blur:
      // The accent blur is drawn behind the client area only, and the caption DWM
      // draws over it stays opaque - a transparent caption color does not help, it
      // shows white. A system backdrop covers the whole window, caption included, so
      // it is the better match wherever there is one, even though the nearest kind is
      // the acrylic one.
      if (build >= kBuildSystemBackdrop) {
        recipe.backdrop = kBackdropAcrylic;
      } else {
        recipe.accent = kAccentEnableBlurBehind;
      }
      break;
    case VisualEffect::Acrylic:
    case VisualEffect::Hud:
    case VisualEffect::Popover:
    case VisualEffect::Menu:
      if (build >= kBuildSystemBackdrop) {
        recipe.backdrop = kBackdropAcrylic;
      } else if (build >= kBuildAcrylicAccent) {
        recipe.accent = kAccentEnableAcrylicBlurBehind;
      }
      break;
    case VisualEffect::Mica:
      if (build >= kBuildSystemBackdrop) recipe.backdrop = kBackdropMica;
      break;
    case VisualEffect::MicaAlt:
      if (build >= kBuildSystemBackdrop) recipe.backdrop = kBackdropMicaAlt;
      break;
  }
  return recipe;
}

// -1 on every side turns the whole client area into the compositor's frame. A system
// backdrop is drawn on that frame and nowhere else. A blur-behind accent is the other way
// round: it is drawn behind the client area, and the frame, where there is any, covers it.
// A see-through background color is an accent too, but only ever shown through a child
// that covers the client area (a Flutter view), and that has been found to need the frame.
void UpdateFrameExtent(HWND hwnd) {
  const auto effect = static_cast<VisualEffect>(
      reinterpret_cast<uintptr_t>(GetPropW(hwnd, kVisualEffectProperty)));
  const bool whole = effect != VisualEffect::None
                         ? RecipeFor(effect).backdrop != kBackdropNone
                         : GetPropW(hwnd, kTranslucentBackgroundProperty) != nullptr;
  const int extent = whole ? -1 : 0;
  MARGINS margins = {extent, extent, extent, extent};
  DwmExtendFrameIntoClientArea(hwnd, &margins);
}

}  // namespace

// What a window looked like before it was made full screen, so that leaving full screen
// restores exactly that. Windows has no full-screen window state of its own — a full
// screen window is an ordinary window without a frame, sized to the monitor — so the
// library has to remember which of its windows are in that state. Reading it back from
// the geometry instead would make anything that moves or resizes the window look like
// leaving full screen, and the frame would then never be restored.
struct FullScreenState {
  WINDOWPLACEMENT placement;
  LONG_PTR style;
  LONG_PTR ex_style;
};
static std::unordered_map<HWND, FullScreenState> g_full_screen_windows;

// Caption policies refer to the frame restored after fullscreen, not its
// temporary WS_POPUP style. MIN/MAX bits stay intact while the group is hidden.
static LONG_PTR CaptionStyle(HWND hwnd) {
  const auto full = g_full_screen_windows.find(hwnd);
  return full == g_full_screen_windows.end() ? GetWindowLongPtrW(hwnd, GWL_STYLE)
                                             : full->second.style;
}
static void SetCaptionStyle(HWND hwnd, LONG_PTR style, bool notify_frame_changed = true) {
  constexpr LONG_PTR buttons = WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
  auto full = g_full_screen_windows.find(hwnd);
  if (full != g_full_screen_windows.end())
    full->second.style = (full->second.style & ~buttons) | (style & buttons);
  const auto actual = GetWindowLongPtrW(hwnd, GWL_STYLE);
  SetWindowLongPtrW(hwnd, GWL_STYLE, (actual & ~buttons) | (style & buttons));
  if (notify_frame_changed) {
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  }
}
static bool NativeClosable(HWND hwnd) {
  if (g_full_screen_windows.count(hwnd)) {
    if (auto* policy = static_cast<ControlButtonPolicy*>(GetPropW(hwnd, kControlPolicyProperty)))
      return policy->closable;
  }
  if (!(CaptionStyle(hwnd) & WS_SYSMENU)) return false;
  HMENU menu = GetSystemMenu(hwnd, FALSE);
  if (!menu) return g_full_screen_windows.count(hwnd) != 0;
  const UINT state = GetMenuState(menu, SC_CLOSE, MF_BYCOMMAND);
  return state != static_cast<UINT>(-1) && !(state & (MF_DISABLED | MF_GRAYED));
}
static ControlButtonPolicy* ControlPolicy(HWND hwnd, bool create) {
  if (!hwnd || !::IsWindow(hwnd)) return nullptr;
  auto* policy = static_cast<ControlButtonPolicy*>(GetPropW(hwnd, kControlPolicyProperty));
  if (!policy && create) {
    policy = new ControlButtonPolicy;
    policy->closable = NativeClosable(hwnd);
    policy->visible = (CaptionStyle(hwnd) & WS_SYSMENU) != 0;
    if (!SetPropW(hwnd, kControlPolicyProperty, policy)) {
      delete policy;
      return nullptr;
    }
  }
  return policy;
}
static void ApplyControlPolicy(HWND hwnd, const ControlButtonPolicy& policy,
                               bool notify_frame_changed = true) {
  auto style = CaptionStyle(hwnd);
  // The app-drawn caption still needs the system menu and MIN/MAX styles for
  // native commands and Windows 11 snap layouts while the title bar is hidden.
  const bool system_menu = policy.visible || GetPropW(hwnd, kTitleBarHiddenProperty);
  if (system_menu) style |= WS_SYSMENU;
  else style &= ~WS_SYSMENU;
  SetCaptionStyle(hwnd, style, notify_frame_changed);
  if (HMENU menu = GetSystemMenu(hwnd, FALSE)) {
    EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND |
        (policy.closable ? MF_ENABLED : (MF_DISABLED | MF_GRAYED)));
    // DrawMenuBar triggers classic non-client caption painting when DWM
    // non-client rendering is temporarily off (e.g. leaving fullscreen); a
    // hidden-title-bar window has no native caption bar to redraw.
    if (!GetPropW(hwnd, kTitleBarHiddenProperty))
      DrawMenuBar(hwnd);
  }
}

// Emits the full-screen pair; defined with the rest of the window events in
// window_manager_windows.cpp.
void NotifyWindowFullScreenChanged(HWND hwnd, bool is_full_screen);

// The frame bits taken away while a window is full screen, and put back afterwards.
static constexpr LONG_PTR kFullScreenRemovedStyle = WS_CAPTION | WS_THICKFRAME;
static constexpr LONG_PTR kFullScreenRemovedExStyle =
    WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE | WS_EX_STATICEDGE;

// Adds or removes the window's taskbar button. The shell owns that button, so this is
// the only way to change it on a window that is already on screen; the window style
// alternative (WS_EX_TOOLWINDOW) only takes effect while the window is hidden and also
// drops it from Alt+Tab.
static void ApplyTaskbarVisibility(HWND hwnd, bool is_visible) {
  const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  ITaskbarList* taskbar = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&taskbar)))) {
    if (SUCCEEDED(taskbar->HrInit())) {
      if (is_visible)
        taskbar->AddTab(hwnd);
      else
        taskbar->DeleteTab(hwnd);
    }
    taskbar->Release();
  }
  // RPC_E_CHANGED_MODE says the thread already belongs to another apartment, which is
  // then not ours to leave.
  if (SUCCEEDED(com))
    CoUninitialize();
}

#ifndef NATIVEAPI_ENABLE_WINUI3
// Keep the native sizing/caption styles, but give the top non-client band to the
// content (WM_NCCALCSIZE) when the title bar is hidden. While the compositor draws the
// frame the rest of the sizing frame remains, and the top edge stays resizable through
// hit testing: the window answers HTTOP there, and child windows covering the content
// let the hit test through to it. Without the compositor's frame (no shadow, a custom
// shadow, a shape) the content takes the whole window and every edge is hit-tested so.

// The resize hit code for a screen point on a resize edge of `root` that the system no
// longer hit-tests itself, or 0.
static LRESULT HiddenFrameResizeHit(HWND root, LPARAM point) {
  if (!GetPropW(root, kTitleBarHiddenProperty) || IsZoomed(root) ||
      !(GetWindowLongPtrW(root, GWL_STYLE) & WS_THICKFRAME))
    return 0;
  RECT window;
  GetWindowRect(root, &window);
  const bool frameless = GetPropW(root, kFramelessClientProperty) != nullptr;
  int frame;
  if (frameless) {
    // The system's resize border (SM_CXSIZEFRAME plus SM_CXPADDEDBORDER) at 96 DPI.
    frame = static_cast<int>(std::lround(8 * GetScaleFactorForWindow(root)));
  } else {
    // The sizing frame is as thick at the top as on the left, where it is still in place.
    POINT client_origin = {0, 0};
    ClientToScreen(root, &client_origin);
    frame = client_origin.x - window.left;
  }
  // GET_X_LPARAM / GET_Y_LPARAM, without <windowsx.h>: its IsMaximized() and
  // IsMinimized() macros would rename Window's methods of the same name.
  const int x = static_cast<short>(LOWORD(point));
  const int y = static_cast<short>(HIWORD(point));
  if (y < window.top || y >= window.bottom || x < window.left || x >= window.right) return 0;
  const bool top = y < window.top + frame;
  const bool left = x < window.left + frame;
  const bool right = x >= window.right - frame;
  // With a frame in place only the top band is the client's; the system answers the rest.
  if (!frameless) {
    if (!top) return 0;
    return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
  }
  const bool bottom = y >= window.bottom - frame;
  if (top) return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
  if (bottom) return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
  if (left) return HTLEFT;
  if (right) return HTRIGHT;
  return 0;
}

// Whether a screen point (WM_NCHITTEST's lParam) is on the app-drawn maximize
// button of |root|, and where in its content area, in physical pixels.
static bool IsOverMaximizeButton(HWND root, LPARAM point, POINT* client = nullptr) {
  const auto* area = static_cast<MaximizeButtonArea*>(GetPropW(root, kMaximizeButtonProperty));
  if (!area) return false;
  POINT local = {static_cast<short>(LOWORD(point)), static_cast<short>(HIWORD(point))};
  if (!ScreenToClient(root, &local)) return false;
  const double scale = GetScaleFactorForWindow(root);
  const double x = local.x / scale, y = local.y / scale;
  const Rectangle& b = area->bounds;
  if (x < b.x || y < b.y || x >= b.x + b.width || y >= b.y + b.height) return false;
  if (client) *client = local;
  return true;
}

// The innermost visible, enabled content window under a client point of |root|.
static HWND ContentWindowAt(HWND root, POINT client, POINT* local) {
  HWND target = root;
  POINT at = client;
  for (int depth = 0; depth < 32; ++depth) {
    HWND child = ChildWindowFromPointEx(target, at, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED |
                                                        CWP_SKIPTRANSPARENT);
    if (!child || child == target) break;
    MapWindowPoints(target, child, &at, 1);
    target = child;
  }
  *local = at;
  return target;
}

static MaximizeButtonArea* GetMaximizeButtonAreaIfSame(HWND root, uint64_t area_id) {
  if (!root || !IsWindow(root)) return nullptr;
  auto* area = static_cast<MaximizeButtonArea*>(GetPropW(root, kMaximizeButtonProperty));
  return (area && area->id == area_id) ? area : nullptr;
}

static void RearmClientMouseLeave(HWND target) {
  if (!target || !IsWindow(target)) return;
  TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, target, 0};
  TrackMouseEvent(&track);
}

static bool IsCursorInClientWindow(HWND target) {
  if (!target || !IsWindow(target)) return false;
  POINT pt = {};
  if (!GetCursorPos(&pt)) return false;
  HWND under = WindowFromPoint(pt);
  if (!under || (under != target && !IsChild(target, under))) return false;
  if (GetWindowThreadProcessId(under, nullptr) != GetCurrentThreadId()) return false;
  return SendMessageW(under, WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)) == HTCLIENT;
}

static bool IsCursorOverMaximizeButtonForTarget(HWND root, HWND target) {
  if (!root || !target || !IsWindowVisible(root) || IsIconic(root)) return false;
  if (GetCapture() != nullptr) return false;
  POINT cursor = {};
  if (!GetCursorPos(&cursor)) return false;
  const LPARAM lp = MAKELPARAM(cursor.x, cursor.y);
  POINT client = {};
  if (!IsOverMaximizeButton(root, lp, &client)) return false;
  if (GetPropW(root, kTitleBarHiddenProperty) && HiddenFrameResizeHit(root, lp) != 0) return false;
  HWND under = WindowFromPoint(cursor);
  if (!under || GetAncestor(under, GA_ROOT) != root) return false;
  POINT local = {};
  return ContentWindowAt(root, client, &local) == target;
}

static void ArmNonClientMouseLeave(HWND root, MaximizeButtonArea* area) {
  if (area->tracking_leave) return;
  TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE | TME_NONCLIENT, root, 0};
  area->tracking_leave = TrackMouseEvent(&track) != FALSE;
}

static void ForwardLeaveToContent(HWND root, MaximizeButtonArea* area, HWND target) {
  if (!target || !IsWindow(target)) return;
  const uint64_t area_id = area->id;
  const bool prev = area->forwarding_leave;
  area->forwarding_leave = true;
  SendMessageW(target, WM_MOUSELEAVE, 0, 0);
  if (auto* current = GetMaximizeButtonAreaIfSame(root, area_id)) {
    current->forwarding_leave = prev;
  }
}

// Passes a non-client mouse message over the maximize button on to the content
// as the client message it would have been, so the app's button sees it.
static void ForwardToContent(HWND root, MaximizeButtonArea* area, UINT message, LPARAM point) {
  POINT client = {static_cast<short>(LOWORD(point)), static_cast<short>(HIWORD(point))};
  ScreenToClient(root, &client);
  POINT local = {};
  HWND target = ContentWindowAt(root, client, &local);
  const uint64_t area_id = area->id;
  if (area->hovered && area->hovered != target && IsWindow(area->hovered) &&
      GetCapture() != area->hovered) {
    HWND previous = area->hovered;
    area->hovered = nullptr;
    if (area->suppressed_leave == previous) area->suppressed_leave = nullptr;
    ForwardLeaveToContent(root, area, previous);
    area = GetMaximizeButtonAreaIfSame(root, area_id);
    if (!area || !IsWindow(target)) return;
  }
  WPARAM keys = 0;
  if (GetKeyState(VK_LBUTTON) < 0) keys |= MK_LBUTTON;
  if (GetKeyState(VK_RBUTTON) < 0) keys |= MK_RBUTTON;
  if (GetKeyState(VK_MBUTTON) < 0) keys |= MK_MBUTTON;
  if (GetKeyState(VK_SHIFT) < 0) keys |= MK_SHIFT;
  if (GetKeyState(VK_CONTROL) < 0) keys |= MK_CONTROL;
  if (message == WM_LBUTTONDOWN) keys |= MK_LBUTTON;
  if (message == WM_LBUTTONUP) keys &= ~static_cast<WPARAM>(MK_LBUTTON);
  area->hovered = target;
  const bool prev = area->forwarding_client;
  area->forwarding_client = true;
  SendMessageW(target, message, keys, MAKELPARAM(local.x, local.y));
  if (auto* current = GetMaximizeButtonAreaIfSame(root, area_id)) {
    current->forwarding_client = prev;
  }
}

// Keeps the content window's client WM_MOUSELEAVE tracking in sync while the
// maximize button answers HTMAXBUTTON:
// - Suppresses the spurious WM_MOUSELEAVE that Win32 posts both when moving
//   from client area onto the button and when the content calls
//   TrackMouseEvent(TME_LEAVE) on a forwarded WM_MOUSEMOVE (because the
//   content returned HTTRANSPARENT over the button).
// - When real client WM_MOUSEMOVE resumes, drops the button hover state so a
//   delayed WM_NCMOUSELEAVE cannot cancel hover on an adjacent widget, and
//   re-arms client TME_LEAVE so leaving the window still fires WM_MOUSELEAVE.
// - When capture ends after leaving HTMAXBUTTON during a drag, re-arms client
//   TME_LEAVE so leaving the window without another move still fires leave.
static std::optional<LRESULT> HandleMaximizeButtonContentMessage(HWND target, HWND root,
                                                                 UINT message, WPARAM wp,
                                                                 LPARAM lp) {
  auto* area = static_cast<MaximizeButtonArea*>(GetPropW(root, kMaximizeButtonProperty));
  if (!area) return std::nullopt;
  if (message == WM_MOUSELEAVE) {
    if (!area->forwarding_leave) {
      if (area->hovered == target) {
        area->suppressed_leave = target;
        return 0;
      }
      if (IsCursorOverMaximizeButtonForTarget(root, target)) {
        area->hovered = target;
        area->suppressed_leave = target;
        ArmNonClientMouseLeave(root, area);
        return 0;
      }
    }
    if (area->suppressed_leave == target) {
      area->suppressed_leave = nullptr;
    }
    return std::nullopt;
  }
  if (message == WM_MOUSEMOVE) {
    if (!area->forwarding_client && GetCapture() != target) {
      if (area->hovered == target) {
        area->hovered = nullptr;
      }
      if (area->suppressed_leave == target) {
        area->suppressed_leave = nullptr;
        RearmClientMouseLeave(target);
      }
    }
    return std::nullopt;
  }
  if ((message == WM_LBUTTONUP || message == WM_CAPTURECHANGED) && !area->forwarding_client &&
      area->suppressed_leave == target) {
    const LRESULT result = DefSubclassProc(target, message, wp, lp);
    if (IsWindow(root)) {
      auto* current = static_cast<MaximizeButtonArea*>(GetPropW(root, kMaximizeButtonProperty));
      if (current && current->suppressed_leave == target && current->hovered != target &&
          GetCapture() != target) {
        current->suppressed_leave = nullptr;
        RearmClientMouseLeave(target);
      }
    }
    return result;
  }
  return std::nullopt;
}

// The maximize button's share of the window procedure: answer the hit test,
// and hand hover, press and release to the content instead of letting
// DefWindowProc run its caption-button loop (it would draw a classic button
// and maximize on its own).
static std::optional<LRESULT> HandleMaximizeButtonArea(HWND hwnd, UINT message, WPARAM wp,
                                                       LPARAM lp) {
  auto* area = static_cast<MaximizeButtonArea*>(GetPropW(hwnd, kMaximizeButtonProperty));
  if (!area) return std::nullopt;
  switch (message) {
    case WM_NCHITTEST:
      if (!IsOverMaximizeButton(hwnd, lp)) return std::nullopt;
      // A resize border overlapping the button keeps working.
      if (GetPropW(hwnd, kTitleBarHiddenProperty) && HiddenFrameResizeHit(hwnd, lp) != 0)
        return std::nullopt;
      return HTMAXBUTTON;
    case WM_NCMOUSEMOVE:
      if (wp != HTMAXBUTTON) {
        if (area->hovered && IsWindow(area->hovered) && GetCapture() != area->hovered) {
          HWND target = area->hovered;
          area->hovered = nullptr;
          if (area->suppressed_leave == target) area->suppressed_leave = nullptr;
          ForwardLeaveToContent(hwnd, area, target);
        } else {
          if (area->hovered && !IsWindow(area->hovered) &&
              area->suppressed_leave == area->hovered) {
            area->suppressed_leave = nullptr;
          }
          area->hovered = nullptr;
        }
        break;
      }
      ArmNonClientMouseLeave(hwnd, area);
      ForwardToContent(hwnd, area, WM_MOUSEMOVE, lp);
      return 0;
    case WM_NCMOUSELEAVE: {
      area->tracking_leave = false;
      // A forwarded press lets the content capture the mouse. Leaving this
      // non-client button then does not mean leaving the content: it still
      // owns the drag and receives client move/up messages. A synthetic leave
      // here would remove Flutter's pressed pointer before its release.
      HWND target = area->hovered;
      area->hovered = nullptr;
      if (target && IsWindow(target) && GetCapture() != target) {
        const uint64_t area_id = area->id;
        const bool in_client = IsCursorInClientWindow(target);
        auto* current = GetMaximizeButtonAreaIfSame(hwnd, area_id);
        if (!current || !IsWindow(target) || GetCapture() == target ||
            current->hovered == target) {
          break;
        }
        if (in_client) {
          if (current->suppressed_leave == target) {
            current->suppressed_leave = nullptr;
            RearmClientMouseLeave(target);
          }
        } else {
          if (current->suppressed_leave == target) current->suppressed_leave = nullptr;
          ForwardLeaveToContent(hwnd, current, target);
        }
      } else if (target && !IsWindow(target) && area->suppressed_leave == target) {
        area->suppressed_leave = nullptr;
      }
      break;  // DefWindowProc has its own bookkeeping for it.
    }
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
      if (wp != HTMAXBUTTON) break;
      ArmNonClientMouseLeave(hwnd, area);
      ForwardToContent(hwnd, area, WM_LBUTTONDOWN, lp);
      return 0;
    case WM_NCLBUTTONUP:
      if (wp != HTMAXBUTTON) break;
      ArmNonClientMouseLeave(hwnd, area);
      ForwardToContent(hwnd, area, WM_LBUTTONUP, lp);
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTMAXBUTTON && reinterpret_cast<HWND>(wp) == hwnd) {
        HWND target = (area->hovered && IsWindow(area->hovered)) ? area->hovered : nullptr;
        if (!target) {
          POINT pt = {};
          if (GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)) {
            POINT local = {};
            target = ContentWindowAt(hwnd, pt, &local);
          }
        }
        if (target && target != hwnd && IsWindow(target) &&
            SendMessageW(target, WM_SETCURSOR, reinterpret_cast<WPARAM>(target),
                         MAKELPARAM(HTCLIENT, HIWORD(lp)))) {
          return TRUE;
        }
      }
      break;
    case WM_MOUSELEAVE:
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
      return HandleMaximizeButtonContentMessage(hwnd, hwnd, message, wp, lp);
    default:
      break;
  }
  return std::nullopt;
}

// Subclass of the child windows of a window with a hidden title bar. A child that
// covers the content (a Flutter view, for one) is hit-tested before its parent;
// on a resize edge it steps aside so the parent can answer it.
static LRESULT CALLBACK TopEdgeChildProc(HWND child, UINT message, WPARAM wp, LPARAM lp,
                                         UINT_PTR subclass_id, DWORD_PTR) {
  if (message == WM_NCHITTEST) {
    // HTTRANSPARENT passes the hit test on to windows of the same thread only.
    HWND root = GetAncestor(child, GA_ROOT);
    if (root && (HiddenFrameResizeHit(root, lp) != 0 || IsOverMaximizeButton(root, lp)) &&
        GetWindowThreadProcessId(root, nullptr) == GetCurrentThreadId())
      return HTTRANSPARENT;
  } else if (message == WM_MOUSELEAVE || message == WM_MOUSEMOVE || message == WM_LBUTTONUP ||
             message == WM_CAPTURECHANGED) {
    HWND root = GetAncestor(child, GA_ROOT);
    if (root && GetWindowThreadProcessId(root, nullptr) == GetCurrentThreadId()) {
      if (auto handled = HandleMaximizeButtonContentMessage(child, root, message, wp, lp))
        return *handled;
    }
  } else if (message == WM_NCDESTROY) {
    HWND root = GetAncestor(child, GA_ROOT);
    if (root && GetWindowThreadProcessId(root, nullptr) == GetCurrentThreadId()) {
      if (auto* area = static_cast<MaximizeButtonArea*>(GetPropW(root, kMaximizeButtonProperty))) {
        if (area->hovered == child) area->hovered = nullptr;
        if (area->suppressed_leave == child) area->suppressed_leave = nullptr;
      }
    }
    RemoveWindowSubclass(child, TopEdgeChildProc, subclass_id);
  }
  return DefSubclassProc(child, message, wp, lp);
}

static BOOL CALLBACK AttachTopEdgeChild(HWND child, LPARAM) {
  // Fails for windows of other threads, which cannot be subclassed; that is fine.
  SetWindowSubclass(child, TopEdgeChildProc, 1, 0);
  return TRUE;
}

// Clears the non-client resize border (WindowRect - ClientRect) of a
// compositor-framed hidden-title-bar window to GDI black (BGRA 0x00000000,
// which DWM composites as transparent), removing any opaque Aero Basic border
// pixels painted while DWM non-client rendering was detached in fullscreen.
static void ClearHiddenTitleBarNonClientBorder(HWND hwnd) {
  HDC wdc = GetWindowDC(hwnd);
  if (!wdc) return;
  RECT wr = {}, cr = {};
  if (GetWindowRect(hwnd, &wr) && GetClientRect(hwnd, &cr)) {
    MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&cr), 2);
    OffsetRect(&cr, -wr.left, -wr.top);
    OffsetRect(&wr, -wr.left, -wr.top);
    ExcludeClipRect(wdc, cr.left, cr.top, cr.right, cr.bottom);
    FillRect(wdc, &wr, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
  }
  ReleaseDC(hwnd, wdc);
}

static std::optional<LRESULT> HandleHiddenTitleBarFrame(HWND hwnd, UINT message, WPARAM wp,
                                                        LPARAM lp) {
  if (message == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE) {
    if (GetPropW(hwnd, kTitleBarHiddenProperty)) AttachTopEdgeChild(reinterpret_cast<HWND>(lp), 0);
    return std::nullopt;
  }
  if (!GetPropW(hwnd, kTitleBarHiddenProperty)) return std::nullopt;
  const bool frameless = GetPropW(hwnd, kFramelessClientProperty) != nullptr;
  if (message == WM_NCCALCSIZE && !wp) {
    auto* proposed = reinterpret_cast<RECT*>(lp);
    const RECT window = *proposed;
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    if (frameless)
      *proposed = window;
    else
      proposed->top = window.top;
    return result;
  }
  if (message == WM_NCCALCSIZE && wp) {
    auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
    const RECT proposed = params->rgrc[0];
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    // A full screen window keeps WS_MAXIMIZE when it was maximized, but it has no
    // frame to hang past the monitor and must cover the taskbar too.
    if (!IsZoomed(hwnd) || g_full_screen_windows.count(hwnd)) {
      if (frameless)
        params->rgrc[0] = proposed;
      else
        params->rgrc[0].top = proposed.top;
      return result;
    }
    // The maximized frame extends beyond the work area by its resize borders.
    // Fit the captionless client to the work area, excluding those borders.
    // During WM_NCCALCSIZE the window still has its previous rect (the
    // minimized placeholder at (-32000, -32000) when restoring from minimized),
    // so query the monitor for the proposed rect it is moving to.
    MONITORINFO monitor = {sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST), &monitor))
      params->rgrc[0] = monitor.rcWork;
    return result;
  }
  if (message == WM_NCHITTEST) {
    const LRESULT hit = DefSubclassProc(hwnd, message, wp, lp);
    if (hit != HTCLIENT) return hit;
    const LRESULT edge = HiddenFrameResizeHit(hwnd, lp);
    return edge != 0 ? edge : hit;
  }
  // Never let legacy UxTheme paint a classic Win7-style caption or frame over a
  // hidden-title-bar window (e.g. during style/placement transitions such as
  // leaving borderless fullscreen before DWM re-composes the non-client area).
  constexpr UINT kNcUahDrawCaption = 0x00AE;
  constexpr UINT kNcUahDrawFrame = 0x00AF;
  if (message == kNcUahDrawCaption || message == kNcUahDrawFrame)
    return 0;
  // When the compositor owns the frame (!frameless), never alter WM_NCPAINT's
  // wParam (passing a custom HRGN disables DWM non-client rendering) and leave
  // messages untouched whenever dwm.exe is actively compositing. Only while
  // dwm.exe is detached (between WM_DWMNCRENDERINGCHANGED(FALSE) in fullscreen
  // and WM_DWMNCRENDERINGCHANGED(TRUE) after leaving fullscreen), preserve the
  // top client band across DefSubclassProc(WM_NCPAINT) and clear the resize
  // borders back to transparent black so neither the top classic caption nor
  // the left/right/bottom classic border ever appears.
  if (!frameless) {
    if (!GetPropW(hwnd, kDwmNcDisabledProperty))
      return std::nullopt;
    if (message == WM_NCPAINT) {
      RECT wr = {}, cr = {};
      GetWindowRect(hwnd, &wr);
      GetClientRect(hwnd, &cr);
      MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&cr), 2);
      const int cw = cr.right - cr.left;
      const int ch = cr.bottom - cr.top;
      const int band_h = ch < 80 ? ch : 80;
      const int ox = cr.left - wr.left;
      const int oy = cr.top - wr.top;
      HDC wdc = (cw > 0 && band_h > 0) ? GetWindowDC(hwnd) : nullptr;
      HDC mem = wdc ? CreateCompatibleDC(wdc) : nullptr;
      HBITMAP saved = (wdc && mem) ? CreateCompatibleBitmap(wdc, cw, band_h) : nullptr;
      HGDIOBJ old = saved ? SelectObject(mem, saved) : nullptr;
      if (saved)
        BitBlt(mem, 0, 0, cw, band_h, wdc, ox, oy, SRCCOPY);
      if (wdc)
        ReleaseDC(hwnd, wdc);

      const LRESULT r = DefSubclassProc(hwnd, message, wp, lp);

      if (saved) {
        wdc = GetWindowDC(hwnd);
        if (wdc) {
          BitBlt(wdc, ox, oy, cw, band_h, mem, 0, 0, SRCCOPY);
          ReleaseDC(hwnd, wdc);
        }
        SelectObject(mem, old);
        DeleteObject(saved);
      }
      if (mem)
        DeleteDC(mem);
      ClearHiddenTitleBarNonClientBorder(hwnd);
      return r;
    }
  }
  if (message == WM_WINDOWPOSCHANGING && lp) {
    auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
    if (!(pos->flags & SWP_NOMOVE)) {
      RECT cur{};
      if (GetWindowRect(hwnd, &cur) && (pos->x != cur.left || pos->y != cur.top)) {
        pos->flags |= SWP_NOCOPYBITS;
      }
    }
    return std::nullopt;
  }
  if (message == WM_NCPAINT)
    return 0;
  // A frameless window has no non-client area to repaint. On Windows 10 with
  // DWM non-client rendering disabled, DefWindowProc(WM_NCACTIVATE, wp, -1)
  // can still briefly paint the classic caption and border on activation;
  // returning TRUE lets activation proceed without non-client painting.
  if (message == WM_NCACTIVATE) {
    if (IsIconic(hwnd))
      return DefSubclassProc(hwnd, message, wp, lp);
    return TRUE;
  }
  if (message == WM_SETTEXT || message == WM_SETICON) {
    // These paint the caption right away. Taking WS_VISIBLE off for the call keeps the
    // paint off the screen without hiding the window (what Chromium does as well).
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (style & WS_VISIBLE) SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~WS_VISIBLE);
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    if (style & WS_VISIBLE) SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    return result;
  }
  return std::nullopt;
}
#endif

static bool HasWindowRegion(HWND hwnd) {
  RECT box = {};
  return GetWindowRgnBox(hwnd, &box) != ERROR;
}

// Removes a region the visual style put on a window with a hidden title bar. Without the
// compositor's frame the style clips the window to the rounded corners of the classic
// frame it would draw, which this window does not have. Shapes are left alone.
static void DropThemeRegion(HWND hwnd) {
  if (!GetPropW(hwnd, kTitleBarHiddenProperty) || GetPropW(hwnd, kShapedProperty) ||
      !HasWindowRegion(hwnd))
    return;
  // No redraw from SetWindowRgn, and no erase: see SetShape.
  SetWindowRgn(hwnd, nullptr, FALSE);
  RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
}

// Who draws a window's frame, decided from its flags in this one place. The compositor
// draws it, with its shadow (and on Windows 11 the rounded corners and the thin border),
// unless the window has a hidden title bar and either has no shadow or core draws the
// shadow: a custom shadow, or a shape, which the compositor's frame would not follow.
// System-decorated windows always keep the compositor's frame, because disabling DWM
// non-client rendering degrades the native title bar and borders to the classic theme.
// A window with a hidden title bar and no frame from the compositor has no frame at all
// (kFramelessClientProperty): the sizing frame would otherwise be painted in the classic
// theme. `keep_content` keeps the client area where it is on screen when the frame comes or
// goes, so neither the content nor the shape coordinates move.
static void UpdateFrameRendering(HWND hwnd, bool keep_content) {
  const bool hidden = GetPropW(hwnd, kTitleBarHiddenProperty) != nullptr;
  const bool shadow = GetPropW(hwnd, kNoShadowProperty) == nullptr;
#ifdef NATIVEAPI_ENABLE_WINUI3
  // Keep DWM non-client rendering enabled for TitleBarStyle::Hidden and
  // explicit frameless WinUI 3 windows when system shadow is wanted, so
  // Windows 11 draws hardware rounded corners, 1px DWM border, and Fluent
  // shadow cleanly. When shadow is explicitly disabled (e.g. transparent
  // floating tooltips/popovers that draw their own border and Composition
  // shadow), disable DWM non-client rendering, border, and corner rounding so
  // DWM never wraps the popup in a second outer window frame.
  const bool translucent = GetPropW(hwnd, kTranslucentBackgroundProperty) != nullptr;
  const bool no_redirection = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0;
  const bool compositor =
      !hidden || (translucent && !no_redirection) ||
      (shadow && !GetPropW(hwnd, kShapedProperty) && !GetPropW(hwnd, shape_shadow::kConfig));
#else
  const bool compositor = !hidden || (shadow && !(GetPropW(hwnd, kExplicitFramelessProperty) ||
                                                  GetPropW(hwnd, kShapedProperty) ||
                                                  GetPropW(hwnd, shape_shadow::kConfig)));
#endif
  DWMNCRENDERINGPOLICY policy = compositor ? DWMNCRP_USEWINDOWSTYLE : DWMNCRP_DISABLED;
  DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
  constexpr DWORD kDwmwaWindowCornerPreference = 33;
  constexpr DWORD kDwmwaBorderColor = 34;
#ifdef NATIVEAPI_ENABLE_WINUI3
  const bool suppress_border = hidden && (!compositor || (translucent && no_redirection));
#else
  const bool suppress_border = hidden && !compositor;
#endif
  const COLORREF border_color = suppress_border ? 0xFFFFFFFEu : 0xFFFFFFFFu;
  DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &border_color, sizeof(border_color));
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (hidden && !shadow && !GetPropW(hwnd, kCornerPreferenceProperty)) {
    constexpr DWORD kDwmCornerDoNotRound = 1;
    DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &kDwmCornerDoNotRound,
                          sizeof(kDwmCornerDoNotRound));
  }
#endif
  // Before the shadow below reads the region for its contour.
  DropThemeRegion(hwnd);
  if (hidden && shadow && !compositor)
    shape_shadow::Refresh(hwnd);
  else
    shape_shadow::Clear(hwnd);
#ifndef NATIVEAPI_ENABLE_WINUI3
  const bool frameless = hidden && !compositor;
  if (frameless == (GetPropW(hwnd, kFramelessClientProperty) != nullptr)) return;
  if (frameless)
    SetPropW(hwnd, kFramelessClientProperty, reinterpret_cast<HANDLE>(1));
  else
    RemovePropW(hwnd, kFramelessClientProperty);
  if (!keep_content) return;
  RECT before{};
  GetClientRect(hwnd, &before);
  MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&before), 2);
  SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
               SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                   SWP_FRAMECHANGED);
  // A maximized or full screen window fills its monitor whatever the frame.
  if (IsZoomed(hwnd) || IsIconic(hwnd) || g_full_screen_windows.count(hwnd)) return;
  RECT after{}, window{};
  GetClientRect(hwnd, &after);
  MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT*>(&after), 2);
  GetWindowRect(hwnd, &window);
  window.left += before.left - after.left;
  window.top += before.top - after.top;
  window.right += before.right - after.right;
  window.bottom += before.bottom - after.bottom;
  SetWindowPos(hwnd, nullptr, window.left, window.top, window.right - window.left,
               window.bottom - window.top, SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
#endif
}

// Native controls and host renderers may call SetFocus() from their mouse-down
// handler even after MA_NOACTIVATE. Reject that focus at the child as well as
// the toplevel, without swallowing the mouse message that triggered it.
static bool RejectBlockedFocus(HWND target, HWND previous) {
  HWND root = GetAncestor(target, GA_ROOT);
  if (!(GetWindowLongPtrW(root, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) return false;
  static thread_local bool restoring = false;
  if (!restoring) {
    restoring = true;
    const bool can_restore = previous && IsWindow(previous) &&
                             GetAncestor(previous, GA_ROOT) != root &&
                             GetWindowThreadProcessId(previous, nullptr) == GetCurrentThreadId();
    SetFocus(can_restore ? previous : nullptr);
    HWND foreground = static_cast<HWND>(GetPropW(root, kFocusReturnWindowProperty));
    if (!foreground || !IsWindow(foreground) || foreground == root) {
      HWND prev_root = can_restore ? GetAncestor(previous, GA_ROOT) : nullptr;
      foreground = (prev_root && prev_root != root) ? prev_root : GetWindow(root, GW_OWNER);
    }
    if (foreground && IsWindow(foreground) && foreground != root &&
        !(GetWindowLongPtrW(foreground, GWL_EXSTYLE) & WS_EX_NOACTIVATE) &&
        GetForegroundWindow() == root) {
      SetForegroundWindow(foreground);
    }
    restoring = false;
  }
  return true;
}

static LRESULT CALLBACK FocusPolicyChildProc(HWND child, UINT message, WPARAM wp, LPARAM lp,
                                             UINT_PTR subclass_id, DWORD_PTR) {
  if (message == WM_MOUSEACTIVATE) {
    HWND root = GetAncestor(child, GA_ROOT);
    if (root && (GetWindowLongPtrW(root, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
      HWND foreground = GetForegroundWindow();
      if (foreground && foreground != root)
        SetPropW(root, kFocusReturnWindowProperty, foreground);
      return MA_NOACTIVATE;
    }
  }
  if (message == WM_SETFOCUS && RejectBlockedFocus(child, reinterpret_cast<HWND>(wp)))
    return 0;
  if (message == WM_NCDESTROY)
    RemoveWindowSubclass(child, FocusPolicyChildProc, subclass_id);
  return DefSubclassProc(child, message, wp, lp);
}

static BOOL CALLBACK InstallFocusPolicyChild(HWND child, LPARAM) {
  SetWindowSubclass(child, FocusPolicyChildProc,
                    reinterpret_cast<UINT_PTR>(&FocusPolicyChildProc), 0);
  return TRUE;
}

// Registry entries follow the HWND lifetime, not any one C++ wrapper.
static LRESULT WindowLifetimeMessage(HWND hwnd, UINT message, WPARAM wp, LPARAM lp,
                                     UINT_PTR subclass_id, DWORD_PTR reference);
static LRESULT CALLBACK WindowLifetimeProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp,
                                           UINT_PTR subclass_id, DWORD_PTR reference) {
  // Changes WindowPropertyChangedEvent reports, whoever makes them: the text,
  // the styles, and a Z-order change that may move the window in or out of the
  // topmost band.
  const auto* pos = message == WM_WINDOWPOSCHANGED ? reinterpret_cast<const WINDOWPOS*>(lp)
                                                   : nullptr;
  const bool full_property_change = message == WM_SETTEXT || message == WM_STYLECHANGED;
  const bool zorder_change = !full_property_change && pos && !(pos->flags & SWP_NOZORDER);
  const LRESULT result = WindowLifetimeMessage(hwnd, message, wp, lp, subclass_id, reference);
  if (message == WM_DPICHANGED && IsWindow(hwnd)) {
    InvalidateScreenLayoutCache();
    detail::HandleDockMessage(hwnd, message, wp, lp);
  } else if (message == WM_DISPLAYCHANGE) {
    InvalidateScreenLayoutCache();
  }
  if (full_property_change && IsWindow(hwnd)) {
    Window window(hwnd);
    detail::WindowPropertyDispatch::Refresh(window);
  } else if (zorder_change && IsWindow(hwnd)) {
    Window window(hwnd);
    detail::WindowPropertyDispatch::RefreshAlwaysOnTop(window);
  }
  return result;
}
static LRESULT WindowLifetimeMessage(HWND hwnd, UINT message, WPARAM wp, LPARAM lp,
                                     UINT_PTR subclass_id, DWORD_PTR reference) {
  if (message == WM_NCDESTROY) {
    detail::RemoveDockOnDestroy(hwnd);
    delete static_cast<ControlButtonPolicy*>(RemovePropW(hwnd, kControlPolicyProperty));
    delete static_cast<WindowShadow*>(RemovePropW(hwnd, shape_shadow::kConfig));
    delete static_cast<MaximizeButtonArea*>(RemovePropW(hwnd, kMaximizeButtonProperty));
    ClearCachedBackgroundBrush(hwnd);
    RemoveWindowSubclass(hwnd, WindowLifetimeProc, subclass_id);
    static const wchar_t* const kDestroyProps[] = {
        kWindowIdProperty,
        kTitleBarHiddenProperty,
        kNoShadowProperty,
        kFramelessClientProperty,
        kExplicitFramelessProperty,
        kShapedProperty,
        kHiddenFromTaskbarProperty,
        kNonFocusableProperty,
        kNonActivatingProperty,
        kFocusReturnWindowProperty,
        kBlurReturnWindowProperty,
        kShowMaximizedProperty,
        kVisualEffectProperty,
        kCornerPreferenceProperty,
        kBackgroundColorProperty,
        kTranslucentBackgroundProperty,
        kDwmNcDisabledProperty,
        kFullScreenSyncPendingProperty,
        kFullScreenDwmSyncProperty,
    };
    for (const wchar_t* prop : kDestroyProps) {
      RemovePropW(hwnd, prop);
    }
    g_pending_full_screen_target.erase(hwnd);
    g_full_screen_windows.erase(hwnd);
    const auto result = DefSubclassProc(hwnd, message, wp, lp);
    WindowRegistry::GetInstance().Remove(static_cast<WindowId>(reference));
    return result;
  }
  detail::HandleDockMessage(hwnd, message, wp, lp);
  if (message == WM_MOUSEACTIVATE &&
      (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
    // Keep delivering the click (MA_NOACTIVATEANDEAT would swallow it).
    HWND foreground = GetForegroundWindow();
    if (foreground && foreground != hwnd)
      SetPropW(hwnd, kFocusReturnWindowProperty, foreground);
    return MA_NOACTIVATE;
  }
  if (message == WM_SETFOCUS && RejectBlockedFocus(hwnd, reinterpret_cast<HWND>(wp)))
    return 0;
  if (message == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE &&
      (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
    static thread_local bool restoring_activation = false;
    if (!restoring_activation) {
      restoring_activation = true;
      HWND restore = reinterpret_cast<HWND>(lp);
      if (!restore || !IsWindow(restore) || restore == hwnd ||
          (GetWindowLongPtrW(restore, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
        restore = static_cast<HWND>(GetPropW(hwnd, kFocusReturnWindowProperty));
      }
      if (!restore || !IsWindow(restore) || restore == hwnd ||
          (GetWindowLongPtrW(restore, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
        restore = GetWindow(hwnd, GW_OWNER);
      }
      if (restore && IsWindow(restore) && IsWindowVisible(restore) && restore != hwnd &&
          !(GetWindowLongPtrW(restore, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
        SetForegroundWindow(restore);
      }
      restoring_activation = false;
    }
    return 0;
  }
  if (message == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE &&
      (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
    // Subclass only the newly created child (and any nested children it already
    // owns) rather than re-enumerating every child of `hwnd` (O(N^2) on popup creation).
    if (HWND child = reinterpret_cast<HWND>(lp); child && IsWindow(child)) {
      InstallFocusPolicyChild(child, 0);
      EnumChildWindows(child, InstallFocusPolicyChild, 0);
    }
  }
  if (message == WM_WINDOWPOSCHANGING) {
    auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
    if (pos) {
      if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE) {
        pos->flags |= SWP_NOACTIVATE;
      }
      if (GetPropW(hwnd, kShowMaximizedProperty) && (pos->flags & SWP_SHOWWINDOW)) {
        // Whatever shows it would show it restored (SW_SHOWNORMAL restores even a
        // maximized window): keep it hidden and show it maximized right after.
        pos->flags &= ~SWP_SHOWWINDOW;
        PostMessageW(hwnd, ShowMaximizedMessage(), 0, 0);
      }
    }
  }
  if (message == ShowMaximizedMessage()) {
    if (RemovePropW(hwnd, kShowMaximizedProperty)) ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    return 0;
  }
  if (message == ApplyFullScreenMessage()) {
    auto it = g_pending_full_screen_target.find(hwnd);
    if (it != g_pending_full_screen_target.end()) {
      const bool target = it->second;
      g_pending_full_screen_target.erase(it);
      Window window(hwnd);
      detail::WindowPropertyScope property_scope(window);
      if (target) {
        EnterFullScreen(hwnd);
      } else {
        ExitFullScreen(hwnd, /*restore_maximized=*/true, /*sync_client=*/true);
      }
    }
    return 0;
  }
  if (message == SyncFullScreenClientMessage()) {
    if (RemovePropW(hwnd, kFullScreenSyncPendingProperty))
      SyncFullScreenClientArea(hwnd, /*schedule_deferred=*/false);
    return 0;
  }
  if (message == WM_WINDOWPOSCHANGED) {
    const auto* pos = reinterpret_cast<const WINDOWPOS*>(lp);
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    // The shell gives a window a fresh taskbar button every time it is shown, so a
    // window that is meant to stay out of the taskbar has to leave it again.
    if (pos && (pos->flags & SWP_SHOWWINDOW) && GetPropW(hwnd, kHiddenFromTaskbarProperty))
      ApplyTaskbarVisibility(hwnd, false);
    // The visual style sets its region while handling this very message.
    DropThemeRegion(hwnd);
    return result;
  }
#ifndef NATIVEAPI_ENABLE_WINUI3
  constexpr UINT kWmDwmNcRenderingChanged = 0x031F;
  if (message == kWmDwmNcRenderingChanged) {
    if (wp)
      RemovePropW(hwnd, kDwmNcDisabledProperty);
    else
      SetPropW(hwnd, kDwmNcDisabledProperty, reinterpret_cast<HANDLE>(1));
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    if (wp && GetPropW(hwnd, kTitleBarHiddenProperty) &&
        !GetPropW(hwnd, kFramelessClientProperty)) {
      ClearHiddenTitleBarNonClientBorder(hwnd);
    }
    if (RemovePropW(hwnd, kFullScreenDwmSyncProperty)) {
      SetPropW(hwnd, kFullScreenSyncPendingProperty, reinterpret_cast<HANDLE>(1));
      PostMessageW(hwnd, SyncFullScreenClientMessage(), 0, 0);
    }
    return result;
  }
  if (auto handled = HandleMaximizeButtonArea(hwnd, message, wp, lp)) return *handled;
  if (message == WM_PARENTNOTIFY && LOWORD(wp) == WM_CREATE &&
      GetPropW(hwnd, kMaximizeButtonProperty))
    AttachTopEdgeChild(reinterpret_cast<HWND>(lp), 0);
  if (message == WM_NCCALCSIZE || message == WM_NCHITTEST || message == WM_PARENTNOTIFY ||
      message == WM_WINDOWPOSCHANGING || message == WM_NCACTIVATE || message == WM_NCPAINT ||
      message == 0x00AE || message == 0x00AF || message == WM_SETTEXT || message == WM_SETICON) {
    if (auto handled = HandleHiddenTitleBarFrame(hwnd, message, wp, lp)) return *handled;
  }
#endif
  return DefSubclassProc(hwnd, message, wp, lp);
}
// Returns true only when this call installs tracking on the HWND's own thread.
static bool TrackWindowLifetime(HWND hwnd, WindowId id) {
  DWORD process = 0;
  const DWORD thread = GetWindowThreadProcessId(hwnd, &process);
  if (!thread || process != GetCurrentProcessId()) return false;
  if (thread != GetCurrentThreadId()) {
    // WinEvent callbacks may wrap a COM dialog while its thread is waiting for
    // the owner thread during focus initialization. Neither subclass helpers
    // nor the initial property snapshot may run across that thread boundary:
    // the snapshot's getters would synchronously wait for the dialog thread.
    // Do not capture this wrapper; it can be temporary. Recheck HWND identity
    // before constructing an owner-thread wrapper that installs and seeds once.
    detail::PostToThread(thread, [hwnd, id, thread] {
      if (::IsWindow(hwnd) && GetWindowThreadProcessId(hwnd, nullptr) == thread &&
          reinterpret_cast<uintptr_t>(GetPropW(hwnd, kWindowIdProperty)) == id) {
        Window window(hwnd);
      }
    });
    return false;
  }
  DWORD_PTR existing = 0;
  const bool tracked = GetWindowSubclass(hwnd, WindowLifetimeProc,
                                         reinterpret_cast<UINT_PTR>(&WindowLifetimeProc), &existing);
  const bool installed = SetWindowSubclass(
      hwnd, WindowLifetimeProc, reinterpret_cast<UINT_PTR>(&WindowLifetimeProc), id) != FALSE;
  if (installed && !tracked) {
    BOOL nc_enabled = FALSE;
    if (!SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_NCRENDERING_ENABLED, &nc_enabled,
                                         sizeof(nc_enabled))) ||
        !nc_enabled) {
      SetPropW(hwnd, kDwmNcDisabledProperty, reinterpret_cast<HANDLE>(1));
    }
    return true;
  }
  return false;
}

// Forward declaration
static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

static double SafeScaleFactor(HWND hwnd) {
  const double scale = GetScaleFactorForWindow(hwnd);
  return scale > 0.0 ? scale : 1.0;
}

static void SetFlagProp(HWND hwnd, const wchar_t* prop, bool enabled) {
  if (enabled) {
    SetPropW(hwnd, prop, reinterpret_cast<HANDLE>(1));
  } else {
    RemovePropW(hwnd, prop);
  }
}

static UINT PositionFlags(HWND hwnd, UINT base, bool check_exstyle = false) {
  if (!IsWindowVisible(hwnd) || GetPropW(hwnd, kLightDismissProperty) != nullptr ||
      GetPropW(hwnd, kNonActivatingProperty) != nullptr ||
      (check_exstyle && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE))) {
    base |= SWP_NOACTIVATE;
  }
  return base;
}

static HWND FocusedHwndForThread(HWND hwnd) {
  GUITHREADINFO info = {sizeof(info)};
  return (hwnd && GetGUIThreadInfo(GetWindowThreadProcessId(hwnd, nullptr), &info))
             ? info.hwndFocus
             : nullptr;
}

static bool NeedsOwnerThreadMarshal(HWND hwnd) {
  return hwnd && GetWindowThreadProcessId(hwnd, nullptr) != GetCurrentThreadId();
}

template <typename R, typename Fn>
static R RunOnOwnerThread(HWND hwnd, WindowId id, R fallback, Fn&& fn) {
  return detail::OnWindowThread(hwnd, id, fallback,
                                [hwnd, fn = std::forward<Fn>(fn)]() {
                                  Window window(hwnd);
                                  return fn(window);
                                });
}

template <typename Fn>
static void RunOnOwnerThreadVoid(HWND hwnd, WindowId id, Fn&& fn) {
  (void)detail::OnWindowThread(hwnd, id, false, [hwnd, fn = std::forward<Fn>(fn)]() {
    Window window(hwnd);
    fn(window);
    return true;
  });
}

template <typename PolicyT>
static bool AttachPolicySubclass(HWND window,
                                 const wchar_t* prop,
                                 SUBCLASSPROC proc,
                                 PolicyT* policy) {
  const UINT_PTR id = reinterpret_cast<UINT_PTR>(policy);
  if (!SetWindowSubclass(window, proc, id, reinterpret_cast<DWORD_PTR>(policy))) {
    delete policy;
    return false;
  }
  if (!SetPropW(window, prop, policy)) {
    RemoveWindowSubclass(window, proc, id);
    delete policy;
    return false;
  }
  return true;
}

// Private implementation class
class Window::Impl {
 public:
  Impl(HWND hwnd, WindowId id) : hwnd_(hwnd), window_id_(id) {}

  void AttachTracking(Window& owner) const {
    if (hwnd_ && TrackWindowLifetime(hwnd_, window_id_)) {
      detail::WindowPropertyDispatch::Refresh(owner);
      detail::WindowPropertyDispatch::RefreshOcclusion(owner);
    }
  }

  void RefreshMinMaxConstraints();

  HWND hwnd_;
  WindowId window_id_;
  Size min_size_{0, 0};
  Size max_size_{0, 0};
  int min_max_handler_id_ = 0;
  double aspect_ratio_ = 0.0;
  int aspect_ratio_handler_id_ = 0;
  bool always_on_bottom_ = false;
  int always_on_bottom_handler_id_ = 0;
  int modifier_handler_id_ = 0;
  uint32_t last_observed_modifiers_ = 0;
  bool has_observed_modifiers_ = false;
  std::unordered_map<WindowFocusId, HWND> saved_focus_;
  WindowFocusId next_focus_id_ = 1;
  std::string accessibility_title_;
};

static uint32_t ReadCurrentWindowsModifiers() {
  uint32_t mods = 0;
  if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if ((GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0) {
    mods |= static_cast<uint32_t>(ModifierKey::Meta);
  }
  if ((GetKeyState(VK_CAPITAL) & 0x0001) != 0) {
    mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  }
  if ((GetKeyState(VK_NUMLOCK) & 0x0001) != 0) {
    mods |= static_cast<uint32_t>(ModifierKey::NumLock);
  }
  if ((GetKeyState(VK_SCROLL) & 0x0001) != 0) {
    mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  }
  return mods;
}

// Custom window procedure to handle window messages
static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
  switch (uMsg) {
    case WM_ERASEBKGND:
      // The compositor draws a visual effect or translucent background where
      // the client area is black with no alpha, which is what GDI's black is.
      // Falling through to DefWindowProcW would paint COLOR_WINDOW+1 (white).
      if (GetPropW(hwnd, kVisualEffectProperty) ||
          GetPropW(hwnd, kTranslucentBackgroundProperty)) {
        RECT client;
        GetClientRect(hwnd, &client);
        FillRect(reinterpret_cast<HDC>(wParam), &client,
                 static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return 1;
      }
      if (const auto stored =
              reinterpret_cast<uintptr_t>(GetPropW(hwnd, kBackgroundColorProperty))) {
        RECT client;
        GetClientRect(hwnd, &client);
        HBRUSH brush = static_cast<HBRUSH>(GetPropW(hwnd, kBackgroundBrushProperty));
        if (!brush) {
          brush = CreateSolidBrush(
              RGB((stored >> 16) & 0xFF, (stored >> 8) & 0xFF, stored & 0xFF));
          if (brush) {
            SetPropW(hwnd, kBackgroundBrushProperty, brush);
          }
        }
        if (brush) {
          FillRect(reinterpret_cast<HDC>(wParam), &client, brush);
        }
        return 1;
      }
      return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    case WM_WINDOWPOSCHANGING: {
      // Intercept visibility changes BEFORE they happen (pre-show/hide "swizzle")
      WINDOWPOS* pos = reinterpret_cast<WINDOWPOS*>(lParam);
      if (pos) {
        // Get window ID from window's custom property (stored during window creation)
        HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
        if (prop_handle) {
          WindowId window_id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle));
          if (window_id != IdAllocator::kInvalidId) {
            auto& manager = WindowManager::GetInstance();
            bool hook_handled = false;

            if (pos->flags & SWP_SHOWWINDOW) {
              if (manager.HasWillShowHook()) {
                manager.HandleWillShow(window_id);
                hook_handled = true;
              }
            }
            if (pos->flags & SWP_HIDEWINDOW) {
              if (manager.HasWillHideHook()) {
                manager.HandleWillHide(window_id);
                hook_handled = true;
              }
            }

            // If hook handled it, cancel the visibility change
            if (hook_handled) {
              pos->flags &= ~(SWP_SHOWWINDOW | SWP_HIDEWINDOW);
            }
          }
        }
      }
      return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    }
    case WM_SHOWWINDOW:
      return DefWindowProcW(hwnd, uMsg, wParam, lParam);
    case WM_DPICHANGED: {
      InvalidateScreenLayoutCache();
      // Moved onto a monitor with another scale factor: take the size Windows
      // suggests for it, so the window keeps its logical size, as a per-monitor
      // DPI aware window should. Window::SetBounds() corrects it afterwards
      // when it asked for a size of its own.
      const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
      SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                   suggested->right - suggested->left, suggested->bottom - suggested->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      // Do not post WM_QUIT for every destroyed window: multi-window apps and
      // transient windows (popups, dialogs) must keep running. Application::Run(window)
      // posts WM_QUIT when its primary window is destroyed.
      return 0;
    default:
      return DefWindowProcW(hwnd, uMsg, wParam, lParam);
  }
}

Window::Window() {
  // Create a new window with default settings
  HINSTANCE hInstance = GetModuleHandle(nullptr);

  // Register window class if not already registered
  static bool class_registered = false;
  static std::wstring wclass_name = StringToWString("NativeAPIWindow");

  if (!class_registered) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = wclass_name.c_str();
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));

    if (RegisterClassExW(&wc)) {
      class_registered = true;
    } else {
      DWORD error = GetLastError();
      if (error != ERROR_CLASS_ALREADY_EXISTS) {
        NATIVEAPI_LOG_ERROR("Window", "Failed to register window class. Error: " << error);
        // Allocate ID even for failed window creation to maintain consistency
        WindowId id = IdAllocator::Allocate<Window>();
        pimpl_ = std::make_unique<Impl>(nullptr, id);
        return;
      }
      class_registered = true;
    }
  }

  // Create the window
  DWORD style = WS_OVERLAPPEDWINDOW;
  DWORD exStyle = 0;
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
  if (View::GetDefaultBackend() == ViewBackend::WinUI3) {
    // WinUI 3 XAML Islands render via DirectComposition (DesktopChildSiteBridge);
    // omitting the GDI redirection bitmap eliminates the opaque GDI slab behind
    // transparent SystemBackdrops and prevents white flashes during resize.
    exStyle |= WS_EX_NOREDIRECTIONBITMAP;
  }
#endif

  HWND hwnd = CreateWindowExW(exStyle, wclass_name.c_str(), L"", style, CW_USEDEFAULT,
                              CW_USEDEFAULT, 800, 600, nullptr, nullptr, hInstance, nullptr);

  if (!hwnd) {
    NATIVEAPI_LOG_ERROR("Window", "Failed to create window. Error: " << GetLastError());
    // Allocate ID even for failed window creation to maintain consistency
    WindowId id = IdAllocator::Allocate<Window>();
    pimpl_ = std::make_unique<Impl>(nullptr, id);
    return;
  }

  // Allocate and attach window ID atomically so concurrent wrappers never
  // assign a second ID to the same HWND.
  WindowId id = detail::GetOrAssignWindowId(hwnd);
  if (id == IdAllocator::kInvalidId) {
    NATIVEAPI_LOG_ERROR("Window", "Failed to allocate window ID");
    DestroyWindow(hwnd);
    pimpl_ = std::make_unique<Impl>(nullptr, IdAllocator::kInvalidId);
    return;
  }

  detail::InvalidateUiThreadCache();
  pimpl_ = std::make_unique<Impl>(hwnd, id);
  pimpl_->AttachTracking(*this);
}

Window::Window(void* native_window) {
  HWND hwnd = static_cast<HWND>(native_window);
  if (!hwnd) {
    pimpl_ = std::make_unique<Impl>(nullptr, IdAllocator::Allocate<Window>());
    return;
  }

  bool newly_assigned = false;
  WindowId id = detail::GetOrAssignWindowId(hwnd, &newly_assigned);
  if (id == IdAllocator::kInvalidId) {
    if (!IsWindow(hwnd)) {
      pimpl_ = std::make_unique<Impl>(hwnd, IdAllocator::Allocate<Window>());
      return;
    }
    NATIVEAPI_LOG_ERROR("Window", "Failed to allocate window ID");
    pimpl_ = std::make_unique<Impl>(nullptr, IdAllocator::kInvalidId);
    return;
  }
  if (newly_assigned) {
    detail::InvalidateUiThreadCache();
  }

  pimpl_ = std::make_unique<Impl>(hwnd, id);
  pimpl_->AttachTracking(*this);
}

Window::~Window() {
  ShutdownEmitter();
  if (pimpl_ && pimpl_->window_id_ != IdAllocator::kInvalidId) {
    if (pimpl_->hwnd_) {
      auto& dispatcher = WindowMessageDispatcher::GetInstance();
      for (int id : {pimpl_->min_max_handler_id_, pimpl_->aspect_ratio_handler_id_,
                     pimpl_->always_on_bottom_handler_id_}) {
        if (id != 0) dispatcher.UnregisterHandler(id);
      }
    }
    StopModifierObservation();
  }
}

static void RememberBlurReturnWindow(HWND hwnd) {
  HWND foreground = GetForegroundWindow();
  if (foreground) foreground = GetAncestor(foreground, GA_ROOT);
  // Already in front (a repeated Focus()/Show()): keep the earlier target.
  if (foreground == hwnd) return;
  if (foreground)
    SetPropW(hwnd, kBlurReturnWindowProperty, foreground);
  else
    RemovePropW(hwnd, kBlurReturnWindowProperty);
}

// A window Blur() may hand the foreground to: a live, visible, enabled,
// unminimized toplevel that is neither |hwnd| nor one of its owned windows.
static bool CanTakeForeground(HWND candidate, HWND hwnd) {
  if (!candidate || candidate == hwnd || !IsWindow(candidate) || !IsWindowVisible(candidate) ||
      IsIconic(candidate) || !IsWindowEnabled(candidate))
    return false;
  for (HWND owner = GetWindow(candidate, GW_OWNER); owner; owner = GetWindow(owner, GW_OWNER)) {
    if (owner == hwnd) return false;
  }
  if (GetWindowLongPtrW(candidate, GWL_EXSTYLE) & WS_EX_NOACTIVATE) return false;
  BOOL cloaked = FALSE;
  // Windows on another virtual desktop and suspended UWP frames are cloaked.
  return FAILED(DwmGetWindowAttribute(candidate, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) ||
         !cloaked;
}

// The next window down the Z order that the shell would activate itself.
static HWND NextForegroundCandidate(HWND hwnd) {
  for (HWND next = GetWindow(hwnd, GW_HWNDNEXT); next; next = GetWindow(next, GW_HWNDNEXT)) {
    if (GetWindowLongPtrW(next, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) continue;
    if (CanTakeForeground(next, hwnd)) return next;
  }
  return nullptr;
}

void Window::Focus() {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsFocusable()) return;
  RememberBlurReturnWindow(hwnd);
  if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
  if (!SetForegroundWindow(hwnd) || GetForegroundWindow() != hwnd) {
    // The foreground lock refuses a process that is not in front (the taskbar
    // button only flashes). Sharing input state with the foreground thread
    // makes the request count as coming from it.
    HWND foreground = GetForegroundWindow();
    const DWORD foreground_thread =
        foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD self = GetCurrentThreadId();
    // Attached, activation waits for the foreground window to answer, so a hung
    // foreground thread would hang this one: attach only to one that responds.
    DWORD_PTR unused = 0;
    const bool attached = foreground_thread && foreground_thread != self &&
                          SendMessageTimeoutW(foreground, WM_NULL, 0, 0,
                                              SMTO_ABORTIFHUNG | SMTO_NORMAL, 50, &unused) &&
                          AttachThreadInput(self, foreground_thread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (attached) AttachThreadInput(self, foreground_thread, FALSE);
  }
  // Hosts such as Flutter keep the keyboard focus on a child HWND; only take it
  // when nothing inside this window has it.
  HWND focused = GetFocus();
  if (GetForegroundWindow() == hwnd && (!focused || GetAncestor(focused, GA_ROOT) != hwnd))
    SetFocus(hwnd);
}

void Window::Blur() {
  HWND hwnd = pimpl_->hwnd_;
  // Blurring a window without the keyboard focus must not move focus at all.
  if (!hwnd || GetForegroundWindow() != hwnd) return;
  HWND target = static_cast<HWND>(RemovePropW(hwnd, kBlurReturnWindowProperty));
  if (!CanTakeForeground(target, hwnd)) target = NextForegroundCandidate(hwnd);
  // Being in front, this process may hand the foreground to any window.
  if (target && SetForegroundWindow(target)) return;
  SetFocus(nullptr);
}

bool Window::IsFocused() const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_) || GetForegroundWindow() != pimpl_->hwnd_) {
    return false;
  }
  // A foreground window may deliberately have no keyboard focus. Flutter and
  // other hosts put focus on a child HWND, so inspect the whole toplevel.
  HWND focused = FocusedHwndForThread(pimpl_->hwnd_);
  return focused && GetAncestor(focused, GA_ROOT) == pimpl_->hwnd_;
}

bool Window::IsKeyWindow() const { return false; }
bool Window::IsKeyWindowSupported() { return false; }
bool Window::IsMainWindow() const { return false; }
bool Window::IsMainWindowSupported() { return false; }

uint32_t Window::GetCurrentModifiers() const {
  return ReadCurrentWindowsModifiers();
}

bool Window::IsCapsLockOn() const {
  return (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
}

void Window::StartModifierObservation() {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_) || pimpl_->modifier_handler_id_ != 0) {
    return;
  }
  Impl* impl = pimpl_.get();
  Window* owner = this;
  impl->last_observed_modifiers_ = ReadCurrentWindowsModifiers();
  impl->has_observed_modifiers_ = true;
  impl->modifier_handler_id_ = WindowMessageDispatcher::GetInstance().RegisterHandler(
      pimpl_->hwnd_,
      {WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP, WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS},
      [impl, owner](HWND hwnd, UINT msg, WPARAM wparam, LPARAM) -> std::optional<LRESULT> {
        if (msg == WM_KEYDOWN && wparam == 'V') {
          const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
          const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
          const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
          const bool meta =
              (GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0;
          if (ctrl && !alt && !shift && !meta) {
            HWND focused = GetFocus();
            bool is_text_input = false;
            if (focused && focused != hwnd) {
              wchar_t class_name[64] = {};
              if (GetClassNameW(focused, class_name, 64) > 0) {
                is_text_input =
                    _wcsicmp(class_name, L"Edit") == 0 ||
                    _wcsnicmp(class_name, L"RichEdit", 8) == 0 ||
                    _wcsnicmp(class_name, L"RICHEDIT", 8) == 0;
              }
            }
            if (!is_text_input) {
              owner->Emit(WindowPasteRequestedEvent(impl->window_id_));
            }
          }
          return std::nullopt;
        }
        if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
          switch (wparam) {
            case VK_SHIFT:
            case VK_LSHIFT:
            case VK_RSHIFT:
            case VK_CONTROL:
            case VK_LCONTROL:
            case VK_RCONTROL:
            case VK_MENU:
            case VK_LMENU:
            case VK_RMENU:
            case VK_LWIN:
            case VK_RWIN:
            case VK_CAPITAL:
            case VK_NUMLOCK:
            case VK_SCROLL:
              break;
            default:
              return std::nullopt;
          }
        }
        const uint32_t mods = ReadCurrentWindowsModifiers();
        if (!impl->has_observed_modifiers_ || mods != impl->last_observed_modifiers_) {
          impl->last_observed_modifiers_ = mods;
          impl->has_observed_modifiers_ = true;
          owner->Emit(WindowModifiersChangedEvent(impl->window_id_, mods));
        }
        return std::nullopt;
      });
}

void Window::StopModifierObservation() {
  if (pimpl_ && pimpl_->modifier_handler_id_ != 0) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(pimpl_->modifier_handler_id_);
    pimpl_->modifier_handler_id_ = 0;
    pimpl_->has_observed_modifiers_ = false;
  }
}

WindowFocusId Window::SaveFocus() {
  HWND focused = (pimpl_->hwnd_ && IsWindow(pimpl_->hwnd_)) ? FocusedHwndForThread(pimpl_->hwnd_)
                                                            : nullptr;
  if (!focused || !IsWindow(focused) || GetAncestor(focused, GA_ROOT) != pimpl_->hwnd_ ||
      focused == pimpl_->hwnd_) {
    return IdAllocator::kInvalidId;
  }
  WindowFocusId focus_id = pimpl_->next_focus_id_++;
  if (focus_id == IdAllocator::kInvalidId) {
    focus_id = pimpl_->next_focus_id_++;
  }
  pimpl_->saved_focus_[focus_id] = focused;
  return focus_id;
}

void Window::ClearFocus() {
  HWND focused = (pimpl_->hwnd_ && IsWindow(pimpl_->hwnd_)) ? FocusedHwndForThread(pimpl_->hwnd_)
                                                            : nullptr;
  if (!focused || GetAncestor(focused, GA_ROOT) != pimpl_->hwnd_) {
    return;
  }
  // Move keyboard focus from the child control back to the top-level window so
  // the control blurs without blurring the window itself (matching macOS, Linux,
  // and XamlView::Blur()). Only clear thread focus to nullptr when the window
  // itself is non-focusable.
  if (IsFocusable()) {
    if (focused != pimpl_->hwnd_) {
      SetFocus(pimpl_->hwnd_);
    }
  } else {
    SetFocus(nullptr);
  }
}

bool Window::RestoreFocus(WindowFocusId focus_id) {
  auto it = pimpl_->saved_focus_.find(focus_id);
  if (it == pimpl_->saved_focus_.end()) return false;
  HWND target = it->second;
  pimpl_->saved_focus_.erase(it);
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_) || !target || !IsWindow(target) ||
      GetAncestor(target, GA_ROOT) != pimpl_->hwnd_ || !IsWindowVisible(target) ||
      !IsWindowEnabled(target)) {
    return false;
  }
  SetFocus(target);
  return FocusedHwndForThread(pimpl_->hwnd_) == target;
}

bool Window::DiscardSavedFocus(WindowFocusId focus_id) {
  return pimpl_->saved_focus_.erase(focus_id) > 0;
}

bool Window::IsTextComposing() const {
  HWND focused = FocusedHwndForThread(pimpl_->hwnd_);
  if (!focused || GetAncestor(focused, GA_ROOT) != pimpl_->hwnd_) {
    return false;
  }
  using ImmGetContextFn = HANDLE(WINAPI*)(HWND);
  using ImmGetCompositionStringWFn = LONG(WINAPI*)(HANDLE, DWORD, LPVOID, DWORD);
  using ImmReleaseContextFn = BOOL(WINAPI*)(HWND, HANDLE);
  static HMODULE imm32 = LoadLibraryW(L"imm32.dll");
  static auto get_ctx =
      imm32 ? reinterpret_cast<ImmGetContextFn>(GetProcAddress(imm32, "ImmGetContext")) : nullptr;
  static auto get_comp = imm32 ? reinterpret_cast<ImmGetCompositionStringWFn>(
                                     GetProcAddress(imm32, "ImmGetCompositionStringW"))
                               : nullptr;
  static auto rel_ctx = imm32 ? reinterpret_cast<ImmReleaseContextFn>(
                                    GetProcAddress(imm32, "ImmReleaseContext"))
                              : nullptr;
  if (!get_ctx || !get_comp || !rel_ctx) return false;
  HANDLE himc = get_ctx(focused);
  if (!himc) return false;
  constexpr DWORD kGcsCompStr = 0x0008;
  const LONG bytes = get_comp(himc, kGcsCompStr, nullptr, 0);
  rel_ctx(focused, himc);
  return bytes > 0;
}

void Window::Show() {
  if (pimpl_->hwnd_) {
    if (IsFocusable()) {
      RememberBlurReturnWindow(pimpl_->hwnd_);
      ShowWindow(pimpl_->hwnd_, SW_SHOW);
      SetForegroundWindow(pimpl_->hwnd_);
    } else {
      ShowWindow(pimpl_->hwnd_, SW_SHOWNOACTIVATE);
    }
  }
}

void Window::ShowInactive() {
  if (pimpl_->hwnd_) {
    ShowWindow(pimpl_->hwnd_, SW_SHOWNOACTIVATE);
  }
}

void Window::Hide() {
  if (pimpl_->hwnd_) {
    ShowWindow(pimpl_->hwnd_, SW_HIDE);
  }
}

bool Window::IsVisible() const {
  return pimpl_->hwnd_ && IsWindowVisible(pimpl_->hwnd_);
}

static bool IsCloakedWindow(HWND hwnd) {
  BOOL cloaked = FALSE;
  return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
         cloaked;
}

// The rectangle a window paints, without the invisible resize borders that
// GetWindowRect() includes on Windows 10 and later.
static RECT PaintedBounds(HWND hwnd) {
  RECT rect = {};
  if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))))
    GetWindowRect(hwnd, &rect);
  return rect;
}

// Whether a window above another one hides what is under it.
static bool CoversWindowsBelow(HWND hwnd) {
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || IsCloakedWindow(hwnd)) return false;
  const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (ex_style & WS_EX_TRANSPARENT) return false;  // Click-through overlays.
  if (ex_style & WS_EX_LAYERED) {
    // Only a layered window with constant full opacity covers; per-pixel alpha
    // (UpdateLayeredWindow) fails this query and may be see-through anywhere.
    BYTE alpha = 0;
    DWORD flags = 0;
    if (!GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) || (flags & LWA_COLORKEY) ||
        ((flags & LWA_ALPHA) && alpha != 255))
      return false;
  }
  return true;
}

WindowOcclusionState Window::GetOcclusionState() const {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsWindow(hwnd)) return WindowOcclusionState::Unknown;
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || IsCloakedWindow(hwnd))
    return WindowOcclusionState::Occluded;
  const RECT bounds = PaintedBounds(hwnd);
  HRGN visible = CreateRectRgnIndirect(&bounds);
  HRGN screens = CreateRectRgn(0, 0, 0, 0);
  EnumDisplayMonitors(
      nullptr, nullptr,
      [](HMONITOR, HDC, LPRECT monitor, LPARAM data) -> BOOL {
        HRGN area = CreateRectRgnIndirect(monitor);
        CombineRgn(reinterpret_cast<HRGN>(data), reinterpret_cast<HRGN>(data), area, RGN_OR);
        DeleteObject(area);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(screens));
  int kind = CombineRgn(visible, visible, screens, RGN_AND);
  DeleteObject(screens);
  // Windows above this one, nearest first; stop once nothing is left.
  for (HWND above = GetWindow(hwnd, GW_HWNDPREV); above && kind != NULLREGION && kind != ERROR;
       above = GetWindow(above, GW_HWNDPREV)) {
    if (!CoversWindowsBelow(above)) continue;
    const RECT cover = PaintedBounds(above);
    HRGN area = CreateRectRgnIndirect(&cover);
    kind = CombineRgn(visible, visible, area, RGN_DIFF);
    DeleteObject(area);
  }
  DeleteObject(visible);
  if (kind == ERROR) return WindowOcclusionState::Unknown;
  return kind == NULLREGION ? WindowOcclusionState::Occluded : WindowOcclusionState::Visible;
}

bool Window::IsOcclusionStateSupported() {
  return true;
}

bool Window::IsPositioningSupported() {
  return true;
}

void Window::Maximize() {
  if (!pimpl_->hwnd_ || IsMaximized()) return;
  if (!IsWindowVisible(pimpl_->hwnd_)) {
    // SW_MAXIMIZE would show it now, before its content is ready, and the
    // host's own show (a Flutter runner's, on its first frame) would restore
    // it. Shown maximized when it is shown; see kShowMaximizedProperty.
    SetPropW(pimpl_->hwnd_, kShowMaximizedProperty, reinterpret_cast<HANDLE>(1));
    return;
  }
  ShowWindow(pimpl_->hwnd_, SW_MAXIMIZE);
}

void Window::Unmaximize() {
  if (pimpl_->hwnd_ && RemovePropW(pimpl_->hwnd_, kShowMaximizedProperty)) return;
  if (pimpl_->hwnd_ && IsMaximized()) {
    ShowWindow(pimpl_->hwnd_, SW_RESTORE);
  }
}

bool Window::IsMaximized() const {
  if (!pimpl_->hwnd_)
    return false;
  if (GetPropW(pimpl_->hwnd_, kShowMaximizedProperty)) return true;  // To be shown maximized.
  WINDOWPLACEMENT wp = {};
  wp.length = sizeof(WINDOWPLACEMENT);
  GetWindowPlacement(pimpl_->hwnd_, &wp);
  return wp.showCmd == SW_MAXIMIZE;
}

void Window::Minimize() {
  if (pimpl_->hwnd_ && !IsMinimized()) {
    ShowWindow(pimpl_->hwnd_, SW_MINIMIZE);
  }
}

void Window::Restore() {
  if (pimpl_->hwnd_ && IsMinimized()) {
    ShowWindow(pimpl_->hwnd_, SW_RESTORE);
  }
}

bool Window::IsMinimized() const {
  if (!pimpl_->hwnd_)
    return false;
  // GetWindowPlacement() reports a minimized window as SW_SHOWMINIMIZED, never
  // as SW_MINIMIZE, so ask the window itself.
  return IsIconic(pimpl_->hwnd_) != FALSE;
}

// Ensures host windows (such as Flutter's Win32Window hosting FLUTTERVIEW)
// resize their child surface to the final post-frame-change client rect and
// repaint immediately after entering or leaving fullscreen, without waiting
// for a focus change (Alt+Tab).
static void SyncFullScreenClientArea(HWND hwnd, bool schedule_deferred) {
  if (!hwnd || !IsWindow(hwnd) || IsIconic(hwnd))
    return;
  HWND flutter_view = FindWindowExW(hwnd, nullptr, L"FLUTTERVIEW", nullptr);
  RECT client = {};
  if (GetClientRect(hwnd, &client)) {
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (flutter_view && IsWindow(flutter_view)) {
      // Avoid redundant synchronous WM_SIZE / RDW_UPDATENOW on FLUTTERVIEW:
      // SetWindowPos / SetWindowPlacement already delivered WM_SIZE, and extra
      // synchronous resize/paint calls trip Flutter's ResizeSynchronizer
      // timeout during NVIDIA DWM fullscreen transitions. Only resize the
      // child if its client rect drifted, and invalidate asynchronously.
      RECT view_rect = {};
      if (!GetClientRect(flutter_view, &view_rect) ||
          (view_rect.right - view_rect.left) != width ||
          (view_rect.bottom - view_rect.top) != height) {
        SetWindowPos(flutter_view, nullptr, client.left, client.top, width, height,
                     SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
      }
      InvalidateRect(flutter_view, nullptr, FALSE);
      if (GetForegroundWindow() == hwnd) {
        HWND focused = GetFocus();
        if (!focused || GetAncestor(focused, GA_ROOT) != hwnd)
          SetFocus(flutter_view);
      }
    } else {
      const WPARAM size_type = IsZoomed(hwnd) ? SIZE_MAXIMIZED : SIZE_RESTORED;
      SendMessageW(hwnd, WM_SIZE, size_type, MAKELPARAM(width, height));
    }
  }
  UINT flags = RDW_INVALIDATE | RDW_NOERASE;
  if (!(flutter_view && IsWindow(flutter_view))) {
    flags |= RDW_ALLCHILDREN | RDW_UPDATENOW;
  }
  if (!GetPropW(hwnd, kTitleBarHiddenProperty)) {
    flags |= RDW_FRAME;
  }
  RedrawWindow(hwnd, nullptr, nullptr, flags);

  if (schedule_deferred) {
    // Re-sync asynchronously once dwm.exe delivers WM_DWMNCRENDERINGCHANGED.
    SetPropW(hwnd, kFullScreenDwmSyncProperty, reinterpret_cast<HANDLE>(1));
  }
}

static bool EnterFullScreen(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd))
    return false;
  if (g_full_screen_windows.find(hwnd) != g_full_screen_windows.end())
    return false;

  MONITORINFO monitor = {sizeof(monitor)};
  if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
    return false;

  FullScreenState state = {};
  state.placement.length = sizeof(state.placement);
  GetWindowPlacement(hwnd, &state.placement);
  state.style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  state.ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  g_full_screen_windows[hwnd] = state;

  SetWindowLongPtrW(hwnd, GWL_STYLE, state.style & ~kFullScreenRemovedStyle);
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, state.ex_style & ~kFullScreenRemovedExStyle);
  SetWindowPos(hwnd, nullptr, monitor.rcMonitor.left, monitor.rcMonitor.top,
               monitor.rcMonitor.right - monitor.rcMonitor.left,
               monitor.rcMonitor.bottom - monitor.rcMonitor.top,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_FRAMECHANGED);
  SyncFullScreenClientArea(hwnd, /*schedule_deferred=*/true);
  NotifyWindowFullScreenChanged(hwnd, true);
  return true;
}

static bool ExitFullScreen(HWND hwnd, bool restore_maximized, bool sync_client) {
  const auto saved = g_full_screen_windows.find(hwnd);
  if (saved == g_full_screen_windows.end())
    return false;

  const FullScreenState state = saved->second;
  g_full_screen_windows.erase(saved);
  // Put back the bits that were taken away, rather than the whole style word: the
  // window may have been reshaped while it was full screen (the title bar hidden, say)
  // and that is not this method's to undo.
  LONG_PTR restored_style =
      GetWindowLongPtrW(hwnd, GWL_STYLE) | (state.style & kFullScreenRemovedStyle);
  if (!restore_maximized)
    restored_style &= ~WS_MAXIMIZE;
  SetWindowLongPtrW(hwnd, GWL_STYLE, restored_style);
  SetWindowLongPtrW(
      hwnd, GWL_EXSTYLE,
      GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | (state.ex_style & kFullScreenRemovedExStyle));
  WINDOWPLACEMENT placement = state.placement;
  if (!IsWindowVisible(hwnd)) {
    placement.showCmd = SW_HIDE;
  } else if (!restore_maximized &&
             (placement.showCmd == SW_SHOWMAXIMIZED || placement.showCmd == SW_MAXIMIZE ||
              placement.showCmd == SW_SHOWMINIMIZED || placement.showCmd == SW_MINIMIZE)) {
    placement.showCmd = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)
                            ? SW_SHOWNOACTIVATE
                            : SW_SHOWNORMAL;
  }
  // Restore window placement BEFORE sending SWP_FRAMECHANGED: while the window
  // still covers monitor.rcMonitor, DWM keeps DWMWA_NCRENDERING_ENABLED == FALSE,
  // so an early SWP_FRAMECHANGED at fullscreen bounds would force non-client
  // repainting before leaving fullscreen.
  SetWindowPlacement(hwnd, &placement);
  if (auto* policy = ControlPolicy(hwnd, false))
    ApplyControlPolicy(hwnd, *policy, /*notify_frame_changed=*/false);
  UpdateFrameExtent(hwnd);
  UpdateFrameRendering(hwnd, false);
  SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE |
                   SWP_NOCOPYBITS | SWP_FRAMECHANGED);
  if (sync_client)
    SyncFullScreenClientArea(hwnd, /*schedule_deferred=*/true);
  NotifyWindowFullScreenChanged(hwnd, false);
  return true;
}

// Restores a full screen or maximized window to a normal framed state before
// applying an explicit position or size, so SetWindowPos does not resize a
// borderless fullscreen HWND or leave WS_MAXIMIZE and off-screen maximized
// border offsets active until the user drags the window.
static bool RestoreWindowForGeometryChange(Window& window, HWND hwnd) {
  if (!hwnd || !::IsWindow(hwnd))
    return false;
  g_pending_full_screen_target.erase(hwnd);
  bool exited_full_screen = false;
  if (g_full_screen_windows.find(hwnd) != g_full_screen_windows.end()) {
    detail::WindowPropertyScope property_scope(window);
    exited_full_screen = ExitFullScreen(hwnd, /*restore_maximized=*/false, /*sync_client=*/false);
  }
  if (IsZoomed(hwnd)) {
    if (IsWindowVisible(hwnd)) {
      const bool no_activate = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0;
      ShowWindow(hwnd, no_activate ? SW_SHOWNOACTIVATE : SW_RESTORE);
    } else {
      WINDOWPLACEMENT wp = {sizeof(wp)};
      if (GetWindowPlacement(hwnd, &wp)) {
        wp.showCmd = SW_HIDE;
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) & ~WS_MAXIMIZE);
        SetWindowPlacement(hwnd, &wp);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE |
                         SWP_FRAMECHANGED);
      }
    }
  }
  return exited_full_screen;
}

void Window::SetFullScreen(bool is_full_screen) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.SetFullScreen(is_full_screen); });
    return;
  }
  if (!hwnd) return;

  if (FindWindowExW(hwnd, nullptr, L"FLUTTERVIEW", nullptr) != nullptr) {
    if (IsFullScreen() == is_full_screen) return;
    g_pending_full_screen_target[hwnd] = is_full_screen;
    PostMessageW(hwnd, ApplyFullScreenMessage(), 0, 0);
    return;
  }

  detail::WindowPropertyScope property_scope(*this);
  if (is_full_screen) {
    EnterFullScreen(hwnd);
  } else {
    ExitFullScreen(hwnd, /*restore_maximized=*/true, /*sync_client=*/true);
  }
}

bool Window::IsFullScreen() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [](Window& w) { return w.IsFullScreen(); });
  }
  if (!hwnd) return false;
  if (const auto pending = g_pending_full_screen_target.find(hwnd);
      pending != g_pending_full_screen_target.end()) {
    return pending->second;
  }
  return g_full_screen_windows.count(hwnd) != 0;
}

// Moves and sizes a window to a physical rectangle. Moving it onto a monitor
// with another scale factor makes Windows send WM_DPICHANGED, and the window's
// handler (ours, or the Flutter runner's) resizes the window to what Windows
// suggests for the new factor. That is not the size asked for, which already
// accounts for the new factor: put the rectangle back once the DPI has changed.
static void MoveWindowTo(HWND hwnd, const RECT& target) {
  const UINT dpi_before = static_cast<UINT>(std::lround(GetScaleFactorForWindow(hwnd) * 96));
  const UINT flags = PositionFlags(hwnd, SWP_NOZORDER);
  SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
               target.bottom - target.top, flags);
  RECT actual;
  if (static_cast<UINT>(std::lround(GetScaleFactorForWindow(hwnd) * 96)) != dpi_before &&
      GetWindowRect(hwnd, &actual) && !EqualRect(&actual, &target)) {
    SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                 target.bottom - target.top, flags);
  }
}

void Window::SetBounds(Rectangle bounds) {
  if (pimpl_->hwnd_) {
    HWND hwnd = pimpl_->hwnd_;
    const bool sync_client = RestoreWindowForGeometryChange(*this, hwnd);
    MoveWindowTo(hwnd, LogicalToPhysicalRect(bounds));
    if (sync_client) SyncFullScreenClientArea(hwnd);
  }
}

Rectangle Window::GetBounds() const {
  RECT rect;
  if (!pimpl_->hwnd_ || !GetWindowRect(pimpl_->hwnd_, &rect)) return {0, 0, 0, 0};
  return PhysicalToLogicalRect(rect, GetScaleFactorForWindow(pimpl_->hwnd_));
}

void Window::SetSize(Size size, bool /*animate*/) {
  if (HWND hwnd = pimpl_->hwnd_) {
    const bool sync_client = RestoreWindowForGeometryChange(*this, hwnd);
    const double scale = SafeScaleFactor(hwnd);
    SetWindowPos(hwnd, nullptr, 0, 0,
                 static_cast<int>(pixel_rounding::SnapSizeToPixels(size.width, scale)),
                 static_cast<int>(pixel_rounding::SnapSizeToPixels(size.height, scale)),
                 PositionFlags(hwnd, SWP_NOMOVE | SWP_NOZORDER, /*check_exstyle=*/true));
    if (sync_client) SyncFullScreenClientArea(hwnd);
  }
}

Size Window::GetSize() const {
  if (!pimpl_->hwnd_) return {0, 0};
  RECT rect;
  GetWindowRect(pimpl_->hwnd_, &rect);
  const double scale = SafeScaleFactor(pimpl_->hwnd_);
  return {static_cast<double>(rect.right - rect.left) / scale,
          static_cast<double>(rect.bottom - rect.top) / scale};
}

void Window::SetContentSize(Size size) {
  if (HWND hwnd = pimpl_->hwnd_) {
    const bool sync_client = RestoreWindowForGeometryChange(*this, hwnd);
    RECT windowRect, clientRect;
    GetWindowRect(hwnd, &windowRect);
    GetClientRect(hwnd, &clientRect);
    const int borderWidth = (windowRect.right - windowRect.left) - clientRect.right;
    const int borderHeight = (windowRect.bottom - windowRect.top) - clientRect.bottom;
    const double scale = SafeScaleFactor(hwnd);
    SetWindowPos(hwnd, nullptr, 0, 0,
                 static_cast<int>(pixel_rounding::SnapSizeToPixels(size.width, scale)) +
                     borderWidth,
                 static_cast<int>(pixel_rounding::SnapSizeToPixels(size.height, scale)) +
                     borderHeight,
                 PositionFlags(hwnd, SWP_NOMOVE | SWP_NOZORDER, /*check_exstyle=*/true));
    if (sync_client) SyncFullScreenClientArea(hwnd);
  }
}

Size Window::GetContentSize() const {
  if (!pimpl_->hwnd_) return {0, 0};
  RECT rect;
  GetClientRect(pimpl_->hwnd_, &rect);
  const double scale = SafeScaleFactor(pimpl_->hwnd_);
  return {static_cast<double>(rect.right) / scale, static_cast<double>(rect.bottom) / scale};
}

std::shared_ptr<Image> Window::CaptureContentImage() const {
  if (!pimpl_->hwnd_ || !::IsWindow(pimpl_->hwnd_)) {
    return nullptr;
  }
  int width = 0;
  int height = 0;
  std::vector<uint8_t> bgra;
  if (!detail::CaptureWin32ClientAreaBgra(pimpl_->hwnd_, width, height, bgra)) {
    return nullptr;
  }
  return detail::CreateImageFromBgraPixels(bgra.data(), width, height, width * 4, "PNG");
}

void Window::SetContentBounds(Rectangle bounds) {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd) return;
  const bool sync_client = RestoreWindowForGeometryChange(*this, hwnd);
  const RECT content = LogicalToPhysicalRect(bounds);
  // The frame around the content changes with the DPI, so after a move onto a
  // monitor with another factor measure it again and correct.
  for (int attempt = 0; attempt < 2; ++attempt) {
    RECT window_rect, client_rect;
    POINT client_origin = {0, 0};
    if (!GetWindowRect(hwnd, &window_rect) || !GetClientRect(hwnd, &client_rect) ||
        !::ClientToScreen(hwnd, &client_origin))
      break;
    if (attempt > 0 && client_origin.x == content.left && client_origin.y == content.top &&
        client_rect.right == content.right - content.left &&
        client_rect.bottom == content.bottom - content.top)
      break;
    const LONG left_inset = client_origin.x - window_rect.left;
    const LONG top_inset = client_origin.y - window_rect.top;
    const LONG right_inset = window_rect.right - (client_origin.x + client_rect.right);
    const LONG bottom_inset = window_rect.bottom - (client_origin.y + client_rect.bottom);
    SetWindowPos(hwnd, nullptr, content.left - left_inset, content.top - top_inset,
                 (content.right - content.left) + left_inset + right_inset,
                 (content.bottom - content.top) + top_inset + bottom_inset,
                 PositionFlags(hwnd, SWP_NOZORDER));
  }
  if (sync_client) SyncFullScreenClientArea(hwnd);
}

Rectangle Window::GetContentBounds() const {
  RECT client_rect;
  POINT origin = {0, 0};
  if (!pimpl_->hwnd_ || !GetClientRect(pimpl_->hwnd_, &client_rect) ||
      !::ClientToScreen(pimpl_->hwnd_, &origin))
    return {0, 0, 0, 0};
  const RECT screen = {origin.x, origin.y, origin.x + client_rect.right,
                       origin.y + client_rect.bottom};
  return PhysicalToLogicalRect(screen, GetScaleFactorForWindow(pimpl_->hwnd_));
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_)) return {0.0, 0.0};
  const double scale = SafeScaleFactor(pimpl_->hwnd_);
  POINT pt = {static_cast<LONG>(pixel_rounding::SnapCoordinateToPixel(client_point.x, scale)),
              static_cast<LONG>(pixel_rounding::SnapCoordinateToPixel(client_point.y, scale))};
  return ::ClientToScreen(pimpl_->hwnd_, &pt) ? PhysicalToLogicalPoint(pt) : Point{0.0, 0.0};
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_)) return {0.0, 0.0};
  POINT pt = LogicalToPhysicalPoint(screen_point);
  if (!::ScreenToClient(pimpl_->hwnd_, &pt)) return {0.0, 0.0};
  const double scale = SafeScaleFactor(pimpl_->hwnd_);
  return {static_cast<double>(pt.x) / scale, static_cast<double>(pt.y) / scale};
}

EdgeInsets Window::GetFrameInsets() const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_)) return {0.0, 0.0, 0.0, 0.0};
  RECT window_rect{}, client_rect{};
  POINT client_origin = {0, 0};
  if (!GetWindowRect(pimpl_->hwnd_, &window_rect) ||
      !GetClientRect(pimpl_->hwnd_, &client_rect) ||
      !::ClientToScreen(pimpl_->hwnd_, &client_origin)) {
    return {0.0, 0.0, 0.0, 0.0};
  }
  const double scale = SafeScaleFactor(pimpl_->hwnd_);
  return {
      (std::max)(0.0, static_cast<double>(client_origin.y - window_rect.top) / scale),
      (std::max)(0.0,
                 static_cast<double>(window_rect.right - (client_origin.x + client_rect.right)) /
                     scale),
      (std::max)(0.0,
                 static_cast<double>(window_rect.bottom - (client_origin.y + client_rect.bottom)) /
                     scale),
      (std::max)(0.0, static_cast<double>(client_origin.x - window_rect.left) / scale),
  };
}

double Window::GetScaleFactor() const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_)) {
    return 1.0;
  }
  return pixel_rounding::SafeScaleFactor(GetScaleFactorForWindow(pimpl_->hwnd_));
}

// Helper function: resolves the nativeapi Window that owns an HWND via the
// WindowId property stored on it. Returns nullptr for foreign windows.
static std::shared_ptr<Window> WindowFromHwnd(HWND hwnd) {
  HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
  if (!prop_handle) {
    return nullptr;
  }
  WindowId window_id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle));
  if (window_id == IdAllocator::kInvalidId) {
    return nullptr;
  }
  return WindowRegistry::GetInstance().Get(window_id);
}

// Helper function: registers a WM_SIZING handler that keeps user-driven
// resizing at the window's aspect ratio. Returns the handler ID.
//
// The ratio applies to the client area, as on macOS and Linux: the non-client
// size (title bar, borders; zero when the client takes the whole frame) is taken
// off the tracking rectangle first and added back afterwards. Like the min/max
// handler, it reads the state of the wrapper that installed it, whose destructor
// unregisters it; WindowRegistry may hold a different wrapper for the HWND.
static int RegisterAspectRatioHandler(HWND hwnd,
                                      int existing_handler_id,
                                      const double* aspect_ratio,
                                      const Size* minimum,
                                      const Size* maximum) {
  if (existing_handler_id != 0) {
    return existing_handler_id;
  }
  if (!hwnd || !IsWindow(hwnd)) {
    return 0;
  }
  return WindowMessageDispatcher::GetInstance().RegisterHandler(
      hwnd, {WM_SIZING},
      [aspect_ratio, minimum, maximum](HWND hwnd, UINT msg, WPARAM wparam,
                                       LPARAM lparam) -> std::optional<LRESULT> {
        const double ratio = *aspect_ratio;
        RECT* rect = reinterpret_cast<RECT*>(lparam);
        if (msg != WM_SIZING || ratio <= 0.0 || !rect) {
          return std::nullopt;
        }
        RECT window_rect = {};
        RECT client_rect = {};
        if (!GetWindowRect(hwnd, &window_rect) || !GetClientRect(hwnd, &client_rect)) {
          return std::nullopt;
        }
        const LONG extra_width =
            (window_rect.right - window_rect.left) - (client_rect.right - client_rect.left);
        const LONG extra_height =
            (window_rect.bottom - window_rect.top) - (client_rect.bottom - client_rect.top);

        // Minimum and maximum sizes are frame sizes (WM_GETMINMAXINFO) and still
        // win over the ratio; where one clips the derived side, derive the other
        // side back from it so the ratio holds whenever the limits allow.
        const double scale = SafeScaleFactor(hwnd);
        auto limit = [scale](double value, double fallback) {
          return value > 0 ? static_cast<LONG>(std::lround(value * scale))
                           : static_cast<LONG>(fallback);
        };
        const LONG min_width = limit(minimum->width, 0);
        const LONG min_height = limit(minimum->height, 0);
        const LONG max_width = limit(maximum->width, LONG_MAX);
        const LONG max_height = limit(maximum->height, LONG_MAX);
        auto height_for = [&](LONG width) {
          return static_cast<LONG>(std::lround((width - extra_width) / ratio)) + extra_height;
        };
        auto width_for = [&](LONG height) {
          return static_cast<LONG>(std::lround((height - extra_height) * ratio)) + extra_width;
        };

        LONG width = rect->right - rect->left;
        LONG height = rect->bottom - rect->top;
        // Pure vertical edges derive width from height; everything else derives
        // height from width.
        if (wparam == WMSZ_TOP || wparam == WMSZ_BOTTOM) {
          width = width_for(height);
          const LONG clamped = std::clamp(width, min_width, max_width);
          if (clamped != width) {
            width = clamped;
            height = height_for(width);
          }
        } else {
          height = height_for(width);
          const LONG clamped = std::clamp(height, min_height, max_height);
          if (clamped != height) {
            height = clamped;
            width = width_for(height);
          }
        }
        width = std::clamp(width, min_width, max_width);
        height = std::clamp(height, min_height, max_height);

        // Grow away from the edge being dragged so the opposite edge stays put.
        switch (wparam) {
          case WMSZ_LEFT:
          case WMSZ_BOTTOMLEFT:
            rect->left = rect->right - width;
            rect->bottom = rect->top + height;
            break;
          case WMSZ_TOPLEFT:
            rect->left = rect->right - width;
            rect->top = rect->bottom - height;
            break;
          case WMSZ_TOP:
          case WMSZ_TOPRIGHT:
            rect->right = rect->left + width;
            rect->top = rect->bottom - height;
            break;
          default:  // WMSZ_RIGHT, WMSZ_BOTTOM, WMSZ_BOTTOMRIGHT
            rect->right = rect->left + width;
            rect->bottom = rect->top + height;
            break;
        }
        return std::make_optional<LRESULT>(TRUE);
      });
}

// Helper function: registers a WM_WINDOWPOSCHANGING handler that pins the
// window to the bottom of the Z order for as long as IsAlwaysOnBottom() holds.
// Returns the handler ID.
static int RegisterAlwaysOnBottomHandler(HWND hwnd, int existing_handler_id) {
  if (existing_handler_id != 0) {
    return existing_handler_id;
  }
  if (!hwnd || !IsWindow(hwnd)) {
    return 0;
  }
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  return dispatcher.RegisterHandler(
      hwnd, {WM_WINDOWPOSCHANGING},
      [](HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) -> std::optional<LRESULT> {
        if (msg != WM_WINDOWPOSCHANGING) {
          return std::nullopt;
        }
        auto window = WindowFromHwnd(hwnd);
        WINDOWPOS* pos = reinterpret_cast<WINDOWPOS*>(lparam);
        if (window && pos && window->IsAlwaysOnBottom()) {
          pos->hwndInsertAfter = HWND_BOTTOM;
          pos->flags &= ~SWP_NOZORDER;
        }
        // Let the original procedure see the (possibly adjusted) message.
        return std::nullopt;
      });
}

// Helper function: registers a WM_GETMINMAXINFO handler for the given HWND
// via WindowMessageDispatcher if not already registered. Returns the handler ID.
static int RegisterMinMaxInfoHandler(HWND hwnd,
                                     int existing_handler_id,
                                     const Size* minimum,
                                     const Size* maximum) {
  if (existing_handler_id != 0) {
    return existing_handler_id;
  }
  if (!hwnd || !IsWindow(hwnd)) {
    return 0;
  }
  // A directly constructed Window need not be in WindowRegistry; enumeration
  // may also register a different wrapper for this HWND. Read the state of the
  // wrapper that installed this handler. Its destructor unregisters the handler
  // before destroying the Impl that owns these sizes.
  return WindowMessageDispatcher::GetInstance().RegisterHandler(
      hwnd, {WM_GETMINMAXINFO},
      [minimum, maximum](HWND hwnd, UINT msg, WPARAM, LPARAM lparam) -> std::optional<LRESULT> {
        if (msg != WM_GETMINMAXINFO || !lparam) {
          return std::nullopt;
        }
        auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
        const double scale = SafeScaleFactor(hwnd);
        // Each axis can be bounded independently. Leave unconstrained fields
        // as supplied by Windows, including the system's normal tracking limits.
        if (minimum->width > 0) {
          info->ptMinTrackSize.x = static_cast<LONG>(std::lround(minimum->width * scale));
        }
        if (minimum->height > 0) {
          info->ptMinTrackSize.y = static_cast<LONG>(std::lround(minimum->height * scale));
        }
        if (maximum->width > 0) {
          info->ptMaxTrackSize.x = static_cast<LONG>(std::lround(maximum->width * scale));
        }
        if (maximum->height > 0) {
          info->ptMaxTrackSize.y = static_cast<LONG>(std::lround(maximum->height * scale));
        }
        return 0;
      });
}

void Window::Impl::RefreshMinMaxConstraints() {
  if (!hwnd_) return;
  min_max_handler_id_ = RegisterMinMaxInfoHandler(hwnd_, min_max_handler_id_, &min_size_, &max_size_);
  SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
               SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Window::SetMinimumSize(Size size) {
  pimpl_->min_size_ = size;
  pimpl_->RefreshMinMaxConstraints();
}

Size Window::GetMinimumSize() const {
  return pimpl_->min_size_;
}

void Window::SetMaximumSize(Size size) {
  pimpl_->max_size_ = size;
  pimpl_->RefreshMinMaxConstraints();
}

void Window::SetAspectRatio(double aspect_ratio) {
  pimpl_->aspect_ratio_ = aspect_ratio > 0.0 ? aspect_ratio : 0.0;
  if (pimpl_->hwnd_ && pimpl_->aspect_ratio_ > 0.0) {
    pimpl_->aspect_ratio_handler_id_ = RegisterAspectRatioHandler(
        pimpl_->hwnd_, pimpl_->aspect_ratio_handler_id_, &pimpl_->aspect_ratio_,
        &pimpl_->min_size_, &pimpl_->max_size_);
  }
}

double Window::GetAspectRatio() const {
  return pimpl_->aspect_ratio_;
}

Size Window::GetMaximumSize() const {
  return pimpl_->max_size_;
}

void Window::SetResizable(bool is_resizable) {
  detail::WindowPropertyScope property_scope(*this);
  if (pimpl_->hwnd_) {
    LONG style = GetWindowLong(pimpl_->hwnd_, GWL_STYLE);
    if (is_resizable) {
      style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
    } else {
      style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    }
    SetWindowLong(pimpl_->hwnd_, GWL_STYLE, style);
    SetWindowPos(pimpl_->hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  }
}

bool Window::IsResizable() const {
  if (!pimpl_->hwnd_)
    return false;
  LONG style = GetWindowLong(pimpl_->hwnd_, GWL_STYLE);
  return (style & WS_THICKFRAME) != 0;
}

void Window::SetMovable(bool is_movable) {
  detail::WindowPropertyScope property_scope(*this);
  // Windows doesn't have a direct way to disable window movement
  // This would require custom window procedure handling
}

bool Window::IsMovable() const {
  // Windows windows are movable by default
  return true;
}

static void SetCaptionStyleFlag(Window& owner, HWND hwnd, LONG_PTR flag, bool enabled) {
  detail::WindowPropertyScope property_scope(owner);
  if (!hwnd || !::IsWindow(hwnd)) return;
  auto style = CaptionStyle(hwnd);
  style = enabled ? (style | flag) : (style & ~flag);
  SetCaptionStyle(hwnd, style);
}

void Window::SetMinimizable(bool is_minimizable) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.SetMinimizable(is_minimizable); });
    return;
  }
  SetCaptionStyleFlag(*this, hwnd, WS_MINIMIZEBOX, is_minimizable);
}

bool Window::IsMinimizable() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [](Window& w) { return w.IsMinimizable(); });
  }
  return hwnd && ::IsWindow(hwnd) && (CaptionStyle(hwnd) & WS_MINIMIZEBOX) != 0;
}

void Window::SetMaximizable(bool is_maximizable) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.SetMaximizable(is_maximizable); });
    return;
  }
  SetCaptionStyleFlag(*this, hwnd, WS_MAXIMIZEBOX, is_maximizable);
}

bool Window::IsMaximizable() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [](Window& w) { return w.IsMaximizable(); });
  }
  return hwnd && ::IsWindow(hwnd) && (CaptionStyle(hwnd) & WS_MAXIMIZEBOX) != 0;
}

void Window::SetFullScreenable(bool is_full_screenable) {
  detail::WindowPropertyScope property_scope(*this);
}

bool Window::IsFullScreenable() const {
  return true;
}

void Window::SetClosable(bool is_closable) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.SetClosable(is_closable); });
    return;
  }
  detail::WindowPropertyScope property_scope(*this);
  if (!hwnd || !::IsWindow(hwnd)) return;
  if (auto* policy = ControlPolicy(hwnd, true)) {
    policy->closable = is_closable;
    ApplyControlPolicy(hwnd, *policy);
  }
}

bool Window::IsClosable() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [](Window& w) { return w.IsClosable(); });
  }
  if (!hwnd || !::IsWindow(hwnd)) return false;
  const auto* policy = ControlPolicy(hwnd, false);
  if (policy && (!policy->visible || g_full_screen_windows.count(hwnd))) return policy->closable;
  return NativeClosable(hwnd);
}

void Window::SetWindowControlButtonsVisible(bool is_visible) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(),
                         [=](Window& w) { w.SetWindowControlButtonsVisible(is_visible); });
    return;
  }
  detail::WindowPropertyScope property_scope(*this);
  auto* policy = ControlPolicy(hwnd, true);
  if (!policy) return;
  if (policy->visible) policy->closable = NativeClosable(hwnd);
  policy->visible = is_visible;
  ApplyControlPolicy(hwnd, *policy);
}

bool Window::IsWindowControlButtonsVisible() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false,
                            [](Window& w) { return w.IsWindowControlButtonsVisible(); });
  }
  if (!hwnd || !::IsWindow(hwnd) || GetPropW(hwnd, kTitleBarHiddenProperty) ||
      g_full_screen_windows.count(hwnd))
    return false;
  return (GetWindowLongPtrW(hwnd, GWL_STYLE) & (WS_CAPTION | WS_SYSMENU)) ==
         (WS_CAPTION | WS_SYSMENU);
}

void Window::SetAlwaysOnTop(bool is_always_on_top) {
  detail::WindowPropertyScope property_scope(*this);
  if (is_always_on_top) {
    pimpl_->always_on_bottom_ = false;
  }
  if (pimpl_->hwnd_) {
    SetWindowPos(pimpl_->hwnd_, is_always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
}

bool Window::IsAlwaysOnTop() const {
  if (!pimpl_->hwnd_)
    return false;
  LONG exStyle = GetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE);
  return (exStyle & WS_EX_TOPMOST) != 0;
}

bool Window::SetLevel(WindowLevel level) {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_))
    return false;
  const bool topmost = level != WindowLevel::Normal;
  SetAlwaysOnTop(topmost);
  SetPropW(pimpl_->hwnd_, L"NativeAPIWindowLevel",
           reinterpret_cast<HANDLE>(static_cast<intptr_t>(level)));
  return true;
}

WindowLevel Window::GetLevel() const {
  if (!pimpl_->hwnd_ || !IsWindow(pimpl_->hwnd_))
    return WindowLevel::Normal;
  if (!IsAlwaysOnTop())
    return WindowLevel::Normal;
  HANDLE prop = GetPropW(pimpl_->hwnd_, L"NativeAPIWindowLevel");
  if (!prop)
    return WindowLevel::Floating;
  auto level = static_cast<WindowLevel>(reinterpret_cast<intptr_t>(prop));
  return level == WindowLevel::Normal ? WindowLevel::Floating : level;
}

void Window::SetAlwaysOnBottom(bool is_always_on_bottom) {
  detail::WindowPropertyScope property_scope(*this);
  pimpl_->always_on_bottom_ = is_always_on_bottom;
  if (!pimpl_->hwnd_) {
    return;
  }
  if (is_always_on_bottom) {
    pimpl_->always_on_bottom_handler_id_ =
        RegisterAlwaysOnBottomHandler(pimpl_->hwnd_, pimpl_->always_on_bottom_handler_id_);
  }
  // HWND_NOTOPMOST also clears WS_EX_TOPMOST, so this doubles as the "vice versa"
  // half of the always-on-top exclusivity.
  SetWindowPos(pimpl_->hwnd_, is_always_on_bottom ? HWND_BOTTOM : HWND_NOTOPMOST, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool Window::IsAlwaysOnBottom() const {
  return pimpl_->always_on_bottom_;
}

bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND parent_hwnd = nullptr;
  if (parent) {
    parent_hwnd = static_cast<HWND>(parent->GetNativeObject());
    if (!parent_hwnd || !IsWindow(parent_hwnd)) {
      return false;
    }
    // Neither itself nor one of its own descendants
    for (HWND ancestor = parent_hwnd; ancestor; ancestor = GetWindow(ancestor, GW_OWNER)) {
      if (ancestor == hwnd) {
        return false;
      }
    }
  }
  // For a top-level window GWLP_HWNDPARENT is the owner, not a parent in the
  // WS_CHILD sense. The previous value may legitimately be 0, so the error has
  // to be read from the thread.
  SetLastError(0);
  if (SetWindowLongPtr(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(parent_hwnd)) == 0 &&
      GetLastError() != 0) {
    return false;
  }
  if (parent_hwnd && IsWindowVisible(hwnd)) {
    // The owner only takes effect in the Z order the next time it is computed
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  }
  InvalidatePopupBindingIfParentChanged(parent);
  return true;
}

std::shared_ptr<Window> Window::GetParentWindow() const {
  HWND hwnd = pimpl_->hwnd_;
  HWND owner = (hwnd && IsWindow(hwnd)) ? GetWindow(hwnd, GW_OWNER) : nullptr;
  if (!owner) {
    return nullptr;
  }
  // The wrapper takes the ID the native window already carries, which is how
  // the registered Window for it, if there is one, is found.
  auto wrapper = std::make_shared<Window>(static_cast<void*>(owner));
  auto registered = WindowManager::GetInstance().Get(wrapper->GetId());
  return registered ? registered : wrapper;
}

static void ApplyFocusPolicy(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) return;
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  const bool no_activate = GetPropW(hwnd, kNonFocusableProperty) ||
                           GetPropW(hwnd, kNonActivatingProperty);
  style = no_activate ? style | WS_EX_NOACTIVATE : style & ~WS_EX_NOACTIVATE;
  SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
  if (no_activate) {
    EnumChildWindows(hwnd, InstallFocusPolicyChild, 0);
    HWND focused = GetFocus();
    if (focused && GetAncestor(focused, GA_ROOT) == hwnd)
      RejectBlockedFocus(focused, nullptr);
  } else {
    RemovePropW(hwnd, kFocusReturnWindowProperty);
  }
}

namespace detail {
void RefreshWindowFocusPolicy(HWND hwnd) {
  if (hwnd && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE)) {
    ApplyFocusPolicy(hwnd);
  }
}
}  // namespace detail

void Window::SetNonActivating(bool is_non_activating) {
  if (!pimpl_->hwnd_) return;
  SetFlagProp(pimpl_->hwnd_, kNonActivatingProperty, is_non_activating);
  ApplyFocusPolicy(pimpl_->hwnd_);
}

bool Window::IsNonActivating() const {
  return pimpl_->hwnd_ && GetPropW(pimpl_->hwnd_, kNonActivatingProperty);
}

bool Window::SetLightDismiss(bool is_light_dismiss) {
  HWND window = pimpl_->hwnd_;
  if (!window || !IsWindow(window) ||
      GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) {
    return false;
  }
  auto* policy = static_cast<LightDismissPolicy*>(GetPropW(window, kLightDismissProperty));
  if (!policy) {
    if (!is_light_dismiss) return true;
    policy = new LightDismissPolicy{window, false};
    if (!AttachPolicySubclass(window, kLightDismissProperty, LightDismissSubclass, policy)) {
      return false;
    }
  }
  policy->enabled = is_light_dismiss;
  if (is_light_dismiss) {
    policy->armed_tick = GetTickCount64();
    RegisterLightDismissHwnd(window);
  } else {
    UnregisterLightDismissHwnd(window);
  }
  return true;
}

bool Window::IsLightDismiss() const {
  HWND window = pimpl_->hwnd_;
  if (!window || !IsWindow(window)) {
    return false;
  }
  const auto* policy = static_cast<LightDismissPolicy*>(GetPropW(window, kLightDismissProperty));
  return policy && policy->enabled;
}

void Window::SetPosition(Point point) {
  if (pimpl_->hwnd_) {
    HWND hwnd = pimpl_->hwnd_;
    const bool sync_client = RestoreWindowForGeometryChange(*this, hwnd);
    // The logical size stays; on a monitor with another factor that is another
    // physical size.
    const Size size = GetSize();
    MoveWindowTo(hwnd, LogicalToPhysicalRect({point.x, point.y, size.width, size.height}));
    if (sync_client)
      SyncFullScreenClientArea(hwnd);
  }
}

Point Window::GetPosition() const {
  RECT rect;
  if (!pimpl_->hwnd_ || !GetWindowRect(pimpl_->hwnd_, &rect))
    return {0, 0};
  return PhysicalToLogicalPoint({rect.left, rect.top});
}

void Window::Center() {
  if (!pimpl_->hwnd_)
    return;

  // A full screen window already fills the monitor. Centering it in the work area
  // would push it off the screen by half the taskbar's height.
  if (IsFullScreen())
    return;

  // Get the current window size
  RECT windowRect;
  GetWindowRect(pimpl_->hwnd_, &windowRect);
  int windowWidth = windowRect.right - windowRect.left;
  int windowHeight = windowRect.bottom - windowRect.top;

  // Get the monitor that the window is currently on
  HMONITOR monitor = MonitorFromWindow(pimpl_->hwnd_, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi = {sizeof(mi)};
  GetMonitorInfo(monitor, &mi);

  // Calculate the center position on the monitor's work area
  // All values here are in physical pixels (GetWindowRect and rcWork), so no DPI scaling needed
  int centerX = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - windowWidth) / 2;
  int centerY = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - windowHeight) / 2;

  // Set the window position to center
  SetWindowPos(pimpl_->hwnd_, nullptr, centerX, centerY, 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void Window::SetTitle(std::string title) {
  detail::WindowPropertyScope property_scope(*this);
  if (pimpl_->hwnd_) {
    std::wstring wtitle = StringToWString(title);
    SetWindowTextW(pimpl_->hwnd_, wtitle.c_str());
  }
}

std::string Window::GetTitle() const {
  if (!pimpl_->hwnd_)
    return "";

  int length = GetWindowTextLengthW(pimpl_->hwnd_);
  if (length == 0)
    return "";

  std::wstring wtitle(length + 1, L'\0');
  GetWindowTextW(pimpl_->hwnd_, &wtitle[0], length + 1);
  wtitle.resize(length);
  return WStringToString(wtitle);
}

bool Window::SetFrameless(bool is_frameless) {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !::IsWindow(hwnd)) return false;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false,
                            [=](Window& w) { return w.SetFrameless(is_frameless); });
  }
  if (is_frameless == IsFrameless()) return true;
  detail::WindowPropertyScope property_scope(*this);
  SetTitleBarStyle(is_frameless ? TitleBarStyle::Hidden : TitleBarStyle::Normal);
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (is_frameless && !SetWinUI3Frameless(hwnd)) return false;
#endif
  if (is_frameless) SetFlagProp(hwnd, kExplicitFramelessProperty, true);
  UpdateFrameRendering(hwnd, false);
  SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  return IsFrameless() == is_frameless;
}

bool Window::IsFrameless() const {
  HWND hwnd = pimpl_->hwnd_;
  return hwnd && ::IsWindow(hwnd) && GetPropW(hwnd, kExplicitFramelessProperty);
}

void Window::SetTitleBarStyle(TitleBarStyle style) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.SetTitleBarStyle(style); });
    return;
  }
  detail::WindowPropertyScope property_scope(*this);
  if (!hwnd || !::IsWindow(hwnd)) return;

  RemovePropW(hwnd, kExplicitFramelessProperty);

  if (auto* controls = ControlPolicy(hwnd, true)) {
    if (controls->visible) controls->closable = NativeClosable(hwnd);
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (!SetWinUI3TitleBarStyle(hwnd, style)) return;
#else
  // Keep the native caption style even when its non-client area is hidden by
  // HandleHiddenTitleBarFrame. Removing it makes Windows maximize the outer
  // window over the entire monitor, which also hides the taskbar. Clamping only
  // the client area in WM_NCCALCSIZE cannot fix the shell's fullscreen detection.
  const auto full_screen = g_full_screen_windows.find(hwnd);
  if (full_screen != g_full_screen_windows.end()) {
    full_screen->second.style |= WS_CAPTION;
  } else {
    SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_CAPTION);
  }
#endif
  // Read by WM_NCCALCSIZE during the frame change below.
  // Store 1 for Hidden and 2 for Compact so all titlebar-hidden checks handle both
  // while GetTitleBarStyle() preserves the distinction.
  if (style == TitleBarStyle::Normal) {
    RemovePropW(hwnd, kTitleBarHiddenProperty);
  } else {
    const INT_PTR code = style == TitleBarStyle::Compact ? 2 : 1;
    SetPropW(hwnd, kTitleBarHiddenProperty, reinterpret_cast<HANDLE>(code));
  }
#ifndef NATIVEAPI_ENABLE_WINUI3
  if (style != TitleBarStyle::Normal) {
    EnumChildWindows(hwnd, AttachTopEdgeChild, 0);
  }
#endif

  if (auto* controls = ControlPolicy(hwnd, true)) {
    controls->visible = style == TitleBarStyle::Normal;
    ApplyControlPolicy(hwnd, *controls);
  }

  RECT rect;
  GetWindowRect(hwnd, &rect);
  UpdateFrameExtent(hwnd);
  UpdateFrameRendering(hwnd, false);
  SetWindowPos(hwnd, nullptr, rect.left, rect.top, 0, 0,
               SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE |
                   SWP_FRAMECHANGED);
}

TitleBarStyle Window::GetTitleBarStyle() const {
  if (pimpl_->hwnd_) {
    const auto stored =
        reinterpret_cast<INT_PTR>(GetPropW(pimpl_->hwnd_, kTitleBarHiddenProperty));
    if (stored == 2) return TitleBarStyle::Compact;
    if (stored != 0) return TitleBarStyle::Hidden;
  }
  return TitleBarStyle::Normal;
}

bool Window::SetContentProtection(bool is_content_protected) {
  HWND hwnd = pimpl_->hwnd_;
  if (!IsWindow(hwnd)) return false;
  // Keep compatibility with SDKs predating WDA_EXCLUDEFROMCAPTURE. Before
  // Windows 10 2004, WDA_MONITOR blanks protected content in captures.
  const DWORD affinity = !is_content_protected ? WDA_NONE
      : WindowsBuildNumber() >= 19041 ? 0x00000011 : WDA_MONITOR;
  return SetWindowDisplayAffinity(hwnd, affinity) != FALSE;
}

bool Window::IsContentProtected() const {
  DWORD affinity = WDA_NONE;
  return IsWindow(pimpl_->hwnd_) && GetWindowDisplayAffinity(pimpl_->hwnd_, &affinity) &&
         (affinity == WDA_MONITOR || affinity == 0x00000011);
}

bool Window::IsContentProtectionSupported() {
  BOOL enabled = FALSE;
  return SUCCEEDED(DwmIsCompositionEnabled(&enabled)) && enabled;
}

bool Window::SetCornerPreference(WindowCornerPreference preference) {
  HWND hwnd = pimpl_->hwnd_;
  if (!IsCornerPreferenceSupported() || !IsWindow(hwnd)) return false;
  int native_preference;
  switch (preference) {
    case WindowCornerPreference::Default: native_preference = 0; break;
    case WindowCornerPreference::DoNotRound: native_preference = 1; break;
    case WindowCornerPreference::Round: native_preference = 2; break;
    case WindowCornerPreference::RoundSmall: native_preference = 3; break;
    default: return false;
  }
  // Reserve the record first: if SetProp fails, leave DWM untouched. If DWM
  // rejects the attribute, roll the record back to its previous value.
  HANDLE previous = GetPropW(hwnd, kCornerPreferenceProperty);
  HANDLE record = reinterpret_cast<HANDLE>(static_cast<INT_PTR>(native_preference + 1));
  if (!SetPropW(hwnd, kCornerPreferenceProperty, record)) return false;
  const HRESULT hr = DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &native_preference,
                                           sizeof(native_preference));
  if (FAILED(hr)) {
    NATIVEAPI_LOG_WARN("Window", "DwmSetWindowAttribute(corner preference) failed, hr=0x"
                                     << std::hex << static_cast<unsigned long>(hr) << std::dec);
    if (previous) SetPropW(hwnd, kCornerPreferenceProperty, previous);
    else RemovePropW(hwnd, kCornerPreferenceProperty);
    return false;
  }
  if (preference == WindowCornerPreference::Default)
    RemovePropW(hwnd, kCornerPreferenceProperty);
  return true;
}

WindowCornerPreference Window::GetCornerPreference() const {
  if (!IsWindow(pimpl_->hwnd_)) return WindowCornerPreference::Default;
  const auto record = reinterpret_cast<INT_PTR>(GetPropW(pimpl_->hwnd_, kCornerPreferenceProperty));
  switch (record) {
    case 2: return WindowCornerPreference::DoNotRound;
    case 3: return WindowCornerPreference::Round;
    case 4: return WindowCornerPreference::RoundSmall;
    default: return WindowCornerPreference::Default;
  }
}

bool Window::IsCornerPreferenceSupported() {
  return WindowsBuildNumber() >= kBuildCornerPreference;
}

bool Window::SetCornerRadius(double) {
  return false;
}

double Window::GetCornerRadius() const {
  return 0.0;
}

bool Window::HasAttachedSheet() const {
  return false;
}

void Window::SetAccessibilityTitle(const std::string& title) {
  pimpl_->accessibility_title_ = title;
}

std::string Window::GetAccessibilityTitle() const {
  return pimpl_->accessibility_title_;
}

void Window::SetCloseButtonAccessibilityIdentifier(const std::string&) {}

std::string Window::GetCloseButtonAccessibilityIdentifier() const {
  return {};
}

// The client area can be given the caption band (WM_NCCALCSIZE), but the caption buttons
// DWM keeps drawing there answer HTCLIENT once it is client area, so they stop working:
// they would have to be hit-tested and drawn by hand. TitleBarStyle::Hidden plus chrome
// of the application's own is the way to a full-bleed window here.
bool Window::SetContentUnderTitleBar(bool is_content_under_title_bar) {
  return false;
}

bool Window::IsContentUnderTitleBar() const {
  return false;
}

bool Window::IsContentUnderTitleBarSupported() {
  return false;
}

void Window::SetHasShadow(bool has_shadow) {
  if (!pimpl_->hwnd_) return;
  SetFlagProp(pimpl_->hwnd_, kNoShadowProperty, !has_shadow);
  UpdateFrameRendering(pimpl_->hwnd_, true);
}

bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) {
  HWND hwnd = pimpl_->hwnd_;
  if (!IsWindow(hwnd) || (shadow && GetTitleBarStyle() != TitleBarStyle::Hidden)) return false;
  auto* copy = shadow ? new WindowShadow(*shadow) : nullptr;
  auto* previous = static_cast<WindowShadow*>(GetPropW(hwnd, shape_shadow::kConfig));
  if (copy && !SetPropW(hwnd, shape_shadow::kConfig, copy)) { delete copy; return false; }
  if (!copy) RemovePropW(hwnd, shape_shadow::kConfig);
  delete previous;
  SetHasShadow(HasShadow());
  return true;
}
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const {
  const auto* options = static_cast<WindowShadow*>(GetPropW(pimpl_->hwnd_, shape_shadow::kConfig));
  return options ? std::make_shared<WindowShadow>(*options) : nullptr;
}

bool Window::HasShadow() const {
  return pimpl_->hwnd_ && !GetPropW(pimpl_->hwnd_, kNoShadowProperty);
}

void Window::SetOpacity(float opacity) {
  if (pimpl_->hwnd_) {
    LONG exStyle = GetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE);

    if (opacity < 1.0f) {
      // Enable layered window and set opacity
      SetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
      SetLayeredWindowAttributes(pimpl_->hwnd_, 0, static_cast<BYTE>(opacity * 255), LWA_ALPHA);
    } else {
      // Disable layered window
      SetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE, exStyle & ~WS_EX_LAYERED);
    }
  }
}

float Window::GetOpacity() const {
  if (!pimpl_->hwnd_)
    return 1.0f;

  LONG exStyle = GetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE);
  if (exStyle & WS_EX_LAYERED) {
    BYTE alpha;
    if (GetLayeredWindowAttributes(pimpl_->hwnd_, nullptr, &alpha, nullptr)) {
      return alpha / 255.0f;
    }
  }
  return 1.0f;
}

bool Window::SetVisualEffect(VisualEffect effect) {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsWindow(hwnd))
    return false;

  const VisualEffectRecipe recipe = RecipeFor(effect);
  if (effect != VisualEffect::None && !recipe.IsAvailable())
    return false;

  // The backdrop first: it is the step that can fail, and nothing has changed yet if
  // it does. Versions without system backdrops reject the attribute, which only
  // matters when one was asked for.
  int backdrop = recipe.backdrop;
  const HRESULT result =
      DwmSetWindowAttribute(hwnd, kDwmwaSystemBackdropType, &backdrop, sizeof(backdrop));
  if (FAILED(result) && recipe.backdrop != kBackdropNone) {
    NATIVEAPI_LOG_WARN("Window", "DwmSetWindowAttribute(system backdrop) failed, hr=0x"
                                     << std::hex << static_cast<unsigned long>(result) << std::dec);
    return false;
  }

  if (effect == VisualEffect::None) {
    RemovePropW(hwnd, kVisualEffectProperty);
    ApplyBackgroundAccent(hwnd);
  } else {
    SetPropW(hwnd, kVisualEffectProperty,
             reinterpret_cast<HANDLE>(static_cast<uintptr_t>(effect)));
    // An acrylic accent with no color at all is not drawn on Windows 10; the faintest is.
    SetAccentPolicy(hwnd, recipe.accent,
                    recipe.accent == kAccentEnableAcrylicBlurBehind ? 0x01000000 : 0, 0);
  }
  UpdateFrameExtent(hwnd);
  InvalidateRect(hwnd, nullptr, TRUE);
  return true;
}

VisualEffect Window::GetVisualEffect() const {
  if (!pimpl_->hwnd_)
    return VisualEffect::None;
  return static_cast<VisualEffect>(
      reinterpret_cast<uintptr_t>(GetPropW(pimpl_->hwnd_, kVisualEffectProperty)));
}

bool Window::IsVisualEffectSupported(VisualEffect effect) {
  return effect == VisualEffect::None || RecipeFor(effect).IsAvailable();
}

bool Window::SetBrightness(Brightness brightness) {
  if (!pimpl_ || !pimpl_->hwnd_) {
    return false;
  }
  const bool ok = SetWindowBrightnessOverride(pimpl_->hwnd_, brightness);
  if (ok) {
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
    XamlView::SyncWindowBrightness(pimpl_->hwnd_);
#endif
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
    detail::NotifySystemColorsWindowAppearanceChanged(GetId());
#endif
  }
  return ok;
}

Brightness Window::GetBrightness() const {
  if (!pimpl_ || !pimpl_->hwnd_) {
    return Brightness::System;
  }
  return GetWindowBrightnessOverride(pimpl_->hwnd_);
}

bool Window::IsBrightnessSupported() {
  return true;
}

bool Window::IsStatusBarWindow() const {
  return false;
}

void Window::SetBackgroundColor(const Color& color) {
  if (!pimpl_->hwnd_)
    return;

  if (color.a < 255) {
    // A brush cannot be translucent. The compositor draws the color instead, behind
    // whatever the window and its children leave transparent - a Flutter view clears
    // to transparent, so this is all it takes to see the desktop through it.
    const uintptr_t stored = (uintptr_t{1} << 32) | (static_cast<uintptr_t>(color.a) << 24) |
                             (static_cast<uintptr_t>(color.r) << 16) |
                             (static_cast<uintptr_t>(color.g) << 8) | color.b;
    SetPropW(pimpl_->hwnd_, kTranslucentBackgroundProperty, reinterpret_cast<HANDLE>(stored));
    RemovePropW(pimpl_->hwnd_, kBackgroundColorProperty);
    ClearCachedBackgroundBrush(pimpl_->hwnd_);
    UpdateFrameRendering(pimpl_->hwnd_, true);
    UpdateFrameExtent(pimpl_->hwnd_);
    // While a visual effect is active the accent is its; the color waits in the property.
    if (!GetPropW(pimpl_->hwnd_, kVisualEffectProperty))
      ApplyBackgroundAccent(pimpl_->hwnd_);
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
    XamlView::SyncWindowBackground(pimpl_->hwnd_, color);
#endif
    InvalidateRect(pimpl_->hwnd_, nullptr, TRUE);
    return;
  }
  if (GetPropW(pimpl_->hwnd_, kTranslucentBackgroundProperty)) {
    RemovePropW(pimpl_->hwnd_, kTranslucentBackgroundProperty);
    if (!GetPropW(pimpl_->hwnd_, kVisualEffectProperty))
      ApplyBackgroundAccent(pimpl_->hwnd_);
    UpdateFrameRendering(pimpl_->hwnd_, true);
    UpdateFrameExtent(pimpl_->hwnd_);
  }
#if defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_EXCLUDE_VIEW)
  XamlView::SyncWindowBackground(pimpl_->hwnd_, color);
#endif

  // A window of the library's own class is painted by WindowProc, one color per window.
  if (reinterpret_cast<WNDPROC>(GetClassLongPtrW(pimpl_->hwnd_, GCLP_WNDPROC)) == WindowProc) {
    const uintptr_t stored = (uintptr_t{1} << 24) | (static_cast<uintptr_t>(color.r) << 16) |
                             (static_cast<uintptr_t>(color.g) << 8) | color.b;
    if (reinterpret_cast<uintptr_t>(GetPropW(pimpl_->hwnd_, kBackgroundColorProperty)) != stored ||
        !GetPropW(pimpl_->hwnd_, kBackgroundBrushProperty)) {
      SetPropW(pimpl_->hwnd_, kBackgroundColorProperty, reinterpret_cast<HANDLE>(stored));
      ClearCachedBackgroundBrush(pimpl_->hwnd_);
      if (HBRUSH brush = CreateSolidBrush(RGB(color.r, color.g, color.b))) {
        SetPropW(pimpl_->hwnd_, kBackgroundBrushProperty, brush);
      }
    }
    InvalidateRect(pimpl_->hwnd_, nullptr, TRUE);
    return;
  }

  // Anyone else's window only has its class brush to go by.
  COLORREF colorRef = RGB(color.r, color.g, color.b);
  HBRUSH brush = CreateSolidBrush(colorRef);
  
  // Get old brush to delete it later
  HBRUSH oldBrush = reinterpret_cast<HBRUSH>(
    SetClassLongPtr(pimpl_->hwnd_, GCLP_HBRBACKGROUND, 
                    reinterpret_cast<LONG_PTR>(brush)));
  
  // Delete old brush if it's not a system brush
  if (oldBrush && oldBrush != GetStockObject(NULL_BRUSH) &&
      oldBrush != GetStockObject(WHITE_BRUSH) &&
      oldBrush != GetStockObject(BLACK_BRUSH) &&
      oldBrush != GetStockObject(GRAY_BRUSH) &&
      oldBrush != GetStockObject(LTGRAY_BRUSH) &&
      oldBrush != GetStockObject(DKGRAY_BRUSH)) {
    DeleteObject(oldBrush);
  }
  
  // Force window to redraw with new background color
  InvalidateRect(pimpl_->hwnd_, nullptr, TRUE);
}

Color Window::GetBackgroundColor() const {
  if (!pimpl_->hwnd_)
    return Color::White;

  if (HANDLE translucent = GetPropW(pimpl_->hwnd_, kTranslucentBackgroundProperty)) {
    const uintptr_t stored = reinterpret_cast<uintptr_t>(translucent);
    return Color::FromRGBA(static_cast<unsigned char>((stored >> 16) & 0xFF),
                           static_cast<unsigned char>((stored >> 8) & 0xFF),
                           static_cast<unsigned char>(stored & 0xFF),
                           static_cast<unsigned char>((stored >> 24) & 0xFF));
  }

  if (const auto stored =
          reinterpret_cast<uintptr_t>(GetPropW(pimpl_->hwnd_, kBackgroundColorProperty))) {
    return Color::FromRGBA(static_cast<unsigned char>((stored >> 16) & 0xFF),
                           static_cast<unsigned char>((stored >> 8) & 0xFF),
                           static_cast<unsigned char>(stored & 0xFF), 255);
  }

  // Get the background brush from the window class
  HBRUSH brush = reinterpret_cast<HBRUSH>(
    GetClassLongPtr(pimpl_->hwnd_, GCLP_HBRBACKGROUND));
  
  if (!brush || brush == GetStockObject(NULL_BRUSH)) {
    return Color::White;
  }
  
  // Get the brush color using GetObject
  LOGBRUSH logBrush;
  if (GetObject(brush, sizeof(LOGBRUSH), &logBrush) == 0) {
    return Color::White;
  }
  
  // Extract RGB values from COLORREF
  COLORREF colorRef = logBrush.lbColor;
  return Color::FromRGBA(
    GetRValue(colorRef),
    GetGValue(colorRef),
    GetBValue(colorRef),
    255  // Windows doesn't store alpha in solid brush
  );
}

void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {
  // Windows doesn't have the same concept of workspaces as macOS
  // This would require integration with virtual desktop APIs
}

bool Window::IsVisibleOnAllWorkspaces() const {
  return false;  // Not supported on Windows by default
}

void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {
  if (!pimpl_->hwnd_) return;
  SetFlagProp(pimpl_->hwnd_, kHiddenFromTaskbarProperty, !is_visible_in_taskbar);
  ApplyTaskbarVisibility(pimpl_->hwnd_, is_visible_in_taskbar);
}

bool Window::IsVisibleInTaskbar() const {
  return pimpl_->hwnd_ && !GetPropW(pimpl_->hwnd_, kHiddenFromTaskbarProperty);
}

bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  HWND window = pimpl_->hwnd_;
  if (!IsWindow(window) || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId())
    return false;
  auto* policy = static_cast<MouseInputPolicy*>(GetPropW(window, kMouseInputPolicyProperty));
  if (!policy) {
    policy = new MouseInputPolicy;
    if (!AttachPolicySubclass(window, kMouseInputPolicyProperty, MouseInputPolicySubclass,
                              policy)) {
      return false;
    }
  }
  const LONG_PTR previous = GetWindowLongPtrW(window, GWL_EXSTYLE);
  LONG_PTR style = previous;
  const bool no_redirection = (previous & WS_EX_NOREDIRECTIONBITMAP) != 0;
  const bool add_layered =
      is_ignore_mouse_events && !no_redirection && !(previous & WS_EX_LAYERED);
  const bool add_transparent = is_ignore_mouse_events && !(previous & WS_EX_TRANSPARENT);
  if (is_ignore_mouse_events) {
    style |= WS_EX_TRANSPARENT;
    if (add_layered) style |= WS_EX_LAYERED;
  } else {
    if (policy->added_transparent) style &= ~WS_EX_TRANSPARENT;
    if (policy->added_layered) style &= ~WS_EX_LAYERED;
  }
  UINT_PTR timer = policy->timer;
  if (is_ignore_mouse_events && forward && !timer) {
    timer = SetTimer(window, reinterpret_cast<UINT_PTR>(policy), 16, ForwardMouseMovement);
    if (!timer) return false;
  }
  SetLastError(0);
  const LONG_PTR result = SetWindowLongPtrW(window, GWL_EXSTYLE, style);
  if ((!result && GetLastError()) ||
      (add_layered && !SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA))) {
    SetWindowLongPtrW(window, GWL_EXSTYLE, previous);
    if (timer && timer != policy->timer) KillTimer(window, timer);
    return false;
  }
  policy->added_layered = is_ignore_mouse_events && (add_layered || policy->added_layered);
  policy->added_transparent =
      is_ignore_mouse_events && (add_transparent || policy->added_transparent);
  policy->forward = is_ignore_mouse_events && forward;
  if (!policy->forward && timer) {
    KillTimer(window, timer);
    timer = 0;
    policy->target = nullptr;
  }
  policy->timer = timer;
  return true;
}

bool Window::IsIgnoreMouseEvents() const {
  if (!IsWindow(pimpl_->hwnd_))
    return false;
  LONG exStyle = GetWindowLong(pimpl_->hwnd_, GWL_EXSTYLE);
  return (exStyle & WS_EX_TRANSPARENT) != 0;
}

bool Window::IsMouseMoveForwardingEnabled() const {
  const auto* policy = static_cast<MouseInputPolicy*>(GetPropW(pimpl_->hwnd_, kMouseInputPolicyProperty));
  return IsIgnoreMouseEvents() && policy && policy->forward;
}

bool Window::IsMouseMoveForwardingSupported() { return true; }

void Window::SetFocusable(bool is_focusable) {
  if (!pimpl_->hwnd_) return;
  SetFlagProp(pimpl_->hwnd_, kNonFocusableProperty, !is_focusable);
  ApplyFocusPolicy(pimpl_->hwnd_);
}

bool Window::IsFocusable() const {
  if (!pimpl_->hwnd_)
    return false;
  LONG style = GetWindowLong(pimpl_->hwnd_, GWL_STYLE);
  return (style & WS_DISABLED) == 0 &&
         (GetWindowLongPtrW(pimpl_->hwnd_, GWL_EXSTYLE) & WS_EX_NOACTIVATE) == 0;
}

// Hands the mouse gesture in progress to the system frame, as if the press had landed on the
// given non-client area (HTCAPTION moves, HTLEFT... resize).
static void StartSystemFrameDrag(HWND hwnd, WPARAM hit_test) {
  // Gesture recognizers can report a drag start after the button is already up (a plain
  // click); the modal loop entered then would glue the window to the cursor until the next
  // click.
  const int primary = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
  if ((GetAsyncKeyState(primary) & 0x8000) == 0) {
    return;
  }
  POINT cursor = {};
  if (!GetCursorPos(&cursor)) {
    return;
  }
  detail::PostSystemFrameDrag(hwnd, hit_test, cursor);
}

namespace {
struct SystemMenuSession {
  HMENU menu;
  bool initialized = false;
};

LRESULT CALLBACK ObserveSystemMenu(HWND hwnd, UINT message, WPARAM wp, LPARAM lp,
                                  UINT_PTR, DWORD_PTR data) {
  auto* session = reinterpret_cast<SystemMenuSession*>(data);
  if (message == WM_INITMENUPOPUP && reinterpret_cast<HMENU>(wp) == session->menu)
    session->initialized = true;
  return DefSubclassProc(hwnd, message, wp, lp);
}
}  // namespace

bool Window::ShowSystemMenu(Point position) {
  HWND hwnd = pimpl_->hwnd_;
  if (!IsWindow(hwnd) || !IsWindowVisible(hwnd) ||
      (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) ||
      !std::isfinite(position.x) || !std::isfinite(position.y)) return false;
  HMENU menu = GetSystemMenu(hwnd, FALSE);
  if (!menu || !(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_SYSMENU)) return false;
  POINT origin = {};
  if (!::ClientToScreen(hwnd, &origin)) return false;
  const double scale = GetScaleFactorForWindow(hwnd);
  const double x = origin.x + position.x * scale, y = origin.y + position.y * scale;
  if (x < LONG_MIN || x > LONG_MAX || y < LONG_MIN || y > LONG_MAX) return false;
  const bool minimized = IsIconic(hwnd), maximized = IsZoomed(hwnd), full_screen = IsFullScreen();
  auto enable = [menu](UINT command, bool enabled) {
    EnableMenuItem(menu, command, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
  };
  enable(SC_RESTORE, minimized || maximized || full_screen);
  enable(SC_MOVE, !maximized && !full_screen && IsMovable());
  enable(SC_SIZE, !minimized && !maximized && !full_screen && IsResizable());
  enable(SC_MINIMIZE, !minimized && !full_screen && IsMinimizable());
  enable(SC_MAXIMIZE, !maximized && !full_screen && IsMaximizable());
  // Keep the host's SC_CLOSE state and any custom items. GetSystemMenu(hwnd,
  // TRUE) would discard them, so never reset or destroy the native menu.
  SystemMenuSession session{menu};
  const UINT_PTR observer_id = reinterpret_cast<UINT_PTR>(&session);
  if (!SetWindowSubclass(hwnd, ObserveSystemMenu, observer_id,
                          reinterpret_cast<DWORD_PTR>(&session))) return false;
  const UINT command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                       static_cast<int>(std::lround(x)),
                                       static_cast<int>(std::lround(y)), hwnd, nullptr);
  if (IsWindow(hwnd)) RemoveWindowSubclass(hwnd, ObserveSystemMenu, observer_id);
  if (command && IsWindow(hwnd)) {
    if (command == SC_RESTORE && full_screen) SetFullScreen(false);
    else PostMessageW(hwnd, WM_SYSCOMMAND, command, 0);
  }
  // With TPM_RETURNCMD, zero means both cancellation and failure. LastError
  // is not reliable across the host callbacks in the nested menu loop.
  return command != 0 || session.initialized;
}

bool Window::IsSystemMenuSupported() {
  return true;
}

bool Window::SetMaximizeButtonBounds(Rectangle bounds) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  (void)bounds;
  return false;
#else
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsWindow(hwnd) || !std::isfinite(bounds.x) || !std::isfinite(bounds.y) ||
      !std::isfinite(bounds.width) || !std::isfinite(bounds.height))
    return false;
  auto* area = static_cast<MaximizeButtonArea*>(GetPropW(hwnd, kMaximizeButtonProperty));
  if (bounds.width <= 0 || bounds.height <= 0) {
    if (area) {
      HWND suppressed = area->suppressed_leave;
      delete static_cast<MaximizeButtonArea*>(RemovePropW(hwnd, kMaximizeButtonProperty));
      if (suppressed && IsWindow(suppressed)) {
        RearmClientMouseLeave(suppressed);
      }
    }
    return true;
  }
  if (!area) {
    area = new MaximizeButtonArea();
    if (!SetPropW(hwnd, kMaximizeButtonProperty, area)) {
      delete area;
      return false;
    }
    // Content windows (a Flutter view) are hit-tested first: let them step
    // aside over the button so this window can answer HTMAXBUTTON.
    EnumChildWindows(hwnd, AttachTopEdgeChild, 0);
  }
  area->bounds = bounds;
  return true;
#endif
}

Rectangle Window::GetMaximizeButtonBounds() const {
  HWND hwnd = pimpl_->hwnd_;
  const auto* area =
      hwnd ? static_cast<MaximizeButtonArea*>(GetPropW(hwnd, kMaximizeButtonProperty)) : nullptr;
  return area ? area->bounds : Rectangle{0, 0, 0, 0};
}

bool Window::IsMaximizeButtonBoundsSupported() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  return false;
#else
  return true;
#endif
}

bool Window::PerformTitleBarDoubleClick() {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !IsWindow(hwnd) || IsFullScreen() || IsIconic(hwnd) || !IsMaximizable())
    return false;
  SendMessageW(hwnd, WM_SYSCOMMAND, IsZoomed(hwnd) ? SC_RESTORE : SC_MAXIMIZE, 0);
  return true;
}

void Window::StartDragging() {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !::IsWindow(hwnd)) return;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [](Window& w) { w.StartDragging(); });
    return;
  }
  if (!IsFullScreen()) {
    StartSystemFrameDrag(hwnd, HTCAPTION);
  }
}

void Window::StartResizing(ResizeEdge edge) {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !::IsWindow(hwnd)) return;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    RunOnOwnerThreadVoid(hwnd, GetId(), [=](Window& w) { w.StartResizing(edge); });
    return;
  }
  if (IsFullScreen()) return;
  WPARAM hit_test = HTBOTTOMRIGHT;
  switch (edge) {
    case ResizeEdge::Top:         hit_test = HTTOP; break;
    case ResizeEdge::Left:        hit_test = HTLEFT; break;
    case ResizeEdge::Right:       hit_test = HTRIGHT; break;
    case ResizeEdge::Bottom:      hit_test = HTBOTTOM; break;
    case ResizeEdge::TopLeft:     hit_test = HTTOPLEFT; break;
    case ResizeEdge::TopRight:    hit_test = HTTOPRIGHT; break;
    case ResizeEdge::BottomLeft:  hit_test = HTBOTTOMLEFT; break;
    case ResizeEdge::BottomRight: hit_test = HTBOTTOMRIGHT; break;
  }
  StartSystemFrameDrag(hwnd, hit_test);
}

WindowNumber Window::GetNativeNumber() const {
  return 0;
}

WindowId Window::GetId() const {
  if (!pimpl_) {
    return IdAllocator::kInvalidId;
  }
  return pimpl_->window_id_;
}

void* Window::GetNativeObjectInternal() const {
  return pimpl_ ? reinterpret_cast<void*>(pimpl_->hwnd_) : nullptr;
}

bool Window::SetShape(std::shared_ptr<WindowShape> shape) {
  HWND hwnd = pimpl_->hwnd_;
  if (!IsWindow(hwnd)) return false;
  if (!shape) {
    RemovePropW(hwnd, kShapedProperty);
    if (!SetWindowRgn(hwnd, nullptr, FALSE)) return false;
    UpdateFrameRendering(hwnd, true);
    // A changed top-level region can invalidate child composition surfaces
    // without requesting their paint (e.g. Flutter's view). Repaint the whole
    // hierarchy so retained content is visible without another user interaction.
    // Let WM_PAINT run normally: a synchronous paint here can precede the
    // embedding framework's pending layout/frame update. No erase: see below.
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
    return true;
  }
  if (shape->GetPointCount() < 3 || GetTitleBarStyle() != TitleBarStyle::Hidden) return false;
  // A shaped window has no frame; drop it first, so that the client origin below is final.
  // Only once: SetShape may run on every frame of an animated contour. The property goes
  // on before the region, so that DropThemeRegion leaves the region alone.
  if (!GetPropW(hwnd, kShapedProperty)) {
    SetPropW(hwnd, kShapedProperty, reinterpret_cast<HANDLE>(1));
    UpdateFrameRendering(hwnd, true);
  }
  const double scale = GetScaleFactorForWindow(hwnd);
  RECT frame;
  POINT origin = {0, 0};
  // Undoes the property set above when no region gets applied.
  auto unshape = [&] {
    if (HasWindowRegion(hwnd)) return false;
    RemovePropW(hwnd, kShapedProperty);
    UpdateFrameRendering(hwnd, true);
    return false;
  };
  if (!GetWindowRect(hwnd, &frame) || !::ClientToScreen(hwnd, &origin)) return unshape();
  std::vector<POINT> points;
  for (size_t i = 0; i < shape->GetPointCount(); ++i) {
    const auto p = shape->GetPointAt(i);
    points.push_back({static_cast<LONG>(std::lround(p.x * scale)) + origin.x - frame.left,
                      static_cast<LONG>(std::lround(p.y * scale)) + origin.y - frame.top});
  }
  HRGN region = CreatePolygonRgn(points.data(), static_cast<int>(points.size()), ALTERNATE);
  if (!region) return unshape();
  // No redraw from SetWindowRgn itself: it erases what the new region exposes, and a
  // window whose content comes from a child swap chain (Flutter's view) shows that
  // erased area white until the child presents again, which during an animated
  // contour is a white flash on every frame the region grows. The children are
  // invalidated below without an erase instead.
  if (!SetWindowRgn(hwnd, region, FALSE)) {
    DeleteObject(region);
    return unshape();
  }
  // Redraws the soft shadow from the region now in place.
  UpdateFrameRendering(hwnd, true);
  RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
  return true;
}

bool Window::IsShaped() const {
  return IsWindow(pimpl_->hwnd_) && GetPropW(pimpl_->hwnd_, kShapedProperty) != nullptr;
}

bool Window::IsShapeSupported() { return true; }

bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) { return false; }
bool Window::IsInputShaped() const { return false; }
bool Window::IsInputShapeSupported() { return false; }


// Optional desktop window capabilities.
bool Window::AnimateBounds(Rectangle) { return false; }
bool Window::IsBoundsAnimationSupported() { return false; }
bool Window::SetVisibleOnFullScreen(bool) { return false; }
bool Window::IsVisibleOnFullScreen() const { return false; }
bool Window::IsVisibleOnFullScreenSupported() { return false; }
bool Window::GrabKeyboard() { return false; }
bool Window::UngrabKeyboard() { return false; }
bool Window::IsKeyboardGrabbed() const { return false; }
bool Window::IsKeyboardGrabSupported() { return false; }

bool Window::SetMaximizedVertically(bool is_maximized_vertically) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [=](Window& w) {
      return w.SetMaximizedVertically(is_maximized_vertically);
    });
  }
  if (!hwnd || !::IsWindow(hwnd)) return false;
  auto* previous = static_cast<detail::VerticalMaximize*>(
      GetPropW(hwnd, detail::kVerticalMaximizeProperty));
  if (!is_maximized_vertically) {
    if (!previous) return true;
    const bool active = IsMaximizedVertically();
    const RECT original = previous->original;
    RECT current = {};
    GetWindowRect(hwnd, &current);
    if (active && !SetWindowPos(hwnd, nullptr, current.left, original.top,
        current.right - current.left, original.bottom - original.top,
        SWP_NOACTIVATE | SWP_NOZORDER)) return false;
    delete static_cast<detail::VerticalMaximize*>(
        RemovePropW(hwnd, detail::kVerticalMaximizeProperty));
    return true;
  }
  if (IsMinimized() || IsMaximized() || IsFullScreen() || detail::DockFor(hwnd)) return false;
  if (IsMaximizedVertically()) return true;
  MONITORINFO monitor = {sizeof(monitor)};
  RECT current = {};
  if (!GetWindowRect(hwnd, &current) ||
      !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
  detail::VerticalMaximize state{current, current};
  state.applied.top = monitor.rcWork.top;
  state.applied.bottom = monitor.rcWork.bottom;
  if (!SetWindowPos(hwnd, nullptr, current.left, state.applied.top,
      current.right - current.left, state.applied.bottom - state.applied.top,
      SWP_NOACTIVATE | SWP_NOZORDER)) return false;
  // Constraints may reject the requested height; do not claim a maximize then.
  RECT actual = {};
  if (!GetWindowRect(hwnd, &actual) || actual.top != state.applied.top ||
      actual.bottom != state.applied.bottom) {
    SetWindowPos(hwnd, nullptr, current.left, current.top,
        current.right - current.left, current.bottom - current.top,
        SWP_NOACTIVATE | SWP_NOZORDER);
    return false;
  }
  auto* record = new detail::VerticalMaximize(state);
  if (!SetPropW(hwnd, detail::kVerticalMaximizeProperty, record)) {
    delete record;
    SetWindowPos(hwnd, nullptr, current.left, current.top,
        current.right - current.left, current.bottom - current.top,
        SWP_NOACTIVATE | SWP_NOZORDER);
    return false;
  }
  delete previous;
  return true;
}

bool Window::IsMaximizedVertically() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false,
                            [](Window& w) { return w.IsMaximizedVertically(); });
  }
  if (!hwnd || !::IsWindow(hwnd) || IsMinimized() || IsMaximized() || IsFullScreen()) return false;
  const auto* state = static_cast<detail::VerticalMaximize*>(
      GetPropW(hwnd, detail::kVerticalMaximizeProperty));
  RECT actual = {};
  return state && GetWindowRect(hwnd, &actual) &&
      actual.top == state->applied.top && actual.bottom == state->applied.bottom;
}

bool Window::IsVerticalMaximizeSupported() { return true; }

bool Window::Dock(WindowDockSide side, double width) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false,
                            [=](Window& w) { return w.Dock(side, width); });
  }
  if (!hwnd || !::IsWindow(hwnd) || !IsDockingSupported() || !std::isfinite(width) || width <= 0 ||
      (side != WindowDockSide::Left && side != WindowDockSide::Right) ||
      IsMinimized() || IsMaximized() || IsFullScreen() || IsMaximizedVertically()) return false;
  MONITORINFO monitor = {sizeof(monitor)};
  if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) ||
      width * GetDpiForWindow(hwnd) / 96.0 >= monitor.rcMonitor.right - monitor.rcMonitor.left)
    return false;
  auto state = detail::DockFor(hwnd);
  if (state && state->side == side && state->width == width) return true;
  const bool fresh = state == nullptr;
  detail::DesktopDock before;
  if (fresh) {
    state = std::make_shared<detail::DesktopDock>();
    state->side = side;
    state->width = width;
    if (!GetWindowRect(hwnd, &state->original) ||
        !detail::StoreDock(hwnd, state)) {
      return false;
    }
    auto data = detail::DockData(hwnd);
    if (!SHAppBarMessage(ABM_NEW, &data)) {
      detail::TakeDock(hwnd);
      return false;
    }
  } else before = *state;
  state->side = side;
  state->width = width;
  if (!detail::PositionDock(hwnd, *state)) {
    if (fresh) {
      const RECT original = state->original;
      detail::TakeDock(hwnd);
      auto data = detail::DockData(hwnd);
      SHAppBarMessage(ABM_REMOVE, &data);
      SetWindowPos(hwnd, nullptr, original.left, original.top,
          original.right - original.left, original.bottom - original.top,
          SWP_NOACTIVATE | SWP_NOZORDER);
    } else {
      *state = before;
      detail::PositionDock(hwnd, *state);
    }
    return false;
  }
  detail::WindowDockDispatch::Emit(WindowDockedEvent(GetId(), side));
  return true;
}

bool Window::Undock() {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [](Window& w) { return w.Undock(); });
  }
  if (!hwnd || !::IsWindow(hwnd) || !IsDockingSupported()) return false;
  auto state = detail::DockFor(hwnd);
  if (!state) return true;
  auto data = detail::DockData(hwnd);
  // Remove the property before notifying the shell, which can call us back.
  detail::TakeDock(hwnd);
  if (!SHAppBarMessage(ABM_REMOVE, &data)) {
    detail::StoreDock(hwnd, state);
    return false;
  }
  const RECT original = state->original;
  SetWindowPos(hwnd, nullptr, original.left, original.top,
      original.right - original.left, original.bottom - original.top,
      SWP_NOACTIVATE | SWP_NOZORDER);
  detail::WindowDockDispatch::Emit(WindowUndockedEvent(GetId()));
  return true;
}

WindowDockSide Window::GetDockSide() const {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), WindowDockSide::None,
                            [](Window& w) { return w.GetDockSide(); });
  }
  const auto state = hwnd && ::IsWindow(hwnd) ? detail::DockFor(hwnd) : nullptr;
  return state ? state->side : WindowDockSide::None;
}

bool Window::IsDockingSupported() { return GetShellWindow() != nullptr; }

namespace {
detail::KeepScreenOnRegistry& WinKeepScreenOnRegistry() {
  static auto* registry = new detail::KeepScreenOnRegistry(
      []() -> bool {
        return SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED) != 0;
      },
      []() {
        SetThreadExecutionState(ES_CONTINUOUS);
      });
  return *registry;
}

uintptr_t WinKeepScreenOnKey(HWND hwnd) {
  return reinterpret_cast<uintptr_t>(hwnd);
}

const wchar_t* kKeepScreenOnHandlerProp = L"NativeAPIKeepScreenOnHandler";

void EnsureWinKeepScreenOnObserver(HWND hwnd) {
  if (!hwnd || GetPropW(hwnd, kKeepScreenOnHandlerProp)) {
    return;
  }
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  int handler_id = dispatcher.RegisterHandler(
      hwnd, {WM_SHOWWINDOW, WM_SIZE, WM_DESTROY, WM_NCDESTROY},
      [hwnd](HWND target, UINT msg, WPARAM wparam, LPARAM) -> std::optional<LRESULT> {
        if (target != hwnd) return std::nullopt;
        if (msg == WM_SHOWWINDOW) {
          WinKeepScreenOnRegistry().SetVisible(WinKeepScreenOnKey(hwnd),
                                               wparam != FALSE && !IsIconic(hwnd));
        } else if (msg == WM_SIZE) {
          if (wparam == SIZE_MINIMIZED) {
            WinKeepScreenOnRegistry().SetVisible(WinKeepScreenOnKey(hwnd), false);
          } else if (IsWindowVisible(hwnd)) {
            WinKeepScreenOnRegistry().SetVisible(WinKeepScreenOnKey(hwnd), true);
          }
        } else if (msg == WM_DESTROY || msg == WM_NCDESTROY) {
          WinKeepScreenOnRegistry().Unregister(WinKeepScreenOnKey(hwnd));
          HANDLE prop = RemovePropW(hwnd, kKeepScreenOnHandlerProp);
          if (prop) {
            int id = static_cast<int>(reinterpret_cast<intptr_t>(prop));
            WindowMessageDispatcher::GetInstance().UnregisterHandler(id);
          }
        }
        return std::nullopt;
      });
  if (handler_id != 0) {
    SetPropW(hwnd, kKeepScreenOnHandlerProp,
             reinterpret_cast<HANDLE>(static_cast<intptr_t>(handler_id)));
  }
}
}  // namespace

EdgeInsets Window::GetSafeAreaInsets() const { return {0.0, 0.0, 0.0, 0.0}; }
EdgeInsets Window::GetKeyboardInsets() const { return {0.0, 0.0, 0.0, 0.0}; }
bool Window::SetEdgeToEdge(bool) { return false; }
bool Window::IsEdgeToEdge() const { return false; }
bool Window::SetSystemBarContentBrightness(Brightness) { return false; }
Brightness Window::GetSystemBarContentBrightness() const { return Brightness::System; }

bool Window::SetKeepScreenOn(bool is_keep_screen_on) {
  HWND hwnd = pimpl_->hwnd_;
  if (NeedsOwnerThreadMarshal(hwnd)) {
    return RunOnOwnerThread(hwnd, GetId(), false, [is_keep_screen_on](Window& w) {
      return w.SetKeepScreenOn(is_keep_screen_on);
    });
  }
  if (!hwnd || !::IsWindow(hwnd)) {
    return false;
  }
  if (is_keep_screen_on) {
    EnsureWinKeepScreenOnObserver(hwnd);
  }
  const bool visible = IsWindowVisible(hwnd) != FALSE && !IsIconic(hwnd);
  return WinKeepScreenOnRegistry().SetRequested(WinKeepScreenOnKey(hwnd), is_keep_screen_on,
                                                visible);
}

bool Window::IsKeepScreenOn() const {
  HWND hwnd = pimpl_->hwnd_;
  if (!hwnd || !::IsWindow(hwnd)) {
    return false;
  }
  return WinKeepScreenOnRegistry().IsRequested(WinKeepScreenOnKey(hwnd));
}

bool Window::SetPreferredOrientation(WindowOrientation) { return false; }
WindowOrientation Window::GetPreferredOrientation() const {
  return WindowOrientation::Unspecified;
}
bool Window::SetScreenLuminance(double) { return false; }
double Window::GetScreenLuminance() const { return -1.0; }

}  // namespace nativeapi

namespace nativeapi {
bool Window::SetTitleBarColors(const Color& background, const Color& foreground) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  return SetWinUI3TitleBarColors(pimpl_->hwnd_, background, foreground);
#else
  return false;
#endif
}
bool Window::ResetTitleBarColors() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  return ResetWinUI3TitleBarColors(pimpl_->hwnd_);
#else
  return false;
#endif
}
}
