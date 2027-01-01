#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#include "../src/capi/file_manager_c.h"
#include "../src/capi/string_utils_c.h"
#include "../src/file_manager.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

#if defined(__linux__)
struct ScopedEnv {
  std::string name;
  bool had_value = false;
  std::string old_value;

  explicit ScopedEnv(const char* key) : name(key) {
    if (const char* current = std::getenv(key)) {
      had_value = true;
      old_value = current;
    }
  }

  ~ScopedEnv() {
    if (had_value) {
      setenv(name.c_str(), old_value.c_str(), 1);
    } else {
      unsetenv(name.c_str());
    }
  }
};
#endif

}  // namespace

int main() {
  const auto& fm = nativeapi::FileManager::GetInstance();
  const std::string config_dir = fm.GetUserConfigDirectory();
  const std::string state_dir = fm.GetUserStateDirectory();
  const std::string docs_dir = fm.GetDocumentsDirectory();
  const std::string cache_dir = fm.GetCacheDirectory();
  const std::string temp_dir = fm.GetTempDirectory();

#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
  Check(fm.IsSupported(), "FileManager::IsSupported() is true on desktop");
  Check(!config_dir.empty(), "GetUserConfigDirectory() returns non-empty path on desktop");
  Check(!state_dir.empty(), "GetUserStateDirectory() returns non-empty path on desktop");
  Check(!docs_dir.empty(), "GetDocumentsDirectory() returns non-empty path on desktop");
  Check(!cache_dir.empty(), "GetCacheDirectory() returns non-empty path on desktop");
  Check(!temp_dir.empty(), "GetTempDirectory() returns non-empty path on desktop");
  Check(std::filesystem::path(config_dir).is_absolute(),
        "GetUserConfigDirectory() returns an absolute path");
  Check(std::filesystem::path(state_dir).is_absolute(),
        "GetUserStateDirectory() returns an absolute path");
  Check(std::filesystem::path(docs_dir).is_absolute(),
        "GetDocumentsDirectory() returns an absolute path");
  Check(std::filesystem::path(cache_dir).is_absolute(),
        "GetCacheDirectory() returns an absolute path");
  Check(std::filesystem::path(temp_dir).is_absolute(),
        "GetTempDirectory() returns an absolute path");
#endif

#if defined(__APPLE__)
  Check(config_dir.find("/Library/Application Support") != std::string::npos,
        "macOS config directory points to Library/Application Support");
  Check(state_dir == config_dir,
        "macOS state directory matches NSApplicationSupportDirectory");
  Check(docs_dir.find("/Documents") != std::string::npos,
        "macOS documents directory points to Documents");
  Check(cache_dir.find("/Library/Caches") != std::string::npos,
        "macOS cache directory points to Library/Caches");
#endif

#if defined(__linux__)
  {
    ScopedEnv saved_config("XDG_CONFIG_HOME");
    ScopedEnv saved_state("XDG_STATE_HOME");
    const std::string fake_config = "/tmp/nativeapi_nonexistent_xdg_config_125";
    const std::string fake_state = "/tmp/nativeapi_nonexistent_xdg_state_125";
    std::filesystem::remove_all(fake_config);
    std::filesystem::remove_all(fake_state);

    setenv("XDG_CONFIG_HOME", fake_config.c_str(), 1);
    setenv("XDG_STATE_HOME", fake_state.c_str(), 1);
    Check(fm.GetUserConfigDirectory() == fake_config,
          "Linux respects absolute XDG_CONFIG_HOME");
    Check(fm.GetUserStateDirectory() == fake_state,
          "Linux respects absolute XDG_STATE_HOME");
    Check(!std::filesystem::exists(fake_config),
          "GetUserConfigDirectory() does not create directories");
    Check(!std::filesystem::exists(fake_state),
          "GetUserStateDirectory() does not create directories");

    // Relative paths must be ignored per the XDG Base Directory Specification.
    setenv("XDG_CONFIG_HOME", "relative/config", 1);
    setenv("XDG_STATE_HOME", "relative/state", 1);
    const std::string fallback_config = fm.GetUserConfigDirectory();
    const std::string fallback_state = fm.GetUserStateDirectory();
    Check(fallback_config.size() >= 8 &&
              fallback_config.substr(fallback_config.size() - 8) == "/.config",
          "Linux ignores relative XDG_CONFIG_HOME and falls back to $HOME/.config");
    Check(fallback_state.size() >= 13 &&
              fallback_state.substr(fallback_state.size() - 13) == "/.local/state",
          "Linux ignores relative XDG_STATE_HOME and falls back to $HOME/.local/state");
  }
#endif

  // Verify C ABI round-trip matches C++ getters.
  char* c_config = native_file_manager_get_user_config_directory();
  char* c_state = native_file_manager_get_user_state_directory();
  char* c_docs = native_file_manager_get_documents_directory();
  char* c_cache = native_file_manager_get_cache_directory();
  char* c_temp = native_file_manager_get_temp_directory();
  Check(c_config != nullptr && std::string(c_config) == config_dir,
        "C ABI get_user_config_directory matches C++");
  Check(c_state != nullptr && std::string(c_state) == state_dir,
        "C ABI get_user_state_directory matches C++");
  Check(c_docs != nullptr && std::string(c_docs) == docs_dir,
        "C ABI get_documents_directory matches C++");
  Check(c_cache != nullptr && std::string(c_cache) == cache_dir,
        "C ABI get_cache_directory matches C++");
  Check(c_temp != nullptr && std::string(c_temp) == temp_dir,
        "C ABI get_temp_directory matches C++");
  free_c_str(c_config);
  free_c_str(c_state);
  free_c_str(c_docs);
  free_c_str(c_cache);
  free_c_str(c_temp);

  if (g_failures == 0) {
    std::cout << "file_manager_directories_test: all passed" << std::endl;
  }
  return g_failures == 0 ? 0 : 1;
}
