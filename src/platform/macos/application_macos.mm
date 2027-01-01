#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>
#include <atomic>
#include <fcntl.h>
#import <objc/runtime.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <vector>

#include "../../application.h"
#include "../shared/application_environment_posix.inl"
#include "../../application_quit_dispatch.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../running_application_internal.h"
#include "../../window_manager.h"
#include "../shared/application_mobile_utils.h"
#include "../single_instance_posix.h"
#include "application_quit_macos.h"
#include "image_macos.h"
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
#include "../../system_colors_impl.h"
#endif

@interface NativeApplicationDelegate : NSObject <NSApplicationDelegate> {
 @public
  std::shared_ptr<nativeapi::detail::MacApplicationQuitPolicy> quitPolicy;
}
@property(nonatomic, assign) nativeapi::Application* app;
// Set by Application::Quit() before it hands termination to AppKit, which
// already emitted ApplicationQuitRequestedEvent and knows the exit code.
@property(nonatomic, assign) BOOL quitRequested;
@property(nonatomic, assign) int exitCode;
@property(nonatomic, assign) BOOL usesNotifications;
// Zero inherits the host's decision. Positive terminates, negative stays resident.
@property(nonatomic, assign) NSInteger lastWindowPolicy;
@property(nonatomic, copy) void (^delegateChanged)(void);
@end

@implementation NativeApplicationDelegate

- (BOOL)applicationShouldHandleReopen:(NSApplication*)sender hasVisibleWindows:(BOOL)visible {
  if (self.app) self.app->Emit(nativeapi::ApplicationReopenedEvent(visible));
  return YES;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
  return self.lastWindowPolicy > 0;
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
  // Emit application started event
  nativeapi::ApplicationStartedEvent event;
  if (!self.usesNotifications)
    self.app->Emit(event);
}

- (void)applicationWillTerminate:(NSNotification*)notification {
  // AppKit is about to exit() the process: Run() will not return to emit this.
  try {
    if (quitPolicy)
      quitPolicy->Exiting();
    nativeapi::ApplicationExitingEvent event(
        nativeapi::detail::ApplicationQuitDispatch::ExitCode());
    if (!self.usesNotifications)
      self.app->Emit(event);
  } catch (...) {
    // A terminal observer cannot stop an already required native exit.
    NATIVEAPI_LOG_ERROR("Application", "Exception in applicationWillTerminate");
  }
}

- (void)applicationDidBecomeActive:(NSNotification*)notification {
  // Emit application activated event
  nativeapi::ApplicationActivatedEvent event;
  if (!self.usesNotifications && self.app) {
    self.app->Emit(event);
    self.app->Emit(nativeapi::ApplicationLifecyclePhaseChangedEvent(
        nativeapi::ApplicationLifecyclePhase::Active));
  }
}

- (void)applicationDidResignActive:(NSNotification*)notification {
  // Emit application deactivated event
  nativeapi::ApplicationDeactivatedEvent event;
  if (!self.usesNotifications && self.app) {
    self.app->Emit(event);
    self.app->Emit(nativeapi::ApplicationLifecyclePhaseChangedEvent(
        nativeapi::ApplicationLifecyclePhase::Inactive));
  }
}

- (void)applicationDidHide:(NSNotification*)notification {
  if (!self.usesNotifications && self.app) {
    self.app->Emit(nativeapi::ApplicationLifecyclePhaseChangedEvent(
        nativeapi::ApplicationLifecyclePhase::Background));
  }
}

