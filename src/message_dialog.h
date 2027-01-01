#pragma once

#include <functional>
#include <memory>
#include <string>
#include "dialog.h"

namespace nativeapi {

class Window;

/** Result of the most recently dismissed extended dialog. None while open. */
enum class MessageDialogResult { None, Primary, Secondary, Close };

/**
 * @class MessageDialog
 * @brief Dialog for displaying messages and simple prompts.
 *
 * MessageDialog is used to display information, warnings, errors, or
 * questions to the user. It can be shown modally or non-modally.
 *
 * This class inherits from Dialog and provides message-specific
 * functionality such as message text.
 *
 * @note This class uses the PIMPL idiom to hide platform-specific
 * implementation details.
 *
 * @example
 * ```cpp
 * // Simple message dialog
 * auto dialog = std::make_shared<MessageDialog>(
 *     "Update Available",
 *     "A new version is available. Would you like to update?");
 * dialog->SetModality(DialogModality::Application);
 * dialog->Open();
 * ```
 */
class MessageDialog : public Dialog {
 public:
  /**
   * @brief Create a message dialog with title and message.
   *
   * @param title Dialog title
   * @param message Dialog message
   *
   * @example
   * ```cpp
   * auto dialog = std::make_shared<MessageDialog>(
   *     "Update Available",
   *     "A new version is available. Would you like to update?");
   * dialog->SetModality(DialogModality::Application);
   * dialog->Open();
   * ```
   */
  MessageDialog(const std::string& title, const std::string& message);

  MessageDialog(const MessageDialog&) = delete;
  MessageDialog& operator=(const MessageDialog&) = delete;
  MessageDialog(MessageDialog&&) = delete;
  MessageDialog& operator=(MessageDialog&&) = delete;

  /**
   * @brief Whether the native backend supports the extended dialog controls.
   * @note Platform availability:
   * - macOS: ✅ Supported (NSAlert; non-blocking sheet when parent window is set).
   * - Windows: ✅ Supported (Win32 TaskDialogIndirect and WinUI3 backends).
   * - Linux: ✅ Supported (GTK 3 GtkMessageDialog and GTK 4 GtkAlertDialog).
   * - Android: ✅ Supported (AlertDialog.Builder with title, message, 3 buttons, input, checkbox, and progress bar).
   * - iOS: ✅ Supported (UIAlertController with title, message, 3 buttons, and text input; checkbox/progress recorded only).
   * - OpenHarmony: ✅ Native ArkUI controls after UI host initialization (API 23+), with promptAction.showDialog fallback for OpenAsync().
   * - WASI: ⚠️ Opt-in browser host (`message-dialog-host.js` via `<dialog>` or `confirm`/`alert`); plain WASI commands report unsupported.
   */
  static bool IsExtendedSupported();
  /** Empty labels hide buttons. At least one label must be nonempty. Configure before Open. */
  bool SetButtons(const std::string& primary, const std::string& secondary,
                  const std::string& close);
  bool SetDefaultButton(MessageDialogResult button);
  /** Retains the parent until replaced. Set before opening, on the UI thread. */
  bool SetParentWindow(std::shared_ptr<Window> window);
  MessageDialogResult GetResult() const;
  /** True until the close animation finishes. Extended backend only. */
  bool IsOpen() const;
  bool SetInputEnabled(bool enabled);
  bool SetInputText(const std::string& text);
  std::string GetInputText() const;
  /** Empty label hides the checkbox. Values persist after dismissal. */
  bool SetCheckbox(const std::string& label, bool checked);
  bool IsCheckboxChecked() const;
  /** -2 hides progress, -1 is indeterminate, [0,1] is determinate. Supports live updates. */
  bool SetProgress(double value);

  /**
   * @brief Destructor.
   */
  virtual ~MessageDialog();

  /**
   * @brief Set the dialog title.
   *
   * @param title The dialog title
   */
  void SetTitle(const std::string& title);

  /**
   * @brief Get the dialog title.
   *
   * @return The current title
   */
  std::string GetTitle() const;

  /**
   * @brief Set the dialog message.
   *
   * @param message The dialog message
   */
  void SetMessage(const std::string& message);

  /**
   * @brief Get the dialog message.
   *
   * @return The current message
   */
  std::string GetMessage() const;

  /**
   * @brief Get the current modality setting of the dialog.
   *
   * @return The current DialogModality setting
   */
  DialogModality GetModality() const override;

  /**
   * @brief Set the modality of the dialog.
   *
   * @param modality The modality type to set
   */
  void SetModality(DialogModality modality) override;

  /**
   * @brief Open the dialog.
   *
   * Displays the dialog according to the current modality setting.
   *
   * @note OpenHarmony requires an initialized UI host and an attached, visible
   * parent window (the current window is used when no parent is set). Non-modal
   * Open returns immediately. Modal Open blocks its calling worker until native
   * dismissal; calling it on the ArkTS UI thread returns false because that thread
   * must keep processing events. Application modality covers windows attached to
   * this nativeapi instance, including windows attached while the dialog is open.
   * On Android and iOS, prefer OpenAsync() on the UI thread; calling synchronous
   * Open() on the UI thread returns false.
   *
   * @return true if the dialog was successfully opened, false otherwise
   */
  bool Open() override;

  /**
   * @brief Asynchronously presents the dialog without blocking the UI thread.
   *
   * Presents the dialog and invokes @p callback once when dismissed (or
   * immediately with false if presentation failed or is unsupported). Inspect
   * GetResult(), GetInputText(), and IsCheckboxChecked() inside @p callback.
   *
   * @param callback Completion receiving true when the dialog was presented and
   *                 dismissed, or false on failure or unsupported platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Non-blocking sheet when parent window is set, or async main-queue modal presentation.
   * - Windows: ✅ Fully supported - Non-blocking WinUI3 ContentDialog or async Win32 dialog dispatch.
   * - Linux: ✅ Fully supported - Non-blocking GtkAlertDialog (GTK 4) or GtkMessageDialog response signal (GTK 3).
   * - Android: ✅ Fully supported - Non-blocking AlertDialog on the Android UI thread.
   * - iOS: ✅ Fully supported - Non-blocking UIAlertController on the top presenting view controller.
   * - OpenHarmony: ✅ Fully supported - Non-blocking ArkUI native dialog (or promptAction.showDialog fallback) on the UI thread.
   * - WebAssembly: ❌ Not supported - Invokes callback with false.
   */
  void OpenAsync(std::function<void(bool)> callback);

  /**
   * @brief Close the dialog programmatically.
   *
   * Dismisses the dialog as if the user had closed it.
   *
   * @return true if the dialog was successfully closed, false otherwise
   */
  bool Close() override;

 private:
  /**
   * @brief Private implementation class.
   */
  class Impl;

  /**
   * @brief Pointer to platform-specific implementation.
   *
   * @note This is separate from Dialog::pimpl_ to allow for
   * message-dialog-specific implementation details.
   */
  std::unique_ptr<Impl> pimpl_;

  /**
   * @brief Current modality setting.
   */
  DialogModality modality_ = DialogModality::None;
};

}  // namespace nativeapi
