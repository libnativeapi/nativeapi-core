#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

namespace nfc_internal {
struct Access;
}

/**
 * @brief NDEF Type Name Format (TNF) as defined by the NFC Forum NDEF specification.
 */
enum class NfcTnfType {
  /** Empty record (TNF 0x00). Default neutral value when no record is present. */
  Empty,
  /** NFC Forum well-known type (TNF 0x01), e.g. "T" (Text) or "U" (URI). */
  WellKnown,
  /** RFC 2046 media-type / MIME record (TNF 0x02). */
  MimeMedia,
  /** RFC 3986 absolute URI record (TNF 0x03). */
  AbsoluteUri,
  /** NFC Forum external type record (TNF 0x04). */
  External,
  /** Unknown payload type (TNF 0x05). */
  Unknown,
  /** Unchanged / chunked record continuation (TNF 0x06). */
  Unchanged
};

/**
 * @brief Reason why an active NFC tag discovery session stopped.
 */
enum class NfcSessionStopReason {
  /** The user dismissed or cancelled the system scanning UI. */
  UserCancelled,
  /** The session finished normally (explicit stop or first-read auto-invalidation). */
  Completed,
  /** The system scanning session timed out before a tag was processed. */
  Timeout,
  /** A system or hardware error terminated the session. */
  SystemError,
  /** NFC hardware or NDEF scanning is unsupported or disabled on this device. */
  Unsupported
};

/**
 * @brief A single NDEF record read from or written to an NFC tag.
 *
 * Raw binary fields (`type`, `id`, and `payload`) are transported as standard
 * RFC 4648 Base64 strings without data URI prefixes so they cross the C ABI and
 * every language binding without binary buffer loss.
 */
struct NfcNdefRecord {
  /** Type Name Format classifying how to interpret @ref type_base64 and @ref payload_base64. */
  NfcTnfType tnf = NfcTnfType::WellKnown;
  /** Standard Base64-encoded NDEF record type bytes (e.g. "VA==" for "T", "VQ==" for "U"). */
  std::string type_base64;
  /** Standard Base64-encoded optional NDEF record identifier bytes; empty if absent. */
  std::string id_base64;
  /** Standard Base64-encoded NDEF record payload bytes. */
  std::string payload_base64;
  /**
   * Convenience decoded UTF-8 text or URI when @ref tnf is NfcTnfType::WellKnown
   * and the type is "T" (Text) or "U" (URI); empty otherwise.
   */
  std::string decoded_text_or_uri;
};

/**
 * @brief Handle to a discovered NFC NDEF tag (IdTypeTag = 57).
 *
 * Instances are created by NfcManager and delivered via NfcTagDiscoveredEvent.
 * Inspecting tag metadata and cached NDEF records is synchronous and safe from
 * any thread; writing new NDEF records runs asynchronously and invokes the
 * completion callback on the platform main thread.
 *
 * @note Uses GetRecordCount() and GetRecordAt() instead of returning a vector
 * of structs to stay compatible with C ABI codegen rules, while WriteNdef()
 * accepts `const std::vector<NfcNdefRecord>&` directly.
 *
 * @code
 * auto& nfc = NfcManager::GetInstance();
 * nfc.AddListener<NfcTagDiscoveredEvent>([](const NfcTagDiscoveredEvent& e) {
 *   auto tag = e.GetTag();
 *   if (!tag) return;
 *   std::string uid = tag->GetIdentifierHex();
 *   for (size_t i = 0; i < tag->GetRecordCount(); ++i) {
 *     auto record = tag->GetRecordAt(i);
 *     (void)record.decoded_text_or_uri;
 *   }
 * });
 * @endcode
 */
class NfcTag {
 public:
  ~NfcTag();
  NfcTag(const NfcTag&) = delete;
  NfcTag& operator=(const NfcTag&) = delete;
  NfcTag(NfcTag&&) = delete;
  NfcTag& operator=(NfcTag&&) = delete;

  /**
   * @brief Returns the tag's hardware UID as an uppercase hexadecimal string.
   * @return Uppercase hex UID (e.g. "04A1B2C3D4E580"), or empty if unavailable.
   */
  std::string GetIdentifierHex() const;

  /**
   * @brief Checks if the tag currently allows writing NDEF messages.
   * @return true if the tag is writable or NDEF-formatable; false if read-only or unsupported.
   */
  bool IsWritable() const;

  /**
   * @brief Returns the maximum NDEF message capacity of the tag in bytes.
   * @return Maximum writable capacity in bytes, or 0 if unknown or not writable.
   */
  int GetMaxCapacityBytes() const;

