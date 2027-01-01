// The C ABI's release contract: every function taking a callback releases the
// user_data passed with it exactly once, after the last time the core can call
// the callback, on the main thread and never inside the call that let it go.
//
// A fake main-thread dispatcher collects the posted releases so the test can
// tell "posted" from "run inline" and drain them deterministically.

#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <vector>

#include "../src/capi/shortcut_c.h"
#include "../src/capi/shortcut_manager_c.h"
#include "../src/capi/string_utils_c.h"
#include "../src/capi/url_opener_c.h"
#include "../src/capi/user_data.h"
#include "../src/capi/window_manager_c.h"
#include "../src/foundation/dispatcher.h"

namespace {

int g_failures = 0;
std::vector<std::function<void()>> g_posted;
std::map<void*, int> g_released;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    ++g_failures;
  }
}

void Release(void* user_data) {
  ++g_released[user_data];
}

void Drain() {
  while (!g_posted.empty()) {
    auto work = std::move(g_posted);
    g_posted.clear();
    for (auto& fn : work) {
      fn();
    }
  }
}

int Released(void* user_data) {
  auto it = g_released.find(user_data);
  return it == g_released.end() ? 0 : it->second;
}

void OnShortcutEvent(const native_shortcut_event_t*, void*) {}
void OnShortcut(void*) {}
void OnHook(unsigned int, void*) {}

int g_url_open_async_calls = 0;
native_url_open_error_code_t g_url_open_async_code = NATIVE_URL_OPEN_ERROR_CODE_NONE;
void OnUrlOpenAsync(const native_url_open_result_t* result,
                    native_event_delivery_t delivery,
                    void*) {
  ++g_url_open_async_calls;
  if (result)
    g_url_open_async_code = result->error_code;
  native_event_delivery_complete(delivery, true);
}

// Distinct addresses to pass as user_data.
char g_tokens[16];
void* Token(int i) {
  return &g_tokens[i];
}

void TestListener() {
  void* data = Token(0);
  auto id = native_shortcut_manager_add_listener(OnShortcutEvent, data, Release);
  Check(id != NATIVE_INVALID_LISTENER_ID, "add_listener failed");
  Drain();
  Check(Released(data) == 0, "a live listener was released");
  Check(native_shortcut_manager_remove_listener(id), "remove_listener failed");
  Check(Released(data) == 0, "release ran inside remove_listener");
  Drain();
  Check(Released(data) == 1, "removed listener not released exactly once");
  native_shortcut_manager_remove_listener(id);
  Drain();
  Check(Released(data) == 1, "second removal released again");
}

void TestFailuresRelease() {
  void* null_callback = Token(1);
  auto id = native_shortcut_manager_add_listener(nullptr, null_callback, Release);
  Check(id == NATIVE_INVALID_LISTENER_ID, "NULL callback registered");
  Drain();
  Check(Released(null_callback) == 1, "NULL callback: user_data not released");

  void* bad_handle = Token(2);
  native_shortcut_set_callback(0, OnShortcut, bad_handle, Release);
  Drain();
  Check(Released(bad_handle) == 1, "invalid handle: user_data not released");

  void* bad_accelerator = Token(3);
  auto shortcut = native_shortcut_manager_register_with_accelerator_and_callback(
      "Not+An+Accelerator", OnShortcut, bad_accelerator, Release);
  Check(shortcut == 0, "invalid accelerator registered");
  Drain();
  Check(Released(bad_accelerator) == 1, "failed registration: user_data not released");

  // NULL release: nothing to call, nothing to crash.
  native_shortcut_manager_add_listener(nullptr, Token(4), nullptr);
  Drain();
}

void TestReplacementAndOwnerDestruction() {
  void* first = Token(5);
  void* second = Token(6);
  auto shortcut = native_shortcut_create_with_id_and_accelerator_and_callback(
      900001, "Ctrl+A", OnShortcut, first, Release);
  Check(shortcut != 0, "create failed");
  native_shortcut_set_callback(shortcut, OnShortcut, second, Release);
  Drain();
  Check(Released(first) == 1, "replaced callback not released");
  Check(Released(second) == 0, "installed callback released");
  native_shortcut_free(shortcut);  // last reference: the Shortcut goes away
  Drain();
  Check(Released(second) == 1, "callback not released with its owner");
}

void TestHookSlot() {
  void* hook = Token(7);
  native_window_manager_set_will_show_hook(OnHook, hook, Release);
  Drain();
  Check(Released(hook) == 0, "installed hook released");
  void* cleared = Token(8);
  native_window_manager_set_will_show_hook(nullptr, cleared, Release);
  Drain();
  Check(Released(hook) == 1, "cleared hook not released");
  Check(Released(cleared) == 1, "NULL hook's user_data not released");
}

void TestOptionsStruct() {
  void* data = Token(9);
  native_shortcut_options_t options = {};
  options.accelerator = "Ctrl+B";
  options.callback = OnShortcut;
  options.callback_user_data = data;
  options.callback_release_user_data = Release;
  options.enabled = true;
  auto shortcut = native_shortcut_create_with_id_and_options(900002, options);
  Check(shortcut != 0, "create with options failed");
  Drain();
  Check(Released(data) == 0, "options callback released while installed");
  native_shortcut_free(shortcut);
  Drain();
  Check(Released(data) == 1, "options callback not released with its owner");
}

