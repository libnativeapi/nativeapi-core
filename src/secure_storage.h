#pragma once

#include <memory>
#include <string>
#include <vector>

#include "storage.h"

namespace nativeapi {

/**
 * @brief Device lock and backup accessibility policy for newly stored secure items.
 *
 * Controls when an encrypted entry can be decrypted and whether it may be
 * included in device backups or cross-device sync where the platform supports
 * those distinctions.
 */
enum class SecureStorageAccessibility {
  /** Accessible after the first device unlock following restart; backup/sync follows platform defaults. */
  AfterFirstUnlock,
  /** Accessible only while the device is unlocked; backup/sync follows platform defaults. */
  WhenUnlocked,
  /** Accessible after the first device unlock following restart; bound to this device only. */
  AfterFirstUnlockThisDeviceOnly,
  /** Accessible only while the device is unlocked; bound to this device only. */
  WhenUnlockedThisDeviceOnly
};

/**
 * @brief Status code returned by structured SecureStorage read operations.
 */
enum class SecureStorageStatus {
  /** Entry was read and decrypted successfully (including empty values). */
  Ok,
  /** No entry exists for the requested key in this scope. */
  NotFound,
  /** Access was denied, or the backing key or ciphertext is invalidated or tampered. */
  AccessDenied,
  /** Device or keychain is currently locked and cannot decrypt the entry. */
  DeviceLocked,
  /** Scope, key, or encoded payload argument is invalid (for example, embedded NUL or malformed Base64). */
  InvalidArgument,
  /** Value exceeds the maximum supported payload size (64 KiB). */
  TooLarge,
  /** Platform storage or cryptographic subsystem failed with an I/O or internal error. */
  IoError,
  /** SecureStorage or its backing platform service is unavailable on this platform. */
  Unsupported
};

/**
 * @brief Structured result of reading a value from SecureStorage.
 */
struct SecureReadResult {
  /** Outcome of the read operation. */
  SecureStorageStatus status = SecureStorageStatus::Ok;
  /** Decrypted payload when status is Ok; empty otherwise. */
  std::string value;
};

/**
 * @brief Hardware-backed encrypted key-value storage for sensitive data such as tokens and keys.
 *
 * Stores sensitive application data encrypted at rest using each platform's
 * native credential or keystore subsystem, isolated by scope. Plaintext files
 * are never written as a fallback when secure storage is unavailable or locked.
 *
 * Payloads up to 64 KiB (65,536 bytes) are supported across platforms. Use
 * Read() to distinguish missing keys (SecureStorageStatus::NotFound), empty
 * stored values ({SecureStorageStatus::Ok, ""}), locked devices
 * (SecureStorageStatus::DeviceLocked), and key invalidation
 * (SecureStorageStatus::AccessDenied). Use WriteBase64() and ReadBase64() to
 * store and retrieve arbitrary binary data containing NUL (0x00) bytes safely
 * across the C ABI and language bindings.
 *
 * @code
 * if (nativeapi::SecureStorage::IsSupported()) {
 *   nativeapi::SecureStorage store("com.example.auth");
 *   store.SetAccessibility(nativeapi::SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly);
 *   store.Set("oauth_token", "eyJhbGciOi...");
 *   auto result = store.Read("oauth_token");
 *   if (result.status == nativeapi::SecureStorageStatus::Ok) {
 *     // Use result.value
 *   }
 * }
 * @endcode
 *
 * @note Platform availability:
 * - macOS: Data Protection Keychain only (10.15+). The signed host must have a
 *   provisioned application identifier. Items are scoped to that private access
 *   group. No synchronization, lookup or migration of login keychain items.
 * - Windows: ✅ Fully supported - Win32 DPAPI (CryptProtectData/CryptUnprotectData with CRYPTPROTECT_UI_FORBIDDEN) stored per scope under %LOCALAPPDATA%.
 * - Linux: ⚠️ Runtime-dependent - Dynamically loads libsecret-1.so.0 (freedesktop Secret Service over D-Bus); IsSupported() returns false when no Secret Service daemon is available and never falls back to plaintext.
 * - Android: ✅ Fully supported - AndroidKeyStore hardware-backed 256-bit AES/GCM/NoPadding with key-bound AAD (setUnlockedDeviceRequired on API 28+ for WhenUnlocked*), persisted in private SharedPreferences or noBackupFilesDir (*ThisDeviceOnly); requires android_runtime initialization.
 * - iOS: ✅ Fully supported - Security.framework Keychain (kSecClassGenericPassword, kSecAttrService = scope, kSecAttrAccount = key, all four kSecAttrAccessible* levels).
 * - OpenHarmony: ✅ Fully supported - OH_Asset fast path for payloads <= 1023 bytes (backward-compatible with 0x00/0x01 markers) and OH_Huks TEE AES-256-GCM envelope encryption (0x02 format, ciphertext in el2/base/files/.nativeapi_secstore/) for payloads up to 64 KiB.
 * - WebAssembly: ❌ Not applicable - IsSupported() returns false and Read() returns Unsupported.
 */
class SecureStorage : public Storage {
 public:
  /**
   * @brief Checks whether hardware-backed secure storage is supported and available at runtime.
   *
   * @return true if the platform secure storage backend is available; false otherwise.
   *
   * @note Platform availability:
   * - macOS: Checks OS support (10.15+). Access still requires a signed, provisioned host.
   * - Windows: ✅ Fully supported - Win32 DPAPI and %LOCALAPPDATA% are available.
   * - Linux: ⚠️ Runtime-dependent - Returns true only when libsecret-1.so.0 and a Secret Service daemon are reachable.
   * - Android: ⚠️ Runtime-dependent - Returns true when Android runtime is initialized on API 23+.
   * - iOS: ✅ Fully supported - Security.framework Keychain is available.
   * - OpenHarmony: ✅ Fully supported - Probes OH_Asset availability.
   * - WebAssembly: ❌ Not applicable - Always returns false.
   */
  static bool IsSupported();

