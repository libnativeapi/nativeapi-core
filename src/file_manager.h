#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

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

/** Classification of a filesystem path returned by FileManager::GetPathKind(). */
enum class FilePathKind {
  /** Path is invalid, missing, inaccessible, unsupported, or not a regular file or directory. */
  Unknown = 0,
  /** Path resolves to a regular file. */
  File,
  /** Path resolves to a directory. */
  Directory
};

/** Status code returned by FileManager::ReadUtf8TextFile(). */
enum class FileReadTextStatus {
  /** File was read successfully and contains valid UTF-8 (including empty files). */
  Ok,
  /** The requested path was empty or contained invalid NUL characters. */
  InvalidPath,
  /** The file does not exist. */
  NotFound,
  /** Access to the file was denied by the operating system. */
  PermissionDenied,
  /** The file exceeds the configured maximum byte size. */
  TooLarge,
  /** The file contents are not valid UTF-8. */
  InvalidUtf8,
  /** The target path is not a regular readable file (for example, a directory). */
  NotAFile,
  /** Reading failed due to another operating system I/O error. */
  IoError,
  /** Reading files through FileManager is not supported on this platform. */
  Unsupported
};

/** Result of reading a small UTF-8 text file via FileManager::ReadUtf8TextFile(). */
struct FileReadTextResult {
  /** Outcome of the read operation. */
  FileReadTextStatus status = FileReadTextStatus::Ok;
  /** UTF-8 file contents when status is Ok; empty otherwise. */
  std::string content;
};

/**
 * @brief A snapshot of filesystem space in bytes.
 *
 * Reserved blocks may make available_bytes smaller than total_bytes minus
 * used_bytes. Volumes can share a storage pool, so do not sum their sizes.
 */
struct DiskSpace {
  /** False if the query failed or is unsupported. All counts are then zero. */
  bool success = false;
  /** Capacity reported by the filesystem, subject to user quotas on Windows. */
  uint64_t total_bytes = 0;
  /** Allocated bytes, excluding free blocks reserved by the filesystem. */
  uint64_t used_bytes = 0;
  /** Free bytes available to the caller. This does not imply write permission. */
  uint64_t available_bytes = 0;
};

/** Result of importing a file or virtual URI into the app cache directory. */
struct FileImportResult {
  /** Outcome of the import operation. */
  FileReadTextStatus status = FileReadTextStatus::Ok;
  /** Local readable file path inside the cache directory when status is Ok; empty otherwise. */
  std::string local_path;
  /** Display file name reported by the OS or derived from the source path or URI. */
  std::string display_name;
  /** MIME type reported by the OS or inferred from the file extension, if available. */
  std::string mime_type;
  /** Byte size of the imported file, or -1 if unknown or failed. */
  int64_t byte_size = -1;
};

/** Interacts with the operating system's file manager, sandbox directories, and streaming URI I/O.
 *
 * @note Platform availability:
 * - macOS: ✅ NSWorkspace Finder reveal/launch, FSEvents watching, standard directories, UTF-8 text read, streaming URI copy, and disk space queries.
 * - Windows: ✅ Shell32 Explorer reveal/launch, ReadDirectoryChangesW watching, KnownFolders directories, UTF-8 text read, streaming URI copy, and disk space queries.
 * - Linux: ✅ freedesktop FileManager1/GIO launch, inotify watching, XDG directories, UTF-8 text read, streaming URI copy, and disk space queries.
 * - Android: ✅ Standard sandbox directories, local UTF-8 text read, disk space queries, and ContentResolver streaming URI import/export (Reveal/OpenPath/WatchDirectory unsupported).
 * - iOS: ✅ Standard sandbox directories, local UTF-8 text read, disk space queries, and security-scoped NSFileCoordinator streaming URI import/export (Reveal/OpenPath/WatchDirectory unsupported).
 * - OpenHarmony: ✅ Standard sandbox directories, local UTF-8 text read, disk space queries, and @ohos.file.fs streaming URI import/export (Reveal/OpenPath/WatchDirectory unsupported).
 * - WebAssembly: ❌ Not implemented in this native layer.
 */
