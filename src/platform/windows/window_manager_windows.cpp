#include "../../window_close_dispatch.h"
#include <windows.h>
#include <commctrl.h>
#include <atomic>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <dwmapi.h>
#include <psapi.h>
#include <cmath>
#include "../../foundation/log.h"
#include "../../window.h"
#include "../../window_manager.h"
#include "../../window_property_dispatch.h"
#include "../../window_registry.h"
#include "dpi_utils_windows.h"
#include "string_utils_windows.h"
#include "ui_thread_windows.h"

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "dwmapi.lib")

namespace nativeapi {

// Property name for storing window ID in HWND (must match window_windows.cpp)
static const wchar_t* kWindowIdProperty = L"NativeAPIWindowId";

// Helper function to get window ID from HWND
// First tries to read from custom property, then creates Window object if needed
static WindowId GetWindowIdFromHwnd(HWND hwnd) {
  if (!hwnd) {
    return IdAllocator::kInvalidId;
  }

  // First, try to get window ID from HWND's custom property. A window can carry
  // an ID without being registered (created by Window(), or wrapped by a
  // binding), so make sure WindowManager::Get() can find it either way.
  HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
  if (prop_handle) {
    WindowId window_id = static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle));
    if (window_id != IdAllocator::kInvalidId && window_id != 0) {
      if (!WindowRegistry::GetInstance().Get(window_id)) {
        WindowRegistry::GetInstance().Add(window_id, std::make_shared<Window>(hwnd));
      }
      return window_id;
    }
  }

  // If property doesn't exist, create a new Window object and register it
  // Use shared_ptr so it can be properly registered in WindowRegistry
  auto window = std::make_shared<Window>(hwnd);
  WindowId window_id = window->GetId();

  // Register the window manually since constructor's shared_from_this() fails
  // during construction (shared_ptr control block not fully initialized yet)
  if (window_id != IdAllocator::kInvalidId) {
    WindowRegistry::GetInstance().Add(window_id, window);
  }

  return window_id;
}

namespace {

// The observation below is installed on, and delivered by, the thread that owns
// this process's windows (see ui_thread_windows.h). WindowManager itself is a
// singleton destroyed at exit on whichever thread gets there first, and the
// teardown is marshaled to that thread, so every callback goes through this guard:
// it keeps a callback from reaching an Impl that is already gone, and ensures
// observer state is never mutated concurrently.
//
// Lock ordering: lifecycle_mutex_ -> g_observer_mutex.
// NEVER invoke user callbacks, DispatchWindowEvent(), or RefreshOcclusion()
// while holding either lifecycle_mutex_ or g_observer_mutex.
static std::mutex g_observer_mutex;
static std::shared_ptr<std::atomic<bool>> g_observer_lifetime;

using PendingWindowEvents = std::vector<std::unique_ptr<WindowEvent>>;

using DispatchEventFn = void (*)(WindowManager* manager, const WindowEvent& event);

struct PendingDispatch {
  WindowManager* manager = nullptr;
  DispatchEventFn dispatch_fn = nullptr;
  std::shared_ptr<std::atomic<bool>> lifetime;
  PendingWindowEvents events;
};

// Runs |fn| while the observer is alive and holds g_observer_mutex.
template <typename Fn>
static void WithObserver(Fn fn) {
  std::lock_guard<std::mutex> lock(g_observer_mutex);
  if (!g_observer_lifetime || !g_observer_lifetime->load()) {
    return;
  }
  fn();
}

// Foreground-change tracking for WindowFocusedEvent / WindowBlurredEvent.
// The hook is system-wide because a window of this process loses focus exactly
// when some *other* process's window becomes foreground; a process-scoped hook
// would never report that transition. Foreign windows are filtered out below,
// so no window ids are ever allocated for them.
static HWINEVENTHOOK g_foreground_hook = nullptr;
static HWND g_focused_hwnd = nullptr;

// The WinEvent callback is a free function and cannot name the private
// WindowManager::Impl, so it dispatches through this trampoline, installed by
// Impl::InstallObservation(). Trampolines populate `out` under g_observer_mutex
// and NEVER emit synchronously under the lock.
using ForegroundChangedFn = void (*)(void* impl, HWND hwnd, PendingDispatch& out);
static ForegroundChangedFn g_foreground_changed_fn = nullptr;
static void* g_foreground_changed_context = nullptr;

static bool IsOwnProcessWindow(HWND hwnd) {
  if (!hwnd) {
    return false;
  }
  DWORD process_id = 0;
  GetWindowThreadProcessId(hwnd, &process_id);
  return process_id == GetCurrentProcessId();
}

static void DispatchPending(const PendingDispatch& dispatch) {
  if (!dispatch.manager || !dispatch.dispatch_fn || dispatch.events.empty()) {
    return;
  }
  for (const auto& event : dispatch.events) {
    if (dispatch.lifetime && !dispatch.lifetime->load()) {
      break;
    }
    dispatch.dispatch_fn(dispatch.manager, *event);
  }
}

static void CALLBACK ForegroundEventProc(HWINEVENTHOOK hook,
                                         DWORD event,
                                         HWND hwnd,
                                         LONG id_object,
                                         LONG id_child,
                                         DWORD event_thread,
                                         DWORD event_time) {
  (void)hook;
  (void)event_thread;
  (void)event_time;

  if (event != EVENT_SYSTEM_FOREGROUND || id_object != OBJID_WINDOW || id_child != CHILDID_SELF ||
      !hwnd) {
    return;
  }
  PendingDispatch dispatch;
  WithObserver([&] {
    if (g_foreground_changed_fn && g_foreground_changed_context) {
      dispatch.lifetime = g_observer_lifetime;
      g_foreground_changed_fn(g_foreground_changed_context, hwnd, dispatch);
    }
  });
  DispatchPending(dispatch);
}

// Geometry and show-state tracking for WindowMinimizedEvent, WindowMaximizedEvent,
// WindowRestoredEvent, WindowMovedEvent and WindowResizedEvent. The windows are
// usually owned by someone else (Flutter's runner, the host application), so
// the library subclasses each one it reports on and reads WM_WINDOWPOSCHANGED,
// which every change of a window's rectangle goes through, minimizing and
// maximizing included. The snapshot kept per window tells which of the five
// events a change amounts to.
//
// Not a WinEvent hook on EVENT_OBJECT_LOCATIONCHANGE: out-of-context WinEvents
// are queued to this thread and delivered whenever it next reads a message —
// in the middle of Flutter's resize, which pumps messages while it waits for a
// frame of the new size, among other places — and the listeners called from
// there (Dart ones synchronously) made every resize step late. The subclass
// reports after the window's own procedure, and so Flutter, is done with it.
struct WindowSnapshot {
  bool minimized;
  bool maximized;
  RECT rect;
  double scale_factor = 1.0;
};

// Coalescing state for WindowMovedEvent / WindowResizedEvent per window.
// During interactive edge-drag (WM_ENTERSIZEMOVE..WM_EXITSIZEMOVE) or rapid
// programmatic SetWindowPos bursts, geometry events are coalesced on a low-
// priority WM_TIMER (50 ms) and flushed immediately on WM_EXITSIZEMOVE.
// Single isolated moves/resizes outside a burst emit immediately (0 ms delay).
static constexpr UINT kGeometryCoalesceMs = 50;
static UINT_PTR GeometryTimerId() {
  static int tag = 0;
  return reinterpret_cast<UINT_PTR>(&tag);
}

struct PendingGeometry {
  bool moved = false;
  bool resized = false;
  bool timer_armed = false;
  bool in_size_move = false;
  ULONGLONG last_emit_tick = 0;
  WindowSnapshot snapshot = {};
};

// Lock-free mirror of whether any listener exists on WindowManager or any Window.
// When false, WindowGeometryProc short-circuits straight to DefSubclassProc.
static std::atomic<bool> g_has_window_listeners{false};

static constexpr DWORD kEventGeometryEnterSizeMove = 0xFFFFFF01u;
static constexpr DWORD kEventGeometryExitSizeMove = 0xFFFFFF02u;
static constexpr DWORD kEventGeometryFlushTimer = 0xFFFFFF03u;

static HWINEVENTHOOK g_lifetime_hook = nullptr;
static std::unordered_map<HWND, WindowSnapshot> g_window_snapshots;
static std::unordered_map<HWND, PendingGeometry> g_pending_geometry;
// Windows seen on screen, which is what WindowCreatedEvent and WindowClosedEvent
// are about. The ID is kept because the destroy event is delivered after the
// HWND, and the property holding its ID, are gone.
static std::unordered_map<HWND, WindowId> g_shown_windows;

using WindowChangedFn = void (*)(void* impl, DWORD event, HWND hwnd, PendingDispatch& out);
static WindowChangedFn g_window_changed_fn = nullptr;
static void* g_window_changed_context = nullptr;

// Window::SetFullScreen() reports its changes here: Windows has no full-screen
// window state of its own, so there is nothing to be notified about.
using FullScreenChangedFn =
    void (*)(void* impl, HWND hwnd, bool is_full_screen, PendingDispatch& out);
static FullScreenChangedFn g_full_screen_changed_fn = nullptr;
static void* g_full_screen_changed_context = nullptr;

}  // namespace

