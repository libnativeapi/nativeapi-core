#pragma once

// Internal shared helpers for SecureStorage platform implementations and unit tests.
// Not part of the public C++ API or C ABI.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../secure_storage.h"

namespace nativeapi::secure_storage_detail {

// Maximum raw payload size supported across all platforms (64 KiB).
constexpr size_t kMaxValueBytes = 65536;

// OHOS OH_Asset fast-path value cap (1024-byte secret limit minus 1 format marker byte).
constexpr size_t kOhosAssetMaxValueBytes = 1023;

// OHOS OH_Asset format marker bytes.
constexpr uint8_t kOhosMarkerLegacyEmpty = 0x00;
constexpr uint8_t kOhosMarkerDirect = 0x01;
constexpr uint8_t kOhosMarkerHuksEnvelope = 0x02;
constexpr uint8_t kOhosEnvelopeVersion = 0x01;

// Fixed sizes for the 0x02 HUKS AES-256-GCM envelope stored inside OH_Asset (< 160 bytes).
constexpr size_t kGcmIvBytes = 12;
constexpr size_t kGcmTagBytes = 16;
constexpr size_t kSha256Bytes = 32;
constexpr size_t kOhosFileIdBytes = 16;
// 1(marker) + 1(version) + 12(iv) + 16(tag) + 4(ciphertext_len) + 32(sha256) + 16(file_id) = 82 bytes
constexpr size_t kOhosEnvelopeRecordBytes =
    1 + 1 + kGcmIvBytes + kGcmTagBytes + 4 + kSha256Bytes + kOhosFileIdBytes;

inline bool HasEmbeddedNul(const std::string& value) {
  return value.find('\0') != std::string::npos;
}

inline bool IsValidScope(const std::string& scope) {
  return !HasEmbeddedNul(scope);
}

inline bool IsValidKey(const std::string& key) {
  return !HasEmbeddedNul(key);
}

inline bool IsValidValueSize(size_t size) {
  return size <= kMaxValueBytes;
}

inline void WriteU32LE(std::string& out, uint32_t value) {
  out.push_back(static_cast<char>(value & 0xFFu));
  out.push_back(static_cast<char>((value >> 8) & 0xFFu));
  out.push_back(static_cast<char>((value >> 16) & 0xFFu));
  out.push_back(static_cast<char>((value >> 24) & 0xFFu));
}

inline uint32_t ReadU32LE(const uint8_t* ptr) {
  return static_cast<uint32_t>(ptr[0]) | (static_cast<uint32_t>(ptr[1]) << 8) |
         (static_cast<uint32_t>(ptr[2]) << 16) | (static_cast<uint32_t>(ptr[3]) << 24);
}

inline std::string HexEncode(const uint8_t* data, size_t size) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out.push_back(kHex[(data[i] >> 4) & 0x0Fu]);
    out.push_back(kHex[data[i] & 0x0Fu]);
  }
  return out;
}

