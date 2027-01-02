#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/geometry.h"
#include "menu.h"
#include "window.h"

namespace nativeapi {

class EventRequest;
class Image;
namespace detail {
class ApplicationQuitDispatch;
struct ApplicationQuitState;
struct RunningApplicationData;
}  // namespace detail

/**
 * @brief Immutable process snapshot of a running desktop application.
 *
 * Returned by Application::GetRunningApplications() and
 * AudioCapturer::GetRunningApplications(). Identifiers can repeat across
 * processes and process IDs can be reused after exit.
 */
class RunningApplication {
 public:
  ~RunningApplication();
  RunningApplication(const RunningApplication&) = delete;
  RunningApplication& operator=(const RunningApplication&) = delete;
  RunningApplication(RunningApplication&&) = delete;
  RunningApplication& operator=(RunningApplication&&) = delete;

  /** @brief Returns the operating system process ID. */
  size_t GetProcessId() const;
  /** @brief Returns the bundle ID or platform application identifier, empty if unknown. */
  std::string GetIdentifier() const;
  /** @brief Returns the localized display name when available. */
  std::string GetName() const;
  /** @brief Returns the application icon, or nullptr if unavailable. */
  std::shared_ptr<Image> GetIcon() const;
  /** @brief Returns false when this was not the foreground app or focus is unknown. */
  bool IsFrontmost() const;

 private:
  friend class Application;
  friend class AudioCapturer;
  explicit RunningApplication(detail::RunningApplicationData application);
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Resolved metadata and icon for an installed or running application.
 *
 * Returned by Application::ResolveAppMetadata(). When the target application
 * cannot be resolved, `identifier` and `name` are empty and `icon` is nullptr.
 */
struct ApplicationMetadata {
  /** Canonical platform identifier (bundle ID, executable filename, or desktop ID). */
  std::string identifier;
  /** Human-readable application display name, or empty string when unavailable. */
  std::string name;
  /** Resolved application icon, or nullptr when unavailable. */
  std::shared_ptr<Image> icon;
};

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

/**
 * @brief Application lifecycle events
 */
class ApplicationEvent : public Event {
 public:
  ApplicationEvent() = default;
  virtual ~ApplicationEvent() = default;
};

/**
 * @brief Event emitted when the application starts
 */
class ApplicationStartedEvent : public ApplicationEvent {
 public:
  ApplicationStartedEvent() = default;
  std::string GetTypeName() const override { return "ApplicationStartedEvent"; }
};

/**
 * @brief Event emitted when the application is about to exit
 */
class ApplicationExitingEvent : public ApplicationEvent {
 public:
  ApplicationExitingEvent(int exit_code) : exit_code_(exit_code) {}

  int GetExitCode() const { return exit_code_; }
  std::string GetTypeName() const override { return "ApplicationExitingEvent"; }

 private:
  int exit_code_;
};

/**
 * @brief Event emitted when the application becomes the active foreground application.
 *
 * Application activation is distinct from individual window focus, key/main
 * window status, and child control focus: switching focus between two windows
 * of this same application does not emit ApplicationDeactivatedEvent or
 * ApplicationActivatedEvent. Once transitions settle, Application::IsActive()
 * returns true.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSApplicationDidBecomeActiveNotification`.
 * - Windows: ✅ Fully supported - Emitted when the foreground window transitions
 *   from outside this process to a window belonging to this process.
 * - Linux: ✅ Fully supported - Emitted when any top-level GTK window becomes
 *   active while the application was previously inactive.
 * - Android: ❌ Not implemented - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIApplicationDidBecomeActiveNotification`.
 * - OpenHarmony: ✅ Supported - Emitted when the owning UIAbility enters the
 *   visible foreground state.
 */
class ApplicationActivatedEvent : public ApplicationEvent {
 public:
  ApplicationActivatedEvent() = default;
  std::string GetTypeName() const override { return "ApplicationActivatedEvent"; }
};

/**
 * @brief Event emitted when the application loses foreground activation.
 *
 * Emitted when foreground activation leaves this application for another
 * application or when no window of this application remains active. Switching
 * focus between two windows of this same application does not emit this event.
 * Once transitions settle, Application::IsActive() returns false.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSApplicationDidResignActiveNotification`.
 * - Windows: ✅ Fully supported - Emitted when the foreground window transitions
 *   from this process to another process or none.
 * - Linux: ✅ Fully supported - Emitted after the last active top-level GTK
 *   window becomes inactive without another window of this app taking focus.
 * - Android: ❌ Not implemented - Never emitted.
 * - iOS: ✅ Fully supported - Emitted on `UIApplicationWillResignActiveNotification`.
 * - OpenHarmony: ✅ Supported - Emitted when the owning UIAbility enters the
 *   background or is hidden at the application level.
 */
class ApplicationDeactivatedEvent : public ApplicationEvent {
 public:
  ApplicationDeactivatedEvent() = default;
  std::string GetTypeName() const override { return "ApplicationDeactivatedEvent"; }
};

/**
 * @brief Event emitted when the application receives a quit request
 *
 * Programmatic Quit() and macOS native quit queries supply a shared,
 * cancelable request. Native termination that must continue supplies a
 * noncancelable request. An existing host retains its final termination decision.
 */
class ApplicationQuitRequestedEvent : public ApplicationEvent {
 public:
  explicit ApplicationQuitRequestedEvent(std::shared_ptr<EventRequest> request = nullptr)
      : request_(std::move(request)) {}
  /**
   * @brief Gets the shared quit confirmation request.
   * @return The shared request supplied by the producer.
   */
  std::shared_ptr<EventRequest> GetRequest() const { return request_; }
  std::string GetTypeName() const override { return "ApplicationQuitRequestedEvent"; }

 private:
  std::shared_ptr<EventRequest> request_;
};

/**
 * @brief Severity threshold for NativeAPI's internal diagnostic log.
 *
 * Logging is disabled (`LogLevel::Off`) by default unless configured via
 * Application::SetLogLevel() or the `NATIVEAPI_LOG` / `NATIVEAPI_LOG_FILE`
 * environment variables.
 */
enum class LogLevel {
  /** Diagnostic logging disabled (default). */
  Off,
  /** Operation failures that produce a degraded result or caught exceptions. */
  Error,
  /** Recoverable runtime failures where the object remains usable. */
  Warning,
  /** Coarse lifecycle milestones. */
  Info,
  /** Diagnostic state changes and runtime capability fallbacks. */
  Debug,
  /** Verbose trace output. */
  Trace
};

/**
 * @brief Event emitted when the operating system's light or dark appearance changes.
 */
class ApplicationSystemBrightnessChangedEvent : public ApplicationEvent {
 public:
  explicit ApplicationSystemBrightnessChangedEvent(Brightness brightness)
      : brightness_(brightness) {}

  /**
   * @brief Gets the operating system's new appearance.
   * @return Brightness::Light or Brightness::Dark.
   */
  Brightness GetBrightness() const { return brightness_; }
  std::string GetTypeName() const override { return "ApplicationSystemBrightnessChangedEvent"; }

