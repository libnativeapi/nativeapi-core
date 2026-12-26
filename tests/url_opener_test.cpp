#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "../src/url_opener.h"

namespace {

std::string MakeFileUrl(const std::filesystem::path& path) {
  std::string generic = path.generic_string();
  if (!generic.empty() && generic[0] != '/') {
    return "file:///" + generic;
  }
  return "file://" + generic;
}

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

  // --- Platform handler probing tests ---
#if defined(__APPLE__) || defined(_WIN32)
  if (!opener.CanOpen("https://example.com") || !opener.CanOpen("  http://example.com  ")) {
    std::cerr << "Expected CanOpen to return true for http/https URLs (with whitespace trimming)."
              << std::endl;
    return 1;
  }
  if (!opener.CanOpen("https://example.com/path with spaces/中文")) {
    std::cerr << "Expected CanOpen to accept UTF-8 / space-containing https URLs." << std::endl;
    return 1;
  }
  if (opener.CanOpen("nativeapi-nonexistent-scheme-xyz://test")) {
    std::cerr << "Expected CanOpen to return false for unregistered scheme." << std::endl;
    return 1;
  }
#endif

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
#elif defined(__linux__)
  if (opener.CanOpen("nativeapi-nonexistent-scheme-xyz://test")) {
    std::cerr << "Expected CanOpen to return false for unregistered scheme on Linux." << std::endl;
    return 1;
  }
#endif

  // file: URL existence check on desktop platforms.
#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
  {
    const auto temp_file =
        std::filesystem::temp_directory_path() / "nativeapi_url_opener_test_file.txt";
    {
      std::ofstream out(temp_file);
      out << "ok";
    }
    const std::string existing_url = MakeFileUrl(temp_file);
    const std::string missing_url =
        MakeFileUrl(std::filesystem::temp_directory_path() / "nativeapi_nonexistent_file_987654.txt");
    const bool can_open_existing = opener.CanOpen(existing_url);
    const bool can_open_missing = opener.CanOpen(missing_url);
    std::error_code ec;
    std::filesystem::remove(temp_file, ec);
    if (!can_open_existing) {
      std::cerr << "Expected CanOpen to return true for existing file URL: " << existing_url
                << std::endl;
      return 1;
    }
    if (can_open_missing) {
      std::cerr << "Expected CanOpen to return false for missing file URL: " << missing_url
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
