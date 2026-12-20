// Linked only into browser reactors. Plain WASI commands must remain runnable
// without any imports outside wasi_snapshot_preview1.
#ifdef NATIVEAPI_WASI_WEB
#include "file_dialog_wasi.h"

#include <cstdlib>

namespace nativeapi::wasi {
extern "C" {

__attribute__((import_module("nativeapi_file_dialog"), import_name("open"))) bool OpenFileDOM(
    uint64_t request_id,
    bool multiple,
    const char* accept_csv,
    size_t accept_length);

__attribute__((import_module("nativeapi_file_dialog"), import_name("cancel"))) void CancelFileDOM(
    uint64_t request_id);

__attribute__((export_name("nativeapi_file_dialog_attach"))) bool nativeapi_file_dialog_attach() {
  return AttachFileDialogHost(OpenFileDOM, CancelFileDOM);
}

__attribute__((export_name("nativeapi_file_dialog_detach"))) void nativeapi_file_dialog_detach() {
  DetachFileDialogHost();
}

__attribute__((export_name("nativeapi_file_dialog_alloc"))) void* nativeapi_file_dialog_alloc(
    size_t size) {
  return std::malloc(size == 0 ? 1 : size);
}

__attribute__((export_name("nativeapi_file_dialog_free"))) void nativeapi_file_dialog_free(
    void* ptr) {
  std::free(ptr);
}

__attribute__((export_name("nativeapi_file_dialog_add_file"))) void nativeapi_file_dialog_add_file(
    uint64_t request_id,
    const char* name,
    size_t name_length,
    const char* mime_type,
    size_t mime_length,
    const char* data_base64,
    size_t data_base64_length) {
  AddFileDialogSelection(request_id, name, name_length, mime_type, mime_length, data_base64,
                         data_base64_length);
}

__attribute__((export_name("nativeapi_file_dialog_complete"))) void nativeapi_file_dialog_complete(
    uint64_t request_id,
    int32_t result,
    const char* error,
    size_t error_length) {
  FileDialogResult mapped = FileDialogResult::Failed;
  if (result >= static_cast<int32_t>(FileDialogResult::None) &&
      result <= static_cast<int32_t>(FileDialogResult::Unsupported)) {
    mapped = static_cast<FileDialogResult>(result);
  }
  CompleteFileDialog(request_id, mapped, error, error_length);
}

}  // extern "C"
}  // namespace nativeapi::wasi
#endif