- (void)applicationDidUnhide:(NSNotification*)notification {
  if (!self.usesNotifications && self.app) {
    const auto phase =
        [NSApp isActive] ? nativeapi::ApplicationLifecyclePhase::Active
                         : nativeapi::ApplicationLifecyclePhase::Inactive;
    self.app->Emit(nativeapi::ApplicationLifecyclePhaseChangedEvent(phase));
  }
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender {
  BOOL approved = self.quitRequested;
  self.quitRequested = NO;
  return quitPolicy ? quitPolicy->Ask(
                          self, sender, [] { return NSTerminateNow; }, approved)
                    : NSTerminateNow;
}

@end

// Observe the host's quit decision without replacing its delegate object or
// runtime class. Flutter uses both its class identity and its original reply to
// deliver AppLifecycleListener.onExitRequested asynchronously.
static const void* kApplicationQuitObserverKey = &kApplicationQuitObserverKey;
static thread_local Class quit_continuation_class = Nil;
static bool NativeApiInheritedQuitHook(Class candidate) {
  for (Class ancestor = class_getSuperclass(quit_continuation_class); ancestor;
       ancestor = class_getSuperclass(ancestor))
    if (ancestor == candidate)
      return true;
  return false;
}
// Add the optional methods only once per delegate class and preserve host
// behavior on unobserved instances (including a delegate that was replaced).
static void ObserveResidentPolicy(Class cls) {
  SEL last = @selector(applicationShouldTerminateAfterLastWindowClosed:);
  Method method = class_getInstanceMethod(cls, last);
  auto original = method ? reinterpret_cast<BOOL (*)(id, SEL, NSApplication*)>(
                               method_getImplementation(method)) : nullptr;
  IMP decision = imp_implementationWithBlock(^BOOL(id host, NSApplication* app) {
    NativeApplicationDelegate* observer = objc_getAssociatedObject(host, kApplicationQuitObserverKey);
    if (app.delegate == host && observer.lastWindowPolicy)
      return observer.lastWindowPolicy > 0;
    return original ? original(host, last, app) : NO;
  });
  class_replaceMethod(cls, last, decision,
      method_getTypeEncoding(class_getInstanceMethod(NativeApplicationDelegate.class, last)));

  SEL reopen = @selector(applicationShouldHandleReopen:hasVisibleWindows:);
  Method existing = class_getInstanceMethod(cls, reopen);
  auto forward = existing ? reinterpret_cast<BOOL (*)(id, SEL, NSApplication*, BOOL)>(
                                method_getImplementation(existing)) : nullptr;
  IMP handler = imp_implementationWithBlock(^BOOL(id host, NSApplication* app, BOOL visible) {
    static thread_local bool forwarding = false;
    NativeApplicationDelegate* observer = objc_getAssociatedObject(host, kApplicationQuitObserverKey);
    if (!forwarding && app.delegate == host && observer.app)
      observer.app->Emit(nativeapi::ApplicationReopenedEvent(visible));
    if (!forward) return YES;
    bool previous = forwarding;
    forwarding = true;
    @try {
      return forward(host, reopen, app, visible);
    } @finally {
      forwarding = previous;
    }
  });
  class_replaceMethod(cls, reopen, handler,
      method_getTypeEncoding(class_getInstanceMethod(NativeApplicationDelegate.class, reopen)));
}

static void NativeApiObserveHostQuit(id<NSApplicationDelegate> host,
                                     NativeApplicationDelegate* observer) {
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(host);
  if (!objc_getAssociatedObject(cls, installed_key)) {
    ObserveResidentPolicy(cls);
    SEL selector = @selector(applicationShouldTerminate:);
    Method method = class_getInstanceMethod(cls, selector);
    auto original =
        method ? reinterpret_cast<NSApplicationTerminateReply (*)(id, SEL, NSApplication*)>(
                     method_getImplementation(method))
               : nullptr;
    IMP replacement =
        imp_implementationWithBlock(^NSApplicationTerminateReply(id instance, NSApplication* app) {
          NativeApplicationDelegate* active =
              objc_getAssociatedObject(instance, kApplicationQuitObserverKey);
          if (!active || !active.app || [NSApp delegate] != instance)
            return original ? original(instance, selector, app) : NSTerminateNow;
          // Forward a superclass hook in the same original host call, while
          // keeping genuine reentrant terminate: calls in the shared policy.
          if (NativeApiInheritedQuitHook(cls))
            return original ? original(instance, selector, app) : NSTerminateNow;
          BOOL approved = active.quitRequested;
          active.quitRequested = NO;
          auto continuation = [original, instance, selector, app, cls] {
            Class previous = quit_continuation_class;
            quit_continuation_class = cls;
            @try {
              return original ? original(instance, selector, app) : NSTerminateNow;
            } @finally {
              quit_continuation_class = previous;
            }
          };
          return active->quitPolicy ? active->quitPolicy->Ask(instance, app, continuation, approved)
                                    : continuation();
        });
    const std::string encoding = std::string(@encode(NSApplicationTerminateReply)) + "@:@";
    const char* types = method ? method_getTypeEncoding(method) : encoding.c_str();
    if (!class_addMethod(cls, selector, replacement, types))
      class_replaceMethod(cls, selector, replacement, types);
    objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  objc_setAssociatedObject(host, kApplicationQuitObserverKey, observer,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static const void* kApplicationDelegateObserverKey = &kApplicationDelegateObserverKey;
static void NativeApiObserveDelegateChanges(NSApplication* app,
                                            NativeApplicationDelegate* observer) {
  static const void* installed_key = &installed_key;
  Class cls = object_getClass(app);
  if (!objc_getAssociatedObject(cls, installed_key)) {
    SEL selector = @selector(setDelegate:);
    Method method = class_getInstanceMethod(cls, selector);
    auto original = reinterpret_cast<void (*)(id, SEL, id)>(method_getImplementation(method));
    IMP replacement = imp_implementationWithBlock(^(NSApplication* instance, id delegate) {
      original(instance, selector, delegate);
      NativeApplicationDelegate* active =
          objc_getAssociatedObject(instance, kApplicationDelegateObserverKey);
      if (active.delegateChanged)
        active.delegateChanged();
    });
    if (!class_addMethod(cls, selector, replacement, method_getTypeEncoding(method)))
      class_replaceMethod(cls, selector, replacement, method_getTypeEncoding(method));
    objc_setAssociatedObject(cls, installed_key, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
  }
  objc_setAssociatedObject(app, kApplicationDelegateObserverKey, observer,
                           OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}

static int GetCurrentMacSessionId() {
  CFDictionaryRef session = CGSessionCopyCurrentDictionary();
  if (!session) {
    return -1;
  }
  int session_id = -1;
  CFTypeRef value = CFDictionaryGetValue(session, CFSTR("kCGSSessionIDKey"));
  if (!value) {
    value = CFDictionaryGetValue(session, CFSTR("kCGSSessionAuditIDKey"));
  }
  if (value && CFGetTypeID(value) == CFNumberGetTypeID()) {
    int32_t id_val = -1;
    if (CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt32Type, &id_val) &&
        id_val >= 0) {
      session_id = static_cast<int>(id_val);
    }
  }
  CFRelease(session);
  return session_id;
}

namespace nativeapi {

class Application::Impl {
 public:
  Impl(Application* app) : app_(app), delegate_(nullptr) {}
  ~Impl() {
#if !__has_feature(objc_arc)
    [notification_observers_ release];
    [workspace_observers_ release];
    [distributed_session_observers_ release];
    [delegate_hosts_ release];
#endif
  }

  bool Initialize() {
    if (delegate_)
      return true;
    // Ensure we're on the main thread
    if (![NSThread isMainThread]) {
      NATIVEAPI_LOG_ERROR("Application", "Initialize must be called on the main thread");
      return false;
    }

    // Get or create NSApplication instance
    NSApplication* ns_app = [NSApplication sharedApplication];
    if (!ns_app) {
      NATIVEAPI_LOG_ERROR("Application", "NSApplication sharedApplication returned nil");
      return false;
    }

    // A host (notably Flutter) owns its activation policy and delegate. Only a
    // standalone application needs nativeapi's defaults.
    if (!ns_app.delegate)
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

    // Create and set delegate
    delegate_ = [[NativeApplicationDelegate alloc] init];
    delegate_.app = app_;
    delegate_->quitPolicy = detail::MacApplicationQuitPolicy::Create(app_);
    if (!ns_app.delegate)
      [ns_app setDelegate:delegate_];

    return true;
  }

  int Run() {
    if (!Initialize())
      return -1;
    // Start the main event loop; Quit() stops it.
    [NSApp run];

    return app_->exit_code_;
  }

  int Run(std::shared_ptr<Window> window) {
    if (!Initialize())
      return -1;
    if (!window) {
      return -1;
    }

    // Set the window as primary window
    app_->SetPrimaryWindow(window);

    // Show the window
    window->Show();
    window->Focus();

    // Start the main event loop; Quit() stops it.
    [NSApp run];

    return app_->exit_code_;
  }

  void Quit(int exit_code) {
    if (!delegate_ && !Initialize())
      return;
    if (app_->running_) {
      // Our Run() owns the loop: stop it so Run() returns the exit code.
      // -stop: only takes effect after the loop handles one more event, so
      // post one in case the queue is empty.
      [NSApp stop:nil];
      NSEvent* wake = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                         location:NSZeroPoint
                                    modifierFlags:0
                                        timestamp:0
                                     windowNumber:0
                                          context:nil
                                          subtype:0
                                            data1:0
                                            data2:0];
      [NSApp postEvent:wake atStart:YES];
      return;
    }

    // Someone else runs the loop (a Flutter runner, a host pumping it by
    // hand): end the process the way AppKit does. -terminate: exits with
    // status 0; the exit code only reaches ApplicationExitingEvent.
    delegate_.quitRequested = YES;
    delegate_.exitCode = exit_code;
    [NSApp terminate:nil];
    // A host may cancel or defer. A later user request is a fresh request.
    delegate_.quitRequested = NO;
  }

  void RefreshDockTileIcon() {
    NSDockTile* dock_tile = [NSApp dockTile];
    if (dock_icon_view_) {
      dock_icon_view_.image = [NSApp applicationIconImage];
    }
    [dock_tile display];
  }

  bool SetIcon(const std::string& icon_path) {
    if (icon_path.empty()) {
      return false;
    }

    NSString* path = [NSString stringWithUTF8String:icon_path.c_str()];
    NSImage* icon = [[NSImage alloc] initWithContentsOfFile:path];

    if (!icon) {
      NATIVEAPI_LOG_WARN("Application", "Failed to load application icon from: " << icon_path);
      return false;
    }

    [NSApp setApplicationIconImage:icon];
#if !__has_feature(objc_arc)
    [icon release];
#endif
    RefreshDockTileIcon();
    return true;
  }

  bool SetIconImage(std::shared_ptr<Image> image) {
    if (!image) {
      return ResetIcon();
    }
    NSImage* icon = (__bridge NSImage*)image->GetNativeObject();
    if (!icon) {
      return false;
    }
    [NSApp setApplicationIconImage:icon];
    RefreshDockTileIcon();
    return true;
  }

  bool ResetIcon() {
    [NSApp setApplicationIconImage:nil];
    RefreshDockTileIcon();
    return true;
  }

  bool SetTerminateAfterLastWindowClosed(bool enabled) {
    if (![NSThread isMainThread] || !Initialize()) return false;
    delegate_.lastWindowPolicy = enabled ? 1 : -1;
    ObserveDelegate();
    return true;
  }

  bool SetDockIconVisible(bool visible) {
    if (![NSThread isMainThread] || !Initialize()) return false;
    auto previous = NSApp.activationPolicy;
    auto policy = visible ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory;
    if (policy == previous) return true;
    if (![NSApp setActivationPolicy:policy]) return false;

    auto gen_counter = dock_visibility_generation_;
    const uint64_t generation = gen_counter->fetch_add(1, std::memory_order_acq_rel) + 1;

    auto apply_activation = ^{
      if (visible) {
        if (@available(macOS 14.0, *)) {
          [NSApp activate];
        } else {
          [NSApp activateIgnoringOtherApps:YES];
        }
      } else {
        for (NSWindow* window in NSApp.windows) {
          if (window.visible && !window.miniaturized && window.canBecomeKeyWindow &&
              !(window.styleMask & NSWindowStyleMaskNonactivatingPanel)) return;
        }
        [NSApp deactivate];
      }
    };

    apply_activation();

    // AppKit often ignores activation/deactivation requested in the same
    // run-loop turn as setActivationPolicy:; re-apply on the next main-queue
    // turn unless superseded by a newer SetDockIconVisible call.
    dispatch_async(dispatch_get_main_queue(), ^{
      if (gen_counter->load(std::memory_order_acquire) != generation) return;
      if (NSApp.activationPolicy != policy) return;
      apply_activation();
    });
    return true;
  }

  bool SetProgressBar(double progress) {
    NSDockTile* dock_tile = [NSApp dockTile];

    if (progress < 0) {
      // Hand the tile back to AppKit so it shows the plain application icon.
      dock_tile.contentView = nil;
      dock_icon_view_ = nil;
      dock_progress_ = nil;
      [dock_tile display];
      return true;
    }

    if (!dock_progress_) {
      dock_icon_view_ = [[NSImageView alloc] init];
      dock_tile.contentView = dock_icon_view_;

      NSRect frame = NSMakeRect(0, 0, dock_tile.size.width, 15.0);
      dock_progress_ = [[NSProgressIndicator alloc] initWithFrame:frame];
      dock_progress_.style = NSProgressIndicatorStyleBar;
      dock_progress_.minValue = 0;
      dock_progress_.maxValue = 1;
      [dock_icon_view_ addSubview:dock_progress_];
    }
    // Re-read the icon every time so a later SetIcon() shows through.
    dock_icon_view_.image = [NSApp applicationIconImage];

    if (progress > 1) {
      dock_progress_.indeterminate = YES;
      dock_progress_.doubleValue = 1;
      [dock_progress_ startAnimation:nil];
    } else {
      [dock_progress_ stopAnimation:nil];
      dock_progress_.indeterminate = NO;
      dock_progress_.doubleValue = progress;
    }
    [dock_tile display];
    return true;
  }

  bool SetBadgeLabel(const std::string& label) {
    NSDockTile* dock_tile = [NSApp dockTile];
    dock_tile.badgeLabel = label.empty() ? nil : [NSString stringWithUTF8String:label.c_str()];
    badge_label_ = label;
    return true;
  }

  std::string GetBadgeLabel() const {
    if ([NSThread isMainThread] && NSApp) {
      @autoreleasepool {
        NSString* current = [[NSApp dockTile] badgeLabel];
        if (!current) {
          return "";
        }
        const char* utf8 = [current UTF8String];
        return utf8 ? utf8 : "";
      }
    }
    return badge_label_;
  }

  std::string GetSystemLocale() const {
    @autoreleasepool {
      NSArray<NSString*>* preferred = [NSLocale preferredLanguages];
      if (preferred.count > 0) {
        const char* utf8 = [preferred[0] UTF8String];
        if (utf8) {
          std::string normalized = detail::NormalizeBcp47Locale(utf8);
          if (!normalized.empty()) {
            return normalized;
          }
        }
      }
      NSString* identifier = [[NSLocale autoupdatingCurrentLocale] localeIdentifier];
      if (identifier) {
        const char* utf8 = [identifier UTF8String];
        if (utf8) {
          return detail::NormalizeBcp47Locale(utf8);
        }
      }
    }
    return "";
  }

  std::vector<std::string> GetPreferredLanguages() const {
    std::vector<std::string> raw;
    @autoreleasepool {
      NSArray<NSString*>* preferred = [NSLocale preferredLanguages];
      raw.reserve(preferred.count);
      for (NSString* lang in preferred) {
        const char* utf8 = [lang UTF8String];
        if (utf8) {
          raw.emplace_back(utf8);
        }
      }
    }
    auto languages = detail::NormalizePreferredLanguages(raw);
    if (!languages.empty()) {
      return languages;
    }
    return detail::NormalizePreferredLanguages({}, GetSystemLocale());
  }

  bool SetBrightness(Brightness brightness) {
    if (@available(macOS 10.14, *)) {
      NSAppearance* appearance = nil;
      switch (brightness) {
        case Brightness::Light:
          appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
          break;
        case Brightness::Dark:
          appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
          break;
        case Brightness::System:
        default:
          break;  // nil = inherit from the system
      }
      NSApp.appearance = appearance;
#ifndef NATIVEAPI_EXCLUDE_SYSTEM_COLORS
      detail::NotifySystemColorsApplicationAppearanceChanged();
#endif
      return true;
    }
    // Dark mode does not exist before 10.14, so only "light" and "system" are
    // satisfiable and they are already in effect.
    return brightness != Brightness::Dark;
  }

  Brightness GetSystemBrightness() const {
    if (@available(macOS 10.14, *)) {
      NSString* style =
          [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
      return [style isEqualToString:@"Dark"] ? Brightness::Dark : Brightness::Light;
    }
    return Brightness::Light;
  }

  bool SetMenuBar(std::shared_ptr<Menu> menu) {
    if (!menu) {
      return false;
    }

    // Get the native menu handle
    NSMenu* ns_menu = (__bridge NSMenu*)(menu->GetNativeObject());
    if (!ns_menu) {
      return false;
    }

    // Set the application menu
    [NSApp setMainMenu:ns_menu];
    // Keep native action targets and validation listeners alive with the menu.
    main_menu_ = std::move(menu);

    return true;
  }

  void StartEventMonitoring() {
    if (event_monitoring_ || (!delegate_ && !Initialize()))
      return;
    event_monitoring_ = true;
    ObserveDelegate();
    MonitorTheme();
    MonitorSystemEvents();
  }

  void ObserveDelegate() {
    if (!delegate_hosts_)
      delegate_hosts_ = [[NSHashTable alloc] initWithOptions:NSPointerFunctionsWeakMemory
                                                    capacity:1];
    delegate_.delegateChanged = ^{
      delegate_->quitPolicy->HostChanged();
      MonitorCurrentHost();
    };
    delegate_->quitPolicy->ObserveHost(NSApp.delegate);
    NativeApiObserveDelegateChanges(NSApp, delegate_);
    MonitorCurrentHost();
  }

  void MonitorTheme() {
    if (!theme_observer_) {
      last_system_brightness_ = GetSystemBrightness();
      auto* app = app_;
      theme_observer_ = [[NSDistributedNotificationCenter defaultCenter]
          addObserverForName:@"AppleInterfaceThemeChangedNotification"
                      object:nil
                       queue:NSOperationQueue.mainQueue
                  usingBlock:^(NSNotification*) {
                    Brightness current = GetSystemBrightness();
                    if (current != last_system_brightness_) {
                      last_system_brightness_ = current;
                      app->Emit<ApplicationSystemBrightnessChangedEvent>(current);
                    }
                  }];
#if !__has_feature(objc_arc)
      [theme_observer_ retain];
#endif
    }
  }

  void MonitorSystemEvents() {
    auto* app = app_;
    if (!workspace_observers_) {
      workspace_observers_ = [[NSMutableArray alloc] init];
      NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
      id power_off = [ws_center
          addObserverForName:NSWorkspaceWillPowerOffNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification*) {
                    app->Emit<ApplicationSystemShutdownEvent>(SystemShutdownReason::Shutdown);
                  }];
      [workspace_observers_ addObject:power_off];

      id session_active = [ws_center
          addObserverForName:NSWorkspaceSessionDidBecomeActiveNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification*) {
                    app->Emit<ApplicationSystemSessionChangedEvent>(
                        SystemSessionChangeReason::ConsoleConnect, GetCurrentMacSessionId());
                  }];
      [workspace_observers_ addObject:session_active];

      id session_resign = [ws_center
          addObserverForName:NSWorkspaceSessionDidResignActiveNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification*) {
                    app->Emit<ApplicationSystemSessionChangedEvent>(
                        SystemSessionChangeReason::ConsoleDisconnect, GetCurrentMacSessionId());
                  }];
      [workspace_observers_ addObject:session_resign];

      auto snapshot_from_note = [](NSNotification* note) -> std::shared_ptr<RunningApplication> {
        NSRunningApplication* running = note.userInfo[NSWorkspaceApplicationKey];
        if (!running || running.processIdentifier <= 0) {
          return nullptr;
        }
        detail::RunningApplicationData data;
        data.pid = static_cast<uint32_t>(running.processIdentifier);
        if (NSString* bid = running.bundleIdentifier; bid.length > 0) {
          data.identifier = bid.UTF8String;
        } else if (NSString* exe = running.executableURL.lastPathComponent; exe.length > 0) {
          data.identifier = exe.UTF8String;
        }
        if (NSString* name = running.localizedName; name.length > 0) {
          data.name = name.UTF8String;
        } else {
          data.name = data.identifier;
        }
        if (NSImage* icon_img = running.icon) {
          NSRect bounds = NSMakeRect(0, 0, 64, 64);
          CGImageRef cg = [icon_img CGImageForProposedRect:&bounds context:nil hints:nil];
          if (cg) {
            data.icon = CreateImageFromCGImage(cg, "PNG");
          }
        }
        NSRunningApplication* front = NSWorkspace.sharedWorkspace.frontmostApplication;
        data.frontmost = front && front.processIdentifier == running.processIdentifier;
        return Application::MakeRunningApplication(std::move(data));
      };

      id app_launched = [ws_center
          addObserverForName:NSWorkspaceDidLaunchApplicationNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification* note) {
                    @autoreleasepool {
                      if (auto snapshot = snapshot_from_note(note)) {
                        app->Emit<RunningApplicationLaunchedEvent>(std::move(snapshot));
                      }
                    }
                  }];
      [workspace_observers_ addObject:app_launched];

      id app_terminated = [ws_center
          addObserverForName:NSWorkspaceDidTerminateApplicationNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification* note) {
                    @autoreleasepool {
                      if (auto snapshot = snapshot_from_note(note)) {
                        app->Emit<RunningApplicationTerminatedEvent>(std::move(snapshot));
                      }
                    }
                  }];
      [workspace_observers_ addObject:app_terminated];
    }

    if (!distributed_session_observers_) {
      distributed_session_observers_ = [[NSMutableArray alloc] init];
      NSDistributedNotificationCenter* dist_center =
          [NSDistributedNotificationCenter defaultCenter];
      id screen_locked = [dist_center
          addObserverForName:@"com.apple.screenIsLocked"
                      object:nil
                       queue:NSOperationQueue.mainQueue
                  usingBlock:^(NSNotification*) {
                    app->Emit<ApplicationSystemSessionChangedEvent>(
                        SystemSessionChangeReason::SessionLock, GetCurrentMacSessionId());
                  }];
      [distributed_session_observers_ addObject:screen_locked];

      id screen_unlocked = [dist_center
          addObserverForName:@"com.apple.screenIsUnlocked"
                      object:nil
                       queue:NSOperationQueue.mainQueue
                  usingBlock:^(NSNotification*) {
                    app->Emit<ApplicationSystemSessionChangedEvent>(
                        SystemSessionChangeReason::SessionUnlock, GetCurrentMacSessionId());
                  }];
      [distributed_session_observers_ addObject:screen_unlocked];
    }

    if (!locale_observer_) {
      last_system_locale_ = GetSystemLocale();
      locale_observer_ = [[NSNotificationCenter defaultCenter]
          addObserverForName:NSCurrentLocaleDidChangeNotification
                      object:nil
                       queue:NSOperationQueue.mainQueue
                  usingBlock:^(NSNotification*) {
                    std::string current = GetSystemLocale();
                    if (!current.empty() && current != last_system_locale_) {
                      last_system_locale_ = current;
                      app->Emit<ApplicationLocaleChangedEvent>(std::move(current));
                    }
                  }];
#if !__has_feature(objc_arc)
      [locale_observer_ retain];
#endif
    }
  }

  void MonitorCurrentHost() {
    id<NSApplicationDelegate> host = [NSApp delegate];
    if (!host || host == delegate_)
      return;
    if (![delegate_hosts_ containsObject:host]) {
      [delegate_hosts_ addObject:host];
      NativeApiObserveHostQuit(host, delegate_);
      delegate_->quitPolicy->ObserveHost(host);
    }
    if (!event_monitoring_ || notification_observers_)
      return;
    notification_observers_ = [[NSMutableArray alloc] init];
    delegate_.usesNotifications = YES;
    auto* app = app_;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    for (NSNotificationName name in @[
           NSApplicationDidFinishLaunchingNotification, NSApplicationDidBecomeActiveNotification,
           NSApplicationDidResignActiveNotification, NSApplicationDidHideNotification,
           NSApplicationDidUnhideNotification, NSApplicationWillTerminateNotification
         ]) {
      id token = [center
          addObserverForName:name
                      object:NSApp
                       queue:nil
                  usingBlock:^(NSNotification* note) {
                    if ([note.name isEqualToString:NSApplicationDidFinishLaunchingNotification]) {
                      app->Emit<ApplicationStartedEvent>();
                    } else if ([note.name isEqualToString:NSApplicationDidBecomeActiveNotification]) {
                      app->Emit<ApplicationActivatedEvent>();
                      app->Emit<ApplicationLifecyclePhaseChangedEvent>(
                          ApplicationLifecyclePhase::Active);
                    } else if ([note.name isEqualToString:NSApplicationDidResignActiveNotification]) {
                      app->Emit<ApplicationDeactivatedEvent>();
                      app->Emit<ApplicationLifecyclePhaseChangedEvent>(
                          ApplicationLifecyclePhase::Inactive);
                    } else if ([note.name isEqualToString:NSApplicationDidHideNotification]) {
                      app->Emit<ApplicationLifecyclePhaseChangedEvent>(
                          ApplicationLifecyclePhase::Background);
                    } else if ([note.name isEqualToString:NSApplicationDidUnhideNotification]) {
                      const auto phase = [NSApp isActive] ? ApplicationLifecyclePhase::Active
                                                          : ApplicationLifecyclePhase::Inactive;
                      app->Emit<ApplicationLifecyclePhaseChangedEvent>(phase);
                    } else {
                      try {
                        delegate_->quitPolicy->Exiting();
                        app->Emit<ApplicationExitingEvent>(app->exit_code_);
                      } catch (...) {
                        // Preserve the host's mandatory termination notification.
                        NATIVEAPI_LOG_ERROR("Application",
                                            "Exception in applicationWillTerminate notification");
                      }
                    }
                  }];
      [notification_observers_ addObject:token];
    }
  }

  void StopEventMonitoring() {
    event_monitoring_ = false;
    if (locale_observer_) {
      [[NSNotificationCenter defaultCenter] removeObserver:locale_observer_];
#if !__has_feature(objc_arc)
      [locale_observer_ release];
#endif
      locale_observer_ = nil;
    }
    if (theme_observer_) {
      [[NSDistributedNotificationCenter defaultCenter] removeObserver:theme_observer_];
#if !__has_feature(objc_arc)
      [theme_observer_ release];
#endif
      theme_observer_ = nil;
    }
    if (workspace_observers_) {
      NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];
      for (id token in workspace_observers_)
        [ws_center removeObserver:token];
#if !__has_feature(objc_arc)
      [workspace_observers_ release];
#endif
      workspace_observers_ = nil;
    }
    if (distributed_session_observers_) {
      NSDistributedNotificationCenter* dist_center =
          [NSDistributedNotificationCenter defaultCenter];
      for (id token in distributed_session_observers_)
        [dist_center removeObserver:token];
#if !__has_feature(objc_arc)
      [distributed_session_observers_ release];
#endif
      distributed_session_observers_ = nil;
    }
    for (id token in notification_observers_)
      [NSNotificationCenter.defaultCenter removeObserver:token];
#if !__has_feature(objc_arc)
    [notification_observers_ release];
#endif
    notification_observers_ = nil;
    delegate_.usesNotifications = NO;
  }

  void CleanupEventMonitoring() {
    StopEventMonitoring();
    delegate_.delegateChanged = nil;
    if (objc_getAssociatedObject(NSApp, kApplicationDelegateObserverKey) == delegate_)
      objc_setAssociatedObject(NSApp, kApplicationDelegateObserverKey, nil,
                               OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    for (id host in delegate_hosts_)
      if (objc_getAssociatedObject(host, kApplicationQuitObserverKey) == delegate_)
        objc_setAssociatedObject(host, kApplicationQuitObserverKey, nil,
                                 OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    // Clean up macOS-specific event monitoring
    single_instance_.ReleaseLock();

    if (delegate_) {
      // Do not erase a delegate a host installed after nativeapi initialized.
      if ([NSApp delegate] == delegate_)
        [NSApp setDelegate:nil];
      delegate_->quitPolicy->Shutdown();
      delegate_.app = nullptr;
#if !__has_feature(objc_arc)
      [delegate_ release];
#endif
      delegate_ = nil;
    }
  }

  bool RequestSingleInstanceLock(const std::string& identifier,
                                 const std::vector<std::string>& arguments) {
    return single_instance_.RequestLock(
        identifier, arguments,
        [this](std::vector<std::string> args, std::string cwd) {
          app_->NotifySecondInstance(std::move(args), std::move(cwd));
        });
  }

  bool HasSingleInstanceLock() const { return single_instance_.HasLock(); }

  void ReleaseSingleInstanceLock() { single_instance_.ReleaseLock(); }

 private:
  Application* app_;
  NativeApplicationDelegate* delegate_;
  bool event_monitoring_ = false;
  NSMutableArray* notification_observers_ = nil;
  NSMutableArray* workspace_observers_ = nil;
  NSMutableArray* distributed_session_observers_ = nil;
  id theme_observer_ = nil;
  id locale_observer_ = nil;
  Brightness last_system_brightness_ = Brightness::System;
  std::string last_system_locale_;
  std::string badge_label_;
  NSHashTable* delegate_hosts_ = nil;
  detail::SingleInstancePosix single_instance_;
  std::shared_ptr<Menu> main_menu_;
  NSImageView* dock_icon_view_ = nil;
  NSProgressIndicator* dock_progress_ = nil;
  std::shared_ptr<std::atomic<uint64_t>> dock_visibility_generation_ =
      std::make_shared<std::atomic<uint64_t>>(0);
};

Application::Application()
    : initialized_(true), running_(false), exit_code_(0), pimpl_(std::make_unique<Impl>(this)) {
  // A binding may first create this singleton from a Flutter/Dart worker.
  // AppKit initialization belongs to UI and must not be silently lost.
  auto initialize =
      CreateGuardedCallback<>(std::function<void()>([this] { pimpl_->Initialize(); }));
  if ([NSThread isMainThread])
    initialize();
  else
    (void)RunOnMainThread(std::move(initialize));

  // Emit application started event
  Emit<ApplicationStartedEvent>();
}

Application::~Application() {
  ReleaseSingleInstanceLock();
  ShutdownEmitter();
  InvalidateQuitRequest();
  // Clean up platform-specific event monitoring
  pimpl_->CleanupEventMonitoring();
}

int Application::Run() {
  running_ = true;
  exit_code_ = 0;

  // Start the platform-specific main event loop
  int result = pimpl_->Run();

  running_ = false;

  // Emit exit event
  Emit<ApplicationExitingEvent>(result);

  return result;
}

int Application::Run(std::shared_ptr<Window> window) {
  if (!window) {
    return -1;  // Invalid window
  }

  running_ = true;
  exit_code_ = 0;

  // Start the platform-specific main event loop with window
  int result = pimpl_->Run(window);

  running_ = false;

  // Emit exit event
  Emit<ApplicationExitingEvent>(result);

  return result;
}

void Application::Quit(int exit_code) {
  RequestQuit(exit_code);
}

void Application::PerformQuit(int exit_code) {
  pimpl_->Quit(exit_code);
}

void Application::StartEventListening() {
  auto update = CreateGuardedCallback<>(std::function<void()>([this] {
    if (pimpl_ && GetTotalListenerCount() > 0)
      pimpl_->StartEventMonitoring();
  }));
  if (IsMainThread())
    update();
  else
    (void)RunOnMainThread(std::move(update));
}

void Application::StopEventListening() {
  auto update = CreateGuardedCallback<>(std::function<void()>([this] {
    if (pimpl_ && GetTotalListenerCount() == 0)
      pimpl_->StopEventMonitoring();
  }));
  if (IsMainThread())
    update();
  else
    (void)RunOnMainThread(std::move(update));
}

bool Application::IsRunning() const {
  // The plain Dart UI handoff queries this before it starts pumping AppKit.
  // Complete a worker-created singleton now, without waiting for that pump.
  if ([NSThread isMainThread])
    pimpl_->Initialize();
  return running_;
}

bool Application::IsSingleInstance() const {
  return HasSingleInstanceLock();
}

bool Application::RequestSingleInstanceLock(const std::string& identifier,
                                            const std::vector<std::string>& arguments) {
  return pimpl_->RequestSingleInstanceLock(identifier, arguments);
}

bool Application::HasSingleInstanceLock() const {
  return pimpl_->HasSingleInstanceLock();
}

void Application::ReleaseSingleInstanceLock() {
  pimpl_->ReleaseSingleInstanceLock();
}

bool Application::SetIdentifier(const std::string&) {
  return false;
}

std::string Application::GetIdentifier() const {
  return "";
}

bool Application::Show() {
  // unhide: brings the hidden windows back and activates the application; an
  // application that is not hidden is only brought to the front.
  [NSApp unhide:nil];
  [NSApp activateIgnoringOtherApps:YES];
  return true;
}

bool Application::Hide() {
  [NSApp hide:nil];
  return true;
}

bool Application::IsVisible() const {
  return ![NSApp isHidden];
}

bool Application::SetIcon(const std::string& icon_path) {
  return pimpl_->SetIcon(icon_path);
}

bool Application::SetIconImage(std::shared_ptr<Image> image) {
  return pimpl_->SetIconImage(std::move(image));
}

bool Application::ResetIcon() {
  return pimpl_->ResetIcon();
}

bool Application::SetTerminateAfterLastWindowClosed(bool is_enabled) {
  return pimpl_->SetTerminateAfterLastWindowClosed(is_enabled);
}

bool Application::ShouldTerminateAfterLastWindowClosed() const {
  if (![NSThread isMainThread]) return false;
  id<NSApplicationDelegate> host = NSApp.delegate;
  return [host respondsToSelector:@selector(applicationShouldTerminateAfterLastWindowClosed:)] &&
         [host applicationShouldTerminateAfterLastWindowClosed:NSApp];
}

bool Application::IsActive() const {
  return [NSThread isMainThread] && NSApp.active;
}

ApplicationLifecyclePhase Application::GetLifecyclePhase() const {
  if (![NSThread isMainThread] || !NSApp) {
    return ApplicationLifecyclePhase::Inactive;
  }
  if ([NSApp isHidden]) {
    return ApplicationLifecyclePhase::Background;
  }
  return [NSApp isActive] ? ApplicationLifecyclePhase::Active
                          : ApplicationLifecyclePhase::Inactive;
}

bool Application::Deactivate() {
  if (![NSThread isMainThread] || !NSApp) return false;
  [NSApp deactivate];
  return true;
}

bool Application::SetDockIconVisible(bool visible) {
  return pimpl_->SetDockIconVisible(visible);
}

bool Application::SetProgressBar(double progress) {
  return pimpl_->SetProgressBar(progress);
}

bool Application::SetBadgeLabel(const std::string& label) {
  return pimpl_->SetBadgeLabel(label);
}

std::string Application::GetBadgeLabel() const {
  return pimpl_->GetBadgeLabel();
}

bool Application::SetBrightness(Brightness brightness) {
  return pimpl_->SetBrightness(brightness);
}

Brightness Application::GetSystemBrightness() const {
  return pimpl_->GetSystemBrightness();
}

std::string Application::GetSystemLocale() const {
  return pimpl_->GetSystemLocale();
}

std::vector<std::string> Application::GetPreferredLanguages() const {
  return pimpl_->GetPreferredLanguages();
}

bool Application::SetMenuBar(std::shared_ptr<Menu> menu) {
  return pimpl_->SetMenuBar(menu);
}

std::shared_ptr<Window> Application::GetPrimaryWindow() const {
  return primary_window_;
}

void Application::SetPrimaryWindow(std::shared_ptr<Window> window) {
  primary_window_ = window;
}

std::vector<std::shared_ptr<Window>> Application::GetAllWindows() const {
  auto& window_manager = WindowManager::GetInstance();
  return window_manager.GetAll();
}

FrontmostApplication Application::GetFrontmostApplication() const {
  FrontmostApplication info;
  @autoreleasepool {
    NSRunningApplication* app = [[NSWorkspace sharedWorkspace] frontmostApplication];
    if (!app) {
      return info;
    }
    const pid_t pid = app.processIdentifier;
    if (pid > 0) {
      info.process_id = static_cast<size_t>(pid);
    }
    NSString* bundle_id = app.bundleIdentifier;
    if (bundle_id.length > 0) {
      info.identifier = bundle_id.UTF8String;
    } else if (NSString* executable = app.executableURL.lastPathComponent; executable.length > 0) {
      info.identifier = executable.UTF8String;
    }
    NSString* localized_name = app.localizedName;
    if (localized_name.length > 0) {
      info.name = localized_name.UTF8String;
    } else {
      info.name = info.identifier;
    }
  }
  return info;
}

std::vector<std::shared_ptr<RunningApplication>> Application::GetRunningApplications() const {
  std::vector<std::shared_ptr<RunningApplication>> result;
  @autoreleasepool {
    NSWorkspace* workspace = NSWorkspace.sharedWorkspace;
    const pid_t front = workspace.frontmostApplication.processIdentifier;
    for (NSRunningApplication* app in workspace.runningApplications) {
      if (app.activationPolicy != NSApplicationActivationPolicyRegular || app.terminated ||
          app.processIdentifier <= 0) {
        continue;
      }
      @autoreleasepool {
        detail::RunningApplicationData data;
        data.pid = static_cast<uint32_t>(app.processIdentifier);
        if (NSString* bid = app.bundleIdentifier; bid.length > 0) {
          data.identifier = bid.UTF8String;
        } else if (NSString* exe = app.executableURL.lastPathComponent; exe.length > 0) {
          data.identifier = exe.UTF8String;
        }
        if (NSString* name = app.localizedName; name.length > 0) {
          data.name = name.UTF8String;
        } else {
          data.name = data.identifier;
        }
        if (NSImage* icon_img = app.icon) {
          NSRect bounds = NSMakeRect(0, 0, 64, 64);
          CGImageRef cg = [icon_img CGImageForProposedRect:&bounds context:nil hints:nil];
          if (cg) {
            data.icon = CreateImageFromCGImage(cg, "PNG");
          }
        }
        data.frontmost = (app.processIdentifier == front);
        result.push_back(MakeRunningApplication(std::move(data)));
      }
    }
  }
  return result;
}

ApplicationMetadata Application::ResolveAppMetadata(const std::string& identifier_or_path) const {
  ApplicationMetadata meta;
  if (identifier_or_path.empty()) {
    return meta;
  }
  @autoreleasepool {
    NSString* input = [NSString stringWithUTF8String:identifier_or_path.c_str()];
    if (!input.length) {
      return meta;
    }
    NSFileManager* fm = [NSFileManager defaultManager];
    NSWorkspace* ws = [NSWorkspace sharedWorkspace];
    NSURL* app_url = nil;

    NSString* expanded = [input stringByExpandingTildeInPath];
    if ([expanded hasPrefix:@"/"] && [fm fileExistsAtPath:expanded]) {
      app_url = [NSURL fileURLWithPath:expanded];
    } else {
      app_url = [ws URLForApplicationWithBundleIdentifier:input];
    }

    if (app_url) {
      NSBundle* bundle = [NSBundle bundleWithURL:app_url];
      if (bundle.bundleIdentifier.length > 0) {
        meta.identifier = bundle.bundleIdentifier.UTF8String;
      } else {
        meta.identifier = identifier_or_path;
      }

      NSString* display_name = [bundle objectForInfoDictionaryKey:@"CFBundleDisplayName"];
      if (![display_name isKindOfClass:[NSString class]] || display_name.length == 0) {
        display_name = [bundle objectForInfoDictionaryKey:@"CFBundleName"];
      }
      if (![display_name isKindOfClass:[NSString class]] || display_name.length == 0) {
        display_name = [fm displayNameAtPath:app_url.path];
        if ([display_name hasSuffix:@".app"]) {
          display_name = [display_name stringByDeletingPathExtension];
        }
      }
      if (display_name.length > 0) {
        meta.name = display_name.UTF8String;
      } else {
        meta.name = meta.identifier;
      }

      NSImage* icon_img = [ws iconForFile:app_url.path];
      if (icon_img) {
        NSRect bounds = NSMakeRect(0, 0, 64, 64);
        CGImageRef cg = [icon_img CGImageForProposedRect:&bounds context:nil hints:nil];
        if (cg) {
          meta.icon = CreateImageFromCGImage(cg, "PNG");
        }
      }
      return meta;
    }

    // Fallback: match against currently running applications by bundle ID or name.
    for (NSRunningApplication* app in ws.runningApplications) {
      if ((app.bundleIdentifier && [app.bundleIdentifier isEqualToString:input]) ||
          (app.localizedName && [app.localizedName isEqualToString:input])) {
        if (app.bundleIdentifier.length > 0) {
          meta.identifier = app.bundleIdentifier.UTF8String;
        } else if (app.executableURL.lastPathComponent.length > 0) {
          meta.identifier = app.executableURL.lastPathComponent.UTF8String;
        }
        if (app.localizedName.length > 0) {
          meta.name = app.localizedName.UTF8String;
        } else {
          meta.name = meta.identifier;
        }
        if (NSImage* icon_img = app.icon) {
          NSRect bounds = NSMakeRect(0, 0, 64, 64);
          CGImageRef cg = [icon_img CGImageForProposedRect:&bounds context:nil hints:nil];
          if (cg) {
            meta.icon = CreateImageFromCGImage(cg, "PNG");
          }
        }
        return meta;
      }
    }
  }
  return meta;
}

}  // namespace nativeapi
