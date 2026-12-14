#pragma once
#include <memory>
#include <string>
#include <vector>
#include "dialog.h"
namespace nativeapi {
class Window;
enum class FileDialogMode { OpenFile, OpenFiles, SaveFile, SelectFolder };
enum class FileDialogResult { None, Accepted, Cancelled, Failed };
/** System file picker. Open blocks until the native picker is dismissed.
 * macOS, Windows, and Linux require the UI thread and pump their native message loop.
 * OpenHarmony requires a worker while the ArkTS UI thread keeps processing events.
 *
 * @note Platform availability:
 * - macOS: ✅ NSOpenPanel / NSSavePanel; attaches as a window sheet when a parent
 *   window is set, and runs application-modal otherwise. Both sandboxed (Powerbox)
 *   and non-sandboxed apps receive access to user-selected paths.
 * - Windows: ✅ WinRT picker with WinUI3 enabled, IFileDialog otherwise.
 * - Linux: ✅ GtkFileChooserNative (GTK 3, portal when selected) or GtkFileDialog
 *   (GTK 4), local files only.
 * - Android: ❌ Not implemented.
 * - iOS: ❌ Not implemented.
 * - OpenHarmony: ✅ Public DocumentViewPicker after host/context initialization;
 *   attached visible parent required, current window used when unset. Results are
 *   authorized document URIs; programmatic Close is unavailable in the public SDK.
 */
class FileDialog : public Dialog {
 public:
  explicit FileDialog(FileDialogMode mode);
  ~FileDialog() override;
  FileDialog(const FileDialog&) = delete;
  FileDialog& operator=(const FileDialog&) = delete;
  FileDialog(FileDialog&&) = delete;
  FileDialog& operator=(FileDialog&&) = delete;
  static bool IsSupported();
  /**
   * @brief Sets the parent window, or clears it with nullptr.
   * @return false if the picker is already open.
   *
   * On macOS, Open requires a visible, non-minimized parent without another
   * sheet. Only a parentless picker runs application-modal. Sandboxed hosts
   * need the user-selected file read-only or read-write entitlement matching
   * the intended access. Paths do not grant access across app launches.
   */
  bool SetParentWindow(std::shared_ptr<Window> window);
  /** Extensions such as .txt or .png; * allowed for Open, not Save.
   * On macOS 11+, extensions map to UniformTypeIdentifiers (UTType) allowedContentTypes.
   * OpenHarmony cannot represent a literal comma within one extension; Open
   * fails explicitly for that configuration.
   */
  bool SetFileTypes(const std::vector<std::string>& extensions);
  bool SetSuggestedFileName(const std::string& name);
  /** Custom label for the confirm button; empty restores the platform default.
   * Rejects changes while open or strings containing NUL or line breaks.
   *
   * @note Platform availability:
   * - macOS: ✅ Sets NSSavePanel/NSOpenPanel prompt.
   * - Windows: ✅ Sets IFileDialog OK button label or WinRT CommitButtonText.
   * - Linux: ✅ Sets GtkFileChooserNative / GtkFileDialog accept label.
   * - Android: ❌ Not implemented.
   * - iOS: ❌ Not implemented.
   * - OpenHarmony: ⚠️ Stored and returned by GetPrompt(), but ignored by DocumentViewPicker.
   */
  bool SetPrompt(const std::string& prompt);
  /** @see SetPrompt */
  std::string GetPrompt() const;
  /** Informative message shown inside the picker panel; empty omits it.
   * Rejects changes while open or strings containing NUL.
   *
   * @note Platform availability:
   * - macOS: ✅ Sets NSSavePanel/NSOpenPanel message.
   * - Windows: ⚠️ Stored and returned by GetMessage(), but ignored; native pickers have no message field.
   * - Linux: ⚠️ Stored and returned by GetMessage(), but ignored; GTK file choosers have no message field.
   * - Android: ❌ Not implemented.
   * - iOS: ❌ Not implemented.
   * - OpenHarmony: ⚠️ Stored and returned by GetMessage(), but ignored by DocumentViewPicker.
   */
  bool SetMessage(const std::string& message);
  /** @see SetMessage */
  std::string GetMessage() const;
  /** Whether the picker allows creating new directories.
   * Defaults to true for SaveFile and SelectFolder, false for OpenFile and OpenFiles.
   * Rejects changes while open.
   *
   * @note Platform availability:
   * - macOS: ✅ Sets NSSavePanel/NSOpenPanel canCreateDirectories.
   * - Windows: ⚠️ Stored and returned by GetCanCreateDirectories(), but ignored; Windows Explorer pickers always allow folder creation.
   * - Linux: ⚠️ Sets gtk_file_chooser_set_create_folders on GTK 3 for SaveFile and SelectFolder; GTK 4 GtkFileDialog and portals manage folder creation natively.
   * - Android: ❌ Not implemented.
   * - iOS: ❌ Not implemented.
   * - OpenHarmony: ⚠️ Stored and returned by GetCanCreateDirectories(), but ignored by DocumentViewPicker.
   */
  bool SetCanCreateDirectories(bool can_create_directories);
  /** @see SetCanCreateDirectories */
  bool GetCanCreateDirectories() const;
  DialogModality GetModality() const override;
  /** Pickers are window-modal. None/Application are rejected by Open. */
  void SetModality(DialogModality modality) override;
  /** True on acceptance or cancellation; false on failure. Inspect GetResult().
   * WinRT SaveFile may create an empty selected file as part of the system picker.
   * OpenHarmony SaveFile uses the SDK default that pre-creates an empty selected document.
   */
  bool Open() override;
  /** Request native cancellation. OpenHarmony returns false: the SDK exposes no
   * close operation; the user can still cancel in the system picker UI.
   */
  bool Close() override;
  /** None while Open is pending; final native result after Open returns. */
  FileDialogResult GetResult() const;
  /** Empty while pending or after cancellation/failure. OpenHarmony returns the
   * exact authorized document URIs from the system, for use with @ohos.file.fs;
   * do not strip their scheme or treat them as accessible POSIX paths.
   */
  std::vector<std::string> GetPaths() const;
  std::string GetLastError() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};
}  // namespace nativeapi
