#pragma once

// Private, single-threaded clipboard host bridge for WASI browser reactors.
// Plain WASI commands never link clipboard_web_wasi.cpp and report unsupported.
#include <cstddef>
#include <cstdint>

namespace nativeapi::wasi {

struct ClipboardHost {
  bool (*write_text)(uint64_t request_id, const char* text, size_t length) = nullptr;
};

ClipboardHost& GetClipboardHost();
bool AttachClipboardHost(bool (*write_text)(uint64_t request_id, const char* text, size_t length));
void DetachClipboardHost();
void CompleteClipboardWrite(uint64_t request_id, bool success);

}  // namespace nativeapi::wasi
