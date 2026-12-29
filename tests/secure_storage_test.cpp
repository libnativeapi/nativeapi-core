#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#ifdef __ANDROID__
#include <atomic>
#include <thread>
#endif

#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#include <wincred.h>
#endif

#include "../src/capi/secure_storage_c.h"
#include "../src/platform/shared/secure_storage_common.h"
#include "../src/secure_storage.h"

namespace {

using namespace nativeapi;
using namespace nativeapi::secure_storage_detail;

int g_failures = 0;

void Check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "[FAIL] " << msg << "\n";
    ++g_failures;
  }
}

void TestSha256() {
  // Standard FIPS 180-4 test vectors.
  Check(HexSha256("") ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "SHA-256 empty string");
  Check(HexSha256("abc") ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 'abc'");
  Check(HexSha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "SHA-256 448-bit multi-block");
}

void TestBase64() {
  std::string out;
  Check(Base64Encode("").empty(), "Base64Encode empty");
  Check(Base64Decode("", out) && out.empty(), "Base64Decode empty");

  Check(Base64Encode("f") == "Zg==", "Base64Encode 'f'");
  Check(Base64Encode("fo") == "Zm8=", "Base64Encode 'fo'");
  Check(Base64Encode("foo") == "Zm9v", "Base64Encode 'foo'");
  Check(Base64Encode("foobar") == "Zm9vYmFy", "Base64Encode 'foobar'");

  // Binary payload containing embedded 0x00 bytes and all 256 byte values.
  std::string binary;
  binary.reserve(8192);
  for (size_t i = 0; i < 8192; ++i) {
    binary.push_back(static_cast<char>((i % 7 == 0) ? 0x00 : (i & 0xFF)));
  }
  const std::string encoded = Base64Encode(binary);
  Check(!encoded.empty() && encoded.find('\0') == std::string::npos,
        "Base64Encode binary has no NUL");
  Check(Base64Decode(encoded, out) && out == binary,
        "Base64Decode 8 KiB binary with 0x00 round-trip");

  // 64 KiB boundary round-trip.
  const std::string max_blob(kMaxValueBytes, '\0');
  Check(Base64Decode(Base64Encode(max_blob), out) && out.size() == kMaxValueBytes &&
            out == max_blob,
        "Base64Decode 64 KiB all-zero payload");

  // Strict rejection of malformed Base64.
  Check(!Base64Decode("abc", out), "Base64Decode rejects length % 4 != 0");
  Check(!Base64Decode("====", out), "Base64Decode rejects leading padding");
  Check(!Base64Decode("ab=c", out), "Base64Decode rejects mid-block padding");
  Check(!Base64Decode("Zh==", out), "Base64Decode rejects non-zero trailing pad bits (2-pad)");
  Check(!Base64Decode("Zm9=", out), "Base64Decode rejects non-zero trailing pad bits (1-pad)");
  Check(!Base64Decode("Zm9v\n", out), "Base64Decode rejects whitespace");
  Check(!Base64Decode("Zm9!", out), "Base64Decode rejects non-alphabet chars");
}

void TestOhosEnvelopeFormat() {
  // Verify exact record size fits comfortably under OH_Asset's 160-byte budget.
  static_assert(kOhosEnvelopeRecordBytes == 82, "OHOS 0x02 envelope must be 82 bytes");
  static_assert(kOhosEnvelopeRecordBytes < 160, "OHOS 0x02 envelope must be < 160 bytes");

  // Legacy 0x00 and 0x01 markers.
  std::string direct;
  Check(ParseOhosDirectSecret(std::string(1, '\0'), direct) && direct.empty(),
        "OHOS legacy 0x00 empty marker");
  Check(ParseOhosDirectSecret(std::string(1, '\1'), direct) && direct.empty(),
        "OHOS 0x01 empty marker");
  Check(ParseOhosDirectSecret(std::string("\1hello\0world", 12), direct) &&
            direct == std::string("hello\0world", 11),
        "OHOS 0x01 payload preserves embedded NUL");
  Check(!ParseOhosDirectSecret(std::string("\2abc", 4), direct),
        "OHOS direct parser rejects 0x02 envelope marker");

  // 0x02 envelope round-trip for an 8 KiB JWT-sized payload and 64 KiB max payload.
  OhosEnvelopeRecord rec;
  for (size_t i = 0; i < rec.iv.size(); ++i) rec.iv[i] = static_cast<uint8_t>(i + 1);
  for (size_t i = 0; i < rec.tag.size(); ++i) rec.tag[i] = static_cast<uint8_t>(0xA0 + i);
  rec.ciphertext_len = 8192;
  rec.ciphertext_sha256 = Sha256(std::string(8192, 'J'));
  for (size_t i = 0; i < rec.file_id.size(); ++i) rec.file_id[i] = static_cast<uint8_t>(0x50 + i);

  const std::string raw = SerializeOhosEnvelope(rec);
  Check(raw.size() == kOhosEnvelopeRecordBytes, "OHOS 0x02 serialized size == 82");
  Check(static_cast<uint8_t>(raw[0]) == kOhosMarkerHuksEnvelope, "OHOS 0x02 marker byte");

  OhosEnvelopeRecord parsed;
  Check(ParseOhosEnvelope(raw, parsed), "OHOS 0x02 parse succeeds");
  Check(parsed.version == kOhosEnvelopeVersion && parsed.iv == rec.iv && parsed.tag == rec.tag &&
            parsed.ciphertext_len == 8192 && parsed.ciphertext_sha256 == rec.ciphertext_sha256 &&
            parsed.file_id == rec.file_id,
        "OHOS 0x02 parsed fields match exactly");

  // Tampered / oversized / truncated envelopes are rejected.
  std::string bad_version = raw;
  bad_version[1] = 0x7F;
  Check(!ParseOhosEnvelope(bad_version, parsed), "OHOS 0x02 rejects unknown version");
  Check(!ParseOhosEnvelope(raw.substr(0, raw.size() - 1), parsed),
        "OHOS 0x02 rejects truncated record");

  OhosEnvelopeRecord oversize = rec;
  oversize.ciphertext_len = static_cast<uint32_t>(kMaxValueBytes + 1);
  Check(!ParseOhosEnvelope(SerializeOhosEnvelope(oversize), parsed),
        "OHOS 0x02 rejects ciphertext_len > 64 KiB");
}

void TestWindowsAndAndroidEnvelopes() {
  // Windows DPAPI plaintext record framing.
  WindowsPlaintextRecord wrec;
  wrec.accessibility = SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly;
  wrec.key = "oauth.jwt";
  wrec.value = std::string(8192, 'A');
  wrec.value[10] = '\0';
  const std::string wraw = SerializeWindowsRecord(wrec);
  WindowsPlaintextRecord wparsed;
  Check(ParseWindowsRecord(reinterpret_cast<const uint8_t*>(wraw.data()), wraw.size(), wparsed) &&
            wparsed.accessibility == wrec.accessibility && wparsed.key == wrec.key &&
            wparsed.value == wrec.value,
        "Windows DPAPI plaintext record round-trip with 8 KiB + NUL");

  std::string wbad = wraw;
  wbad[0] = 'X';
  Check(!ParseWindowsRecord(reinterpret_cast<const uint8_t*>(wbad.data()), wbad.size(), wparsed),
        "Windows record rejects corrupt magic");

  // Android AES-GCM cipher record + noBackupFilesDir file framing.
  AndroidCipherRecord arec;
  arec.key_variant = 1;
  arec.iv = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
  arec.ciphertext_and_tag.assign(4096 + kGcmTagBytes, 0x5A);
  const std::string araw = SerializeAndroidCipherRecord(arec);
  AndroidCipherRecord aparsed;
  Check(ParseAndroidCipherRecord(araw, aparsed) && aparsed.key_variant == 1 &&
            aparsed.iv == arec.iv && aparsed.ciphertext_and_tag == arec.ciphertext_and_tag,
        "Android cipher record round-trip");

  const std::string nb_raw = SerializeAndroidNoBackupFile("auth.passkey", araw);
  std::string nb_key;
  std::string nb_rec;
  Check(ParseAndroidNoBackupFile(nb_raw, nb_key, nb_rec) && nb_key == "auth.passkey" &&
            nb_rec == araw,
        "Android noBackupFilesDir file envelope round-trip");

  // Prefix filter helper.
  const std::vector<std::string> all_keys = {"zeta", "auth.refresh", "auth.access", "beta", ""};
  const auto auth_keys = FilterKeysWithPrefix(all_keys, "auth.");
  Check(auth_keys.size() == 2 && auth_keys[0] == "auth.access" && auth_keys[1] == "auth.refresh",
        "FilterKeysWithPrefix filters and sorts");
  Check(FilterKeysWithPrefix(all_keys, "").size() == 5, "FilterKeysWithPrefix empty prefix");
  Check(FilterKeysWithPrefix(all_keys, std::string("a\0b", 3)).empty(),
        "FilterKeysWithPrefix rejects embedded NUL");
}

std::string UniqueTestScope(const char* suffix) {
  const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
#if defined(__wasi__)
  constexpr long pid = 0;
#elif !defined(_WIN32)
  const auto pid = static_cast<long>(getpid());
#else
  const auto pid = static_cast<long>(GetCurrentProcessId());
#endif
  return std::string("nativeapi.test.secstore.") + std::to_string(pid) + "." +
         std::to_string(now) + "." + suffix;
}

#ifdef _WIN32
void TestLegacyWindowsCredentials() {
  const std::string scope = UniqueTestScope("legacy");
  const std::string child = scope + ":child";
  const std::string binary("a\0b", 3);

  // Reproduce the pre-DPAPI writer, including its UserName scope marker.
  auto seed = [](const std::string& name, const std::string& key, std::string value) {
    std::wstring user(name.begin(), name.end());
    std::wstring target = L"nativeapi:" + user + L":" + std::wstring(key.begin(), key.end());
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.TargetName = target.data();
    cred.UserName = user.data();
    cred.CredentialBlobSize = static_cast<DWORD>(value.size());
    cred.CredentialBlob = value.empty() ? nullptr : reinterpret_cast<LPBYTE>(value.data());
    return CredWriteW(&cred, 0) != FALSE;
  };
  if (!seed(scope, "binary", binary)) {
    const auto error = GetLastError();
    if (error == ERROR_NO_SUCH_LOGON_SESSION) {
      std::cerr << "[SKIP] Credential Manager needs an interactive logon session\n";
      return;
    }
    Check(false, "Seed legacy credential");
    return;
  }
  Check(seed(scope, "empty", "") && seed(child, "key", "other"), "Seed legacy scopes");
  SecureStorage store(scope);
  Check(store.Contains("binary") && store.Read("binary").value == binary, "Read legacy bytes");
  Check(store.Read("empty").status == SecureStorageStatus::Ok && store.Get("empty", "x").empty(),
        "Legacy empty value is present");
  Check(store.GetKeys() == std::vector<std::string>({"binary", "empty"}),
        "Enumerate only this scope's legacy keys");
  Check(!store.Contains("child:key") && !store.Remove("child:key"), "Reject ambiguous scope");
  const auto target = L"nativeapi:" + std::wstring(scope.begin(), scope.end()) + L":binary";
  PCREDENTIALW old = nullptr;
  Check(!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &old) && GetLastError() == ERROR_NOT_FOUND,
        "Opening the scope migrates and retires the old credential");
  if (old)
    CredFree(old);
  Check(store.Set("binary", "current"), "Write current value after import");
  Check(seed(scope, "binary", "stale") && SecureStorage(scope).Get("binary") == "current",
        "DPAPI takes precedence when both stores have a value");
  Check(store.GetAll() == std::map<std::string, std::string>{{"binary", "current"}, {"empty", ""}},
        "Mixed enumeration gives one value per key");
  Check(store.Remove("binary") && !store.Contains("binary"), "Remove cannot revive stale data");
  Check(store.Set("new", "v") && store.Clear() && SecureStorage(scope).GetKeys().empty(),
        "Cleared entries stay absent when reopening the scope");
  SecureStorage nested(child);
  Check(nested.Get("key") == "other", "Clear preserves nested scope");
  Check(nested.Remove("key") && !SecureStorage(child).Contains("key"), "Remove imported entry");
  std::cout << "Credential Manager migration checks completed\n";
}
#endif

