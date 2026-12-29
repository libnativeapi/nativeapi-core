#import <Cocoa/Cocoa.h>
#import <Foundation/Foundation.h>

#include "../../foundation/log.h"
#include "../../url_opener.h"

namespace nativeapi {
namespace {

NSURL* ParseMacUrl(const std::string& url) {
  NSString* ns_url = [NSString stringWithUTF8String:url.c_str()];
  if (!ns_url) {
    return nil;
  }

  NSURL* target = [NSURL URLWithString:ns_url];
  if (target) {
    return target;
  }

  // Fallback for URLs containing unescaped spaces or non-ASCII UTF-8 characters
  // (e.g., mailto:?subject=..., file:///..., or Unicode paths/queries).
  NSMutableCharacterSet* allowed =
      [[NSCharacterSet URLFragmentAllowedCharacterSet] mutableCopy];
  [allowed addCharactersInString:@"%#[]"];
  NSString* encoded = [ns_url stringByAddingPercentEncodingWithAllowedCharacters:allowed];
#if !__has_feature(objc_arc)
  [allowed release];
#endif
  if (!encoded) {
    return nil;
  }
  return [NSURL URLWithString:encoded];
}

class MacosUrlOpenerImpl final : public UrlOpener::Impl {
 public:
  bool IsSupported() const override { return true; }

  bool CanOpen(const std::string& url) const override {
    @autoreleasepool {
      NSURL* target = ParseMacUrl(url);
      if (!target) {
        return false;
      }
      if ([target isFileURL]) {
        NSString* path = [target path];
        return path != nil && [path length] > 0 &&
               [[NSFileManager defaultManager] fileExistsAtPath:path];
      }
      return [[NSWorkspace sharedWorkspace] URLForApplicationToOpenURL:target] != nil;
    }
  }

  UrlOpenResult Open(const std::string& url) const override {
    @autoreleasepool {
      NSURL* target = ParseMacUrl(url);
      if (!target) {
        UrlOpenResult result;
        result.success = false;
        result.error_code = UrlOpenErrorCode::kInvocationFailed;
        result.error_message = "Failed to parse URL.";
        return result;
      }

      const BOOL opened = [[NSWorkspace sharedWorkspace] openURL:target];
      if (!opened) {
        NATIVEAPI_LOG_WARN("UrlOpener", "NSWorkspace openURL failed");
        UrlOpenResult result;
        result.success = false;
        result.error_code = UrlOpenErrorCode::kInvocationFailed;
        result.error_message = "NSWorkspace could not open the URL.";
        return result;
      }

      UrlOpenResult result;
      result.success = true;
      result.error_code = UrlOpenErrorCode::kNone;
      return result;
    }
  }
};

}  // namespace

UrlOpener::UrlOpener() : pimpl_(std::make_unique<MacosUrlOpenerImpl>()) {}

UrlOpener::~UrlOpener() = default;

}  // namespace nativeapi
