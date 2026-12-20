#pragma once

// Private, single-threaded file-picker host bridge for WASI browser reactors.
// Plain WASI commands never link file_dialog_web_wasi.cpp and report unsupported.
#include <cstddef>
#include <cstdint>
#include "../../file_dialog.h"

namespace nativeapi::wasi {

struct FileDialogHost {
  bool (*open)(uint64_t request_id,
               bool multiple,
               const char* accept_csv,
               size_t accept_length) = nullptr;
  void (*cancel)(uint64_t request_id) = nullptr;
};

FileDialogHost& GetFileDialogHost();
bool AttachFileDialogHost(
    bool (*open)(uint64_t request_id,
                 bool multiple,
                 const char* accept_csv,
                 size_t accept_length),
    void (*cancel)(uint64_t request_id) = nullptr);
void DetachFileDialogHost();
void AddFileDialogSelection(uint64_t request_id,
                            const char* name,
                            size_t name_length,
                            const char* mime_type,
                            size_t mime_length,
                            const char* data_base64,
                            size_t data_base64_length);
void CompleteFileDialog(uint64_t request_id,
                        FileDialogResult result,
                        const char* error,
                        size_t error_length);

}  // namespace nativeapi::wasi
