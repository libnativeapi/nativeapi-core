#include <windows.h>
#include <aclapi.h>
#include <knownfolders.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#if defined(_MSC_VER)
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#endif

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../file_manager.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"
#include "file_io_windows.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

std::wstring Utf8ToWide(const std::string& input) {
  std::wstring output = StringToWString(input);
  for (wchar_t& ch : output) {
    if (ch == L'/') {
      ch = L'\\';
    }
  }
  return output;
}

std::wstring ToLowerWide(std::wstring value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
  return value;
}

bool HasExeExtension(const std::wstring& path) {
  if (path.size() < 4) {
    return false;
  }
  const std::wstring suffix = ToLowerWide(path.substr(path.size() - 4));
  return suffix == L".exe";
}

std::wstring QuoteWindowsArg(const std::wstring& arg) {
  std::wstring out;
  out.push_back(L'"');
  size_t backslashes = 0;
  for (wchar_t ch : arg) {
    if (ch == L'\\') {
      ++backslashes;
    } else if (ch == L'"') {
      out.append(backslashes * 2 + 1, L'\\');
      out.push_back(L'"');
      backslashes = 0;
    } else {
      if (backslashes > 0) {
        out.append(backslashes, L'\\');
        backslashes = 0;
      }
      out.push_back(ch);
    }
  }
  if (backslashes > 0) {
    out.append(backslashes * 2, L'\\');
  }
  out.push_back(L'"');
  return out;
}

struct ScopedComInit {
  HRESULT hr = E_FAIL;
  bool should_uninit = false;

  ScopedComInit() {
    hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hr)) {
      should_uninit = true;
    }
  }

  ~ScopedComInit() {
    if (should_uninit) {
      CoUninitialize();
    }
  }

  bool ok() const { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};

bool WindowsRelPathMatches(const std::wstring& changed_lower, const std::wstring& target_lower) {
  if (target_lower.empty() || changed_lower == target_lower) {
    return true;
  }
  if (changed_lower.size() > target_lower.size() &&
      changed_lower.compare(0, target_lower.size(), target_lower) == 0 &&
      changed_lower[target_lower.size()] == L'\\') {
    return true;
  }
  if (target_lower.size() > changed_lower.size() &&
      target_lower.compare(0, changed_lower.size(), changed_lower) == 0 &&
      target_lower[changed_lower.size()] == L'\\') {
    return true;
  }
  return false;
}

struct WindowsWatchEntry {
  FileWatchId id = 0;
  std::string watched_path;
  std::filesystem::path abs_target;
  std::function<void(FileWatchId, const std::string&)> on_changed;
  std::atomic<bool> stopped{false};
  HANDLE stop_event = nullptr;
  std::thread worker;

  void Stop() {
    stopped.store(true, std::memory_order_release);
    if (stop_event) {
      SetEvent(stop_event);
    }
    if (worker.joinable()) {
      if (worker.get_id() == std::this_thread::get_id()) {
        worker.detach();
      } else {
        worker.join();
      }
    }
    if (stop_event) {
      CloseHandle(stop_event);
      stop_event = nullptr;
    }
  }
};

