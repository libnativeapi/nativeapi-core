#pragma once

#include <cstddef>
#include <memory>
#include <string>

namespace nativeapi {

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

/** Interacts with the operating system's file manager and default path handlers.
 *
 * @note Platform availability:
 * - macOS: ✅ NSWorkspace Finder reveal and file/folder launch.
 * - Windows: ✅ Shell32 Explorer selection and ShellExecuteW launch.
 * - Linux: ✅ freedesktop FileManager1 D-Bus reveal and GIO URI launch.
 * - Android: ❌ Not implemented in this native layer.
 * - iOS: ❌ Not implemented in this native layer.
 * - OpenHarmony: ❌ Not implemented in this native layer.
 * - WebAssembly: ❌ Not implemented in this native layer.
 */
class FileManager {
 public:
  static FileManager& GetInstance();

  /** Returns true if file manager operations are supported on this platform. */
  bool IsSupported() const;

  /** Reveals a file or directory in the platform file manager (Finder,
   * Explorer, or the desktop file manager), selecting the item when supported.
   */
  bool Reveal(const std::string& path) const;

  /** Opens a local file or directory with the system's default application. */
  bool OpenPath(const std::string& path) const;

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
   * - Android: ❌ Not applicable - Returns FileReadTextStatus::Unsupported; host supplies file contents.
   * - iOS: ❌ Not applicable - Returns FileReadTextStatus::Unsupported; host supplies file contents.
   * - OpenHarmony: ❌ Not applicable - Returns FileReadTextStatus::Unsupported; host supplies file contents.
   * - WebAssembly: ❌ Not applicable - Returns FileReadTextStatus::Unsupported.
   */
  FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                      size_t max_bytes = 1048576) const;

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
   * - Android: ❌ Not applicable - Returns empty string; host provides app storage paths.
   * - iOS: ❌ Not applicable - Returns empty string; host provides app container paths.
   * - OpenHarmony: ❌ Not applicable - Returns empty string; host provides context paths.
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
   * - Android: ❌ Not applicable - Returns empty string; host provides app storage paths.
   * - iOS: ❌ Not applicable - Returns empty string; host provides app container paths.
   * - OpenHarmony: ❌ Not applicable - Returns empty string; host provides context paths.
   * - WebAssembly: ❌ Not applicable - Returns empty string.
   */
  std::string GetUserStateDirectory() const;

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
    virtual FileReadTextResult ReadUtf8TextFile(const std::string& path,
                                                size_t max_bytes) const = 0;
    virtual std::string GetUserConfigDirectory() const = 0;
    virtual std::string GetUserStateDirectory() const = 0;
  };

 private:
  FileManager();
  ~FileManager();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
