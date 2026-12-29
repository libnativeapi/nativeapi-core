#include <iostream>
#include <string>

#include "../src/url_opener.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if (defined(__APPLE__) && TARGET_OS_OSX) || defined(_WIN32) || \
    (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
#define NATIVEAPI_TEST_DESKTOP_URLS
#include <chrono>
#include <filesystem>
#include <fstream>
#endif

namespace {

#ifdef NATIVEAPI_TEST_DESKTOP_URLS
std::string MakeFileUrl(const std::filesystem::path& path) {
  std::string generic = path.generic_u8string();
  if (!generic.empty() && generic[0] != '/') {
    return "file:///" + generic;
  }
  return "file://" + generic;
}
#endif

int RunTests() {
  using namespace nativeapi;

  UrlOpener& opener = UrlOpener::GetInstance();

  // --- Syntax validation tests (all platforms) ---

  if (opener.CanOpen("")) {
    std::cerr << "Expected CanOpen to return false for empty URL." << std::endl;
    return 1;
  }

  if (opener.CanOpen("   ")) {
    std::cerr << "Expected CanOpen to return false for whitespace-only URL." << std::endl;
    return 1;
  }

  if (opener.CanOpen("example.com")) {
    std::cerr << "Expected CanOpen to return false for missing scheme." << std::endl;
    return 1;
  }

  if (opener.CanOpen("123:invalid")) {
    std::cerr << "Expected CanOpen to return false for invalid scheme starting with digit."
              << std::endl;
    return 1;
  }

  if (opener.CanOpen("ht_tp://example.com")) {
    std::cerr << "Expected CanOpen to return false for invalid scheme with underscore."
              << std::endl;
    return 1;
  }

  const std::string embedded_nul = std::string("nativeapi-test:abc") + '\0' + "suffix";
  if (opener.CanOpen(embedded_nul) ||
      opener.Open(embedded_nul).error_code != UrlOpenErrorCode::kInvalidUrlUnsupportedScheme) {
    std::cerr << "Expected both operations to reject embedded NUL bytes." << std::endl;
    return 1;
  }

  // --- Platform handler probing tests ---
#if defined(__ANDROID__) || defined(__wasi__)
  if (opener.IsSupported() || opener.CanOpen("https://example.com") ||
      opener.Open("https://example.com").error_code != UrlOpenErrorCode::kUnsupportedPlatform) {
    std::cerr << "Unsupported platform reported a URL handler." << std::endl;
    return 1;
  }
#endif

#ifdef NATIVEAPI_TEST_DESKTOP_URLS
#if defined(__APPLE__) || defined(_WIN32)
  if (!opener.CanOpen("https://example.com") || !opener.CanOpen("  http://example.com  ")) {
    std::cerr << "Expected CanOpen to return true for http/https URLs (with whitespace trimming)."
              << std::endl;
    return 1;
  }
  if (!opener.CanOpen(u8"https://example.com/path with spaces/\u4e2d\u6587")) {
    std::cerr << "Expected CanOpen to accept UTF-8 / space-containing https URLs." << std::endl;
    return 1;
  }
#endif
  if (opener.CanOpen("nativeapi-nonexistent-scheme-xyz://test")) {
    std::cerr << "Expected CanOpen to return false for unregistered scheme." << std::endl;
    return 1;
  }

#if defined(__APPLE__)
  if (!opener.CanOpen("x-apple.systempreferences:com.apple.preference.security")) {
    std::cerr << "Expected CanOpen to return true for macOS system preferences scheme."
              << std::endl;
    return 1;
  }
#elif defined(_WIN32)
  if (!opener.CanOpen("ms-settings:display")) {
    std::cerr << "Expected CanOpen to return true for Windows ms-settings scheme." << std::endl;
    return 1;
  }
#endif

  // Use a private directory so a concurrent test or pre-existing file is untouched.
  {
    namespace fs = std::filesystem;
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = fs::temp_directory_path() / ("nativeapi-url-" + std::to_string(id));
    if (!fs::create_directory(dir)) {
      std::cerr << "Unable to create a temporary directory." << std::endl;
      return 1;
    }
    const auto temp_file = dir / fs::u8path(u8"\u4e2d\u6587 test.txt");
    std::ofstream(temp_file) << "ok";
    const std::string existing_url = MakeFileUrl(temp_file);
    const std::string encoded_url = MakeFileUrl(dir) + "/%E4%B8%AD%E6%96%87%20test.txt";
    const bool can_open_existing = opener.CanOpen("  " + existing_url + "  ");
    const bool can_open_encoded = opener.CanOpen(encoded_url);
    const auto literal_percent = dir / "literal%20.txt";
    std::ofstream(literal_percent) << "ok";
    const bool decoded_once = opener.CanOpen(MakeFileUrl(dir) + "/literal%2520.txt");
    fs::remove(literal_percent);
    fs::remove(temp_file);
    fs::remove(dir);
    const bool can_open_missing = opener.CanOpen(existing_url);
    if (!decoded_once) {
      std::cerr << "Expected file URL escapes to be decoded exactly once." << std::endl;
      return 1;
    }
    if (!can_open_encoded) {
      std::cerr << "Expected CanOpen to accept encoded UTF-8 file URL: " << encoded_url << std::endl;
      return 1;
    }
    if (!can_open_existing) {
      std::cerr << "Expected CanOpen to return true for existing file URL: " << existing_url
                << std::endl;
      return 1;
    }
    if (can_open_missing) {
      std::cerr << "Expected CanOpen to return false for missing file URL: " << existing_url
                << std::endl;
      return 1;
    }
  }
#endif

  // --- Open validation error tests ---

  {
    UrlOpenResult result = opener.Open("");
    if (result.success || result.error_code != UrlOpenErrorCode::kInvalidUrlEmpty) {
      std::cerr << "Expected Open('') to fail with kInvalidUrlEmpty." << std::endl;
      return 1;
    }
  }

  {
    UrlOpenResult result = opener.Open("example.com");
    if (result.success || result.error_code != UrlOpenErrorCode::kInvalidUrlMissingScheme) {
      std::cerr << "Expected Open('example.com') to fail with kInvalidUrlMissingScheme."
                << std::endl;
      return 1;
    }
  }

  {
    UrlOpenResult result = opener.Open("123:invalid");
    if (result.success || result.error_code != UrlOpenErrorCode::kInvalidUrlUnsupportedScheme) {
      std::cerr << "Expected Open('123:invalid') to fail with kInvalidUrlUnsupportedScheme."
                << std::endl;
      return 1;
    }
  }

  return 0;
}

}  // namespace

int main() {
  return RunTests();
}