void RunWindowsWatchLoop(const std::shared_ptr<WindowsWatchEntry>& entry) {
  HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (!io_event) {
    return;
  }
  std::vector<BYTE> buffer(16384);

  while (!entry->stopped.load(std::memory_order_acquire)) {
    std::error_code ec;
    std::filesystem::path probe =
        entry->abs_target.has_parent_path() ? entry->abs_target.parent_path() : entry->abs_target;
    while (!probe.empty() && !std::filesystem::is_directory(probe, ec)) {
      ec.clear();
      std::filesystem::path next = probe.parent_path();
      if (next.empty() || next == probe) {
        break;
      }
      probe = std::move(next);
    }

    HANDLE dir_handle = CreateFileW(
        probe.wstring().c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (dir_handle == INVALID_HANDLE_VALUE) {
      if (WaitForSingleObject(entry->stop_event, 100) == WAIT_OBJECT_0) {
        break;
      }
      continue;
    }

    std::filesystem::path rel = entry->abs_target.lexically_relative(probe);
    std::wstring target_rel_lower;
    if (!rel.empty() && rel != L".") {
      target_rel_lower = ToLowerWide(rel.wstring());
    }

    const DWORD notify_filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION |
                                FILE_NOTIFY_CHANGE_SIZE;

    while (!entry->stopped.load(std::memory_order_acquire)) {
      ResetEvent(io_event);
      OVERLAPPED overlapped{};
      overlapped.hEvent = io_event;

      if (!ReadDirectoryChangesW(dir_handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                                 TRUE, notify_filter, nullptr, &overlapped, nullptr)) {
        break;
      }

      HANDLE waits[2] = {entry->stop_event, io_event};
      const DWORD wait_result = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
      if (wait_result == WAIT_OBJECT_0 || entry->stopped.load(std::memory_order_acquire)) {
        CancelIoEx(dir_handle, &overlapped);
        DWORD ignored = 0;
        GetOverlappedResult(dir_handle, &overlapped, &ignored, TRUE);
        break;
      }
      if (wait_result != WAIT_OBJECT_0 + 1) {
        break;
      }

      DWORD bytes_transferred = 0;
      if (!GetOverlappedResult(dir_handle, &overlapped, &bytes_transferred, FALSE)) {
        break;
      }

      bool matched = (bytes_transferred == 0);  // buffer overflow -> conservative notify
      DWORD offset = 0;
      while (bytes_transferred > 0) {
        const auto* info =
            reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
        std::wstring changed(info->FileName, info->FileNameLength / sizeof(WCHAR));
        if (WindowsRelPathMatches(ToLowerWide(std::move(changed)), target_rel_lower)) {
          matched = true;
          break;
        }
        if (info->NextEntryOffset == 0) {
          break;
        }
        offset += info->NextEntryOffset;
      }

      if (matched) {
        // Coalesce rapid bursts over a 50ms window while remaining responsive to stop.
        if (WaitForSingleObject(entry->stop_event, 50) == WAIT_OBJECT_0) {
          break;
        }
        if (!entry->stopped.load(std::memory_order_acquire) && entry->on_changed) {
          entry->on_changed(entry->id, entry->watched_path);
        }
      }
    }

    CloseHandle(dir_handle);
  }

  CloseHandle(io_event);
}

std::string QueryKnownFolder(REFKNOWNFOLDERID folder_id) {
  PWSTR wide_path = nullptr;
  const HRESULT hr = SHGetKnownFolderPath(folder_id, KF_FLAG_DONT_VERIFY, nullptr, &wide_path);
  if (FAILED(hr) || !wide_path) {
    if (wide_path) {
      CoTaskMemFree(wide_path);
    }
    return {};
  }
  std::string result = WideToUtf8(wide_path);
  CoTaskMemFree(wide_path);
  return result;
}

class WindowsFileManagerImpl final : public FileManager::Impl {
 public:
  ~WindowsFileManagerImpl() override {
    std::vector<std::shared_ptr<WindowsWatchEntry>> active;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      for (auto& kv : watches_) {
        active.push_back(std::move(kv.second));
      }
      watches_.clear();
    }
    for (auto& entry : active) {
      entry->Stop();
    }
  }

  bool IsSupported() const override { return true; }

  bool Reveal(const std::string& path) const override {
    const std::wstring wide = Utf8ToWide(path);
    if (wide.empty()) {
      return false;
    }

    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(SHParseDisplayName(wide.c_str(), nullptr, &pidl, 0, nullptr)) && pidl) {
      const HRESULT hr = SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
      CoTaskMemFree(pidl);
      if (SUCCEEDED(hr)) {
        return true;
      }
    }

    const std::wstring args = L"/select,\"" + wide + L"\"";
    HINSTANCE result =
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    const auto code = reinterpret_cast<intptr_t>(result);
    if (code <= 32) {
      NATIVEAPI_LOG_WARN("FileManager", "ShellExecuteW(explorer.exe) failed, code=" << code);
      return false;
    }
    return true;
  }

  bool OpenPath(const std::string& path) const override {
    const std::wstring wide = Utf8ToWide(path);
    if (wide.empty()) {
      return false;
    }
    HINSTANCE result =
        ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    const auto code = reinterpret_cast<intptr_t>(result);
    if (code <= 32) {
      NATIVEAPI_LOG_WARN("FileManager", "ShellExecuteW failed, code=" << code);
      return false;
    }
    return true;
  }

  bool MoveToTrash(const std::string& path) const override {
    const std::wstring wide = Utf8ToWide(path);
    if (wide.empty()) {
      return false;
    }
    if (GetFileAttributesW(wide.c_str()) == INVALID_FILE_ATTRIBUTES) {
      return false;
    }

    // Guard that the target resides on a locally recyclable volume; fail closed
    // when the volume is not a local fixed drive or its Recycle Bin is unavailable.
    wchar_t volume_root[MAX_PATH] = {};
    if (!GetVolumePathNameW(wide.c_str(), volume_root, MAX_PATH) || volume_root[0] == L'\0') {
      return false;
    }
    if (GetDriveTypeW(volume_root) != DRIVE_FIXED) {
      return false;
    }
    SHQUERYRBINFO rb_info{};
    rb_info.cbSize = sizeof(rb_info);
    if (FAILED(SHQueryRecycleBinW(volume_root, &rb_info))) {
      return false;
    }

    ScopedComInit com;
    if (!com.ok()) {
      return false;
    }

    IFileOperation* file_op = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&file_op));
    if (FAILED(hr) || !file_op) {
      return false;
    }

    bool success = false;
    const DWORD flags = FOF_ALLOWUNDO | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE |
                        FOF_SILENT | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_NOCONFIRMMKDIR;
    hr = file_op->SetOperationFlags(flags);
    if (SUCCEEDED(hr)) {
      IShellItem* item = nullptr;
      hr = SHCreateItemFromParsingName(wide.c_str(), nullptr, IID_PPV_ARGS(&item));
      if (SUCCEEDED(hr) && item) {
        hr = file_op->DeleteItem(item, nullptr);
        if (SUCCEEDED(hr)) {
          hr = file_op->PerformOperations();
          BOOL aborted = FALSE;
          if (SUCCEEDED(hr) && SUCCEEDED(file_op->GetAnyOperationsAborted(&aborted)) && !aborted) {
            success = true;
          }
        }
        item->Release();
      }
    }

    file_op->Release();
    return success;
  }

  bool OpenPathWithApplication(const std::string& path,
                               const std::string& application_path) const override {
    const std::wstring wide_path = Utf8ToWide(path);
    const std::wstring wide_app = Utf8ToWide(application_path);
    if (wide_path.empty() || wide_app.empty() || !HasExeExtension(wide_app)) {
      return false;
    }

    const DWORD app_attrs = GetFileAttributesW(wide_app.c_str());
    if (app_attrs == INVALID_FILE_ATTRIBUTES || (app_attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      return false;
    }
    if (GetFileAttributesW(wide_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
      return false;
    }

    const std::wstring cmdline = QuoteWindowsArg(wide_app) + L" " + QuoteWindowsArg(wide_path);
    std::vector<wchar_t> cmd_buf(cmdline.begin(), cmdline.end());
    cmd_buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(wide_app.c_str(), cmd_buf.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        nullptr, &si, &pi)) {
      NATIVEAPI_LOG_WARN("FileManager",
                         "CreateProcessW failed, err=" << GetLastError());
      return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
  }

  bool StartDirectoryWatch(
      FileWatchId watch_id,
      const std::string& path,
      std::function<void(FileWatchId, const std::string&)> on_changed) override {
    const std::wstring wide = Utf8ToWide(path);
    if (wide.empty()) {
      return false;
    }
    std::error_code ec;
    std::filesystem::path abs_target =
        std::filesystem::absolute(std::filesystem::path(wide), ec).lexically_normal();
    if (ec || abs_target.empty()) {
      return false;
    }
    HANDLE stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_event) {
      return false;
    }

    auto entry = std::make_shared<WindowsWatchEntry>();
    entry->id = watch_id;
    entry->watched_path = path;
    entry->abs_target = std::move(abs_target);
    entry->on_changed = std::move(on_changed);
    entry->stop_event = stop_event;
    entry->worker = std::thread([entry] { RunWindowsWatchLoop(entry); });

    std::lock_guard<std::mutex> lock(watches_mutex_);
    watches_.emplace(watch_id, std::move(entry));
    return true;
  }

  bool StopDirectoryWatch(FileWatchId watch_id) override {
    std::shared_ptr<WindowsWatchEntry> entry;
    {
      std::lock_guard<std::mutex> lock(watches_mutex_);
      auto it = watches_.find(watch_id);
      if (it == watches_.end()) {
        return false;
      }
      entry = std::move(it->second);
      watches_.erase(it);
    }
    entry->Stop();
    return true;
  }

  bool IsWatchingDirectory(FileWatchId watch_id) const override {
    std::lock_guard<std::mutex> lock(watches_mutex_);
    return watches_.find(watch_id) != watches_.end();
  }

  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes) const override {
    const std::wstring wide = Utf8ToWide(path);
    if (wide.empty()) {
      return {FileReadTextStatus::InvalidPath, {}};
    }
    HANDLE handle = CreateFileW(
        wide.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
      const DWORD err = GetLastError();
      switch (err) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_NAME:
          return {FileReadTextStatus::NotFound, {}};
        case ERROR_DIRECTORY:
          return {FileReadTextStatus::NotAFile, {}};
        case ERROR_ACCESS_DENIED: {
          const DWORD attrs = GetFileAttributesW(wide.c_str());
          if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            return {FileReadTextStatus::NotAFile, {}};
          }
          return {FileReadTextStatus::PermissionDenied, {}};
        }
        case ERROR_SHARING_VIOLATION:
          return {FileReadTextStatus::PermissionDenied, {}};
        default:
          return {FileReadTextStatus::IoError, {}};
      }
    }

    struct HandleGuard {
      HANDLE h;
      ~HandleGuard() {
        if (h != INVALID_HANDLE_VALUE) {
          CloseHandle(h);
        }
      }
    } guard{handle};

    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(handle, &info)) {
      return {FileReadTextStatus::IoError, {}};
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      return {FileReadTextStatus::NotAFile, {}};
    }
    const uint64_t file_size =
        (static_cast<uint64_t>(info.nFileSizeHigh) << 32) | static_cast<uint64_t>(info.nFileSizeLow);
    if (file_size > static_cast<uint64_t>(max_bytes)) {
      return {FileReadTextStatus::TooLarge, {}};
    }

    std::string content;
    content.reserve(static_cast<size_t>(file_size));
    char buffer[8192];
    while (true) {
      DWORD bytes_read = 0;
      if (!ReadFile(handle, buffer, static_cast<DWORD>(sizeof(buffer)), &bytes_read, nullptr)) {
        return {FileReadTextStatus::IoError, {}};
      }
      if (bytes_read == 0) {
        break;
      }
      if (static_cast<size_t>(bytes_read) > max_bytes - content.size()) {
        return {FileReadTextStatus::TooLarge, {}};
      }
      content.append(buffer, static_cast<size_t>(bytes_read));
    }
    return {FileReadTextStatus::Ok, std::move(content)};
  }

  std::string GetUserConfigDirectory() const override {
    return QueryKnownFolder(FOLDERID_RoamingAppData);
  }

  std::string GetUserStateDirectory() const override {
    return QueryKnownFolder(FOLDERID_LocalAppData);
  }

  std::string GetDocumentsDirectory() const override {
    return QueryKnownFolder(FOLDERID_Documents);
  }

  std::string GetCacheDirectory() const override {
    return QueryKnownFolder(FOLDERID_LocalAppData);
  }

  std::string GetTempDirectory() const override {
    wchar_t buf[MAX_PATH + 2] = {};
    const DWORD len = GetTempPathW(MAX_PATH + 1, buf);
    if (len == 0) {
      return {};
    }
    std::wstring wide;
    if (len <= MAX_PATH + 1) {
      wide.assign(buf, len);
    } else {
      wide.resize(len + 1);
      const DWORD actual = GetTempPathW(static_cast<DWORD>(wide.size()), wide.data());
      if (actual == 0) return {};
      wide.resize(actual);
    }
    while (wide.size() > 3 && (wide.back() == L'\\' || wide.back() == L'/')) {
      wide.pop_back();
    }
    return WideToUtf8(wide);
  }

  void ImportUriToCacheAsync(
      const std::string& uri,
      std::function<void(const FileImportResult&)> callback) const override {
    // Prime the Windows main-thread dispatch window if called on the main thread
    // so the background worker can marshal completion back to it.
    (void)IsMainThread();
    std::string cache_dir = GetCacheDirectory();
    if (cache_dir.empty()) {
      cache_dir = GetTempDirectory();
    }
    std::thread([uri, cache_dir, cb = std::move(callback)]() mutable {
      FileImportResult result;
      const std::string local_src = file_io::UriToLocalPathIfFileScheme(uri);
      const std::string display_name = file_io::ExtractDisplayName(local_src);
      const std::string dst_path = file_io::GenerateUniqueCacheFilePath(cache_dir, display_name);
      if (dst_path.empty()) {
        result.status = FileReadTextStatus::IoError;
      } else {
        int64_t written = -1;
        const FileReadTextStatus st =
            win_file_io::StreamCopyWindowsFile(local_src, dst_path, &written);
        result.status = st;
        if (st == FileReadTextStatus::Ok) {
          result.local_path = dst_path;
          result.display_name = display_name;
          result.mime_type = file_io::InferMimeTypeFromName(display_name);
          result.byte_size = written;
        }
      }
      file_io::DeliverOnMainOrInline([cb = std::move(cb), result = std::move(result)]() {
        if (cb) cb(result);
      });
    }).detach();
  }

  void ExportFileToUriAsync(const std::string& source_path,
                            const std::string& destination_uri,
                            std::function<void(bool)> callback) const override {
    (void)IsMainThread();
    std::thread([source_path, destination_uri, cb = std::move(callback)]() mutable {
      const std::string local_dst = file_io::UriToLocalPathIfFileScheme(destination_uri);
      const bool ok = (win_file_io::StreamCopyWindowsFile(source_path, local_dst) ==
                       FileReadTextStatus::Ok);
      file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
        if (cb) cb(ok);
      });
    }).detach();
  }

 private:
  mutable std::mutex watches_mutex_;
  std::unordered_map<FileWatchId, std::shared_ptr<WindowsWatchEntry>> watches_;
};

}  // namespace

