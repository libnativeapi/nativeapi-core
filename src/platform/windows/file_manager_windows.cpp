#include <windows.h>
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
};

}  // namespace

FileManager::FileManager() : pimpl_(std::make_unique<WindowsFileManagerImpl>()) {}

FileManager::~FileManager() = default;

}  // namespace nativeapi
