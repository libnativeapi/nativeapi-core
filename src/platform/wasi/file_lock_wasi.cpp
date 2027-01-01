#include "../../file_lock_internal.h"

namespace nativeapi::detail {
namespace {

class UnsupportedFileLockBackend : public FileLockBackend {
 public:
  bool Open(const std::string&) override { return false; }
  bool Lock(bool) override { return false; }
  bool Unlock() override { return false; }
  bool IsLocked() const override { return false; }
};

}  // namespace

// WASI libc has neither flock() nor fcntl() record locks.
bool FileLockSupported() {
  return false;
}

std::unique_ptr<FileLockBackend> CreateFileLockBackend() {
  return std::make_unique<UnsupportedFileLockBackend>();
}

}  // namespace nativeapi::detail