// Declared in window_windows.cpp, hence outside the anonymous namespace.
void NotifyWindowFullScreenChanged(HWND hwnd, bool is_full_screen) {
  PendingDispatch dispatch;
  WithObserver([&] {
    if (g_full_screen_changed_fn && g_full_screen_changed_context) {
      dispatch.lifetime = g_observer_lifetime;
      g_full_screen_changed_fn(g_full_screen_changed_context, hwnd, is_full_screen, dispatch);
    }
  });
  DispatchPending(dispatch);
}

namespace {

// Top-level windows that a listener can make sense of: anything already known
// to the library, otherwise what the user sees as a window. Tooltips, menus and
// other helper windows move and resize as well and must not get an id for it.
static bool IsReportableWindow(HWND hwnd) {
  if (!IsWindow(hwnd) || GetAncestor(hwnd, GA_ROOT) != hwnd) {
    return false;
  }
  if (GetWindowLongPtr(hwnd, GWL_STYLE) & WS_CHILD) {
    return false;
  }
  if (GetPropW(hwnd, kWindowIdProperty)) {
    return true;
  }
  if (!IsWindowVisible(hwnd)) {
    return false;
  }
  return !(GetWindowLongPtr(hwnd, GWL_EXSTYLE) & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE));
}

static LRESULT CALLBACK
WindowGeometryProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp, UINT_PTR subclass_id, DWORD_PTR) {
  if (message == WM_NCDESTROY) {
    KillTimer(hwnd, GeometryTimerId());
    WithObserver([&] { g_pending_geometry.erase(hwnd); });
    RemoveWindowSubclass(hwnd, WindowGeometryProc, subclass_id);
    return DefSubclassProc(hwnd, message, wp, lp);
  }
  if (message == WM_TIMER && wp == GeometryTimerId()) {
    KillTimer(hwnd, GeometryTimerId());
    if (g_has_window_listeners.load(std::memory_order_relaxed)) {
      PendingDispatch dispatch;
      WithObserver([&] {
        if (g_window_changed_fn && g_window_changed_context) {
          dispatch.lifetime = g_observer_lifetime;
          g_window_changed_fn(g_window_changed_context, kEventGeometryFlushTimer, hwnd, dispatch);
        }
      });
      DispatchPending(dispatch);
    }
    return 0;
  }
  if (message == WM_DPICHANGED || message == WM_DISPLAYCHANGE) {
    InvalidateScreenLayoutCache();
  }
  if (!g_has_window_listeners.load(std::memory_order_relaxed)) {
    return DefSubclassProc(hwnd, message, wp, lp);
  }
  if (message == WM_ENTERSIZEMOVE) {
    PendingDispatch dispatch;
    WithObserver([&] {
      if (g_window_changed_fn && g_window_changed_context) {
        dispatch.lifetime = g_observer_lifetime;
        g_window_changed_fn(g_window_changed_context, kEventGeometryEnterSizeMove, hwnd, dispatch);
      }
    });
    DispatchPending(dispatch);
    return DefSubclassProc(hwnd, message, wp, lp);
  }
  if (message == WM_EXITSIZEMOVE) {
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    PendingDispatch dispatch;
    WithObserver([&] {
      if (g_window_changed_fn && g_window_changed_context) {
        dispatch.lifetime = g_observer_lifetime;
        g_window_changed_fn(g_window_changed_context, kEventGeometryExitSizeMove, hwnd, dispatch);
      }
    });
    DispatchPending(dispatch);
    return result;
  }
  if (message == WM_WINDOWPOSCHANGED || message == WM_DPICHANGED) {
    const LRESULT result = DefSubclassProc(hwnd, message, wp, lp);
    PendingDispatch dispatch;
    WithObserver([&] {
      if (g_window_changed_fn && g_window_changed_context) {
        dispatch.lifetime = g_observer_lifetime;
        g_window_changed_fn(g_window_changed_context, EVENT_OBJECT_LOCATIONCHANGE, hwnd, dispatch);
      }
    });
    DispatchPending(dispatch);
    return result;
  }
  return DefSubclassProc(hwnd, message, wp, lp);
}

// Starts reporting geometry changes of `hwnd`. Only windows of the calling
// thread can be subclassed; the others are tracked for creation and closing
// only.
static void WatchWindowGeometry(HWND hwnd) {
  SetWindowSubclass(hwnd, WindowGeometryProc, reinterpret_cast<UINT_PTR>(&WindowGeometryProc), 0);
}

static void UnwatchWindowGeometry(HWND hwnd) {
  RemoveWindowSubclass(hwnd, WindowGeometryProc, reinterpret_cast<UINT_PTR>(&WindowGeometryProc));
}

static void CALLBACK WindowChangedEventProc(HWINEVENTHOOK hook,
                                            DWORD event,
                                            HWND hwnd,
                                            LONG id_object,
                                            LONG id_child,
                                            DWORD event_thread,
                                            DWORD event_time) {
  (void)hook;
  (void)event_thread;
  (void)event_time;

  // OBJID_WINDOW leaves out the caret and the cursor, which report showing
  // through the same event.
  if (id_object != OBJID_WINDOW || id_child != CHILDID_SELF || !hwnd) {
    return;
  }
  PendingDispatch dispatch;
  WithObserver([&] {
    if (g_window_changed_fn && g_window_changed_context) {
      dispatch.lifetime = g_observer_lifetime;
      g_window_changed_fn(g_window_changed_context, event, hwnd, dispatch);
    }
  });
  DispatchPending(dispatch);
}

using PFN_ShowWindow = BOOL(WINAPI*)(HWND, int);
using PFN_ShowWindowAsync = BOOL(WINAPI*)(HWND, int);

static PFN_ShowWindow g_original_show_window = nullptr;
static PFN_ShowWindowAsync g_original_show_window_async = nullptr;
static bool g_hooks_installed = false;

static bool IsShowCommand(int cmd) {
  switch (cmd) {
    case SW_SHOW:
    case SW_SHOWNORMAL:
    case SW_SHOWDEFAULT:
    case SW_SHOWMAXIMIZED:
    case SW_SHOWNOACTIVATE:
    case SW_RESTORE:
      return true;
    default:
      return false;
  }
}

