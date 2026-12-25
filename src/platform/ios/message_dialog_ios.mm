#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "../../dialog.h"
#include "../../foundation/log.h"
#include "../../message_dialog.h"
#include "../message_dialog_state.h"
#include "ios_runtime.h"

namespace nativeapi {
namespace {

NSString* StdToNSString(const std::string& text) {
  NSString* s = [NSString stringWithUTF8String:text.c_str()];
  return s ? s : @"";
}

std::string NSStringToStd(NSString* text) {
  if (!text) {
    return {};
  }
  const char* utf8 = [text UTF8String];
  return utf8 ? std::string(utf8) : std::string{};
}

}  // namespace
}  // namespace nativeapi

// Objective-C++ box so UIAlertAction handler blocks share a single C++ closure
// that is automatically destroyed when UIKit releases the UIAlertController
// (no manual heap leaks for unselected actions, safe under both ARC and MRC).
@interface NativeApiAlertCompletionBox : NSObject {
 @public
  std::function<void(nativeapi::MessageDialogResult)> _handler;
}
@end

@implementation NativeApiAlertCompletionBox
@end

namespace nativeapi {
namespace {

// Dismisses a detached UIAlertController on the main thread without touching
// MessageDialog::Impl (`this`), invoking `cb` reliably even if the alert is not
// currently presented, and releasing `alert` under MRC on the main thread.
void DismissDetachedAlertOnMain(UIAlertController* alert,
                                std::function<void(bool)> cb,
                                bool callback_result) {
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(cb));
  auto fired = std::make_shared<std::atomic<bool>>(false);
  auto invoke_once = [cb_shared, fired, callback_result]() {
    bool expected = false;
    if (fired->compare_exchange_strong(expected, true, std::memory_order_acq_rel) && *cb_shared) {
      (*cb_shared)(callback_result);
    }
  };

  auto run_on_main = [alert, invoke_once]() {
    @autoreleasepool {
      if (alert && alert.presentingViewController != nil) {
        auto* invoke_ptr = new std::function<void()>(invoke_once);
        [alert dismissViewControllerAnimated:YES
                                  completion:^{
                                    std::unique_ptr<std::function<void()>> owned(invoke_ptr);
                                    if (*owned) {
                                      (*owned)();
                                    }
                                  }];
#if !__has_feature(objc_arc)
        [alert release];
#endif
      } else {
        invoke_once();
#if !__has_feature(objc_arc)
        if (alert) {
          [alert release];
        }
#endif
      }
    }
  };

  if ([NSThread isMainThread]) {
    run_on_main();
  } else {
    ios::DispatchToMain(std::move(run_on_main));
  }
}

}  // namespace

class MessageDialog::Impl {
 public:
  MessageDialogState state_;

  Impl(const std::string& title, const std::string& message)
      : title_(title),
        message_(message),
        active_alert_(nil),
        alive_(std::make_shared<std::atomic<bool>>(true)) {}

