#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "../src/capi/nfc_c.h"
#include "../src/capi/string_utils_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"
#include "../src/nfc.h"
#include "../src/nfc_impl.h"

namespace {

using namespace nativeapi;
using namespace nativeapi::nfc_internal;

int g_failures = 0;

#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      std::cerr << "FAIL: " << #expr << " (line " << __LINE__ << ")\n";        \
      ++g_failures;                                                            \
    }                                                                          \
  } while (0)

void TestIdTypeTag() {
  static_assert(IdTypeTag<NfcTag>::value == 57, "NfcTag IdTypeTag must be 57");
  const auto id = IdAllocator::Allocate<NfcTag>();
  CHECK(IdAllocator::IsValid(id));
  CHECK(IdAllocator::GetType(id) == 57);
}

void TestBase64AndHex() {
  std::vector<uint8_t> decoded;
  CHECK(DecodeBase64("", decoded) && decoded.empty());
  CHECK(EncodeBase64(decoded).empty());

  const std::vector<uint8_t> sample1 = {'A'};
  CHECK(EncodeBase64(sample1) == "QQ==");
  CHECK(DecodeBase64("QQ==", decoded) && decoded == sample1);

  const std::vector<uint8_t> sample2 = {'A', 'B'};
  CHECK(EncodeBase64(sample2) == "QUI=");
  CHECK(DecodeBase64("QUI=", decoded) && decoded == sample2);

  const std::vector<uint8_t> sample3 = {0x00, 0x01, 0x02, 0xFE, 0xFF, 0x7F};
  const std::string b64 = EncodeBase64(sample3);
  CHECK(DecodeBase64(b64, decoded) && decoded == sample3);
  CHECK(DecodeBase64(" " + b64 + "\r\n", decoded) && decoded == sample3);

  // Invalid Base64 cases.
  CHECK(!DecodeBase64("abc", decoded));
  CHECK(!DecodeBase64("!!!!", decoded));
  CHECK(!DecodeBase64("Q=Q=", decoded));
  CHECK(!DecodeBase64("QQ==QQ==", decoded));

  const std::vector<uint8_t> uid = {0x04, 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0x80};
  CHECK(BytesToUpperHex(uid) == "04A1B2C3D4E580");
  CHECK(BytesToUpperHex(nullptr, 0).empty());
}

void TestTnfRoundTrip() {
  for (uint8_t v = 0; v <= 6; ++v) {
    const auto tnf = TnfFromByte(v);
    CHECK(TnfToByte(tnf) == v);
  }
  CHECK(TnfFromByte(7) == NfcTnfType::Unknown);
}

