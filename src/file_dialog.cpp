#include <exception>
#include <filesystem>
#include "file_dialog_impl.h"
#include "platform/shared/file_io_common.h"
namespace nativeapi {
FileDialog::FileDialog(FileDialogMode mode) : pimpl_(std::make_unique<Impl>(mode)) {}
FileDialog::~FileDialog() = default;
bool FileDialog::SetParentWindow(std::shared_ptr<Window> window) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return false;
  pimpl_->parent = std::move(window);
  return true;
}
bool FileDialog::SetFileTypes(const std::vector<std::string>& extensions) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return false;
  for (const auto& ext : extensions) {
    if (ext == "*" && pimpl_->mode != FileDialogMode::SaveFile)
      continue;
    if (ext.size() < 2 || ext[0] != '.' ||
        ext.find_first_of("*/\\:;?\"<>|\r\n\t") != std::string::npos ||
        ext.find('\0') != std::string::npos)
      return false;
  }
  pimpl_->extensions = extensions;
  return true;
}
bool FileDialog::SetSuggestedFileName(const std::string& name) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening || name.find_first_of("/\\:;?*\"<>|\r\n\t") != std::string::npos ||
      name.find('\0') != std::string::npos)
    return false;
  pimpl_->suggested_name = name;
  return true;
}
bool FileDialog::SetPrompt(const std::string& prompt) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening || prompt.find_first_of("\r\n") != std::string::npos ||
      prompt.find('\0') != std::string::npos)
    return false;
  pimpl_->prompt = prompt;
  return true;
}
std::string FileDialog::GetPrompt() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->prompt;
}
bool FileDialog::SetMessage(const std::string& message) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening || message.find('\0') != std::string::npos)
    return false;
  pimpl_->message = message;
  return true;
}
std::string FileDialog::GetMessage() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->message;
}
bool FileDialog::SetCanCreateDirectories(bool can_create_directories) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return false;
  pimpl_->can_create_directories = can_create_directories;
  return true;
}
bool FileDialog::GetCanCreateDirectories() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->can_create_directories;
}
DialogModality FileDialog::GetModality() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->modality;
}
void FileDialog::SetModality(DialogModality modality) {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (!pimpl_->opening)
    pimpl_->modality = modality;
}
bool FileDialog::Open() {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
    if (pimpl_->opening)
      return false;
    pimpl_->result = FileDialogResult::None;
    pimpl_->paths.clear();
    pimpl_->selected_files.clear();
    pimpl_->platform_data.reset();
    pimpl_->error.clear();
    if (pimpl_->modality != DialogModality::Window || pimpl_->mode < FileDialogMode::OpenFile ||
        pimpl_->mode > FileDialogMode::SelectFolders) {
      pimpl_->result = FileDialogResult::Failed;
      pimpl_->error = "Invalid picker mode or modality";
      return false;
    }
    if (!FileDialog::IsModeSupported(pimpl_->mode)) {
      pimpl_->result = FileDialogResult::Failed;
      pimpl_->error = FileDialog::IsSupported()
                          ? "The requested file dialog mode is not supported on this platform"
                          : "File dialogs are not implemented on this platform";
      return false;
    }
    pimpl_->opening = true;
  }
  bool opened = false;
  try {
    opened = pimpl_->Open();
  } catch (const std::exception& error) {
    pimpl_->result = FileDialogResult::Failed;
    pimpl_->paths.clear();
    pimpl_->error = error.what();
  } catch (...) {
    pimpl_->result = FileDialogResult::Failed;
    pimpl_->paths.clear();
    pimpl_->error = "Unexpected picker failure";
  }
  {
    // Backends publish their result only after the native picker finishes. Until
    // then readers see absence and configuration stays immutable, including when
    // a worker waits while the UI thread pumps the native picker.
    std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
    pimpl_->opening = false;
  }
  return opened;
}
void FileDialog::OpenAsync(std::function<void(bool)> callback) {
  {
    std::unique_lock<std::mutex> lock(pimpl_->state_mutex);
    if (pimpl_->opening) {
      lock.unlock();
      if (callback)
        callback(false);
      return;
    }
    pimpl_->result = FileDialogResult::None;
    pimpl_->paths.clear();
    pimpl_->selected_files.clear();
    pimpl_->platform_data.reset();
    pimpl_->error.clear();
    if (pimpl_->modality != DialogModality::Window || pimpl_->mode < FileDialogMode::OpenFile ||
        pimpl_->mode > FileDialogMode::SelectFolders) {
      pimpl_->result = FileDialogResult::Failed;
      pimpl_->error = "Invalid picker mode or modality";
      lock.unlock();
      if (callback)
        callback(false);
      return;
    }
    if (!FileDialog::IsSupported() || !FileDialog::IsModeSupported(pimpl_->mode)) {
      pimpl_->result = FileDialogResult::Unsupported;
      pimpl_->error = FileDialog::IsSupported()
                          ? "The requested file dialog mode is not supported on this platform"
                          : "File dialogs are not supported on this platform";
      lock.unlock();
      if (callback)
        callback(false);
      return;
    }
    pimpl_->opening = true;
  }
  pimpl_->OpenAsync(std::move(callback));
}
bool FileDialog::Close() {
  return pimpl_->Close();
}
FileDialogResult FileDialog::GetResult() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->opening ? FileDialogResult::None : pimpl_->result;
}
std::vector<std::string> FileDialog::GetPaths() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->opening ? std::vector<std::string>{} : pimpl_->paths;
}
size_t FileDialog::GetSelectedFileCount() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return 0;
  return !pimpl_->selected_files.empty() ? pimpl_->selected_files.size() : pimpl_->paths.size();
}
std::string FileDialog::GetSelectedFileName(size_t index) const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return {};
  if (!pimpl_->selected_files.empty())
    return index < pimpl_->selected_files.size() ? pimpl_->selected_files[index].name : std::string{};
  if (index >= pimpl_->paths.size())
    return {};
  const auto utf8 = std::filesystem::u8path(pimpl_->paths[index]).filename().u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}