  ~Impl() {
    alive_->store(false, std::memory_order_release);
    UIAlertController* alert_to_dismiss = nil;
    std::function<void(bool)> cb_to_finish;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      alert_to_dismiss = active_alert_;
      active_alert_ = nil;
      cb_to_finish = std::move(pending_callback_);
      pending_callback_ = {};
      state_.open = false;
    }
    if (alert_to_dismiss || cb_to_finish) {
      // Transfers MRC ownership of `alert_to_dismiss` to the main thread so
      // UIKit dismissal and release never happen off the main thread and never
      // touch `this`.
      DismissDetachedAlertOnMain(alert_to_dismiss, std::move(cb_to_finish), false);
    }
  }

  void SetTitle(const std::string& title) {
    title_ = title;
    if ([NSThread isMainThread]) {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (active_alert_) {
        active_alert_.title = StdToNSString(title_);
      }
    } else {
      auto alive = alive_;
      ios::DispatchToMain([this, alive, title]() {
        if (!alive->load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (active_alert_) {
          active_alert_.title = StdToNSString(title);
        }
      });
    }
  }

  std::string GetTitle() const { return title_; }

  void SetMessage(const std::string& message) {
    message_ = message;
    if ([NSThread isMainThread]) {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (active_alert_) {
        active_alert_.message = StdToNSString(message_);
      }
    } else {
      auto alive = alive_;
      ios::DispatchToMain([this, alive, message]() {
        if (!alive->load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (active_alert_) {
          active_alert_.message = StdToNSString(message);
        }
      });
    }
  }

  std::string GetMessage() const { return message_; }

  void RefreshExtended() {
    if (![NSThread isMainThread]) {
      auto alive = alive_;
      ios::DispatchToMain([this, alive]() {
        if (alive->load(std::memory_order_acquire)) {
          RefreshExtendedOnMain();
        }
      });
      return;
    }
    RefreshExtendedOnMain();
  }

  void OpenAsync(std::function<void(bool)> callback) {
    auto alive = alive_;
    auto cb = std::make_shared<std::function<void(bool)>>(std::move(callback));
    auto present = [this, alive, cb]() {
      if (!alive->load(std::memory_order_acquire)) {
        if (*cb) (*cb)(false);
        return;
      }
      {
        std::lock_guard<std::mutex> lock(state_mutex_);
        if (state_.open) {
          if (*cb) (*cb)(false);
          return;
        }
      }
      @autoreleasepool {
        UIViewController* presenter = ios::GetTopPresentingViewController(state_.parent);
        if (!presenter) {
          NATIVEAPI_LOG_WARN("MessageDialog", "No active UIViewController to present alert");
          if (*cb) (*cb)(false);
          return;
        }

        state_.result = MessageDialogResult::None;
        UIAlertController* alert =
            [UIAlertController alertControllerWithTitle:StdToNSString(title_)
                                                message:StdToNSString(message_)
                                         preferredStyle:UIAlertControllerStyleAlert];
        if (!alert) {
          if (*cb) (*cb)(false);
          return;
        }

        if (state_.input_enabled) {
          NSString* initial_text = StdToNSString(state_.input);
          [alert addTextFieldWithConfigurationHandler:^(UITextField* textField) {
            textField.text = initial_text;
          }];
        }

        NativeApiAlertCompletionBox* box = [[NativeApiAlertCompletionBox alloc] init];
#if !__has_feature(objc_arc)
        [box autorelease];
#endif
        box->_handler = [this, alive](MessageDialogResult res) {
          if (!alive->load(std::memory_order_acquire)) {
            return;
          }
          UIAlertController* finished_alert = nil;
          std::function<void(bool)> done_cb;
          {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (!state_.open) {
              return;
            }
            finished_alert = active_alert_;
            active_alert_ = nil;
            if (state_.input_enabled && finished_alert && finished_alert.textFields.count > 0) {
              state_.input = NSStringToStd(finished_alert.textFields.firstObject.text);
            }
            state_.result = res;
            state_.open = false;
            done_cb = std::move(pending_callback_);
            pending_callback_ = {};
          }
#if !__has_feature(objc_arc)
          if (finished_alert) {
            [finished_alert release];
          }
#endif
          if (done_cb) {
            done_cb(true);
          }
        };

        UIAlertAction* preferred_action = nil;
        auto add_action = [&](const std::string& label, UIAlertActionStyle style,
                              MessageDialogResult res) {
          if (label.empty()) {
            return;
          }
          UIAlertAction* action = [UIAlertAction actionWithTitle:StdToNSString(label)
                                                           style:style
                                                         handler:^(UIAlertAction* /*act*/) {
                                                           if (box->_handler) {
                                                             auto fn = std::move(box->_handler);
                                                             fn(res);
                                                           }
                                                         }];
          [alert addAction:action];
          if (state_.default_button == res) {
            preferred_action = action;
          }
        };

        const bool has_any =
            !state_.primary.empty() || !state_.secondary.empty() || !state_.close.empty();
        if (!has_any) {
          add_action("OK", UIAlertActionStyleCancel, MessageDialogResult::Close);
        } else {
          add_action(state_.close, UIAlertActionStyleCancel, MessageDialogResult::Close);
          add_action(state_.secondary, UIAlertActionStyleDefault, MessageDialogResult::Secondary);
          add_action(state_.primary, UIAlertActionStyleDefault, MessageDialogResult::Primary);
        }

        if (preferred_action) {
          alert.preferredAction = preferred_action;
        }

        {
          std::lock_guard<std::mutex> lock(state_mutex_);
#if !__has_feature(objc_arc)
          [alert retain];
#endif
          active_alert_ = alert;
          state_.open = true;
          pending_callback_ = *cb;
        }

        [presenter presentViewController:alert animated:YES completion:nil];
      }
    };

    if ([NSThread isMainThread]) {
      present();
    } else {
      ios::DispatchToMain(std::move(present));
    }
  }

  bool Open() {
    if ([NSThread isMainThread]) {
      return false;
    }
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = false;
    OpenAsync([&](bool presented) {
      std::lock_guard<std::mutex> lock(mutex);
      ok = presented;
      done = true;
      cv.notify_all();
    });
    std::unique_lock<std::mutex> lock(mutex);
    cv.wait(lock, [&] { return done; });
    return ok;
  }

  bool Close() {
    UIAlertController* alert = nil;
    std::function<void(bool)> cb;
    {
      std::lock_guard<std::mutex> lock(state_mutex_);
      if (!state_.open || !active_alert_) {
        return false;
      }
      alert = active_alert_;
      active_alert_ = nil;
      cb = std::move(pending_callback_);
      pending_callback_ = {};
      if ([NSThread isMainThread] && state_.input_enabled && alert.textFields.count > 0) {
        state_.input = NSStringToStd(alert.textFields.firstObject.text);
      }
      state_.result = MessageDialogResult::Close;
      state_.open = false;
    }

    DismissDetachedAlertOnMain(alert, std::move(cb), true);
    return true;
  }

 private:
  void RefreshExtendedOnMain() {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (!active_alert_) {
      return;
    }
    if (state_.input_enabled && active_alert_.textFields.count > 0) {
      UITextField* tf = active_alert_.textFields.firstObject;
      NSString* desired = StdToNSString(state_.input);
      if (![tf.text isEqualToString:desired]) {
        tf.text = desired;
      }
    }
  }

  std::string title_;
  std::string message_;
  mutable std::mutex state_mutex_;
  UIAlertController* active_alert_;
  std::function<void(bool)> pending_callback_;
  std::shared_ptr<std::atomic<bool>> alive_;
};

MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>(title, message)) {
  SetModality(DialogModality::None);
}

MessageDialog::~MessageDialog() = default;

void MessageDialog::SetTitle(const std::string& title) { pimpl_->SetTitle(title); }
std::string MessageDialog::GetTitle() const { return pimpl_->GetTitle(); }
void MessageDialog::SetMessage(const std::string& message) { pimpl_->SetMessage(message); }
std::string MessageDialog::GetMessage() const { return pimpl_->GetMessage(); }
DialogModality MessageDialog::GetModality() const { return modality_; }
void MessageDialog::SetModality(DialogModality modality) { modality_ = modality; }
bool MessageDialog::Open() { return pimpl_->Open(); }
void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  pimpl_->OpenAsync(std::move(callback));
}
bool MessageDialog::Close() { return pimpl_->Close(); }
bool MessageDialog::IsExtendedSupported() { return true; }
#include "../message_dialog_extensions.inc"

}  // namespace nativeapi
