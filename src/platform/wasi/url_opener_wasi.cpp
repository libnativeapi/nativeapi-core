// Single-threaded WASI backend: plain WASI reports unsupported; browser reactors
// can attach a URL-opener host supporting web-safe external schemes.
#include "url_opener_wasi.h"

#include <algorithm>
#include <cctype>
#include <string>
#include "../../url_opener.h"

namespace nativeapi {
namespace {

struct WasiUrlOpenerState {
  wasi::UrlOpenerHost host;
};

WasiUrlOpenerState& State() {
  static WasiUrlOpenerState state;
  return state;
}

bool IsAllowedBrowserScheme(const std::string& url) {
  const size_t colon = url.find(':');
  if (colon == std::string::npos || colon == 0)
    return false;
  std::string scheme = url.substr(0, colon);
  std::transform(scheme.begin(), scheme.end(), scheme.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return scheme == "http" || scheme == "https" || scheme == "mailto" || scheme == "tel" ||
         scheme == "sms";
}

class WasiUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return State().host.open != nullptr; }

  bool CanOpen(const std::string& url) const override {
    if (!IsSupported())
      return false;
    return IsAllowedBrowserScheme(url);
  }

  UrlOpenResult Open(const std::string& url) const override {
    auto& host = State().host;
    if (!host.open) {
      return {false, UrlOpenErrorCode::kUnsupportedPlatform,
              "URL opening is not supported on WASI."};
    }
    if (!IsAllowedBrowserScheme(url)) {
      return {false, UrlOpenErrorCode::kInvalidUrlUnsupportedScheme,
              "URL scheme is not supported in browser environments."};
    }
    if (!host.open(url.data(), url.size())) {
      return {false, UrlOpenErrorCode::kInvocationFailed,
              "Browser blocked or failed to open URL."};
    }
    return {true, UrlOpenErrorCode::kNone, {}};
  }
};

}  // namespace

namespace wasi {

UrlOpenerHost& GetUrlOpenerHost() {
  return State().host;
}

bool AttachUrlOpenerHost(bool (*open)(const char* url, size_t length)) {
  if (!open)
    return false;
  auto& state = State();
  if (state.host.open)
    return false;
  state.host.open = open;
  return true;
}

void DetachUrlOpenerHost() {
  State().host.open = nullptr;
}

}  // namespace wasi

UrlOpener::UrlOpener() : pimpl_(std::make_unique<WasiUrlOpenerImpl>()) {}
UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
