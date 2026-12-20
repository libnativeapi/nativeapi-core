// Regression test for macOS Application system shutdown and user session change events
// (libnativeapi/nativeapi#96).
#import <Cocoa/Cocoa.h>

#include <cstdlib>
#include <iostream>
#include <utility>
#include <vector>

#include "nativeapi.h"

using namespace nativeapi;

namespace {

void Require(bool ok, const char* what) {
  std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
  if (!ok) {
    std::exit(1);
  }
}

}  // namespace

int main() {
  @autoreleasepool {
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

    NSNotificationCenter* ws_center = [[NSWorkspace sharedWorkspace] notificationCenter];

    // 1. NSWorkspaceWillPowerOffNotification emits ApplicationSystemShutdownEvent(Shutdown).
    [ws_center postNotificationName:NSWorkspaceWillPowerOffNotification object:nil];
    Require(shutdowns.size() == 1 && shutdowns[0] == SystemShutdownReason::Shutdown,
            "NSWorkspaceWillPowerOffNotification emits Shutdown");

    // 2. Fast user switching notifications emit ConsoleConnect / ConsoleDisconnect.
    [ws_center postNotificationName:NSWorkspaceSessionDidResignActiveNotification object:nil];
    [ws_center postNotificationName:NSWorkspaceSessionDidBecomeActiveNotification object:nil];
    Require(sessions.size() == 2 &&
                sessions[0].first == SystemSessionChangeReason::ConsoleDisconnect &&
                sessions[1].first == SystemSessionChangeReason::ConsoleConnect,
            "NSWorkspace session active/resign notifications emit ConsoleDisconnect/ConsoleConnect");
    Require(sessions[0].second >= -1 && sessions[1].second >= -1,
            "session_id is valid (>= -1)");

    // 3. Removing all listeners stops workspace observation cleanly.
    app.RemoveListener(shutdown_id);
    app.RemoveListener(session_id);

    [ws_center postNotificationName:NSWorkspaceWillPowerOffNotification object:nil];
    [ws_center postNotificationName:NSWorkspaceSessionDidBecomeActiveNotification object:nil];
    Require(shutdowns.size() == 1 && sessions.size() == 2,
            "no events emitted after removing all listeners");
  }
  return 0;
}
