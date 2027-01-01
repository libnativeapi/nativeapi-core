#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>
#include "../../foundation/geometry.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../positioning_strategy.h"
#include "../../tray_icon.h"
#include "../../view.h"
#include "../../view_impl.h"
#include "coordinate_utils_macos.h"
#include "view_internal_macos.h"

#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#import <objc/runtime.h>

// Note: This file assumes ARC (Automatic Reference Counting) is enabled
// for proper memory management of Objective-C objects.

// Forward declarations
typedef void (^TrayIconClickedBlock)(void);
typedef void (^TrayIconRightClickedBlock)(void);
typedef void (^TrayIconDoubleClickedBlock)(void);

// Key for associated object to store tray icon ID
static const void* kTrayIconIdKey = &kTrayIconIdKey;

@interface NSStatusBarButtonTarget : NSObject
@property(nonatomic, copy) TrayIconClickedBlock left_clicked_callback_;
@property(nonatomic, copy) TrayIconRightClickedBlock right_clicked_callback_;
@property(nonatomic, copy) TrayIconDoubleClickedBlock double_clicked_callback_;
- (void)handleStatusItemEvent:(id)sender;
@end

// Holds the content view. It fills the status item's window, padding included,
// so the view covers the whole item and not just the button inside it.
// Top-left origin like every View container. Interactive controls get their own
// clicks; a click anywhere else is handed to the button's action, which turns
// it into tray icon events.
@interface NativeApiTrayContentHost : NSView
@property(nonatomic, assign) NSStatusBarButton* button;
// Called after the host changed size: the menu bar placed or re-sized the item.
@property(nonatomic, copy) void (^resized)(void);
@end

namespace nativeapi {

namespace detail {
void RegisterMacOSTrayIcon(TrayIconId id, std::shared_ptr<TrayIcon> tray);
void UnregisterMacOSTrayIcon(TrayIconId id);
}  // namespace detail

// Private implementation class
class TrayIcon::Impl {
 public:
  struct State : std::enable_shared_from_this<State> {
    struct WrapperEntry {
      TrayIcon* ptr = nullptr;
      std::shared_ptr<std::atomic<bool>> alive;
    };

    std::atomic<bool> alive_{true};
    std::mutex wrappers_mutex_;
    std::vector<WrapperEntry> wrappers_;
    size_t listening_wrapper_count_ = 0;

    std::shared_ptr<Image> image_;
    bool icon_template_ = false;
    Size icon_size_ = Size{18, 18};
    TrayIconPosition icon_position_ = TrayIconPosition::Left;
    std::optional<std::string> title_;
    std::shared_ptr<View> content_view_;
    NativeApiTrayContentHost* content_host_ = nil;
    bool laying_out_content_ = false;

    NSStatusItem* ns_status_item_ = nil;
    NSStatusBarButtonTarget* ns_status_bar_button_target_ = nil;

    TrayIconId id_ = IdAllocator::kInvalidId;
    std::shared_ptr<Menu> context_menu_;
    size_t menu_closed_listener_id_ = 0;
    bool click_handler_setup_ = false;
    ContextMenuTrigger context_menu_trigger_ = ContextMenuTrigger::None;

    struct LiveStateRegistry {
      std::mutex mutex;
      std::unordered_map<TrayIconId, std::weak_ptr<State>> items;
    };

    static LiveStateRegistry& LiveStates() {
      static auto* registry = new LiveStateRegistry();
      return *registry;
    }

    static std::shared_ptr<State> FindLiveState(TrayIconId id) {
      if (id == IdAllocator::kInvalidId) {
        return nullptr;
      }
      auto& reg = LiveStates();
      std::lock_guard<std::mutex> lock(reg.mutex);
      auto it = reg.items.find(id);
      if (it == reg.items.end()) {
        return nullptr;
      }
      return it->second.lock();
    }