// Intercept show/hide commands and invoke hooks if registered
// Returns true if hook handled the operation (skip original implementation)
static bool TryHandleWithHook(HWND hwnd, int cmd) {
  WindowId window_id = GetWindowIdFromHwnd(hwnd);
  if (window_id == IdAllocator::kInvalidId) {
    return false;
  }

  auto& manager = WindowManager::GetInstance();

  if (cmd == SW_HIDE && manager.HasWillHideHook()) {
    manager.HandleWillHide(window_id);
    return true;
  }

  if (IsShowCommand(cmd) && manager.HasWillShowHook()) {
    manager.HandleWillShow(window_id);
    return true;
  }

  return false;
}

static BOOL WINAPI HookedShowWindow(HWND hwnd, int nCmdShow) {
  if (TryHandleWithHook(hwnd, nCmdShow)) {
    return TRUE;
  }

  if (g_original_show_window) {
    return g_original_show_window(hwnd, nCmdShow);
  }

  auto p = reinterpret_cast<PFN_ShowWindow>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "ShowWindow"));
  return p ? p(hwnd, nCmdShow) : FALSE;
}

static BOOL WINAPI HookedShowWindowAsync(HWND hwnd, int nCmdShow) {
  if (TryHandleWithHook(hwnd, nCmdShow)) {
    return TRUE;
  }

  if (g_original_show_window_async) {
    return g_original_show_window_async(hwnd, nCmdShow);
  }

  auto p = reinterpret_cast<PFN_ShowWindowAsync>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "ShowWindowAsync"));
  return p ? p(hwnd, nCmdShow) : FALSE;
}

static bool CaseInsensitiveEquals(const char* a, const char* b) {
  if (!a || !b)
    return false;
  while (*a && *b) {
    char ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
    char cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
    if (ca != cb)
      return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

static void PatchIATInModule(HMODULE module,
                             FARPROC target,
                             FARPROC replacement,
                             const char* func_name) {
  if (!module)
    return;

  auto base = reinterpret_cast<BYTE*>(module);
  auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
  if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE)
    return;

  auto nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
  if (!nt || nt->Signature != IMAGE_NT_SIGNATURE)
    return;

  auto& import_dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (import_dir.VirtualAddress == 0)
    return;

  auto import_desc = reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(base + import_dir.VirtualAddress);
  for (; import_desc->Name != 0; ++import_desc) {
    auto dll_name = reinterpret_cast<const char*>(base + import_desc->Name);
    // Only hook USER32.dll to reduce risk
    if (!dll_name)
      continue;
    if (!(CaseInsensitiveEquals(dll_name, "user32.dll")))
      continue;

    auto orig_thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(base + import_desc->OriginalFirstThunk);
    auto thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(base + import_desc->FirstThunk);
    if (!orig_thunk || !thunk)
      continue;

    for (; orig_thunk->u1.AddressOfData != 0; ++orig_thunk, ++thunk) {
      if (IMAGE_SNAP_BY_ORDINAL(orig_thunk->u1.Ordinal)) {
        continue;  // Skip ordinals
      }
      auto import = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(base + orig_thunk->u1.AddressOfData);
      if (!import || !import->Name)
        continue;
      const char* name = reinterpret_cast<const char*>(import->Name);
      if (!CaseInsensitiveEquals(name, func_name))
        continue;

      // Change protection and write new function pointer
      DWORD old_protect;
      if (VirtualProtect(&thunk->u1.Function, sizeof(void*), PAGE_READWRITE, &old_protect)) {
        // Store original (first time only)
        (void)target;  // target kept for symmetry; not used here
        thunk->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
        VirtualProtect(&thunk->u1.Function, sizeof(void*), old_protect, &old_protect);
        FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, sizeof(void*));
      }
    }
  }
}

static void RestoreIATInModule(HMODULE module, FARPROC original, const char* func_name) {
  if (!module || !original)
    return;

  auto base = reinterpret_cast<BYTE*>(module);
  auto dos = reinterpret_cast<PIMAGE_DOS_HEADER>(base);
  if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE)
    return;

  auto nt = reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew);
  if (!nt || nt->Signature != IMAGE_NT_SIGNATURE)
    return;

  auto& import_dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (import_dir.VirtualAddress == 0)
    return;

  auto import_desc = reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(base + import_dir.VirtualAddress);
  for (; import_desc->Name != 0; ++import_desc) {
    auto dll_name = reinterpret_cast<const char*>(base + import_desc->Name);
    if (!dll_name)
      continue;
    if (!(CaseInsensitiveEquals(dll_name, "user32.dll")))
      continue;

    auto orig_thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(base + import_desc->OriginalFirstThunk);
    auto thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(base + import_desc->FirstThunk);
    if (!orig_thunk || !thunk)
      continue;

    for (; orig_thunk->u1.AddressOfData != 0; ++orig_thunk, ++thunk) {
      if (IMAGE_SNAP_BY_ORDINAL(orig_thunk->u1.Ordinal)) {
        continue;
      }
      auto import = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(base + orig_thunk->u1.AddressOfData);
      if (!import || !import->Name)
        continue;
      const char* name = reinterpret_cast<const char*>(import->Name);
      if (!CaseInsensitiveEquals(name, func_name))
        continue;

      DWORD old_protect;
      if (VirtualProtect(&thunk->u1.Function, sizeof(void*), PAGE_READWRITE, &old_protect)) {
        thunk->u1.Function = reinterpret_cast<ULONG_PTR>(original);
        VirtualProtect(&thunk->u1.Function, sizeof(void*), old_protect, &old_protect);
        FlushInstructionCache(GetCurrentProcess(), &thunk->u1.Function, sizeof(void*));
      }
    }
  }
}

static void ForEachProcessModule(std::function<void(HMODULE)> fn) {
  HMODULE modules[1024];
  DWORD bytes_needed = 0;
  if (!EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes_needed)) {
    // Fallback: at least patch main module
    fn(GetModuleHandle(nullptr));
    return;
  }
  size_t count = bytes_needed / sizeof(HMODULE);
  for (size_t i = 0; i < count; ++i) {
    fn(modules[i]);
  }
}

static void InstallHooks() {
  if (g_hooks_installed)
    return;

  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (!user32)
    user32 = LoadLibraryW(L"user32.dll");
  if (!user32)
    return;

  g_original_show_window = reinterpret_cast<PFN_ShowWindow>(GetProcAddress(user32, "ShowWindow"));
  g_original_show_window_async =
      reinterpret_cast<PFN_ShowWindowAsync>(GetProcAddress(user32, "ShowWindowAsync"));
  if (!g_original_show_window)
    return;

  ForEachProcessModule([](HMODULE m) {
    PatchIATInModule(m, reinterpret_cast<FARPROC>(g_original_show_window),
                     reinterpret_cast<FARPROC>(HookedShowWindow), "ShowWindow");
    if (g_original_show_window_async) {
      PatchIATInModule(m, reinterpret_cast<FARPROC>(g_original_show_window_async),
                       reinterpret_cast<FARPROC>(HookedShowWindowAsync), "ShowWindowAsync");
    }
  });

  g_hooks_installed = true;
}

static void UninstallHooks() {
  if (!g_hooks_installed)
    return;

  ForEachProcessModule([](HMODULE m) {
    if (g_original_show_window) {
      RestoreIATInModule(m, reinterpret_cast<FARPROC>(g_original_show_window), "ShowWindow");
    }
    if (g_original_show_window_async) {
      RestoreIATInModule(m, reinterpret_cast<FARPROC>(g_original_show_window_async),
                         "ShowWindowAsync");
    }
  });
  g_hooks_installed = false;
}

}  // namespace