void TestRegistration() {
  void* data = Token(10);
  auto shortcut = native_shortcut_manager_register_with_accelerator_and_callback(
      "Ctrl+Alt+Shift+F8", OnShortcut, data, Release);
  if (shortcut == 0) {
    std::cout << "SKIP: platform could not register a global shortcut" << std::endl;
    Drain();
    return;
  }
  auto id = native_shortcut_get_id(shortcut);
  native_shortcut_free(shortcut);  // the manager still holds it
  Drain();
  Check(Released(data) == 0, "registered callback released with the handle");
  Check(native_shortcut_manager_unregister_with_id(id), "unregister failed");
  Drain();
  Check(Released(data) == 1, "unregistered callback not released");
}

// Regression test for C3: revoking user_data after ~UserData() has posted its
// release lambda to the main thread, but before the main thread drains it
// (Flutter hot-restart TOCTOU), must never invoke the revoked release callback.
void TestRevokeBetweenDestructorAndDrain() {
  void* data = Token(11);
  {
    auto ud = nativeapi::capi::UserData::Make(data, Release);
    Check(!ud->revoked(), "fresh user_data is not revoked");
  }
  // ~UserData() already ran and queued its main-thread release lambda.
  Check(Released(data) == 0, "release must not run inline before Drain");
  native_user_data_revoke(data);
  Check(nativeapi::capi::RevokedUserData::IsRevoked(data), "revoked token is recorded");
  Drain();
  Check(Released(data) == 0, "revoked user_data must not invoke release on Drain");
  Check(!nativeapi::capi::RevokedUserData::IsRevoked(data),
        "queued lambda cleared revoked entry via Take");

  // Revoking before ~UserData() must also skip posting and release.
  void* pre_revoked = Token(12);
  {
    auto ud = nativeapi::capi::UserData::Make(pre_revoked, Release);
    native_user_data_revoke(pre_revoked);
    Check(ud->revoked(), "user_data observes revocation");
  }
  Drain();
  Check(Released(pre_revoked) == 0, "pre-revoked user_data must not invoke release");
  Check(!nativeapi::capi::RevokedUserData::IsRevoked(pre_revoked),
        "pre-revoked entry was consumed by ~UserData");
}

// Regression test for C16: empty strings in string lists and maps must stay
// non-null "" rather than collapsing to NULL.
void TestStringListAndMapPreserveEmptyStrings() {
  auto list = to_c_string_list({"a", "", "b", ""});
  Check(list.count == 4 && list.items != nullptr, "string list preserves element count");
  if (list.count == 4 && list.items != nullptr) {
    Check(list.items[0] != nullptr && std::string(list.items[0]) == "a", "list[0] == a");
    Check(list.items[1] != nullptr && std::string(list.items[1]).empty(),
          "list[1] preserves non-null empty string");
    Check(list.items[2] != nullptr && std::string(list.items[2]) == "b", "list[2] == b");
    Check(list.items[3] != nullptr && std::string(list.items[3]).empty(),
          "list[3] preserves non-null empty string");
  }
  native_string_list_free(&list);

  auto map = to_c_string_map({{"", "v"}, {"k", ""}});
  Check(map.count == 2 && map.keys != nullptr && map.values != nullptr,
        "string map preserves entry count");
  if (map.count == 2 && map.keys != nullptr && map.values != nullptr) {
    Check(map.keys[0] != nullptr && std::string(map.keys[0]).empty(),
          "map empty key is non-null");
    Check(map.values[0] != nullptr && std::string(map.values[0]) == "v", "map[0] value == v");
    Check(map.keys[1] != nullptr && std::string(map.keys[1]) == "k", "map[1] key == k");
    Check(map.values[1] != nullptr && std::string(map.values[1]).empty(),
          "map empty value is non-null");
  }
  native_string_map_free(&map);
}

void TestUrlOpenerOpenAsyncRelease() {
  g_url_open_async_calls = 0;
  g_url_open_async_code = NATIVE_URL_OPEN_ERROR_CODE_NONE;
  void* data = Token(13);
  native_url_opener_open_async("", OnUrlOpenAsync, data, Release);
  Check(g_url_open_async_calls == 0, "open_async callback does not run inline");
  Check(Released(data) == 0, "open_async user_data not released before callback completes");
  Drain();
  Check(g_url_open_async_calls == 1 &&
            g_url_open_async_code == NATIVE_URL_OPEN_ERROR_CODE_INVALID_URL_EMPTY,
        "open_async callback received validation error");
  Check(Released(data) == 1, "open_async user_data released exactly once after completion");

  void* null_cb = Token(14);
  native_url_opener_open_async("", nullptr, null_cb, Release);
  Drain();
  Check(Released(null_cb) == 1, "open_async NULL callback releases user_data exactly once");
}

}  // namespace

int main() {
  std::cout << "user_data_release_test" << std::endl;
  nativeapi::SetMainThreadDispatcher(
      [](std::function<void()> fn) {
        g_posted.push_back(std::move(fn));
        return true;
      },
      [] { return true; });

  TestListener();
  TestFailuresRelease();
  TestReplacementAndOwnerDestruction();
  TestHookSlot();
  TestOptionsStruct();
  TestRegistration();
  TestRevokeBetweenDestructorAndDrain();
  TestStringListAndMapPreserveEmptyStrings();
  TestUrlOpenerOpenAsyncRelease();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed" << std::endl;
    return EXIT_FAILURE;
  }
  std::cout << "All checks passed." << std::endl;
  return EXIT_SUCCESS;
}
