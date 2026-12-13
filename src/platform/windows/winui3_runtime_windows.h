#pragma once

namespace nativeapi {
// Shared, lazy XAML environment for all WinUI 3 components on the calling STA.
// Throws on initialization failure; never shuts down a host-owned dispatcher.
void InitializeWinUI3();
// Release our XAML resources before COM and the UI thread stop processing messages.
void ShutdownWinUI3();
}
