// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "clipboard_wasi.h"

namespace nativeapi::wasi {
extern "C" {

__attribute__((import_module("nativeapi_clipboard"), import_name("write_text"))) bool
WriteTextDOM(uint64_t request_id, const char* text, size_t length);

__attribute__((export_name("nativeapi_clipboard_attach"))) bool nativeapi_clipboard_attach() {
  return AttachClipboardHost(WriteTextDOM);
}

__attribute__((export_name("nativeapi_clipboard_detach"))) void nativeapi_clipboard_detach() {
  DetachClipboardHost();
}

__attribute__((export_name("nativeapi_clipboard_complete"))) void nativeapi_clipboard_complete(
    uint64_t request_id,
    bool success) {
  CompleteClipboardWrite(request_id, success);
}

}  // extern "C"
}  // namespace nativeapi::wasi
#endif
