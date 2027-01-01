// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "application_wasi.h"

namespace nativeapi::wasi {
extern "C" {

__attribute__((import_module("nativeapi_application"), import_name("get_system_brightness")))
int32_t GetSystemBrightnessDOM();

__attribute__((import_module("nativeapi_application"), import_name("set_brightness_watching")))
void SetBrightnessWatchingDOM(bool watching);

__attribute__((export_name("nativeapi_application_attach"))) bool nativeapi_application_attach() {
  return AttachApplicationHost(GetSystemBrightnessDOM, SetBrightnessWatchingDOM);
}

__attribute__((export_name("nativeapi_application_detach"))) void nativeapi_application_detach() {
  DetachApplicationHost();
}

__attribute__((export_name("nativeapi_application_brightness_changed"))) void
nativeapi_application_brightness_changed(int32_t brightness) {
  if (brightness == 1) {
    NotifySystemBrightnessChanged(Brightness::Light);
  } else if (brightness == 2) {
    NotifySystemBrightnessChanged(Brightness::Dark);
  }
}

}  // extern "C"
}  // namespace nativeapi::wasi
#endif
