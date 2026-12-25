#include "../../../file_dialog_impl.h"
namespace nativeapi {
bool FileDialog::IsSupported() { return false; }
bool FileDialog::IsModeSupported(FileDialogMode) { return false; }
FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
}
bool FileDialog::Impl::Open() {
  error = "File dialogs are not implemented on this platform";
  result = FileDialogResult::Failed;
  return false;
}
void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    opening = false;
    open = false;
    result = FileDialogResult::Unsupported;
    error = "File dialogs are not supported on this platform";
  }
  if (callback)
    callback(false);
}
bool FileDialog::Impl::Close() { return false; }
int64_t FileDialog::Impl::GetSelectedFileSize(size_t) const { return -1; }
void FileDialog::Impl::CopySelectedFileToPathAsync(size_t,
                                                   const std::string&,
                                                   std::function<void(bool)> callback) const {
  if (callback)
    callback(false);
}
void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string&,
                                                   std::function<void(bool)> callback) const {
  if (callback)
    callback(false);
}
}  // namespace nativeapi
