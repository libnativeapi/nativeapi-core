#include "../../app_info.h"

#include <windows.h>

#include <appmodel.h>

#include <cstdint>
#include <fstream>
#include <sstream>
#include <vector>

#include "../shared/flutter_version_json.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

std::wstring GetExecutablePath() {
  std::wstring buffer(MAX_PATH, L'\0');
  for (;;) {
    DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) {
      return L"";
    }
    if (length < buffer.size()) {
      buffer.resize(length);
      return buffer;
    }
    buffer.resize(buffer.size() * 2);
  }
}

std::wstring ExecutableDirectory(const std::wstring& path) {
  size_t separator = path.find_last_of(L"\\/");
  return separator == std::wstring::npos ? L"" : path.substr(0, separator);
}

std::wstring ExecutableBaseName(const std::wstring& path) {
  size_t separator = path.find_last_of(L"\\/");
  std::wstring name = separator == std::wstring::npos ? path : path.substr(separator + 1);
  size_t dot = name.find_last_of(L'.');
  if (dot != std::wstring::npos && dot > 0) {
    name.resize(dot);
  }
  return name;
}

std::string PackageFamilyName() {
  UINT32 length = 0;
  LONG rc = GetCurrentPackageFamilyName(&length, nullptr);
  if (rc != ERROR_INSUFFICIENT_BUFFER || length == 0) {
    return "";  // APPMODEL_ERROR_NO_PACKAGE: not running from an MSIX package
  }
  std::wstring buffer(length, L'\0');
  rc = GetCurrentPackageFamilyName(&length, buffer.data());
  if (rc != ERROR_SUCCESS) {
    return "";
  }
  while (!buffer.empty() && buffer.back() == L'\0') {
    buffer.pop_back();
  }
  return WideToUtf8(buffer);
}

bool LoadWindowsFlutterVersionJson(const std::wstring& exe_path,
                                   detail::FlutterVersionMetadata& out) {
  const std::wstring dir = ExecutableDirectory(exe_path);
  if (dir.empty()) {
    return false;
  }
  const std::wstring json_path = dir + L"\\data\\flutter_assets\\version.json";
  HANDLE file = CreateFileW(json_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 64 * 1024) {
    CloseHandle(file);
    return false;
  }
  std::string content(static_cast<size_t>(size.QuadPart), '\0');
  DWORD bytes_read = 0;
  const BOOL ok = ReadFile(file, content.data(), static_cast<DWORD>(content.size()), &bytes_read,
                           nullptr);
  CloseHandle(file);
  if (!ok || bytes_read == 0) {
    return false;
  }
  content.resize(bytes_read);
  return detail::ParseFlutterVersionJson(content, out);
}

class WindowsAppInfoImpl final : public AppInfo::Impl {
 public:
  WindowsAppInfoImpl() { Load(); }

  std::string GetName() const override { return name_; }
  std::string GetIdentifier() const override { return identifier_; }
  std::string GetVersion() const override { return version_; }
  std::string GetBuildNumber() const override { return build_number_; }

 private:
  void Load() {
    identifier_ = PackageFamilyName();

    std::wstring exe_path = GetExecutablePath();
    if (exe_path.empty()) {
      return;
    }
    name_ = WideToUtf8(ExecutableBaseName(exe_path));

    DWORD ignored = 0;
    DWORD size = GetFileVersionInfoSizeW(exe_path.c_str(), &ignored);
    if (size > 0) {
      std::vector<uint8_t> data(size);
      if (GetFileVersionInfoW(exe_path.c_str(), 0, size, data.data())) {
        std::string product_name = QueryString(data, L"ProductName");
        if (product_name.empty()) {
          product_name = QueryString(data, L"FileDescription");
        }
        if (!product_name.empty()) {
          name_ = product_name;
        }

        // Match package_info_plus: Flutter's Runner.rc writes pubspec.yaml's
        // FLUTTER_VERSION (e.g. "1.2.3+45" or "1.2.3-beta.1+45") into
        // ProductVersion / FileVersion. Split on '+' (or 4-part "a.b.c.d") so
        // GetVersion() returns "1.2.3" and GetBuildNumber() returns "45".
        std::string raw_version = QueryString(data, L"ProductVersion");
        if (raw_version.empty()) {
          raw_version = QueryString(data, L"FileVersion");
        }
        if (!raw_version.empty()) {
          detail::SplitVersionAndBuildNumber(raw_version, version_, build_number_);
        }

        VS_FIXEDFILEINFO* fixed_info = nullptr;
        UINT fixed_size = 0;
        if (VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&fixed_info), &fixed_size) &&
            fixed_info && fixed_size >= sizeof(VS_FIXEDFILEINFO)) {
          if (version_.empty()) {
            version_ = std::to_string(HIWORD(fixed_info->dwProductVersionMS)) + "." +
                       std::to_string(LOWORD(fixed_info->dwProductVersionMS)) + "." +
                       std::to_string(HIWORD(fixed_info->dwProductVersionLS));
          }
          if (build_number_.empty()) {
            const WORD fourth = LOWORD(fixed_info->dwFileVersionLS);
            if (fourth != 0 || raw_version.empty()) {
              build_number_ = std::to_string(fourth);
            }
          }
        }
      }
    }

    // Fallback for Flutter bundles carrying data/flutter_assets/version.json
    // when version info resources are absent or incomplete.
    if (version_.empty() || build_number_.empty() || identifier_.empty()) {
      detail::FlutterVersionMetadata flutter_meta;
      if (LoadWindowsFlutterVersionJson(exe_path, flutter_meta)) {
        if (version_.empty() && !flutter_meta.version.empty()) {
          version_ = flutter_meta.version;
        }
        if (build_number_.empty() && !flutter_meta.build_number.empty()) {
          build_number_ = flutter_meta.build_number;
        }
        if (identifier_.empty() && !flutter_meta.package_name.empty()) {
          identifier_ = flutter_meta.package_name;
        }
        if (name_.empty() && !flutter_meta.app_name.empty()) {
          name_ = flutter_meta.app_name;
        }
      }
    }
  }

  static std::string QueryString(const std::vector<uint8_t>& data, const wchar_t* key) {
    struct LangCodePage {
      WORD language;
      WORD code_page;
    };

    LangCodePage* translations = nullptr;
    UINT translations_size = 0;
    if (!VerQueryValueW(const_cast<uint8_t*>(data.data()), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<void**>(&translations), &translations_size) ||
        translations_size < sizeof(LangCodePage)) {
      return "";
    }

    const size_t count = translations_size / sizeof(LangCodePage);
    for (size_t i = 0; i < count; ++i) {
      wchar_t sub_block[64];
      swprintf(sub_block, sizeof(sub_block) / sizeof(sub_block[0]),
               L"\\StringFileInfo\\%04x%04x\\%s", translations[i].language,
               translations[i].code_page, key);

      wchar_t* value = nullptr;
      UINT value_length = 0;
      if (VerQueryValueW(const_cast<uint8_t*>(data.data()), sub_block,
                         reinterpret_cast<void**>(&value), &value_length) &&
          value && value_length > 0) {
        // value_length includes the terminating null.
        std::string result = WideToUtf8(value, static_cast<int>(wcsnlen(value, value_length)));
        if (!result.empty()) {
          return result;
        }
      }
    }
    return "";
  }

  std::string name_;
  std::string identifier_;
  std::string version_;
  std::string build_number_;
};

}  // namespace

AppInfo::AppInfo() : pimpl_(std::make_unique<WindowsAppInfoImpl>()) {}

AppInfo::~AppInfo() = default;

}  // namespace nativeapi
