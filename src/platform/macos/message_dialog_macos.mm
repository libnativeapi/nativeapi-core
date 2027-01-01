#include "../message_dialog_state.h"
#import <Cocoa/Cocoa.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <vector>
#include "../../dialog.h"
#include "../../message_dialog.h"
#include "../shared/file_io_common.h"

namespace nativeapi {

// Private implementation class for MessageDialog
class MessageDialog::Impl {
 public:
  MessageDialogState state_;

  Impl(const std::string& title, const std::string& message)
      : title_(title),
        message_(message),
        active_alert_(nil),
        sheet_parent_(nil),
        input_field_(nil),
        progress_bar_(nil),
        pending_async_open_(false),
        async_open_seq_(0),
        alive_(std::make_shared<bool>(true)) {}

  ~Impl() {
    *alive_ = false;
    if (state_.open || pending_async_open_) {
      Close();
    }
    auto cb = std::move(pending_async_callback_);
    pending_async_callback_ = {};
    if (cb) {
      cb(false);
    }
#if !__has_feature(objc_arc)
    if (active_alert_) {
      [active_alert_ release];
      active_alert_ = nil;
    }
#endif
  }

  void SetTitle(const std::string& title) {
    title_ = title;
    RunOnMainThread(^{
      if (active_alert_) {
        [active_alert_ setMessageText:[NSString stringWithUTF8String:title_.c_str()]];
      }
    });
  }

  std::string GetTitle() const { return title_; }

  void SetMessage(const std::string& message) {
    message_ = message;
    RunOnMainThread(^{
      if (active_alert_) {
        [active_alert_ setInformativeText:[NSString stringWithUTF8String:message_.c_str()]];
      }
    });
  }

  std::string GetMessage() const { return message_; }

  void RefreshExtended() {
    RunOnMainThread(^{
      if (!active_alert_) {
        return;
      }
      if (input_field_) {
        NSString* current = [input_field_ stringValue];
        NSString* desired = [NSString stringWithUTF8String:state_.input.c_str()];
        if (![current isEqualToString:desired]) {
          [input_field_ setStringValue:desired];
        }
        [input_field_ setHidden:!state_.input_enabled];
      }
      if ([active_alert_ showsSuppressionButton] && [active_alert_ suppressionButton]) {
        [[active_alert_ suppressionButton]
            setTitle:[NSString stringWithUTF8String:state_.checkbox.c_str()]];
        [[active_alert_ suppressionButton]
            setState:(state_.checked ? NSControlStateValueOn : NSControlStateValueOff)];
      }
      if (progress_bar_) {
        ApplyProgressToBar(progress_bar_, state_.progress);
      }
    });
  }

  bool Open(DialogModality modality) {
    if (![NSThread isMainThread]) {
      __block bool result = false;
      dispatch_sync(dispatch_get_main_queue(), ^{
        result = OpenOnMainThread(modality);
      });
      return result;
    }
    return OpenOnMainThread(modality);
  }

  void OpenAsync(DialogModality modality, std::function<void(bool)> callback) {
    std::shared_ptr<bool> alive = alive_;

    if ([NSThread isMainThread]) {
      if (state_.open || pending_async_open_) {
        if (callback) callback(false);
        return;
      }
      // If a parent window is set, beginSheetModalForWindow returns immediately
      // without blocking.
      if (state_.parent) {
        pending_async_callback_ = std::move(callback);
        const bool started = OpenOnMainThread(modality);
        if (!*alive) {
          return;
        }
        if (!started) {
          auto cb = std::move(pending_async_callback_);
          pending_async_callback_ = {};
          if (cb) cb(false);
        }
        return;
      }

      // For parentless modal alerts, schedule on the main CFRunLoop (outside the
      // GCD main queue) so OpenAsync returns immediately and GCD/MainActor tasks
      // (such as Swift Task cancellation) can still run while runModal is active.
      pending_async_open_ = true;
      const uint64_t token = ++async_open_seq_;
      pending_async_callback_ = std::move(callback);
      CFRunLoopRef main_rl = CFRunLoopGetMain();
      CFRunLoopPerformBlock(main_rl, kCFRunLoopDefaultMode, ^{
        if (!*alive) {
          return;
        }
        if (!pending_async_open_ || async_open_seq_ != token) {
          return;
        }
        pending_async_open_ = false;
        if (state_.open) {
          auto cb = std::move(pending_async_callback_);
          pending_async_callback_ = {};
          if (cb) cb(false);
          return;
        }
        const bool started = OpenOnMainThread(modality);
        if (!*alive) {
          return;
        }
        if (!started) {
          auto cb = std::move(pending_async_callback_);
          pending_async_callback_ = {};
          if (cb) cb(false);
        }
      });
      CFRunLoopWakeUp(main_rl);
      return;
    }

    auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));
    CFRunLoopRef main_rl = CFRunLoopGetMain();
    CFRunLoopPerformBlock(main_rl, kCFRunLoopDefaultMode, ^{
      if (!*alive) {
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
      if (state_.open || pending_async_open_) {
        if (*cb_shared) (*cb_shared)(false);
        return;
      }
      pending_async_callback_ = *cb_shared;
      const bool started = OpenOnMainThread(modality);
      if (!*alive) {
        return;
      }
      if (!started) {
        auto cb = std::move(pending_async_callback_);
        pending_async_callback_ = {};
        if (cb) cb(false);
      }
    });
    CFRunLoopWakeUp(main_rl);
  }