// Private implementation to hide Windows-specific details
// Occlusion tracking for WindowOcclusionChangedEvent. Any window of any
// process can cover ours, so these hooks are system-wide. The callback only
// arms a short timer: the events come in bursts (a drag moves a window dozens
// of times a second) and out-of-context WinEvents arrive whenever this thread
// next reads a message, so the recomputation and the listeners run later from
// the timer, never inside someone else's message handling.
#ifndef EVENT_OBJECT_CLOAKED  // Windows 8 SDK constants, absent for older targets.
#define EVENT_OBJECT_CLOAKED 0x8017
#define EVENT_OBJECT_UNCLOAKED 0x8018
#endif
static HWINEVENTHOOK g_occlusion_hooks[5] = {};
static UINT_PTR g_occlusion_timer = 0;
constexpr UINT kOcclusionDelayMs = 100;

static bool AnyWindowInSizeMoveLocked() {
  for (const auto& entry : g_pending_geometry) {
    if (entry.second.in_size_move)
      return true;
  }
  return false;
}

static void RefreshOcclusionForWindows(const std::vector<HWND>& windows) {
  for (HWND hwnd : windows) {
    if (!IsWindow(hwnd))
      continue;
    Window window(hwnd);
    detail::WindowPropertyDispatch::RefreshOcclusion(window);
  }
}

static void CALLBACK OcclusionTimerProc(HWND, UINT, UINT_PTR timer, DWORD) {
  std::vector<HWND> windows;
  WithObserver([&] {
    KillTimer(nullptr, timer);
    g_occlusion_timer = 0;
    // Defer occlusion scans while any window is actively dragging/resizing;
    // WM_EXITSIZEMOVE schedules a fresh check once the interaction settles.
    if (AnyWindowInSizeMoveLocked())
      return;
    windows.reserve(g_window_snapshots.size());
    for (const auto& entry : g_window_snapshots)
      windows.push_back(entry.first);
  });
  RefreshOcclusionForWindows(windows);
}

static void ScheduleOcclusionRefreshLocked() {
  if (g_occlusion_hooks[0] && !g_occlusion_timer && !AnyWindowInSizeMoveLocked()) {
    g_occlusion_timer = SetTimer(nullptr, 0, kOcclusionDelayMs, OcclusionTimerProc);
  }
}

static void ScheduleOcclusionRefresh() {
  WithObserver([] { ScheduleOcclusionRefreshLocked(); });
}

static void CALLBACK
OcclusionEventProc(HWINEVENTHOOK, DWORD, HWND hwnd, LONG id_object, LONG id_child, DWORD, DWORD) {
  if (id_object != OBJID_WINDOW || id_child != CHILDID_SELF || !hwnd ||
      GetAncestor(hwnd, GA_ROOT) != hwnd)
    return;
  ScheduleOcclusionRefresh();
}