 private:
  Brightness brightness_;
};

/**
 * @brief Event emitted on the primary instance when a second instance launches.
 *
 * Dispatched on the main/UI thread when another process calls
 * Application::RequestSingleInstanceLock() with the same identifier while
 * this process holds the lock.
 */
class ApplicationSecondInstanceEvent : public ApplicationEvent {
 public:
  ApplicationSecondInstanceEvent(std::vector<std::string> arguments,
                                 std::string working_directory)
      : arguments_(std::move(arguments)),
        working_directory_(std::move(working_directory)) {}

  /**
   * @brief Gets the command-line arguments forwarded by the second instance.
   * @return Vector of UTF-8 argument strings.
   */
  std::vector<std::string> GetArguments() const { return arguments_; }

  /**
   * @brief Gets the working directory of the second instance when it launched.
   * @return UTF-8 working directory path, or empty string if unavailable.
   */
  std::string GetWorkingDirectory() const { return working_directory_; }

  std::string GetTypeName() const override { return "ApplicationSecondInstanceEvent"; }

 private:
  std::vector<std::string> arguments_;
  std::string working_directory_;
};

/**
 * @brief AppKit received a reopen request, for example a click on the Dock icon.
 * The host delegate keeps its normal handling. Only macOS emits this event.
 */
class ApplicationReopenedEvent : public ApplicationEvent {
 public:
  explicit ApplicationReopenedEvent(bool has_visible_windows)
      : has_visible_windows_(has_visible_windows) {}
  /** @brief Returns false if no windows were visible when the app reopened. */
  bool GetHasVisibleWindows() const { return has_visible_windows_; }
  std::string GetTypeName() const override { return "ApplicationReopenedEvent"; }

 private:
  bool has_visible_windows_;
};

/**
 * @brief Reason the operating system is ending the user session or shutting down.
 */
enum class SystemShutdownReason {
  /** Unknown or unspecified reason. */
  Unknown,
  /** System shutdown or restart. */
  Shutdown,
  /** Current user is logging off. */
  Logoff
};

/**
 * @brief Event emitted when the operating system initiates shutdown, restart, or logoff.
 *
 * - On macOS, emitted on `NSWorkspaceWillPowerOffNotification` (reports
 *   `SystemShutdownReason::Shutdown`, as AppKit does not distinguish shutdown/restart from logoff).
 * - On Windows, emitted when the hidden application monitor window receives `WM_QUERYENDSESSION`,
 *   returning `TRUE` so the operating system shutdown is not blocked.
 * - On Linux, emitted on `systemd-logind` `PrepareForShutdown(true)` (`Shutdown`) and when the
 *   current logind session `State` transitions to `"closing"` (`Logoff`).
 *
 * @note Platform availability:
 * - macOS: ✅ Supported - Emitted on `NSWorkspaceWillPowerOffNotification`
 * - Windows: ✅ Fully supported - Emitted on `WM_QUERYENDSESSION`
 * - Linux: ✅ Supported - Emitted via `systemd-logind` D-Bus signals
 * - Android: ❌ Not implemented - Never emitted
 * - iOS: ❌ Not implemented - Never emitted
 * - OpenHarmony: ❌ Not implemented - Never emitted
 */
class ApplicationSystemShutdownEvent : public ApplicationEvent {
 public:
  explicit ApplicationSystemShutdownEvent(
      SystemShutdownReason shutdown_reason = SystemShutdownReason::Unknown)
      : shutdown_reason_(shutdown_reason) {}

  /**
   * @brief Gets the reason the session or system is ending.
   * @return SystemShutdownReason::Shutdown, SystemShutdownReason::Logoff, or Unknown.
   */
  SystemShutdownReason GetShutdownReason() const { return shutdown_reason_; }
  std::string GetTypeName() const override { return "ApplicationSystemShutdownEvent"; }

 private:
  SystemShutdownReason shutdown_reason_;
};

/**
 * @brief Reason a user session changed state, such as switching accounts or locking/unlocking.
 */
enum class SystemSessionChangeReason {
  /** Unknown or unrecognized session change. */
  Unknown,
  /** Session connected to the console terminal (e.g. switched back to this user account). */
  ConsoleConnect,
  /** Session disconnected from the console terminal (e.g. switched away to another user). */
  ConsoleDisconnect,
  /** Session connected to a remote terminal (e.g. RDP). */
  RemoteConnect,
  /** Session disconnected from a remote terminal. */
  RemoteDisconnect,
  /** A user logged on to the session. */
  SessionLogon,
  /** A user logged off the session. */
  SessionLogoff,
  /** The session was locked. */
  SessionLock,
  /** The session was unlocked. */
  SessionUnlock,
  /** The session changed its remote-controlled status. */
  RemoteControl
};

/**
 * @brief Event emitted when the user session changes state, such as switching user accounts
 *        or locking and unlocking the desktop.
 *
 * - On macOS, emitted on `NSWorkspaceSessionDidBecomeActiveNotification` (`ConsoleConnect`),
 *   `NSWorkspaceSessionDidResignActiveNotification` (`ConsoleDisconnect`), and
 *   `com.apple.screenIsLocked` / `com.apple.screenIsUnlocked` (`SessionLock` / `SessionUnlock`).
 * - On Windows, emitted when the hidden application monitor window receives
 *   `WM_WTSSESSION_CHANGE` (registered via `WTSRegisterSessionNotification` for the
 *   current session).
 * - On Linux, emitted via `systemd-logind` session `Lock`/`Unlock` signals and `PropertiesChanged`
 *   (`LockedHint`, `Active`), as well as `org.freedesktop.ScreenSaver` / `org.gnome.ScreenSaver`
 *   `ActiveChanged` signals on the session bus.
 *
 * @note Platform availability:
 * - macOS: ✅ Supported - Emitted on NSWorkspace session and screen lock/unlock notifications
 * - Windows: ✅ Fully supported - Emitted on `WM_WTSSESSION_CHANGE`
 * - Linux: ✅ Supported - Emitted via `systemd-logind` and ScreenSaver D-Bus signals
 * - Android: ❌ Not implemented - Never emitted
 * - iOS: ❌ Not implemented - Never emitted
 * - OpenHarmony: ❌ Not implemented - Never emitted
 */
class ApplicationSystemSessionChangedEvent : public ApplicationEvent {
 public:
  explicit ApplicationSystemSessionChangedEvent(
      SystemSessionChangeReason session_change_reason = SystemSessionChangeReason::Unknown,
      int session_id = -1)
      : session_change_reason_(session_change_reason), session_id_(session_id) {}

  /**
   * @brief Gets the reason the user session changed.
   * @return The session change reason.
   */
  SystemSessionChangeReason GetSessionChangeReason() const { return session_change_reason_; }

  /**
   * @brief Gets the operating system session identifier, or -1 if unavailable.
   * @return Session ID reported by the platform, or -1.
   */
  int GetSessionId() const { return session_id_; }
  std::string GetTypeName() const override { return "ApplicationSystemSessionChangedEvent"; }

