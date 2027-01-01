#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <process.h>
#define NATIVEAPI_GETPID _getpid
#else
#include <unistd.h>
#define NATIVEAPI_GETPID getpid
#endif

#include "../src/capi/preferences_c.h"
#include "../src/preferences.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    ++g_failures;
  }
}

std::string UniqueScope(const char* suffix) {
  const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
  return "nativeapi_pref_test_" + std::to_string(NATIVEAPI_GETPID()) + "_" +
         std::to_string(now) + "_" + suffix;
}

std::optional<std::string> ReadOptionalC(native_preferences_t handle, const char* key) {
  char* raw = native_preferences_get_optional(handle, key);
  if (!raw) {
    return std::nullopt;
  }
  std::string result(raw);
  free_c_str(raw);
  return result;
}

std::string ReadStringC(char* raw) {
  std::string result = raw ? raw : "";
  free_c_str(raw);
  return result;
}

}  // namespace

int main() {
  using nativeapi::Preferences;

  Check(Preferences::IsSupported(), "Preferences::IsSupported() must be true on host platform");
  Check(native_preferences_is_supported(),
        "native_preferences_is_supported() must be true on host platform");

  {
    Preferences default_prefs;
    Check(default_prefs.GetScope() == "default", "Default scope must be \"default\"");
    native_preferences_t c_default = native_preferences_create();
    Check(c_default != NATIVE_INVALID_PREFERENCES,
          "native_preferences_create() must return valid handle");
    Check(ReadStringC(native_preferences_get_scope(c_default)) == "default",
          "C default scope must be \"default\"");
    native_preferences_free(c_default);
  }

  const std::string scope_a = UniqueScope("a");
  const std::string scope_b = UniqueScope("b");

  Preferences prefs_a(scope_a);
  Preferences prefs_b(scope_b);
  native_preferences_t c_a = native_preferences_create_with_scope(scope_a.c_str());

  Check(prefs_a.GetScope() == scope_a, "Custom scope must be preserved");
  Check(ReadStringC(native_preferences_get_scope(c_a)) == scope_a,
        "C custom scope must be preserved");

  // Start clean
  Check(prefs_a.Clear(), "Initial Clear() on scope A must succeed");
  Check(prefs_b.Clear(), "Initial Clear() on scope B must succeed");
  Check(prefs_a.GetSize() == 0, "Cleared scope A must have size 0");
  Check(prefs_a.GetKeys().empty(), "Cleared scope A must have empty keys");
  Check(prefs_a.GetAll().empty(), "Cleared scope A must have empty map");

  // Missing key vs empty string distinction (Issue #148 DoD)
  Check(!prefs_a.Contains("k"), "Unwritten key 'k' must not be contained");
  Check(prefs_a.GetOptional("k") == std::nullopt,
        "Unwritten key 'k' must return std::nullopt from GetOptional");
  Check(prefs_a.Get("k") == "", "Unwritten key 'k' must return empty default from Get");
  Check(prefs_a.Get("k", "fallback") == "fallback",
        "Unwritten key 'k' must return explicit fallback from Get");
  Check(!ReadOptionalC(c_a, "k").has_value(),
        "Unwritten key 'k' must return NULL from native_preferences_get_optional");

  // Write empty string ""
  Check(prefs_a.Set("k", ""), "Set('k', '') must succeed");
  Check(prefs_a.Contains("k"), "After Set('k', ''), Contains('k') must be true");
  {
    auto opt = prefs_a.GetOptional("k");
    Check(opt.has_value() && *opt == "",
          "After Set('k', ''), GetOptional('k') must have value \"\"");
  }
  Check(prefs_a.Get("k", "fallback") == "",
        "After Set('k', ''), Get('k', 'fallback') must return \"\"");
  {
    char* raw = native_preferences_get_optional(c_a, "k");
    Check(raw != nullptr && std::string(raw) == "",
          "C ABI native_preferences_get_optional must return non-NULL \"\" for empty value");
    free_c_str(raw);
  }

  // Overwrite "" with non-empty Unicode & multiline value, then back to ""
  const std::string unicode_val = "中文🙂\nline2=value";
  Check(prefs_a.Set("unicode", unicode_val), "Set('unicode', ...) must succeed");
  {
    auto opt = prefs_a.GetOptional("unicode");
    Check(opt.has_value() && *opt == unicode_val, "GetOptional must preserve Unicode and newlines");
    auto c_opt = ReadOptionalC(c_a, "unicode");
    Check(c_opt.has_value() && *c_opt == unicode_val,
          "C ABI GetOptional must preserve Unicode and newlines");
  }

  Check(prefs_a.Set("k", "non-empty"), "Overwrite empty value with non-empty must succeed");
  Check(prefs_a.GetOptional("k") == std::optional<std::string>("non-empty"),
        "Overwritten value must be readable via GetOptional");
  Check(prefs_a.Set("k", ""), "Overwrite non-empty value back to empty must succeed");
  Check(prefs_a.GetOptional("k") == std::optional<std::string>(""),
        "Value overwritten back to \"\" must remain present as empty string");

  // Enumeration consistency
  Check(prefs_a.GetSize() == 2, "Scope A must have size 2");
  {
    auto keys = prefs_a.GetKeys();
    std::sort(keys.begin(), keys.end());
    Check(keys == std::vector<std::string>({"k", "unicode"}),
          "GetKeys() must contain exact stored keys");
    auto all = prefs_a.GetAll();
    const std::map<std::string, std::string> expected{{"k", ""}, {"unicode", unicode_val}};
    Check(all == expected, "GetAll() must match stored entries including empty string");
  }

  // Persistence across a fresh Preferences instance with the same scope
  {
    Preferences reopened_a(scope_a);
    Check(reopened_a.Contains("k"), "Reopened instance must see empty-string key");
    Check(reopened_a.GetOptional("k") == std::optional<std::string>(""),
          "Reopened instance must distinguish empty string from nullopt");
    Check(reopened_a.GetOptional("unicode") == std::optional<std::string>(unicode_val),
          "Reopened instance must see Unicode value");
    Check(reopened_a.GetOptional("never_set") == std::nullopt,
          "Reopened instance must return nullopt for absent key");
  }

  // Both handles already exist. An update from a second handle must not
  // overwrite the first handle's keys with an older snapshot.
  {
    Preferences peer(scope_a);
    Check(peer.Set("peer", "written"), "Write through a second handle");
    Check(prefs_a.Contains("peer") && prefs_a.GetSize() == 3 &&
              ReadOptionalC(c_a, "peer") == "written",
          "Live C and C++ handles see the second handle's write");
    Check(prefs_a.Remove("peer") && !peer.Contains("peer") && peer.GetSize() == 2,
          "Removal is visible to the second handle");
    Check(peer.GetOptional("unicode") == unicode_val, "Peer update preserves existing values");
  }

  // Scope isolation: Clear() on scope B must not affect scope A
  Check(prefs_b.Set("k", "scope_b_val"), "Set on scope B must succeed");
  Check(prefs_b.Set("only_b", "123"), "Set second key on scope B must succeed");
  Check(prefs_b.GetOptional("k") == std::optional<std::string>("scope_b_val"),
        "Scope B must have its own value for 'k'");
  Check(prefs_a.GetOptional("k") == std::optional<std::string>(""),
        "Scope A value for 'k' must be isolated from scope B");
  Check(prefs_b.Clear(), "Clear() on scope B must succeed");
  Check(prefs_b.GetSize() == 0 && !prefs_b.Contains("k") &&
            prefs_b.GetOptional("k") == std::nullopt,
        "Scope B must be empty after Clear()");
  Check(prefs_a.Contains("k") && prefs_a.GetOptional("k") == std::optional<std::string>("") &&
            prefs_a.GetOptional("unicode") == std::optional<std::string>(unicode_val),
        "Clearing scope B must not pollute or erase scope A");

  // Delimiters in a scope and a key must not alias another scope's entries.
  {
    Preferences child(scope_b + ".child");
    Check(child.Set("key", "inner"), "Write child scope");
    Check(!prefs_b.Contains("child.key") && prefs_b.GetAll().empty(),
          "Parent must not see a child scope's keys");
    Check(prefs_b.Set("child.key", "outer"), "Write dotted key");
    Check(child.Get("key") == "inner", "Dotted key must not overwrite child value");
    Check(prefs_b.Clear() && child.Get("key") == "inner",
          "Parent clear must preserve child value");
    Check(child.Clear(), "Clean up child scope");
  }

  // Drop every handle before opening the same scope again.
  {
    const auto scope = UniqueScope("reload");
    {
      Preferences first(scope);
      Preferences second(scope);
      Check(first.Set("first", "") && second.Set("second", unicode_val),
            "Write different keys through two live handles");
    }
    Preferences reopened(scope);
    Check(reopened.GetOptional("first") == "" && reopened.GetOptional("second") == unicode_val,
          "Both writes survive the last handle closing");
    Check(reopened.Clear(), "Clean up reloaded scope");
  }

  // Remove semantics
  Check(!prefs_a.Remove("missing"), "Removing absent key must return false");
  Check(prefs_a.Remove("k"), "Removing existing empty-string key must return true");
  Check(!prefs_a.Contains("k"), "Removed key must no longer be contained");
  Check(prefs_a.GetOptional("k") == std::nullopt,
        "Removed key must return std::nullopt from GetOptional");
  Check(!prefs_a.Remove("k"), "Second removal of same key must return false");

  // Invalid C handle safety
  Check(native_preferences_get_optional(NATIVE_INVALID_PREFERENCES, "unicode") == nullptr,
        "Invalid handle must return NULL from native_preferences_get_optional");

  // Cleanup test scopes
  Check(prefs_a.Clear(), "Final Clear() on scope A must succeed");
  Check(prefs_b.Clear(), "Final Clear() on scope B must succeed");
  native_preferences_free(c_a);

  if (g_failures > 0) {
    std::cerr << g_failures << " preference check(s) failed\n";
    return 1;
  }
  return 0;
}