#ifdef __ANDROID__
void TestConcurrentFirstWrites() {
  const auto scope = UniqueTestScope("concurrent");
  constexpr size_t count = 4;
  std::array<bool, count> written{};
  std::atomic<size_t> ready{0};
  std::vector<std::thread> workers;
  for (size_t i = 0; i < count; ++i) {
    workers.emplace_back([&, i] {
      SecureStorage store(scope);
      ++ready;
      while (ready.load() < count)
        std::this_thread::yield();
      written[i] = store.Set(std::to_string(i), "value" + std::to_string(i));
    });
  }
  for (auto& worker : workers)
    worker.join();

  SecureStorage reopened(scope);
  for (size_t i = 0; i < count; ++i) {
    Check(written[i], "Concurrent first write succeeds");
    auto result = reopened.Read(std::to_string(i));
    Check(result.status == SecureStorageStatus::Ok && result.value == "value" + std::to_string(i),
          "Concurrent first writes remain readable across instances");
  }
  Check(reopened.Clear(), "Clean up concurrent writes");
}
#endif

void TestInteractionPolicy() {
  const auto scope = UniqueTestScope("interaction");
  SecureStorage first(scope);
  SecureStorage second(scope);
  Check(first.IsInteractionAllowed() && second.IsInteractionAllowed(), "Interactive by default");
  first.SetInteractionAllowed(false);
  first.SetAccessibility(SecureStorageAccessibility::WhenUnlockedThisDeviceOnly);
  Check(!first.IsInteractionAllowed() && second.IsInteractionAllowed(), "Instance-local policy");
#if !defined(__APPLE__) && !defined(_WIN32)
  Check(first.Read("k").status == SecureStorageStatus::Unsupported &&
            first.ReadBase64("k").status == SecureStorageStatus::Unsupported,
        "Unsupported silent access cannot be mistaken for missing data");
  Check(!first.Set("k", "v") && !first.WriteBase64("k", "AQID") &&
            !first.Contains("k") && !first.Remove("k") && !first.Clear(),
        "Silent access fails before invoking an unsupported service");
  Check(first.Get("k", "fallback") == "fallback" && first.GetKeys().empty() &&
            first.GetKeysWithPrefix("k").empty() && first.GetSize() == 0 && first.GetAll().empty(),
        "Silent collection and convenience methods fail closed");
#endif
  first.SetInteractionAllowed(true);
  Check(first.IsInteractionAllowed(), "Interaction can be re-enabled");

  auto handle = native_secure_storage_create_with_scope(scope.c_str());
  Check(native_secure_storage_is_interaction_allowed(handle), "C ABI interactive by default");
  native_secure_storage_set_interaction_allowed(handle, false);
  Check(!native_secure_storage_is_interaction_allowed(handle), "C ABI silent setting round-trip");
  native_secure_storage_free(handle);
}