  /**
   * @brief Returns the number of NDEF records read from the tag.
   * @return Number of cached NDEF records.
   */
  size_t GetRecordCount() const;

  /**
   * @brief Returns the NDEF record at the given zero-based index.
   * @param index Zero-based record index in `[0, GetRecordCount())`.
   * @return The NDEF record, or an empty record (NfcTnfType::Empty) if out of range.
   */
  NfcNdefRecord GetRecordAt(size_t index) const;

  /**
   * @brief Asynchronously overwrites the tag with the supplied NDEF records.
   *
   * Keep the tag within NFC range until @p callback runs. If @p records is
   * empty, contains invalid Base64, or the tag is not writable, @p callback is
   * invoked with `false`.
   *
   * @param records Non-empty list of NDEF records to encode and write.
   * @param callback Completion callback invoked once on the main thread with
   *        `true` on success or `false` on failure.
   *
   * @note Platform availability:
   * - macOS: ❌ Not applicable - Always invokes callback with false
   * - Windows: ❌ Not applicable - Always invokes callback with false
   * - Linux: ❌ Not applicable - Always invokes callback with false
   * - Android: ✅ Fully supported - Writes via Ndef.writeNdefMessage() on a background I/O thread
   * - iOS: ✅ Fully supported - Writes via CoreNFC NFCNDEFTag writeNDEF:completionHandler: (iOS 13+)
   * - OpenHarmony: ✅ Fully supported - Writes via @ohos.nfc.tag NdefTag.writeNdef()
   */
  void WriteNdef(const std::vector<NfcNdefRecord>& records,
                 std::function<void(bool)> callback);

 private:
  class Impl;
  explicit NfcTag(std::unique_ptr<Impl> impl);
  friend class NfcManager;
  friend struct nfc_internal::Access;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Base class for all NFC session events emitted by NfcManager.
 */
class NfcEvent : public Event {
 public:
  std::string GetTypeName() const override { return "NfcEvent"; }
};

/**
 * @brief Emitted when an NFC NDEF tag is detected and read during an active session.
 */
class NfcTagDiscoveredEvent : public NfcEvent {
 public:
  explicit NfcTagDiscoveredEvent(std::shared_ptr<NfcTag> tag) : tag_(std::move(tag)) {}

  /** @brief Returns the discovered NFC tag handle. */
  std::shared_ptr<NfcTag> GetTag() const { return tag_; }

  std::string GetTypeName() const override { return "NfcTagDiscoveredEvent"; }

 private:
  std::shared_ptr<NfcTag> tag_;
};

/**
 * @brief Emitted when an active NFC tag discovery session terminates.
 */
class NfcSessionStoppedEvent : public NfcEvent {
 public:
  NfcSessionStoppedEvent(NfcSessionStopReason reason, std::string message = "")
      : reason_(reason), message_(std::move(message)) {}

  /** @brief Returns the reason the session stopped. */
  NfcSessionStopReason GetReason() const { return reason_; }

  /** @brief Returns a human-readable diagnostic message, or empty when stopped normally. */
  std::string GetMessage() const { return message_; }

  std::string GetTypeName() const override { return "NfcSessionStoppedEvent"; }

 private:
  NfcSessionStopReason reason_;
  std::string message_;
};

/**
 * @brief Singleton manager for cross-mobile NFC NDEF tag reading and writing sessions.
 *
 * Bridges CoreNFC (`NFCNDEFReaderSession`) on iOS, `NfcAdapter` foreground
 * reader mode (`enableReaderMode`) on Android, and `@ohos.nfc.controller` +
 * `@ohos.nfc.tag` foreground dispatch on OpenHarmony. Desktop platforms and
 * WASI report `IsSupported() == false`.
 *
 * @note Platform availability:
 * - macOS: ❌ Unsupported - IsSupported() returns false
 * - Windows: ❌ Unsupported - IsSupported() returns false
 * - Linux: ❌ Unsupported - IsSupported() returns false
 * - Android: ✅ Fully supported - Requires android.permission.NFC and an active foreground Activity
 * - iOS: ✅ Fully supported - Requires iOS 13+, CoreNFC NDEF entitlement, and NFCReaderUsageDescription
 * - OpenHarmony: ✅ Fully supported - Requires ohos.permission.NFC_TAG and an attached UIAbilityContext
 *
 * @code
 * auto& nfc = NfcManager::GetInstance();
 * if (NfcManager::IsSupported() && nfc.IsEnabled()) {
 *   nfc.AddListener<NfcTagDiscoveredEvent>([](const NfcTagDiscoveredEvent& event) {
 *     auto tag = event.GetTag();
 *     if (tag && tag->GetRecordCount() > 0) {
 *       auto first = tag->GetRecordAt(0);
 *       (void)first.decoded_text_or_uri;
 *     }
 *   });
 *   nfc.AddListener<NfcSessionStoppedEvent>([](const NfcSessionStoppedEvent& event) {
 *     (void)event.GetReason();
 *   });
 *   nfc.StartTagSession("Hold your device near an NFC tag", true);
 * }
 * @endcode
 */
class NfcManager : public EventEmitter<NfcEvent> {
 public:
  /** @brief Returns the process-wide NfcManager singleton instance. */
  static NfcManager& GetInstance();

