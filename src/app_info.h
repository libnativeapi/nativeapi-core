#pragma once

#include <memory>
#include <string>

namespace nativeapi {

/**
 * @brief Read-only metadata about the running application.
 *
 * AppInfo exposes what the platform packaging system records about the
 * current process. Values are constant for the lifetime of the process;
 * a getter whose value the platform cannot provide returns an empty string.
 *
 * Platform sources:
 * - macOS / iOS: the main bundle's Info.plist
 * - Windows: the executable's version resource; the MSIX package identity
 *   when the app is packaged
 * - Linux: the executable path (there is no standard metadata source)
 * - Android: package name inferred from the process name
 * - OpenHarmony: current bundle through the initialized ArkTS UI environment;
 *   the localized name uses the attached UIAbilityContext resource manager.
 *   Calls from workers marshal to that UI environment.
 *
 * Typical usage:
 * @code
 * auto& info = nativeapi::AppInfo::GetInstance();
 * std::string version = info.GetVersion();  // e.g. "1.2.3"
 * @endcode
 */
class AppInfo {
 public:
  /**
   * @brief Get the singleton instance of AppInfo.
   *
   * @return Reference to the singleton AppInfo instance
   */
  static AppInfo& GetInstance();

  /**
   * @brief Get the user-visible application name.
   *
   * @note Platform availability:
   * - macOS: ✅ CFBundleDisplayName, then CFBundleName, then the process name
   * - Windows: ✅ ProductName, then FileDescription, then the executable name
   * - Linux: ✅ GLib application name, falling back to the executable name
   * - Android: ❌ Returns an empty string
   * - iOS: ✅ CFBundleDisplayName, then CFBundleName, then the process name
   * - OpenHarmony: ⚠️ Application label from the attached UIAbilityContext
   *
   * @return The application name, or "" if unavailable.
   */
  std::string GetName() const;

  /**
   * @brief Get the stable application identifier.
   *
   * @note Platform availability:
   * - macOS: ✅ Bundle identifier
   * - Windows: ⚠️ MSIX package family name, empty for unpackaged apps
   * - Linux: ❌ Returns an empty string
   * - Android: ⚠️ Process name up to the first colon, usually the package name
   * - iOS: ✅ Bundle identifier
   * - OpenHarmony: ⚠️ Bundle name from the initialized ArkTS environment
   *
   * @return The identifier, or "" if unavailable.
   */
  std::string GetIdentifier() const;

  /**
   * @brief Get the user-visible version string, e.g. "1.2.3".
   *
   * @note Platform availability:
   * - macOS: ✅ CFBundleShortVersionString
   * - Windows: ✅ ProductVersion string, then FileVersion string, then
   *   the first three components of the fixed product version
   * - Linux: ❌ Returns an empty string
   * - Android: ❌ Returns an empty string
   * - iOS: ✅ CFBundleShortVersionString
   * - OpenHarmony: ⚠️ Bundle versionName from the initialized ArkTS environment
   *
   * @return The version, or "" if unavailable.
   */
  std::string GetVersion() const;

  /**
   * @brief Get the build number string, e.g. "42".
   *
   * @note Platform availability:
   * - macOS: ✅ CFBundleVersion
   * - Windows: ✅ Fourth component of the fixed file version
   * - Linux: ❌ Returns an empty string
   * - Android: ❌ Returns an empty string
   * - iOS: ✅ CFBundleVersion
   * - OpenHarmony: ⚠️ Bundle versionCode as decimal text from the initialized ArkTS environment
   *
   * @return The build number, or "" if unavailable.
   */
  std::string GetBuildNumber() const;

  // Prevent copying and moving
  AppInfo(const AppInfo&) = delete;
  AppInfo& operator=(const AppInfo&) = delete;
  AppInfo(AppInfo&&) = delete;
  AppInfo& operator=(AppInfo&&) = delete;

  class Impl {
   public:
    virtual ~Impl() = default;

    virtual std::string GetName() const = 0;
    virtual std::string GetIdentifier() const = 0;
    virtual std::string GetVersion() const = 0;
    virtual std::string GetBuildNumber() const = 0;
  };

 private:
  AppInfo();
  ~AppInfo();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
