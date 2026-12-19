#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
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

namespace nativeapi {
namespace {

std::wstring Utf8ToWide(const std::string& input) {
  if (input.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(
      CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
  if (size <= 0) {
    return {};
  }
  std::wstring output(static_cast<size_t>(size), L'\0');
  MultiByteToWideChar(
      CP_UTF8, 0, input.data(), static_cast<int>(input.size()), output.data(), size);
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

 private:
  mutable std::mutex watches_mutex_;
  std::unordered_map<FileWatchId, std::shared_ptr<WindowsWatchEntry>> watches_;
};

}  // namespace

bool FileManager::IsDirectoryWatchingSupported() {
  return true;
}

FileManager::FileManager() : pimpl_(std::make_unique<WindowsFileManagerImpl>()) {}

FileManager::~FileManager() {
  pimpl_.reset();
  ShutdownEmitter();
}

}  // namespace nativeapi
