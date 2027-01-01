#pragma once

// Private, single-threaded message-dialog host bridge for WASI browser reactors.
// Plain WASI commands never link message_dialog_web_wasi.cpp and report unsupported.
#include <cstddef>
#include <cstdint>
#include "../../message_dialog.h"

namespace nativeapi::wasi {

struct MessageDialogHost {
  bool (*open)(uint64_t request_id,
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
               int32_t default_button) = nullptr;
  void (*close)(uint64_t request_id) = nullptr;
};

MessageDialogHost& GetMessageDialogHost();
bool AttachMessageDialogHost(
    bool (*open)(uint64_t request_id,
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
                 int32_t default_button),
    void (*close)(uint64_t request_id) = nullptr);
void DetachMessageDialogHost();
void CompleteMessageDialog(uint64_t request_id, MessageDialogResult result);

}  // namespace nativeapi::wasi
