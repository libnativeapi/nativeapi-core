#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#include <shobjidl.h>
#ifndef WM_DWMSENDICONICTHUMBNAIL
#define WM_DWMSENDICONICTHUMBNAIL 0x0323
#endif
#ifndef WM_DWMSENDICONICLIVEPREVIEWBITMAP
#define WM_DWMSENDICONICLIVEPREVIEWBITMAP 0x0326
#endif
#endif

#include "nativeapi.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    ++g_failures;
  }
}

// 1x1 red PNG as base64.
constexpr const char* kTinyPngBase64 =
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==";

#ifdef _WIN32
void PumpMessages() {
  MSG msg{};
  while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}
#endif

}  // namespace

int main() {
  using namespace nativeapi;

  // Standalone TaskbarThumbnailButton property round-trips work on every platform.
  auto icon = Image::FromBase64(kTinyPngBase64);
  {
    auto btn = std::make_shared<TaskbarThumbnailButton>(icon, "Initial");
    Check(btn->GetId() != 0, "Button ID should be non-zero");
    Check(btn->GetTooltip() == "Initial", "Initial button tooltip should match");
    Check(btn->IsEnabled() && btn->IsVisible() && btn->IsInteractive() && btn->HasBackground() &&
              !btn->IsDismissOnClick(),
          "Default button flags should match spec");
    btn->SetTooltip("Updated");
    btn->SetEnabled(false);
    btn->SetVisible(false);
    btn->SetInteractive(false);
    btn->SetHasBackground(false);
    btn->SetDismissOnClick(true);
    btn->SetIcon(nullptr);
    Check(btn->GetTooltip() == "Updated" && !btn->IsEnabled() && !btn->IsVisible() &&
              !btn->IsInteractive() && !btn->HasBackground() && btn->IsDismissOnClick() &&
              btn->GetIcon() == nullptr,
          "Mutated button properties should round-trip");
  }

#ifdef _WIN32
  Check(WindowTaskbar::GetMaxThumbnailButtonCount() == 7,
        "GetMaxThumbnailButtonCount should be 7 on Windows");

  auto window = std::make_shared<Window>();
  auto taskbar = window->GetTaskbar();
  Check(taskbar != nullptr, "Window::GetTaskbar() should return a controller for a live window");
  Check(window->GetTaskbar() == taskbar,
        "Window::GetTaskbar() should return the cached instance");

  HWND hwnd = static_cast<HWND>(window->GetNativeObject());
  Check(hwnd != nullptr && IsWindow(hwnd), "Window HWND should be valid");

  // Input validation must reject invalid inputs regardless of shell presence.
  Check(taskbar->GetProgressState() == TaskbarProgressState::None,
        "Initial progress state should be None");
  Check(taskbar->GetProgressValue() == 0.0, "Initial progress value should be 0.0");
  Check(!taskbar->SetProgressState(static_cast<TaskbarProgressState>(99)),
        "Invalid TaskbarProgressState enum should be rejected");
  Check(!taskbar->SetProgressValue(-0.1), "Negative progress should be rejected");
  Check(!taskbar->SetProgressValue(1.1), "Progress > 1.0 should be rejected");
  Check(!taskbar->SetProgressValue(std::numeric_limits<double>::quiet_NaN()),
        "NaN progress should be rejected");
  Check(!taskbar->SetProgressValue(std::numeric_limits<double>::infinity()),
        "Inf progress should be rejected");
  Check(!taskbar->AddThumbnailButton(nullptr), "Null button must be rejected");

  // Flashing validation and Win32 FlashWindowEx work even without Shell_TrayWnd.
  TaskbarFlashOptions bad_opts{};
  bad_opts.count = -1;
  Check(!taskbar->StartFlashing(bad_opts), "Negative flash count should be rejected");
  bad_opts.count = 0;
  bad_opts.timeout_ms = -5;
  Check(!taskbar->StartFlashing(bad_opts), "Negative flash timeout_ms should be rejected");
  bad_opts.timeout_ms = 0;
  bad_opts.target = static_cast<TaskbarFlashTarget>(42);
  Check(!taskbar->StartFlashing(bad_opts), "Invalid flash target enum should be rejected");

  TaskbarFlashOptions good_opts{};
  good_opts.target = TaskbarFlashTarget::Taskbar;
  good_opts.count = 1;
  good_opts.timeout_ms = 100;
  Check(taskbar->StartFlashing(good_opts), "Valid StartFlashing should succeed");
  Check(taskbar->StopFlashing(), "StopFlashing should succeed");

  if (WindowTaskbar::IsSupported()) {
    // --- Live ITaskbarList3 tests (running Windows Explorer shell) ---
    Check(taskbar->SetProgressValue(0.42), "SetProgressValue(0.42) should succeed");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Normal,
          "SetProgressValue from None should promote state to Normal");
    Check(std::fabs(taskbar->GetProgressValue() - 0.42) < 1e-9,
          "GetProgressValue should return 0.42");

    // Paused and Error states must be preserved across SetProgressValue updates.
    Check(taskbar->SetProgressState(TaskbarProgressState::Paused),
          "SetProgressState(Paused) should succeed");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Paused,
          "GetProgressState should return Paused");
    Check(taskbar->SetProgressValue(0.75), "SetProgressValue(0.75) while Paused should succeed");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Paused,
          "SetProgressValue should preserve Paused state");
    Check(std::fabs(taskbar->GetProgressValue() - 0.75) < 1e-9,
          "GetProgressValue should return 0.75");

    Check(taskbar->SetProgressState(TaskbarProgressState::Error),
          "SetProgressState(Error) should succeed");
    Check(taskbar->SetProgressValue(0.8), "SetProgressValue(0.8) while Error should succeed");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Error,
          "SetProgressValue should preserve Error state");

    Check(taskbar->SetProgressState(TaskbarProgressState::Indeterminate),
          "SetProgressState(Indeterminate) should succeed");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Indeterminate,
          "GetProgressState should return Indeterminate");
    Check(taskbar->SetProgressValue(0.5),
          "SetProgressValue from Indeterminate should promote to Normal");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Normal,
          "State should be Normal after SetProgressValue from Indeterminate");
    Check(taskbar->SetProgressState(TaskbarProgressState::None),
          "SetProgressState(None) should clear progress");

    // Overlay icon
    Check(icon != nullptr, "Image::FromBase64 should decode tiny PNG");
    Check(taskbar->SetOverlayIcon(icon, "3 unread"), "SetOverlayIcon should succeed");
    Check(taskbar->GetOverlayIcon() == icon, "GetOverlayIcon should return the set image");
    Check(taskbar->GetOverlayIconDescription() == "3 unread",
          "GetOverlayIconDescription should return the set description");

    Check(taskbar->SetOverlayIcon(nullptr, "ignored"),
          "SetOverlayIcon(nullptr) should clear overlay icon");
    Check(taskbar->GetOverlayIcon() == nullptr, "Overlay icon should be nullptr after clear");
    Check(taskbar->GetOverlayIconDescription().empty(),
          "Overlay description should be empty after clear");

    // Custom thumbnail + Aero Peek live preview
    Check(taskbar->GetThumbnail() == nullptr, "Initial thumbnail should be nullptr");
    Check(taskbar->SetThumbnail(icon), "SetThumbnail should succeed");
    Check(taskbar->GetThumbnail() == icon, "GetThumbnail should return the set image");
    // Simulate DWM iconic thumbnail and Aero Peek live preview requests.
    Check(SendMessageW(hwnd, WM_DWMSENDICONICTHUMBNAIL, 0, MAKELPARAM(200, 120)) == 0,
          "WM_DWMSENDICONICTHUMBNAIL should be handled when custom thumbnail is active");
    Check(SendMessageW(hwnd, WM_DWMSENDICONICLIVEPREVIEWBITMAP, 0, 0) == 0,
          "WM_DWMSENDICONICLIVEPREVIEWBITMAP should be handled when custom thumbnail is active");
    Check(taskbar->ResetThumbnail(), "ResetThumbnail should succeed");
    Check(taskbar->GetThumbnail() == nullptr, "Thumbnail should be nullptr after ResetThumbnail");
    Check(taskbar->SetThumbnail(icon), "SetThumbnail should succeed a second time");
    Check(taskbar->SetThumbnail(nullptr), "SetThumbnail(nullptr) should reset thumbnail");
    Check(taskbar->GetThumbnail() == nullptr,
          "Thumbnail should be nullptr after SetThumbnail(nullptr)");

    // Thumbnail toolbar buttons
    std::vector<std::shared_ptr<TaskbarThumbnailButton>> buttons;
    for (int i = 0; i < 7; ++i) {
      auto btn = std::make_shared<TaskbarThumbnailButton>(icon, "Button " + std::to_string(i));
      Check(taskbar->AddThumbnailButton(btn), "Adding button within 7-button limit should succeed");
      buttons.push_back(btn);
    }
    Check(taskbar->GetThumbnailButtonCount() == 7, "Toolbar should have 7 buttons");

    auto eighth = std::make_shared<TaskbarThumbnailButton>(icon, "Eighth");
    Check(!taskbar->AddThumbnailButton(eighth), "8th thumbnail button must be rejected");
    Check(taskbar->RemoveThumbnailButtonAt(3), "RemoveThumbnailButtonAt(3) should succeed");
    Check(taskbar->GetThumbnailButtonCount() == 6, "Count should be 6 after removal");
    Check(!taskbar->AddThumbnailButton(buttons[0]), "Already-attached button must be rejected");
    Check(!taskbar->InsertThumbnailButton(99, eighth),
          "Out-of-range insert index must be rejected");
    Check(taskbar->InsertThumbnailButton(0, eighth), "InsertThumbnailButton at 0 should succeed");
    Check(taskbar->GetThumbnailButtonAt(0) == eighth, "Button at 0 should be inserted button");
    Check(taskbar->GetThumbnailButtonById(eighth->GetId()) == eighth,
          "GetThumbnailButtonById should find inserted button");
    Check(taskbar->GetAllThumbnailButtons().size() == 7,
          "GetAllThumbnailButtons should return 7 buttons");

    // Simulate WM_COMMAND (THBN_CLICKED) for slot 0 -> eighth button.
    TaskbarThumbnailButtonId button_event_id = 0;
    TaskbarThumbnailButtonId taskbar_event_id = 0;
    eighth->AddListener<TaskbarThumbnailButtonClickedEvent>(
        [&](const TaskbarThumbnailButtonClickedEvent& e) { button_event_id = e.GetButtonId(); });
    taskbar->AddListener<TaskbarThumbnailButtonClickedEvent>(
        [&](const TaskbarThumbnailButtonClickedEvent& e) { taskbar_event_id = e.GetButtonId(); });

    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(0xD400, THBN_CLICKED), 0);
    PumpMessages();
    Check(button_event_id == eighth->GetId(),
          "Button listener should receive TaskbarThumbnailButtonClickedEvent");
    Check(taskbar_event_id == eighth->GetId(),
          "WindowTaskbar listener should receive TaskbarThumbnailButtonClickedEvent");

    // Simulate Explorer TaskbarButtonCreated message to verify replay.
    Check(taskbar->SetProgressState(TaskbarProgressState::Paused), "Re-set Paused before replay");
    Check(taskbar->SetThumbnail(icon), "Re-set thumbnail before replay");
    const UINT wm_taskbar_created = RegisterWindowMessageW(L"TaskbarButtonCreated");
    SendMessageW(hwnd, wm_taskbar_created, 0, 0);
    PumpMessages();
    Check(taskbar->GetProgressState() == TaskbarProgressState::Paused,
          "Progress state should survive TaskbarButtonCreated replay");
    Check(taskbar->GetThumbnail() == icon,
          "Custom thumbnail should survive TaskbarButtonCreated replay");
    Check(taskbar->GetThumbnailButtonCount() == 7,
          "Thumbnail buttons should survive TaskbarButtonCreated replay");
    Check(taskbar->ResetThumbnail(), "ResetThumbnail after replay should succeed");

    Check(taskbar->RemoveThumbnailButtonById(eighth->GetId()),
          "RemoveThumbnailButtonById should succeed");
    Check(taskbar->RemoveThumbnailButton(buttons[0]), "RemoveThumbnailButton should succeed");
    taskbar->ClearThumbnailButtons();
    Check(taskbar->GetThumbnailButtonCount() == 0,
          "ClearThumbnailButtons should leave 0 buttons");

    // Application coordination
    Application::GetInstance().SetPrimaryWindow(window);
    Check(Application::GetInstance().SetProgressBar(0.6),
          "Application::SetProgressBar should succeed through shared taskbar state");
    Check(taskbar->GetProgressState() == TaskbarProgressState::Normal,
          "WindowTaskbar should observe progress set via Application::SetProgressBar");
    Check(std::fabs(taskbar->GetProgressValue() - 0.6) < 1e-6,
          "WindowTaskbar should observe progress value 0.6 from Application");
    Check(Application::GetInstance().SetBadgeLabel("9+"),
          "Application::SetBadgeLabel should succeed through shared taskbar state");
    Check(Application::GetInstance().SetBadgeLabel(""),
          "Application::SetBadgeLabel(\"\") should clear overlay cleanly");
  } else {
    std::cout << "NOTE: Shell_TrayWnd not present in this session; verifying headless fallbacks."
              << std::endl;
    Check(!taskbar->SetProgressState(TaskbarProgressState::Normal),
          "SetProgressState should return false without a running shell");
    Check(taskbar->GetProgressState() == TaskbarProgressState::None,
          "Failed SetProgressState should not mutate state");
    Check(!taskbar->SetOverlayIcon(icon, "desc"),
          "SetOverlayIcon should return false without a running shell");
    Check(taskbar->GetOverlayIcon() == nullptr,
          "Failed SetOverlayIcon should not mutate state");
  }

  // --- C ABI smoke test ---
  native_window_t c_window = native_window_create();
  Check(c_window != NATIVE_INVALID_WINDOW, "C ABI native_window_create should succeed");
  native_window_taskbar_t c_taskbar = native_window_get_taskbar(c_window);
  Check(c_taskbar != NATIVE_INVALID_WINDOW_TASKBAR,
        "C ABI native_window_get_taskbar should return valid handle");
  Check(native_window_taskbar_get_max_thumbnail_button_count() == 7,
        "C ABI max button count should be 7");
  Check(!native_window_taskbar_set_progress_state(
            c_taskbar, static_cast<native_taskbar_progress_state_t>(99)),
        "C ABI invalid enum must be rejected");
  native_taskbar_thumbnail_button_t c_btn =
      native_taskbar_thumbnail_button_create(NATIVE_INVALID_IMAGE, "C Button");
  Check(c_btn != NATIVE_INVALID_TASKBAR_THUMBNAIL_BUTTON, "C ABI button create should succeed");
  if (WindowTaskbar::IsSupported()) {
    Check(native_window_taskbar_is_supported(), "C ABI is_supported should be true");
    Check(native_window_taskbar_set_progress_state(c_taskbar, NATIVE_TASKBAR_PROGRESS_STATE_ERROR),
          "C ABI set_progress_state(ERROR) should succeed");
    Check(native_window_taskbar_get_progress_state(c_taskbar) ==
              NATIVE_TASKBAR_PROGRESS_STATE_ERROR,
          "C ABI get_progress_state should return ERROR");
    native_image_t c_img = native_image_from_base64(kTinyPngBase64);
    Check(c_img != NATIVE_INVALID_IMAGE, "C ABI native_image_from_base64 should succeed");
    Check(native_window_taskbar_set_thumbnail(c_taskbar, c_img),
          "C ABI set_thumbnail should succeed");
    native_image_t c_thumb = native_window_taskbar_get_thumbnail(c_taskbar);
    Check(c_thumb != NATIVE_INVALID_IMAGE, "C ABI get_thumbnail should return image handle");
    native_image_free(c_thumb);
    Check(native_window_taskbar_reset_thumbnail(c_taskbar),
          "C ABI reset_thumbnail should succeed");
    Check(native_window_taskbar_get_thumbnail(c_taskbar) == NATIVE_INVALID_IMAGE,
          "C ABI get_thumbnail after reset should return invalid handle");
    native_image_free(c_img);
    Check(native_window_taskbar_add_thumbnail_button(c_taskbar, c_btn),
          "C ABI add_thumbnail_button should succeed");
    native_taskbar_thumbnail_button_list_t list =
        native_window_taskbar_get_all_thumbnail_buttons(c_taskbar);
    Check(list.count == 1, "C ABI get_all_thumbnail_buttons should return 1 item");
    native_taskbar_thumbnail_button_list_free(&list);
  }
  native_taskbar_thumbnail_button_free(c_btn);
  native_window_taskbar_free(c_taskbar);
  native_window_free(c_window);

  // --- Destroyed native window safety ---
  DestroyWindow(hwnd);
  PumpMessages();
  Check(window->GetTaskbar() == nullptr,
        "Window::GetTaskbar() should return nullptr after native window is destroyed");
  Check(!taskbar->SetProgressState(TaskbarProgressState::Normal),
        "SetProgressState on destroyed window should return false");
  Check(taskbar->GetProgressState() == TaskbarProgressState::None,
        "GetProgressState on destroyed window should return None");
  Check(!taskbar->SetThumbnail(icon), "SetThumbnail on destroyed window should return false");
  Check(taskbar->GetThumbnail() == nullptr,
        "GetThumbnail on destroyed window should return nullptr");
  Check(!taskbar->ResetThumbnail(), "ResetThumbnail on destroyed window should return false");
  Check(!taskbar->StartFlashing(good_opts),
        "StartFlashing on destroyed window should return false");
  Check(!taskbar->StopFlashing(), "StopFlashing on destroyed window should return false");
#else
  Check(!WindowTaskbar::IsSupported(), "IsSupported should be false on non-Windows");
  Check(WindowTaskbar::GetMaxThumbnailButtonCount() == 0,
        "GetMaxThumbnailButtonCount should be 0 on non-Windows");
#endif

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed." << std::endl;
    return 1;
  }
  std::cout << "PASS: window_taskbar_test" << std::endl;
  return 0;
}
