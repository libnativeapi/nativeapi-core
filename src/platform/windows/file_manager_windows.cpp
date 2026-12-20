#include <windows.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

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
