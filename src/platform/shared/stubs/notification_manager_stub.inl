#include "../../../foundation/dispatcher.h"
#include "../../../notification_manager.h"

namespace nativeapi {
class NotificationManager::Impl {};
NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {}
NotificationManager::~NotificationManager() { ShutdownEmitter(); }
NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}
bool NotificationManager::IsSupported() { return false; }
bool NotificationManager::Initialize() { return false; }
void NotificationManager::Shutdown() {}
void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  NotificationPermissionResult result{NotificationPermissionStatus::Unsupported};
  if (!RunOnMainThread([callback, result] { callback(result); }))
    callback(result);
}
void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions&,
    std::function<void(const NotificationPermissionResult&)> callback) {
  GetPermissionStatusAsync(std::move(callback));
}
bool NotificationManager::RegisterChannel(const NotificationChannel&) { return false; }
void NotificationManager::PostAsync(const NotificationRequest&,
                                    std::function<void(bool)> callback) {
  if (!callback)
    return;
  if (!RunOnMainThread([callback] { callback(false); }))
    callback(false);
}
bool NotificationManager::Show(const std::string&,
                               const std::string&,
                               const std::string&,
                               const std::string&) {
  return false;
}
bool NotificationManager::InitializeForApp(const std::string&, NotificationShortcutPolicy) {
  return false;
}
bool NotificationManager::ShowLocal(const std::string&,
                                    const std::string&,
                                    const std::string&,
                                    const std::string&,
                                    bool,
                                    const std::vector<std::string>&) {
  return false;
}
bool NotificationManager::Remove(const std::string&) { return false; }
bool NotificationManager::RemoveAll() { return false; }
std::string NotificationManager::GetLastError() const {
  return "System notifications are not implemented on this platform";
}
}  // namespace nativeapi
