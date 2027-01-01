// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// clang-format on

#include <memory>
#include <string>

#include "../../file_lock_internal.h"
#include "string_utils_windows.h"

namespace nativeapi::detail {
namespace {

// LockFileEx() locks a byte range per handle: a second handle on the same
// file, in this or any other process, conflicts like flock() does on POSIX.
// The range starts at 0 and is one byte long, so an empty lock file works.
class WindowsFileLockBackend : public FileLockBackend {
 public:
  ~WindowsFileLockBackend() override { Unlock(); }

  bool Open(const std::string& path) override {
    if (handle_ != INVALID_HANDLE_VALUE)
      return true;
    handle_ = ::CreateFileW(StringToWString(path).c_str(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
    return handle_ != INVALID_HANDLE_VALUE;
  }

  bool Lock(bool blocking) override {
    if (handle_ == INVALID_HANDLE_VALUE || locked_)
      return handle_ != INVALID_HANDLE_VALUE;
    OVERLAPPED overlapped{};
    overlapped.Offset = 0;
    overlapped.OffsetHigh = 0;
    const DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | (blocking ? 0 : LOCKFILE_FAIL_IMMEDIATELY);
    const BOOL locked = ::LockFileEx(handle_, flags, 0, 1, 0, &overlapped);
    if (!locked)
      return false;
    locked_ = true;
    return true;
  }

  bool Unlock() override {
    if (handle_ == INVALID_HANDLE_VALUE || !locked_)
      return false;
    OVERLAPPED overlapped{};
    overlapped.Offset = 0;
    overlapped.OffsetHigh = 0;
    const BOOL released = ::UnlockFileEx(handle_, 0, 1, 0, &overlapped);
    ::CloseHandle(handle_);
    handle_ = INVALID_HANDLE_VALUE;
    locked_ = false;
    return released != FALSE;
  }

  bool IsLocked() const override { return locked_; }

 private:
  HANDLE handle_ = INVALID_HANDLE_VALUE;
  bool locked_ = false;
};

}  // namespace

bool FileLockSupported() {
  return true;
}

std::unique_ptr<FileLockBackend> CreateFileLockBackend() {
  return std::make_unique<WindowsFileLockBackend>();
}

}  // namespace nativeapi::detail
