#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>

#include "../../keyboard_monitor.h"
#include "../../foundation/log.h"

// Import X11 headers after including the header to avoid conflicts
// We'll need to undefine None to avoid conflicts with our enum
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>

// Handle the None conflict from X11
#ifdef None
#undef None
#endif

namespace nativeapi {

class KeyboardMonitor::Impl {
 public:
  explicit Impl(KeyboardMonitor* monitor)
      : monitor_(monitor), display_(nullptr), monitoring_(false), xi_opcode_(0) {}

  ~Impl() {
    monitoring_.store(false, std::memory_order_release);
    if (wake_fd_ >= 0) {
      uint64_t one = 1;
      ssize_t ignored = write(wake_fd_, &one, sizeof(one));
      (void)ignored;
    }
    if (monitoring_thread_.joinable() &&
        monitoring_thread_.get_id() != std::this_thread::get_id()) {
      monitoring_thread_.join();
    }
    if (wake_fd_ >= 0) {
      close(wake_fd_);
      wake_fd_ = -1;
    }
    CleanupXInput();
  }

  Display* display_;
  std::atomic<bool> monitoring_;
  std::thread monitoring_thread_;
  std::mutex lifecycle_mutex_;
  KeyboardMonitor* monitor_;
  int xi_opcode_;
  int wake_fd_ = -1;

  // Cached modifier keycodes (populated once in InitializeXInput)
  int shift_l_ = 0;
  int shift_r_ = 0;
  int ctrl_l_ = 0;
  int ctrl_r_ = 0;
  int alt_l_ = 0;
  int alt_r_ = 0;
  int super_l_ = 0;
  int super_r_ = 0;
  int meta_l_ = 0;
  int meta_r_ = 0;
  int caps_lock_ = 0;
  int num_lock_ = 0;
  int scroll_lock_ = 0;
  unsigned int scroll_lock_mask_ = 0;

  std::array<bool, 256> pressed_keys_{};
  bool scroll_lock_on_ = false;
  uint32_t last_modifiers_ = 0;
  bool has_last_modifiers_ = false;

  void MonitoringLoop();
  void InitializeXInput();
  void CleanupXInput();
  void CacheModifierKeycodes();
  uint32_t ModifiersFromX11Mask(unsigned int mask) const;
  uint32_t ComputeModifierState(const XIDeviceEvent* xi_event);
};

KeyboardMonitor::KeyboardMonitor() : impl_(std::make_unique<Impl>(this)) {}

KeyboardMonitor::~KeyboardMonitor() {
  ShutdownEmitter();
  Stop();
}

void KeyboardMonitor::Impl::CacheModifierKeycodes() {
  shift_l_ = XKeysymToKeycode(display_, XK_Shift_L);
  shift_r_ = XKeysymToKeycode(display_, XK_Shift_R);
  ctrl_l_ = XKeysymToKeycode(display_, XK_Control_L);
  ctrl_r_ = XKeysymToKeycode(display_, XK_Control_R);
  alt_l_ = XKeysymToKeycode(display_, XK_Alt_L);
  alt_r_ = XKeysymToKeycode(display_, XK_Alt_R);
  super_l_ = XKeysymToKeycode(display_, XK_Super_L);
  super_r_ = XKeysymToKeycode(display_, XK_Super_R);
  meta_l_ = XKeysymToKeycode(display_, XK_Meta_L);
  meta_r_ = XKeysymToKeycode(display_, XK_Meta_R);
  caps_lock_ = XKeysymToKeycode(display_, XK_Caps_Lock);
  num_lock_ = XKeysymToKeycode(display_, XK_Num_Lock);
  scroll_lock_ = XKeysymToKeycode(display_, XK_Scroll_Lock);
  scroll_lock_mask_ = 0;

  if (scroll_lock_ != 0) {
    if (XModifierKeymap* modmap = XGetModifierMapping(display_)) {
      const int per_mod = modmap->max_keypermod;
      for (int mod = 0; mod < 8 && scroll_lock_mask_ == 0; ++mod) {
        for (int k = 0; k < per_mod; ++k) {
          if (modmap->modifiermap[mod * per_mod + k] == scroll_lock_) {
            scroll_lock_mask_ = 1u << mod;
            break;
          }
        }
      }
      XFreeModifiermap(modmap);
    }
  }

  pressed_keys_.fill(false);
  char keys[32] = {};
  XQueryKeymap(display_, keys);
  for (int code = 0; code < 256; ++code) {
    pressed_keys_[code] = (keys[code / 8] & (1 << (code % 8))) != 0;
  }
  scroll_lock_on_ = false;
  last_modifiers_ = 0;
  has_last_modifiers_ = false;
}

void KeyboardMonitor::Impl::InitializeXInput() {
  display_ = XOpenDisplay(nullptr);
  if (!display_) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "Failed to open X display");
    return;
  }

  // Check for XInput extension
  int event, error;
  if (!XQueryExtension(display_, "XInputExtension", &xi_opcode_, &event, &error)) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "XInput extension not available");
    XCloseDisplay(display_);
    display_ = nullptr;
    return;
  }

  // Check XInput version
  int major = 2, minor = 0;
  if (XIQueryVersion(display_, &major, &minor) != Success) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "XInput 2.0 not available");
    XCloseDisplay(display_);
    display_ = nullptr;
    return;
  }

  // Select for keyboard events on root window
  XIEventMask eventmask;
  unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};

  eventmask.deviceid = XIAllMasterDevices;
  eventmask.mask_len = sizeof(mask);
  eventmask.mask = mask;

  XISetMask(mask, XI_KeyPress);
  XISetMask(mask, XI_KeyRelease);

  Window root = DefaultRootWindow(display_);
  if (XISelectEvents(display_, root, &eventmask, 1) != Success) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "Failed to select XI events");
    XCloseDisplay(display_);
    display_ = nullptr;
    return;
  }

  CacheModifierKeycodes();
  XFlush(display_);
}

