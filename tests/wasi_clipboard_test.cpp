#include <cstdint>
#include <iostream>
#include <string>
#include <vector>
#include "../src/platform/wasi/clipboard_wasi.h"
#include "nativeapi.h"

#define CHECK(expr)                          \
  do {                                       \
    if (!(expr)) {                           \
      std::cerr << "Failed: " #expr << '\n'; \
      return 1;                              \
    }                                        \
  } while (0)

namespace {

struct RecordedRequest {
  uint64_t id = 0;
  std::string text;
};

std::vector<RecordedRequest> g_requests;
bool g_accept_start = true;

bool MockWriteText(uint64_t request_id, const char* text, size_t length) {
  g_requests.push_back({request_id, std::string(text, length)});
  return g_accept_start;
}

}  // namespace

int main() {
  using namespace nativeapi;
  auto& clipboard = Clipboard::GetInstance();

  // 1. Plain WASI (no browser host attached): unavailable.
  CHECK(!Clipboard::IsSupported());
  CHECK(!clipboard.WriteText("hello"));
  {
    int calls = 0;
    bool result = true;
    clipboard.WriteTextAsync("hello", [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(calls == 1 && !result);
  }

  // 2. Attach browser host.
  CHECK(!wasi::AttachClipboardHost(nullptr));
  CHECK(wasi::AttachClipboardHost(MockWriteText));
  CHECK(!wasi::AttachClipboardHost(MockWriteText));
  CHECK(Clipboard::IsSupported());
  // Synchronous WriteText still returns false so callers never get a false positive.
  CHECK(!clipboard.WriteText("sync-disallowed"));
  CHECK(g_requests.empty());

  // 3. Successful async write initiated synchronously inside user gesture.
  {
    int calls = 0;
    bool result = false;
    clipboard.WriteTextAsync("copied-text", [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(g_requests.size() == 1);
    CHECK(g_requests[0].text == "copied-text");
    CHECK(calls == 0);
    wasi::CompleteClipboardWrite(g_requests[0].id, true);
    CHECK(calls == 1 && result);
    // Duplicate completion must be ignored.
    wasi::CompleteClipboardWrite(g_requests[0].id, false);
    CHECK(calls == 1 && result);
  }

  // 4. Permission denied (async rejection).
  {
    int calls = 0;
    bool result = true;
    clipboard.WriteTextAsync("denied-text", [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(g_requests.size() == 2);
    CHECK(calls == 0);
    wasi::CompleteClipboardWrite(g_requests[1].id, false);
    CHECK(calls == 1 && !result);
    wasi::CompleteClipboardWrite(g_requests[1].id, true);
    CHECK(calls == 1 && !result);
  }

  // 5. Host unavailable / immediate start failure.
  {
    g_accept_start = false;
    int calls = 0;
    bool result = true;
    clipboard.WriteTextAsync("start-failed", [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(g_requests.size() == 3);
    CHECK(calls == 1 && !result);
    wasi::CompleteClipboardWrite(g_requests[2].id, true);
    CHECK(calls == 1 && !result);
    g_accept_start = true;
  }

  // 6. Invalid UTF-8 and unsupported non-text payloads are rejected cleanly.
  {
    const size_t before = g_requests.size();
    int calls = 0;
    bool result = true;
    clipboard.WriteTextAsync(std::string("a\0b", 3), [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(calls == 1 && !result && g_requests.size() == before);

    ClipboardData html_only;
    html_only.html = "<b>hi</b>";
    calls = 0;
    result = true;
    clipboard.WriteAsync(html_only, [&](bool ok) {
      ++calls;
      result = ok;
    });
    CHECK(calls == 1 && !result && g_requests.size() == before);
    clipboard.WriteAsync(html_only, {});
    CHECK(g_requests.size() == before);

    // Empty callback still initiates the clipboard write and ignores completion.
    clipboard.WriteTextAsync("fire-and-forget", {});
    CHECK(g_requests.size() == before + 1);
    CHECK(g_requests.back().text == "fire-and-forget");
    wasi::CompleteClipboardWrite(g_requests.back().id, true);
  }

  // 7. Request interrupted by host detach fails all in-flight writes once and
  // ignores late completions.
  {
    const size_t before = g_requests.size();
    int calls_a = 0, calls_b = 0;
    bool res_a = true, res_b = true;
    clipboard.WriteTextAsync("in-flight-a", [&](bool ok) {
      ++calls_a;
      res_a = ok;
    });
    clipboard.WriteTextAsync("in-flight-b", [&](bool ok) {
      ++calls_b;
      res_b = ok;
    });
    CHECK(g_requests.size() == before + 2);
    const uint64_t id_a = g_requests[before].id;
    const uint64_t id_b = g_requests[before + 1].id;
    CHECK(calls_a == 0 && calls_b == 0);

    wasi::DetachClipboardHost();
    CHECK(!Clipboard::IsSupported());
    CHECK(calls_a == 1 && !res_a);
    CHECK(calls_b == 1 && !res_b);

    wasi::CompleteClipboardWrite(id_a, true);
    wasi::CompleteClipboardWrite(id_b, true);
    CHECK(calls_a == 1 && !res_a);
    CHECK(calls_b == 1 && !res_b);
  }

  return 0;
}
