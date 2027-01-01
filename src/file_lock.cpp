#include "file_lock.h"

#include <memory>
#include <utility>

#include "file_lock_internal.h"
#include "foundation/log.h"

namespace nativeapi {

namespace {
const char kLogTag[] = "FileLock";
}

class FileLock::Impl {
 public:
  FileLockId id = IdAllocator::Allocate<FileLock>();
  std::string path;
  std::unique_ptr<detail::FileLockBackend> backend = detail::CreateFileLockBackend();
};

FileLock::FileLock(const std::string& path) : pimpl_(std::make_unique<Impl>()) {
  pimpl_->path = path;
}

FileLock::~FileLock() {
  if (pimpl_->backend)
    pimpl_->backend->Unlock();
}

bool FileLock::IsSupported() {
  return detail::FileLockSupported();
}

FileLockId FileLock::GetId() const {
  return pimpl_->id;
}

std::string FileLock::GetPath() const {
  return pimpl_->path;
}

bool FileLock::Lock() {
  if (!pimpl_->backend || pimpl_->path.empty())
    return false;
  if (pimpl_->backend->IsLocked())
    return true;
  if (!pimpl_->backend->Open(pimpl_->path)) {
    NATIVEAPI_LOG_WARN(kLogTag, "cannot open lock file: " << pimpl_->path);
    return false;
  }
  return pimpl_->backend->Lock(true);
}

bool FileLock::TryLock() {
  if (!pimpl_->backend || pimpl_->path.empty())
    return false;
  if (pimpl_->backend->IsLocked())
    return true;
  if (!pimpl_->backend->Open(pimpl_->path)) {
    NATIVEAPI_LOG_WARN(kLogTag, "cannot open lock file: " << pimpl_->path);
    return false;
  }
  return pimpl_->backend->Lock(false);
}

bool FileLock::Unlock() {
  if (!pimpl_->backend)
    return false;
  return pimpl_->backend->Unlock();
}

bool FileLock::IsLocked() const {
  return pimpl_->backend && pimpl_->backend->IsLocked();
}

}  // namespace nativeapi
