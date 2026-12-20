// Regression test for Windows Application system shutdown (WM_QUERYENDSESSION)
// and user session change (WM_WTSSESSION_CHANGE) events (libnativeapi/nativeapi#96).
#include <windows.h>
#include <wtsapi32.h>

#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>

#include "nativeapi.h"

using namespace nativeapi;

namespace {

void Require(bool ok, const char* what) {
  std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
  if (!ok) std::exit(1);
}

}  // namespace

int main() {
  auto& app = Application::GetInstance();

  std::vector<SystemShutdownReason> shutdowns;
  std::vector<std::pair<SystemSessionChangeReason, int>> sessions;

  const size_t shutdown_id = app.AddListener<ApplicationSystemShutdownEvent>(
      [&](const ApplicationSystemShutdownEvent& event) {
        shutdowns.push_back(event.GetShutdownReason());
      });
  const size_t session_id = app.AddListener<ApplicationSystemSessionChangedEvent>(
      [&](const ApplicationSystemSessionChangedEvent& event) {
        sessions.emplace_back(event.GetSessionChangeReason(), event.GetSessionId());
      });

  HWND monitor = FindWindowW(L"NativeApiApplicationThemeWindow", nullptr);
  Require(monitor != nullptr, "application monitor window created on first listener");

  // 1. WM_QUERYENDSESSION: shutdown vs logoff, must return TRUE (allow shutdown).
  LRESULT shutdown_ret = SendMessageW(monitor, WM_QUERYENDSESSION, 0, 0);
  Require(shutdown_ret != 0, "WM_QUERYENDSESSION (shutdown) returns TRUE");
  LRESULT logoff_ret = SendMessageW(monitor, WM_QUERYENDSESSION, 0, ENDSESSION_LOGOFF);
  Require(logoff_ret != 0, "WM_QUERYENDSESSION (logoff) returns TRUE");
  Require(shutdowns.size() == 2 &&
              shutdowns[0] == SystemShutdownReason::Shutdown &&
              shutdowns[1] == SystemShutdownReason::Logoff,
          "ApplicationSystemShutdownEvent emits Shutdown and Logoff reasons");

  // 2. WM_WTSSESSION_CHANGE: verify all mapped reasons and unknown fallback.
  const std::pair<WPARAM, SystemSessionChangeReason> cases[] = {
      {WTS_CONSOLE_CONNECT, SystemSessionChangeReason::ConsoleConnect},
      {WTS_CONSOLE_DISCONNECT, SystemSessionChangeReason::ConsoleDisconnect},
      {WTS_REMOTE_CONNECT, SystemSessionChangeReason::RemoteConnect},
      {WTS_REMOTE_DISCONNECT, SystemSessionChangeReason::RemoteDisconnect},
      {WTS_SESSION_LOGON, SystemSessionChangeReason::SessionLogon},
      {WTS_SESSION_LOGOFF, SystemSessionChangeReason::SessionLogoff},
      {WTS_SESSION_LOCK, SystemSessionChangeReason::SessionLock},
      {WTS_SESSION_UNLOCK, SystemSessionChangeReason::SessionUnlock},
      {WTS_SESSION_REMOTE_CONTROL, SystemSessionChangeReason::RemoteControl},
      {999, SystemSessionChangeReason::Unknown},
  };
  int expected_session = 10;
  for (const auto& [wp, expected_reason] : cases) {
    SendMessageW(monitor, WM_WTSSESSION_CHANGE, wp, static_cast<LPARAM>(expected_session));
    ++expected_session;
  }
  Require(sessions.size() == std::size(cases), "all WM_WTSSESSION_CHANGE events emitted");
  for (size_t i = 0; i < std::size(cases); ++i) {
    Require(sessions[i].first == cases[i].second &&
                sessions[i].second == static_cast<int>(10 + i),
            "WM_WTSSESSION_CHANGE reason and session_id match");
  }

  // 3. Removing all listeners tears down the monitor window cleanly.
  app.RemoveListener(shutdown_id);
  app.RemoveListener(session_id);
  Require(!IsWindow(monitor), "monitor window destroyed when last listener removed");

  return 0;
}