inline std::string HexEncode(const std::string& data) {
  return HexEncode(reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

// Self-contained FIPS 180-4 SHA-256 for deterministic scope/key hashing and envelope digests.
inline std::array<uint8_t, kSha256Bytes> Sha256(const uint8_t* data, size_t len) {
  static constexpr uint32_t kK[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u};

  auto rotr = [](uint32_t x, uint32_t n) -> uint32_t { return (x >> n) | (x << (32u - n)); };

  uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                   0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};

  auto process_block = [&](const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
             (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
             (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
             static_cast<uint32_t>(block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; ++i) {
      const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = hh + S1 + ch + kK[i] + w[i];
      const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = S0 + maj;
      hh = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
  };

  size_t offset = 0;
  while (len - offset >= 64) {
    process_block(data + offset);
    offset += 64;
  }

  uint8_t tail[128];
  std::memset(tail, 0, sizeof(tail));
  const size_t rem = len - offset;
  if (rem > 0) {
    std::memcpy(tail, data + offset, rem);
  }
  tail[rem] = 0x80u;
  const size_t total_tail = (rem + 1 + 8 <= 64) ? 64 : 128;
  const uint64_t bit_len = static_cast<uint64_t>(len) * 8u;
  for (int i = 0; i < 8; ++i) {
    tail[total_tail - 1 - i] = static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFFu);
  }
  process_block(tail);
  if (total_tail == 128) {
    process_block(tail + 64);
  }

  std::array<uint8_t, kSha256Bytes> digest{};
  for (int i = 0; i < 8; ++i) {
    digest[i * 4] = static_cast<uint8_t>((h[i] >> 24) & 0xFFu);
    digest[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFFu);
    digest[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFFu);
    digest[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFFu);
  }
  return digest;
}

inline std::array<uint8_t, kSha256Bytes> Sha256(const std::string& data) {
  return Sha256(reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

inline std::string HexSha256(const std::string& data) {
  const auto digest = Sha256(data);
  return HexEncode(digest.data(), digest.size());
}

inline std::string Base64Encode(const uint8_t* data, size_t size) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (size == 0) {
    return {};
  }
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  size_t i = 0;
  while (i + 3 <= size) {
    const uint32_t triple = (static_cast<uint32_t>(data[i]) << 16) |
                            (static_cast<uint32_t>(data[i + 1]) << 8) |
                            static_cast<uint32_t>(data[i + 2]);
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 6) & 0x3Fu]);
    out.push_back(kAlphabet[triple & 0x3Fu]);
    i += 3;
  }
  const size_t rem = size - i;
  if (rem == 1) {
    const uint32_t triple = static_cast<uint32_t>(data[i]) << 16;
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back('=');
    out.push_back('=');
  } else if (rem == 2) {
    const uint32_t triple =
        (static_cast<uint32_t>(data[i]) << 16) | (static_cast<uint32_t>(data[i + 1]) << 8);
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 6) & 0x3Fu]);
    out.push_back('=');
  }
  return out;
}

