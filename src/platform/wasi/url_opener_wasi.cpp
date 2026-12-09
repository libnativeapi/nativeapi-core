#include "../../url_opener.h"

namespace nativeapi {
namespace {

class WasiUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return false; }

  UrlOpenResult Open(const std::string& url) const override {
    (void)url;
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kUnsupportedPlatform;
    result.error_message = "URL opening is not supported on WASI.";
    return result;
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<WasiUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
