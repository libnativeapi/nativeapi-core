#include <cstring>
#include <iostream>
#include <mutex>
#include <string>

#include "../../keyboard_monitor.h"
#include "../../foundation/log.h"

// Import Cocoa headers
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>

namespace nativeapi {

class KeyboardMonitor::Impl {
 public:
  explicit Impl(KeyboardMonitor* monitor) : monitor_(monitor) {}

  static CGEventRef KeyboardEventCallback(CGEventTapProxy /*proxy*/,
                                          CGEventType type,
                                          CGEventRef event,
                                          void* refcon) {
    auto* impl = static_cast<KeyboardMonitor::Impl*>(refcon);
    if (!impl || !impl->monitor_) {
      return event;
    }

    // Get the key code
    CGKeyCode keyCode = (CGKeyCode)CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);

    if (type == kCGEventKeyDown) {
      impl->monitor_->Emit<KeyPressedEvent>(keyCode);
    } else if (type == kCGEventKeyUp) {
      impl->monitor_->Emit<KeyReleasedEvent>(keyCode);
    } else if (type == kCGEventFlagsChanged) {
      CGEventFlags flags = CGEventGetFlags(event);
      uint32_t modifier_keys = static_cast<uint32_t>(ModifierKey::None);
      if (flags & kCGEventFlagMaskShift) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::Shift);
      }
      if (flags & kCGEventFlagMaskControl) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::Ctrl);
      }
      if (flags & kCGEventFlagMaskAlternate) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::Alt);
      }
      if (flags & kCGEventFlagMaskCommand) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::Meta);
      }
      if (flags & kCGEventFlagMaskSecondaryFn) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::Fn);
      }
      if (flags & kCGEventFlagMaskAlphaShift) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::CapsLock);
      }
      if (flags & kCGEventFlagMaskNumericPad) {
        modifier_keys |= static_cast<uint32_t>(ModifierKey::NumLock);
      }
      impl->monitor_->Emit<ModifierKeysChangedEvent>(modifier_keys);
    }
    return event;
  }

  std::mutex lifecycle_mutex_;
  CFMachPortRef eventTap = nullptr;
  CFRunLoopSourceRef runLoopSource = nullptr;
  CFRunLoopRef runLoop = nullptr;
  KeyboardMonitor* monitor_;
};

KeyboardMonitor::KeyboardMonitor() : impl_(std::make_unique<Impl>(this)) {}

KeyboardMonitor::~KeyboardMonitor() {
  ShutdownEmitter();
  Stop();
}

void KeyboardMonitor::Start() {
  std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex_);
  if (impl_->eventTap != nullptr) {
    return;  // Already started
  }

  // Create event mask
  CGEventMask eventMask =
      (1 << kCGEventKeyDown) | (1 << kCGEventKeyUp) | (1 << kCGEventFlagsChanged);

  // Create event tap for keyboard events
  impl_->eventTap =
      CGEventTapCreate(kCGSessionEventTap,        // Monitor session-wide events
                       kCGHeadInsertEventTap,     // Insert at the head of the event queue
                       kCGEventTapOptionDefault,  // Default options
                       eventMask,                 // Monitor key down, up, and flags changed events
                       &KeyboardMonitor::Impl::KeyboardEventCallback,
                       impl_.get());  // Pass Impl pointer as user data

  if (impl_->eventTap == nullptr) {
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "Failed to create event tap");
    return;
  }

  // Create a run loop source
  impl_->runLoopSource = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, impl_->eventTap, 0);
  if (impl_->runLoopSource == nullptr) {
    CFRelease(impl_->eventTap);
    impl_->eventTap = nullptr;
    NATIVEAPI_LOG_WARN("KeyboardMonitor", "Failed to create run loop source for event tap");
    return;
  }

  // Retain the exact run loop we attach to so Stop() removes the source from
  // the same run loop even when Stop() is called from a different thread.
  impl_->runLoop = CFRunLoopGetCurrent();
  if (impl_->runLoop != nullptr) {
    CFRetain(impl_->runLoop);
    CFRunLoopAddSource(impl_->runLoop, impl_->runLoopSource, kCFRunLoopCommonModes);
  }

  // Enable the event tap
  CGEventTapEnable(impl_->eventTap, true);
}

void KeyboardMonitor::Stop() {
  std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex_);
  if (impl_->eventTap == nullptr) {
    return;  // Already stopped
  }

  // Disable the event tap
  CGEventTapEnable(impl_->eventTap, false);

  // Remove from the exact run loop it was attached to in Start()
  if (impl_->runLoopSource != nullptr) {
    CFRunLoopRef target_loop = impl_->runLoop != nullptr ? impl_->runLoop : CFRunLoopGetCurrent();
    if (target_loop != nullptr) {
      CFRunLoopRemoveSource(target_loop, impl_->runLoopSource, kCFRunLoopCommonModes);
      CFRunLoopWakeUp(target_loop);
    }
    CFRelease(impl_->runLoopSource);
    impl_->runLoopSource = nullptr;
  }

  if (impl_->runLoop != nullptr) {
    CFRelease(impl_->runLoop);
    impl_->runLoop = nullptr;
  }

  // Release the event tap
  CFRelease(impl_->eventTap);
  impl_->eventTap = nullptr;
}

bool KeyboardMonitor::IsMonitoring() const {
  std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex_);
  return impl_->eventTap != nullptr;
}

}  // namespace nativeapi
