#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#include <iostream>
#include <memory>
#include "../src/message_dialog.h"

#if defined(_WIN32) && !defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_TEST_WINUI3)
#include <windows.h>
#ifdef GetMessage
#undef GetMessage
#endif
#include <atomic>
#include <chrono>
#include <thread>
#endif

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

#if defined(_WIN32) && !defined(NATIVEAPI_ENABLE_WINUI3) && !defined(NATIVEAPI_TEST_WINUI3)
  auto wait_for_flag = [](const std::shared_ptr<std::atomic<int>>& count,
                          std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (count->load(std::memory_order_acquire) == 0 &&
           std::chrono::steady_clock::now() < deadline) {
      MSG msg;
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return count->load(std::memory_order_acquire) > 0;
  };

  {
    auto async_dialog =
        std::make_shared<MessageDialog>("Async Close Test", "Closing programmatically");
    auto cb_count = std::make_shared<std::atomic<int>>(0);
    async_dialog->OpenAsync(
        [cb_count](bool /*ok*/) { cb_count->fetch_add(1, std::memory_order_acq_rel); });
    check(async_dialog->Close(), "Win32 OpenAsync early Close() returns true");
    check(wait_for_flag(cb_count, std::chrono::seconds(3)),
          "Win32 OpenAsync early Close() invokes callback within timeout");
    check(cb_count->load(std::memory_order_acquire) == 1,
          "Win32 OpenAsync early Close() invokes callback once");
    check(!async_dialog->IsOpen(), "Win32 OpenAsync early Close() clears IsOpen()");
  }

  {
    auto destroy_cb_count = std::make_shared<std::atomic<int>>(0);
    {
      auto transient =
          std::make_shared<MessageDialog>("Async Destroy Test", "Destroyed while opening");
      transient->OpenAsync([destroy_cb_count](bool /*ok*/) {
        destroy_cb_count->fetch_add(1, std::memory_order_acq_rel);
      });
    }
    check(wait_for_flag(destroy_cb_count, std::chrono::seconds(3)),
          "Win32 OpenAsync owner destruction invokes callback within timeout");
    check(destroy_cb_count->load(std::memory_order_acquire) == 1,
          "Win32 OpenAsync owner destruction invokes callback once");
  }
#endif

  if (failures == 0) {
    std::cout << "message_dialog_extended_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
