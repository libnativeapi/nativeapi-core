#include <windows.h>
#include <algorithm>
#include <atomic>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#include "../../keyboard_monitor.h"

namespace nativeapi {

namespace {

struct MonitorRegistration {
  KeyboardMonitor* monitor = nullptr;
  std::shared_ptr<std::atomic<bool>> active;
  std::function<void(const KeyboardEvent&)> emit;
};

std::mutex g_monitors_mutex;
HHOOK g_keyboard_hook = nullptr;
std::vector<MonitorRegistration> g_active_monitors;
uint32_t g_last_modifier_keys = 0;

uint32_t ReadModifierKeys() {
  uint32_t modifier_keys = static_cast<uint32_t>(ModifierKey::None);

  if (GetAsyncKeyState(VK_SHIFT) & 0x8000) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::Shift);
  }
  if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::Ctrl);
  }
  if (GetAsyncKeyState(VK_MENU) & 0x8000) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::Alt);
  }
  if (GetAsyncKeyState(VK_LWIN) & 0x8000 || GetAsyncKeyState(VK_RWIN) & 0x8000) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::Meta);
  }
  if (GetAsyncKeyState(VK_CAPITAL) & 0x0001) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::CapsLock);
  }
  if (GetAsyncKeyState(VK_NUMLOCK) & 0x0001) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::NumLock);
  }
  if (GetAsyncKeyState(VK_SCROLL) & 0x0001) {
    modifier_keys |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  }
  return modifier_keys;
}

// Low-level keyboard hook procedure shared by all active KeyboardMonitor instances.
LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
  if (nCode >= 0) {
    const auto* pKeyboard = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    const uint32_t modifier_keys = ReadModifierKeys();

    std::vector<MonitorRegistration> snapshot;
    bool modifiers_changed = false;
    {
      std::lock_guard<std::mutex> lock(g_monitors_mutex);
      if (!g_active_monitors.empty()) {
        snapshot = g_active_monitors;
        if (modifier_keys != g_last_modifier_keys) {
          g_last_modifier_keys = modifier_keys;
          modifiers_changed = true;
        }
      }
    }

    const bool is_key_down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
    const bool is_key_up = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);

    for (const auto& entry : snapshot) {
      if (!entry.active->load(std::memory_order_acquire)) {
        continue;
      }
      if (is_key_down) {
        KeyPressedEvent key_event(pKeyboard->vkCode);
        entry.emit(key_event);
      } else if (is_key_up) {
        KeyReleasedEvent key_event(pKeyboard->vkCode);
        entry.emit(key_event);
      }
      if (modifiers_changed && entry.active->load(std::memory_order_acquire)) {
        ModifierKeysChangedEvent modifier_event(modifier_keys);
        entry.emit(modifier_event);
      }
    }
  }

  return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

}  // namespace

class KeyboardMonitor::Impl {
 public:
  explicit Impl(KeyboardMonitor* monitor)
      : monitor_(monitor),
        active_(std::make_shared<std::atomic<bool>>(false)),
        emit_fn_(monitor->CreateGuardedCallback<const KeyboardEvent&>(
            std::function<void(const KeyboardEvent&)>(
                [monitor](const KeyboardEvent& event) {
                  monitor->GetInternalEventEmitter().Emit(event);
                }))) {}

  KeyboardMonitor* monitor_;
  std::shared_ptr<std::atomic<bool>> active_;
  std::function<void(const KeyboardEvent&)> emit_fn_;
};

KeyboardMonitor::KeyboardMonitor() : impl_(std::make_unique<Impl>(this)) {}

KeyboardMonitor::~KeyboardMonitor() {
  ShutdownEmitter();
  Stop();
}

void KeyboardMonitor::Start() {
  std::lock_guard<std::mutex> lock(g_monitors_mutex);
  if (impl_->active_->load(std::memory_order_acquire)) {
    return;  // Already started
  }

  if (g_keyboard_hook == nullptr) {
    HHOOK hook =
        SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandle(nullptr), 0);
    if (hook == nullptr) {
      NATIVEAPI_LOG_WARN("KeyboardMonitor",
                         "Failed to install keyboard hook. Error: " << GetLastError());
      return;
    }
    g_keyboard_hook = hook;
    g_last_modifier_keys = ReadModifierKeys();
  }

  impl_->active_->store(true, std::memory_order_release);
  g_active_monitors.push_back({this, impl_->active_, impl_->emit_fn_});
}

void KeyboardMonitor::Stop() {
  HHOOK hook_to_unhook = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_monitors_mutex);
    if (!impl_->active_->exchange(false, std::memory_order_acq_rel)) {
      return;  // Already stopped
    }

    auto it = std::remove_if(
        g_active_monitors.begin(), g_active_monitors.end(),
        [this](const MonitorRegistration& entry) { return entry.monitor == this; });
    g_active_monitors.erase(it, g_active_monitors.end());

    if (g_active_monitors.empty() && g_keyboard_hook != nullptr) {
      hook_to_unhook = g_keyboard_hook;
      g_keyboard_hook = nullptr;
      g_last_modifier_keys = 0;
    }
  }

  if (hook_to_unhook != nullptr) {
    if (!UnhookWindowsHookEx(hook_to_unhook)) {
      NATIVEAPI_LOG_WARN("KeyboardMonitor",
                         "Failed to uninstall keyboard hook. Error: " << GetLastError());
    }
  }
}

bool KeyboardMonitor::IsMonitoring() const {
  return impl_->active_->load(std::memory_order_acquire);
}

EventEmitter<KeyboardEvent>& KeyboardMonitor::GetInternalEventEmitter() {
  return *this;
}

}  // namespace nativeapi
