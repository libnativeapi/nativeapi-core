#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "../../file_manager.h"
#include "../shared/file_io_common.h"
#include "string_utils_windows.h"

namespace nativeapi::win_file_io {

inline std::wstring Utf8PathToWide(const std::string& input) {
  std::wstring output = StringToWString(input);
  for (wchar_t& ch : output) {
    if (ch == L'/') {
      ch = L'\\';
    }
  }
  return output;
}

inline int64_t GetWindowsFileSize(const std::string& path) {
  const std::wstring wide = Utf8PathToWide(path);
  if (wide.empty()) return -1;
  WIN32_FILE_ATTRIBUTE_DATA data{};
  if (!GetFileAttributesExW(wide.c_str(), GetFileExInfoStandard, &data)) {
    return -1;
  }
  if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
    return -1;
  }
  LARGE_INTEGER sz{};
  sz.HighPart = static_cast<LONG>(data.nFileSizeHigh);
  sz.LowPart = data.nFileSizeLow;
  return static_cast<int64_t>(sz.QuadPart);
}

inline FileReadTextStatus StreamCopyWindowsFile(const std::string& src_path,
                                                const std::string& dst_path,
                                                int64_t* bytes_written_out = nullptr) {
  const std::wstring wide_src = Utf8PathToWide(src_path);
  const std::wstring wide_dst = Utf8PathToWide(dst_path);
  if (wide_src.empty() || wide_dst.empty()) {
    return FileReadTextStatus::InvalidPath;
  }

  HANDLE src = CreateFileW(
      wide_src.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (src == INVALID_HANDLE_VALUE) {
    const DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND || err == ERROR_INVALID_NAME) {
      return FileReadTextStatus::NotFound;
    }
    if (err == ERROR_ACCESS_DENIED || err == ERROR_SHARING_VIOLATION) {
      const DWORD attrs = GetFileAttributesW(wide_src.c_str());
      if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return FileReadTextStatus::NotAFile;
      }
      return FileReadTextStatus::PermissionDenied;
    }
    return FileReadTextStatus::IoError;
  }

  BY_HANDLE_FILE_INFORMATION src_info{};
  if (!GetFileInformationByHandle(src, &src_info)) {
    CloseHandle(src);
    return FileReadTextStatus::IoError;
  }
  if ((src_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
    CloseHandle(src);
    return FileReadTextStatus::NotAFile;
  }

  // Check if destination already points to the same file to avoid truncating source.
  HANDLE probe_dst = CreateFileW(wide_dst.c_str(), 0,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (probe_dst != INVALID_HANDLE_VALUE) {
    BY_HANDLE_FILE_INFORMATION dst_info{};
    const bool same = GetFileInformationByHandle(probe_dst, &dst_info) &&
                      src_info.dwVolumeSerialNumber == dst_info.dwVolumeSerialNumber &&
                      src_info.nFileIndexHigh == dst_info.nFileIndexHigh &&
                      src_info.nFileIndexLow == dst_info.nFileIndexLow;
    CloseHandle(probe_dst);
    if (same) {
      if (bytes_written_out) {
        *bytes_written_out =
            static_cast<int64_t>((static_cast<uint64_t>(src_info.nFileSizeHigh) << 32) |
                                 static_cast<uint64_t>(src_info.nFileSizeLow));
      }
      CloseHandle(src);
      return FileReadTextStatus::Ok;
    }
  }

  HANDLE dst = CreateFileW(wide_dst.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
  if (dst == INVALID_HANDLE_VALUE) {
    const DWORD err = GetLastError();
    CloseHandle(src);
    if (err == ERROR_ACCESS_DENIED) return FileReadTextStatus::PermissionDenied;
    return FileReadTextStatus::IoError;
  }

  char buffer[file_io::kStreamChunkSize];
  int64_t total = 0;
  FileReadTextStatus status = FileReadTextStatus::Ok;
  while (true) {
    DWORD read_bytes = 0;
    if (!ReadFile(src, buffer, static_cast<DWORD>(sizeof(buffer)), &read_bytes, nullptr)) {
      status = FileReadTextStatus::IoError;
      break;
    }
    if (read_bytes == 0) {
      break;
    }
    DWORD offset = 0;
    while (offset < read_bytes) {
      DWORD written = 0;
      if (!WriteFile(dst, buffer + offset, read_bytes - offset, &written, nullptr) ||
          written == 0) {
        status = FileReadTextStatus::IoError;
        break;
      }
      offset += written;
    }
    if (status != FileReadTextStatus::Ok) {
      break;
    }
    total += static_cast<int64_t>(read_bytes);
  }

  CloseHandle(dst);
  CloseHandle(src);
  if (status != FileReadTextStatus::Ok) {
    DeleteFileW(wide_dst.c_str());
    return status;
  }
  if (bytes_written_out) {
    *bytes_written_out = total;
  }
  return FileReadTextStatus::Ok;
}

}  // namespace nativeapi::win_file_io