std::string FileDialog::GetSelectedFileMimeType(size_t index) const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return {};
  if (index < pimpl_->selected_files.size())
    return pimpl_->selected_files[index].mime_type;
  return {};
}
std::string FileDialog::GetSelectedFileDataBase64(size_t index) const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening || index >= pimpl_->selected_files.size())
    return {};
  return pimpl_->selected_files[index].data_base64;
}
int64_t FileDialog::GetSelectedFileSize(size_t index) const {
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
    if (pimpl_->opening)
      return -1;
    if (index < pimpl_->selected_files.size() && pimpl_->selected_files[index].byte_size >= 0)
      return pimpl_->selected_files[index].byte_size;
  }
  return pimpl_->GetSelectedFileSize(index);
}
void FileDialog::CopySelectedFileToPathAsync(size_t index,
                                             const std::string& destination_path,
                                             std::function<void(bool)> callback) const {
  if (destination_path.empty() || destination_path.find('\0') != std::string::npos) {
    if (callback)
      callback(false);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
    if (pimpl_->opening) {
      if (callback)
        callback(false);
      return;
    }
  }
  pimpl_->CopySelectedFileToPathAsync(index, destination_path, std::move(callback));
}
void FileDialog::WriteSavedFileFromPathAsync(const std::string& source_path,
                                             std::function<void(bool)> callback) const {
  if (source_path.empty() || source_path.find('\0') != std::string::npos) {
    if (callback)
      callback(false);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
    if (pimpl_->opening || pimpl_->mode != FileDialogMode::SaveFile ||
        pimpl_->result != FileDialogResult::Accepted) {
      if (callback)
        callback(false);
      return;
    }
  }
  pimpl_->WriteSavedFileFromPathAsync(source_path, std::move(callback));
}
void FileDialog::ClearSelectedFiles() {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  if (pimpl_->opening)
    return;
  pimpl_->selected_files.clear();
  pimpl_->paths.clear();
  pimpl_->platform_data.reset();
}
std::string FileDialog::GetLastError() const {
  std::lock_guard<std::mutex> lock(pimpl_->state_mutex);
  return pimpl_->opening ? std::string{} : pimpl_->error;
}
}  // namespace nativeapi