void TestWellKnownUriAndText() {
  // URI with https:// prefix (0x04)
  {
    const auto payload = EncodeWellKnownUri("https://libnativeapi.dev/nfc");
    CHECK(!payload.empty() && payload[0] == 0x04);
    CHECK(DecodeWellKnownUri(payload) == "https://libnativeapi.dev/nfc");

    const auto rec = MakeNdefRecord(NfcTnfType::WellKnown, {'U'}, {}, payload);
    CHECK(rec.tnf == NfcTnfType::WellKnown);
    CHECK(rec.type_base64 == "VQ==");
    CHECK(rec.decoded_text_or_uri == "https://libnativeapi.dev/nfc");
  }

  // URI with https://www. prefix (0x02) — longest match wins over https://
  {
    const auto payload = EncodeWellKnownUri("https://www.example.com/tag");
    CHECK(!payload.empty() && payload[0] == 0x02);
    CHECK(DecodeWellKnownUri(payload) == "https://www.example.com/tag");
  }

  // URI with tel: and custom scheme
  {
    const auto tel_payload = EncodeWellKnownUri("tel:+15551234567");
    CHECK(tel_payload[0] == 0x05);
    CHECK(DecodeWellKnownUri(tel_payload) == "tel:+15551234567");

    const auto custom_payload = EncodeWellKnownUri("myapp://pair?id=42");
    CHECK(custom_payload[0] == 0x00);
    CHECK(DecodeWellKnownUri(custom_payload) == "myapp://pair?id=42");
  }

  // Text UTF-8 (English & Chinese)
  {
    const auto en_payload = EncodeWellKnownText("Hello NFC!", "en");
    CHECK(DecodeWellKnownText(en_payload) == "Hello NFC!");
    const auto rec = MakeNdefRecord(NfcTnfType::WellKnown, {'T'}, {}, en_payload);
    CHECK(rec.type_base64 == "VA==");
    CHECK(rec.decoded_text_or_uri == "Hello NFC!");

    const auto zh_payload = EncodeWellKnownText("碰一碰配网", "zh");
    CHECK(DecodeWellKnownText(zh_payload) == "碰一碰配网");
  }

  // Text UTF-16BE with BOM ("Hi")
  {
    const std::vector<uint8_t> utf16be = {
        0x82, 'e', 'n', 0xFE, 0xFF, 0x00, 'H', 0x00, 'i',
    };
    CHECK(DecodeWellKnownText(utf16be) == "Hi");
  }

  // Text UTF-16LE with BOM ("OK")
  {
    const std::vector<uint8_t> utf16le = {
        0x82, 'e', 'n', 0xFF, 0xFE, 'O', 0x00, 'K', 0x00,
    };
    CHECK(DecodeWellKnownText(utf16le) == "OK");
  }

  // Malformed truncated text payload
  {
    const std::vector<uint8_t> bad = {0x10, 'e', 'n'};
    CHECK(DecodeWellKnownText(bad).empty());
  }

  // Non-WellKnown record keeps decoded_text_or_uri empty
  {
    const std::vector<uint8_t> mime_type = {'t', 'e', 'x', 't', '/', 'p', 'l', 'a', 'i', 'n'};
    const std::vector<uint8_t> payload = {'h', 'i'};
    const auto rec = MakeNdefRecord(NfcTnfType::MimeMedia, mime_type, {}, payload);
    CHECK(rec.decoded_text_or_uri.empty());
  }
}

void TestNdefBinaryCodec() {
  // Multi-record message: short URI + short Text with ID + long MIME (>255 bytes)
  std::vector<RawNdefRecord> input;

  RawNdefRecord r0;
  r0.tnf = NfcTnfType::WellKnown;
  r0.type = {'U'};
  r0.payload = EncodeWellKnownUri("https://libnativeapi.dev");
  input.push_back(r0);

  RawNdefRecord r1;
  r1.tnf = NfcTnfType::WellKnown;
  r1.type = {'T'};
  r1.id = {'i', 'd', '1'};
  r1.payload = EncodeWellKnownText("Smart Home Device", "en");
  input.push_back(r1);

  RawNdefRecord r2;
  r2.tnf = NfcTnfType::MimeMedia;
  r2.type = {'a', 'p', 'p', 'l', 'i', 'c', 'a', 't', 'i', 'o', 'n', '/', 'o', 'c', 't', 'e', 't'};
  r2.payload.assign(320, 0x5A);
  input.push_back(r2);

  std::vector<uint8_t> wire;
  CHECK(EncodeNdefMessage(input, wire));
  CHECK(!wire.empty());

  std::vector<RawNdefRecord> output;
  CHECK(DecodeNdefMessage(wire.data(), wire.size(), output));
  CHECK(output.size() == 3);
  CHECK(output[0].tnf == NfcTnfType::WellKnown && output[0].type == r0.type &&
        output[0].payload == r0.payload && output[0].id.empty());
  CHECK(output[1].tnf == NfcTnfType::WellKnown && output[1].type == r1.type &&
        output[1].id == r1.id && output[1].payload == r1.payload);
  CHECK(output[2].tnf == NfcTnfType::MimeMedia && output[2].type == r2.type &&
        output[2].payload == r2.payload);

  // Invalid binary messages rejected cleanly.
  std::vector<RawNdefRecord> bad;
  CHECK(!DecodeNdefMessage(nullptr, 0, bad));
  const uint8_t no_mb[] = {0x51, 0x01, 0x01, 'U', 0x00};
  CHECK(!DecodeNdefMessage(no_mb, sizeof(no_mb), bad));
  const uint8_t no_me[] = {0x91, 0x01, 0x01, 'U', 0x00};
  CHECK(!DecodeNdefMessage(no_me, sizeof(no_me), bad));
  CHECK(!DecodeNdefMessage(wire.data(), wire.size() - 5, bad));
}