class FileManager : public EventEmitter<FileWatchEvent> {
 public:
  static FileManager& GetInstance();

  /** Checks for desktop file manager operations. See IsDiskSpaceSupported() for storage. */
  bool IsSupported() const;

  /**
   * @brief Classifies a local filesystem path as a regular file or directory, following symlinks.
   *
   * Inspects filesystem metadata without reading file contents. Returns
   * FilePathKind::Unknown for empty paths, paths with interior NUL bytes or
   * invalid UTF-8, missing or inaccessible paths, special files (such as
   * FIFOs, sockets, or device nodes), and unsupported platforms.
   *
   * @param path Local UTF-8 filesystem path to inspect.
   * @return FilePathKind::File for a regular file, FilePathKind::Directory
   *         for a directory, or FilePathKind::Unknown otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - POSIX stat() metadata query following symlinks.
   * - Windows: ✅ Fully supported - Win32 UTF-16 metadata query following symlinks and reparse points.
   * - Linux: ✅ Fully supported - POSIX stat() metadata query following symlinks.
   * - Android: ✅ Fully supported - POSIX stat() metadata query on app-accessible local paths.
   * - iOS: ✅ Fully supported - POSIX stat() metadata query on app-accessible local paths.
   * - OpenHarmony: ✅ Fully supported - POSIX stat() metadata query on app-accessible local paths.
   * - WebAssembly: ❌ Not applicable - Returns FilePathKind::Unknown.
   */
  FilePathKind GetPathKind(const std::string& path) const;

  /**
   * @brief Checks whether filesystem space queries are implemented.
   * @return False on WebAssembly. Individual paths may still be inaccessible.
   */
  static bool IsDiskSpaceSupported();

  /**
   * @brief Lists local disk mount paths visible to this process.
   * @return Unique absolute paths, or an empty list if none are accessible.
   *
   * Pass each path to GetDiskSpaceForPath() for current usage. A volume may
   * have multiple mount paths and can disappear between calls.
   *
   * @note Platform availability:
   * - macOS: ✅ Local mounted volumes, including separate APFS data volumes.
   * - Windows: ✅ Fixed and removable volumes with drive letters or mounted folders.
   * - Linux: ✅ Local disk mounts in the process mount namespace.
   * - Android: ⚠️ Visible disk and shared storage mounts, subject to sandbox restrictions.
   * - iOS: ⚠️ Only local mounts accessible from the sandbox.
   * - OpenHarmony: ⚠️ Only mounts visible in the process mount table.
   * - WebAssembly: ❌ Returns an empty list.
   */
  std::vector<std::string> GetDiskMountPoints() const;

  /**
   * @brief Queries the filesystem containing an existing directory, following links.
   * @param path Absolute or relative UTF-8 directory path.
   * @return A fresh snapshot, with success false for an invalid or inaccessible
   *         directory, an unsupported platform or a failed query.
   *
   * This synchronous query works independently of mount enumeration. Use the
   * intended write directory to account for nested mounts and shared storage.
   *
   * @note Platform availability:
   * - macOS: ✅ Reports filesystem space including shared APFS capacity.
   * - Windows: ✅ Reports capacity and available space for the calling user.
   * - Linux: ✅ Excludes reserved blocks from available space.
   * - Android: ✅ Accessible directories, including app-specific external storage.
   * - iOS: ✅ Accessible directories in the app sandbox.
   * - OpenHarmony: ✅ Accessible directories in the app sandbox.
   * - WebAssembly: ❌ Returns a failed snapshot.
   */
  DiskSpace GetDiskSpaceForPath(const std::string& path) const;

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
   * @brief Moves an existing local file or directory to the operating system trash / recycle bin.
   *
   * Rejects empty paths, non-absolute paths, embedded NUL bytes, invalid UTF-8,
   * filesystem roots, trailing "." or ".." components, and Windows UNC,
   * device-namespace, alternate data stream, dot/space-normalized alias, or
   * non-recyclable volume paths. Never falls back to permanent deletion.
   *
   * @param path Absolute local UTF-8 filesystem path to move to trash.
   * @return true if the item was moved to trash; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSFileManager trashItemAtURL.
   * - Windows: ✅ Fully supported - IFileOperation with FOFX_RECYCLEONDELETE and FOFX_EARLYFAILURE (recycle-only, silent).
   * - Linux: ✅ Fully supported - GIO g_file_trash.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   * - WebAssembly: ❌ Not applicable - Always returns false.
   */
  bool MoveToTrash(const std::string& path) const;