bool FileManager::IsDiskSpaceSupported() {
  return true;
}

std::vector<std::string> FileManager::EnumerateDiskMountPoints() const {
  // Walking volumes also finds disks mounted only at an NTFS directory.
  std::vector<std::string> paths;
  wchar_t volume[MAX_PATH];
  HANDLE search = FindFirstVolumeW(volume, MAX_PATH);
  if (search == INVALID_HANDLE_VALUE) {
    return paths;
  }
  std::vector<wchar_t> names(MAX_PATH);
  do {
    const UINT type = GetDriveTypeW(volume);
    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE) {
      continue;
    }
    DWORD length = 0;
    if (!GetVolumePathNamesForVolumeNameW(volume, names.data(), static_cast<DWORD>(names.size()),
                                          &length)) {
      if (GetLastError() != ERROR_MORE_DATA) {
        continue;
      }
      names.resize(length);
      if (!GetVolumePathNamesForVolumeNameW(volume, names.data(), length, &length)) {
        continue;
      }
    }
    for (const wchar_t* path = names.data(); *path; path += std::wcslen(path) + 1) {
      paths.push_back(WideToUtf8(std::wstring(path)));
    }
  } while (FindNextVolumeW(search, volume, MAX_PATH));
  FindVolumeClose(search);
  return paths;
}