void TestResolveRecordConvenience() {
  // Convenience URI without explicit payload_base64.
  NfcNdefRecord uri_rec;
  uri_rec.tnf = NfcTnfType::WellKnown;
  uri_rec.decoded_text_or_uri = "https://example.org/badge";
  RawNdefRecord raw;
  CHECK(ResolveRecordBytes(uri_rec, raw));
  CHECK(raw.type == std::vector<uint8_t>{'U'});
  CHECK(DecodeWellKnownUri(raw.payload) == "https://example.org/badge");

  // Convenience Text without explicit type_base64 or payload_base64.
  NfcNdefRecord txt_rec;
  txt_rec.tnf = NfcTnfType::WellKnown;
  txt_rec.decoded_text_or_uri = "Conference Badge #42";
  CHECK(ResolveRecordBytes(txt_rec, raw));
  CHECK(raw.type == std::vector<uint8_t>{'T'});
  CHECK(DecodeWellKnownText(raw.payload) == "Conference Badge #42");

  // Invalid base64 rejected.
  NfcNdefRecord bad_rec;
  bad_rec.tnf = NfcTnfType::WellKnown;
  bad_rec.payload_base64 = "not*valid*base64";
  std::vector<RawNdefRecord> batch;
  CHECK(!ResolveRecordsBytes({bad_rec}, batch));
  CHECK(!ResolveRecordsBytes({}, batch));
}