 private:
  SystemSessionChangeReason session_change_reason_;
  int session_id_;
};

/**
 * @brief Event emitted when another desktop application finishes launching.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWorkspaceDidLaunchApplicationNotification`
 * - Windows: ⚠️ Not monitored - Never emitted
 * - Linux: ⚠️ Not monitored - Never emitted
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ❌ Not applicable - Never emitted
 */
class RunningApplicationLaunchedEvent : public ApplicationEvent {
 public:
  explicit RunningApplicationLaunchedEvent(std::shared_ptr<RunningApplication> application)
      : application_(std::move(application)) {}

  /** @brief Gets the snapshot of the launched application. */
  std::shared_ptr<RunningApplication> GetApplication() const { return application_; }
  std::string GetTypeName() const override { return "RunningApplicationLaunchedEvent"; }

 private:
  std::shared_ptr<RunningApplication> application_;
};

/**
 * @brief Event emitted when another desktop application terminates.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Emitted on `NSWorkspaceDidTerminateApplicationNotification`
 * - Windows: ⚠️ Not monitored - Never emitted
 * - Linux: ⚠️ Not monitored - Never emitted
 * - Android: ❌ Not applicable - Never emitted
 * - iOS: ❌ Not applicable - Never emitted
 * - OpenHarmony: ❌ Not applicable - Never emitted
 */
class RunningApplicationTerminatedEvent : public ApplicationEvent {
 public:
  explicit RunningApplicationTerminatedEvent(std::shared_ptr<RunningApplication> application)
      : application_(std::move(application)) {}

  /** @brief Gets the snapshot of the terminated application. */
  std::shared_ptr<RunningApplication> GetApplication() const { return application_; }
  std::string GetTypeName() const override { return "RunningApplicationTerminatedEvent"; }

 private:
  std::shared_ptr<RunningApplication> application_;

};

/**
 * @brief Coarse three-state lifecycle phase of the application.
 *
 * Mirrors mobile scene lifecycle transitions (`Active` -> `Inactive` ->
 * `Background` -> `Active`) while remaining meaningful on desktop platforms.
 */
enum class ApplicationLifecyclePhase {
  /** Application is in the foreground and actively receiving input. */
  Active,
  /** Application is in the foreground or transitioning, not actively receiving input. */
  Inactive,
  /** Application is in the background or hidden from the screen. */
  Background
};

/**
 * @brief Severity level of an operating system memory pressure warning.
 */
enum class MemoryPressureLevel {
  /** Moderate memory pressure; release expendable caches. */
  Moderate,
  /** Low available memory; release non-essential resources aggressively. */
  Low,
  /** Critical memory pressure; imminent termination unless memory is freed. */
  Critical
};

/**
 * @brief Event emitted when the application transitions between lifecycle phases.
 *
 * On mobile platforms (Android, iOS, OpenHarmony), moving the application to
 * the background and returning to the foreground dispatches transitions in
 * `Active -> Inactive -> Background -> Active` order on the main thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Supported - Tracks NSApplication activation and hide/unhide notifications
 * - Windows: ⚠️ Partial - Tracks foreground activation (`Active` / `Inactive`)
 * - Linux: ⚠️ Partial - Tracks GTK activation (`Active` / `Inactive`)
 * - Android: ✅ Fully supported - Driven by Activity lifecycle callbacks via NativeApiHost
 * - iOS: ✅ Fully supported - Driven by UIApplication lifecycle notifications
 * - OpenHarmony: ✅ Fully supported - Driven by UIAbility lifecycle callbacks
 */
class ApplicationLifecyclePhaseChangedEvent : public ApplicationEvent {
 public:
  explicit ApplicationLifecyclePhaseChangedEvent(ApplicationLifecyclePhase phase)
      : phase_(phase) {}

  /**
   * @brief Gets the new application lifecycle phase.
   * @return The current ApplicationLifecyclePhase.
   */
  ApplicationLifecyclePhase GetPhase() const { return phase_; }
  std::string GetTypeName() const override { return "ApplicationLifecyclePhaseChangedEvent"; }

 private:
  ApplicationLifecyclePhase phase_;
};

/**
 * @brief Event emitted when the operating system warns of low available memory.
 *
 * @note Platform availability:
 * - macOS: ❌ Not implemented - Never emitted
 * - Windows: ❌ Not implemented - Never emitted
 * - Linux: ❌ Not implemented - Never emitted
 * - Android: ✅ Fully supported - Driven by ComponentCallbacks2.onTrimMemory / onLowMemory
 * - iOS: ✅ Fully supported - Emits Critical on UIApplicationDidReceiveMemoryWarningNotification
 * - OpenHarmony: ✅ Fully supported - Driven by UIAbility.onMemoryLevel
 */
class ApplicationMemoryWarningEvent : public ApplicationEvent {
 public:
  explicit ApplicationMemoryWarningEvent(MemoryPressureLevel level) : level_(level) {}

  /**
   * @brief Gets the reported memory pressure severity.
   * @return MemoryPressureLevel::Moderate, Low, or Critical.
   */
  MemoryPressureLevel GetLevel() const { return level_; }
  std::string GetTypeName() const override { return "ApplicationMemoryWarningEvent"; }

 private:
  MemoryPressureLevel level_;
};

/**
 * @brief Event emitted when the operating system's active locale changes.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Observed via NSCurrentLocaleDidChangeNotification
 * - Windows: ✅ Fully supported - Observed via WM_SETTINGCHANGE ("intl")
 * - Linux: ❌ Not implemented - Never emitted
 * - Android: ✅ Fully supported - Observed via Configuration changes
 * - iOS: ✅ Fully supported - Observed via NSCurrentLocaleDidChangeNotification
 * - OpenHarmony: ✅ Fully supported - Observed via UIAbility.onConfigurationUpdate
 */
class ApplicationLocaleChangedEvent : public ApplicationEvent {
 public:
  explicit ApplicationLocaleChangedEvent(std::string locale) : locale_(std::move(locale)) {}

  /**
   * @brief Gets the updated normalized BCP-47 system locale tag (e.g. "zh-Hans-CN", "en-US").
   * @return Normalized BCP-47 locale tag string.
   */
  std::string GetLocale() const { return locale_; }
  std::string GetTypeName() const override { return "ApplicationLocaleChangedEvent"; }

