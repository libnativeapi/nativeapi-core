#include "window_message_dispatcher.h"
#include <commctrl.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <iterator>
#include <mutex>
#include <vector>
#include "../../foundation/log.h"
#include "dpi_utils_windows.h"
#include "ui_thread_windows.h"
#include "window_identity_windows.h"

namespace nativeapi {

namespace {

UINT_PTR DispatcherSubclassId() {
  static int tag = 0;
  return reinterpret_cast<UINT_PTR>(&tag);
}

template <typename EntryPtr>
void EraseByIdSortedAscending(std::vector<EntryPtr>& entries, int id) {
  auto it = std::lower_bound(entries.begin(), entries.end(), id,
                             [](const EntryPtr& entry, int target_id) {
                               return entry->id < target_id;
                             });
  if (it != entries.end() && (*it)->id == id) {
    entries.erase(it);
  }
}

}  // namespace

WindowMessageDispatcher& WindowMessageDispatcher::GetInstance() {
  // Use heap allocation to avoid static destruction order issues
  // The instance is never destroyed to ensure it remains valid during
  // the entire program lifetime, including during static destruction
  static auto* instance = new WindowMessageDispatcher();
  return *instance;
}

WindowMessageDispatcher::~WindowMessageDispatcher() {
  std::unordered_map<HWND, std::shared_ptr<WindowState>> states;
  std::unordered_map<int, std::shared_ptr<HandlerEntry>> handlers;
  std::vector<std::shared_ptr<HandlerEntry>> globals;
  HWND host = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    host = host_window_;
    host_window_ = nullptr;
    states.swap(window_states_);
    handlers.swap(handlers_);
    globals.swap(global_handlers_);
    global_handler_count_.store(0, std::memory_order_relaxed);
  }

  for (const auto& [hwnd, state] : states) {
    if (hwnd && IsWindow(hwnd)) {
      RemoveWindowSubclass(hwnd, SubclassWindowProc, DispatcherSubclassId());
    }
  }
  if (host && IsWindow(host)) {
    DestroyWindow(host);
  }
}

int WindowMessageDispatcher::RegisterHandler(WindowMessageHandler handler) {
  std::lock_guard<std::mutex> lock(mutex_);

  int id = next_id_++;
  auto entry = std::make_shared<HandlerEntry>();
  entry->id = id;
  entry->handler = std::move(handler);
  entry->target_hwnd = HWND(0);

  handlers_[id] = entry;
  global_handlers_.push_back(std::move(entry));
  global_handler_count_.store(static_cast<uint32_t>(global_handlers_.size()),
                              std::memory_order_release);
  return id;
}

int WindowMessageDispatcher::RegisterHandler(HWND hwnd, WindowMessageHandler handler) {
  return RegisterHandler(hwnd, {}, std::move(handler));
}

int WindowMessageDispatcher::RegisterHandler(HWND hwnd,
                                             std::initializer_list<UINT> messages,
                                             WindowMessageHandler handler) {
  std::shared_ptr<WindowState> state;
  bool needs_hook = false;
  int id = 0;

  std::vector<UINT> unique_messages;
  unique_messages.reserve(messages.size());
  for (UINT m : messages) {
    if (std::find(unique_messages.begin(), unique_messages.end(), m) == unique_messages.end()) {
      unique_messages.push_back(m);
    }
  }

  {
    std::lock_guard<std::mutex> lock(mutex_);
    id = next_id_++;
    auto entry = std::make_shared<HandlerEntry>();
    entry->id = id;
    entry->handler = std::move(handler);
    entry->target_hwnd = hwnd;
    entry->messages = std::move(unique_messages);

    handlers_[id] = entry;

    auto it = window_states_.find(hwnd);
    if (it == window_states_.end()) {
      state = std::make_shared<WindowState>();
      window_states_[hwnd] = state;
      needs_hook = true;
    } else {
      state = it->second;
    }

    ++state->handler_count;
    if (entry->messages.empty()) {
      state->wildcard_handlers.push_back(entry);
      state->wildcard_count.store(static_cast<uint32_t>(state->wildcard_handlers.size()),
                                  std::memory_order_release);
    } else {
      bool has_high = false;
      for (const UINT m : entry->messages) {
        state->by_message[m].push_back(entry);
        if (m < WindowState::kMaskBits) {
          if (++state->msg_refcounts[m] == 1) {
            auto& word = state->msg_mask[m >> 6];
            word.store(word.load(std::memory_order_relaxed) | (uint64_t{1} << (m & 63)),
                       std::memory_order_release);
          }
        } else {
          has_high = true;
        }
      }
      if (has_high) {
        ++state->high_msg_refcount;
        state->high_msg_count.store(state->high_msg_refcount, std::memory_order_release);
      }
    }
  }

  if (needs_hook) {
    EnsureHookInstalled(hwnd, state);
  }

  return id;
}

