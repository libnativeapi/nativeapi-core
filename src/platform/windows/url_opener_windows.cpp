#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <string>

#include "../../foundation/log.h"
#include "../../url_opener.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

std::string ExtractLowerScheme(const std::string& url) {
  const size_t colon = url.find(':');
  if (colon == std::string::npos || colon == 0) {
    return "";
  }
  std::string scheme = url.substr(0, colon);
  std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return scheme;
}

bool HasProtocolHandler(const std::wstring& scheme) {
  // Query both ASSOCSTR_EXECUTABLE (Win32 handlers) and ASSOCSTR_FRIENDLYAPPNAME
  // (modern packaged/UWP handlers such as mailto: and ms-settings:).
  constexpr ASSOCF kFlags = ASSOCF_IS_PROTOCOL | ASSOCF_INIT_IGNOREUNKNOWN;
  DWORD len = 0;
  HRESULT hr = AssocQueryStringW(kFlags, ASSOCSTR_EXECUTABLE, scheme.c_str(), nullptr, nullptr, &len);
  if (SUCCEEDED(hr) && len > 0) {
    return true;
  }
  len = 0;
  hr = AssocQueryStringW(kFlags, ASSOCSTR_FRIENDLYAPPNAME, scheme.c_str(), nullptr, nullptr, &len);
  return SUCCEEDED(hr) && len > 0;
}

std::wstring FileUrlToPath(const std::string& url) {
  // PathCreateFromUrlW decodes escapes byte by byte. Restore UTF-8 sequences
  // before widening, leaving ASCII escapes (including %25) for the shell.
  std::string utf8;
  utf8.reserve(url.size());
  for (size_t i = 0; i < url.size(); ++i) {
    if (url[i] == '%' && i + 2 < url.size()) {
      const char* digits = url.data() + i + 1;
      unsigned int byte = 0;
      if (std::from_chars(digits, digits + 2, byte, 16).ptr == digits + 2) {
        if (byte == 0) {
          return {};
        }
        if (byte >= 0x80) {
          utf8.push_back(static_cast<char>(byte));
          i += 2;
          continue;
        }
      }
    }
    utf8.push_back(url[i]);
  }

  const std::wstring wide_url = StringToWString(utf8);
  DWORD path_len = static_cast<DWORD>(wide_url.size() + 1);
  std::wstring path(path_len, L'\0');
  if (FAILED(PathCreateFromUrlW(wide_url.c_str(), path.data(), &path_len, 0)) ||
      PathIsRelativeW(path.c_str())) {
    return {};
  }
  path.resize(wcslen(path.c_str()));
  return path;
}

class WindowsUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool CanOpen(const std::string& url) const override {
    const std::string scheme = ExtractLowerScheme(url);
    if (scheme == "file") {
      const std::wstring path = FileUrlToPath(url);
      return !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    const std::wstring wide_scheme = StringToWString(scheme);
    return !wide_scheme.empty() && HasProtocolHandler(wide_scheme);
  }

  UrlOpenResult Open(const std::string& url) const override {
    const std::wstring target =
        ExtractLowerScheme(url) == "file" ? FileUrlToPath(url) : StringToWString(url);
    if (target.empty()) {
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = "Failed to convert URL to a shell target.";
      return result;
    }

    // MSDN recommends initializing COM before ShellExecuteW so modern shell
    // extensions and UWP protocol handlers (ms-settings:, mailto:, tel:) work.
    const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    struct ComGuard {
      HRESULT hr;
      ~ComGuard() {
        if (SUCCEEDED(hr)) {
          CoUninitialize();
        }
      }
    } com_guard{com_hr};

    HINSTANCE launch_result =
        ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    const auto code = reinterpret_cast<intptr_t>(launch_result);
    if (code <= 32) {
      NATIVEAPI_LOG_WARN("UrlOpener", "ShellExecuteW failed, code=" << code);
      std::ostringstream oss;
      oss << "ShellExecute failed with code " << code << ".";
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = oss.str();
      return result;
    }

    UrlOpenResult result;
    result.success = true;
    result.error_code = UrlOpenErrorCode::kNone;
    return result;
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<WindowsUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
