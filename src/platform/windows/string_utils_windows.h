#ifndef NATIVEAPI_PLATFORM_WINDOWS_STRING_UTILS_H_
#define NATIVEAPI_PLATFORM_WINDOWS_STRING_UTILS_H_

#include <windows.h>
#include <string>

namespace nativeapi {
namespace {  // Anonymous namespace, visible only within the translation unit including this header

// Convert std::string (UTF-8) to std::wstring (UTF-16)
inline std::wstring StringToWString(const std::string& str) {
  if (str.empty())
    return std::wstring();

  const int size_needed =
      MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
  if (size_needed <= 0)
    return std::wstring();
  std::wstring wstr(static_cast<size_t>(size_needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), wstr.data(),
                      size_needed);
  return wstr;
}

// Convert UTF-16 buffer of known length to std::string (UTF-8)
inline std::string WStringToString(const wchar_t* value, int length) {
  if (!value || length <= 0)
    return std::string();

  const int size_needed =
      WideCharToMultiByte(CP_UTF8, 0, value, length, nullptr, 0, nullptr, nullptr);
  if (size_needed <= 0)
    return std::string();
  std::string str(static_cast<size_t>(size_needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value, length, str.data(), size_needed, nullptr, nullptr);
  return str;
}

// Convert std::wstring (UTF-16) to std::string (UTF-8)
inline std::string WStringToString(const std::wstring& wstr) {
  return WStringToString(wstr.data(), static_cast<int>(wstr.size()));
}

// Convert NUL-terminated WCHAR array to std::string (UTF-8)
inline std::string WCharArrayToString(const WCHAR* wchar_array) {
  if (!wchar_array || *wchar_array == L'\0')
    return std::string();
  const int size = WideCharToMultiByte(CP_UTF8, 0, wchar_array, -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1)
    return std::string();
  std::string str(static_cast<size_t>(size - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wchar_array, -1, str.data(), size, nullptr, nullptr);
  return str;
}

inline std::string WideToUtf8(const wchar_t* value, int length) {
  return WStringToString(value, length);
}

inline std::string WideToUtf8(const std::wstring& wstr) {
  return WStringToString(wstr);
}

inline std::string WideToUtf8(const wchar_t* value) {
  return WCharArrayToString(value);
}

}  // anonymous namespace
}  // namespace nativeapi

#endif  // NATIVEAPI_PLATFORM_WINDOWS_STRING_UTILS_H_