 private:
  std::string locale_;
};

/**
 * @brief Snapshot of the operating system's currently active (frontmost) application.
 *
 * Returned by Application::GetFrontmostApplication(). When the foreground
 * application cannot be determined (for example on Wayland, mobile platforms,
 * or when no window is focused), `process_id` is 0 and `identifier` and `name`
 * are empty strings.
 */
struct FrontmostApplication {
  /** Operating system process ID, or 0 when unavailable. */
  size_t process_id = 0;
  /**
   * Platform application identifier, or empty string when unavailable:
   * - macOS: bundle identifier (e.g. `com.apple.Terminal`), falling back to executable name.
   * - Windows: executable filename (e.g. `Code.exe`), or empty if inaccessible.
   * - Linux (X11): `WM_CLASS` instance name (falling back to class name or `/proc/<pid>/comm`).
   */
  std::string identifier;
  /** Human-readable application display name, or empty string when unavailable. */
  std::string name;
};

/**
 * @brief Application is a singleton class that manages the application lifecycle
 *
 * The Application class provides centralized management of application-wide state,
 * lifecycle events, and coordination between different managers. It follows the
 * singleton pattern to ensure there's only one application instance throughout
 * the application lifetime.
 *
 * Key features:
 * - Singleton pattern ensures single application instance
 * - Event-driven architecture for application lifecycle notifications
 * - Cross-platform application management
 * - Integration with existing managers (WindowManager, DisplayManager, etc.)
 * - Thread-safe access to the singleton instance
 * - Automatic cleanup of resources on destruction
 *
 * @note This class is thread-safe for singleton access, but individual operations
 *       may require additional synchronization depending on the platform implementation.
 * @note OpenHarmony hosts initialize the ArkTS UI environment, attach their owning
 * UIAbilityContext and forward actual onCreate/onForeground/onBackground/onDestroy
 * callbacks through the platform-internal application bridge. One owning UIAbility
 * is tracked per linked core/UI environment; this does not manage other Abilities
 * or forcibly kill the application's processes. Subscribe before onCreate to
 * observe ApplicationStartedEvent. State queries and appearance calls marshal
 * worker calls to the initialized UI environment.
 */
class Application : public EventEmitter<ApplicationEvent> {
 public:
  /**
   * @brief Get the singleton instance of Application
   *
   * This method provides access to the unique instance of Application using
   * the Meyer's singleton pattern. The instance is created on first call and
   * remains alive for the duration of the application. This method is thread-safe
   * and guarantees that only one instance will be created even in multi-threaded
   * environments.
   *
   * @return Reference to the singleton Application instance
   * @thread_safety This method is thread-safe
   *
   * @code
   * // Usage example:
   * auto& app = Application::GetInstance();
   * int exit_code = app.Run();
   * @endcode
   */
  static Application& GetInstance();

  /**
   * @brief Destructor
   *
   * Cleans up all resources, stops event monitoring, and performs final cleanup.
   * This is automatically called when the application terminates.
   */
  virtual ~Application();

  /**
   * @brief Read a UTF-8 variable from the current process environment.
   * Returns an empty string for a defined empty value and no value for an
   * unset or invalid name. Names cannot contain '=' or embedded NULs.
   * @note Platform availability:
   * - macOS: Process environment, including launch-time variables.
   * - Windows: Unicode process environment, case-insensitive names.
   * - Linux: Process environment.
   * - Android: Native process environment.
   * - iOS: Process environment.
   * - OpenHarmony: Native process environment.
   * - WASI: Always returns no value.
   */
  std::optional<std::string> GetEnvironmentValue(const std::string& name) const;

  /**
   * @brief Sets the runtime process application identifier.
   *
   * This sets the current process's runtime identity (such as the Windows
   * explicit AppUserModelID used for taskbar grouping and notifications),
   * which is explicitly distinct from AppInfo::GetIdentifier() (the static
   * packaged bundle or package identifier).
   *
   * Call early during startup before creating windows. Rejects empty strings,
   * strings containing embedded NUL bytes, ASCII spaces, invalid UTF-8, or
   * identifiers exceeding the platform maximum length (128 UTF-16 code units
   * on Windows).
   *
   * @param identifier Non-empty UTF-8 runtime process identifier
   *        (e.g. "Company.Product.SubProduct").
   * @return true if the runtime process identifier was applied; false if
   *         @p identifier is invalid, the OS call failed, or the platform
   *         does not support setting a runtime process identifier.
   *
   * @note Platform availability:
   * - macOS: ❌ Not supported - Runtime process identity override is not
   *   supported; always returns false.
   * - Windows: ✅ Fully supported - Calls
   *   `SetCurrentProcessExplicitAppUserModelID`.
   * - Linux: ❌ Not supported - Runtime process identity override is not
   *   supported; always returns false.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   * - WASI: ❌ Not applicable - Always returns false.
   */
  bool SetIdentifier(const std::string& identifier);

  /**
   * @brief Gets the current runtime process application identifier.
   *
   * Strictly read-only with no side effects. Distinct from
   * AppInfo::GetIdentifier(), which reports static package metadata.
   *
   * @return The current runtime process identifier (UTF-8), or an empty string
   *         when none has been set or the platform does not support it.
   * @see SetIdentifier() for platform availability.
   */
  std::string GetIdentifier() const;

  /**
   * @brief Run the application main event loop
   *
   * Starts the main event loop and blocks until Quit() stops it.
   * This method handles platform-specific event processing and coordination
   * between different managers.
   *
   * @return The exit code passed to Quit()
   * @note OpenHarmony's UIAbility owns the event loop. This method returns -1
   * without starting a nested loop; use the host lifecycle bridge instead.
   *
   * @code
   * auto& app = Application::GetInstance();
   * int exit_code = app.Run();
   * @endcode
   */
  int Run();

  /**
   * @brief Run the application with the specified window
   *
   * Starts the main event loop with the given window and blocks until
   * Quit() stops it. This method sets the window as the primary window
   * and starts the event loop.
   *
   * @param window The window to run the application with
   * @return The exit code passed to Quit(), or -1 when @p window is null
   * @note On OpenHarmony the host owns the event loop: always returns -1,
   * without changing the primary window or starting another loop.
   *
   * @code
   * auto& app = Application::GetInstance();
   * auto window = std::make_shared<Window>();
   * int exit_code = app.Run(window);
   * @endcode
   */
  int Run(std::shared_ptr<Window> window);

  /**
   * @brief Request the application to quit
   *
   * Emits ApplicationQuitRequestedEvent with a cancelable EventRequest. A
   * listener can Cancel() or Defer() it for asynchronous confirmation. Only
   * after every listener has finished and every deferred decision has accepted
   * does the event loop stop: Run()
   * returns @p exit_code after emitting ApplicationExitingEvent, and the
   * process keeps going. Windows stay open until released. Callable from any
   * thread: the request is carried over to the main thread, where the events
   * are emitted.
   * Repeated Quit() calls during confirmation share the pending request and
   * update its exit code. A cancelled request leaves the application running;
   * a later Quit() starts a fresh request. Exceptions during request dispatch
   * cancel it. A failed main-thread dispatch does not quit from a worker.
   *
   * When the loop is not Run()'s own (a host such as a Flutter runner owns
   * it), there is nothing to return to and the process ends instead, after
   * ApplicationExitingEvent: on macOS through -[NSApplication terminate:],
   * which exits with status 0 whatever @p exit_code is after the host delegate
   * allows termination (the host may cancel or defer); on Linux with
   * @p exit_code; on Windows the main thread's windows are destroyed while
   * the host's loop still runs (a Flutter view shuts its engine down then),
   * and the loop gets WM_QUIT and ends it.
   *
   * On macOS, a native AppKit quit query (Cmd+Q, Dock Quit, or an eligible
   * system request) also emits a cancelable ApplicationQuitRequestedEvent.
   * Native approval resumes the existing host's decision; the host may still
   * refuse or defer. Duplicate attempts share the pending confirmation through
   * the host's asynchronous reply. Mandatory termination only emits a
   * noncancelable request, invalidates pending votes, and continues. Allowed
   * native termination ends the process without Run() returning.
   *
   * @param exit_code The exit code to use when quitting (default: 0)
   *
   * @note Platform availability:
   * - macOS: Supported - cancelable programmatic and native quit queries, then the host decision
   * - Windows: Supported - cancelable Quit(), then the native loop stops
   * - Linux: Supported - cancelable Quit(), then the native loop stops
   * - Android: Not applicable - ignored; the Activity owns its lifecycle
   * - iOS: Not applicable - ignored; UIApplication owns its lifecycle
   * - OpenHarmony: Supported - cancelable programmatic Quit(), then public
   *   UIAbilityContext.terminateSelf() for the attached owning Ability. Actual
   *   onDestroy emits ApplicationExitingEvent; the requested code is event data,
   *   not a process exit status. Required host destruction cannot be vetoed.
   *
   * @code
   * auto& app = Application::GetInstance();
   * app.Quit(0);  // Quit with success code
   * @endcode
   */
  void Quit(int exit_code = 0);

