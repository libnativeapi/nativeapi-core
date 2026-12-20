#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

#include "../src/capi/clipboard_c.h"
#include "../src/clipboard.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"

namespace {

void Check(bool value, const char* message) {
  if (!value)
    throw std::runtime_error(message);
}

void PumpUntil(const std::function<bool()>& done) {
  auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (!done() && std::chrono::steady_clock::now() < until)
    nativeapi::RunMainThreadLoopFor(10);
  Check(done(), "callback timeout");
}

}  // namespace

int main() {
  try {
    using namespace nativeapi;

    Check(ClipboardScope::IsSupported(), "ClipboardScope should be supported on desktop");

    const int64_t initial_system_count = Clipboard::GetInstance().GetChangeCount();

    // Invalid names must fail cleanly and never fall back to the system clipboard.
    Check(ClipboardScope::FromName("") == nullptr, "empty name must return nullptr");
    std::string nul_name("abc\0def", 7);
    Check(ClipboardScope::FromName(nul_name) == nullptr, "embedded NUL name must return nullptr");
    Check(ClipboardScope::FromName(std::string("\xFF\xFE", 2)) == nullptr,
          "invalid UTF-8 name must return nullptr");
#if defined(__APPLE__)
    Check(ClipboardScope::FromName("Apple CFPasteboard general") == nullptr,
          "general pasteboard name must be rejected");
#endif

    // Two unique scopes must be completely isolated from each other and the system clipboard.
    auto unique_a = ClipboardScope::CreateUnique();
    auto unique_b = ClipboardScope::CreateUnique();
    Check(unique_a != nullptr && unique_b != nullptr, "CreateUnique failed");
    Check(unique_a->IsUnique() && unique_b->IsUnique(), "IsUnique should be true");
    Check(!unique_a->IsReleased() && !unique_b->IsReleased(), "new scope must not be released");
    Check(!unique_a->GetName().empty() && !unique_b->GetName().empty(), "unique name empty");
    Check(unique_a->GetName() != unique_b->GetName(), "unique names must differ");

    Check(unique_a->WriteText("alpha"), "write to unique_a failed");
    Check(unique_b->WriteText("beta"), "write to unique_b failed");
    Check(unique_a->HasText() && unique_b->HasText(), "HasText failed");

    bool read_a_done = false;
    bool read_a_ok = false;
    std::optional<std::string> text_a;
    unique_a->ReadText([&](bool ok, std::optional<std::string> value) {
      read_a_ok = ok;
      text_a = std::move(value);
      read_a_done = true;
    });
    PumpUntil([&] { return read_a_done; });
    Check(read_a_ok && text_a == std::optional<std::string>("alpha"),
          "unique_a content overwritten or lost");

    bool read_b_done = false;
    bool read_b_ok = false;
    std::optional<std::string> text_b;
    unique_b->ReadText([&](bool ok, std::optional<std::string> value) {
      read_b_ok = ok;
      text_b = std::move(value);
      read_b_done = true;
    });
    PumpUntil([&] { return read_b_done; });
    Check(read_b_ok && text_b == std::optional<std::string>("beta"),
          "unique_b content overwritten or lost");

    // Clearing unique_a must not affect unique_b.
    const int64_t a_count_before_clear = unique_a->GetChangeCount();
    Check(unique_a->Clear(), "clear unique_a failed");
    Check(!unique_a->HasText(), "unique_a should be empty after Clear");
    Check(unique_a->GetChangeCount() != a_count_before_clear,
          "unique_a change count should advance on Clear");
    Check(unique_b->HasText(), "unique_b must remain unaffected after clearing unique_a");

    // Multi-format & custom format round-trip on unique_a.
    ClipboardData multi;
    multi.text = "hello";
    multi.html = "<b>hello</b>";
    multi.rtf = "{\\rtf1 hello}";
    Check(unique_a->Write(multi), "multi-format write failed");
    Check(unique_a->HasText() && unique_a->HasHtml() && unique_a->HasRtf(),
          "multi-format probes failed");

    bool multi_done = false;
    bool multi_ok = false;
    ClipboardData multi_read;
    unique_a->Read([&](bool ok, ClipboardData data) {
      multi_ok = ok;
      multi_read = std::move(data);
      multi_done = true;
    });
    PumpUntil([&] { return multi_done; });
    Check(multi_ok && multi_read.text == "hello" && multi_read.html == "<b>hello</b>" &&
              multi_read.rtf == "{\\rtf1 hello}",
          "multi-format readback mismatch");

    Check(unique_a->WriteFormatBase64("dev.nativeapi.test.custom", "aGVsbG8="),
          "WriteFormatBase64 failed");
    Check(unique_a->HasFormat("dev.nativeapi.test.custom"), "HasFormat failed");
    bool custom_done = false;
    bool custom_ok = false;
    std::optional<std::string> custom_val;
    unique_a->ReadFormatBase64("dev.nativeapi.test.custom",
                               [&](bool ok, std::optional<std::string> val) {
                                 custom_ok = ok;
                                 custom_val = std::move(val);
                                 custom_done = true;
                               });
    PumpUntil([&] { return custom_done; });
    Check(custom_ok && custom_val == std::optional<std::string>("aGVsbG8="),
          "custom format readback mismatch");

    // Named scopes with the same name share content; releasing one keeps the other working.
    const std::string shared_name =
        "dev.nativeapi.test.named." +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto named_1 = ClipboardScope::FromName(shared_name);
    auto named_2 = ClipboardScope::FromName(shared_name);
    Check(named_1 != nullptr && named_2 != nullptr, "FromName failed");
    Check(!named_1->IsUnique() && !named_2->IsUnique(), "named scope must not be unique");
    Check(named_1->GetName() == shared_name && named_2->GetName() == shared_name,
          "named scope name mismatch");

    Check(named_1->WriteText("shared-payload"), "write to named_1 failed");
    Check(named_2->HasText(), "named_2 should see write from named_1");
    bool shared_done = false;
    bool shared_ok = false;
    std::optional<std::string> shared_text;
    named_2->ReadText([&](bool ok, std::optional<std::string> val) {
      shared_ok = ok;
      shared_text = std::move(val);
      shared_done = true;
    });
    PumpUntil([&] { return shared_done; });
    Check(shared_ok && shared_text == std::optional<std::string>("shared-payload"),
          "named_2 readback mismatch");

    // Release named_1; operations on named_1 fail cleanly while named_2 continues working.
    named_1->Release();
    Check(named_1->IsReleased(), "named_1 should be released");
    Check(named_1->GetName().empty(), "released scope name should be empty");
    Check(!named_1->WriteText("after-release"), "write after release must fail");
    Check(!named_1->Clear(), "clear after release must fail");
    Check(!named_1->HasText(), "HasText after release must be false");
    Check(named_1->GetChangeCount() == 0, "GetChangeCount after release must be 0");

    bool released_read_done = false;
    bool released_read_ok = true;
    named_1->ReadText([&](bool ok, std::optional<std::string>) {
      released_read_ok = ok;
      released_read_done = true;
    });
    PumpUntil([&] { return released_read_done; });
    Check(!released_read_ok, "ReadText after release must fail");

    Check(named_2->HasText(), "named_2 should still see content after named_1 released");
    Check(named_2->Clear(), "named_2 clear failed");
    named_2->Release();

    unique_a->Release();
    unique_b->Release();
    Check(unique_a->IsReleased() && unique_b->IsReleased(), "unique scopes should be released");

    // C ABI smoke check.
    Check(native_clipboard_scope_is_supported(), "C ABI IsSupported failed");
    native_clipboard_scope_t c_scope = native_clipboard_scope_create_unique();
    Check(c_scope != 0, "C ABI create_unique failed");
    Check(native_clipboard_scope_is_unique(c_scope), "C ABI is_unique failed");
    Check(native_clipboard_scope_write_text(c_scope, "c-abi-text"), "C ABI write_text failed");
    Check(native_clipboard_scope_has_text(c_scope), "C ABI has_text failed");
    Check(native_clipboard_scope_clear(c_scope), "C ABI clear failed");
    Check(!native_clipboard_scope_has_text(c_scope), "C ABI clear did not clear");
    native_clipboard_scope_release(c_scope);
    Check(native_clipboard_scope_is_released(c_scope), "C ABI is_released failed");
    native_clipboard_scope_free(c_scope);

    // System clipboard change count must be completely untouched.
    Check(Clipboard::GetInstance().GetChangeCount() == initial_system_count,
          "system clipboard changeCount was modified by isolated ClipboardScope operations");

    std::cout << "PASS\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
