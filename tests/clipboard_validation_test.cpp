#include <cstdlib>
#include <iostream>
#include "../src/capi/clipboard_c.h"
#include "../src/clipboard_impl.h"

int main() {
  using nativeapi::clipboard_internal::ValidData;
  using nativeapi::clipboard_internal::ValidString;
  auto check = [](bool value) {
    if (!value)
      std::abort();
  };
  check(ValidString(""));
  check(ValidString("\xe5\x89\xaa\xe8\xb4\xb4\xe6\x9d\xbf \xf0\x9f\x98\x80 \xc3\xa9"));
  check(!ValidString(std::string("a\0b", 3)));
  for (const auto& value : {"\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82", "\x80"})
    check(!ValidString(value));
  nativeapi::ClipboardData data;
  check(!data.is_concealed && !data.is_local_only);
  check(ValidData(data));
  data.is_concealed = true;
  data.is_local_only = true;
  check(ValidData(data));
  // C ABI struct conversion must preserve is_concealed and is_local_only flags.
  {
    nativeapi::ClipboardData flagged;
    flagged.text = "otp-123456";
    flagged.is_concealed = true;
    flagged.is_local_only = true;
    native_clipboard_data_t raw = to_c_clipboard_data(flagged);
    check(raw.is_concealed && raw.is_local_only);
    nativeapi::ClipboardData roundtripped;
    check(try_to_cpp_clipboard_data(raw, roundtripped));
    check(roundtripped.text == flagged.text && roundtripped.is_concealed &&
          roundtripped.is_local_only);
    native_clipboard_data_free(&raw);
  }
  // TimestampChangeTracker: maps Android API 26+ timestamps to monotonic change count.
  {
    nativeapi::clipboard_internal::TimestampChangeTracker tracker;
    check(tracker.Current() == 0);
    // Initial empty clipboard stays at 0.
    check(tracker.Observe(false, 0) == 0);
    check(tracker.Observe(false, 999) == 0);
    // First non-empty clip advances to 1 and stays stable for same timestamp.
    check(tracker.Observe(true, 1000) == 1);
    check(tracker.Observe(true, 1000) == 1);
    // Advancing timestamp increments sequence.
    check(tracker.Observe(true, 2000) == 2);
    // Clock jump backwards still increments sequence monotonically.
    check(tracker.Observe(true, 500) == 3);
    check(tracker.Observe(true, 500) == 3);
    // Clearing clipboard increments sequence and stays stable while empty.
    check(tracker.Observe(false, 0) == 4);
    check(tracker.Observe(false, 0) == 4);
    // Back-to-back local writes in the same millisecond advance sequence each time.
    check(tracker.RecordLocalChange(true, 3000) == 5);
    check(tracker.RecordLocalChange(true, 3000) == 6);
    // Observing the already-recorded timestamp does not double-increment.
    check(tracker.Observe(true, 3000) == 6);
    check(tracker.RecordLocalChange(false, 0) == 7);
    check(tracker.Observe(false, 0) == 7);
    tracker.Reset();
    check(tracker.Current() == 0);
    // Starting non-empty immediately yields 1.
    check(tracker.Observe(true, 42) == 1);
  }
  // In-process MemoryScopeState preserves concealed/local-only flags and clears them on Clear.
  {
    auto mem = nativeapi::clipboard_internal::CreateUniqueMemoryScope();
    check(mem != nullptr);
    check(!nativeapi::clipboard_internal::IsMemoryScopeConcealed(mem.get()));
    nativeapi::ClipboardData secret;
    secret.text = "s3cr3t";
    secret.is_concealed = true;
    secret.is_local_only = true;
    check(nativeapi::clipboard_internal::WriteMemoryScope(mem.get(), secret));
    check(nativeapi::clipboard_internal::IsMemoryScopeConcealed(mem.get()));
    // Clearing via an empty payload (even with flags set) resets concealed state.
    nativeapi::ClipboardData empty_flagged;
    empty_flagged.is_concealed = true;
    empty_flagged.is_local_only = true;
    check(nativeapi::clipboard_internal::WriteMemoryScope(mem.get(), empty_flagged));
    check(!nativeapi::clipboard_internal::IsMemoryScopeConcealed(mem.get()));
    nativeapi::clipboard_internal::ReleaseMemoryScope(mem.get(), nullptr);
  }
  data.is_concealed = false;
  data.is_local_only = false;
  data.text = "";
  check(ValidData(data));
  data.html = std::string("\0", 1);
  check(!ValidData(data));
  data.html.reset();
  data.rtf = std::string("{\\rtf1\0bad}", 12);
  check(!ValidData(data));
  data.rtf.reset();
  data.file_paths = {"relative/file"};
  check(!ValidData(data));
#ifdef _WIN32
  data.file_paths = {"C:\\does-not-exist\\file.txt", "C:\\directory"};
#else
  data.file_paths = {"/does-not-exist/file.txt", "/directory"};
#endif
  check(ValidData(data));
  int async_calls = 0;
  bool async_result = true;
  nativeapi::Clipboard::GetInstance().WriteTextAsync(std::string("a\0b", 3), [&](bool ok) {
    ++async_calls;
    async_result = ok;
  });
  check(async_calls == 1 && !async_result);
  // RTF interior-NUL must also be rejected on WriteAsync.
  nativeapi::ClipboardData bad_rtf;
  bad_rtf.rtf = std::string("{\\rtf1\0}", 8);
  async_calls = 0;
  async_result = true;
  nativeapi::Clipboard::GetInstance().WriteAsync(bad_rtf, [&](bool ok) {
    ++async_calls;
    async_result = ok;
  });
  check(async_calls == 1 && !async_result);
  // Interior-NUL in custom format or base64 data must be rejected.
  check(!nativeapi::Clipboard::GetInstance().WriteFormatBase64(std::string("a\0b", 3), "AA=="));
  check(!nativeapi::Clipboard::GetInstance().WriteFormatBase64("com.test.bin",
                                                               std::string("AA\0=", 4)));
  // Empty callback must be handled safely without throwing or crashing.
  nativeapi::Clipboard::GetInstance().WriteTextAsync(std::string("a\0b", 3), {});

  // Base64 encode/decode LUT round-trip across lengths 0..64 and all byte values.
  for (size_t len = 0; len <= 64; ++len) {
    std::vector<unsigned char> raw(len);
    for (size_t i = 0; i < len; ++i) {
      raw[i] = static_cast<unsigned char>((i * 37 + len) & 0xFF);
    }
    const std::string encoded = nativeapi::clipboard_internal::Base64(raw.data(), raw.size());
    const auto decoded = nativeapi::clipboard_internal::DecodeBase64(encoded);
    check(decoded == raw);
  }
  {
    std::vector<unsigned char> all_bytes(256);
    for (size_t i = 0; i < 256; ++i)
      all_bytes[i] = static_cast<unsigned char>(i);
    const std::string encoded =
        nativeapi::clipboard_internal::Base64(all_bytes.data(), all_bytes.size());
    check(nativeapi::clipboard_internal::DecodeBase64("data:application/octet-stream;base64," +
                                                      encoded) == all_bytes);
    check(nativeapi::clipboard_internal::DecodeBase64("not!valid@base64").empty());
  }

  // Regression test for C20: when RunOnMainThread returns false, ReadFormatBase64
  // and ClipboardScope::Read must fall back inline instead of hanging forever.
  nativeapi::SetMainThreadDispatcher([](std::function<void()>) { return false; },
                                     [] { return true; });
  int read_calls = 0;
  bool read_ok = true;
  nativeapi::Clipboard::GetInstance().ReadFormatBase64(
      std::string("bad\0fmt", 7), [&](bool ok, std::optional<std::string> value) {
        ++read_calls;
        read_ok = ok;
        check(!value.has_value());
      });
  check(read_calls == 1 && !read_ok);
  if (auto scope = nativeapi::ClipboardScope::CreateUnique()) {
    scope->Release();
    int scope_calls = 0;
    bool scope_ok = true;
    scope->Read([&](bool ok, nativeapi::ClipboardData) {
      ++scope_calls;
      scope_ok = ok;
    });
    check(scope_calls == 1 && !scope_ok);
  }
  nativeapi::SetMainThreadDispatcher(nullptr, nullptr);
  std::cout << "clipboard validation passed\n";
}