  /**
   * @brief Check if the application is currently running
   *
   * @return true if the application is running, false otherwise
   * @note OpenHarmony reports the attached owning UIAbility's actual creation /
   * destruction state. Before lifecycle attachment or after environment cleanup
   * it returns false; a background Ability remains running.
   */
  bool IsRunning() const;

  /**
   * @brief Check if this is a single instance application
   *
   * @return true if only one instance is allowed, false otherwise
   * @note OpenHarmony reads ApplicationInfo.multiAppMode from the actual owning
   * context. Multi-instance/clone modes, missing context or failed queries return
   * false. A singleton Ability launch type alone is not treated as proof.
   */
  bool IsSingleInstance() const;

  /**
   * @brief Requests the application's single-instance lock for an identifier.
   *
   * Call early during startup before creating windows. If no other instance
   * holds the lock for @p identifier, this process acquires it, begins
   * listening for secondary launches, and returns true. Calling again with the
   * same @p identifier while already holding the lock returns true.
   *
   * If another instance already holds the lock for @p identifier, @p arguments
   * and this process's current working directory are forwarded to the primary
   * instance—which receives ApplicationSecondInstanceEvent on its main/UI
   * thread—and this call returns false so the secondary process can exit.
   *
   * @param identifier Non-empty unique identifier for the application lock
   *        (e.g. "com.example.myapp").
   * @param arguments Optional command-line arguments to forward if a primary
   *        instance is already running.
   * @return true if this process holds the single-instance lock; false if
   *         another instance already holds it, @p identifier is empty, this
   *         process already holds a lock for a different identifier, or the
   *         platform does not support single-instance locking.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Exclusive flock lock file and Unix domain socket IPC.
   * - Windows: ✅ Fully supported - Per-session named mutex and named pipe IPC;
   *   secondary instances also grant foreground focus permission to the primary.
   * - Linux: ✅ Fully supported - Exclusive flock lock file and Unix domain socket IPC
   *   (under XDG_RUNTIME_DIR, TMPDIR, or /tmp).
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false (iOS apps are single instance).
   * - OpenHarmony: ❌ Not applicable - Always returns false (managed by system multiAppMode).
   */
  bool RequestSingleInstanceLock(const std::string& identifier,
                                 const std::vector<std::string>& arguments = {});

  /**
   * @brief Checks whether this process currently holds the single-instance lock.
   *
   * @return true if RequestSingleInstanceLock() succeeded and the lock has not
   *         been released, false otherwise.
   * @see RequestSingleInstanceLock() for platform availability.
   */
  bool HasSingleInstanceLock() const;

  /**
   * @brief Releases the single-instance lock if held by this process.
   *
   * Stops listening for secondary instances and releases the OS lock so another
   * process can become the primary instance. Safe to call when no lock is held;
   * also called automatically when Application shuts down.
   *
   * @see RequestSingleInstanceLock() for platform availability.
   */
  void ReleaseSingleInstanceLock();

  /**
   * @brief Shows the application again after Hide(), and makes it active.
   *
   * The windows that Hide() took away come back where they were, and the
   * application moves to the front, as when the user picks it in the Dock.
   * Calling it on an application that is not hidden only activates it.
   *
   * @return true if the application was shown, false where the platform has no
   *         application-level hiding
   *
   * @see Hide() for platform availability.
   */
  bool Show();

  /**
   * @brief Hides the application: all of its windows at once.
   *
   * This is the system's own hiding (Cmd+H on macOS), not Window::Hide() on
   * every window: the system knows the application is hidden, so the Dock
   * offers "Show" rather than "Hide", clicking the Dock icon brings the
   * windows back, and the application that was active before gets the focus.
   * Hiding a hidden application does nothing.
   *
   * The system hides the application asynchronously: right after this call
   * IsVisible() may still return true. While the application is hidden,
   * Window::IsVisible() returns false for its windows, and Window::Show() on
   * one of them shows the whole application again.
   *
   * @return true if the application was hidden, false where the platform has no
   *         application-level hiding
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - -[NSApplication hide:], for an application
   *   without a Dock icon (SetDockIconVisible(false)) as well.
   * - Windows: ❌ Not applicable - No application-level hiding; always returns
   *   false. Hide the windows with Window::Hide().
   * - Linux: ❌ Not applicable - No application-level hiding; always returns
   *   false. Hide the windows with Window::Hide().
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ⚠️ The attached owning UIAbility uses public showAbility /
   *   hideAbility on a desktop with the status-bar capability. Add the application
   *   to the status bar first. The system hides/restores the Ability's window group;
   *   no per-window hide loop is substituted. The SDK removes the running Dock
   *   item while hidden; restore through Show, a status-icon action or a normal
   *   launcher activation. UI calls return submission status;
   *   workers wait for the SDK result. Pending requests, absent lifecycle/context,
   *   phone profiles, synchronous SDK errors and rejected worker requests return
   *   false. Actual visibility changes update IsVisible and activation events.
   */
  bool Hide();

  /**
   * @brief Checks if the application is visible, that is, not hidden.
   *
   * An application without any window on screen is still visible; only Hide(),
   * or the user hiding the application through the system (Cmd+H, the Dock
   * menu), makes this false.
   *
   * @return false while the application is hidden; always true where the
   *         platform has no application-level hiding
   *
   * @note OpenHarmony combines owning-Ability foreground/background state with
   * actual SDK application hiding. Native primary-window restoration (including
   * an external launcher restore) clears that hidden state. An ordinary per-window Hide does
   * not mark the application hidden. State changes precede activation events.
   * Before lifecycle attachment or after destruction it returns false.
   * @see Hide() for platform availability.
   */
  bool IsVisible() const;

