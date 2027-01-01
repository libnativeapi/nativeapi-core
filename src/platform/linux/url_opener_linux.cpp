#include <gio/gio.h>

#include <algorithm>
#include <cctype>
#include <string>

#include "../../foundation/log.h"
#include "../../url_opener.h"

namespace nativeapi {
namespace {

std::string ExtractLowerScheme(const std::string& url) {
  const size_t colon = url.find(':');
  if (colon == std::string::npos || colon == 0) {
    return "";
  }
  std::string scheme = url.substr(0, colon);
  std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return scheme;
}

class LinuxUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool CanOpen(const std::string& url) const override {
    const std::string scheme = ExtractLowerScheme(url);
    if (scheme.empty()) {
      return false;
    }
    if (scheme == "file") {
      gchar* filename = g_filename_from_uri(url.c_str(), nullptr, nullptr);
      if (!filename) {
        return false;
      }
      const bool exists = g_file_test(filename, G_FILE_TEST_EXISTS) != FALSE;
      g_free(filename);
      return exists;
    }
    GAppInfo* app_info = g_app_info_get_default_for_uri_scheme(scheme.c_str());
    if (!app_info) {
      return false;
    }
    g_object_unref(app_info);
    return true;
  }

  UrlOpenResult Open(const std::string& url) const override {
    GError* error = nullptr;
    const gboolean ok = g_app_info_launch_default_for_uri(url.c_str(), nullptr, &error);
    if (!ok) {
      std::string message = "Failed to launch URL via desktop defaults.";
      if (error && error->message) {
        message = error->message;
      }
      if (error) {
        g_error_free(error);
      }
      NATIVEAPI_LOG_WARN("UrlOpener", "g_app_info_launch_default_for_uri failed: " << message);
      UrlOpenResult result;
      result.success = false;
      result.error_code = UrlOpenErrorCode::kInvocationFailed;
      result.error_message = message;
      return result;
    }

    UrlOpenResult result;
    result.success = true;
    result.error_code = UrlOpenErrorCode::kNone;
    return result;
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<LinuxUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
