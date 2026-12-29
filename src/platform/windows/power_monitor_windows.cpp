#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <future>
#include <mutex>
#include <thread>

#include "../../foundation/log.h"
#include "../../power_monitor.h"

namespace nativeapi {
namespace {

constexpr BYTE kBatteryFlagCharging = 8;
constexpr BYTE kBatteryFlagNoSystemBattery = 128;
constexpr BYTE kBatteryFlagUnknown = 255;

// {E00958C0-C213-4ACE-AC77-FECCED2EEEA5} - GUID_POWER_SAVING_STATUS
constexpr GUID kGuidPowerSavingStatus = {
    0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};
// {A7AD8041-B45A-4CAE-87A3-EECBB468A9E1} - GUID_BATTERY_PERCENTAGE_REMAINING
constexpr GUID kGuidBatteryPercentageRemaining = {
    0xa7ad8041, 0xb45a, 0x4cae, {0x87, 0xa3, 0xee, 0xcb, 0xb4, 0x68, 0xa9, 0xe1}};
// {5D3E9A59-E9D5-4B00-A6BD-FF34FF516548} - GUID_ACDC_POWER_SOURCE
constexpr GUID kGuidAcdcPowerSource = {
    0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};

#ifndef PBT_POWERSETTINGCHANGE
#define PBT_POWERSETTINGCHANGE 0x8013
#endif

struct PowerSnapshot {
  int level = -1;
  BatteryState state = BatteryState::Unknown;
  bool power_save = false;
};

PowerSnapshot ReadWindowsPowerSnapshot() {
  PowerSnapshot snapshot;
  SYSTEM_POWER_STATUS sps = {};
  if (!GetSystemPowerStatus(&sps)) {
    return snapshot;
  }

  snapshot.power_save = (sps.SystemStatusFlag == 1);

  if ((sps.BatteryFlag & kBatteryFlagNoSystemBattery) != 0) {
    snapshot.level = -1;
    snapshot.state = BatteryState::NoBattery;
    return snapshot;
  }

  if (sps.BatteryLifePercent <= 100) {
    snapshot.level = static_cast<int>(sps.BatteryLifePercent);
  } else {
    snapshot.level = -1;
  }

  if (sps.BatteryFlag == kBatteryFlagUnknown && sps.ACLineStatus == 255) {
    snapshot.state = BatteryState::Unknown;
  } else if ((sps.BatteryFlag & kBatteryFlagCharging) != 0) {
    snapshot.state = BatteryState::Charging;
  } else if (sps.ACLineStatus == 1) {
    if (snapshot.level >= 100) {
      snapshot.state = BatteryState::Full;
    } else if (snapshot.level >= 0) {
      snapshot.state = BatteryState::Charging;
    } else {
      snapshot.state = BatteryState::Unknown;
    }
  } else if (sps.ACLineStatus == 0) {
    snapshot.state = BatteryState::Unplugged;
  } else {
    snapshot.state = BatteryState::Unknown;
  }

  return snapshot;
}

using RegisterPowerSettingNotificationFn = HPOWERNOTIFY(WINAPI*)(HANDLE, LPCGUID, DWORD);
using UnregisterPowerSettingNotificationFn = BOOL(WINAPI*)(HPOWERNOTIFY);

struct PowerSettingApi {
  RegisterPowerSettingNotificationFn register_fn = nullptr;
  UnregisterPowerSettingNotificationFn unregister_fn = nullptr;
};

const PowerSettingApi& GetPowerSettingApi() {
  static PowerSettingApi api = []() {
    PowerSettingApi loaded;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
      loaded.register_fn = reinterpret_cast<RegisterPowerSettingNotificationFn>(
          GetProcAddress(user32, "RegisterPowerSettingNotification"));
      loaded.unregister_fn = reinterpret_cast<UnregisterPowerSettingNotificationFn>(
          GetProcAddress(user32, "UnregisterPowerSettingNotification"));
    }
    return loaded;
  }();
  return api;
}

}  // namespace

class PowerMonitor::Impl {
 public:
  explicit Impl(PowerMonitor* owner) : owner_(owner) {}