inline std::string Base64Encode(const std::string& bytes) {
  return Base64Encode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

// Strict RFC 4648 standard Base64 decode. Rejects whitespace, non-alphabet
// characters, malformed padding, non-zero trailing pad bits, and length % 4 != 0.
inline bool Base64Decode(const std::string& input, std::string& out_bytes) {
  out_bytes.clear();
  if (input.empty()) {
    return true;
  }
  if ((input.size() % 4) != 0) {
    return false;
  }
  auto decode_char = [](unsigned char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };

  out_bytes.reserve((input.size() / 4) * 3);
  for (size_t i = 0; i < input.size(); i += 4) {
    const unsigned char c0 = static_cast<unsigned char>(input[i]);
    const unsigned char c1 = static_cast<unsigned char>(input[i + 1]);
    const unsigned char c2 = static_cast<unsigned char>(input[i + 2]);
    const unsigned char c3 = static_cast<unsigned char>(input[i + 3]);

    const int v0 = decode_char(c0);
    const int v1 = decode_char(c1);
    if (v0 < 0 || v1 < 0) {
      out_bytes.clear();
      return false;
    }

    const bool last_quartet = (i + 4 == input.size());
    if (c2 == '=') {
      if (!last_quartet || c3 != '=' || (v1 & 0x0F) != 0) {
        out_bytes.clear();
        return false;
      }
      out_bytes.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
      break;
    }

    const int v2 = decode_char(c2);
    if (v2 < 0) {
      out_bytes.clear();
      return false;
    }

    if (c3 == '=') {
      if (!last_quartet || (v2 & 0x03) != 0) {
        out_bytes.clear();
        return false;
      }
      out_bytes.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
      out_bytes.push_back(static_cast<char>(((v1 & 0x0F) << 4) | (v2 >> 2)));
      break;
    }

    const int v3 = decode_char(c3);
    if (v3 < 0) {
      out_bytes.clear();
      return false;
    }
    out_bytes.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
    out_bytes.push_back(static_cast<char>(((v1 & 0x0F) << 4) | (v2 >> 2)));
    out_bytes.push_back(static_cast<char>(((v2 & 0x03) << 6) | v3));
  }
  return true;
}

inline std::vector<std::string> FilterKeysWithPrefix(const std::vector<std::string>& keys,
                                                     const std::string& prefix) {
  std::vector<std::string> matched;
  if (HasEmbeddedNul(prefix)) {
    return matched;
  }
  for (const auto& key : keys) {
    if (key.size() >= prefix.size() && key.compare(0, prefix.size(), prefix) == 0) {
      matched.push_back(key);
    }
  }
  std::sort(matched.begin(), matched.end());
  return matched;
}

// ---------------------------------------------------------------------------
// OHOS 0x02 HUKS Envelope Record (stored inside OH_Asset, exactly 82 bytes)
// ---------------------------------------------------------------------------

struct OhosEnvelopeRecord {
  uint8_t version = kOhosEnvelopeVersion;
  std::array<uint8_t, kGcmIvBytes> iv{};
  std::array<uint8_t, kGcmTagBytes> tag{};
  uint32_t ciphertext_len = 0;
  std::array<uint8_t, kSha256Bytes> ciphertext_sha256{};
  std::array<uint8_t, kOhosFileIdBytes> file_id{};
};

inline std::string SerializeOhosEnvelope(const OhosEnvelopeRecord& rec) {
  std::string out;
  out.reserve(kOhosEnvelopeRecordBytes);
  out.push_back(static_cast<char>(kOhosMarkerHuksEnvelope));
  out.push_back(static_cast<char>(rec.version));
  out.append(reinterpret_cast<const char*>(rec.iv.data()), rec.iv.size());
  out.append(reinterpret_cast<const char*>(rec.tag.data()), rec.tag.size());
  WriteU32LE(out, rec.ciphertext_len);
  out.append(reinterpret_cast<const char*>(rec.ciphertext_sha256.data()),
             rec.ciphertext_sha256.size());
  out.append(reinterpret_cast<const char*>(rec.file_id.data()), rec.file_id.size());
  return out;
}

inline bool ParseOhosEnvelope(const std::string& raw, OhosEnvelopeRecord& out) {
  if (raw.size() != kOhosEnvelopeRecordBytes) {
    return false;
  }
  const auto* bytes = reinterpret_cast<const uint8_t*>(raw.data());
  if (bytes[0] != kOhosMarkerHuksEnvelope || bytes[1] != kOhosEnvelopeVersion) {
    return false;
  }
  out.version = bytes[1];
  size_t pos = 2;
  std::memcpy(out.iv.data(), bytes + pos, kGcmIvBytes);
  pos += kGcmIvBytes;
  std::memcpy(out.tag.data(), bytes + pos, kGcmTagBytes);
  pos += kGcmTagBytes;
  out.ciphertext_len = ReadU32LE(bytes + pos);
  pos += 4;
  std::memcpy(out.ciphertext_sha256.data(), bytes + pos, kSha256Bytes);
  pos += kSha256Bytes;
  std::memcpy(out.file_id.data(), bytes + pos, kOhosFileIdBytes);
  return out.ciphertext_len <= kMaxValueBytes;
}

inline bool ParseOhosDirectSecret(const std::string& raw, std::string& out_value) {
  if (raw.empty()) {
    return false;
  }
  const uint8_t marker = static_cast<uint8_t>(raw[0]);
  if (marker == kOhosMarkerDirect) {
    out_value = raw.substr(1);
    return true;
  }
  if (marker == kOhosMarkerLegacyEmpty) {
    // Support legacy 0x00 empty-string marker (and any payload after 0x00).
    out_value = raw.size() > 1 ? raw.substr(1) : std::string{};
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Windows DPAPI Plaintext Record Envelope (encrypted as a whole via CryptProtectData)
// ---------------------------------------------------------------------------

struct WindowsPlaintextRecord {
  SecureStorageAccessibility accessibility = SecureStorageAccessibility::AfterFirstUnlock;
  std::string key;
  std::string value;
};

inline std::string SerializeWindowsRecord(const WindowsPlaintextRecord& rec) {
  std::string out;
  out.reserve(14 + rec.key.size() + rec.value.size());
  out.append("NSEC", 4);
  out.push_back(static_cast<char>(1));  // version
  out.push_back(static_cast<char>(static_cast<uint8_t>(rec.accessibility)));
  WriteU32LE(out, static_cast<uint32_t>(rec.key.size()));
  WriteU32LE(out, static_cast<uint32_t>(rec.value.size()));
  out.append(rec.key);
  out.append(rec.value);
  return out;
}

inline bool ParseWindowsRecord(const uint8_t* data, size_t size, WindowsPlaintextRecord& out) {
  if (!data || size < 14) {
    return false;
  }
  if (std::memcmp(data, "NSEC", 4) != 0 || data[4] != 1) {
    return false;
  }
  const uint8_t acc = data[5];
  if (acc > static_cast<uint8_t>(SecureStorageAccessibility::WhenUnlockedThisDeviceOnly)) {
    return false;
  }
  const uint32_t key_len = ReadU32LE(data + 6);
  const uint32_t val_len = ReadU32LE(data + 10);
  if (val_len > kMaxValueBytes ||
      static_cast<uint64_t>(14) + key_len + val_len != static_cast<uint64_t>(size)) {
    return false;
  }
  out.accessibility = static_cast<SecureStorageAccessibility>(acc);
  out.key.assign(reinterpret_cast<const char*>(data + 14), key_len);
  out.value.assign(reinterpret_cast<const char*>(data + 14 + key_len), val_len);
  return true;
}

// ---------------------------------------------------------------------------
// Android AES-256-GCM Record & noBackupFilesDir File Envelopes
// ---------------------------------------------------------------------------

struct AndroidCipherRecord {
  uint8_t key_variant = 0;  // 0 = AfterFirstUnlock, 1 = WhenUnlocked
  std::vector<uint8_t> iv;
  std::vector<uint8_t> ciphertext_and_tag;
};

inline std::string SerializeAndroidCipherRecord(const AndroidCipherRecord& rec) {
  std::string out;
  out.reserve(3 + rec.iv.size() + rec.ciphertext_and_tag.size());
  out.push_back(static_cast<char>(1));  // version
  out.push_back(static_cast<char>(rec.key_variant));
  out.push_back(static_cast<char>(static_cast<uint8_t>(rec.iv.size())));
  if (!rec.iv.empty()) {
    out.append(reinterpret_cast<const char*>(rec.iv.data()), rec.iv.size());
  }
  if (!rec.ciphertext_and_tag.empty()) {
    out.append(reinterpret_cast<const char*>(rec.ciphertext_and_tag.data()),
               rec.ciphertext_and_tag.size());
  }
  return out;
}

inline bool ParseAndroidCipherRecord(const std::string& raw, AndroidCipherRecord& out) {
  if (raw.size() < 3) {
    return false;
  }
  const auto* bytes = reinterpret_cast<const uint8_t*>(raw.data());
  if (bytes[0] != 1 || bytes[1] > 1) {
    return false;
  }
  const size_t iv_len = bytes[2];
  if (iv_len == 0 || raw.size() < 3 + iv_len + kGcmTagBytes) {
    return false;
  }
  out.key_variant = bytes[1];
  out.iv.assign(bytes + 3, bytes + 3 + iv_len);
  out.ciphertext_and_tag.assign(bytes + 3 + iv_len, bytes + raw.size());
  return true;
}

inline std::string SerializeAndroidNoBackupFile(const std::string& key,
                                                const std::string& cipher_record) {
  std::string out;
  out.reserve(12 + key.size() + cipher_record.size());
  out.append("NASB", 4);
  WriteU32LE(out, static_cast<uint32_t>(key.size()));
  WriteU32LE(out, static_cast<uint32_t>(cipher_record.size()));
  out.append(key);
  out.append(cipher_record);
  return out;
}

inline bool ParseAndroidNoBackupFile(const std::string& raw,
                                     std::string& out_key,
                                     std::string& out_cipher_record) {
  if (raw.size() < 12) {
    return false;
  }
  const auto* bytes = reinterpret_cast<const uint8_t*>(raw.data());
  if (std::memcmp(bytes, "NASB", 4) != 0) {
    return false;
  }
  const uint32_t key_len = ReadU32LE(bytes + 4);
  const uint32_t rec_len = ReadU32LE(bytes + 8);
  if (static_cast<uint64_t>(12) + key_len + rec_len != static_cast<uint64_t>(raw.size())) {
    return false;
  }
  out_key.assign(raw.data() + 12, key_len);
  out_cipher_record.assign(raw.data() + 12 + key_len, rec_len);
  return true;
}

inline std::string BuildAad(const std::string& scope, const std::string& key) {
  return "nativeapi.secstore.v1:" + std::to_string(scope.size()) + ":" + scope + ":" +
         std::to_string(key.size()) + ":" + key;
}

}  // namespace nativeapi::secure_storage_detail