  /**
   * @brief Set the application icon
   *
   * Sets the application icon that appears in the dock (macOS), taskbar (Windows),
   * or application list (Linux).
   *
   * @param icon_path Path to the icon file (UTF-8)
   * @return true if the icon was set successfully, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Supported - The Dock icon, from any image file NSImage reads.
   * - Windows: ⚠️ Current windows - An .ico file, set as the big (taskbar,
   *   Alt+Tab) and small (title bar) icon of every top-level window the
   *   application has now; windows created later keep the executable's icon.
   *   False when the file is no icon or there is no window yet.
   * - Linux: ✅ Supported - Updates GTK window icons. Desktop shells may prefer the installed launcher icon.
   * - Android: ❌ Not supported - Always returns false
   * - iOS: ❌ Not supported - Always returns false; the icon comes from Info.plist
   * - OpenHarmony: ⚠️ Desktop UIAbilityContext.setMissionWindowIcon updates the
   *   owning Ability's window, mission card and shortcut-bar snapshot icon. It
   *   does not change the installed launcher icon or another Ability's icon.
   *   Requires an initialized owning context and loaded main window. Images must
   *   be square, decodable and at most 128 MB as RGBA. Invalid paths/images and
   *   phone profiles return false. UI calls report submission; workers wait for
   *   SDK success. The original Image data is isolated from SDK ownership.
   */
  bool SetIcon(const std::string& icon_path);

  /**
   * @brief Set the application icon from an in-memory Image.
   *
   * Passing nullptr resets the application icon back to its platform default
   * (equivalent to ResetIcon()).
   *
   * @param image Image to display as the application icon, or nullptr to reset
   * @return true if the icon was updated, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Sets `NSApp.applicationIconImage` and refreshes `[NSApp.dockTile display]`
   * - Windows: ✅ Fully supported - Converts the Image to big/small `HICON` handles and applies via `WM_SETICON` on current top-level windows
   * - Linux: ✅ Supported - Sets GTK 3's default icon or updates GTK 4 toplevel icons where the desktop supports them
   * - Android: ❌ Not supported - Always returns false
   * - iOS: ❌ Not supported - Always returns false
   * - OpenHarmony: ⚠️ Desktop `setMissionWindowIcon` for square PixelMaps up to 128 MB RGBA
   */
  bool SetIconImage(std::shared_ptr<Image> image);

  /**
   * @brief Reset the application icon back to its default bundle or executable icon.
   *
   * @return true if the icon was reset successfully, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Sets `NSApp.applicationIconImage = nil` and refreshes `[NSApp.dockTile display]`
   * - Windows: ✅ Fully supported - Clears custom `WM_SETICON` overrides on current top-level windows and frees owned `HICON`s
   * - Linux: ✅ Supported - Clears the GTK application icon override
   * - Android: ❌ Not supported - Always returns false
   * - iOS: ❌ Not supported - Always returns false
   * - OpenHarmony: ❌ Not supported - Always returns false
   */
  bool ResetIcon();

  /**
   * @brief Sets whether closing the last window ends the application. Call on the UI thread.
   * @param is_enabled Set false to stay resident until explicit quit.
   * @return false if the policy could not be applied.
   *
   * @note Platform availability:
   * - macOS: ✅ Overrides the delegate policy. Standalone default is false.
   * - Windows: ⚠️ Controls primary-window destruction in Run(window), default true.
   * - Linux: ✅ Controls the GTK application hold for Run(window), default true.
   * - Android: ❌ Host controlled.
   * - iOS: ❌ Host controlled.
   * - OpenHarmony: ❌ Host controlled.
   */
  bool SetTerminateAfterLastWindowClosed(bool is_enabled);
  /**
   * @brief Checks whether closing the last window terminates the application.
   * @return false for resident applications and unsupported platforms.
   * @see SetTerminateAfterLastWindowClosed() for platform availability.
   */
  bool ShouldTerminateAfterLastWindowClosed() const;

  /**
   * @brief Checks whether this application is currently the active foreground application.
   *
   * This is a strictly read-only query that never activates the application or
   * steals window/control focus. It reports application-level activation rather
   * than individual window focus (`Window::IsFocused()`), key-window status
   * (`Window::IsKeyWindow()`), main-window status (`Window::IsMainWindow()`),
   * or child control focus (`View::IsFocused()`).
   *
   * Note that on macOS a non-activating panel (`Window::SetNonActivating(true)`)
   * can be the key window (`IsKeyWindow() == true`, `IsFocused() == true`) while
   * `Application::IsActive()` remains `false`. Once native activation transitions
   * settle, `IsActive()` agrees with `ApplicationActivatedEvent` and
   * `ApplicationDeactivatedEvent`.
   *
   * @return true when this application is currently active in the foreground;
   *         false when inactive or unsupported.
   *
   * @note Platform availability:
   * - macOS: ✅ AppKit activation state.
   * - Windows: ✅ Foreground window belongs to this process.
   * - Linux: ✅ At least one active GTK top-level window.
   * - Android: ✅ Active when the top Activity is resumed.
   * - iOS: ✅ Active when UIApplicationState is UIApplicationStateActive.
   * - OpenHarmony: ✅ Active when the owning UIAbility is visible in the foreground.
   */
  bool IsActive() const;

  /**
   * @brief Gets the application's current three-state lifecycle phase.
   *
   * @return Current ApplicationLifecyclePhase (`Active`, `Inactive`, or `Background`).
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Active, Inactive, or Background (when hidden)
   * - Windows: ⚠️ Partial - Active when foreground, Inactive otherwise
   * - Linux: ⚠️ Partial - Active when a GTK window is active, Inactive otherwise
   * - Android: ✅ Fully supported - Tracked via Activity lifecycle callbacks
   * - iOS: ✅ Fully supported - Mirrors UIApplication.applicationState
   * - OpenHarmony: ✅ Fully supported - Tracked via owning UIAbility lifecycle
   */
  ApplicationLifecyclePhase GetLifecyclePhase() const;

  /**
   * @brief Relinquishes application activation without hiding windows on the UI thread.
   * @return false when unsupported or called off the macOS main thread.
   *
   * @note Platform availability:
   * - macOS: ✅ Deactivates the application.
   * - Windows: ❌ Foreground activation is managed by the system.
   * - Linux: ❌ Activation is managed by the compositor.
   * - Android: ❌ Not available.
   * - iOS: ❌ Not available.
   * - OpenHarmony: ❌ Not available.
   */
  bool Deactivate();

  /**
   * @brief Show or hide the dock icon (macOS only)
   *
   * On macOS, switching to regular policy activates the app to restore its
   * menu bar. Switching to accessory policy relinquishes activation when
   * no visible, non-minimized window can become key.
   * This method has no effect on other platforms.
   *
   * @param visible true to show the dock icon, false to hide it
   * @return true if the operation succeeded, false otherwise
   */
  bool SetDockIconVisible(bool visible);

  /**
   * @brief Show a progress bar on the application's dock or taskbar icon.
   *
   * @param progress Fraction complete in the range 0.0 to 1.0. A negative
   *        value removes the progress bar; a value above 1.0 shows an
   *        indeterminate (busy) indicator where the platform supports one.
   * @return true if the progress bar was updated, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Drawn on the Dock tile.
   * - Windows: ✅ Fully supported - Shown on the taskbar button of the primary
   *   window (or the first window when no primary window is set). Values above
   *   1.0 show the marquee style.
   * - Linux: ⚠️ Partial - Sent as a com.canonical.Unity.LauncherEntry signal
   *   keyed on the desktop file named after the program name; honored by
   *   Unity, KDE Plasma, elementary and GNOME's Dash to Dock. Indeterminate is
   *   shown as full.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ❌ Not applicable - Always returns false
   * - OpenHarmony: ❌ Not applicable - Always returns false
   */
  bool SetProgressBar(double progress);

