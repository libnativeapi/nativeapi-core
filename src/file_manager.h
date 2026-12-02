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
  };

 private:
  FileManager();
  ~FileManager();

  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
