// Single-threaded WASI backend: plain WASI reports unsupported; browser reactors
// can attach a file-picker host for OpenFile and OpenFiles via OpenAsync().
#include "../../file_dialog_impl.h"
#include "../shared/file_io_common.h"
#include "file_dialog_wasi.h"

#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

struct PendingPick {
  std::vector<FileDialogSelectedFile> files;
  std::function<void(FileDialogResult, std::vector<FileDialogSelectedFile>, const std::string&)>
      finish;
  std::function<void(bool)> callback;
};

struct WasiFileDialogState {
  wasi::FileDialogHost host;
  uint64_t next_request_id = 0;
  std::map<uint64_t, PendingPick> pending;
};

WasiFileDialogState& State() {
  static WasiFileDialogState state;
  return state;
}

std::string FormatAcceptCsv(const std::vector<std::string>& extensions) {
  std::string csv;
  for (const auto& ext : extensions) {
    if (ext == "*")
      return {};
    if (!csv.empty())
      csv.push_back(',');
    csv += ext;
  }
  return csv;
}

void FinishRequest(uint64_t request_id,
                   FileDialogResult result,
                   const std::string& error_message) {
  auto& pending = State().pending;
  auto it = pending.find(request_id);
  if (it == pending.end())
    return;
  PendingPick pick = std::move(it->second);
  pending.erase(it);

  if (pick.finish)
    pick.finish(result, std::move(pick.files), error_message);

  if (pick.callback)
    pick.callback(result == FileDialogResult::Accepted);
}

void FailAllPending(const std::string& reason) {
  auto pending = std::move(State().pending);
  State().pending.clear();
  for (auto& entry : pending) {
    auto& pick = entry.second;
    if (pick.finish)
      pick.finish(FileDialogResult::Failed, {}, reason);
    if (pick.callback)
      pick.callback(false);
  }
}

}  // namespace

namespace wasi {

FileDialogHost& GetFileDialogHost() {
  return State().host;
}

bool AttachFileDialogHost(
    bool (*open)(uint64_t request_id,
                 bool multiple,
                 const char* accept_csv,
                 size_t accept_length),
    void (*cancel)(uint64_t request_id)) {
  if (!open)
    return false;
  auto& state = State();
  if (state.host.open)
    return false;
  state.host.open = open;
  state.host.cancel = cancel;
  return true;
}

void DetachFileDialogHost() {
  auto& state = State();
  state.host.open = nullptr;
  state.host.cancel = nullptr;
  FailAllPending("Browser file picker host detached");
}

void AddFileDialogSelection(uint64_t request_id,
                            const char* name,
                            size_t name_length,
                            const char* mime_type,
                            size_t mime_length,
                            const char* data_base64,
                            size_t data_base64_length) {
  auto& pending = State().pending;
  auto it = pending.find(request_id);
  if (it == pending.end())
    return;
  FileDialogSelectedFile file;
  if (name && name_length > 0)
    file.name.assign(name, name_length);
  if (mime_type && mime_length > 0)
    file.mime_type.assign(mime_type, mime_length);
  if (data_base64 && data_base64_length > 0)
    file.data_base64.assign(data_base64, data_base64_length);
  it->second.files.push_back(std::move(file));
}

void CompleteFileDialog(uint64_t request_id,
                        FileDialogResult result,
                        const char* error,
                        size_t error_length) {
  std::string message;
  if (error && error_length > 0)
    message.assign(error, error_length);
  FinishRequest(request_id, result, message);
}

}  // namespace wasi

bool FileDialog::IsSupported() {
  return State().host.open != nullptr;
}
bool FileDialog::IsModeSupported(FileDialogMode mode) {
  if (!State().host.open)
    return false;
  return mode == FileDialogMode::OpenFile || mode == FileDialogMode::OpenFiles;
}