bool WindowMessageDispatcher::UnregisterHandler(int id) {
  HWND target_hwnd = HWND(0);
  std::shared_ptr<WindowState> state_to_uninstall;
  std::shared_ptr<HandlerEntry> removed_entry;

  {
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = handlers_.find(id);
    if (it == handlers_.end()) {
      return false;
    }

    removed_entry = std::move(it->second);
    handlers_.erase(it);
    removed_entry->removed.store(true, std::memory_order_release);
    target_hwnd = removed_entry->target_hwnd;

    if (target_hwnd == HWND(0)) {
      EraseByIdSortedAscending(global_handlers_, id);
      global_handler_count_.store(static_cast<uint32_t>(global_handlers_.size()),
                                  std::memory_order_release);
    } else {
      auto sit = window_states_.find(target_hwnd);
      if (sit != window_states_.end()) {
        auto& state = *sit->second;
        if (removed_entry->messages.empty()) {
          EraseByIdSortedAscending(state.wildcard_handlers, id);
          state.wildcard_count.store(static_cast<uint32_t>(state.wildcard_handlers.size()),
                                     std::memory_order_release);
        } else {
          bool has_high = false;
          for (const UINT m : removed_entry->messages) {
            auto bit = state.by_message.find(m);
            if (bit != state.by_message.end()) {
              EraseByIdSortedAscending(bit->second, id);
              if (bit->second.empty()) {
                state.by_message.erase(bit);
              }
            }
            if (m < WindowState::kMaskBits) {
              auto rit = state.msg_refcounts.find(m);
              if (rit != state.msg_refcounts.end() && --rit->second == 0) {
                state.msg_refcounts.erase(rit);
                auto& word = state.msg_mask[m >> 6];
                word.store(word.load(std::memory_order_relaxed) & ~(uint64_t{1} << (m & 63)),
                           std::memory_order_release);
              }
            } else {
              has_high = true;
            }
          }
          if (has_high && state.high_msg_refcount > 0) {
            --state.high_msg_refcount;
            state.high_msg_count.store(state.high_msg_refcount, std::memory_order_release);
          }
        }
        if (state.handler_count > 0) {
          --state.handler_count;
        }
        if (state.handler_count == 0) {
          state_to_uninstall = sit->second;
        }
      }
    }
  }

  // Destroy removed_entry (and any captured lambda state) outside mutex_.
  removed_entry.reset();

  if (state_to_uninstall) {
    ScheduleHookUninstall(target_hwnd, state_to_uninstall);
  }

  return true;
}