  bool OpenOnMainThread(DialogModality /*modality*/) {
    if (state_.open) {
      return false;
    }

    NSWindow* parent_window = nil;
    if (state_.parent) {
      parent_window = (__bridge NSWindow*)state_.parent->GetNativeObject();
      if (!parent_window) {
        return false;
      }
    }

    state_.result = MessageDialogResult::None;
    button_results_.clear();

    NSAlert* alert = [[NSAlert alloc] init];
    [alert setMessageText:[NSString stringWithUTF8String:title_.c_str()]];
    [alert setInformativeText:[NSString stringWithUTF8String:message_.c_str()]];
    [alert setAlertStyle:NSAlertStyleInformational];

    // Add configured buttons in AppKit order (first added is rightmost / primary).
    auto add_button = [&](const std::string& label, MessageDialogResult res) {
      if (label.empty()) {
        return;
      }
      [alert addButtonWithTitle:[NSString stringWithUTF8String:label.c_str()]];
      button_results_.push_back(res);
    };
    add_button(state_.primary, MessageDialogResult::Primary);
    add_button(state_.secondary, MessageDialogResult::Secondary);
    add_button(state_.close, MessageDialogResult::Close);
    if (button_results_.empty()) {
      add_button("OK", MessageDialogResult::Close);
    }

    // Checkbox via NSAlert's native suppression button.
    if (!state_.checkbox.empty()) {
      [alert setShowsSuppressionButton:YES];
      [[alert suppressionButton]
          setTitle:[NSString stringWithUTF8String:state_.checkbox.c_str()]];
      [[alert suppressionButton]
          setState:(state_.checked ? NSControlStateValueOn : NSControlStateValueOff)];
    }

    // Optional text input and/or progress bar via accessoryView.
    input_field_ = nil;
    progress_bar_ = nil;
    if (state_.input_enabled || state_.progress != -2) {
      constexpr CGFloat kAccessoryWidth = 280.0;
      NSStackView* stack = [[NSStackView alloc] initWithFrame:NSMakeRect(0, 0, kAccessoryWidth, 0)];
      [stack setOrientation:NSUserInterfaceLayoutOrientationVertical];
      [stack setAlignment:NSLayoutAttributeLeading];
      [stack setSpacing:8.0];
      [stack setTranslatesAutoresizingMaskIntoConstraints:NO];

      CGFloat total_height = 0.0;
      if (state_.input_enabled) {
        NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, kAccessoryWidth, 24)];
        [field setStringValue:[NSString stringWithUTF8String:state_.input.c_str()]];
        [field setEditable:YES];
        [field setBezeled:YES];
        [field setTranslatesAutoresizingMaskIntoConstraints:NO];
        [[field.widthAnchor constraintEqualToConstant:kAccessoryWidth] setActive:YES];
        [stack addArrangedSubview:field];
#if !__has_feature(objc_arc)
        [field release];
#endif
        input_field_ = field;
        total_height += 24.0;
      }
      if (state_.progress != -2) {
        NSProgressIndicator* bar =
            [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(0, 0, kAccessoryWidth, 16)];
        [bar setStyle:NSProgressIndicatorStyleBar];
        [bar setMinValue:0.0];
        [bar setMaxValue:1.0];
        [bar setTranslatesAutoresizingMaskIntoConstraints:NO];
        [[bar.widthAnchor constraintEqualToConstant:kAccessoryWidth] setActive:YES];
        ApplyProgressToBar(bar, state_.progress);
        [stack addArrangedSubview:bar];
#if !__has_feature(objc_arc)
        [bar release];
#endif
        progress_bar_ = bar;
        if (total_height > 0.0) {
          total_height += 8.0;
        }
        total_height += 16.0;
      }
      [stack setFrame:NSMakeRect(0, 0, kAccessoryWidth, total_height)];
      [alert setAccessoryView:stack];
#if !__has_feature(objc_arc)
      [stack release];
#endif
    }

    [alert layout];

    // Configure Return (default) and Escape (close) key equivalents after layout
    // so NSAlert does not reset them during initial layout.
    NSArray<NSButton*>* buttons = [alert buttons];
    for (NSUInteger i = 0; i < [buttons count]; ++i) {
      [[buttons objectAtIndex:i] setKeyEquivalent:@""];
    }
    for (size_t i = 0; i < button_results_.size() && i < [buttons count]; ++i) {
      NSButton* button = [buttons objectAtIndex:i];
      if (button_results_[i] == state_.default_button) {
        [button setKeyEquivalent:@"\r"];
      } else if (button_results_[i] == MessageDialogResult::Close) {
        [button setKeyEquivalent:@"\x1b"];
      }
    }

    active_alert_ = alert;
    state_.open = true;

    if (parent_window) {
      // Non-blocking sheet attached to the parent window.
      sheet_parent_ = parent_window;
      std::shared_ptr<bool> alive = alive_;
      [alert beginSheetModalForWindow:parent_window
                    completionHandler:^(NSModalResponse returnCode) {
                      if (!*alive) {
                        return;
                      }
                      FinishDismissal(returnCode);
                    }];
      return true;
    }

    // No parent window: run application-modal.
    std::shared_ptr<bool> alive = alive_;
    NSModalResponse response = NSModalResponseCancel;
    @autoreleasepool {
      response = [alert runModal];
    }
    if (*alive) {
      FinishDismissal(response);
    }
    return true;
  }

  bool Close() {
    if (![NSThread isMainThread]) {
      __block bool result = false;
      dispatch_sync(dispatch_get_main_queue(), ^{
        result = CloseOnMainThread();
      });
      return result;
    }
    return CloseOnMainThread();
  }

  bool CloseOnMainThread() {
    if (pending_async_open_ && !state_.open) {
      pending_async_open_ = false;
      ++async_open_seq_;
      auto cb = std::move(pending_async_callback_);
      pending_async_callback_ = {};
      if (cb) {
        cb(false);
      }
      return true;
    }
    if (!state_.open || !active_alert_) {
      return false;
    }
    if (sheet_parent_) {
      [sheet_parent_ endSheet:[active_alert_ window] returnCode:NSModalResponseCancel];
      return true;
    }
    NSWindow* alert_window = [active_alert_ window];
    if (alert_window && [NSApp modalWindow] == alert_window) {
      [NSApp abortModal];
      return true;
    }
    return false;
  }

 private:
  static void RunOnMainThread(dispatch_block_t block) {
    if ([NSThread isMainThread]) {
      block();
    } else {
      dispatch_sync(dispatch_get_main_queue(), block);
    }
  }

  static void ApplyProgressToBar(NSProgressIndicator* bar, double value) {
    if (value == -2) {
      [bar stopAnimation:nil];
      [bar setHidden:YES];
      return;
    }
    [bar setHidden:NO];
    if (value == -1) {
      [bar setIndeterminate:YES];
      [bar startAnimation:nil];
    } else {
      [bar stopAnimation:nil];
      [bar setIndeterminate:NO];
      [bar setDoubleValue:std::clamp(value, 0.0, 1.0)];
    }
  }

  void FinishDismissal(NSModalResponse response) {
    if (input_field_) {
      NSString* text = [input_field_ stringValue];
      state_.input = text ? std::string([text UTF8String]) : std::string();
    }
    if (active_alert_ && [active_alert_ showsSuppressionButton] &&
        [active_alert_ suppressionButton]) {
      state_.checked = ([[active_alert_ suppressionButton] state] == NSControlStateValueOn);
    }

    const NSInteger index = response - NSAlertFirstButtonReturn;
    if (index >= 0 && static_cast<size_t>(index) < button_results_.size()) {
      state_.result = button_results_[static_cast<size_t>(index)];
    } else {
      state_.result = MessageDialogResult::Close;
    }

#if !__has_feature(objc_arc)
    [active_alert_ release];
#endif
    active_alert_ = nil;
    sheet_parent_ = nil;
    input_field_ = nil;
    progress_bar_ = nil;
    state_.open = false;

    auto cb = std::move(pending_async_callback_);
    pending_async_callback_ = {};
    if (cb) {
      cb(true);
    }
  }

  std::string title_;
  std::string message_;
  NSAlert* active_alert_;
  NSWindow* sheet_parent_;
  NSTextField* input_field_;
  NSProgressIndicator* progress_bar_;
  std::vector<MessageDialogResult> button_results_;
  std::function<void(bool)> pending_async_callback_;
  bool pending_async_open_;
  uint64_t async_open_seq_;
  std::shared_ptr<bool> alive_;
};

// MessageDialog implementation
MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>(title, message)) {
  // Set default modality to None (non-modal)
  SetModality(DialogModality::None);
}

MessageDialog::~MessageDialog() = default;

void MessageDialog::SetTitle(const std::string& title) {
  pimpl_->SetTitle(title);
}

std::string MessageDialog::GetTitle() const {
  return pimpl_->GetTitle();
}

void MessageDialog::SetMessage(const std::string& message) {
  pimpl_->SetMessage(message);
}

std::string MessageDialog::GetMessage() const {
  return pimpl_->GetMessage();
}

DialogModality MessageDialog::GetModality() const {
  return modality_;
}

void MessageDialog::SetModality(DialogModality modality) {
  modality_ = modality;
}

bool MessageDialog::Open() {
  DialogModality modality = GetModality();
  return pimpl_->Open(modality);
}

void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  pimpl_->OpenAsync(GetModality(), std::move(callback));
}

bool MessageDialog::Close() {
  return pimpl_->Close();
}

bool MessageDialog::IsExtendedSupported() { return true; }
#include "../message_dialog_extensions.inc"

}  // namespace nativeapi
