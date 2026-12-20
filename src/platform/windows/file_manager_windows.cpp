#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdint>
#include <string>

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

std::string WideToUtf8(const wchar_t* input) {
  if (!input || *input == L'\0') {
    return {};
  }
  const int size = WideCharToMultiByte(CP_UTF8, 0, input, -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1) {
    return {};
  }
  std::string output(static_cast<size_t>(size - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, input, -1, output.data(), size, nullptr, nullptr);
  return output;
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
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<WindowsFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