LRESULT CALLBACK WindowMessageDispatcher::SubclassWindowProc(HWND hwnd,
                                                             UINT msg,
                                                             WPARAM wparam,
                                                             LPARAM lparam,
                                                             UINT_PTR subclass_id,
                                                             DWORD_PTR ref_data) {
  auto& dispatcher = GetInstance();
  auto* state = reinterpret_cast<WindowState*>(ref_data);

  const bool has_global = dispatcher.global_handler_count_.load(std::memory_order_acquire) > 0;
  const bool has_window_match =
      state != nullptr &&
      (state->wildcard_count.load(std::memory_order_acquire) > 0 ||
       (msg < WindowState::kMaskBits
            ? (state->msg_mask[msg >> 6].load(std::memory_order_acquire) &
               (uint64_t{1} << (msg & 63))) != 0
            : state->high_msg_count.load(std::memory_order_acquire) > 0));

  // Fast path: no global handler and no per-window handler cares about `msg`.
  if (msg != WM_NCDESTROY && !has_global && !has_window_match) {
    return DefSubclassProc(hwnd, msg, wparam, lparam);
  }

  // Slow path: snapshot matching HandlerEntry shared_ptrs in a single lock
  // acquisition, ordered descending by ID (most recently registered first).
  // Each entry carries an atomic `removed` tombstone so a handler unregistering
  // another handler mid-dispatch skips it without re-acquiring mutex_.
  std::vector<std::shared_ptr<HandlerEntry>> snapshot;
  if (has_global || has_window_match) {
    std::lock_guard<std::mutex> lock(dispatcher.mutex_);
    const std::vector<std::shared_ptr<HandlerEntry>>* bucket = nullptr;
    if (state) {
      auto bit = state->by_message.find(msg);
      if (bit != state->by_message.end()) {
        bucket = &bit->second;
      }
    }
    const bool has_wildcards = state && !state->wildcard_handlers.empty();
    const bool has_globals_locked = !dispatcher.global_handlers_.empty();
    const size_t total = (bucket ? bucket->size() : 0) +
                         (has_wildcards ? state->wildcard_handlers.size() : 0) +
                         (has_globals_locked ? dispatcher.global_handlers_.size() : 0);
    if (total > 0) {
      snapshot.reserve(total);
      if (bucket && !has_wildcards && !has_globals_locked) {
        snapshot.assign(bucket->rbegin(), bucket->rend());
      } else {
        if (bucket) {
          snapshot.insert(snapshot.end(), bucket->rbegin(), bucket->rend());
        }
        if (has_wildcards) {
          snapshot.insert(snapshot.end(), state->wildcard_handlers.rbegin(),
                          state->wildcard_handlers.rend());
        }
        if (has_globals_locked) {
          snapshot.insert(snapshot.end(), dispatcher.global_handlers_.rbegin(),
                          dispatcher.global_handlers_.rend());
        }
        std::sort(snapshot.begin(), snapshot.end(),
                  [](const std::shared_ptr<HandlerEntry>& a,
                     const std::shared_ptr<HandlerEntry>& b) { return a->id > b->id; });
      }
    }
  }

  std::optional<LRESULT> handled_result;
  for (const auto& entry : snapshot) {
    if (entry->removed.load(std::memory_order_acquire)) {
      continue;
    }
    auto result = entry->handler(hwnd, msg, wparam, lparam);
    if (result.has_value()) {
      handled_result = result;
      break;
    }
  }

  if (msg == WM_NCDESTROY) {
    RemoveWindowSubclass(hwnd, SubclassWindowProc, subclass_id);
    std::shared_ptr<WindowState> doomed;
    {
      std::lock_guard<std::mutex> lock(dispatcher.mutex_);
      auto sit = dispatcher.window_states_.find(hwnd);
      if (sit != dispatcher.window_states_.end() && sit->second.get() == state) {
        doomed = std::move(sit->second);
        dispatcher.window_states_.erase(sit);
      }
    }
  }

  if (handled_result.has_value()) {
    return handled_result.value();
  }
  return DefSubclassProc(hwnd, msg, wparam, lparam);
}

LRESULT CALLBACK WindowMessageDispatcher::DispatchWindowProc(HWND hwnd,
                                                             UINT msg,
                                                             WPARAM wparam,
                                                             LPARAM lparam) {
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void WindowMessageDispatcher::EnsureHookInstalled(HWND hwnd,
                                                  const std::shared_ptr<WindowState>& state) {
  if (!hwnd || !IsWindow(hwnd)) {
    return;
  }
  const DWORD thread = GetWindowThreadProcessId(hwnd, nullptr);
  if (!thread) {
    return;
  }
  auto install = [this, hwnd, state]() {
    if (!IsWindow(hwnd)) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto sit = window_states_.find(hwnd);
      if (sit == window_states_.end() || sit->second != state) {
        return;
      }
    }
    SetWindowSubclass(hwnd, SubclassWindowProc, DispatcherSubclassId(),
                      reinterpret_cast<DWORD_PTR>(state.get()));
  };
  if (thread == GetCurrentThreadId()) {
    install();
  } else {
    detail::PostToThread(thread, std::move(install));
  }
}

