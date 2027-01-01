#include "nfc_impl.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <utility>

#include "foundation/base64.h"
#include "foundation/dispatcher.h"

namespace nativeapi {
namespace nfc_internal {
namespace {

// NFC Forum RTD-URI 1.0 Table 3: URI Identifier Code prefixes (0x00..0x23).
constexpr std::array<const char*, 36> kUriPrefixes = {
    "",                           // 0x00: No prepending
    "http://www.",                // 0x01
    "https://www.",               // 0x02
    "http://",                    // 0x03
    "https://",                   // 0x04
    "tel:",                       // 0x05
    "mailto:",                    // 0x06
    "ftp://anonymous:anonymous@", // 0x07
    "ftp://ftp.",                 // 0x08
    "ftps://",                    // 0x09
    "sftp://",                    // 0x0A
    "smb://",                     // 0x0B
    "nfs://",                     // 0x0C
    "ftp://",                     // 0x0D
    "dav://",                     // 0x0E
    "news:",                      // 0x0F
    "telnet://",                  // 0x10
    "imap:",                      // 0x11
    "rtsp://",                    // 0x12
    "urn:",                       // 0x13
    "pop:",                       // 0x14
    "sip:",                       // 0x15
    "sips:",                      // 0x16
    "tftp:",                      // 0x17
    "btspp://",                   // 0x18
    "btl2cap://",                 // 0x19
    "btgoep://",                  // 0x1A
    "tcpobex://",                 // 0x1B
    "irdaobex://",                // 0x1C
    "file://",                    // 0x1D
    "urn:epc:id:",                // 0x1E
    "urn:epc:tag:",               // 0x1F
    "urn:epc:pat:",               // 0x20
    "urn:epc:raw:",               // 0x21
    "urn:epc:",                   // 0x22
    "urn:nfc:",                   // 0x23
};

int Base64Value(unsigned char c) {
  if (c >= 'A' && c <= 'Z')
    return c - 'A';
  if (c >= 'a' && c <= 'z')
    return 26 + (c - 'a');
  if (c >= '0' && c <= '9')
    return 52 + (c - '0');
  if (c == '+')
    return 62;
  if (c == '/')
    return 63;
  return -1;
}

void AppendUtf8(std::string& out, uint32_t cp) {
  if (cp <= 0x7F) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp <= 0x10FFFF) {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

std::string DecodeUtf16ToUtf8(const uint8_t* data, size_t size) {
  if (size < 2)
    return {};
  bool little_endian = false;
  size_t offset = 0;
  if (data[0] == 0xFE && data[1] == 0xFF) {
    little_endian = false;
    offset = 2;
  } else if (data[0] == 0xFF && data[1] == 0xFE) {
    little_endian = true;
    offset = 2;
  }
  auto read_u16 = [&](size_t pos) -> uint16_t {
    if (little_endian) {
      return static_cast<uint16_t>(data[pos] | (static_cast<uint16_t>(data[pos + 1]) << 8));
    }
    return static_cast<uint16_t>((static_cast<uint16_t>(data[pos]) << 8) | data[pos + 1]);
  };
  std::string out;
  while (offset + 1 < size) {
    uint16_t unit = read_u16(offset);
    offset += 2;
    if (unit >= 0xD800 && unit <= 0xDBFF && offset + 1 < size) {
      uint16_t low = read_u16(offset);
      if (low >= 0xDC00 && low <= 0xDFFF) {
        offset += 2;
        uint32_t cp =
            0x10000u + ((static_cast<uint32_t>(unit - 0xD800) << 10) | (low - 0xDC00));
        AppendUtf8(out, cp);
        continue;
      }
    }
    AppendUtf8(out, unit);
  }
  return out;
}

bool LooksLikeUri(const std::string& value) {
  for (size_t i = 1; i < kUriPrefixes.size(); ++i) {
    const char* prefix = kUriPrefixes[i];
    const size_t len = std::strlen(prefix);
    if (value.size() >= len && value.compare(0, len, prefix) == 0) {
      return true;
    }
  }
  const size_t scheme_end = value.find("://");
  if (scheme_end != std::string::npos && scheme_end > 0) {
    for (size_t i = 0; i < scheme_end; ++i) {
      const unsigned char ch = static_cast<unsigned char>(value[i]);
      if (!(std::isalnum(ch) || ch == '+' || ch == '-' || ch == '.')) {
        return false;
      }
    }
    return true;
  }
  return false;
}

}  // namespace

std::string EncodeBase64(const uint8_t* bytes, size_t size) {
  return detail::Base64(bytes, size);
}

std::string EncodeBase64(const std::vector<uint8_t>& bytes) {
  return detail::Base64(bytes.data(), bytes.size());
}

bool DecodeBase64(const std::string& input, std::vector<uint8_t>& out) {
  out.clear();
  if (input.empty())
    return true;

  std::string cleaned;
  cleaned.reserve(input.size());
  for (unsigned char c : input) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      continue;
    cleaned.push_back(static_cast<char>(c));
  }
  if (cleaned.empty())
    return true;
  if (cleaned.size() % 4 != 0)
    return false;