  /**
   * @brief Show a short text badge on the application's dock or taskbar icon.
   *
   * @param label Text to display, typically a count such as "3" or "99+".
   *        An empty string removes the badge. Keep it to a few characters.
   * @return true if the badge was updated, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - The Dock tile badge; any text is allowed.
   * - Windows: ✅ Fully supported - Rendered as a taskbar overlay icon on the
   *   primary window (or the first window when no primary window is set);
   *   only the first three characters fit.
   * - Linux: ⚠️ Partial - Sent as a LauncherEntry count, so the label must be
   *   an integer; other text returns false. See SetProgressBar() for which
   *   desktops honor it.
   * - Android: ❌ Not applicable - Always returns false
   * - iOS: ⚠️ Numeric count - Uses UNUserNotificationCenter.setBadgeCount on iOS 16+
   *   (or applicationIconBadgeNumber on older iOS). Accepts empty string or
   *   nonnegative integer text; other text returns false.
   * - OpenHarmony: ⚠️ Public notificationManager.setBadgeNumber updates this
   *   application's numeric launcher badge. Accepts nonnegative ASCII decimal
   *   counts through INT32_MAX and the label "99+" (count 100). Empty or "0"
   *   clears the badge; counts above 99 render as "99+". Other text returns false.
   *   UI calls report submission; workers wait for SDK success. Notification /
   *   badge settings control actual display. No notification is published and
   *   notification authorization is not requested automatically.
   */
  bool SetBadgeLabel(const std::string& label);

  /**
   * @brief Gets the current application badge label text.
   *
   * @return The current badge text, or an empty string when no badge is set
   *         or the platform does not support badges.
   * @see SetBadgeLabel() for platform availability.
   */
  std::string GetBadgeLabel() const;

  /**
   * @brief Force the light or dark appearance for the whole application.
   *
   * @param brightness The appearance to use; Brightness::System restores the
   *        operating system's setting
   * @return true if the appearance was applied, false otherwise
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Sets the NSApplication appearance, which all
   *   windows and menus inherit.
   * - Windows: ⚠️ Partial - Toggles the dark title bar and frame on every
   *   window that exists at the time of the call; windows created later are
   *   not updated. Application content is unaffected.
   * - Linux: ✅ Fully supported - Sets the GTK prefer-dark-theme setting; when
   *   switching to light while a "-dark" theme variant is active, the light
   *   variant of that theme is selected. Brightness::System restores both.
   * - Android: ✅ Supported - Uses UiModeManager.setApplicationNightMode (API 31+)
   *   or AppCompatDelegate.setDefaultNightMode when available.
   * - iOS: ✅ Supported - Sets overrideUserInterfaceStyle on connected UIWindows (iOS 13+).
   * - OpenHarmony: ✅ ApplicationContext.setColorMode() updates application
   *   resources. System restores the system mode. Requires the owning Ability's
   *   window/content to be loaded; a UIAbility-specific override takes precedence.
   *   Invalid values, missing initialized context or SDK exceptions return false.
   */
  bool SetBrightness(Brightness brightness);

  /**
   * @brief Gets the operating system's current light or dark appearance.
   *
   * This reads the system preference rather than any application override
   * applied with SetBrightness(). Subscribe to
   * ApplicationSystemBrightnessChangedEvent to observe runtime changes.
   *
   * @return Brightness::Light or Brightness::Dark when known, or
   *         Brightness::System when the platform cannot determine it.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads AppleInterfaceStyle and observes
   *   AppleInterfaceThemeChangedNotification.
   * - Windows: ✅ Fully supported - Reads HKCU AppsUseLightTheme and observes
   *   WM_SETTINGCHANGE (ImmersiveColorSet).
   * - Linux: ✅ Supported - Reads XDG Desktop Portal org.freedesktop.appearance
   *   color-scheme with GtkSettings fallback, and observes portal changes.
   * - Android: ✅ Fully supported - Reads Configuration.uiMode / UiModeManager and
   *   observes Configuration changes.
   * - iOS: ✅ Fully supported - Reads UIScreen.mainScreen.traitCollection and observes
   *   root-window trait collection changes on iOS 13+.
   * - OpenHarmony: ✅ Fully supported - Reads owning Ability context.config.colorMode
   *   and observes onConfigurationUpdate.
   */
  Brightness GetSystemBrightness() const;

  /**
   * @brief Returns normalized BCP-47 system locale tag (e.g. "zh-Hans-CN", "en-US").
   *
   * Subscribe to ApplicationLocaleChangedEvent to observe runtime changes.
   *
   * @return Normalized BCP-47 locale tag, or an empty string if unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads NSLocale preferred languages / current locale
   * - Windows: ✅ Fully supported - Reads GetUserDefaultLocaleName
   * - Linux: ✅ Supported - Reads GLib language names / POSIX locale environment variables
   * - Android: ✅ Fully supported - Reads Configuration locales / Locale.getDefault()
   * - iOS: ✅ Fully supported - Reads NSLocale preferred languages / current locale
   * - OpenHarmony: ✅ Fully supported - Reads context.config.language / @ohos.i18n
   */
  std::string GetSystemLocale() const;

  /**
   * @brief Returns priority-ordered unique normalized UI language tags.
   *
   * Applies locale-style normalization (hyphen-separated language, script, and
   * region subtags such as "zh-Hans-CN" or "en-US"), removes duplicates and
   * POSIX sentinels ("C", "POSIX"), and preserves user preference order. Falls
   * back to GetSystemLocale() when the preferred language list is empty.
   *
   * @return Priority-ordered vector of unique normalized language tags,
   *         or an empty vector if unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Reads NSLocale preferredLanguages
   * - Windows: ✅ Fully supported - Reads GetUserPreferredUILanguages(MUI_LANGUAGE_NAME)
   * - Linux: ✅ Supported - Reads GLib g_get_language_names()
   * - Android: ✅ Fully supported - Reads Configuration.getLocales() (API 24+) /
   *   Configuration.locale
   * - iOS: ✅ Fully supported - Reads NSLocale preferredLanguages
   * - OpenHarmony: ✅ Supported - Reads @ohos.i18n.System.getPreferredLanguageList()
   * - WASI: ⚠️ Fallback only - Falls back to GetSystemLocale()
   */
  std::vector<std::string> GetPreferredLanguages() const;

  /**
   * @brief Set the application menu bar
   *
   * Sets the application-wide menu bar that appears at the top of the screen.
   * This is primarily used on macOS, but may have effects on other platforms.
   *
   * @param menu Shared pointer to the menu to set as the application menu
   * @return true if the menu was set successfully, false otherwise
   */
  bool SetMenuBar(std::shared_ptr<Menu> menu);

  /**
   * @brief Get the primary window of the application
   *
   * Returns the main window of the application, if one exists.
   *
   * @return Shared pointer to the primary window, or nullptr if none exists
   * @note OpenHarmony initially discovers the attached stage's main window.
   * An explicit selection overrides it. A cleared or destroyed selection returns
   * nullptr; destruction of the owning Ability clears this primary selection.
   */
  std::shared_ptr<Window> GetPrimaryWindow() const;