  /**
   * @brief Checks whether secure storage is available on this platform.
   *
   * Legacy alias for IsSupported(), preserved for backward compatibility.
   *
   * @return true if IsSupported() is true; false otherwise.
   *
   * @see IsSupported() for platform availability.
   */
  static bool IsAvailable();

  /**
   * @brief Creates secure storage with the default scope ("default").
   */
  SecureStorage();

  /**
   * @brief Creates secure storage isolated to a custom scope identifier.
   *
   * @param scope Scope/service identifier isolating keys from other scopes. Must not contain embedded NUL bytes.
   */
  explicit SecureStorage(const std::string& scope);

  virtual ~SecureStorage();

  // Prevent copying and moving
  SecureStorage(const SecureStorage&) = delete;
  SecureStorage& operator=(const SecureStorage&) = delete;
  SecureStorage(SecureStorage&&) = delete;
  SecureStorage& operator=(SecureStorage&&) = delete;

  /**
   * @brief Sets the device lock and backup accessibility policy for subsequent writes.
   *
   * Defaults to SecureStorageAccessibility::AfterFirstUnlock. Changing this
   * policy affects newly written or updated entries; previously stored entries
   * retain their existing policy until overwritten.
   *
   * @param accessibility Desired accessibility policy for future writes.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps directly to kSecAttrAccessible* Keychain attributes.
   * - Windows: ⚠️ Recorded only - DPAPI ties blobs to the local user profile; policy is stored in entry metadata.
   * - Linux: ⚠️ Recorded only - Secret Service keyring lock/unlock is managed by the user's keyring daemon.
   * - Android: ✅ Fully supported - WhenUnlocked* enables setUnlockedDeviceRequired(true) on API 28+; *ThisDeviceOnly stores ciphertext under noBackupFilesDir.
   * - iOS: ✅ Fully supported - Maps directly to kSecAttrAccessible* Keychain attributes.
   * - OpenHarmony: ✅ Fully supported - Maps AfterFirstUnlock* to ASSET_ACCESSIBILITY_DEVICE_FIRST_UNLOCKED and WhenUnlocked* to ASSET_ACCESSIBILITY_DEVICE_UNLOCKED.
   * - WebAssembly: ⚠️ Recorded only - Policy is recorded; storage operations remain unsupported.
   */
  void SetAccessibility(SecureStorageAccessibility accessibility);

  /**
   * @brief Gets the current accessibility policy applied to subsequent writes.
   *
   * @return The configured SecureStorageAccessibility policy.
   *
   * @see SetAccessibility() for platform availability.
   */
  SecureStorageAccessibility GetAccessibility() const;

