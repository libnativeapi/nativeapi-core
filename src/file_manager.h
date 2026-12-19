#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/id_allocator.h"

namespace nativeapi {

/** Identifier for an active directory watch registered with FileManager. */
typedef IdAllocator::IdType FileWatchId;

/** @brief Base class for file manager directory watch notifications. */
class FileWatchEvent : public Event {
 public:
  FileWatchEvent(FileWatchId watch_id, std::string path)
      : watch_id_(watch_id), path_(std::move(path)) {}

  /** @brief Gets the watch identifier returned by FileManager::WatchDirectory(). */
  FileWatchId GetWatchId() const { return watch_id_; }

  /** @brief Gets the watched directory path as registered with WatchDirectory(). */
  std::string GetPath() const { return path_; }

  std::string GetTypeName() const override { return "FileWatchEvent"; }

 private:
  FileWatchId watch_id_;
  std::string path_;
};

/**
 * @brief Emitted when a watched directory or its contents change.
 *
 * Bursts of filesystem mutations are coalesced into a coarse-grained
 * notification. Callers should re-read their target files after receiving this
 * event rather than assuming a 1:1 mapping with individual write syscalls.
 */
class FileWatchChangedEvent : public FileWatchEvent {
 public:
  FileWatchChangedEvent(FileWatchId watch_id, std::string path)
      : FileWatchEvent(watch_id, std::move(path)) {}

  std::string GetTypeName() const override { return "FileWatchChangedEvent"; }
};

/** Interacts with the operating system's file manager and default path handlers.
 *
 * @note Platform availability:
 * - macOS: ✅ NSWorkspace Finder reveal/launch and FSEvents directory watching.
 * - Windows: ✅ Shell32 Explorer selection/launch and ReadDirectoryChangesW directory watching.
 * - Linux: ✅ freedesktop FileManager1/GIO launch and inotify directory watching.
 * - Android: ❌ Not implemented in this native layer.
 * - iOS: ❌ Not implemented in this native layer.
 * - OpenHarmony: ❌ Not implemented in this native layer.
 * - WebAssembly: ❌ Not implemented in this native layer.
 */
class FileManager : public EventEmitter<FileWatchEvent> {
 public:
  static FileManager& GetInstance();

  /** Returns true if file manager operations are supported on this platform. */
  bool IsSupported() const;

  /**
   * @brief Checks whether directory change watching is supported on this platform.
   *
   * @return true on platforms that implement WatchDirectory(); false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - CoreServices FSEvents (path-based).
   * - Windows: ✅ Fully supported - Overlapped ReadDirectoryChangesW on nearest existing ancestor.
   * - Linux: ✅ Fully supported - inotify with automatic re-arming across atomic replacements.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   * - WebAssembly: ❌ Not applicable - Always returns false.
   */
  static bool IsDirectoryWatchingSupported();

  /** Reveals a file or directory in the platform file manager (Finder,
   * Explorer, or the desktop file manager), selecting the item when supported.
   */
  bool Reveal(const std::string& path) const;

  /** Opens a local file or directory with the system's default application. */
  bool OpenPath(const std::string& path) const;

  /**
   * @brief Starts watching a directory path for changes, surviving atomic replacements.
   *
   * Observes in-place file modifications, renames, atomic replacement of the
   * entire directory (for example, renaming a staged directory over the watched
   * path or swapping a symlink), and deletion followed by recreation. The path
   * does not need to exist when WatchDirectory() is called: the watcher observes
   * the nearest existing ancestor until the target path appears.
   *
   * Rapid bursts of filesystem changes are coalesced over a short window
   * (~50 ms) and delivered as FileWatchChangedEvent on a background watcher
   * thread/queue. UI consumers should marshal updates to the UI thread if
   * needed.
   *
   * @param path Local filesystem path of the directory to observe.
   * @return A non-zero FileWatchId on success, or 0 (IdAllocator::kInvalidId)
   *         if the path is invalid or watching is unavailable.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Path-based FSEvents stream on the nearest existing ancestor.
   * - Windows: ✅ Fully supported - Overlapped ReadDirectoryChangesW on the nearest existing ancestor without locking the target directory.
   * - Linux: ✅ Fully supported - inotify on target and parent/ancestor with automatic re-arming on replacement or recreation.
   * - Android: ❌ Not applicable - Returns 0.
   * - iOS: ❌ Not applicable - Returns 0.
   * - OpenHarmony: ❌ Not applicable - Returns 0.
   * - WebAssembly: ❌ Not applicable - Returns 0.
   */
  FileWatchId WatchDirectory(const std::string& path);

  /**
   * @brief Stops an active directory watch and releases all underlying OS handles.
   *
   * Synchronizes with the watcher thread/queue before returning (unless called
   * re-entrantly from inside the watch callback itself), guaranteeing that no
   * further FileWatchChangedEvent notifications for watch_id are delivered
   * after this call returns.
   *
   * @param watch_id Identifier returned by WatchDirectory().
   * @return true if the watch was active and stopped; false if watch_id was not active.
   *
   * @see WatchDirectory() for platform availability.
   */
  bool UnwatchDirectory(FileWatchId watch_id);

  /**
   * @brief Checks whether a directory watch identifier is currently active.
   *
   * @param watch_id Identifier returned by WatchDirectory().
   * @return true if watch_id is currently active; false otherwise.
   *
   * @see WatchDirectory() for platform availability.
   */
  bool IsWatchingDirectory(FileWatchId watch_id) const;

  FileManager(const FileManager&) = delete;
  FileManager& operator=(const FileManager&) = delete;
  FileManager(FileManager&&) = delete;
  FileManager& operator=(FileManager&&) = delete;

  class Impl {
   public:
    virtual ~Impl() = default;

    virtual bool IsSupported() const = 0;
    virtual bool Reveal(const std::string& path) const = 0;
    virtual bool OpenPath(const std::string& path) const = 0;
    virtual bool StartDirectoryWatch(
        FileWatchId watch_id,
        const std::string& path,
        std::function<void(FileWatchId, const std::string&)> on_changed) = 0;
    virtual bool StopDirectoryWatch(FileWatchId watch_id) = 0;
    virtual bool IsWatchingDirectory(FileWatchId watch_id) const = 0;
  };

 private:
  FileManager();
  ~FileManager() override;

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
