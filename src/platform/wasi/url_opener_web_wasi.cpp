// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "url_opener_wasi.h"

namespace nativeapi::wasi {
extern "C" {

__attribute__((import_module("nativeapi_url_opener"), import_name("open"))) bool OpenUrlDOM(
    const char* url,
    size_t length);

__attribute__((export_name("nativeapi_url_opener_attach"))) bool nativeapi_url_opener_attach() {
  return AttachUrlOpenerHost(OpenUrlDOM);
}

__attribute__((export_name("nativeapi_url_opener_detach"))) void nativeapi_url_opener_detach() {
  DetachUrlOpenerHost();
}

}  // extern "C"
}  // namespace nativeapi::wasi
#endif
