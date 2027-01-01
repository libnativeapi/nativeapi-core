#pragma once

#include <memory>
#include <optional>
#include "storage.h"

namespace nativeapi {

/**
 * @brief General-purpose key-value storage for application preferences.
 *
 * Similar to Web Storage's localStorage, this provides persistent storage
 * for non-sensitive application data. Data is stored in plain text.
 *
 * @code
 * if (nativeapi::Preferences::IsSupported()) {
 *   nativeapi::Preferences prefs("settings");
 *   prefs.Set("theme", "dark");
 *   auto theme = prefs.GetOptional("theme");
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSUserDefaults suite per scope
 * - Windows: ✅ Fully supported - Registry (HKEY_CURRENT_USER)
 * - Linux: ✅ Fully supported - Configuration files (XDG Base Directory)
 * - Android: ✅ Fully supported - SharedPreferences (requires Android runtime initialization)
 * - iOS: ✅ Fully supported - NSUserDefaults (prefixed in standardUserDefaults; scopes starting
 *   with "group." use initWithSuiteName: for App Group sharing)
 * - OpenHarmony: ✅ Fully supported - NDK Preferences in the application sandbox (API 23+);
 *   writes, removals and clearing flush before returning. Instances with the same exact scope
 *   share a synchronized SDK store until the final nativeapi owner closes. SDK key/value/filename
 *   limits apply; embedded NUL keys/values are rejected.
 *
 * @warning Do not store sensitive data (passwords, tokens) here.
 *          Use SecureStorage for sensitive data.
 */
class Preferences : public Storage {
 public:
  /**
   * @brief Checks whether persistent preferences storage is supported on the current platform.
   *
   * @return true if preferences storage is available; false when the platform backend is
   *         unavailable (for example on WASI, or on Android before the Android runtime is
   *         initialized).
   */
  static bool IsSupported();

  /**
   * @brief Create preferences storage with default scope.
   *
   * Uses the fixed scope "default" on every platform.
   */
  Preferences();

  /**
   * @brief Create preferences storage with custom scope.
   *
   * @param scope Scope for isolating preferences
   */
  explicit Preferences(const std::string& scope);

  virtual ~Preferences();

  // Prevent copying and moving
  Preferences(const Preferences&) = delete;
  Preferences& operator=(const Preferences&) = delete;
  Preferences(Preferences&&) = delete;
  Preferences& operator=(Preferences&&) = delete;

  // Storage interface implementation
  bool Set(const std::string& key, const std::string& value) override;
  std::string Get(const std::string& key, const std::string& default_value = "") const override;

  /**
   * @brief Returns the stored UTF-8 value for @p key, or std::nullopt when @p key does not exist.
   *
   * Unlike Get(), this distinguishes a missing key (std::nullopt) from a key stored with an
   * empty string value ("").
   *
   * @param key The key to retrieve
   * @return The stored UTF-8 value if @p key exists, or std::nullopt if absent or unreadable
   */
  std::optional<std::string> GetOptional(const std::string& key) const;

  bool Remove(const std::string& key) override;
  bool Clear() override;
  bool Contains(const std::string& key) const override;
  std::vector<std::string> GetKeys() const override;
  size_t GetSize() const override;
  std::map<std::string, std::string> GetAll() const override;

  /**
   * @brief Get the scope.
   *
   * @return The scope used for this preferences instance
   */
  std::string GetScope() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
