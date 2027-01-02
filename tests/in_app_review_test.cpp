#include <atomic>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../src/capi/in_app_review_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/in_app_review.h"
#include "../src/platform/in_app_review_utils.h"

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

void TestAppleUrlFormatting() {
  using namespace nativeapi::detail::in_app_review;

  Check(NormalizeAppleAppId("123456789") == "123456789", "plain numeric Apple app ID");
  Check(NormalizeAppleAppId("  123456789  ") == "123456789", "trimmed numeric Apple app ID");
  Check(NormalizeAppleAppId("id123456789") == "123456789", "id-prefixed Apple app ID");
  Check(NormalizeAppleAppId("ID987654321") == "987654321", "uppercase ID-prefixed Apple app ID");
  Check(NormalizeAppleAppId("").empty(), "empty Apple app ID rejected");
  Check(NormalizeAppleAppId("   ").empty(), "whitespace Apple app ID rejected");
  Check(NormalizeAppleAppId("id").empty(), "bare 'id' Apple app ID rejected");
  Check(NormalizeAppleAppId("com.example.app").empty(), "bundle ID rejected as Apple numeric ID");
  Check(NormalizeAppleAppId("123?action=evil").empty(), "query injection rejected in Apple ID");
  Check(NormalizeAppleAppId("123/456").empty(), "slash rejected in Apple ID");

  Check(BuildAppleStoreListingUrl("123456789") ==
            "itms-apps://itunes.apple.com/app/id123456789?action=write-review",
        "Apple store listing URL format");
  Check(BuildAppleStoreListingUrl("id123456789") ==
            "itms-apps://itunes.apple.com/app/id123456789?action=write-review",
        "Apple store listing URL normalizes id prefix");
  Check(BuildAppleStoreListingUrl("invalid").empty(),
        "invalid Apple store ID yields empty URL");
}

void TestAndroidUrlFormatting() {
  using namespace nativeapi::detail::in_app_review;

  Check(IsValidAndroidPackageId("com.example.app"), "valid Android package ID");
  Check(IsValidAndroidPackageId("com.example.my_app-2"), "Android package ID with _ and -");
  Check(!IsValidAndroidPackageId(""), "empty Android package ID rejected");
  Check(!IsValidAndroidPackageId(".com.example"), "leading dot rejected in Android package ID");
  Check(!IsValidAndroidPackageId("com.example."), "trailing dot rejected in Android package ID");
  Check(!IsValidAndroidPackageId("com.example.app&evil=1"),
        "ampersand injection rejected in Android package ID");
  Check(!IsValidAndroidPackageId("com.example.app/path"),
        "slash rejected in Android package ID");
  Check(!IsValidAndroidPackageId("com.example app"), "space rejected in Android package ID");

  Check(BuildAndroidMarketUrl("com.example.app") == "market://details?id=com.example.app",
        "Android market:// URL format");
  Check(BuildAndroidWebStoreUrl("com.example.app") ==
            "https://play.google.com/store/apps/details?id=com.example.app",
        "Android HTTPS fallback URL format");
  Check(BuildAndroidMarketUrl("bad?id=1").empty(), "invalid Android ID yields empty market URL");
  Check(BuildAndroidWebStoreUrl("bad?id=1").empty(), "invalid Android ID yields empty web URL");
}

void TestOhosUrlFormatting() {
  using namespace nativeapi::detail::in_app_review;

  Check(IsValidOhosStoreId("com.example.harmony"), "valid OHOS bundleName");
  Check(IsValidOhosStoreId("C100123456"), "valid OHOS AppGallery ID");
  Check(!IsValidOhosStoreId(""), "empty OHOS store ID rejected");
  Check(!IsValidOhosStoreId("com.example?foo=bar"), "query injection rejected in OHOS store ID");
  Check(!IsValidOhosStoreId(".leading"), "leading dot rejected in OHOS store ID");

  Check(BuildOhosStoreListingUrl("com.example.harmony") ==
            "store://appgallery.huawei.com/app/detail?id=com.example.harmony",
        "OHOS AppGallery listing URL format");
  Check(BuildOhosStoreListingUrl("  C100123456  ") ==
            "store://appgallery.huawei.com/app/detail?id=C100123456",
        "OHOS AppGallery listing URL trims whitespace");
  Check(BuildOhosStoreListingUrl("bad/id").empty(), "invalid OHOS ID yields empty URL");
}

