#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../src/platform/wasi/application_wasi.h"
#include "../src/platform/wasi/message_dialog_wasi.h"
#include "../src/platform/wasi/url_opener_wasi.h"
#include "nativeapi.h"

#define CHECK(expr)                          \
  do {                                       \
    if (!(expr)) {                           \
      std::cerr << "Failed: " #expr << '\n'; \
      return 1;                              \
    }                                        \
  } while (0)

namespace {

int32_t g_mock_brightness = 1;
int g_watch_enabled_count = 0;
int g_watch_disabled_count = 0;

int32_t MockGetBrightness() {
  return g_mock_brightness;
}

void MockSetBrightnessWatching(bool watching) {
  if (watching)
    ++g_watch_enabled_count;
  else
    ++g_watch_disabled_count;
}

struct RecordedDialogOpen {
  uint64_t id = 0;
  std::string title;
  std::string message;
  std::string primary;
  std::string secondary;
  std::string close_label;
  int32_t default_button = 0;
};

std::vector<RecordedDialogOpen> g_dialog_opens;
std::vector<uint64_t> g_dialog_closes;
bool g_dialog_open_ok = true;
bool g_dialog_sync_complete = false;
nativeapi::MessageDialogResult g_dialog_sync_result = nativeapi::MessageDialogResult::Primary;

bool MockDialogOpen(uint64_t request_id,
                    const char* title,
                    size_t title_length,
                    const char* message,
                    size_t message_length,
                    const char* primary_label,
                    size_t primary_length,
                    const char* secondary_label,
                    size_t secondary_length,
                    const char* close_label,
                    size_t close_length,
                    int32_t default_button) {
  g_dialog_opens.push_back({request_id, std::string(title, title_length),
                            std::string(message, message_length),
                            std::string(primary_label, primary_length),
                            std::string(secondary_label, secondary_length),
                            std::string(close_label, close_length), default_button});
  if (!g_dialog_open_ok)
    return false;
  if (g_dialog_sync_complete) {
    nativeapi::wasi::CompleteMessageDialog(request_id, g_dialog_sync_result);
  }
  return true;
}

void MockDialogClose(uint64_t request_id) {
  g_dialog_closes.push_back(request_id);
}

std::vector<std::string> g_opened_urls;
bool g_url_open_ok = true;

bool MockOpenUrl(const char* url, size_t length) {
  g_opened_urls.emplace_back(url, length);
  return g_url_open_ok;
}

}  // namespace