  /**
   * @brief Opens a local file or directory with a specific application executable or bundle.
   *
   * Passes @p path as a single literal argument without shell or command-string
   * interpolation. Rejects empty paths, non-absolute paths, embedded NUL bytes,
   * invalid UTF-8, filesystem roots / trailing "." or ".." for @p application_path,
   * and Windows UNC or device-namespace paths.
   *
   * Returning true indicates that the launch request was validated and accepted
   * for submission by the operating system, not that the application has
   * finished opening the target path.
   *
   * @param path Absolute local UTF-8 filesystem path to open.
   * @param application_path Absolute local UTF-8 path to the application bundle (macOS)
   *                         or executable (Windows .exe, Linux executable).
   * @return true if the launch request was accepted/submitted; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - NSWorkspace explicit application bundle launch (asynchronous submission).
   * - Windows: ✅ Fully supported - CreateProcessW with safely quoted literal .exe and path.
   * - Linux: ✅ Fully supported - GLib g_spawn_async with explicit argv.
   * - Android: ❌ Not applicable - Always returns false.
   * - iOS: ❌ Not applicable - Always returns false.
   * - OpenHarmony: ❌ Not applicable - Always returns false.
   * - WebAssembly: ❌ Not applicable - Always returns false.
   */
  bool OpenPathWithApplication(const std::string& path,
                               const std::string& application_path) const;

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

