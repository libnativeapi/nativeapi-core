#pragma once

// Internal NFC implementation seam and NDEF codec helpers.
// Not part of API_HEADERS or the public C ABI.

#include "nfc.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nativeapi {

namespace nfc_internal {

struct RawNdefRecord {
  NfcTnfType tnf = NfcTnfType::Empty;
  std::vector<uint8_t> type;
  std::vector<uint8_t> id;
  std::vector<uint8_t> payload;
};

// RFC 4648 Base64 encoding and strict decoding (empty string -> empty bytes).
std::string EncodeBase64(const uint8_t* bytes, size_t size);
std::string EncodeBase64(const std::vector<uint8_t>& bytes);
bool DecodeBase64(const std::string& input, std::vector<uint8_t>& out);

// Formats raw UID bytes as uppercase hexadecimal (e.g. {0x04, 0xAB} -> "04AB").
std::string BytesToUpperHex(const uint8_t* bytes, size_t size);
std::string BytesToUpperHex(const std::vector<uint8_t>& bytes);

// Converts an NFC Forum TNF integer (0x00..0x06) to/from NfcTnfType.
NfcTnfType TnfFromByte(uint8_t value);
uint8_t TnfToByte(NfcTnfType tnf);

// NFC Forum RTD-URI ("U") and RTD-Text ("T") well-known payload helpers.
std::string DecodeWellKnownUri(const std::vector<uint8_t>& payload);
std::vector<uint8_t> EncodeWellKnownUri(const std::string& uri);

std::string DecodeWellKnownText(const std::vector<uint8_t>& payload);
std::vector<uint8_t> EncodeWellKnownText(const std::string& text,
                                         const std::string& language_code = "en");

// Builds an NfcNdefRecord from raw NDEF record fields, automatically populating
// decoded_text_or_uri for WellKnown "T" and "U" records.
NfcNdefRecord MakeNdefRecord(NfcTnfType tnf,
                             const std::vector<uint8_t>& type,
                             const std::vector<uint8_t>& id,
                             const std::vector<uint8_t>& payload);

// Resolves a public NfcNdefRecord into raw NDEF bytes for writing.
// Returns false if any Base64 field is malformed.
bool ResolveRecordBytes(const NfcNdefRecord& record, RawNdefRecord& out);

// Resolves a list of records for WriteNdef (rejects empty list or invalid Base64).
bool ResolveRecordsBytes(const std::vector<NfcNdefRecord>& records,
                         std::vector<RawNdefRecord>& out);

// Encodes/decodes full NFC Forum NDEF 1.0 binary messages (MB/ME/CF/SR/IL/TNF).
bool EncodeNdefMessage(const std::vector<RawNdefRecord>& records, std::vector<uint8_t>& out);
bool DecodeNdefMessage(const uint8_t* data, size_t size, std::vector<RawNdefRecord>& out);

// Posts callback(result) onto the platform main thread, or runs it directly if
// no main-thread dispatcher is installed (e.g. standalone unit tests).
void DeliverWriteCallback(std::function<void(bool)> callback, bool success);

struct Access {
  static std::shared_ptr<NfcTag> CreateTag(
      std::string identifier_hex,
      bool writable,
      int max_capacity_bytes,
      std::vector<NfcNdefRecord> records,
      std::function<void(const std::vector<NfcNdefRecord>&, std::function<void(bool)>)> writer);
  static void EmitTagDiscoveredSync(NfcManager* manager, std::shared_ptr<NfcTag> tag);
  static void EmitTagDiscoveredAsync(NfcManager* manager, std::shared_ptr<NfcTag> tag);
  static void EmitSessionStoppedAsync(NfcManager* manager,
                                      NfcSessionStopReason reason,
                                      std::string message = "");
};

}  // namespace nfc_internal

class NfcTag::Impl {
 public:
  Impl() = default;
  Impl(std::string id_hex,
       bool is_writable,
       int max_bytes,
       std::vector<NfcNdefRecord> initial_records,
       std::function<void(const std::vector<NfcNdefRecord>&, std::function<void(bool)>)>
           write_handler)
      : identifier_hex(std::move(id_hex)),
        writable(is_writable),
        max_capacity_bytes(max_bytes),
        records(std::move(initial_records)),
        writer(std::move(write_handler)) {}

  mutable std::mutex mutex;
  std::string identifier_hex;
  bool writable = false;
  int max_capacity_bytes = 0;
  std::vector<NfcNdefRecord> records;
  std::function<void(const std::vector<NfcNdefRecord>&, std::function<void(bool)>)> writer;
};

class NfcManager::Impl {
 public:
  explicit Impl(NfcManager* owner);
  ~Impl();

  bool IsEnabled() const;
  bool StartTagSession(const std::string& alert_message, bool invalidate_after_first_read);
  void SetSessionAlertMessage(const std::string& alert_message);
  void StopTagSession();
  bool IsSessionActive() const;

  void EmitTagDiscoveredSync(std::shared_ptr<NfcTag> tag);
  void EmitTagDiscoveredAsync(std::shared_ptr<NfcTag> tag);
  void EmitSessionStoppedAsync(NfcSessionStopReason reason, std::string message = "");

  static std::shared_ptr<NfcTag> CreateTag(std::unique_ptr<NfcTag::Impl> impl);

  NfcManager* owner = nullptr;
  struct Platform;
  std::unique_ptr<Platform> platform;
};

}  // namespace nativeapi