// Installs occlusion WinEvent hooks and returns the snapshot of tracked HWNDs
// whose initial occlusion state should be refreshed AFTER releasing all locks.
static std::vector<HWND> InstallOcclusionHooks() {
  if (g_occlusion_hooks[0])
    return {};
  // Never hook EVENT_OBJECT_LOCATIONCHANGE system-wide: Windows fires it on
  // every cursor move (OBJID_CURSOR) and every desktop window move, flooding
  // the UI thread during interactive drag-resizing. EVENT_SYSTEM_MOVESIZEEND
  // covers interactive moves/resizes of other processes' windows once they
  // finish, and our own windows' programmatic moves/resizes call
  // ScheduleOcclusionRefreshLocked() from OnWindowChanged.
  const DWORD ranges[5][2] = {
      {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
      {EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND},
      {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
      {EVENT_OBJECT_SHOW, EVENT_OBJECT_REORDER},       // Show, hide, reorder.
      {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},  // Virtual desktop switches.
  };
  for (int i = 0; i < 5; ++i)
    g_occlusion_hooks[i] = SetWinEventHook(ranges[i][0], ranges[i][1], nullptr, OcclusionEventProc,
                                           0, 0, WINEVENT_OUTOFCONTEXT);
  std::vector<HWND> windows;
  WithObserver([&] {
    windows.reserve(g_window_snapshots.size());
    for (const auto& entry : g_window_snapshots)
      windows.push_back(entry.first);
  });
  return windows;
}

static void RemoveOcclusionHooks() {
  for (auto& hook : g_occlusion_hooks) {
    if (hook)
      UnhookWinEvent(hook);
    hook = nullptr;
  }
  if (g_occlusion_timer)
    KillTimer(nullptr, g_occlusion_timer);
  g_occlusion_timer = 0;
}

class WindowManager::Impl {
 public:
  Impl(WindowManager* manager)
      : manager_(manager), lifetime_(std::make_shared<std::atomic<bool>>(true)) {}
  ~Impl() {
    // The marshaled teardown may still be on its way, and must not reach us then.
    lifetime_->store(false);
    StopEventListening();
  }

  // Everything the WinEvent hooks and the geometry subclass do has to happen on
  // the thread that owns this process's windows: out-of-context WinEvents are
  // queued to the installing thread and only delivered while that thread reads
  // messages, and Win32 refuses to subclass another thread's window. That thread
  // is not necessarily the caller's — a Flutter app with the default thread
  // policy first touches this from its UI isolate — so the work is marshaled
  // instead of depending on which thread happened to call the API first.
  void StartEventListening() {
    std::function<void()> install_inline;
    {
      std::lock_guard<std::mutex> lock(lifecycle_mutex_);
      if (started_) {
        return;
      }
      started_ = true;
      // Queued work runs later, possibly after a stop or another start. The
      // generation tells it whether its own transition is still the current one.
      const uint64_t generation = ++generation_;

      auto lifetime = lifetime_;
      auto install = [this, lifetime, generation] {
        if (!lifetime->load()) {
          return;
        }
        std::vector<HWND> occlusion_windows;
        {
          std::lock_guard<std::mutex> lock(lifecycle_mutex_);
          if (generation != generation_ || !started_) {
            return;
          }
          occlusion_windows = InstallObservation(lifetime);
        }
        RefreshOcclusionForWindows(occlusion_windows);
      };
      const DWORD ui_thread = detail::FindUiThreadId();
      observation_thread_ = ui_thread;
      if (ui_thread && ui_thread != GetCurrentThreadId() &&
          detail::PostToThread(ui_thread, install)) {
        return;
      }
      // Already on the UI thread, or the process has no window of its own yet: do
      // it here, which is what this did before the marshaling existed. It runs
      // after the lock is released: it takes the lock itself.
      observation_thread_ = GetCurrentThreadId();
      install_inline = std::move(install);
    }
    install_inline();
  }

  void StopEventListening() {
    std::function<void()> remove_inline;
    {
      std::lock_guard<std::mutex> lock(lifecycle_mutex_);
      if (!started_) {
        return;
      }
      started_ = false;
      const uint64_t generation = ++generation_;
      const DWORD thread = observation_thread_;
      observation_thread_ = 0;

      auto lifetime = lifetime_;
      auto remove = [this, lifetime, generation] {
        if (!lifetime->load()) {
          // The manager is gone: only the hooks are left to unhook, and no start
          // can follow, so this teardown is never stale.
          RemoveObservation();
          return;
        }
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (generation != generation_ || started_) {
          return;
        }
        RemoveObservation();
      };
      if (thread && thread != GetCurrentThreadId() && detail::PostToThread(thread, remove)) {
        return;
      }
      remove_inline = std::move(remove);
    }
    remove_inline();
  }

  void SetOcclusionTrackingEnabled(bool enabled) {
    DWORD thread = 0;
    uint64_t generation = 0;
    bool already_started = false;
    {
      std::lock_guard<std::mutex> lock(lifecycle_mutex_);
      if (occlusion_enabled_ == enabled) {
        return;
      }
      occlusion_enabled_ = enabled;
      already_started = started_;
      thread = observation_thread_;
      generation = generation_;
    }
    if (!already_started || thread == 0) {
      return;
    }
    auto lifetime = lifetime_;
    auto update = [this, lifetime, generation, enabled] {
      if (!lifetime->load()) {
        return;
      }
      {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (!started_ || generation_ != generation || occlusion_enabled_ != enabled) {
          return;
        }
      }
      if (enabled) {
        RefreshOcclusionForWindows(InstallOcclusionHooks());
      } else {
        RemoveOcclusionHooks();
      }
    };
    if (thread == GetCurrentThreadId()) {
      update();
    } else {
      detail::PostToThread(thread, std::move(update));
    }
  }

 private:
  // Runs on the UI thread with lifecycle_mutex_ held. Returns any tracked
  // windows whose occlusion should be refreshed once all locks are released.
  std::vector<HWND> InstallObservation(const std::shared_ptr<std::atomic<bool>>& lifetime) {
    // The callbacks are read under the observer lock, so claim the observation and
    // install them there: NotifyWindowFullScreenChanged() may arrive from any thread.
    {
      std::lock_guard<std::mutex> lock(g_observer_mutex);
      if (g_observer_lifetime && g_observer_lifetime->load()) {
        return {};  // Already installed (a start queued twice, or after a failed stop).
      }
      g_observer_lifetime = lifetime;
      g_foreground_changed_context = this;
      g_foreground_changed_fn = [](void* impl, HWND hwnd, PendingDispatch& out) {
        static_cast<Impl*>(impl)->OnForegroundChangedLocked(hwnd, out);
      };
      g_window_changed_context = this;
      g_window_changed_fn = [](void* impl, DWORD event, HWND hwnd, PendingDispatch& out) {
        static_cast<Impl*>(impl)->OnWindowChangedLocked(event, hwnd, out);
      };
      g_full_screen_changed_context = this;
      g_full_screen_changed_fn = [](void* impl, HWND hwnd, bool is_full_screen,
                                    PendingDispatch& out) {
        static_cast<Impl*>(impl)->OnWindowEventLocked(
            hwnd, is_full_screen ? "entered_full_screen" : "exited_full_screen", out);
      };
    }

    if (!g_foreground_hook) {
      g_foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                          ForegroundEventProc, 0, 0, WINEVENT_OUTOFCONTEXT);
      if (!g_foreground_hook) {
        NATIVEAPI_LOG_WARN("WindowManager",
                           "SetWinEventHook(foreground) failed, error=" << GetLastError());
      }
    }

    // Unlike the foreground hook this only concerns our own windows, so it is
    // scoped to this process and costs nothing while other applications work.
    // Showing and destroying are rare, unlike location changes (see above).
    if (!g_lifetime_hook) {
      // EVENT_OBJECT_DESTROY and EVENT_OBJECT_SHOW are adjacent
      g_lifetime_hook =
          SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_SHOW, nullptr, WindowChangedEventProc,
                          GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
      if (!g_lifetime_hook) {
        NATIVEAPI_LOG_WARN("WindowManager",
                           "SetWinEventHook(lifetime) failed, error=" << GetLastError());
      }
    }

    // lifecycle_mutex_ is already held by StartEventListening's install closure.
    const bool enable_occlusion = occlusion_enabled_;

    // Seed the tracked window and existing reportable windows.
    HWND foreground = GetForegroundWindow();
    HWND focused = IsOwnProcessWindow(foreground) ? foreground : nullptr;

    struct ExistingWindow {
      HWND hwnd;
      WindowSnapshot snapshot;
      bool visible;
      WindowId window_id;
    };
    std::vector<ExistingWindow> existing;
    EnumWindows(
        [](HWND hwnd, LPARAM data) -> BOOL {
          if (IsOwnProcessWindow(hwnd) && IsReportableWindow(hwnd)) {
            auto* list = reinterpret_cast<std::vector<ExistingWindow>*>(data);
            const bool visible = IsWindowVisible(hwnd) != FALSE;
            WindowId id = visible ? GetWindowIdFromHwnd(hwnd) : IdAllocator::kInvalidId;
            list->push_back({hwnd, TakeSnapshot(hwnd), visible, id});
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&existing));

    {
      std::lock_guard<std::mutex> lock(g_observer_mutex);
      g_focused_hwnd = focused;
      for (const auto& entry : existing) {
        g_window_snapshots[entry.hwnd] = entry.snapshot;
        WatchWindowGeometry(entry.hwnd);
        if (entry.visible && entry.window_id != IdAllocator::kInvalidId) {
          g_shown_windows[entry.hwnd] = entry.window_id;
        }
      }
    }

    if (enable_occlusion) {
      return InstallOcclusionHooks();
    }
    return {};
  }

  // Runs on the thread that installed the hooks; only touches this file's state,
  // so a teardown queued before the destructor can still finish the job.
  static void RemoveObservation() {
    std::vector<HWND> tracked;
    {
      // Detach the callbacks and clear tracked maps first under g_observer_mutex.
      std::lock_guard<std::mutex> lock(g_observer_mutex);
      g_observer_lifetime.reset();
      g_foreground_changed_fn = nullptr;
      g_foreground_changed_context = nullptr;
      g_window_changed_fn = nullptr;
      g_window_changed_context = nullptr;
      g_full_screen_changed_fn = nullptr;
      g_full_screen_changed_context = nullptr;
      g_focused_hwnd = nullptr;
      tracked.reserve(g_window_snapshots.size());
      for (const auto& [hwnd, snapshot] : g_window_snapshots) {
        tracked.push_back(hwnd);
      }
      g_window_snapshots.clear();
      g_pending_geometry.clear();
      g_shown_windows.clear();
    }
    RemoveOcclusionHooks();
    if (g_foreground_hook) {
      UnhookWinEvent(g_foreground_hook);
      g_foreground_hook = nullptr;
    }
    if (g_lifetime_hook) {
      UnhookWinEvent(g_lifetime_hook);
      g_lifetime_hook = nullptr;
    }
    for (HWND hwnd : tracked) {
      if (IsWindow(hwnd)) {
        KillTimer(hwnd, GeometryTimerId());
        UnwatchWindowGeometry(hwnd);
      }
    }
  }

  static void RefreshTrackedSnapshots() {
    WithObserver([] {
      for (auto& [hwnd, snapshot] : g_window_snapshots) {
        if (IsWindow(hwnd)) {
          snapshot = TakeSnapshot(hwnd);
        }
      }
    });
  }

  static void ClearPendingGeometryTimers() {
    WithObserver([] {
      for (auto& [hwnd, pending] : g_pending_geometry) {
        if (pending.timer_armed && IsWindow(hwnd)) {
          KillTimer(hwnd, GeometryTimerId());
        }
      }
      g_pending_geometry.clear();
    });
  }

 public:
  static WindowSnapshot TakeSnapshot(HWND hwnd) {
    WindowSnapshot snapshot = {};
    snapshot.minimized = IsIconic(hwnd) != FALSE;
    snapshot.maximized = IsZoomed(hwnd) != FALSE;
    GetWindowRect(hwnd, &snapshot.rect);
    snapshot.scale_factor = GetScaleFactorForWindow(hwnd);
    return snapshot;
  }

  static Size LogicalSizeFromSnapshot(const WindowSnapshot& snapshot) {
    const double scale = snapshot.scale_factor > 0.0 ? snapshot.scale_factor : 1.0;
    return {
        static_cast<double>(snapshot.rect.right - snapshot.rect.left) / scale,
        static_cast<double>(snapshot.rect.bottom - snapshot.rect.top) / scale,
    };
  }

  static Point LogicalPositionFromSnapshot(const WindowSnapshot& snapshot) {
    return PhysicalToLogicalPoint({snapshot.rect.left, snapshot.rect.top});
  }

  void QueueGeometryFromSnapshotLocked(HWND hwnd,
                                       const WindowSnapshot& snapshot,
                                       bool moved,
                                       bool resized,
                                       PendingDispatch& out) {
    if (!moved && !resized) {
      return;
    }
    const WindowId window_id = GetWindowIdFromHwnd(hwnd);
    if (window_id == IdAllocator::kInvalidId) {
      return;
    }
    out.manager = manager_;
    out.dispatch_fn = &DispatchOneEvent;
    if (moved) {
      out.events.push_back(
          std::make_unique<WindowMovedEvent>(window_id, LogicalPositionFromSnapshot(snapshot)));
    }
    if (resized) {
      out.events.push_back(
          std::make_unique<WindowResizedEvent>(window_id, LogicalSizeFromSnapshot(snapshot)));
    }
  }

  void FlushPendingGeometryLocked(HWND hwnd, PendingDispatch& out) {
    auto pit = g_pending_geometry.find(hwnd);
    if (pit == g_pending_geometry.end()) {
      return;
    }
    PendingGeometry& pending = pit->second;
    if (pending.timer_armed) {
      KillTimer(hwnd, GeometryTimerId());
      pending.timer_armed = false;
    }
    const bool moved = pending.moved;
    const bool resized = pending.resized;
    const WindowSnapshot snapshot = pending.snapshot;
    pending.moved = false;
    pending.resized = false;
    if (moved || resized) {
      pending.last_emit_tick = GetTickCount64();
      QueueGeometryFromSnapshotLocked(hwnd, snapshot, moved, resized, out);
    }
  }

  // Compare a window with its last snapshot and queue what changed.
  // Called with g_observer_mutex held; never emits synchronously.
  void OnWindowChangedLocked(DWORD event, HWND hwnd, PendingDispatch& out) {
    if (event == kEventGeometryEnterSizeMove) {
      g_pending_geometry[hwnd].in_size_move = true;
      return;
    }
    if (event == kEventGeometryExitSizeMove) {
      auto pit = g_pending_geometry.find(hwnd);
      if (pit != g_pending_geometry.end()) {
        pit->second.in_size_move = false;
      }
      FlushPendingGeometryLocked(hwnd, out);
      ScheduleOcclusionRefreshLocked();
      return;
    }
    if (event == kEventGeometryFlushTimer) {
      auto pit = g_pending_geometry.find(hwnd);
      if (pit != g_pending_geometry.end()) {
        pit->second.timer_armed = false;
      }
      FlushPendingGeometryLocked(hwnd, out);
      return;
    }
    if (event == EVENT_OBJECT_DESTROY) {
      auto pit = g_pending_geometry.find(hwnd);
      if (pit != g_pending_geometry.end()) {
        if (pit->second.timer_armed && IsWindow(hwnd)) {
          KillTimer(hwnd, GeometryTimerId());
        }
        g_pending_geometry.erase(pit);
      }
      g_window_snapshots.erase(hwnd);
      auto shown = g_shown_windows.find(hwnd);
      if (shown != g_shown_windows.end()) {
        const WindowId window_id = shown->second;
        g_shown_windows.erase(shown);
        out.manager = manager_;
        out.dispatch_fn = &DispatchOneEvent;
        out.events.push_back(std::make_unique<WindowClosedEvent>(window_id));
      }
      return;
    }
    if (!IsReportableWindow(hwnd)) {
      return;
    }

    if (IsWindowVisible(hwnd) && g_shown_windows.find(hwnd) == g_shown_windows.end()) {
      WindowId window_id = GetWindowIdFromHwnd(hwnd);
      if (window_id != IdAllocator::kInvalidId) {
        g_shown_windows[hwnd] = window_id;
        out.manager = manager_;
        out.dispatch_fn = &DispatchOneEvent;
        out.events.push_back(std::make_unique<WindowCreatedEvent>(window_id));
      }
    }

    const WindowSnapshot current = TakeSnapshot(hwnd);
    auto it = g_window_snapshots.find(hwnd);
    if (it == g_window_snapshots.end()) {
      // First sight (a window being shown): record snapshot and install geometry
      // subclass BEFORE releasing g_observer_mutex and emitting WindowCreatedEvent.
      g_window_snapshots[hwnd] = current;
      WatchWindowGeometry(hwnd);
      return;
    }
    if (event != EVENT_OBJECT_LOCATIONCHANGE) {
      return;
    }

    const WindowSnapshot previous = it->second;
    if (current.minimized) {
      // A minimized window is parked off screen (-32000) and no longer reports
      // as maximized. Keep the rest of the snapshot, so that restoring it to
      // where it was is neither a move, a resize nor a second "maximized".
      auto pit = g_pending_geometry.find(hwnd);
      if (pit != g_pending_geometry.end()) {
        if (pit->second.timer_armed) {
          KillTimer(hwnd, GeometryTimerId());
          pit->second.timer_armed = false;
        }
        pit->second.moved = false;
        pit->second.resized = false;
      }
      it->second.minimized = true;
      if (!previous.minimized) {
        OnWindowEventLocked(hwnd, "minimized", out);
      }
      return;
    }
    it->second = current;

    if (previous.minimized) {
      OnWindowEventLocked(hwnd, "restored", out);
    }
    if (std::abs(current.scale_factor - previous.scale_factor) > 1e-6) {
      OnWindowEventLocked(hwnd, "scale_factor_changed", out);
    }
    if (current.maximized != previous.maximized) {
      OnWindowEventLocked(hwnd, current.maximized ? "maximized" : "restored", out);
    }
    const bool moved =
        current.rect.left != previous.rect.left || current.rect.top != previous.rect.top;
    const bool resized =
        current.rect.right - current.rect.left != previous.rect.right - previous.rect.left ||
        current.rect.bottom - current.rect.top != previous.rect.bottom - previous.rect.top;
    if (!moved && !resized) {
      return;
    }

    PendingGeometry& pending = g_pending_geometry[hwnd];
    if (!pending.in_size_move) {
      ScheduleOcclusionRefreshLocked();
    }
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG elapsed = now - pending.last_emit_tick;
    if (!pending.in_size_move && !pending.timer_armed && elapsed >= kGeometryCoalesceMs) {
      pending.last_emit_tick = now;
      QueueGeometryFromSnapshotLocked(hwnd, current, moved, resized, out);
      return;
    }

    pending.moved |= moved;
    pending.resized |= resized;
    pending.snapshot = current;
    if (!pending.timer_armed) {
      const UINT delay =
          pending.in_size_move
              ? kGeometryCoalesceMs
              : (elapsed >= kGeometryCoalesceMs ? kGeometryCoalesceMs
                                                : static_cast<UINT>(kGeometryCoalesceMs - elapsed));
      if (SetTimer(hwnd, GeometryTimerId(), delay > 0 ? delay : 1, nullptr) != 0) {
        pending.timer_armed = true;
      } else {
        FlushPendingGeometryLocked(hwnd, out);
      }
    }
  }

  // Translate a foreground change into blurred/focused events. Only windows of
  // this process are reported: focus moving to another application blurs the
  // window we were tracking and focuses nothing.
  void OnForegroundChangedLocked(HWND hwnd, PendingDispatch& out) {
    if (hwnd == g_focused_hwnd) {
      return;
    }

    HWND previous = g_focused_hwnd;
    g_focused_hwnd = IsOwnProcessWindow(hwnd) ? hwnd : nullptr;

    if (previous && IsWindow(previous)) {
      OnWindowEventLocked(previous, "blurred", out);
    }
    if (g_focused_hwnd) {
      OnWindowEventLocked(g_focused_hwnd, "focused", out);
    }
  }

  void OnWindowEventLocked(HWND hwnd, const std::string& event_type, PendingDispatch& out) {
    // Get window ID, first trying custom property, then creating Window if needed
    WindowId window_id = GetWindowIdFromHwnd(hwnd);
    if (window_id == IdAllocator::kInvalidId) {
      return;
    }

    out.manager = manager_;
    out.dispatch_fn = &DispatchOneEvent;
    if (event_type == "focused") {
      out.events.push_back(std::make_unique<WindowFocusedEvent>(window_id));
    } else if (event_type == "blurred") {
      out.events.push_back(std::make_unique<WindowBlurredEvent>(window_id));
    } else if (event_type == "minimized") {
      out.events.push_back(std::make_unique<WindowMinimizedEvent>(window_id));
    } else if (event_type == "restored") {
      out.events.push_back(std::make_unique<WindowRestoredEvent>(window_id));
    } else if (event_type == "maximized") {
      out.events.push_back(std::make_unique<WindowMaximizedEvent>(window_id));
    } else if (event_type == "entered_full_screen") {
      out.events.push_back(std::make_unique<WindowEnteredFullScreenEvent>(window_id));
    } else if (event_type == "exited_full_screen") {
      out.events.push_back(std::make_unique<WindowExitedFullScreenEvent>(window_id));
    } else if (event_type == "scale_factor_changed") {
      out.events.push_back(
          std::make_unique<WindowScaleFactorChangedEvent>(window_id, GetScaleFactorForWindow(hwnd)));
    }
  }

 private:
  WindowManager* manager_;
  // Shared with the marshaled install, so a start that arrives after the manager
  // is gone does nothing instead of reaching freed memory.
  std::shared_ptr<std::atomic<bool>> lifetime_;
  std::mutex lifecycle_mutex_;
  bool started_ = false;
  bool occlusion_enabled_ = false;
  // Bumped by every start and stop, so a queued transition can tell that its own
  // is no longer the current one.
  uint64_t generation_ = 0;
  // The thread the hooks were installed on; 0 while stopped.
  DWORD observation_thread_ = 0;
  // Optional pre-show/hide hooks
  // Held by shared_ptr so HandleWillShow/Hide can keep a hook alive while it
  // replaces or clears itself, without copying it.
  std::shared_ptr<WindowManager::WindowWillShowHook> will_show_hook_;
  std::shared_ptr<WindowManager::WindowWillHideHook> will_hide_hook_;

  static void DispatchOneEvent(WindowManager* manager, const WindowEvent& event) {
    manager->DispatchWindowEvent(event);
  }

  friend class WindowManager;
};

WindowManager::WindowManager() : pimpl_(std::make_unique<Impl>(this)) {}

WindowManager::~WindowManager() {
  ShutdownEmitter();
  g_has_window_listeners.store(false, std::memory_order_relaxed);
  pimpl_->StopEventListening();
}

namespace {

struct WindowIdSearch {
  WindowId id;
  HWND found;
};

// Finds this process's top-level window carrying an ID, visible or not.
BOOL CALLBACK FindWindowWithId(HWND hwnd, LPARAM data) {
  auto* search = reinterpret_cast<WindowIdSearch*>(data);
  if (!IsOwnProcessWindow(hwnd)) {
    return TRUE;
  }
  HANDLE prop_handle = GetPropW(hwnd, kWindowIdProperty);
  if (prop_handle && static_cast<WindowId>(reinterpret_cast<uintptr_t>(prop_handle)) == search->id) {
    search->found = hwnd;
    return FALSE;
  }
  return TRUE;
}

}  // namespace

std::shared_ptr<Window> WindowManager::Get(WindowId id) {
  // First try to get from registry
  auto window = WindowRegistry::GetInstance().Get(id);
  if (window) {
    return window;
  }

  // Not registered yet: the window may still exist, hidden or untitled (which
  // GetAll() skips), so look for the ID on this process's windows directly.
  WindowIdSearch search = {id, nullptr};
  EnumWindows(FindWindowWithId, reinterpret_cast<LPARAM>(&search));
  if (search.found) {
    GetWindowIdFromHwnd(search.found);
  }
  return WindowRegistry::GetInstance().Get(id);
}

// Queries a same-process window's title length without blocking indefinitely
// when the window belongs to another thread that is not pumping messages
// (e.g. a WinRT MediaPlayer SMTC helper window owned by a blocked worker
// thread). Calling GetWindowTextLengthW across threads in the same process
// dispatches WM_GETTEXTLENGTH via synchronous SendMessageW and can deadlock.
static int TryGetWindowTextLength(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) {
    return 0;
  }
  if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId()) {
    return GetWindowTextLengthW(hwnd);
  }
  DWORD_PTR length = 0;
  if (!SendMessageTimeoutW(hwnd, WM_GETTEXTLENGTH, 0, 0,
                           SMTO_ABORTIFHUNG | SMTO_NORMAL, 50, &length)) {
    return 0;
  }
  return static_cast<int>(length);
}

