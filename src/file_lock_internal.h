#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace nativeapi::detail {

// Narrow seam for FileLock: one platform object per public FileLock. The
// backend keeps its own file descriptor/handle so the public header never
// names a platform type.
class FileLockBackend {
 public:
  virtual ~FileLockBackend() = default;

  // Opens or creates the file. Returns false and leaves the backend idle when
  // the path cannot be opened.
  virtual bool Open(const std::string& path) = 0;

  // Exclusive lock; `blocking` waits for the current holder to release it.
  // Returns true when the lock is held (also when it already was).
  virtual bool Lock(bool blocking) = 0;

  // Releases the lock; returns true when it was held.
  virtual bool Unlock() = 0;

  // Whether this backend holds the lock.
  virtual bool IsLocked() const = 0;
};

bool FileLockSupported();
std::unique_ptr<FileLockBackend> CreateFileLockBackend();

}  // namespace nativeapi::detail