int main() {
  using namespace nativeapi;

  // --- 1. Application system brightness ---
  auto& app = Application::GetInstance();
  CHECK(app.GetSystemBrightness() == Brightness::System);

  std::vector<Brightness> observed_brightness;
  const auto listener_id = app.AddListener<ApplicationSystemBrightnessChangedEvent>(
      [&](const ApplicationSystemBrightnessChangedEvent& event) {
        observed_brightness.push_back(event.GetBrightness());
      });
  // Listener added before attach: attach should immediately enable watching.
  g_mock_brightness = 2;  // Dark
  CHECK(!wasi::AttachApplicationHost(nullptr));
  CHECK(wasi::AttachApplicationHost(MockGetBrightness, MockSetBrightnessWatching));
  CHECK(!wasi::AttachApplicationHost(MockGetBrightness, MockSetBrightnessWatching));
  CHECK(g_watch_enabled_count == 1);
  CHECK(app.GetSystemBrightness() == Brightness::Dark);

  // Duplicate dark notification is deduplicated.
  wasi::NotifySystemBrightnessChanged(Brightness::Dark);
  CHECK(observed_brightness.empty());

  // Transition to Light emits once.
  g_mock_brightness = 1;
  wasi::NotifySystemBrightnessChanged(Brightness::Light);
  CHECK(observed_brightness.size() == 1 && observed_brightness[0] == Brightness::Light);
  CHECK(app.GetSystemBrightness() == Brightness::Light);

  // Brightness::System is ignored for change events.
  wasi::NotifySystemBrightnessChanged(Brightness::System);
  CHECK(observed_brightness.size() == 1);

  // Transition back to Dark emits once.
  g_mock_brightness = 2;
  wasi::NotifySystemBrightnessChanged(Brightness::Dark);
  CHECK(observed_brightness.size() == 2 && observed_brightness[1] == Brightness::Dark);

  // Detach disables watching and restores Brightness::System.
  wasi::DetachApplicationHost();
  CHECK(g_watch_disabled_count == 1);
  CHECK(app.GetSystemBrightness() == Brightness::System);
  app.RemoveListener(listener_id);

  // --- 2. MessageDialog ---
  CHECK(!MessageDialog::IsExtendedSupported());
  {
    MessageDialog dialog("Title", "Body");
    CHECK(!dialog.Open() && !dialog.IsOpen());
    CHECK(!dialog.Close());
    bool async_called = false;
    bool async_ok = true;
    dialog.OpenAsync([&](bool ok) {
      async_called = true;
      async_ok = ok;
    });
    CHECK(async_called && !async_ok && !dialog.IsOpen());
  }

  CHECK(!wasi::AttachMessageDialogHost(nullptr));
  CHECK(wasi::AttachMessageDialogHost(MockDialogOpen, MockDialogClose));
  CHECK(!wasi::AttachMessageDialogHost(MockDialogOpen, MockDialogClose));
  CHECK(MessageDialog::IsExtendedSupported());

  // 2a. Asynchronous resolution (HTML <dialog> model).
  {
    MessageDialog dialog("Delete item", "Are you sure?");
    CHECK(dialog.SetButtons("Delete", "Archive", "Cancel"));
    CHECK(dialog.SetDefaultButton(MessageDialogResult::Close));
    CHECK(dialog.Open());
    CHECK(dialog.IsOpen());
    CHECK(dialog.GetResult() == MessageDialogResult::None);
    CHECK(g_dialog_opens.size() == 1);
    CHECK(g_dialog_opens[0].title == "Delete item");
    CHECK(g_dialog_opens[0].message == "Are you sure?");
    CHECK(g_dialog_opens[0].primary == "Delete");
    CHECK(g_dialog_opens[0].secondary == "Archive");
    CHECK(g_dialog_opens[0].close_label == "Cancel");
    CHECK(g_dialog_opens[0].default_button == static_cast<int32_t>(MessageDialogResult::Close));
    CHECK(!dialog.Open());

    wasi::CompleteMessageDialog(g_dialog_opens[0].id, MessageDialogResult::Primary);
    CHECK(!dialog.IsOpen());
    CHECK(dialog.GetResult() == MessageDialogResult::Primary);
  }

  // 2b. Synchronous resolution (window.confirm / window.alert model).
  {
    g_dialog_sync_complete = true;
    g_dialog_sync_result = MessageDialogResult::Secondary;
    MessageDialog dialog("Confirm", "Proceed?");
    CHECK(dialog.SetButtons("Yes", "Maybe", "No"));
    CHECK(dialog.Open());
    CHECK(!dialog.IsOpen());
    CHECK(dialog.GetResult() == MessageDialogResult::Secondary);
    g_dialog_sync_complete = false;
  }

  // 2c. Programmatic Close().
  {
    MessageDialog dialog("Working", "Please wait");
    CHECK(dialog.Open());
    CHECK(dialog.IsOpen());
    CHECK(dialog.Close());
    CHECK(!dialog.IsOpen());
    CHECK(dialog.GetResult() == MessageDialogResult::Close);
    CHECK(g_dialog_closes.size() == 1 && g_dialog_closes[0] == g_dialog_opens.back().id);
  }

  // 2d. OpenAsync with async host, sync host, and host failure.
  {
    MessageDialog dialog("Async Delete", "Confirm?");
    CHECK(dialog.SetButtons("Delete", "", "Cancel"));
    bool callback_called = false;
    bool callback_ok = false;
    bool open_in_callback = true;
    MessageDialogResult result_in_callback = MessageDialogResult::None;
    dialog.OpenAsync([&](bool ok) {
      callback_called = true;
      callback_ok = ok;
      open_in_callback = dialog.IsOpen();
      result_in_callback = dialog.GetResult();
    });
    CHECK(!callback_called);
    CHECK(dialog.IsOpen());

    // Calling OpenAsync while already open invokes callback(false) without disturbing active dialog.
    bool second_called = false;
    bool second_ok = true;
    dialog.OpenAsync([&](bool ok) {
      second_called = true;
      second_ok = ok;
    });
    CHECK(second_called && !second_ok && dialog.IsOpen());

    wasi::CompleteMessageDialog(g_dialog_opens.back().id, MessageDialogResult::Primary);
    CHECK(callback_called && callback_ok && !open_in_callback);
    CHECK(result_in_callback == MessageDialogResult::Primary);
    CHECK(!dialog.IsOpen() && dialog.GetResult() == MessageDialogResult::Primary);
  }
  {
    g_dialog_open_ok = false;
    MessageDialog dialog("Fail", "Host declines");
    bool callback_called = false;
    bool callback_ok = true;
    dialog.OpenAsync([&](bool ok) {
      callback_called = true;
      callback_ok = ok;
    });
    CHECK(callback_called && !callback_ok && !dialog.IsOpen());
    g_dialog_open_ok = true;
  }

  // 2e. Synchronous completion destroying the dialog inside OpenAsync callback.
  {
    g_dialog_sync_complete = true;
    g_dialog_sync_result = MessageDialogResult::Primary;
    auto dialog = std::make_unique<MessageDialog>("Sync Destroy", "Will self-destruct");
    bool callback_called = false;
    bool callback_ok = false;
    dialog->OpenAsync([&](bool ok) {
      callback_called = true;
      callback_ok = ok;
      dialog.reset();
    });
    CHECK(callback_called && callback_ok && dialog == nullptr);
    g_dialog_sync_complete = false;
  }

  // 2f. Detach resolves pending dialogs cleanly even when one callback destroys another dialog.
  {
    auto first = std::make_unique<MessageDialog>("Pending 1", "Will destroy second");
    auto second = std::make_unique<MessageDialog>("Pending 2", "Destroyed by first");
    bool first_called = false;
    bool first_ok = false;
    bool second_called = false;
    first->OpenAsync([&](bool ok) {
      first_called = true;
      first_ok = ok;
      second.reset();
    });
    second->OpenAsync([&](bool) { second_called = true; });
    CHECK(first->IsOpen() && second->IsOpen());

    wasi::DetachMessageDialogHost();
    CHECK(!MessageDialog::IsExtendedSupported());
    CHECK(first_called && first_ok);
    CHECK(!first->IsOpen());
    CHECK(first->GetResult() == MessageDialogResult::Close);
    CHECK(second == nullptr && !second_called);
  }

  // --- 3. UrlOpener ---
  auto& opener = UrlOpener::GetInstance();
  CHECK(!opener.IsSupported());
  CHECK(!opener.CanOpen("https://example.com"));
  CHECK(opener.Open("https://example.com").error_code == UrlOpenErrorCode::kUnsupportedPlatform);

  CHECK(!wasi::AttachUrlOpenerHost(nullptr));
  CHECK(wasi::AttachUrlOpenerHost(MockOpenUrl));
  CHECK(!wasi::AttachUrlOpenerHost(MockOpenUrl));
  CHECK(opener.IsSupported());

  // Allowed web schemes.
  CHECK(opener.CanOpen("https://example.com/docs"));
  CHECK(opener.CanOpen("HTTP://example.com"));
  CHECK(opener.CanOpen("mailto:support@example.com"));
  CHECK(opener.CanOpen("tel:+1234567890"));
  CHECK(opener.CanOpen("sms:+1234567890"));

  // Disallowed / unsafe schemes.
  CHECK(!opener.CanOpen("javascript:alert(1)"));
  CHECK(!opener.CanOpen("data:text/html,hi"));
  CHECK(!opener.CanOpen("file:///etc/passwd"));
  {
    const auto res = opener.Open("javascript:alert(1)");
    CHECK(!res.success && res.error_code == UrlOpenErrorCode::kInvalidUrlUnsupportedScheme);
    CHECK(g_opened_urls.empty());
  }

  // Successful Open & OpenAsync.
  {
    const auto res = opener.Open("https://example.com/help");
    CHECK(res.success && res.error_code == UrlOpenErrorCode::kNone);
    CHECK(g_opened_urls.size() == 1 && g_opened_urls[0] == "https://example.com/help");
  }
  {
    bool called = false;
    UrlOpenResult async_res;
    opener.OpenAsync("mailto:hi@example.com", [&](const UrlOpenResult& r) {
      called = true;
      async_res = r;
    });
    CHECK(called && async_res.success && async_res.error_code == UrlOpenErrorCode::kNone);
    CHECK(g_opened_urls.size() == 2 && g_opened_urls[1] == "mailto:hi@example.com");
  }

  // Host failure maps to kInvocationFailed.
  {
    g_url_open_ok = false;
    const auto res = opener.Open("https://blocked.example.com");
    CHECK(!res.success && res.error_code == UrlOpenErrorCode::kInvocationFailed);
    g_url_open_ok = true;
  }

  wasi::DetachUrlOpenerHost();
  CHECK(!opener.IsSupported());
  CHECK(opener.Open("https://example.com").error_code == UrlOpenErrorCode::kUnsupportedPlatform);

  std::cout << "wasi_web_hosts_test: PASS\n";
  return 0;
}