void KeyboardMonitor::Impl::CleanupXInput() {
  if (display_) {
    XCloseDisplay(display_);
    display_ = nullptr;
  }
}

uint32_t KeyboardMonitor::Impl::ModifiersFromX11Mask(unsigned int mask) const {
  uint32_t mods = static_cast<uint32_t>(ModifierKey::None);
  if (mask & ShiftMask) {
    mods |= static_cast<uint32_t>(ModifierKey::Shift);
  }
  if (mask & ControlMask) {
    mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  }
  if (mask & Mod1Mask) {
    mods |= static_cast<uint32_t>(ModifierKey::Alt);
  }
  if (mask & Mod4Mask) {
    mods |= static_cast<uint32_t>(ModifierKey::Meta);
  }
  if (mask & LockMask) {
    mods |= static_cast<uint32_t>(ModifierKey::CapsLock);
  }
  if (mask & Mod2Mask) {
    mods |= static_cast<uint32_t>(ModifierKey::NumLock);
  }
  if (scroll_lock_mask_ != 0 && (mask & scroll_lock_mask_)) {
    mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  } else if (scroll_lock_mask_ == 0 && scroll_lock_on_) {
    mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
  }
  return mods;
}

uint32_t KeyboardMonitor::Impl::ComputeModifierState(const XIDeviceEvent* xi_event) {
  const int detail = xi_event->detail;
  const bool pressed = (xi_event->evtype == XI_KeyPress);

  if (detail >= 0 && detail < static_cast<int>(pressed_keys_.size())) {
    pressed_keys_[detail] = pressed;
  }

  auto is_pressed = [this](int code) {
    return code > 0 && code < static_cast<int>(pressed_keys_.size()) && pressed_keys_[code];
  };

  // XInput2 mods.effective reflects the state immediately BEFORE this key event.
  // Adjust for the key being pressed/released now using cached keycodes (including
  // right-side modifiers) without any synchronous XQueryKeymap round-trip.
  uint32_t mods = ModifiersFromX11Mask(static_cast<unsigned int>(xi_event->mods.effective));

  auto apply_held = [&](bool matches, bool any_still_held, ModifierKey key) {
    if (!matches) {
      return;
    }
    const uint32_t bit = static_cast<uint32_t>(key);
    if (pressed) {
      mods |= bit;
    } else if (!any_still_held) {
      mods &= ~bit;
    }
  };

  apply_held(detail == shift_l_ || detail == shift_r_,
             is_pressed(shift_l_) || is_pressed(shift_r_), ModifierKey::Shift);
  apply_held(detail == ctrl_l_ || detail == ctrl_r_,
             is_pressed(ctrl_l_) || is_pressed(ctrl_r_), ModifierKey::Ctrl);
  apply_held(detail == alt_l_ || detail == alt_r_,
             is_pressed(alt_l_) || is_pressed(alt_r_), ModifierKey::Alt);
  apply_held(detail == super_l_ || detail == super_r_ || detail == meta_l_ || detail == meta_r_,
             is_pressed(super_l_) || is_pressed(super_r_) || is_pressed(meta_l_) ||
                 is_pressed(meta_r_),
             ModifierKey::Meta);

  if (pressed) {
    if (detail == caps_lock_ && caps_lock_ != 0) {
      mods ^= static_cast<uint32_t>(ModifierKey::CapsLock);
    }
    if (detail == num_lock_ && num_lock_ != 0) {
      mods ^= static_cast<uint32_t>(ModifierKey::NumLock);
    }
    if (detail == scroll_lock_ && scroll_lock_ != 0) {
      if (scroll_lock_mask_ != 0) {
        mods ^= static_cast<uint32_t>(ModifierKey::ScrollLock);
      } else {
        scroll_lock_on_ = !scroll_lock_on_;
        if (scroll_lock_on_) {
          mods |= static_cast<uint32_t>(ModifierKey::ScrollLock);
        } else {
          mods &= ~static_cast<uint32_t>(ModifierKey::ScrollLock);
        }
      }
    }
  }

  return mods;
}

