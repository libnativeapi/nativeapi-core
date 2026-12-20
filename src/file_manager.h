#pragma once

#include <memory>
#include <string>

namespace nativeapi {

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
    virtual std::string GetUserConfigDirectory() const = 0;
    virtual std::string GetUserStateDirectory() const = 0;
  };

 private:
  FileManager();
  ~FileManager();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