DiskSpace FileManager::QueryDiskSpace(const std::string& path) const {
  const auto directory = Utf8ToWide(path);
  ULARGE_INTEGER available{}, total{};
  // Both values respect caller quotas. The third output is volume-wide and
  // must not be subtracted from a quota-limited total.
  if (directory.empty() ||
      !GetDiskFreeSpaceExW(directory.c_str(), &available, &total, nullptr) ||
      available.QuadPart > total.QuadPart) {
    return {};
  }
  return {true, total.QuadPart, total.QuadPart - available.QuadPart, available.QuadPart};
}

FilePathKind FileManager::QueryPathKind(const std::string& path) const {
  const std::wstring wide = Utf8ToWide(path);
  if (wide.empty()) {
    return FilePathKind::Unknown;
  }
  HANDLE handle = CreateFileW(
      wide.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return FilePathKind::Unknown;
  }
  const DWORD file_type = GetFileType(handle);
  BY_HANDLE_FILE_INFORMATION info{};
  const BOOL got_info = GetFileInformationByHandle(handle, &info);
  CloseHandle(handle);
  if (file_type != FILE_TYPE_DISK || !got_info) {
    return FilePathKind::Unknown;
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
    return FilePathKind::Directory;
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) != 0) {
    return FilePathKind::Unknown;
  }
  return FilePathKind::File;
}

