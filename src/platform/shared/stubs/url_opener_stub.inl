// Shared unsupported-platform UrlOpener stub implementation.
#include "../../../url_opener.h"

namespace nativeapi {
namespace {

class UnsupportedUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return false; }

  UrlOpenResult Open(const std::string&) const override {
    UrlOpenResult result;
    result.success = false;
    result.error_code = UrlOpenErrorCode::kUnsupportedPlatform;
#if defined(__wasi__)
    result.error_message = "URL opening is not supported on WASI.";
#else
    result.error_message = "URL opening is not implemented on Android in this native layer.";
#endif
    return result;
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<UnsupportedUrlOpenerImpl>()) {}
UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