  out.reserve((cleaned.size() / 4) * 3);
  for (size_t i = 0; i < cleaned.size(); i += 4) {
    const unsigned char c0 = static_cast<unsigned char>(cleaned[i]);
    const unsigned char c1 = static_cast<unsigned char>(cleaned[i + 1]);
    const unsigned char c2 = static_cast<unsigned char>(cleaned[i + 2]);
    const unsigned char c3 = static_cast<unsigned char>(cleaned[i + 3]);

    const int v0 = Base64Value(c0);
    const int v1 = Base64Value(c1);
    if (v0 < 0 || v1 < 0) {
      out.clear();
      return false;
    }

    const bool pad2 = (c2 == '=');
    const bool pad3 = (c3 == '=');
    if ((pad2 || pad3) && (i + 4 != cleaned.size())) {
      out.clear();
      return false;
    }
    if (pad2 && !pad3) {
      out.clear();
      return false;
    }

    const int v2 = pad2 ? 0 : Base64Value(c2);
    const int v3 = pad3 ? 0 : Base64Value(c3);
    if (v2 < 0 || v3 < 0) {
      out.clear();
      return false;
    }

    const uint32_t triple = (static_cast<uint32_t>(v0) << 18) |
                            (static_cast<uint32_t>(v1) << 12) |
                            (static_cast<uint32_t>(v2) << 6) | static_cast<uint32_t>(v3);
    out.push_back(static_cast<uint8_t>((triple >> 16) & 0xFF));
    if (!pad2) {
      out.push_back(static_cast<uint8_t>((triple >> 8) & 0xFF));
    }
    if (!pad3) {
      out.push_back(static_cast<uint8_t>(triple & 0xFF));
    }
  }
  return true;
}

std::string BytesToUpperHex(const uint8_t* bytes, size_t size) {
  if (!bytes || size == 0)
    return {};
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.resize(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out[i * 2] = kHex[(bytes[i] >> 4) & 0x0F];
    out[i * 2 + 1] = kHex[bytes[i] & 0x0F];
  }
  return out;
}

std::string BytesToUpperHex(const std::vector<uint8_t>& bytes) {
  return BytesToUpperHex(bytes.data(), bytes.size());
}

NfcTnfType TnfFromByte(uint8_t value) {
  switch (value & 0x07u) {
    case 0x00:
      return NfcTnfType::Empty;
    case 0x01:
      return NfcTnfType::WellKnown;
    case 0x02:
      return NfcTnfType::MimeMedia;
    case 0x03:
      return NfcTnfType::AbsoluteUri;
    case 0x04:
      return NfcTnfType::External;
    case 0x05:
      return NfcTnfType::Unknown;
    case 0x06:
      return NfcTnfType::Unchanged;
    default:
      return NfcTnfType::Unknown;
  }
}

uint8_t TnfToByte(NfcTnfType tnf) {
  switch (tnf) {
    case NfcTnfType::Empty:
      return 0x00;
    case NfcTnfType::WellKnown:
      return 0x01;
    case NfcTnfType::MimeMedia:
      return 0x02;
    case NfcTnfType::AbsoluteUri:
      return 0x03;
    case NfcTnfType::External:
      return 0x04;
    case NfcTnfType::Unknown:
      return 0x05;
    case NfcTnfType::Unchanged:
      return 0x06;
  }
  return 0x05;
}

std::string DecodeWellKnownUri(const std::vector<uint8_t>& payload) {
  if (payload.empty())
    return {};
  const uint8_t code = payload[0];
  std::string out;
  if (code < kUriPrefixes.size()) {
    out = kUriPrefixes[code];
  }
  out.append(reinterpret_cast<const char*>(payload.data() + 1), payload.size() - 1);
  return out;
}

std::vector<uint8_t> EncodeWellKnownUri(const std::string& uri) {
  uint8_t best_code = 0;
  size_t best_len = 0;
  for (size_t i = 1; i < kUriPrefixes.size(); ++i) {
    const char* prefix = kUriPrefixes[i];
    const size_t len = std::strlen(prefix);
    if (len > best_len && uri.size() >= len && uri.compare(0, len, prefix) == 0) {
      best_code = static_cast<uint8_t>(i);
      best_len = len;
    }
  }
  std::vector<uint8_t> payload;
  payload.reserve(1 + (uri.size() - best_len));
  payload.push_back(best_code);
  payload.insert(payload.end(), uri.begin() + static_cast<std::ptrdiff_t>(best_len), uri.end());
  return payload;
}

std::string DecodeWellKnownText(const std::vector<uint8_t>& payload) {
  if (payload.empty())
    return {};
  const uint8_t status = payload[0];
  const bool is_utf16 = (status & 0x80u) != 0;
  const size_t lang_len = status & 0x3Fu;
  if (1 + lang_len > payload.size())
    return {};
  const uint8_t* text_ptr = payload.data() + 1 + lang_len;
  const size_t text_len = payload.size() - 1 - lang_len;
  if (is_utf16) {
    return DecodeUtf16ToUtf8(text_ptr, text_len);
  }
  return std::string(reinterpret_cast<const char*>(text_ptr), text_len);
}

std::vector<uint8_t> EncodeWellKnownText(const std::string& text,
                                         const std::string& language_code) {
  std::string lang = language_code.empty() ? "en" : language_code;
  if (lang.size() > 63) {
    lang.resize(63);
  }
  std::vector<uint8_t> payload;
  payload.reserve(1 + lang.size() + text.size());
  payload.push_back(static_cast<uint8_t>(lang.size() & 0x3Fu));
  payload.insert(payload.end(), lang.begin(), lang.end());
  payload.insert(payload.end(), text.begin(), text.end());
  return payload;
}

NfcNdefRecord MakeNdefRecord(NfcTnfType tnf,
                             const std::vector<uint8_t>& type,
                             const std::vector<uint8_t>& id,
                             const std::vector<uint8_t>& payload) {
  NfcNdefRecord record;
  record.tnf = tnf;
  record.type_base64 = EncodeBase64(type);
  record.id_base64 = EncodeBase64(id);
  record.payload_base64 = EncodeBase64(payload);
  if (tnf == NfcTnfType::WellKnown && type.size() == 1) {
    if (type[0] == 'T') {
      record.decoded_text_or_uri = DecodeWellKnownText(payload);
    } else if (type[0] == 'U') {
      record.decoded_text_or_uri = DecodeWellKnownUri(payload);
    }
  }
  return record;
}

bool ResolveRecordBytes(const NfcNdefRecord& record, RawNdefRecord& out) {
  out = RawNdefRecord{};
  out.tnf = record.tnf;
  if (!DecodeBase64(record.type_base64, out.type) ||
      !DecodeBase64(record.id_base64, out.id) ||
      !DecodeBase64(record.payload_base64, out.payload)) {
    return false;
  }

  // Convenience fallback: when payload_base64 is omitted for a WellKnown record
  // but decoded_text_or_uri is supplied, synthesize the RTD-URI or RTD-Text payload.
  if (out.payload.empty() && !record.decoded_text_or_uri.empty() &&
      out.tnf == NfcTnfType::WellKnown) {
    if (out.type.size() == 1 && out.type[0] == 'U') {
      out.payload = EncodeWellKnownUri(record.decoded_text_or_uri);
    } else if (out.type.size() == 1 && out.type[0] == 'T') {
      out.payload = EncodeWellKnownText(record.decoded_text_or_uri);
    } else if (out.type.empty()) {
      if (LooksLikeUri(record.decoded_text_or_uri)) {
        out.type = {'U'};
        out.payload = EncodeWellKnownUri(record.decoded_text_or_uri);
      } else {
        out.type = {'T'};
        out.payload = EncodeWellKnownText(record.decoded_text_or_uri);
      }
    }
  }
  return true;
}

bool ResolveRecordsBytes(const std::vector<NfcNdefRecord>& records,
                         std::vector<RawNdefRecord>& out) {
  out.clear();
  if (records.empty())
    return false;
  out.reserve(records.size());
  for (const auto& record : records) {
    RawNdefRecord raw;
    if (!ResolveRecordBytes(record, raw)) {
      out.clear();
      return false;
    }
    out.push_back(std::move(raw));
  }
  return true;
}

bool EncodeNdefMessage(const std::vector<RawNdefRecord>& records, std::vector<uint8_t>& out) {
  out.clear();
  if (records.empty())
    return false;

  for (size_t i = 0; i < records.size(); ++i) {
    const auto& rec = records[i];
    if (rec.type.size() > 0xFF || rec.id.size() > 0xFF || rec.payload.size() > 0xFFFFFFFFu) {
      out.clear();
      return false;
    }
    const bool is_first = (i == 0);
    const bool is_last = (i + 1 == records.size());
    const bool is_short = (rec.payload.size() <= 0xFF);
    const bool has_id = !rec.id.empty();

    uint8_t header = TnfToByte(rec.tnf) & 0x07u;
    if (is_first)
      header |= 0x80u;  // MB
    if (is_last)
      header |= 0x40u;  // ME
    if (is_short)
      header |= 0x10u;  // SR
    if (has_id)
      header |= 0x08u;  // IL

    out.push_back(header);
    out.push_back(static_cast<uint8_t>(rec.type.size()));
    if (is_short) {
      out.push_back(static_cast<uint8_t>(rec.payload.size()));
    } else {
      const uint32_t len = static_cast<uint32_t>(rec.payload.size());
      out.push_back(static_cast<uint8_t>((len >> 24) & 0xFF));
      out.push_back(static_cast<uint8_t>((len >> 16) & 0xFF));
      out.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
      out.push_back(static_cast<uint8_t>(len & 0xFF));
    }
    if (has_id) {
      out.push_back(static_cast<uint8_t>(rec.id.size()));
    }
    out.insert(out.end(), rec.type.begin(), rec.type.end());
    out.insert(out.end(), rec.id.begin(), rec.id.end());
    out.insert(out.end(), rec.payload.begin(), rec.payload.end());
  }
  return true;
}

bool DecodeNdefMessage(const uint8_t* data, size_t size, std::vector<RawNdefRecord>& out) {
  out.clear();
  if (!data || size == 0)
    return false;

  size_t pos = 0;
  bool seen_mb = false;
  bool seen_me = false;

  while (pos < size) {
    if (pos + 2 > size) {
      out.clear();
      return false;
    }
    const uint8_t flags = data[pos++];
    const bool mb = (flags & 0x80u) != 0;
    const bool me = (flags & 0x40u) != 0;
    const bool sr = (flags & 0x10u) != 0;
    const bool il = (flags & 0x08u) != 0;
    const uint8_t tnf = flags & 0x07u;

    if (!seen_mb) {
      if (!mb) {
        out.clear();
        return false;
      }
      seen_mb = true;
    } else if (mb) {
      out.clear();
      return false;
    }

    const size_t type_len = data[pos++];
    uint32_t payload_len = 0;
    if (sr) {
      if (pos + 1 > size) {
        out.clear();
        return false;
      }
      payload_len = data[pos++];
    } else {
      if (pos + 4 > size) {
        out.clear();
        return false;
      }
      payload_len = (static_cast<uint32_t>(data[pos]) << 24) |
                    (static_cast<uint32_t>(data[pos + 1]) << 16) |
                    (static_cast<uint32_t>(data[pos + 2]) << 8) |
                    static_cast<uint32_t>(data[pos + 3]);
      pos += 4;
    }

    size_t id_len = 0;
    if (il) {
      if (pos + 1 > size) {
        out.clear();
        return false;
      }
      id_len = data[pos++];
    }

    if (size - pos < type_len) {
      out.clear();
      return false;
    }
    RawNdefRecord rec;
    rec.tnf = TnfFromByte(tnf);
    rec.type.assign(data + pos, data + pos + type_len);
    pos += type_len;

    if (size - pos < id_len) {
      out.clear();
      return false;
    }
    rec.id.assign(data + pos, data + pos + id_len);
    pos += id_len;

    if (size - pos < payload_len) {
      out.clear();
      return false;
    }
    rec.payload.assign(data + pos, data + pos + payload_len);
    pos += payload_len;

    out.push_back(std::move(rec));
    if (me) {
      seen_me = true;
      break;
    }
  }

  if (!seen_me) {
    out.clear();
    return false;
  }
  return true;
}

void DeliverWriteCallback(std::function<void(bool)> callback, bool success) {
  if (!callback)
    return;
  auto shared_cb = std::make_shared<std::function<void(bool)>>(std::move(callback));
  if (!RunOnMainThread([shared_cb, success]() { (*shared_cb)(success); })) {
    if (!IsMainThreadDispatchSupported()) {
      (*shared_cb)(success);
    }
  }
}

std::shared_ptr<NfcTag> Access::CreateTag(
    std::string identifier_hex,
    bool writable,
    int max_capacity_bytes,
    std::vector<NfcNdefRecord> records,
    std::function<void(const std::vector<NfcNdefRecord>&, std::function<void(bool)>)> writer) {
  auto impl = std::make_unique<NfcTag::Impl>(std::move(identifier_hex), writable,
                                             max_capacity_bytes, std::move(records),
                                             std::move(writer));
  return std::shared_ptr<NfcTag>(new NfcTag(std::move(impl)));
}

void Access::EmitTagDiscoveredSync(NfcManager* manager, std::shared_ptr<NfcTag> tag) {
  if (manager && tag) {
    manager->Emit<NfcTagDiscoveredEvent>(std::move(tag));
  }
}

void Access::EmitTagDiscoveredAsync(NfcManager* manager, std::shared_ptr<NfcTag> tag) {
  if (manager && tag) {
    manager->EmitAsync<NfcTagDiscoveredEvent>(std::move(tag));
  }
}

void Access::EmitSessionStoppedAsync(NfcManager* manager,
                                     NfcSessionStopReason reason,
                                     std::string message) {
  if (manager) {
    manager->EmitAsync<NfcSessionStoppedEvent>(reason, std::move(message));
  }
}

}  // namespace nfc_internal

NfcTag::NfcTag(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

NfcTag::~NfcTag() = default;

std::string NfcTag::GetIdentifierHex() const {
  if (!pimpl_)
    return {};
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->identifier_hex;
}

bool NfcTag::IsWritable() const {
  if (!pimpl_)
    return false;
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->writable;
}

int NfcTag::GetMaxCapacityBytes() const {
  if (!pimpl_)
    return 0;
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->max_capacity_bytes;
}

size_t NfcTag::GetRecordCount() const {
  if (!pimpl_)
    return 0;
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  return pimpl_->records.size();
}

NfcNdefRecord NfcTag::GetRecordAt(size_t index) const {
  if (!pimpl_)
    return NfcNdefRecord{NfcTnfType::Empty, {}, {}, {}, {}};
  std::lock_guard<std::mutex> lock(pimpl_->mutex);
  if (index >= pimpl_->records.size())
    return NfcNdefRecord{NfcTnfType::Empty, {}, {}, {}, {}};
  return pimpl_->records[index];
}

void NfcTag::WriteNdef(const std::vector<NfcNdefRecord>& records,
                       std::function<void(bool)> callback) {
  if (!pimpl_) {
    nfc_internal::DeliverWriteCallback(std::move(callback), false);
    return;
  }

  std::vector<nfc_internal::RawNdefRecord> validated;
  if (!nfc_internal::ResolveRecordsBytes(records, validated)) {
    nfc_internal::DeliverWriteCallback(std::move(callback), false);
    return;
  }

  std::function<void(const std::vector<NfcNdefRecord>&, std::function<void(bool)>)> writer;
  {
    std::lock_guard<std::mutex> lock(pimpl_->mutex);
    if (!pimpl_->writable || !pimpl_->writer) {
      nfc_internal::DeliverWriteCallback(std::move(callback), false);
      return;
    }
    writer = pimpl_->writer;
  }

  writer(records, std::move(callback));
}

std::shared_ptr<NfcTag> NfcManager::Impl::CreateTag(std::unique_ptr<NfcTag::Impl> impl) {
  return std::shared_ptr<NfcTag>(new NfcTag(std::move(impl)));
}

void NfcManager::Impl::EmitTagDiscoveredSync(std::shared_ptr<NfcTag> tag) {
  if (owner && tag) {
    owner->Emit<NfcTagDiscoveredEvent>(std::move(tag));
  }
}

void NfcManager::Impl::EmitTagDiscoveredAsync(std::shared_ptr<NfcTag> tag) {
  if (owner && tag) {
    owner->EmitAsync<NfcTagDiscoveredEvent>(std::move(tag));
  }
}

void NfcManager::Impl::EmitSessionStoppedAsync(NfcSessionStopReason reason, std::string message) {
  if (owner) {
    owner->EmitAsync<NfcSessionStoppedEvent>(reason, std::move(message));
  }
}

NfcManager& NfcManager::GetInstance() {
  static NfcManager instance;
  return instance;
}

NfcManager::NfcManager() : pimpl_(std::make_unique<Impl>(this)) {}

NfcManager::~NfcManager() {
  ShutdownEmitter();
  if (pimpl_) {
    pimpl_->StopTagSession();
  }
}

bool NfcManager::IsEnabled() const {
  return pimpl_ && pimpl_->IsEnabled();
}

bool NfcManager::StartTagSession(const std::string& alert_message,
                                 bool invalidate_after_first_read) {
  return pimpl_ && pimpl_->StartTagSession(alert_message, invalidate_after_first_read);
}

void NfcManager::SetSessionAlertMessage(const std::string& alert_message) {
  if (pimpl_) {
    pimpl_->SetSessionAlertMessage(alert_message);
  }
}

void NfcManager::StopTagSession() {
  if (pimpl_) {
    pimpl_->StopTagSession();
  }
}

bool NfcManager::IsSessionActive() const {
  return pimpl_ && pimpl_->IsSessionActive();
}

void NfcManager::StartEventListening() {}

void NfcManager::StopEventListening() {}

}  // namespace nativeapi