void TestLiveSecureStorage() {
  Check(SecureStorage::IsSupported() == SecureStorage::IsAvailable(),
        "IsSupported() and IsAvailable() agree");

  if (!SecureStorage::IsSupported()) {
    // Unsupported platforms (e.g. WASI or headless Linux without Secret Service)
    // must fail cleanly and never fabricate plaintext values.
    SecureStorage store("unsupported-scope");
    Check(store.GetScope() == "unsupported-scope", "Unsupported scope preserved");
    store.SetAccessibility(SecureStorageAccessibility::WhenUnlockedThisDeviceOnly);
    Check(store.GetAccessibility() == SecureStorageAccessibility::WhenUnlockedThisDeviceOnly,
          "Unsupported accessibility setter/getter recorded");
    Check(!store.Set("k", "v"), "Unsupported Set returns false");
    const auto r = store.Read("k");
    Check(r.status == SecureStorageStatus::Unsupported && r.value.empty(),
          "Unsupported Read returns Unsupported");
    Check(!store.WriteBase64("k", "AQID"), "Unsupported WriteBase64 returns false");
    const auto rb = store.ReadBase64("k");
    Check(rb.status == SecureStorageStatus::Unsupported && rb.value.empty(),
          "Unsupported ReadBase64 returns Unsupported");
    Check(store.GetKeysWithPrefix("").empty(), "Unsupported GetKeysWithPrefix empty");
    return;
  }

  const std::string scope_a = UniqueTestScope("primary/隔离");
  const std::string scope_b = UniqueTestScope("isolated");
  SecureStorage store_a(scope_a);
  SecureStorage store_b(scope_b);
#ifdef __APPLE__
  store_a.SetInteractionAllowed(false);
  store_b.SetInteractionAllowed(false);
#endif

  struct CleanupGuard {
    SecureStorage& a;
    SecureStorage& b;
    ~CleanupGuard() {
      a.Clear();
      b.Clear();
    }
  } cleanup{store_a, store_b};

  // Probe whether the host keychain/store is writable (headless CI machines may
  // have a locked keychain and return DeviceLocked / errSecInteractionNotAllowed).
  if (!store_a.Set("__probe__", "ok")) {
    const auto probe_read = store_a.Read("__probe__");
    std::cerr << "[SKIP] Host secure storage backend unavailable/locked in this session (status="
              << static_cast<int>(probe_read.status) << ")\n";
    return;
  }
  Check(store_a.Clear() && store_b.Clear(), "Initial clear of fresh test scopes");

#ifdef __ANDROID__
  TestConcurrentFirstWrites();
#elif defined(_WIN32)
  TestLegacyWindowsCredentials();
#endif

  // Default & explicit scope + accessibility round-trip.
  Check(SecureStorage().GetScope() == "default", "Default scope is 'default'");
  Check(store_a.GetScope() == scope_a, "Custom Unicode scope preserved");
  Check(store_a.GetAccessibility() == SecureStorageAccessibility::AfterFirstUnlock,
        "Default accessibility is AfterFirstUnlock");
  for (SecureStorageAccessibility acc : {
           SecureStorageAccessibility::AfterFirstUnlock,
           SecureStorageAccessibility::WhenUnlocked,
           SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly,
           SecureStorageAccessibility::WhenUnlockedThisDeviceOnly,
       }) {
    store_a.SetAccessibility(acc);
    Check(store_a.GetAccessibility() == acc, "SetAccessibility / GetAccessibility round-trip");
  }
  store_a.SetAccessibility(SecureStorageAccessibility::AfterFirstUnlockThisDeviceOnly);

  // Missing vs empty value distinction (DoD requirement).
  {
    const auto missing = store_a.Read("non_existent");
    Check(missing.status == SecureStorageStatus::NotFound && missing.value.empty(),
          "Read('non_existent') returns NotFound");
    Check(!store_a.Contains("non_existent"), "Contains('non_existent') is false");
    Check(store_a.Get("non_existent", "fallback") == "fallback",
          "Get('non_existent', 'fallback') returns fallback");

    Check(store_a.Set("empty", ""), "Set('empty', '') succeeds");
    const auto empty_res = store_a.Read("empty");
    Check(empty_res.status == SecureStorageStatus::Ok && empty_res.value.empty(),
          "Read('empty') returns {Ok, ''}");
    Check(store_a.Contains("empty"), "Contains('empty') is true");
    Check(store_a.Get("empty", "fallback").empty(),
          "Get('empty', 'fallback') returns empty string, not fallback");
  }

  // Empty key and Unicode values.
  Check(store_a.Set("", "empty_key_value"), "Set empty key succeeds");
  {
    const auto r = store_a.Read("");
    Check(r.status == SecureStorageStatus::Ok && r.value == "empty_key_value",
          "Read empty key succeeds");
  }
  Check(store_a.Set("unicode", "秘密JWT🔑"), "Set Unicode value succeeds");
  Check(store_a.Read("unicode").value == "秘密JWT🔑", "Read Unicode value round-trip");

  // Large payload > 4 KiB (8 KiB JWT-like token) and 64 KiB boundary.
  const std::string jwt_8k = "eyJhbGciOiJSUzI1NiJ9." + std::string(8192, 'T') + ".sig";
  Check(store_a.Set("auth.jwt_8k", jwt_8k), "Set >8 KiB JWT payload succeeds");
  {
    const auto r = store_a.Read("auth.jwt_8k");
    Check(r.status == SecureStorageStatus::Ok && r.value == jwt_8k,
          "Read >8 KiB JWT payload matches exactly");
  }

  const std::string max_64k(kMaxValueBytes, 'M');
  Check(store_a.Set("auth.max_64k", max_64k), "Set 64 KiB boundary payload succeeds");
  {
    const auto r = store_a.Read("auth.max_64k");
    Check(r.status == SecureStorageStatus::Ok && r.value == max_64k,
          "Read 64 KiB payload matches exactly");
  }

  // Oversize (> 64 KiB) rejected without clobbering existing entry.
  Check(!store_a.Set("auth.max_64k", std::string(kMaxValueBytes + 1, 'X')),
        "Set >64 KiB payload is rejected");
  Check(store_a.Read("auth.max_64k").value == max_64k,
        "Rejected oversize Set preserves prior value");

  // Overwrite existing entry (large -> small and small -> large).
  Check(store_a.Set("auth.jwt_8k", "compact"), "Overwrite large -> small succeeds");
  Check(store_a.Read("auth.jwt_8k").value == "compact", "Read overwritten value");

  // Binary Base64 with embedded 0x00 bytes (> 4 KiB) + empty Base64 + invalid Base64 rejection.
  std::string bin_8k;
  bin_8k.reserve(8192);
  for (size_t i = 0; i < 8192; ++i) {
    bin_8k.push_back(static_cast<char>((i % 5 == 0) ? 0x00 : ((i * 31) & 0xFF)));
  }
  const std::string bin_8k_b64 = Base64Encode(bin_8k);
  Check(store_a.WriteBase64("auth.bin_8k", bin_8k_b64),
        "WriteBase64 8 KiB binary with 0x00 bytes succeeds");
  {
    const auto rb = store_a.ReadBase64("auth.bin_8k");
    Check(rb.status == SecureStorageStatus::Ok && rb.value == bin_8k_b64,
          "ReadBase64 8 KiB binary with 0x00 bytes round-trip matches exactly");
    const auto raw_read = store_a.Read("auth.bin_8k");
    Check(raw_read.status == SecureStorageStatus::Ok && raw_read.value == bin_8k,
          "Read on WriteBase64 key returns exact raw bytes");
  }
  Check(store_a.WriteBase64("bin_empty", ""), "WriteBase64 empty succeeds");
  {
    const auto rb = store_a.ReadBase64("bin_empty");
    Check(rb.status == SecureStorageStatus::Ok && rb.value.empty(),
          "ReadBase64 empty returns {Ok, ''}");
  }
  Check(!store_a.WriteBase64("auth.bin_8k", "not!valid!base64"),
        "WriteBase64 rejects malformed Base64");
  Check(store_a.ReadBase64("auth.bin_8k").value == bin_8k_b64,
        "Rejected WriteBase64 preserves existing binary entry");
  Check(store_a.ReadBase64("missing_bin").status == SecureStorageStatus::NotFound,
        "ReadBase64 missing key returns NotFound");

  // Embedded NUL in key rejected.
  const std::string nul_key("bad\0key", 7);
  Check(!store_a.Set(nul_key, "x"), "Set rejects embedded NUL key");
  Check(store_a.Read(nul_key).status == SecureStorageStatus::InvalidArgument,
        "Read rejects embedded NUL key with InvalidArgument");
  Check(!store_a.Remove(nul_key), "Remove rejects embedded NUL key");

  // GetKeysWithPrefix precise filtering (DoD requirement).
  {
    const auto auth_keys = store_a.GetKeysWithPrefix("auth.");
    Check(auth_keys.size() == 3 && auth_keys[0] == "auth.bin_8k" &&
              auth_keys[1] == "auth.jwt_8k" && auth_keys[2] == "auth.max_64k",
          "GetKeysWithPrefix('auth.') returns exact sorted subset");
    Check(store_a.GetKeysWithPrefix("other.").empty(),
          "GetKeysWithPrefix('other.') returns empty");
    Check(store_a.GetKeysWithPrefix("").size() == store_a.GetKeys().size(),
          "GetKeysWithPrefix('') matches GetKeys()");
  }

  // Scope isolation & Clear isolation.
  Check(store_b.Set("auth.jwt_8k", "scope_b_secret"), "Write same key to isolated scope B");
  Check(store_a.Read("auth.jwt_8k").value == "compact", "Scope A unaffected by scope B write");
  Check(store_b.Read("auth.jwt_8k").value == "scope_b_secret", "Scope B reads its own value");

  // Remove semantics.
  Check(store_a.Remove("unicode"), "Remove existing key returns true");
  Check(!store_a.Remove("unicode"), "Remove already-removed key returns false");
  Check(!store_a.Contains("unicode"), "Removed key no longer contained");
  Check(store_a.Read("unicode").status == SecureStorageStatus::NotFound,
        "Removed key returns NotFound");

  // Clear scope A does not affect scope B.
  Check(store_a.Clear(), "Clear scope A succeeds");
  Check(store_a.GetSize() == 0 && store_a.GetKeys().empty() && store_a.GetAll().empty(),
        "Cleared scope A is empty");
  Check(store_b.Read("auth.jwt_8k").value == "scope_b_secret",
        "Scope B intact after scope A Clear");
  Check(store_b.Clear() && store_b.GetSize() == 0, "Clear scope B succeeds");

  // C ABI end-to-end check.
  {
    const std::string capi_scope = UniqueTestScope("capi");
    Check(native_secure_storage_is_supported(), "C ABI is_supported is true");
    Check(native_secure_storage_is_available(), "C ABI is_available is true");
    native_secure_storage_t handle = native_secure_storage_create_with_scope(capi_scope.c_str());
    Check(handle != NATIVE_INVALID_SECURE_STORAGE, "C ABI create_with_scope succeeds");
#ifdef __APPLE__
    native_secure_storage_set_interaction_allowed(handle, false);
#endif
    native_secure_storage_set_accessibility(
        handle, NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED_THIS_DEVICE_ONLY);
    Check(native_secure_storage_get_accessibility(handle) ==
              NATIVE_SECURE_STORAGE_ACCESSIBILITY_WHEN_UNLOCKED_THIS_DEVICE_ONLY,
          "C ABI accessibility round-trip");

    native_secure_read_result_t missing = native_secure_storage_read(handle, "absent");
    Check(missing.status == NATIVE_SECURE_STORAGE_STATUS_NOT_FOUND,
          "C ABI read missing returns NOT_FOUND");
    native_secure_read_result_free(&missing);

    Check(native_secure_storage_set(handle, "pfx.empty", ""), "C ABI set empty");
    native_secure_read_result_t empty = native_secure_storage_read(handle, "pfx.empty");
    Check(empty.status == NATIVE_SECURE_STORAGE_STATUS_OK &&
              (empty.value == nullptr || std::strlen(empty.value) == 0),
          "C ABI read empty returns OK + ''");
    native_secure_read_result_free(&empty);

    Check(native_secure_storage_write_base64(handle, "pfx.bin", "AAEAAv8="),
          "C ABI write_base64 with 0x00 bytes");
    native_secure_read_result_t bin = native_secure_storage_read_base64(handle, "pfx.bin");
    Check(bin.status == NATIVE_SECURE_STORAGE_STATUS_OK && bin.value &&
              std::string(bin.value) == "AAEAAv8=",
          "C ABI read_base64 preserves 0x00 bytes without NUL truncation");
    native_secure_read_result_free(&bin);

    native_string_list_t pfx_keys = native_secure_storage_get_keys_with_prefix(handle, "pfx.");
    Check(pfx_keys.count == 2, "C ABI get_keys_with_prefix count == 2");
    native_string_list_free(&pfx_keys);

    Check(native_secure_storage_clear(handle), "C ABI clear succeeds");
    native_secure_storage_free(handle);
  }
}

}  // namespace

int main() {
  TestSha256();
  TestBase64();
  TestOhosEnvelopeFormat();
  TestWindowsAndAndroidEnvelopes();
  TestInteractionPolicy();
  TestLiveSecureStorage();

  if (g_failures > 0) {
    std::cerr << g_failures << " assertion(s) failed.\n";
    return 1;
  }
  std::cout << "secure_storage_test: ALL PASSED\n";
  return 0;
}