  /**
   * @brief Sets whether subsequent operations may prompt for user authentication.
   *
   * Defaults to true. Set to false before background access. This setting is
   * local to this instance and does not change item accessibility. When silent
   * access is unavailable, reads report Unsupported, mutations and Contains
   * return false, and enumeration returns an empty collection. Get returns its
   * default value. Use Read or ReadBase64 to distinguish failure from absence.
   *
   * @param is_interaction_allowed Whether the system may prompt the user.
   * @note Platform availability:
   * - macOS: Uses a noninteractive authentication context when disabled (10.15+).
   *   A missing application identifier or required interaction yields AccessDenied.
   * - Windows: DPAPI always forbids UI, regardless of this setting.
   * - Linux: Silent access is unsupported. Disabled operations fail before D-Bus access.
   * - Android: Silent access is unsupported. Disabled operations fail before storage access.
   * - iOS: Uses a noninteractive authentication context when disabled (11+).
   * - OpenHarmony: Silent access is unsupported. Disabled operations fail before storage access.
   * - WebAssembly: Records the setting. Storage remains unsupported.
   */
  void SetInteractionAllowed(bool is_interaction_allowed);

  /**
   * @brief Whether this instance allows user interaction. Defaults to true.
   * @see SetInteractionAllowed() for platform availability.
   */
  bool IsInteractionAllowed() const;

  // Storage interface implementation
  bool Set(const std::string& key, const std::string& value) override;
  std::string Get(const std::string& key, const std::string& default_value = "") const override;
  bool Remove(const std::string& key) override;
  bool Clear() override;
  bool Contains(const std::string& key) const override;
  std::vector<std::string> GetKeys() const override;
  size_t GetSize() const override;
  std::map<std::string, std::string> GetAll() const override;

  /**
   * @brief Reads a value with structured status reporting.
   *
   * Distinguishes an empty stored value ({SecureStorageStatus::Ok, ""}) from
   * a missing key ({SecureStorageStatus::NotFound, ""}), a locked device
   * ({SecureStorageStatus::DeviceLocked, ""}), or key invalidation / tampering
   * ({SecureStorageStatus::AccessDenied, ""}).
   *
   * @param key Key to read. Must not contain embedded NUL bytes.
   * @return SecureReadResult containing status and, on Ok, the decrypted value.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Maps Keychain OSStatus codes to SecureStorageStatus.
   * - Windows: ✅ Fully supported - Decrypts DPAPI blob and verifies scope/key integrity.
   * - Linux: ⚠️ Runtime-dependent - Reads from libsecret; returns Unsupported when Secret Service is unavailable.
   * - Android: ✅ Fully supported - Decrypts AES-256-GCM ciphertext with AndroidKeyStore and verifies key AAD.
   * - iOS: ✅ Fully supported - Maps Keychain OSStatus codes to SecureStorageStatus.
   * - OpenHarmony: ✅ Fully supported - Reads OH_Asset fast-path entries and OH_Huks 0x02 envelopes seamlessly.
   * - WebAssembly: ❌ Not applicable - Always returns SecureStorageStatus::Unsupported.
   */
  SecureReadResult Read(const std::string& key) const;

  /**
   * @brief Decodes a Base64-encoded binary payload and stores the raw encrypted bytes.
   *
   * Allows arbitrary binary data (including embedded 0x00 bytes) up to 64 KiB
   * decoded size to be stored safely across the C ABI and language bindings.
   * Malformed Base64 input is rejected without modifying any existing value.
   *
   * @param key Key under which to store the binary payload. Must not contain embedded NUL bytes.
   * @param base64_data Standard RFC 4648 Base64-encoded bytes (empty string encodes 0 bytes).
   * @return true if decoded and stored successfully; false if the key, Base64 input, or size is invalid, or storage failed.
   *
   * @see Read() for platform availability.
   */
  bool WriteBase64(const std::string& key, const std::string& base64_data);

  /**
   * @brief Reads raw encrypted bytes for a key and returns them Base64-encoded.
   *
   * Preserves arbitrary binary payloads (including embedded 0x00 bytes) without
   * NUL truncation across the C ABI and language bindings.
   *
   * @param key Key to read. Must not contain embedded NUL bytes.
   * @return SecureReadResult with status and, on Ok, standard Base64-encoded bytes.
   *
   * @see Read() for platform availability.
   */
  SecureReadResult ReadBase64(const std::string& key) const;

  /**
   * @brief Returns all stored keys in this scope that begin with the given prefix.
   *
   * Keys are returned in sorted lexicographical order. An empty prefix returns
   * all keys in the scope.
   *
   * @param prefix Key prefix to match. Must not contain embedded NUL bytes.
   * @return Sorted list of matching keys, or an empty vector if none match or storage is unavailable.
   *
   * @see Read() for platform availability.
   */
  std::vector<std::string> GetKeysWithPrefix(const std::string& prefix) const;

  /**
   * @brief Gets the scope identifier used for this secure storage instance.
   *
   * @return The scope identifier string.
   */
  std::string GetScope() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