void TestTagAndCApiLifecycle() {
  std::vector<std::function<void()>> queued_tasks;
  SetMainThreadDispatcher(
      [&](std::function<void()> task) {
        queued_tasks.push_back(std::move(task));
        return true;
      },
      nullptr);
  auto drain = [&]() {
    while (!queued_tasks.empty()) {
      auto tasks = std::move(queued_tasks);
      queued_tasks.clear();
      for (auto& task : tasks) {
        task();
      }
    }
  };

  auto rec0 = MakeNdefRecord(NfcTnfType::WellKnown, {'U'}, {},
                             EncodeWellKnownUri("https://libnativeapi.dev"));
  auto rec1 = MakeNdefRecord(NfcTnfType::WellKnown, {'T'}, {'1'},
                             EncodeWellKnownText("Asset #175", "en"));

  int write_calls = 0;
  size_t last_written_count = 0;
  auto tag = Access::CreateTag(
      "04AABBCCDD1122", true, 504, {rec0, rec1},
      [&](const std::vector<NfcNdefRecord>& records, std::function<void(bool)> cb) {
        ++write_calls;
        last_written_count = records.size();
        DeliverWriteCallback(std::move(cb), true);
      });

  CHECK(tag->GetIdentifierHex() == "04AABBCCDD1122");
  CHECK(tag->IsWritable());
  CHECK(tag->GetMaxCapacityBytes() == 504);
  CHECK(tag->GetRecordCount() == 2);
  CHECK(tag->GetRecordAt(0).decoded_text_or_uri == "https://libnativeapi.dev");
  CHECK(tag->GetRecordAt(1).decoded_text_or_uri == "Asset #175");
  CHECK(tag->GetRecordAt(99).tnf == NfcTnfType::Empty);

  // Read-only tag rejects write.
  auto ro_tag = Access::CreateTag("04000001", false, 128, {rec0}, nullptr);
  bool ro_result = true;
  bool ro_called = false;
  ro_tag->WriteNdef({rec0}, [&](bool ok) {
    ro_called = true;
    ro_result = ok;
  });
  drain();
  CHECK(ro_called && !ro_result);

  // C ABI handle round-trip & WriteNdef callback + user_data cleanup.
  const native_nfc_tag_t handle = HandleTable::GetInstance().Insert(tag);
  CHECK(handle != NATIVE_INVALID_NFC_TAG);

  char* c_uid = native_nfc_tag_get_identifier_hex(handle);
  CHECK(c_uid != nullptr && std::strcmp(c_uid, "04AABBCCDD1122") == 0);
  free_c_str(c_uid);

  CHECK(native_nfc_tag_is_writable(handle));
  CHECK(native_nfc_tag_get_max_capacity_bytes(handle) == 504);
  CHECK(native_nfc_tag_get_record_count(handle) == 2);

  native_nfc_ndef_record_t c_rec = native_nfc_tag_get_record_at(handle, 0);
  CHECK(c_rec.tnf == NATIVE_NFC_TNF_TYPE_WELL_KNOWN);
  CHECK(c_rec.decoded_text_or_uri != nullptr &&
        std::strcmp(c_rec.decoded_text_or_uri, "https://libnativeapi.dev") == 0);
  native_nfc_ndef_record_free(&c_rec);

  struct WriteCtx {
    int invoked = 0;
    bool ok = false;
    int* released_counter = nullptr;
  };
  int released = 0;
  auto* ctx = new WriteCtx{0, false, &released};

  native_nfc_ndef_record_t write_in = {};
  write_in.tnf = NATIVE_NFC_TNF_TYPE_WELL_KNOWN;
  write_in.type_base64 = const_cast<char*>("VQ==");
  write_in.id_base64 = const_cast<char*>("");
  write_in.payload_base64 = const_cast<char*>("");
  write_in.decoded_text_or_uri = const_cast<char*>("https://libnativeapi.dev/updated");

  native_nfc_tag_write_ndef(
      handle, &write_in, 1,
      [](bool ok, void* ud) {
        auto* c = static_cast<WriteCtx*>(ud);
        c->invoked += 1;
        c->ok = ok;
      },
      ctx,
      [](void* ud) {
        auto* c = static_cast<WriteCtx*>(ud);
        if (c->released_counter) {
          *(c->released_counter) += 1;
        }
        delete c;
      });
  drain();
  CHECK(write_calls == 1);
  CHECK(last_written_count == 1);
  CHECK(released == 1);

  native_nfc_tag_free(handle);
  CHECK(!native_nfc_tag_is_writable(handle));
  CHECK(native_nfc_tag_get_record_count(handle) == 0);
  CHECK(native_nfc_tag_get_identifier_hex(handle) == nullptr);

  // Manager C ABI stubs on desktop host + listener registration/cleanup.
#if !defined(__ANDROID__) && !defined(__OHOS__) && !(defined(__APPLE__) && TARGET_OS_IPHONE)
  CHECK(!NfcManager::IsSupported());
  CHECK(!NfcManager::IsNdefWriteSupported());
  CHECK(!NfcManager::GetInstance().IsEnabled());
  CHECK(!NfcManager::GetInstance().StartTagSession("Scan tag", true));
  CHECK(!NfcManager::GetInstance().IsSessionActive());
  NfcManager::GetInstance().SetSessionAlertMessage("Updated");
  NfcManager::GetInstance().StopTagSession();

  CHECK(!native_nfc_manager_is_supported());
  CHECK(!native_nfc_manager_is_ndef_write_supported());
  CHECK(!native_nfc_manager_is_enabled());
  CHECK(!native_nfc_manager_start_tag_session("Scan tag", true));
  CHECK(!native_nfc_manager_is_session_active());
  native_nfc_manager_set_session_alert_message("Updated");
  native_nfc_manager_stop_tag_session();
#endif

  int listener_released = 0;
  const native_listener_id_t lid = native_nfc_manager_add_listener(
      [](const native_nfc_event_t*, void*) {}, &listener_released,
      [](void* ud) { *static_cast<int*>(ud) += 1; });
  CHECK(lid != NATIVE_INVALID_LISTENER_ID);
  CHECK(native_nfc_manager_remove_listener(lid));
  drain();
  CHECK(listener_released == 1);

  SetMainThreadDispatcher(nullptr, nullptr);
}

}  // namespace

int main() {
  SetMainThread();
  TestIdTypeTag();
  TestBase64AndHex();
  TestTnfRoundTrip();
  TestWellKnownUriAndText();
  TestNdefBinaryCodec();
  TestResolveRecordConvenience();
  TestTagAndCApiLifecycle();

  if (g_failures > 0) {
    std::cerr << g_failures << " NFC test(s) failed.\n";
    return 1;
  }
  std::cout << "All NFC tests passed.\n";
  return 0;
}