void KeyboardMonitor::Impl::MonitoringLoop() {
  if (!display_)
    return;

  const int x_fd = ConnectionNumber(display_);

  while (monitoring_.load(std::memory_order_acquire)) {
    // Drain all queued X11 events (also flushes any pending requests).
    while (monitoring_.load(std::memory_order_acquire) && XPending(display_) > 0) {
      XEvent event;
      XNextEvent(display_, &event);

      // Handle XI2 events
      if (event.xcookie.type == GenericEvent && event.xcookie.extension == xi_opcode_) {
        if (XGetEventData(display_, &event.xcookie)) {
          XIDeviceEvent* xi_event = static_cast<XIDeviceEvent*>(event.xcookie.data);

          if (xi_event->evtype == XI_KeyPress) {
            monitor_->EmitAsync<KeyPressedEvent>(xi_event->detail);

            const uint32_t mods = ComputeModifierState(xi_event);
            if (!has_last_modifiers_ || mods != last_modifiers_) {
              last_modifiers_ = mods;
              has_last_modifiers_ = true;
              monitor_->EmitAsync<ModifierKeysChangedEvent>(mods);
            }
          } else if (xi_event->evtype == XI_KeyRelease) {
            monitor_->EmitAsync<KeyReleasedEvent>(xi_event->detail);

            const uint32_t mods = ComputeModifierState(xi_event);
            if (!has_last_modifiers_ || mods != last_modifiers_) {
              last_modifiers_ = mods;
              has_last_modifiers_ = true;
              monitor_->EmitAsync<ModifierKeysChangedEvent>(mods);
            }
          }

          XFreeEventData(display_, &event.xcookie);
        }
      }
    }

    if (!monitoring_.load(std::memory_order_acquire)) {
      break;
    }

    struct pollfd fds[2];
    fds[0].fd = x_fd;
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    fds[1].fd = wake_fd_;
    fds[1].events = POLLIN;
    fds[1].revents = 0;

    const nfds_t nfds = (wake_fd_ >= 0) ? 2 : 1;
    const int timeout_ms = (wake_fd_ >= 0) ? -1 : 50;
    const int rc = poll(fds, nfds, timeout_ms);
    if (rc < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }

    if (wake_fd_ >= 0 && (fds[1].revents & POLLIN)) {
      uint64_t wake_value = 0;
      ssize_t ignored = read(wake_fd_, &wake_value, sizeof(wake_value));
      (void)ignored;
      if (!monitoring_.load(std::memory_order_acquire)) {
        break;
      }
    }
  }
}

void KeyboardMonitor::Start() {
  std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex_);
  if (impl_->monitoring_.load(std::memory_order_acquire)) {
    return;  // Already started
  }
  if (impl_->monitoring_thread_.joinable()) {
    if (impl_->monitoring_thread_.get_id() == std::this_thread::get_id()) {
      return;
    }
    impl_->monitoring_thread_.join();
    if (impl_->wake_fd_ >= 0) {
      close(impl_->wake_fd_);
      impl_->wake_fd_ = -1;
    }
    impl_->CleanupXInput();
  }

  impl_->InitializeXInput();
  if (!impl_->display_) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "Failed to initialize X11 display for keyboard monitoring");
    return;
  }

  impl_->wake_fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  impl_->monitoring_.store(true, std::memory_order_release);
  impl_->monitoring_thread_ = std::thread(&KeyboardMonitor::Impl::MonitoringLoop, impl_.get());
}

void KeyboardMonitor::Stop() {
  std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex_);
  if (!impl_->monitoring_.load(std::memory_order_acquire)) {
    return;  // Already stopped
  }

  impl_->monitoring_.store(false, std::memory_order_release);

  if (impl_->wake_fd_ >= 0) {
    uint64_t one = 1;
    ssize_t ignored = write(impl_->wake_fd_, &one, sizeof(one));
    (void)ignored;
  }

  // Wait for monitoring thread to finish
  if (impl_->monitoring_thread_.joinable()) {
    if (impl_->monitoring_thread_.get_id() == std::this_thread::get_id()) {
      // Avoid EDEADLK if Stop() was invoked inline on the monitoring thread
      // (e.g., via a custom synchronous test dispatcher); cleanup finishes when
      // MonitoringLoop exits and ~Impl()/next Start() joins it.
      return;
    }
    impl_->monitoring_thread_.join();
  }

  if (impl_->wake_fd_ >= 0) {
    close(impl_->wake_fd_);
    impl_->wake_fd_ = -1;
  }

  impl_->CleanupXInput();
}

bool KeyboardMonitor::IsMonitoring() const {
  return impl_->monitoring_.load(std::memory_order_acquire);
}

}  // namespace nativeapi