FileDialog::Impl::~Impl() {
  uint64_t request_id = 0;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    request_id = active_request_id;
    active_request_id = 0;
    opening = false;
    open = false;
    cancel = nullptr;
  }
  if (request_id != 0) {
    auto& pending = State().pending;
    auto it = pending.find(request_id);
    if (it != pending.end()) {
      auto callback = std::move(it->second.callback);
      pending.erase(it);
      if (State().host.cancel)
        State().host.cancel(request_id);
      if (callback)
        callback(false);
    }
  }
}
bool FileDialog::Impl::Open() {
  if (!State().host.open) {
    error = "File dialogs are not supported on this platform";
    result = FileDialogResult::Unsupported;
    return false;
  }
  // Single-threaded WASI cannot block waiting for a browser Promise; callers
  // must use OpenAsync() so the browser picker runs within the user gesture.
  error = "Browser file dialogs require OpenAsync()";
  result = FileDialogResult::Unsupported;
  return false;
}

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto& state = State();
  if (!state.host.open) {
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      opening = false;
      open = false;
      result = FileDialogResult::Unsupported;
      error = "File dialogs are not supported on this platform";
    }
    if (callback)
      callback(false);
    return;
  }
  if (mode != FileDialogMode::OpenFile && mode != FileDialogMode::OpenFiles) {
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      opening = false;
      open = false;
      result = FileDialogResult::Unsupported;
      error = "Browser file dialogs only support OpenFile and OpenFiles";
    }
    if (callback)
      callback(false);
    return;
  }

  const bool multiple = (mode == FileDialogMode::OpenFiles);
  const std::string accept = FormatAcceptCsv(extensions);
  const uint64_t request_id = ++state.next_request_id;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    active_request_id = request_id;
    open = true;
  }
  PendingPick pick;
  pick.finish = [this](FileDialogResult final_result,
                       std::vector<FileDialogSelectedFile> files,
                       const std::string& error_message) {
    std::lock_guard<std::mutex> lock(state_mutex);
    active_request_id = 0;
    opening = false;
    open = false;
    cancel = nullptr;
    paths.clear();
    if (final_result == FileDialogResult::Accepted) {
      selected_files = std::move(files);
      error.clear();
    } else {
      selected_files.clear();
      error = error_message;
    }
    result = final_result;
  };
  pick.callback = std::move(callback);
  state.pending.emplace(request_id, std::move(pick));

  const bool started = state.host.open(request_id, multiple, accept.data(), accept.size());
  if (!started) {
    FinishRequest(request_id, FileDialogResult::Failed, "Failed to open browser file picker");
  }
}

bool FileDialog::Impl::Close() {
  uint64_t request_id = 0;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (!opening || active_request_id == 0)
      return false;
    request_id = active_request_id;
  }
  if (State().host.cancel)
    State().host.cancel(request_id);
  FinishRequest(request_id, FileDialogResult::Cancelled, {});
  return true;
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::lock_guard<std::mutex> lock(state_mutex);
  if (opening || index >= selected_files.size())
    return -1;
  if (selected_files[index].byte_size >= 0)
    return selected_files[index].byte_size;
  if (!selected_files[index].data_base64.empty())
    return file_io::Base64DecodedSize(selected_files[index].data_base64);
  return -1;
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::string b64;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || index >= selected_files.size()) {
      if (callback) callback(false);
      return;
    }
    b64 = selected_files[index].data_base64;
  }

  std::ofstream out(destination_path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (callback) callback(false);
    return;
  }

  auto decode_char = [](unsigned char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };

  int val = 0;
  int valb = -8;
  char chunk[4096];
  size_t pos = 0;
  for (unsigned char c : b64) {
    if (c == '=') break;
    const int d = decode_char(c);
    if (d == -1) continue;
    val = (val << 6) + d;
    valb += 6;
    if (valb >= 0) {
      chunk[pos++] = static_cast<char>((val >> valb) & 0xFF);
      valb -= 8;
      if (pos == sizeof(chunk)) {
        out.write(chunk, static_cast<std::streamsize>(pos));
        pos = 0;
      }
    }
  }
  if (pos > 0) {
    out.write(chunk, static_cast<std::streamsize>(pos));
  }
  out.flush();
  const bool ok = out.good();
  if (callback) callback(ok);
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string&,
                                                   std::function<void(bool)> callback) const {
  if (callback) callback(false);
}

}  // namespace nativeapi
