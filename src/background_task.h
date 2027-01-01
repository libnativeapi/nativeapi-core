#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace nativeapi {

/**
 * @brief Opaque identifier for an active transient background task lease.
 *
 * Non-zero values identify an active lease acquired via
 * BackgroundTaskManager::BeginTask(). Zero represents an invalid or failed
 * task request.
 */
typedef uint64_t BackgroundTaskId;

/**
 * @brief Manages short-lived process suspension-deferral leases when an
 * application transitions to the background or performs critical flush work.
 *
 * Mobile operating systems typically freeze backgrounded processes within
 * seconds. BackgroundTaskManager requests a transient OS lease (typically
 * 30s on iOS and up to 180s on Android/OpenHarmony) so the application can
 * finish in-flight database flushes, draft saves, or network ACKs before
 * suspension.
 *
 * This module strictly provides transient, zero- or normal-permission
 * in-process leases and is not intended for indefinite background services.
 *
 * Platform implementations:
 * - iOS: UIApplication beginBackgroundTaskWithName:expirationHandler: /
 *   endBackgroundTask: / backgroundTimeRemaining (with automatic watchdog-safe
 *   release after expiration).
 * - OpenHarmony: @ohos.resourceschedule.backgroundTaskManager
 *   requestSuspendDelay / getRemainingDelayTime / cancelSuspendDelay (with
 *   automatic release after expiration).
 * - Android: Main-looper timeout lease (up to 180,000 ms) paired with a
 *   timeout-bounded PowerManager.PARTIAL_WAKE_LOCK when WAKE_LOCK permission
 *   is declared in the host manifest.
 * - macOS: NSProcessInfo beginActivityWithOptions:reason: / endActivity:
 *   disabling App Nap and sudden/automatic termination.
 * - Windows: PowerCreateRequest / PowerSetRequest(PowerRequestExecutionRequired)
 *   to defer Modern Standby suspension.
 * - Linux: systemd-logind D-Bus org.freedesktop.login1.Manager.Inhibit("sleep")
 *   delay lock with safe degradation when D-Bus is unavailable.
 * - WASI: Unsupported (IsSupported() returns false).
 *
 * Typical usage:
 * @code
 * using namespace nativeapi;
 *
 * if (BackgroundTaskManager::IsSupported()) {
 *   auto& manager = BackgroundTaskManager::GetInstance();
 *   BackgroundTaskId task_id = manager.BeginTask("Flush pending database writes", []() {
 *     // Abort or checkpoint remaining work before OS suspension.
 *   });
 *   if (task_id != 0) {
 *     int64_t remaining_ms = manager.GetRemainingTimeMs(task_id);
 *     (void)remaining_ms;
 *     // Perform short cleanup work...
 *     manager.EndTask(task_id);
 *   }
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - holds an NSProcessInfo background activity assertion
 * - Windows: ✅ Fully supported - holds a Win32 PowerRequestExecutionRequired request
 * - Linux: ⚠️ Supported with fallback - holds a logind sleep delay inhibitor fd when
 *   D-Bus is available, otherwise tracks an in-process lease safely
 * - Android: ✅ Fully supported - 180,000 ms main-looper lease with optional PARTIAL_WAKE_LOCK
 * - iOS: ✅ Fully supported - UIApplication background task with watchdog-safe auto-end
 * - OpenHarmony: ✅ Fully supported - backgroundTaskManager suspend delay lease
 */
class BackgroundTaskManager {
 public:
  /**
   * @brief Returns the process-wide BackgroundTaskManager singleton.
   *
   * @return Reference to the singleton BackgroundTaskManager instance.
   */
  static BackgroundTaskManager& GetInstance();

  /**
   * @brief Checks whether transient background task leases are supported on
   * the current platform and runtime environment.
   *
   * @return true if background task leases can be requested; false on
   * unsupported platforms (such as WASI) or before mobile host runtime
   * initialization (Android / OpenHarmony).
   */
  static bool IsSupported();

  virtual ~BackgroundTaskManager();
  BackgroundTaskManager(const BackgroundTaskManager&) = delete;
  BackgroundTaskManager& operator=(const BackgroundTaskManager&) = delete;
  BackgroundTaskManager(BackgroundTaskManager&&) = delete;
  BackgroundTaskManager& operator=(BackgroundTaskManager&&) = delete;

  /**
   * @brief Requests transient background execution time before the OS suspends
   * the process.
   *
   * Callers should invoke EndTask(task_id) as soon as the work finishes. If
   * the OS lease is about to expire first, @p on_expiration is invoked on the
   * main/UI thread, after which the callback is immediately destroyed and the
   * underlying OS lease is automatically released to prevent watchdog
   * termination.
   *
   * Thread-safe: may be called concurrently from any thread.
   *
   * @param reason Human-readable diagnostic label for OS power/resource logs.
   * @param on_expiration Optional callback invoked on the main thread shortly
   * before expiration.
   * @return Non-zero BackgroundTaskId on success, or 0 if unsupported, the
   * host runtime is not initialized, or the OS quota is exhausted.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - creates an NSProcessInfo background activity token
   * - Windows: ✅ Fully supported - creates an execution-required power request
   * - Linux: ⚠️ Supported with fallback - acquires a logind sleep delay fd when available
   * - Android: ✅ Fully supported - starts a 180,000 ms lease and optional WakeLock
   * - iOS: ✅ Fully supported - calls UIApplication beginBackgroundTaskWithName:expirationHandler:
   * - OpenHarmony: ✅ Fully supported - calls backgroundTaskManager.requestSuspendDelay
   */
  BackgroundTaskId BeginTask(const std::string& reason,
                             std::function<void()> on_expiration);

  /**
   * @brief Ends an active background task lease and releases the underlying OS
   * assertion.
   *
   * Thread-safe and idempotent: calling EndTask() more than once for the same
   * @p task_id, or after expiration has already released the lease, safely
   * returns false.
   *
   * @param task_id Identifier returned by BeginTask().
   * @return true if an active lease with @p task_id was ended; false if
   * @p task_id is 0, unknown, or already ended/expired.
   */
  bool EndTask(BackgroundTaskId task_id);

  /**
   * @brief Queries estimated remaining background execution time in
   * milliseconds for an active task lease.
   *
   * @param task_id Identifier returned by BeginTask().
   * @return Remaining time in milliseconds (> 0), -1 when unrestricted
   * (foreground on iOS or desktop platforms), or 0 if @p task_id is invalid,
   * ended, or expired.
   *
   * @note Platform availability:
   * - macOS: ⚠️ Always returns -1 for active tasks (desktop execution is unrestricted)
   * - Windows: ⚠️ Always returns -1 for active tasks (desktop execution is unrestricted)
   * - Linux: ⚠️ Always returns -1 for active tasks (desktop execution is unrestricted)
   * - Android: ✅ Returns remaining milliseconds within the 180,000 ms lease window
   * - iOS: ✅ Maps UIApplication.backgroundTimeRemaining to ms, or -1 when unrestricted
   * - OpenHarmony: ✅ Queries backgroundTaskManager.getRemainingDelayTime (worker thread)
   *   or monotonic-adjusted cached OS delay time with non-blocking refresh (UI thread)
   */
  int64_t GetRemainingTimeMs(BackgroundTaskId task_id) const;

 private:
  BackgroundTaskManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
