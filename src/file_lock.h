#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "foundation/id_allocator.h"

namespace nativeapi {

/** Identifier of a FileLock instance, unique per process. */
typedef IdAllocator::IdType FileLockId;

/**
 * @brief Cross-process advisory lock on a file.
 *
 * A FileLock opens (creating it when missing) the file at the given path and
 * holds an exclusive OS lock on it until Unlock() or destruction. Only one
 * process can hold the lock at a time; a second FileLock in the same process
 * is refused like any other process. The OS releases the lock when the holder
 * exits, so a crashed process never leaves the file locked.
 *
 * Use it to serialize access to shared files between helper processes, or as a
 * single-instance marker: the lock file content is not used, only its lock.
 *
 * @note Not thread-safe: each FileLock object must be used from one thread.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - open(2) + flock(2).
 * - Windows: ✅ Fully supported - CreateFileW + LockFileEx on a one-byte range.
 * - Linux: ✅ Fully supported - open(2) + flock(2).
 * - Android: ✅ Fully supported - open(2) + flock(2).
 * - iOS: ✅ Fully supported - open(2) + flock(2).
 * - OpenHarmony: ✅ Fully supported - open(2) + flock(2).
 * - WASI: ❌ Not supported - no file locks in WASI libc; IsSupported() is false.
 *
 * Typical usage:
 * @code
 * using namespace nativeapi;
 * FileLock lock(storage_path + "/helper.lock");
 * if (!lock.TryLock()) {
 *   // Another instance owns the file.
 * }
 * @endcode
 */
class FileLock {
 public:
  /**
   * @brief Creates a lock object for `path`; the file is opened on first lock.
   * @param path Absolute or working-directory-relative path of the lock file.
   */
  explicit FileLock(const std::string& path);
  ~FileLock();

  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;

  /** @brief Whether the platform supports file locks. */
  static bool IsSupported();

  /** @brief Identifier of this lock object. */
  FileLockId GetId() const;

  /** @brief The path this object locks. */
  std::string GetPath() const;

  /**
   * @brief Acquires the lock, blocking until it is available.
   * @return true if this object now holds the lock (also when it already did);
   *         false if the file could not be opened or locking failed.
   */
  bool Lock();

  /**
   * @brief Acquires the lock without blocking.
   * @return true if this object now holds the lock; false if another holder
   *         has it or the file could not be opened.
   */
  bool TryLock();

  /**
   * @brief Releases the lock.
   * @return true if the lock was held and is now released; false if it was not
   *         held or the platform reported an error.
   */
  bool Unlock();

  /** @brief Whether this object currently holds the lock. */
  bool IsLocked() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