  /**
   * @brief Reads a small local UTF-8 text file synchronously with a strict size limit.
   *
   * Intended for small configuration and theme text files (parsing such as TOML
   * or JSON remains the caller's responsibility). The read executes
   * synchronously on the calling thread and does not require the UI thread;
   * callers on a UI thread should dispatch to a background thread if the path
   * may reside on slow or network storage.
   *
   * Empty files succeed with FileReadTextStatus::Ok and an empty content
   * string, distinct from NotFound, PermissionDenied, TooLarge, and
   * InvalidUtf8. Strict RFC 3629 UTF-8 validation is enforced.
   *
   * @param path Local filesystem path to read.
   * @param max_bytes Maximum file size in bytes. Passing 0 uses the default
   *                  limit of 1 MiB (1,048,576 bytes). Values above 16 MiB
   *                  (16,777,216 bytes) are clamped to 16 MiB.
   * @return A FileReadTextResult containing the status and, on Ok, the UTF-8 text.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Bounded POSIX file read with strict UTF-8 validation.
   * - Windows: ✅ Fully supported - Bounded Win32 CreateFileW/ReadFile with strict UTF-8 validation.
   * - Linux: ✅ Fully supported - Bounded POSIX file read with strict UTF-8 validation.
   * - Android: ✅ Fully supported - Bounded POSIX file read on app-accessible local sandbox paths.
   * - iOS: ✅ Fully supported - Bounded POSIX file read on app-accessible local sandbox paths.
   * - OpenHarmony: ✅ Fully supported - Bounded POSIX file read on app-accessible local sandbox paths.
   * - WebAssembly: ❌ Not applicable - Returns FileReadTextStatus::Unsupported.
   */
  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes = 1048576) const;

  /**
   * @brief Atomically writes a UTF-8 text file with private owner-only permissions.
   *
   * Validates that @p path is non-empty, contains no embedded NUL bytes, and is
   * valid UTF-8, and that @p text contains no embedded NUL bytes and is valid
   * UTF-8 (empty @p text is permitted).
   *
   * Precondition: the parent directory of @p path must already exist, be
   * writable by the caller, and be a private, trusted directory (not a
   * world-writable shared directory where other local users can race symlinks
   * or directory replacements). Missing parent directories are never created.
   *
   * Success guarantees: when this method returns true, the full @p text has
   * been written to a freshly created exclusive temporary file in the same
   * directory with verified private owner-only permissions (mode 0600 on POSIX;
   * a protected owner-only DACL on Windows), its contents have been flushed to
   * storage (fsync / FlushFileBuffers), and it has been atomically installed at
   * @p path. Parent directory durability is best effort. On failure, returns
   * false, attempts to clean up any created temporary file, and leaves any
   * pre-existing file at @p path intact. No insecure fallback is ever used.
   *
   * @param path Local UTF-8 filesystem path of the target file.
   * @param text Valid UTF-8 text content without embedded NUL bytes.
   * @return true if the file contents were flushed and atomically installed; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Exclusive 0600 temp file, fsync, and atomic rename.
   * - Windows: ✅ Fully supported - Exclusive owner-only DACL temp file, FlushFileBuffers, and atomic MoveFileExW replace.
   * - Linux: ✅ Fully supported - Exclusive 0600 temp file, fsync, and atomic rename.
   * - Android: ✅ Fully supported - Exclusive 0600 temp file, fsync, and atomic rename on app-accessible sandbox paths.
   * - iOS: ✅ Fully supported - Exclusive 0600 temp file, fsync, and atomic rename on app-accessible sandbox paths.
   * - OpenHarmony: ✅ Fully supported - Exclusive 0600 temp file, fsync, and atomic rename on app-accessible sandbox paths.
   * - WebAssembly: ❌ Not applicable - Always returns false.
   */
  bool WritePrivateUtf8TextFileAtomically(const std::string& path,
                                          const std::string& text) const;

  /**
   * @brief Returns the user-level configuration root directory without creating it.
   *
   * This returns the shared user configuration root rather than an
   * application-specific subdirectory; callers that need app-scoped storage
   * should append their own directory name. The query never creates directories
   * on disk.
   *
   * @return The absolute path to the user configuration root directory, or an
   *         empty string if unavailable on this platform or in the current
   *         environment.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns NSApplicationSupportDirectory (typically ~/Library/Application Support).
   * - Windows: ✅ Fully supported - Returns FOLDERID_RoamingAppData (%APPDATA%) via SHGetKnownFolderPath with KF_FLAG_DONT_VERIFY.
   * - Linux: ✅ Fully supported - Returns $XDG_CONFIG_HOME when set to an absolute path, otherwise $HOME/.config.
   * - Android: ✅ Fully supported - Returns Context.getFilesDir() from the initialized ApplicationContext.
   * - iOS: ✅ Fully supported - Returns NSApplicationSupportDirectory inside the app container.
   * - OpenHarmony: ✅ Fully supported - Returns context.preferencesDir (falling back to context.filesDir) from the attached AbilityContext.
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetUserConfigDirectory() const;

  /**
   * @brief Returns the user-level persistent state root directory without creating it.
   *
   * State data holds persistent runtime state that is distinct from
   * user-authored configuration and disposable caches (for example, active
   * theme symlinks or session history). This returns the user-level root rather
   * than an application-specific subdirectory, and never creates directories on
   * disk.
   *
   * @return The absolute path to the user state root directory, or an empty
   *         string if unavailable on this platform or in the current
   *         environment.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns NSApplicationSupportDirectory (typically ~/Library/Application Support).
   * - Windows: ✅ Fully supported - Returns FOLDERID_LocalAppData (%LOCALAPPDATA%) via SHGetKnownFolderPath with KF_FLAG_DONT_VERIFY.
   * - Linux: ✅ Fully supported - Returns $XDG_STATE_HOME when set to an absolute path, otherwise $HOME/.local/state.
   * - Android: ✅ Fully supported - Returns Context.getNoBackupFilesDir() (falling back to getFilesDir()).
   * - iOS: ✅ Fully supported - Returns NSApplicationSupportDirectory inside the app container.
   * - OpenHarmony: ✅ Fully supported - Returns context.filesDir from the attached AbilityContext.
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetUserStateDirectory() const;

  /**
   * @brief Returns the user or app-sandbox documents directory without creating it.
   *
   * @return Absolute path to the documents directory, or an empty string if
   *         unavailable on this platform or in the current environment.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns NSDocumentDirectory (typically ~/Documents).
   * - Windows: ✅ Fully supported - Returns FOLDERID_Documents via SHGetKnownFolderPath with KF_FLAG_DONT_VERIFY.
   * - Linux: ✅ Fully supported - Returns $XDG_DOCUMENTS_DIR, GLib G_USER_DIRECTORY_DOCUMENTS, or $HOME/Documents.
   * - Android: ✅ Fully supported - Returns Context.getFilesDir() from the initialized ApplicationContext.
   * - iOS: ✅ Fully supported - Returns NSDocumentDirectory inside the app container.
   * - OpenHarmony: ✅ Fully supported - Returns context.filesDir from the attached AbilityContext.
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetDocumentsDirectory() const;

  /**
   * @brief Returns the user or app-sandbox cache directory without creating it.
   *
   * @return Absolute path to the cache directory, or an empty string if
   *         unavailable on this platform or in the current environment.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns NSCachesDirectory (typically ~/Library/Caches).
   * - Windows: ✅ Fully supported - Returns FOLDERID_LocalAppData via SHGetKnownFolderPath with KF_FLAG_DONT_VERIFY.
   * - Linux: ✅ Fully supported - Returns $XDG_CACHE_HOME when set to an absolute path, otherwise $HOME/.cache.
   * - Android: ✅ Fully supported - Returns Context.getCacheDir() from the initialized ApplicationContext.
   * - iOS: ✅ Fully supported - Returns NSCachesDirectory inside the app container.
   * - OpenHarmony: ✅ Fully supported - Returns context.cacheDir from the attached AbilityContext.
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetCacheDirectory() const;

  /**
   * @brief Returns the system or app-sandbox temporary directory without creating it.
   *
   * @return Absolute path to the temporary directory, or an empty string if
   *         unavailable on this platform or in the current environment.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Returns NSTemporaryDirectory().
   * - Windows: ✅ Fully supported - Returns GetTempPathW().
   * - Linux: ✅ Fully supported - Returns $TMPDIR when set to an absolute path, otherwise GLib g_get_tmp_dir() / "/tmp".
   * - Android: ✅ Fully supported - Returns java.io.tmpdir or Context.getCacheDir().
   * - iOS: ✅ Fully supported - Returns NSTemporaryDirectory() inside the app container.
   * - OpenHarmony: ✅ Fully supported - Returns context.tempDir (falling back to context.cacheDir).
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetTempDirectory() const;

  /**
   * @brief Asynchronously streams a file path or virtual URI into a local cache file.
   *
   * Reads @p uri in 64 KB chunks on a worker thread and writes a local copy
   * inside GetCacheDirectory() without loading the entire file into memory.
   * Invokes @p callback on the main thread when main-thread dispatch is available.
   *
   * @param uri Local file path, file:// URL, Android SAF content:// URI,
   *            OpenHarmony document URI, or iOS security-scoped file URL.
   * @param callback Completion receiving a FileImportResult describing the outcome.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - 64 KB chunked POSIX stream copy into cache directory.
   * - Windows: ✅ Fully supported - 64 KB chunked Win32 stream copy into cache directory.
   * - Linux: ✅ Fully supported - 64 KB chunked POSIX stream copy into cache directory.
   * - Android: ✅ Fully supported - ContentResolver 64 KB chunked stream copy for content:// URIs or POSIX copy for local paths.
   * - iOS: ✅ Fully supported - Security-scoped NSFileCoordinator 64 KB chunked stream copy into app Caches.
   * - OpenHarmony: ✅ Fully supported - @ohos.file.fs descriptor 64 KB chunked stream copy into app cacheDir.
   * - WebAssembly: ❌ Not applicable - Invokes callback with FileReadTextStatus::Unsupported.
   */
  void ImportUriToCacheAsync(const std::string& uri,
                             std::function<void(const FileImportResult&)> callback) const;

  /**
   * @brief Asynchronously streams a local source file to a destination path or virtual URI.
   *
   * Reads @p source_path in 64 KB chunks on a worker thread and writes it to
   * @p destination_uri without loading the entire file into memory. Invokes
   * @p callback on the main thread when main-thread dispatch is available.
   *
   * @param source_path Local readable file path.
   * @param destination_uri Local file path, file:// URL, Android SAF content:// URI,
   *                        or OpenHarmony document URI.
   * @param callback Completion receiving true on success or false on failure.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - 64 KB chunked POSIX stream copy.
   * - Windows: ✅ Fully supported - 64 KB chunked Win32 stream copy.
   * - Linux: ✅ Fully supported - 64 KB chunked POSIX stream copy.
   * - Android: ✅ Fully supported - ContentResolver OutputStream 64 KB chunked copy for content:// URIs or POSIX copy for local paths.
   * - iOS: ✅ Fully supported - Security-scoped NSFileCoordinator 64 KB chunked stream copy.
   * - OpenHarmony: ✅ Fully supported - @ohos.file.fs descriptor 64 KB chunked stream copy.
   * - WebAssembly: ❌ Not applicable - Invokes callback with false.
   */
  void ExportFileToUriAsync(const std::string& source_path,
                            const std::string& destination_uri,
                            std::function<void(bool)> callback) const;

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
    virtual bool MoveToTrash(const std::string& path) const {
      (void)path;
      return false;
    }
    virtual bool OpenPathWithApplication(const std::string& path,
                                         const std::string& application_path) const {
      (void)path;
      (void)application_path;
      return false;
    }
    virtual bool StartDirectoryWatch(
        FileWatchId watch_id,
        const std::string& path,
        std::function<void(FileWatchId, const std::string&)> on_changed) = 0;
    virtual bool StopDirectoryWatch(FileWatchId watch_id) = 0;
    virtual bool IsWatchingDirectory(FileWatchId watch_id) const = 0;
    virtual FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                                size_t max_bytes) const = 0;
    virtual std::string GetUserConfigDirectory() const = 0;
    virtual std::string GetUserStateDirectory() const = 0;
    virtual std::string GetDocumentsDirectory() const = 0;
    virtual std::string GetCacheDirectory() const = 0;
    virtual std::string GetTempDirectory() const = 0;
    virtual void ImportUriToCacheAsync(
        const std::string& uri,
        std::function<void(const FileImportResult&)> callback) const = 0;
    virtual void ExportFileToUriAsync(const std::string& source_path,
                                      const std::string& destination_uri,
                                      std::function<void(bool)> callback) const = 0;
  };

 private:
  FileManager();
  ~FileManager() override;

  std::vector<std::string> EnumerateDiskMountPoints() const;
  DiskSpace QueryDiskSpace(const std::string& path) const;
  FilePathKind QueryPathKind(const std::string& path) const;
  bool WritePrivateFileAtomically(const std::string& path, const std::string& text) const;

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
