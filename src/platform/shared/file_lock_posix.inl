// Shared POSIX FileLock backend (macOS, iOS, Linux, Android, OpenHarmony):
// open(2) the lock file and hold flock(2) on the descriptor. flock() is per
// open file description, so a second descriptor in the same process contends
// exactly like another process, and the kernel drops the lock on exit.
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#include <memory>
#include <string>

#include "../../../file_lock_internal.h"

namespace nativeapi::detail {
namespace {

class PosixFileLockBackend : public FileLockBackend {
 public:
  ~PosixFileLockBackend() override { Unlock(); }

  bool Open(const std::string& path) override {
    if (fd_ >= 0)
      return true;
    fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    return fd_ >= 0;
  }

  bool Lock(bool blocking) override {
    if (fd_ < 0)
      return false;
    if (locked_)
      return true;
    const int operation = LOCK_EX | (blocking ? 0 : LOCK_NB);
    while (::flock(fd_, operation) != 0) {
      if (errno == EINTR)
        continue;
      return false;
    }
    locked_ = true;
    return true;
  }

  bool Unlock() override {
    if (fd_ < 0 || !locked_)
      return false;
    const int result = ::flock(fd_, LOCK_UN);
    ::close(fd_);
    fd_ = -1;
    locked_ = false;
    return result == 0;
  }

  bool IsLocked() const override { return locked_; }

 private:
  int fd_ = -1;
  bool locked_ = false;
};

}  // namespace

bool FileLockSupported() {
  return true;
}

std::unique_ptr<FileLockBackend> CreateFileLockBackend() {
  return std::make_unique<PosixFileLockBackend>();
}

}  // namespace nativeapi::detail