  /**
   * @brief Checks if NFC NDEF tag scanning is supported on the current device and platform.
   * @return true if NFC hardware and platform NDEF reader APIs are available; false otherwise.
   */
  static bool IsSupported();

  /**
   * @brief Checks if writing NDEF messages to writable NFC tags is supported on this platform.
   * @return true if NDEF writing is supported; false otherwise.
   */
  static bool IsNdefWriteSupported();

  ~NfcManager() override;
  NfcManager(const NfcManager&) = delete;
  NfcManager& operator=(const NfcManager&) = delete;
  NfcManager(NfcManager&&) = delete;
  NfcManager& operator=(NfcManager&&) = delete;

  /**
   * @brief Checks if the system NFC radio is currently enabled.
   * @return true if NFC is supported and turned on; false if disabled or unsupported.
   *
   * @note Platform availability:
   * - macOS: ❌ Unsupported - Always returns false
   * - Windows: ❌ Unsupported - Always returns false
   * - Linux: ❌ Unsupported - Always returns false
   * - Android: ✅ Fully supported - Queries NfcAdapter.isEnabled()
   * - iOS: ⚠️ Always matches IsSupported() - iOS has no user-facing NFC power toggle
   * - OpenHarmony: ✅ Fully supported - Queries @ohos.nfc.controller isNfcOpen()
   */
  bool IsEnabled() const;

  /**
   * @brief Starts a foreground NFC NDEF tag discovery session.
   *
   * Discovered tags are delivered through NfcTagDiscoveredEvent. When the
   * session ends (by explicit StopTagSession(), user cancellation, timeout,
   * first-read invalidation, or error), NfcSessionStoppedEvent is emitted.
   *
   * @param alert_message Prompt text displayed in the system NFC scanning sheet
   *        where supported (e.g. iOS). Ignored visually on platforms without a
   *        system modal scanning sheet.
   * @param invalidate_after_first_read If true, automatically stops the session
   *        after the first discovered tag (and any write initiated during its
   *        discovery callback) finishes. If false, keeps scanning until
   *        StopTagSession() is called or the system stops the session.
   * @return true if the scanning session started; false if NFC is unsupported,
   *         disabled, no foreground context is available, or a session is
   *         already active.
   *
   * @note Platform availability:
   * - macOS: ❌ Unsupported - Always returns false
   * - Windows: ❌ Unsupported - Always returns false
   * - Linux: ❌ Unsupported - Always returns false
   * - Android: ✅ Fully supported - Uses NfcAdapter.enableReaderMode() on the current Activity
   * - iOS: ✅ Fully supported - Presents CoreNFC NFCNDEFReaderSession scanning sheet
   * - OpenHarmony: ✅ Fully supported - Uses @ohos.nfc.tag foreground dispatch on the active UIAbility
   */
  bool StartTagSession(const std::string& alert_message,
                       bool invalidate_after_first_read = true);

  /**
   * @brief Updates the prompt message shown on an active NFC scanning session.
   * @param alert_message New prompt text to display while scanning.
   *
   * @note Platform availability:
   * - macOS: ❌ Unsupported - Always ignored
   * - Windows: ❌ Unsupported - Always ignored
   * - Linux: ❌ Unsupported - Always ignored
   * - Android: ⚠️ Recorded only - Android reader mode has no system scanning sheet
   * - iOS: ✅ Fully supported - Updates NFCNDEFReaderSession.alertMessage live
   * - OpenHarmony: ⚠️ Recorded only - Foreground dispatch has no system scanning sheet
   */
  void SetSessionAlertMessage(const std::string& alert_message);

  /**
   * @brief Stops the currently active NFC tag discovery session, if any.
   *
   * Safe to call when no session is active. Emits NfcSessionStoppedEvent with
   * NfcSessionStopReason::Completed when an active session is stopped.
   */
  void StopTagSession();

  /**
   * @brief Checks if an NFC tag discovery session is currently active.
   * @return true while a scanning session is running; false otherwise.
   */
  bool IsSessionActive() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  NfcManager();
  class Impl;
  friend struct nfc_internal::Access;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