  /**
   * @brief Set the primary window of the application
   *
   * Sets the main window of the application. This window will be used for
   * application-level operations and may receive special treatment from
   * the platform.
   *
   * @param window Shared pointer to the window to set as primary
   * @note On OpenHarmony nullptr explicitly clears selection; invalid native
   * wrappers are ignored. This changes application selection, not WindowStage
   * ownership or the system window type.
   */
  void SetPrimaryWindow(std::shared_ptr<Window> window);

  /**
   * @brief Get all application windows
   *
   * Returns a vector containing all windows belonging to this application.
   *
   * @return Vector of shared pointers to all application windows
   */
  std::vector<std::shared_ptr<Window>> GetAllWindows() const;

  /**
   * @brief Gets the operating system's currently frontmost (active) application.
   *
   * Returns a lightweight snapshot without requesting screen-recording or
   * accessibility permissions. When the active application cannot be
   * determined, returns a default-initialized FrontmostApplication with
   * `process_id == 0` and empty `identifier` and `name`.
   *
   * @return Snapshot of the currently active application
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Queries `NSWorkspace.sharedWorkspace.frontmostApplication`
   * - Windows: ✅ Fully supported - Queries `GetForegroundWindow()` and its owning process
   * - Linux: ⚠️ X11 only - Queries `_NET_ACTIVE_WINDOW` (`_NET_WM_PID` / `WM_CLASS`); returns empty on Wayland
   * - Android: ❌ Not applicable - Always returns an empty snapshot
   * - iOS: ❌ Not applicable - Always returns an empty snapshot
   * - OpenHarmony: ❌ Not applicable - Always returns an empty snapshot
   */
  FrontmostApplication GetFrontmostApplication() const;

  /**
   * @brief Lists currently running user-facing desktop applications.
   *
   * Does not request screen-recording or accessibility permissions.
   *
   * @return Vector of running application snapshots, or empty when unavailable
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Regular non-terminated `NSWorkspace.runningApplications` with icons
   * - Windows: ✅ Fully supported - Visible unowned top-level windows deduplicated by PID with shell icons
   * - Linux: ⚠️ X11 only - Queries `_NET_CLIENT_LIST` windows with `WM_CLASS`, `_NET_WM_PID`, and `.desktop` metadata
   * - Android: ❌ Not applicable - Always returns empty
   * - iOS: ❌ Not applicable - Always returns empty
   * - OpenHarmony: ❌ Not applicable - Always returns empty
   */
  std::vector<std::shared_ptr<RunningApplication>> GetRunningApplications() const;

  /**
   * @brief Resolves display name, canonical identifier, and icon for an application.
   *
   * Accepts a platform application identifier (such as a macOS bundle ID,
   * Windows executable filename, or Linux `.desktop` ID / `WM_CLASS`) or an
   * absolute path to an application bundle, executable, or `.desktop` file.
   *
   * @param identifier_or_path Application identifier or filesystem path (UTF-8)
   * @return Resolved ApplicationMetadata (empty fields / null icon if not found)
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Resolves via `NSWorkspace`, `NSBundle`, and `iconForFile:`
   * - Windows: ✅ Fully supported - Resolves via executable path, version info, and `SHGetFileInfoW`
   * - Linux: ✅ Supported - Resolves via XDG `.desktop` entries and system icon paths
   * - Android: ❌ Not applicable - Returns empty metadata
   * - iOS: ❌ Not applicable - Returns empty metadata
   * - OpenHarmony: ❌ Not applicable - Returns empty metadata
   */
  ApplicationMetadata ResolveAppMetadata(const std::string& identifier_or_path) const;

  /**
   * @brief Sets the minimum severity written by NativeAPI's internal logger.
   *
   * Logging is disabled (`LogLevel::Off`) by default unless enabled via the
   * `NATIVEAPI_LOG` or `NATIVEAPI_LOG_FILE` environment variables. Calling
   * this overrides any environment-variable setting for the rest of the
   * process lifetime.
   *
   * @param level Minimum log level to emit, or LogLevel::Off to disable logging
   */
  void SetLogLevel(LogLevel level);

  /**
   * @brief Gets the current minimum severity written by NativeAPI's internal logger.
   *
   * @return Current log level (`LogLevel::Off` when logging is disabled)
   */
  LogLevel GetLogLevel() const;

  /**
   * @brief Redirects NativeAPI's internal log output to a file.
   *
   * Lines are appended to the UTF-8 file path and flushed after each entry.
   * Passing an empty string closes the current log file and returns output to
   * the platform console (stderr on desktop plus OutputDebugString on Windows,
   * logcat on Android, hilog on OpenHarmony).
   *
   * @param path UTF-8 path to the log file, or an empty string to log to the console
   * @return true if the file was opened (or closed when `path` is empty), false
   *         if the file could not be opened (keeping the previous destination)
   */
  bool SetLogFile(const std::string& path);

  /**
   * @brief Gets the current log file path.
   *
   * @return UTF-8 path of the active log file, or an empty string when logging
   *         to the platform console
   */
  std::string GetLogFile() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  /**
   * @brief Private constructor to enforce singleton pattern
   *
   * Automatically initializes the Application instance and sets up platform-specific
   * event monitoring. This constructor is private to prevent direct instantiation.
   */
  Application();

  friend class detail::ApplicationQuitDispatch;
  void RequestQuit(int exit_code,
                   std::function<void(int)> stop_loop = nullptr,
                   std::shared_ptr<void> loop_owner = nullptr,
                   std::function<void(bool)> native_confirmation = nullptr);
  void PerformQuit(int exit_code);
  void InvalidateQuitRequest();
  void NotifySecondInstance(std::vector<std::string> arguments,
                            std::string working_directory);
  static std::shared_ptr<RunningApplication> MakeRunningApplication(
      detail::RunningApplicationData data);
  std::shared_ptr<detail::ApplicationQuitState> quit_state_;

  // Prevent copy construction and assignment to maintain singleton property
  Application(const Application&) = delete;
  Application& operator=(const Application&) = delete;
  Application(Application&&) = delete;
  Application& operator=(Application&&) = delete;

  /**
   * @brief Platform-specific implementation details
   *
   * Uses the PIMPL (Pointer to Implementation) idiom to hide platform-specific
   * details and reduce compilation dependencies.
   */
  class Impl;
  std::unique_ptr<Impl> pimpl_;

  /**
   * @brief Application state
   */
  bool initialized_;
  bool running_;
  int exit_code_;

  /**
   * @brief Primary application window
   */
  std::shared_ptr<Window> primary_window_;
};

/**
 * @brief Convenience function to run the application with the specified window
 *
 * This is equivalent to calling Application::GetInstance().Run(window).
 * This function provides a simple way to run an application without
 * explicitly accessing the singleton.
 *
 * @param window The window to run the application with
 * @return Exit code of the application (0 for success)
 *
 * @code
 * auto window = std::make_shared<Window>();
 * int exit_code = RunApp(window);
 * @endcode
 */
int RunApp(std::shared_ptr<Window> window);

}  // namespace nativeapi
