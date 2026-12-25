#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "dialog.h"
namespace nativeapi {
class Window;
enum class FileDialogMode {
  /** Select a single existing file. */
  OpenFile,
  /** Select one or more existing files. */
  OpenFiles,
  /** Choose a destination path to save a file. */
  SaveFile,
  /** Select a single directory. */
  SelectFolder,
  /** Select one or more directories. */
  SelectFolders
};
enum class FileDialogResult {
  /** No final outcome yet (initial state or picker in progress). */
  None,
  /** User accepted the picker and selected one or more items. */
  Accepted,
  /** User cancelled or dismissed the picker without selecting. */
  Cancelled,
  /** Picker failed due to an invalid request, I/O error, or interruption. */
  Failed,
  /** Picker was rejected because permission or user activation was denied. */
  PermissionDenied,
  /** Picker or requested mode is unsupported on the current host. */
  Unsupported
};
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
 * - Android: ✅ Storage Access Framework (ACTION_OPEN_DOCUMENT / ACTION_CREATE_DOCUMENT /
 *   ACTION_OPEN_DOCUMENT_TREE) via android_runtime V2 StartActivityForResult. Returns
 *   content:// URIs; use CopySelectedFileToPathAsync() / WriteSavedFileFromPathAsync()
 *   for streaming I/O without loading entire files into memory.
 * - iOS: ✅ UIDocumentPickerViewController presented from the active top view controller
 *   with security-scoped resource access managed automatically.
 * - OpenHarmony: ✅ Public DocumentViewPicker after host/context initialization;
 *   OpenAsync() works directly on the ArkTS UI thread without blocking. Results are
 *   authorized document URIs; use CopySelectedFileToPathAsync() / WriteSavedFileFromPathAsync()
 *   for 64 KB chunked streaming I/O via @ohos.file.fs. Programmatic Close is unavailable
 *   in the public SDK.
 * - WASI: ⚠️ Browser host attachment required - Plain WASI reports IsSupported() == false.
 *   When a browser file-picker host is attached via the opt-in WASI web adapter,
 *   IsSupported() returns true and OpenAsync() supports OpenFile and OpenFiles with
 *   extension filters via SetFileTypes(). Selected files are exposed by name, MIME type,
 *   and Base64 data (GetSelectedFileCount()/Name/MimeType/DataBase64) without fabricating
 *   local paths; GetPaths() stays empty. SaveFile and SelectFolder report Unsupported.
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
   * @brief Checks whether the given file dialog mode is supported on the current platform.
   *
   * Callers can use this to distinguish unsupported modes (for example,
   * multi-directory selection on platforms that cannot express it) from user
   * cancellation or runtime failures. Opening an unsupported mode fails
   * explicitly rather than silently degrading to single-selection.
   *
   * @param mode The dialog mode to query.
   * @return true if the mode is supported on the current platform; false otherwise.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported for all modes via NSOpenPanel / NSSavePanel.
   * - Windows: ✅ Fully supported for all modes (SelectFolders uses IFileOpenDialog with FOS_PICKFOLDERS | FOS_ALLOWMULTISELECT).
   * - Linux: ✅ Fully supported for all modes via GtkFileChooserNative (GTK 3) or GtkFileDialog (GTK 4).
   * - Android: ✅ Supported for OpenFile, OpenFiles, SaveFile, and SelectFolder via SAF (SelectFolders returns false).
   * - iOS: ✅ Fully supported for all modes via UIDocumentPickerViewController.
   * - OpenHarmony: ✅ Supported for all modes when DocumentViewPicker is available.
   * - WebAssembly: ⚠️ OpenFile and OpenFiles when a browser host is attached; false otherwise.
   */
  static bool IsModeSupported(FileDialogMode mode);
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
   * - Android: ⚠️ Stored and returned by GetPrompt(), but ignored by Android SAF pickers.
   * - iOS: ⚠️ Stored and returned by GetPrompt(), but ignored by UIDocumentPickerViewController.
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
   * - Android: ⚠️ Stored and returned by GetMessage(), but ignored by Android SAF pickers.
   * - iOS: ⚠️ Stored and returned by GetMessage(), but ignored by UIDocumentPickerViewController.
   * - OpenHarmony: ⚠️ Stored and returned by GetMessage(), but ignored by DocumentViewPicker.
   */
  bool SetMessage(const std::string& message);
  /** @see SetMessage */
  std::string GetMessage() const;
  /** Whether the picker allows creating new directories.
   * Defaults to true for SaveFile, SelectFolder, and SelectFolders; false for OpenFile and OpenFiles.
   * Rejects changes while open.
   *
   * @note Platform availability:
   * - macOS: ✅ Sets NSSavePanel/NSOpenPanel canCreateDirectories.
   * - Windows: ⚠️ Stored and returned by GetCanCreateDirectories(), but ignored; Windows Explorer pickers always allow folder creation.
   * - Linux: ⚠️ Sets gtk_file_chooser_set_create_folders on GTK 3 for SaveFile and SelectFolder; GTK 4 GtkFileDialog and portals manage folder creation natively.
   * - Android: ⚠️ Stored and returned by GetCanCreateDirectories(), but ignored; Android SAF manages folder creation natively.
   * - iOS: ⚠️ Stored and returned by GetCanCreateDirectories(), but ignored; iOS Files picker manages folder creation natively.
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
  /**
   * @brief Asynchronously opens the file picker without blocking the UI thread.
   *
   * Initiates the native picker asynchronously and invokes @p callback exactly once
   * with true when the user accepted a selection or false otherwise. Inspect
   * GetResult() inside @p callback to distinguish Accepted, Cancelled,
   * PermissionDenied, Unsupported, and Failed.
   *
   * @param callback Completion receiving true iff GetResult() == Accepted, or empty to ignore.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Non-blocking NSOpenPanel / NSSavePanel sheet or modeless completion handler.
   * - Windows: ✅ Fully supported - Asynchronous WinRT picker when WinUI3 is enabled, or COM picker dispatch.
   * - Linux: ✅ Fully supported - Non-blocking GtkFileDialog (GTK 4) or GtkFileChooserNative response signal (GTK 3).
   * - Android: ✅ Fully supported - Non-blocking SAF Intent via android_runtime V2 StartActivityForResult.
   * - iOS: ✅ Fully supported - Non-blocking UIDocumentPickerViewController on the top presenting view controller.
   * - OpenHarmony: ✅ Fully supported - Non-blocking UI-thread DocumentViewPicker via Promise/callback bridge.
   * - WebAssembly: ⚠️ Browser host attachment required - Supports OpenFile and OpenFiles.
   */
  void OpenAsync(std::function<void(bool)> callback);
  /** Request native cancellation. OpenHarmony returns false: the SDK exposes no
   * close operation; the user can still cancel in the system picker UI.
   */
  bool Close() override;
  /** None while Open is pending; final native result after Open returns. */
  FileDialogResult GetResult() const;
  /** Empty while pending or after cancellation/failure. OpenHarmony returns the
   * exact authorized document URIs from the system, for use with @ohos.file.fs;
   * do not strip their scheme or treat them as accessible POSIX paths.
   * Browser WASI hosts never fabricate local paths and leave GetPaths() empty;
   * use GetSelectedFileCount(), GetSelectedFileName(), GetSelectedFileMimeType(),
   * and GetSelectedFileDataBase64() instead.
   */
  std::vector<std::string> GetPaths() const;
  /**
   * @brief Returns the number of selected files available after acceptance.
   * @return 0 while pending, after cancellation/failure, or after ClearSelectedFiles().
   */
  size_t GetSelectedFileCount() const;
  /**
   * @brief Returns the display file name (not a local path) for a selected file.
   * @param index Zero-based index less than GetSelectedFileCount().
   * @return File name, or empty string if @p index is out of range.
   */
  std::string GetSelectedFileName(size_t index) const;
  /**
   * @brief Returns the MIME type reported by the host for a selected file.
   * @param index Zero-based index less than GetSelectedFileCount().
   * @return MIME type (e.g. "text/plain"), or empty string if unavailable or out of range.
   */
  std::string GetSelectedFileMimeType(size_t index) const;
  /**
   * @brief Returns the Base64-encoded contents of a selected file when buffered by the host.
   *
   * On browser WASI hosts, the buffer remains valid from the OpenAsync() callback until
   * ClearSelectedFiles(), the next Open()/OpenAsync() call, or FileDialog destruction.
   * Desktop and OpenHarmony callers should read directly from GetPaths().
   *
   * @param index Zero-based index less than GetSelectedFileCount().
   * @return Base64-encoded file bytes, or empty string if unavailable or out of range.
   */
  std::string GetSelectedFileDataBase64(size_t index) const;
  /**
   * @brief Returns the OS-reported byte size of the selected file at @p index.
   *
   * Queries file size metadata without loading file contents into memory.
   *
   * @param index Zero-based index less than GetSelectedFileCount().
   * @return Byte size of the selected file, or -1 if unknown, if the entry is a
   *         directory, or if @p index is out of range.
   */
  int64_t GetSelectedFileSize(size_t index) const;
  /**
   * @brief Streams a selected input file or virtual URI to a local writable path.
   *
   * Reads the selected file at @p index in 64 KB chunks on a worker thread and
   * writes it to @p destination_path without loading the entire file into memory.
   * Invokes @p callback on the main thread when main-thread dispatch is available.
   *
   * @param index Zero-based index less than GetSelectedFileCount().
   * @param destination_path Local writable destination file path.
   * @param callback Completion receiving true on success or false on failure.
   */
  void CopySelectedFileToPathAsync(size_t index,
                                   const std::string& destination_path,
                                   std::function<void(bool)> callback) const;
  /**
   * @brief Streams a local file into the user-selected save destination asynchronously.
   *
   * For FileDialogMode::SaveFile after acceptance, reads @p source_path in 64 KB
   * chunks on a worker thread and writes it to the selected destination path or
   * virtual URI, invoking @p callback on the main thread when available.
   *
   * @param source_path Local readable source file path.
   * @param callback Completion receiving true on success or false on failure.
   */
  void WriteSavedFileFromPathAsync(const std::string& source_path,
                                   std::function<void(bool)> callback) const;
  /**
   * @brief Releases any host-buffered selected file entries and resets selected file count to 0.
   */
  void ClearSelectedFiles();
  std::string GetLastError() const;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};
}  // namespace nativeapi