  ~Impl() { Stop(); }

  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_.load(std::memory_order_acquire)) {
      return;
    }
    running_.store(true, std::memory_order_release);
    last_snapshot_ = ReadWindowsPowerSnapshot();

    std::promise<HWND> ready;
    auto ready_future = ready.get_future();
    watcher_thread_ = std::thread([this, ready = std::move(ready)]() mutable {
      RunMessageLoop(std::move(ready));
    });
    hwnd_ = ready_future.get();
    if (!hwnd_) {
      running_.store(false, std::memory_order_release);
      if (watcher_thread_.joinable()) {
        watcher_thread_.join();
      }
    }
  }

  void Stop() {
    HWND hwnd = nullptr;
    std::thread to_join;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!running_.load(std::memory_order_acquire)) {
        return;
      }
      running_.store(false, std::memory_order_release);
      hwnd = hwnd_;
      hwnd_ = nullptr;
      to_join = std::move(watcher_thread_);
    }

    if (hwnd) {
      PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
    if (to_join.joinable()) {
      to_join.join();
    }
  }

 private:
  static constexpr const wchar_t* kWindowClassName = L"NativeApiPowerMonitorWindow";

  void RunMessageLoop(std::promise<HWND> ready) {
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PowerWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClassName;
    RegisterClassExW(&wc);

    // Top-level hidden window (NOT HWND_MESSAGE) so Win32 delivers broadcast
    // WM_POWERBROADCAST messages reliably.
    HWND hwnd = CreateWindowExW(0, kWindowClassName, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                                nullptr, instance, this);
    if (!hwnd) {
      NATIVEAPI_LOG_WARN("PowerMonitor",
                         "CreateWindowExW for power monitor failed, error=" << GetLastError());
      ready.set_value(nullptr);
      return;
    }

    const auto& power_api = GetPowerSettingApi();
    if (power_api.register_fn) {
      power_save_notify_ =
          power_api.register_fn(hwnd, &kGuidPowerSavingStatus, DEVICE_NOTIFY_WINDOW_HANDLE);
      battery_pct_notify_ = power_api.register_fn(hwnd, &kGuidBatteryPercentageRemaining,
                                                  DEVICE_NOTIFY_WINDOW_HANDLE);
      acdc_notify_ = power_api.register_fn(hwnd, &kGuidAcdcPowerSource, DEVICE_NOTIFY_WINDOW_HANDLE);
    }

    ready.set_value(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }

  void UnregisterNotifications() {
    const auto& power_api = GetPowerSettingApi();
    auto unregister = [&](HPOWERNOTIFY& handle) {
      if (handle && power_api.unregister_fn) {
        power_api.unregister_fn(handle);
      }
      handle = nullptr;
    };
    unregister(power_save_notify_);
    unregister(battery_pct_notify_);
    unregister(acdc_notify_);
  }

  void RefreshAndEmit(const bool* explicit_power_save = nullptr) {
    if (!running_.load(std::memory_order_acquire)) {
      return;
    }
    PowerSnapshot current = ReadWindowsPowerSnapshot();
    if (explicit_power_save) {
      current.power_save = *explicit_power_save;
    }

    bool battery_changed = false;
    bool power_save_changed = false;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (current.level != last_snapshot_.level || current.state != last_snapshot_.state) {
        last_snapshot_.level = current.level;
        last_snapshot_.state = current.state;
        battery_changed = true;
      }
      if (current.power_save != last_snapshot_.power_save) {
        last_snapshot_.power_save = current.power_save;
        power_save_changed = true;
      }
    }

    if (battery_changed) {
      owner_->EmitAsync<PowerBatteryChangedEvent>(current.level, current.state);
    }
    if (power_save_changed) {
      owner_->EmitAsync<PowerSaveModeChangedEvent>(current.power_save);
    }
  }

  static LRESULT CALLBACK PowerWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return DefWindowProcW(hwnd, msg, wp, lp);
    }
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
      return DefWindowProcW(hwnd, msg, wp, lp);
    }

    if (msg == WM_POWERBROADCAST) {
      if (!self->running_.load(std::memory_order_acquire)) {
        return TRUE;
      }
      switch (wp) {
        case PBT_APMSUSPEND:
          self->owner_->EmitAsync<SystemSuspendedEvent>();
          return TRUE;
        case PBT_APMRESUMEAUTOMATIC:
          self->owner_->EmitAsync<SystemResumedEvent>();
          self->RefreshAndEmit();
          return TRUE;
        case PBT_APMPOWERSTATUSCHANGE:
          self->RefreshAndEmit();
          return TRUE;
        case PBT_POWERSETTINGCHANGE: {
          const auto* setting = reinterpret_cast<const POWERBROADCAST_SETTING*>(lp);
          if (setting &&
              std::memcmp(&setting->PowerSetting, &kGuidPowerSavingStatus, sizeof(GUID)) == 0 &&
              setting->DataLength >= sizeof(DWORD)) {
            DWORD value = 0;
            std::memcpy(&value, setting->Data, sizeof(DWORD));
            const bool is_power_save = (value != 0);
            self->RefreshAndEmit(&is_power_save);
          } else {
            self->RefreshAndEmit();
          }
          return TRUE;
        }
        default:
          break;
      }
    } else if (msg == WM_CLOSE) {
      DestroyWindow(hwnd);
      return 0;
    } else if (msg == WM_DESTROY) {
      self->UnregisterNotifications();
      PostQuitMessage(0);
      return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  PowerMonitor* owner_;
  std::mutex mutex_;
  std::mutex state_mutex_;
  std::atomic<bool> running_{false};
  std::thread watcher_thread_;
  HWND hwnd_ = nullptr;
  HPOWERNOTIFY power_save_notify_ = nullptr;
  HPOWERNOTIFY battery_pct_notify_ = nullptr;
  HPOWERNOTIFY acdc_notify_ = nullptr;
  PowerSnapshot last_snapshot_;
};

PowerMonitor::PowerMonitor() : pimpl_(std::make_unique<Impl>(this)) {}

PowerMonitor::~PowerMonitor() {
  ShutdownEmitter();
}

bool PowerMonitor::IsSupported() {
  return true;
}

int PowerMonitor::GetBatteryLevel() const {
  return ReadWindowsPowerSnapshot().level;
}

BatteryState PowerMonitor::GetBatteryState() const {
  return ReadWindowsPowerSnapshot().state;
}

bool PowerMonitor::IsPowerSaveMode() const {
  return ReadWindowsPowerSnapshot().power_save;
}

ThermalState PowerMonitor::GetThermalState() const {
  return ThermalState::Unknown;
}

void PowerMonitor::StartEventListening() {
  pimpl_->Start();
}

void PowerMonitor::StopEventListening() {
  pimpl_->Stop();
}

}  // namespace nativeapi