// Callback for EnumWindows to collect all top-level windows
static BOOL CALLBACK EnumWindowsCallback(HWND hwnd, LPARAM lParam) {
  auto* windows = reinterpret_cast<std::vector<HWND>*>(lParam);

  // Only include this process's visible windows that have a title (filters out
  // helper/background windows and every other application's windows).
  if (IsOwnProcessWindow(hwnd) && IsWindowVisible(hwnd)) {
    int length = TryGetWindowTextLength(hwnd);
    if (length > 0) {
      // Check if it's a normal window (not tool window, etc.)
      LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
      if (!(exStyle & WS_EX_TOOLWINDOW)) {
        windows->push_back(hwnd);
      }
    }
  }

  return TRUE;  // Continue enumeration
}

std::vector<std::shared_ptr<Window>> WindowManager::GetAll() {
  std::vector<HWND> hwnds;

  // Enumerate all top-level windows
  EnumWindows(EnumWindowsCallback, reinterpret_cast<LPARAM>(&hwnds));

  std::vector<std::shared_ptr<Window>> windows;
  windows.reserve(hwnds.size());

  for (HWND hwnd : hwnds) {
    // Get window ID from HWND, creating Window object if needed
    WindowId window_id = GetWindowIdFromHwnd(hwnd);

    if (window_id != IdAllocator::kInvalidId) {
      // Try to get existing window from registry
      auto window = WindowRegistry::GetInstance().Get(window_id);
      if (window) {
        windows.push_back(window);
      }
    }
  }

  return windows;
}