    explicit State(NSStatusItem* status_item) : ns_status_item_(status_item) {
      if (ns_status_item_) {
#if !__has_feature(objc_arc)
        [ns_status_item_ retain];
#endif
        // Check if ID already exists in the associated object
        NSNumber* allocated_id = objc_getAssociatedObject(ns_status_item_, kTrayIconIdKey);
        if (allocated_id) {
          // Reuse allocated ID
          id_ = static_cast<TrayIconId>([allocated_id unsignedLongLongValue]);
        } else {
          // Allocate new ID and store it
          id_ = IdAllocator::Allocate<TrayIcon>();
          objc_setAssociatedObject(ns_status_item_, kTrayIconIdKey,
                                   [NSNumber numberWithUnsignedLongLong:id_],
                                   OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
      }
    }

    ~State() { Cleanup(); }

    void RegisterLiveState() {
      if (id_ == IdAllocator::kInvalidId) {
        return;
      }
      auto& reg = LiveStates();
      std::lock_guard<std::mutex> lock(reg.mutex);
      reg.items[id_] = weak_from_this();
    }

    void UnregisterLiveState() {
      if (id_ == IdAllocator::kInvalidId) {
        return;
      }
      auto& reg = LiveStates();
      std::lock_guard<std::mutex> lock(reg.mutex);
      auto it = reg.items.find(id_);
      if (it != reg.items.end()) {
        auto locked = it->second.lock();
        if (!locked || locked.get() == this) {
          reg.items.erase(it);
        }
      }
    }

    std::shared_ptr<std::atomic<bool>> AttachWrapper(TrayIcon* wrapper) {
      auto entry_alive = std::make_shared<std::atomic<bool>>(true);
      std::lock_guard<std::mutex> lock(wrappers_mutex_);
      wrappers_.push_back({wrapper, entry_alive});
      return entry_alive;
    }

    void DetachWrapper(TrayIcon* wrapper, const std::shared_ptr<std::atomic<bool>>& entry_alive) {
      if (entry_alive) {
        entry_alive->store(false, std::memory_order_release);
      }
      std::lock_guard<std::mutex> lock(wrappers_mutex_);
      wrappers_.erase(
          std::remove_if(wrappers_.begin(), wrappers_.end(),
                         [wrapper](const WrapperEntry& entry) { return entry.ptr == wrapper; }),
          wrappers_.end());
    }

    template <typename EventType>
    void EmitTrayEvent() {
      auto keep_alive = shared_from_this();
      const TrayIconId id = id_;
      std::vector<WrapperEntry> snapshot;
      {
        std::lock_guard<std::mutex> lock(wrappers_mutex_);
        snapshot = wrappers_;
      }
      for (const auto& entry : snapshot) {
        if (entry.alive && entry.alive->load(std::memory_order_acquire) && entry.ptr) {
          entry.ptr->Emit<EventType>(id);
        }
      }
    }

    void Cleanup() {
      alive_.store(false, std::memory_order_release);
      UnregisterLiveState();

      // Remove the menu closed listener before cleaning up
      if (context_menu_ && menu_closed_listener_id_ != 0) {
        context_menu_->RemoveListener(menu_closed_listener_id_);
        menu_closed_listener_id_ = 0;
      }

      // Clean up event handlers if they were set up
      if (click_handler_setup_) {
        CleanupEventHandlers();
      }

      // The content view's layout hook points at this State.
      DetachContentView();

      // Then clean up the status item
      if (ns_status_item_) {
        // Clear menu reference
        ns_status_item_.menu = nil;

        // Clean up associated object
        objc_setAssociatedObject(ns_status_item_, kTrayIconIdKey, nil,
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);

        [[NSStatusBar systemStatusBar] removeStatusItem:ns_status_item_];
#if !__has_feature(objc_arc)
        [ns_status_item_ release];
#endif
        ns_status_item_ = nil;
      }

      // Finally, safely clean up context_menu_ after all UI references are cleared
      if (context_menu_) {
        context_menu_.reset();
      }
    }

    // Puts image_ on the button the way the icon properties ask for. Works on a
    // copy: the NSImage belongs to the caller's Image, which may be in use
    // elsewhere (a menu item, another tray icon) at another size.
    void ApplyIcon() {
      if (!ns_status_item_ || !ns_status_item_.button) {
        return;
      }
      NSStatusBarButton* button = ns_status_item_.button;
      button.imagePosition =
          icon_position_ == TrayIconPosition::Right ? NSImageRight : NSImageLeft;

      // A content view replaces the image; image_ stays for when it is cleared.
      NSImage* source =
          image_ && !content_view_ ? (__bridge NSImage*)image_->GetNativeObject() : nil;
      if (!source) {
        [button setImage:nil];
        return;
      }

      NSImage* ns_image = [source copy];
      if (icon_size_.width > 0 && icon_size_.height > 0) {
        [ns_image setSize:NSMakeSize(icon_size_.width, icon_size_.height)];
      }
      [ns_image setTemplate:icon_template_ ? YES : NO];
      [button setImage:ns_image];
#if !__has_feature(objc_arc)
      [ns_image release];
#endif
    }

    // Puts title_ on the button, or nothing while a content view is shown.
    void ApplyTitle() {
      if (!ns_status_item_ || !ns_status_item_.button) {
        return;
      }
      NSString* title = @"";
      if (title_.has_value() && !content_view_) {
        title = [NSString stringWithUTF8String:title_->c_str()];
      }
      [ns_status_item_.button setTitle:title ?: @""];
    }

    void AttachContentView(std::shared_ptr<View> view) {
      if (!ns_status_item_ || !ns_status_item_.button) {
        return;
      }
      NSView* native = (__bridge NSView*)view->GetNativeObject();
      if (!native) {
        return;
      }
      if (auto parent = view->GetParent()) {
        parent->RemoveSubview(view);
      }

      NSStatusBarButton* button = ns_status_item_.button;
      // The button sits inset in the item's window; the window's content view is
      // the whole item.
      NSView* container = button.window.contentView ?: button;
      content_host_ = [[NativeApiTrayContentHost alloc] initWithFrame:container.bounds];
      content_host_.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
      content_host_.button = button;
      [container addSubview:content_host_];
      [content_host_ addSubview:native];
      content_view_ = std::move(view);

      // Every layout pass of the view's tree (a label's text changing, a
      // subview added, a new preferred size) sizes the item first, and so does
      // the menu bar giving the item its final height once it is placed.
      std::weak_ptr<State> weak_state = weak_from_this();
      auto& impl = ViewInternal::Of(*content_view_);
      impl.host_layout = [weak_state] {
        if (auto s = weak_state.lock()) {
          if (s->alive_.load(std::memory_order_acquire)) {
            s->LayoutContentView();
          }
        }
      };
      content_host_.resized = ^{
        if (auto s = weak_state.lock()) {
          if (s->alive_.load(std::memory_order_acquire) && s->content_view_ &&
              !s->laying_out_content_) {
            ViewInternal::Of(*s->content_view_).RelayoutTree();
          }
        }
      };
      impl.RelayoutTree();
    }

    void DetachContentView() {
      if (!content_view_) {
        return;
      }
      auto& impl = ViewInternal::Of(*content_view_);
      impl.host_layout = nullptr;
      content_host_.resized = nil;
      NSView* native = (__bridge NSView*)content_view_->GetNativeObject();
      if (native && native.superview == content_host_) {
        [native removeFromSuperview];
      }
      [content_host_ removeFromSuperview];
#if !__has_feature(objc_arc)
      [content_host_ release];
#endif
      content_host_ = nil;
      content_view_.reset();
      if (ns_status_item_) {
        ns_status_item_.length = NSVariableStatusItemLength;
      }
    }

    // Sizes the item to the content view and centres the view in the item.
    void LayoutContentView() {
      if (!content_view_ || !content_host_ || !ns_status_item_ || !ns_status_item_.button) {
        return;
      }
      laying_out_content_ = true;
      auto& impl = ViewInternal::Of(*content_view_);
      const Size preferred = content_view_->GetPreferredSize();
      const Size intrinsic = impl.IntrinsicSize();
      const double width = preferred.width > 0 ? preferred.width : intrinsic.width;

      // The item is the status item's length plus the padding the menu bar puts
      // around the button (none before macOS 26); the length asked for leaves
      // room for it so the whole item is `width` wide.
      // The window follows the length synchronously, so the padding is measured
      // after the first assignment; before the item exists there is none to see.
      NSStatusBarButton* button = ns_status_item_.button;
      auto padding = [&] {
        return std::max<CGFloat>(0, content_host_.bounds.size.width - button.frame.size.width);
      };
      ns_status_item_.length = std::max<CGFloat>(0, width - padding());
      ns_status_item_.length = std::max<CGFloat>(0, width - padding());

      // Until the item is placed its window has no height yet.
      CGFloat bar = content_host_.bounds.size.height;
      if (bar <= 0) {
        bar = [[NSStatusBar systemStatusBar] thickness];
      }
      const double height = preferred.height > 0 ? preferred.height : bar;
      // Stretched to the item's real width: the menu bar rounds the length, and
      // an item may not be narrower than its padding. A sliver left uncovered at
      // either edge would show the menu bar through it.
      const double item_width = std::max<double>(width, content_host_.bounds.size.width);
      impl.SetNativeFrame(Rectangle{0, (bar - height) / 2, item_width, height});
      laying_out_content_ = false;
    }

    bool ShouldMonitorClicks() const {
      return listening_wrapper_count_ > 0 ||
             (context_menu_ != nullptr && context_menu_trigger_ != ContextMenuTrigger::None);
    }

    void UpdateClickHandlerState() {
      if (!alive_.load(std::memory_order_acquire)) {
        return;
      }
      if (ShouldMonitorClicks()) {
        SetupEventHandlers();
      } else {
        CleanupEventHandlers();
      }
    }

    bool OpenContextMenu() {
      if (!context_menu_ || !ns_status_item_ || !ns_status_item_.button) {
        return false;
      }
      NSMenu* native_menu = (__bridge NSMenu*)context_menu_->GetNativeObject();
      if (!native_menu) {
        return false;
      }
      ns_status_item_.menu = native_menu;
      [ns_status_item_.button performClick:nil];
      return true;
    }

    void SetupEventHandlers() {
      if (click_handler_setup_) {
        return;  // Already set up
      }

      if (!ns_status_item_ || !ns_status_item_.button) {
        return;
      }

      // Create and set up button target
      ns_status_bar_button_target_ = [[NSStatusBarButtonTarget alloc] init];

      // Capture a weak_ptr<State> so the block holds a strong State reference
      // across Emit() and checks alive_ afterward, preventing UAF if a
      // listener destroys the last TrayIcon reference during dispatch.
      std::weak_ptr<State> weak_state = weak_from_this();

      ns_status_bar_button_target_.left_clicked_callback_ = ^{
        auto s = weak_state.lock();
        if (!s || !s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        s->EmitTrayEvent<TrayIconClickedEvent>();
        if (!s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        if (s->context_menu_trigger_ == ContextMenuTrigger::Clicked) {
          s->OpenContextMenu();
        }
      };

      ns_status_bar_button_target_.right_clicked_callback_ = ^{
        auto s = weak_state.lock();
        if (!s || !s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        s->EmitTrayEvent<TrayIconRightClickedEvent>();
        if (!s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        if (s->context_menu_trigger_ == ContextMenuTrigger::RightClicked) {
          s->OpenContextMenu();
        }
      };

      ns_status_bar_button_target_.double_clicked_callback_ = ^{
        auto s = weak_state.lock();
        if (!s || !s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        s->EmitTrayEvent<TrayIconDoubleClickedEvent>();
        if (!s->alive_.load(std::memory_order_acquire)) {
          return;
        }
        if (s->context_menu_trigger_ == ContextMenuTrigger::DoubleClicked) {
          s->OpenContextMenu();
        }
      };

      // Set up event handlers
      [ns_status_item_.button setTarget:ns_status_bar_button_target_];
      [ns_status_item_.button setAction:@selector(handleStatusItemEvent:)];

      // Enable right-click handling
      [ns_status_item_.button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];

      click_handler_setup_ = true;
    }

    void CleanupEventHandlers() {
      if (!click_handler_setup_) {
        return;  // Not set up
      }

      // Remove target and action first to prevent callbacks after cleanup
      if (ns_status_item_ && ns_status_item_.button) {
        [ns_status_item_.button setTarget:nil];
        [ns_status_item_.button setAction:nil];
      }

      // Clean up blocks and target
      if (ns_status_bar_button_target_) {
        ns_status_bar_button_target_.left_clicked_callback_ = nil;
        ns_status_bar_button_target_.right_clicked_callback_ = nil;
        ns_status_bar_button_target_.double_clicked_callback_ = nil;
#if !__has_feature(objc_arc)
        [ns_status_bar_button_target_ release];
#endif
        ns_status_bar_button_target_ = nil;
      }

      click_handler_setup_ = false;
    }
  };

  inline static thread_local std::shared_ptr<State> pending_wrap_state_;

  std::shared_ptr<State> state;
  TrayIcon* owner = nullptr;
  std::shared_ptr<std::atomic<bool>> wrapper_alive;
  bool is_owner = false;
  bool listening = false;

  Impl(TrayIcon* owner_tray, std::shared_ptr<State> shared_state, bool owns_registration)
      : state(std::move(shared_state)), owner(owner_tray), is_owner(owns_registration) {
    if (state) {
      wrapper_alive = state->AttachWrapper(owner);
    }
  }

  ~Impl() {
    if (state) {
      if (listening && state->listening_wrapper_count_ > 0) {
        --state->listening_wrapper_count_;
        listening = false;
      }
      state->DetachWrapper(owner, wrapper_alive);
      if (is_owner) {
        detail::UnregisterMacOSTrayIcon(state->id_);
        state->Cleanup();
      } else {
        state->UpdateClickHandlerState();
      }
    }
  }
};

TrayIcon::TrayIcon() : TrayIcon(nullptr) {}

TrayIcon::TrayIcon(const std::string& identifier) : TrayIcon(nullptr) {
  if (!identifier.empty() && pimpl_->state->ns_status_item_) {
    NSString* autosave = [[NSString alloc] initWithBytes:identifier.data()
                                                  length:identifier.size()
                                                encoding:NSUTF8StringEncoding];
    pimpl_->state->ns_status_item_.autosaveName = autosave;
#if !__has_feature(objc_arc)
    [autosave release];
#endif
  }
}

TrayIcon::TrayIcon(void* tray) {
  if (Impl::pending_wrap_state_) {
    auto state = std::move(Impl::pending_wrap_state_);
    pimpl_ = std::make_unique<Impl>(this, std::move(state), /*owns_registration=*/false);
    return;
  }

  NSStatusItem* status_item = nil;
  if (tray == nullptr) {
    // Create platform-specific NSStatusItem
    NSStatusBar* status_bar = [NSStatusBar systemStatusBar];
    status_item = [status_bar statusItemWithLength:NSVariableStatusItemLength];
    if (!status_item) {
      NATIVEAPI_LOG_ERROR("TrayIcon", "NSStatusBar statusItemWithLength returned nil");
    }
  } else {
    status_item = (__bridge NSStatusItem*)tray;
    if (NSNumber* existing_id = objc_getAssociatedObject(status_item, kTrayIconIdKey)) {
      if (auto existing_state = Impl::State::FindLiveState(
              static_cast<TrayIconId>([existing_id unsignedLongLongValue]))) {
        pimpl_ = std::make_unique<Impl>(this, std::move(existing_state),
                                        /*owns_registration=*/false);
        return;
      }
    }
  }

  auto state = std::make_shared<Impl::State>(status_item);
  state->RegisterLiveState();
  pimpl_ = std::make_unique<Impl>(this, state, /*owns_registration=*/true);

  if (state->id_ != IdAllocator::kInvalidId) {
    Impl::pending_wrap_state_ = state;
    auto manager_wrapper = std::make_shared<TrayIcon>(static_cast<void*>(nullptr));
    Impl::pending_wrap_state_.reset();
    detail::RegisterMacOSTrayIcon(state->id_, std::move(manager_wrapper));
  }
}

TrayIcon::~TrayIcon() {
  ShutdownEmitter();
}

void TrayIcon::StartEventListening() {
  if (!pimpl_->listening) {
    pimpl_->listening = true;
    ++pimpl_->state->listening_wrapper_count_;
    pimpl_->state->UpdateClickHandlerState();
  }
}

void TrayIcon::StopEventListening() {
  if (pimpl_->listening) {
    pimpl_->listening = false;
    if (pimpl_->state->listening_wrapper_count_ > 0) {
      --pimpl_->state->listening_wrapper_count_;
    }
    pimpl_->state->UpdateClickHandlerState();
  }
}

TrayIconId TrayIcon::GetId() {
  return pimpl_->state->id_;
}

std::string TrayIcon::GetIdentifier() const {
  const char* name = pimpl_->state->ns_status_item_.autosaveName.UTF8String;
  return name ? name : "";
}

void TrayIcon::SetIcon(std::shared_ptr<Image> image) {
  pimpl_->state->image_ = image;
  pimpl_->state->ApplyIcon();
}

std::shared_ptr<Image> TrayIcon::GetIcon() const {
  return pimpl_->state->image_;
}

void TrayIcon::SetIconTemplate(bool is_icon_template) {
  pimpl_->state->icon_template_ = is_icon_template;
  pimpl_->state->ApplyIcon();
}

bool TrayIcon::IsIconTemplate() const {
  return pimpl_->state->icon_template_;
}

void TrayIcon::SetIconSize(Size size) {
  pimpl_->state->icon_size_ = size;
  pimpl_->state->ApplyIcon();
}

Size TrayIcon::GetIconSize() const {
  return pimpl_->state->icon_size_;
}

void TrayIcon::SetIconPosition(TrayIconPosition position) {
  pimpl_->state->icon_position_ = position;
  pimpl_->state->ApplyIcon();
}

TrayIconPosition TrayIcon::GetIconPosition() const {
  return pimpl_->state->icon_position_;
}

void TrayIcon::SetTitle(std::optional<std::string> title) {
  pimpl_->state->title_ = std::move(title);
  pimpl_->state->ApplyTitle();
}

std::optional<std::string> TrayIcon::GetTitle() {
  if (pimpl_->state->title_.has_value() && !pimpl_->state->title_->empty()) {
    return pimpl_->state->title_;
  }
  return std::nullopt;
}

void TrayIcon::SetTooltip(std::optional<std::string> tooltip) {
  auto& st = *pimpl_->state;
  if (st.ns_status_item_ && st.ns_status_item_.button) {
    if (tooltip.has_value()) {
      NSString* tooltip_string = [NSString stringWithUTF8String:tooltip.value().c_str()];
      [st.ns_status_item_.button setToolTip:tooltip_string];
    } else {
      [st.ns_status_item_.button setToolTip:nil];
    }
  }
}

std::optional<std::string> TrayIcon::GetTooltip() {
  auto& st = *pimpl_->state;
  if (st.ns_status_item_ && st.ns_status_item_.button) {
    NSString* tooltip_string = [st.ns_status_item_.button toolTip];
    if (tooltip_string && [tooltip_string length] > 0) {
      return std::string([tooltip_string UTF8String]);
    }
  }
  return std::nullopt;
}

void TrayIcon::SetContentView(std::shared_ptr<View> view) {
  auto& st = *pimpl_->state;
  if (view == st.content_view_) {
    return;
  }
  st.DetachContentView();
  if (view) {
    st.AttachContentView(std::move(view));
  }
  st.ApplyIcon();
  st.ApplyTitle();
}

std::shared_ptr<View> TrayIcon::GetContentView() const {
  return pimpl_->state->content_view_;
}

void TrayIcon::SetContextMenu(std::shared_ptr<Menu> menu) {
  auto& st = *pimpl_->state;
  // Remove previous menu listener if it exists
  if (st.context_menu_ && st.menu_closed_listener_id_ != 0) {
    st.context_menu_->RemoveListener(st.menu_closed_listener_id_);
    st.menu_closed_listener_id_ = 0;
  }

  // Store the menu reference
  // Don't set the menu directly to the status item, as this would cause
  // macOS to take over click handling and prevent our custom click events
  // Instead, we'll show the menu manually in our click handler
  st.context_menu_ = menu;

  if (st.context_menu_) {
    std::weak_ptr<Impl::State> weak_state = st.weak_from_this();
    st.menu_closed_listener_id_ = st.context_menu_->AddListener<MenuClosedEvent>(
        [weak_state](const MenuClosedEvent& /*event*/) {
          if (auto s = weak_state.lock()) {
            if (s->ns_status_item_) {
              s->ns_status_item_.menu = nil;
            }
          }
        });
  }

  // Ensure button target/action is installed when a context menu trigger is
  // configured even if no TrayIcon event listener is attached.
  st.UpdateClickHandlerState();
}

std::shared_ptr<Menu> TrayIcon::GetContextMenu() {
  return pimpl_->state->context_menu_;
}

Rectangle TrayIcon::GetBounds() {
  Rectangle bounds = {0, 0, 0, 0};
  auto& st = *pimpl_->state;

  if (st.ns_status_item_ && st.ns_status_item_.button && st.ns_status_item_.button.window) {
    // With a content view the whole item is what the user sees and clicks.
    NSView* item = st.content_host_ ? (NSView*)st.content_host_
                                    : (NSView*)st.ns_status_item_.button;
    NSRect window_rect = [item convertRect:item.bounds toView:nil];
    NSRect screen_rect = [item.window convertRectToScreen:window_rect];

    // Flip against the primary screen ([NSScreen screens][0]), matching every
    // other coordinate conversion in this library. Do NOT use mainScreen here:
    // it is the screen of the current key window, which makes the result depend
    // on where keyboard focus happens to be on multi-display setups.
    CGPoint top_left = NSRectExt::topLeft(screen_rect);

    bounds.x = top_left.x;
    bounds.y = top_left.y;
    bounds.width = screen_rect.size.width;
    bounds.height = screen_rect.size.height;
  }

  return bounds;
}

bool TrayIcon::SetVisible(bool visible) {
  auto& st = *pimpl_->state;
  if (!st.ns_status_item_) {
    return false;
  }

  [st.ns_status_item_ setVisible:visible ? YES : NO];
  return true;
}

bool TrayIcon::IsVisible() {
  auto& st = *pimpl_->state;
  if (st.ns_status_item_) {
    return [st.ns_status_item_ isVisible] == YES;
  }
  return false;
}

bool TrayIcon::OpenContextMenu() {
  return pimpl_->state->OpenContextMenu();
}

bool TrayIcon::CloseContextMenu() {
  auto& st = *pimpl_->state;
  if (!st.context_menu_) {
    return true;  // No menu to close, consider success
  }

  // Close the context menu
  return st.context_menu_->Close();
}

void TrayIcon::SetContextMenuTrigger(ContextMenuTrigger trigger) {
  pimpl_->state->context_menu_trigger_ = trigger;
  pimpl_->state->UpdateClickHandlerState();
}

ContextMenuTrigger TrayIcon::GetContextMenuTrigger() {
  return pimpl_->state->context_menu_trigger_;
}

void TrayIcon::ConfigurePlatformDefaults() {
  SetIconSize(Size{18, 18});
  SetIconTemplate(true);
  SetContextMenuTrigger(ContextMenuTrigger::None);
}

void* TrayIcon::GetNativeObjectInternal() const {
  return (__bridge void*)pimpl_->state->ns_status_item_;
}

}  // namespace nativeapi

// Implementation of NSStatusBarButtonTarget
@implementation NSStatusBarButtonTarget

- (void)handleStatusItemEvent:(id)sender {
  NSEvent* event = [NSApp currentEvent];
  if (!event)
    return;

  // Check the type of click and call appropriate block
  if (event.type == NSEventTypeRightMouseUp ||
      (event.type == NSEventTypeLeftMouseUp &&
       (event.modifierFlags & NSEventModifierFlagControl))) {
    // Right click or Ctrl+Left click
    if (_right_clicked_callback_) {
      _right_clicked_callback_();
    }
  } else if (event.type == NSEventTypeLeftMouseUp) {
    // Check for double click
    if (event.clickCount == 2) {
      if (_double_clicked_callback_) {
        _double_clicked_callback_();
      }
    } else {
      if (_left_clicked_callback_) {
        _left_clicked_callback_();
      }
    }
  }
}

@end

@implementation NativeApiTrayContentHost

- (BOOL)isFlipped {
  return YES;
}

- (void)setFrameSize:(NSSize)size {
  const NSSize old_size = self.frame.size;
  [super setFrameSize:size];
  if (!NSEqualSizes(old_size, size) && self.resized) {
    self.resized();
  }
}

// Containers, labels and image views take no clicks of their own: the host
// takes them instead and passes them on to the button.
- (NSView*)hitTest:(NSPoint)point {
  NSView* hit = [super hitTest:point];
  if (!hit || [hit isKindOfClass:[NativeApiContainerView class]] ||
      [hit isKindOfClass:[NSImageView class]]) {
    return hit ? self : nil;
  }
  if ([hit isKindOfClass:[NSTextField class]]) {
    NSTextField* field = (NSTextField*)hit;
    if (!field.isEditable && !field.isSelectable) {
      return self;
    }
  }
  return hit;
}

// No highlight: the content view draws the whole item, and the system's
// highlight would only show around its edges.
- (void)mouseDown:(NSEvent*)event {
}

- (void)rightMouseDown:(NSEvent*)event {
}

- (void)mouseUp:(NSEvent*)event {
  [self sendButtonActionFor:event];
}

- (void)rightMouseUp:(NSEvent*)event {
  [self sendButtonActionFor:event];
}

// The button's action reads the current event to tell left, right and double
// clicks apart, as it does for a click on the button itself.
- (void)sendButtonActionFor:(NSEvent*)event {
  NSStatusBarButton* button = self.button;
  NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
  if (button && button.action && NSPointInRect(point, self.bounds)) {
    [NSApp sendAction:button.action to:button.target from:button];
  }
}

@end