void WindowMessageDispatcher::ScheduleHookUninstall(HWND hwnd,
                                                    const std::shared_ptr<WindowState>& state) {
  if (!hwnd) {
    return;
  }
  auto uninstall = [this, hwnd, state]() {
    bool should_remove = false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      auto sit = window_states_.find(hwnd);
      if (sit != window_states_.end() && sit->second == state && state->handler_count == 0) {
        should_remove = true;
      }
    }
    if (!should_remove) {
      return;
    }
    if (IsWindow(hwnd)) {
      RemoveWindowSubclass(hwnd, SubclassWindowProc, DispatcherSubclassId());
    }
    // Re-check under the lock before erasing, in case a handler was added
    // while RemoveWindowSubclass was running, and keep `state` alive until
    // after RemoveWindowSubclass has returned on the window's thread.
    std::lock_guard<std::mutex> lock(mutex_);
    auto sit = window_states_.find(hwnd);
    if (sit != window_states_.end() && sit->second == state && state->handler_count == 0) {
      window_states_.erase(sit);
    }
  };

  const DWORD thread = IsWindow(hwnd) ? GetWindowThreadProcessId(hwnd, nullptr) : 0;
  if (thread == 0 || thread == GetCurrentThreadId()) {
    uninstall();
  } else if (!detail::PostToThread(thread, uninstall)) {
    // Do NOT erase WindowState while the window is still alive: SubclassWindowProc
    // still holds raw ref_data == state.get(). Keep `state` alive in window_states_
    // (its bitmask and wildcard_count are zero, so the fast path does no work)
    // until WM_NCDESTROY removes the subclass safely on the window's thread.
    if (!IsWindow(hwnd)) {
      std::lock_guard<std::mutex> lock(mutex_);
      auto sit = window_states_.find(hwnd);
      if (sit != window_states_.end() && sit->second == state && state->handler_count == 0) {
        window_states_.erase(sit);
      }
    }
  }
}

HWND WindowMessageDispatcher::GetHostWindow() {
  EnsureProcessDpiAwareness();

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (host_window_ && IsWindow(host_window_)) {
      return host_window_;
    }
  }

  auto create_on_current_thread = [this]() -> HWND {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (host_window_ && IsWindow(host_window_)) {
        return host_window_;
      }
    }

    // Create a hidden window class for hosting
    static const wchar_t* class_name = L"NativeApiHostWindow";
    static std::once_flag class_once;
    static bool class_ok = false;
    std::call_once(class_once, [] {
      WNDCLASSW wc = {};
      wc.lpfnWndProc = DefWindowProcW;
      wc.hInstance = GetModuleHandleW(nullptr);
      wc.lpszClassName = class_name;
      if (RegisterClassW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
        class_ok = true;
      } else {
        NATIVEAPI_LOG_ERROR("WindowMessageDispatcher",
                            "RegisterClassW failed, error=" << GetLastError());
      }
    });
    if (!class_ok) {
      return nullptr;
    }

    // Create the hidden host window (outside of lock to avoid deadlock)
    HWND new_host_window = CreateWindowExW(WS_EX_TOOLWINDOW,   // Extended style: tool window
                                           class_name,         // Window class
                                           L"NativeApi Host",  // Window title
                                           WS_OVERLAPPED,      // Window style: overlapped window
                                           0, 0,               // Position
                                           1, 1,               // Size (minimal)
                                           HWND_MESSAGE,       // Parent: message-only window
                                           nullptr,            // Menu
                                           GetModuleHandleW(nullptr),  // Instance
                                           nullptr                     // Additional data
    );

    if (!new_host_window) {
      NATIVEAPI_LOG_ERROR("WindowMessageDispatcher",
                          "CreateWindowExW for host window failed, error=" << GetLastError());
      return nullptr;
    }

    detail::MarkInternalWindow(new_host_window);

    // Ensure the window is hidden
    ShowWindow(new_host_window, SW_HIDE);

    // Now acquire lock to register the window
    std::lock_guard<std::mutex> lock(mutex_);

    // Double-check if another thread created the window while we were creating it
    if (host_window_ && IsWindow(host_window_)) {
      // Another thread won, destroy our window and use theirs
      DestroyWindow(new_host_window);
      return host_window_;
    }

    host_window_ = new_host_window;
    return host_window_;
  };

  // The host window receives tray callbacks and menu messages, so create it on
  // the pumping UI thread when the caller is on another thread (e.g. a Flutter
  // UI isolate under RunOnSeparateThread).
  const DWORD ui_thread = detail::FindUiThreadId();
  if (ui_thread != 0 && ui_thread != GetCurrentThreadId()) {
    struct SyncState {
      std::mutex mutex;
      std::condition_variable ready;
      bool done = false;
      HWND hwnd = nullptr;
    };
    auto sync = std::make_shared<SyncState>();
    if (detail::PostToThread(ui_thread, [sync, create_on_current_thread]() {
          HWND created = create_on_current_thread();
          {
            std::lock_guard<std::mutex> lock(sync->mutex);
            sync->hwnd = created;
            sync->done = true;
          }
          sync->ready.notify_one();
        })) {
      std::unique_lock<std::mutex> lock(sync->mutex);
      if (sync->ready.wait_for(lock, std::chrono::seconds(2), [&] { return sync->done; }) &&
          sync->hwnd) {
        return sync->hwnd;
      }
    }
  }

  return create_on_current_thread();
}

}  // namespace nativeapi
