#pragma once
#include <functional>
#include <mutex>
#include "file_dialog.h"
#include "window.h"
namespace nativeapi {
struct FileDialogSelectedFile {
  std::string name;
  std::string mime_type;
  std::string data_base64;
};
class FileDialog::Impl {
 public:
  explicit Impl(FileDialogMode value)
      : mode(value),
        can_create_directories(value == FileDialogMode::SaveFile ||
                               value == FileDialogMode::SelectFolder ||
                               value == FileDialogMode::SelectFolders) {
    if (mode == FileDialogMode::SaveFile)
      extensions = {".txt"};
  }
  ~Impl();
  bool Open();
#if defined(__wasi__) || defined(__OHOS__)
  void OpenAsync(std::function<void(bool)> callback);
#endif
  bool Close();
  FileDialogMode mode;
  DialogModality modality = DialogModality::Window;
  FileDialogResult result = FileDialogResult::None;
  std::shared_ptr<Window> parent;
  std::vector<std::string> extensions;
  std::string suggested_name;
  std::string prompt;
  std::string message;
  bool can_create_directories = false;
  std::vector<std::string> paths;
  std::vector<FileDialogSelectedFile> selected_files;
  std::string error;
  // Public callers use this gate; platform implementations own `open` while
  // running their native event loop. Result fields are published on return.
  mutable std::mutex state_mutex;
  bool opening = false;
  bool open = false;
  // Platform cancellation is installed only for the duration of Open().
  std::function<bool()> cancel;
#if defined(__wasi__)
  uint64_t active_request_id = 0;
#endif
#if defined(__OHOS__)
  struct OhosAsyncAnchor {
    std::mutex mutex;
    Impl* impl = nullptr;
    std::function<void(bool)> pending_callback;
  };
  std::shared_ptr<OhosAsyncAnchor> ohos_anchor;
#endif
};
}  // namespace nativeapi