bool FileManager::WritePrivateFileAtomically(const std::string& path,
                                             const std::string& text) const {
  const std::wstring wide_path = Utf8ToWide(path);
  if (wide_path.empty() || wide_path.back() == L'\\') {
    return false;
  }

  std::wstring dir_prefix;
  std::wstring base;
  const size_t slash = wide_path.rfind(L'\\');
  if (slash == std::wstring::npos) {
    base = wide_path;
  } else {
    dir_prefix = wide_path.substr(0, slash + 1);
    base = wide_path.substr(slash + 1);
  }
  if (base.empty() || base == L"." || base == L".." || base.find(L':') != std::wstring::npos) {
    return false;
  }

  HANDLE token = nullptr;
  if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token)) {
    if (GetLastError() != ERROR_NO_TOKEN ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
      return false;
    }
  }
  struct TokenGuard {
    HANDLE handle = nullptr;
    ~TokenGuard() {
      if (handle) {
        CloseHandle(handle);
      }
    }
  } token_guard{token};

  DWORD token_len = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &token_len);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || token_len == 0) {
    return false;
  }
  std::vector<uint8_t> token_buf(token_len);
  if (!GetTokenInformation(token, TokenUser, token_buf.data(), token_len, &token_len)) {
    return false;
  }
  const auto* token_user = reinterpret_cast<const TOKEN_USER*>(token_buf.data());
  if (!token_user->User.Sid) {
    return false;
  }

  EXPLICIT_ACCESSW ea{};
  ea.grfAccessPermissions = FILE_ALL_ACCESS;
  ea.grfAccessMode = SET_ACCESS;
  ea.grfInheritance = NO_INHERITANCE;
  BuildTrusteeWithSidW(&ea.Trustee, token_user->User.Sid);

  PACL dacl = nullptr;
  if (SetEntriesInAclW(1, &ea, nullptr, &dacl) != ERROR_SUCCESS || !dacl) {
    return false;
  }
  struct AclGuard {
    PACL acl = nullptr;
    ~AclGuard() {
      if (acl) {
        LocalFree(acl);
      }
    }
  } acl_guard{dacl};

  SECURITY_DESCRIPTOR sd{};
  if (!InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION) ||
      !SetSecurityDescriptorDacl(&sd, TRUE, dacl, FALSE) ||
      !SetSecurityDescriptorControl(&sd, SE_DACL_PROTECTED, SE_DACL_PROTECTED)) {
    return false;
  }

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(SECURITY_ATTRIBUTES);
  sa.lpSecurityDescriptor = &sd;
  sa.bInheritHandle = FALSE;

  auto verify_private_dacl = [](HANDLE handle, PSID expected_sid) -> bool {
    PSECURITY_DESCRIPTOR actual_sd = nullptr;
    PACL actual_dacl = nullptr;
    const DWORD sec_err = GetSecurityInfo(handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                          nullptr, nullptr, &actual_dacl, nullptr, &actual_sd);
    struct SdGuard {
      PSECURITY_DESCRIPTOR sd = nullptr;
      ~SdGuard() {
        if (sd) {
          LocalFree(sd);
        }
      }
    } sd_guard{actual_sd};

    if (sec_err != ERROR_SUCCESS || !actual_sd || !actual_dacl) {
      return false;
    }

    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!GetSecurityDescriptorControl(actual_sd, &control, &revision) ||
        (control & SE_DACL_PROTECTED) == 0) {
      return false;
    }

    ACL_SIZE_INFORMATION acl_info{};
    if (!GetAclInformation(actual_dacl, &acl_info, sizeof(acl_info), AclSizeInformation) ||
        acl_info.AceCount != 1) {
      return false;
    }

    LPVOID ace_ptr = nullptr;
    if (!GetAce(actual_dacl, 0, &ace_ptr) || !ace_ptr) {
      return false;
    }
    const auto* ace_header = static_cast<const ACE_HEADER*>(ace_ptr);
    if (ace_header->AceType != ACCESS_ALLOWED_ACE_TYPE) {
      return false;
    }
    const auto* allowed_ace = static_cast<const ACCESS_ALLOWED_ACE*>(ace_ptr);
    const PSID ace_sid = reinterpret_cast<PSID>(const_cast<DWORD*>(&allowed_ace->SidStart));
    return EqualSid(ace_sid, expected_sid) != FALSE;
  };

  static std::atomic<uint64_t> g_atomic_write_seq{0};
  const std::wstring pid_str = std::to_wstring(GetCurrentProcessId());
  HANDLE file_handle = INVALID_HANDLE_VALUE;
  std::wstring tmp_path;
  constexpr int kMaxAttempts = 32;
  for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
    const uint64_t seq = g_atomic_write_seq.fetch_add(1, std::memory_order_relaxed);
    const ULONGLONG ticks = GetTickCount64();
    tmp_path = dir_prefix + L".na." + pid_str + L"." + std::to_wstring(ticks) + L"." +
               std::to_wstring(seq) + L".tmp";
    file_handle = CreateFileW(tmp_path.c_str(), GENERIC_WRITE | DELETE | READ_CONTROL, 0, &sa,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_handle != INVALID_HANDLE_VALUE) {
      break;
    }
    const DWORD err = GetLastError();
    if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) {
      return false;
    }
  }
  if (file_handle == INVALID_HANDLE_VALUE) {
    return false;
  }

  struct FileCleanupGuard {
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::wstring path;
    bool committed = false;
    ~FileCleanupGuard() {
      if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
      }
      if (!committed && !path.empty()) {
        DeleteFileW(path.c_str());
      }
    }
  } file_guard{file_handle, tmp_path, false};

  if (!verify_private_dacl(file_guard.handle, token_user->User.Sid)) {
    return false;
  }

  constexpr size_t kMaxChunk = 1u << 20;
  size_t written_total = 0;
  while (written_total < text.size()) {
    const DWORD to_write =
        static_cast<DWORD>((std::min)(kMaxChunk, text.size() - written_total));
    DWORD written = 0;
    if (!WriteFile(file_guard.handle, text.data() + written_total, to_write, &written, nullptr) ||
        written == 0) {
      return false;
    }
    written_total += written;
  }

  if (!FlushFileBuffers(file_guard.handle)) {
    return false;
  }

  const HANDLE handle_to_close = file_guard.handle;
  file_guard.handle = INVALID_HANDLE_VALUE;
  if (!CloseHandle(handle_to_close)) {
    return false;
  }

  if (!MoveFileExW(file_guard.path.c_str(), wide_path.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    return false;
  }

  file_guard.committed = true;
  return true;
}

bool FileManager::IsDirectoryWatchingSupported() {
  return true;
}

FileManager::FileManager() : pimpl_(std::make_unique<WindowsFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