namespace {

struct CurrentWindowCandidates {
  HWND first_visible = nullptr;
  HWND first_hidden = nullptr;
};

// A top-level window of this process that GetCurrent() can fall back to when no
// window of this process is active: an application window already known to the
// library, or a normal titled top-level window (including one that is created
// hidden and shown after its first frame, as a Flutter runner's is).
BOOL CALLBACK FindCurrentWindowCandidates(HWND hwnd, LPARAM data) {
  if (!IsOwnProcessWindow(hwnd) || !IsWindow(hwnd) || GetAncestor(hwnd, GA_ROOT) != hwnd) {
    return TRUE;
  }
  if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) {
    return TRUE;
  }
  const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
  if (ex_style & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) {
    return TRUE;
  }
  auto* candidates = reinterpret_cast<CurrentWindowCandidates*>(data);
  const bool visible = IsWindowVisible(hwnd) != FALSE;
  if (!visible && (candidates->first_visible || candidates->first_hidden)) {
    return TRUE;
  }
  if (!GetPropW(hwnd, kWindowIdProperty) && TryGetWindowTextLength(hwnd) <= 0) {
    return TRUE;
  }
  if (visible) {
    if (!candidates->first_visible) {
      candidates->first_visible = hwnd;
    }
  } else if (!candidates->first_hidden) {
    candidates->first_hidden = hwnd;
  }
  return TRUE;
}

}  // namespace