void TestWindowsUrlFormatting() {
  using namespace nativeapi::detail::in_app_review;

  Check(IsValidWindowsStoreId("9WZDNCRFJ3TJ"), "valid Microsoft Store ProductId");
  Check(!IsValidWindowsStoreId(""), "empty Microsoft Store ID rejected");
  Check(!IsValidWindowsStoreId("9WZDNCRFJ3TJ&x=1"),
        "ampersand injection rejected in Microsoft Store ID");
  Check(!IsValidWindowsStoreId("9WZDNCRFJ3TJ/extra"),
        "slash rejected in Microsoft Store ID");

  Check(BuildWindowsStoreListingUrl("9WZDNCRFJ3TJ") ==
            "ms-windows-store://review/?ProductId=9WZDNCRFJ3TJ",
        "Windows Microsoft Store listing URL format");
  Check(BuildWindowsStoreListingUrl("  9WZDNCRFJ3TJ  ") ==
            "ms-windows-store://review/?ProductId=9WZDNCRFJ3TJ",
        "Windows Microsoft Store URL trims whitespace");
  Check(BuildWindowsStoreListingUrl("bad?id").empty(), "invalid Windows ID yields empty URL");
}

void TestOnceCallbackAndExceptionSafety() {
  using namespace nativeapi::detail::in_app_review;

  int calls = 0;
  bool last_value = false;
  OnceCallback once([&](bool ok) {
    ++calls;
    last_value = ok;
  });
  once.Resolve(true);
  once.Resolve(false);
  Check(calls == 1 && last_value, "OnceCallback invokes at most once with first value");

  // Null callback and throwing callback must not crash or propagate exceptions.
  InvokeCallback(nullptr, true);
#if !defined(__wasi__) && (defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND))
  InvokeCallback([](bool) { throw std::runtime_error("test callback exception"); }, false);
#endif
  ++g_checks;
}

void TestSingletonAndInvalidInputs() {
  using namespace nativeapi;

  InAppReview& first = InAppReview::GetInstance();
  InAppReview& second = InAppReview::GetInstance();
  Check(&first == &second, "InAppReview::GetInstance returns stable singleton");

#if defined(__APPLE__) || defined(_WIN32) || defined(__ANDROID__) || defined(__OHOS__)
  Check(InAppReview::IsSupported(), "InAppReview::IsSupported is true on supported platforms");
#else
  Check(!InAppReview::IsSupported(), "InAppReview::IsSupported is false on stub platforms");
#endif

  // Empty and invalid app IDs fail safely without launching any external store app.
  {
    bool invoked = false;
    bool result = true;
    first.OpenStoreListing("", [&](bool ok) {
      invoked = true;
      result = ok;
    });
    Check(invoked && !result, "OpenStoreListing with empty ID invokes callback(false)");
  }

  {
    bool invoked = false;
    bool result = true;
    first.OpenStoreListing("invalid?query=1", [&](bool ok) {
      invoked = true;
      result = ok;
    });
    Check(invoked && !result, "OpenStoreListing with invalid ID invokes callback(false)");
  }

  // Empty callback must be ignored safely.
  first.OpenStoreListing("", nullptr);
  ++g_checks;
}

struct CCallbackState {
  int calls = 0;
  bool last_result = true;
  int releases = 0;
};

void OnCOpenStoreListing(bool ok, void* user_data) {
  auto* state = static_cast<CCallbackState*>(user_data);
  ++state->calls;
  state->last_result = ok;
}

void ReleaseCCallbackState(void* user_data) {
  auto* state = static_cast<CCallbackState*>(user_data);
  ++state->releases;
}

void TestCApi() {
  std::vector<std::function<void()>> posted;
  nativeapi::SetMainThreadDispatcher(
      [&posted](std::function<void()> fn) {
        posted.push_back(std::move(fn));
        return true;
      },
      []() { return true; });
  auto drain = [&posted]() {
    while (!posted.empty()) {
      auto batch = std::move(posted);
      posted.clear();
      for (auto& fn : batch) {
        fn();
      }
    }
  };

  const bool c_supported = native_in_app_review_is_supported();
  Check(c_supported == nativeapi::InAppReview::IsSupported(),
        "C API is_supported matches C++ IsSupported");

  CCallbackState state;
  native_in_app_review_open_store_listing("bad?id=1", OnCOpenStoreListing, &state,
                                          ReleaseCCallbackState);
  Check(state.calls == 1 && !state.last_result,
        "C API open_store_listing invokes callback(false) for invalid app_id");
  drain();
  Check(state.releases == 1, "C API releases callback user_data exactly once");

  // Null callback and null app_id must not crash, and user_data is still released.
  CCallbackState null_cb_state;
  native_in_app_review_open_store_listing(nullptr, nullptr, &null_cb_state,
                                          ReleaseCCallbackState);
  drain();
  Check(null_cb_state.calls == 0 && null_cb_state.releases == 1,
        "C API releases user_data even when callback is null");

  nativeapi::SetMainThreadDispatcher(nullptr, nullptr);
}

}  // namespace

int main() {
  TestAppleUrlFormatting();
  TestAndroidUrlFormatting();
  TestOhosUrlFormatting();
  TestWindowsUrlFormatting();
  TestOnceCallbackAndExceptionSafety();
  TestSingletonAndInvalidInputs();
  TestCApi();

  std::cout << "in_app_review_test passed (" << g_checks << " checks)" << std::endl;
  return 0;
}
