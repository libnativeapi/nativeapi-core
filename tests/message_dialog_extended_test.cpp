#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include <iostream>
#include <memory>
#include "../src/message_dialog.h"

using nativeapi::MessageDialog;
using nativeapi::MessageDialogResult;

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

#if (defined(__APPLE__) && !defined(TARGET_OS_IPHONE)) || defined(_WIN32) || \
    (defined(__linux__) && !defined(__ANDROID__))
  check(MessageDialog::IsExtendedSupported(),
        "MessageDialog::IsExtendedSupported() is true on desktop");
#endif

  if (!MessageDialog::IsExtendedSupported()) {
    std::cout << "message_dialog_extended_test: extended unsupported on this platform"
              << std::endl;
    return failures == 0 ? 0 : 1;
  }

  auto dialog = std::make_shared<MessageDialog>("Unsaved Changes", "Save before closing?");
  check(!dialog->IsOpen(), "initially not open");
  check(dialog->GetResult() == MessageDialogResult::None, "initial result is None");
  check(!dialog->Close(), "Close() returns false when not open");

  check(!dialog->SetButtons("", "", ""), "SetButtons rejects all-empty labels");
  check(dialog->SetButtons("Save", "Don't Save", "Cancel"),
        "SetButtons accepts three custom labels");
  check(dialog->SetDefaultButton(MessageDialogResult::Primary),
        "SetDefaultButton accepts Primary");
  check(dialog->SetDefaultButton(MessageDialogResult::Secondary),
        "SetDefaultButton accepts Secondary");
  check(dialog->SetDefaultButton(MessageDialogResult::Close),
        "SetDefaultButton accepts Close");
  check(dialog->SetDefaultButton(MessageDialogResult::None),
        "SetDefaultButton accepts None");

  check(dialog->SetInputEnabled(true), "SetInputEnabled(true)");
  check(dialog->SetInputText("draft.txt"), "SetInputText");
  check(dialog->GetInputText() == "draft.txt", "GetInputText roundtrip");

  check(dialog->SetCheckbox("Remember my choice", true), "SetCheckbox");
  check(dialog->IsCheckboxChecked(), "IsCheckboxChecked returns true");
  check(dialog->SetCheckbox("Remember my choice", false), "SetCheckbox unchecked");
  check(!dialog->IsCheckboxChecked(), "IsCheckboxChecked returns false");

  check(dialog->SetProgress(-2), "SetProgress(-2) hides progress");
  check(dialog->SetProgress(-1), "SetProgress(-1) indeterminate");
  check(dialog->SetProgress(0.0), "SetProgress(0.0)");
  check(dialog->SetProgress(0.5), "SetProgress(0.5)");
  check(dialog->SetProgress(1.0), "SetProgress(1.0)");
  check(!dialog->SetProgress(-3), "SetProgress rejects -3");
  check(!dialog->SetProgress(1.5), "SetProgress rejects 1.5");

  if (failures == 0) {
    std::cout << "message_dialog_extended_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
