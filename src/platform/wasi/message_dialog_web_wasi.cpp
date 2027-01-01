// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "message_dialog_wasi.h"

namespace nativeapi::wasi {
extern "C" {

__attribute__((import_module("nativeapi_message_dialog"), import_name("open"))) bool
OpenMessageDialogDOM(uint64_t request_id,
                     const char* title,
                     size_t title_length,
                     const char* message,
                     size_t message_length,
                     const char* primary_label,
                     size_t primary_length,
                     const char* secondary_label,
                     size_t secondary_length,
                     const char* close_label,
                     size_t close_length,
                     int32_t default_button);

__attribute__((import_module("nativeapi_message_dialog"), import_name("close"))) void
CloseMessageDialogDOM(uint64_t request_id);

__attribute__((export_name("nativeapi_message_dialog_attach"))) bool
nativeapi_message_dialog_attach() {
  return AttachMessageDialogHost(OpenMessageDialogDOM, CloseMessageDialogDOM);
}

__attribute__((export_name("nativeapi_message_dialog_detach"))) void
nativeapi_message_dialog_detach() {
  DetachMessageDialogHost();
}

__attribute__((export_name("nativeapi_message_dialog_complete"))) void
nativeapi_message_dialog_complete(uint64_t request_id, int32_t result) {
  MessageDialogResult mapped = MessageDialogResult::Close;
  if (result >= static_cast<int32_t>(MessageDialogResult::None) &&
      result <= static_cast<int32_t>(MessageDialogResult::Close)) {
    mapped = static_cast<MessageDialogResult>(result);
  }
  CompleteMessageDialog(request_id, mapped);
}

}  // extern "C"
}  // namespace nativeapi::wasi
#endif