std::shared_ptr<Window> WindowManager::GetCurrent() {
  HWND hwnd = GetActiveWindow();
  if (!IsOwnProcessWindow(hwnd)) {
    HWND foreground = GetForegroundWindow();
    if (foreground) {
      foreground = GetAncestor(foreground, GA_ROOT);
    }
    hwnd = IsOwnProcessWindow(foreground) ? foreground : nullptr;
  }
  if (!hwnd) {
    HWND tracked_focused = nullptr;
    {
      std::lock_guard<std::mutex> lock(g_observer_mutex);
      tracked_focused = g_focused_hwnd;
    }
    if (tracked_focused && IsWindow(tracked_focused) && IsOwnProcessWindow(tracked_focused)) {
      hwnd = tracked_focused;
    }
  }
  if (!hwnd) {
    CurrentWindowCandidates candidates;
    EnumWindows(FindCurrentWindowCandidates, reinterpret_cast<LPARAM>(&candidates));
    hwnd = candidates.first_visible ? candidates.first_visible : candidates.first_hidden;
  }
  if (hwnd) {
    WindowId window_id = GetWindowIdFromHwnd(hwnd);
    if (window_id != IdAllocator::kInvalidId) {
      return Get(window_id);
    }
  }
  return nullptr;
}

namespace {

// Library positions are logical pixels in the screen space that
// screen_layout_windows.h lays out.
POINT LogicalToPhysicalScreenPoint(Point point) {
  return LogicalToPhysicalPoint(point);
}

// Whether `hwnd`, a top-level window, visibly covers `point`. Used below the
// window excluded from a hit test, where the system's own hit test cannot look.
bool CoversPoint(HWND hwnd, POINT point) {
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
    return false;
  }
  // Cheap local-kernel bounding check before layered-window queries or
  // cross-process DwmGetWindowAttribute IPC calls. On Windows 10+,
  // DWMWA_EXTENDED_FRAME_BOUNDS is always contained within GetWindowRect().
  RECT window_rect;
  if (!GetWindowRect(hwnd, &window_rect) || !PtInRect(&window_rect, point)) {
    return false;
  }
  LONG ex_style = GetWindowLongW(hwnd, GWL_EXSTYLE);
  if (ex_style & WS_EX_LAYERED) {
    if (ex_style & WS_EX_TRANSPARENT) {
      return false;  // Click-through overlay.
    }
    BYTE alpha = 255;
    DWORD flags = 0;
    if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) &&
        alpha == 0) {
      return false;  // Fully transparent.
    }
  }
  BOOL cloaked = FALSE;
  if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
      cloaked) {
    return false;  // On another virtual desktop, or a suspended UWP frame.
  }
  // The extended frame excludes the invisible resize borders that
  // GetWindowRect() includes on Windows 10 and later.
  RECT rect;
  if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) {
    return PtInRect(&rect, point) != FALSE;
  }
  return true;
}

}  // namespace

std::shared_ptr<Window> WindowManager::GetWindowAtPoint(Point point, WindowId excluded_window_id) {
  HWND excluded = nullptr;
  if (excluded_window_id != 0) {
    if (auto window = Get(excluded_window_id)) {
      excluded = static_cast<HWND>(window->GetNativeObject());
    }
  }
  const POINT physical = LogicalToPhysicalScreenPoint(point);

  // Ask the system first: WindowFromPoint() is the window a click would reach,
  // so it looks through click-through overlays (layered windows with
  // transparent pixels, like game or capture overlays) that cover the screen.
  HWND found = WindowFromPoint(physical);
  if (found) {
    found = GetAncestor(found, GA_ROOT);
  }
  if (found && found == excluded) {
    // The excluded window, typically the one being dragged, is right under the
    // point. Walk down the stack beneath it instead.
    found = nullptr;
    for (HWND below = GetWindow(excluded, GW_HWNDNEXT); below;
         below = GetWindow(below, GW_HWNDNEXT)) {
      if (CoversPoint(below, physical)) {
        found = below;
        break;
      }
    }
  }
  // Another application's window on top means the point is covered.
  if (!found || !IsOwnProcessWindow(found)) {
    return nullptr;
  }
  WindowId window_id = GetWindowIdFromHwnd(found);
  if (window_id == IdAllocator::kInvalidId) {
    return nullptr;
  }
  return Get(window_id);
}

void WindowManager::SetWillShowHook(std::optional<WindowWillShowHook> hook) {
  pimpl_->will_show_hook_ =
      hook && *hook ? std::make_shared<WindowWillShowHook>(std::move(*hook)) : nullptr;

  bool has_any_hook = pimpl_->will_show_hook_ || pimpl_->will_hide_hook_;
  has_any_hook ? InstallHooks() : UninstallHooks();
}

void WindowManager::SetWillHideHook(std::optional<WindowWillHideHook> hook) {
  pimpl_->will_hide_hook_ =
      hook && *hook ? std::make_shared<WindowWillHideHook>(std::move(*hook)) : nullptr;

  bool has_any_hook = pimpl_->will_show_hook_ || pimpl_->will_hide_hook_;
  has_any_hook ? InstallHooks() : UninstallHooks();
}

bool WindowManager::HasWillShowHook() const {
  return pimpl_->will_show_hook_ != nullptr;
}

bool WindowManager::HasWillHideHook() const {
  return pimpl_->will_hide_hook_ != nullptr;
}

void WindowManager::HandleWillShow(WindowId id) {
  // The hook may replace or clear itself. Keep this invocation alive.
  auto hook = pimpl_->will_show_hook_;
  if (hook) {
    (*hook)(id);
  }
}

void WindowManager::HandleWillHide(WindowId id) {
  // The hook may replace or clear itself. Keep this invocation alive.
  auto hook = pimpl_->will_hide_hook_;
  if (hook) {
    (*hook)(id);
  }
}

bool WindowManager::CallOriginalShow(WindowId id) {
  auto window = Get(id);
  if (!window) {
    return false;
  }
  void* native = window->GetNativeObject();
  if (!native) {
    return false;
  }
  HWND hwnd = static_cast<HWND>(native);
  // On Windows, call the original ShowWindow through the function pointer
  if (g_original_show_window) {
    return g_original_show_window(hwnd, SW_SHOW) != FALSE;
  }
  return false;
}

bool WindowManager::CallOriginalHide(WindowId id) {
  auto window = Get(id);
  if (!window) {
    return false;
  }
  void* native = window->GetNativeObject();
  if (!native) {
    return false;
  }
  HWND hwnd = static_cast<HWND>(native);
  // On Windows, call the original ShowWindow through the function pointer
  if (g_original_show_window) {
    return g_original_show_window(hwnd, SW_HIDE) != FALSE;
  }
  return false;
}

void WindowManager::StartEventListening() {
  g_has_window_listeners.store(true, std::memory_order_relaxed);
  pimpl_->SetOcclusionTrackingEnabled(true);
  pimpl_->StartEventListening();
  Impl::RefreshTrackedSnapshots();
}

void WindowManager::StopEventListening() {
  g_has_window_listeners.store(false, std::memory_order_relaxed);
  Impl::ClearPendingGeometryTimers();
  pimpl_->SetOcclusionTrackingEnabled(false);
  pimpl_->StopEventListening();
}

void WindowManager::DispatchWindowEvent(const WindowEvent& event) {
  detail::EmitObservedWindowEvent(event);
  Emit(event);
}

}  // namespace nativeapi
