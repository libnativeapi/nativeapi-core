#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cctype>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include "../src/application.h"
#include "../src/platform/shared/application_mobile_utils.h"

namespace {

void TestOrderAndNormalization() {
  using nativeapi::detail::NormalizePreferredLanguages;

  const std::vector<std::string> input = {
      "zh_Hans_CN",
      "en_US.UTF-8",
      "zh_TW_#Hant",
      "es_419",
      "fr_FR@euro",
      "  ja-jp  ",
  };
  const std::vector<std::string> expected = {
      "zh-Hans-CN",
      "en-US",
      "zh-Hant-TW",
      "es-419",
      "fr-FR",
      "ja-JP",
  };
  assert(NormalizePreferredLanguages(input) == expected);
}

void TestBcp47ExtensionsAndPrivateUse() {
  using nativeapi::detail::NormalizeBcp47Locale;
  using nativeapi::detail::NormalizePreferredLanguages;

  // Extension and private-use subtags must keep original order and never be
  // promoted to script or region once a singleton is encountered.
  assert(NormalizeBcp47Locale("en-u-ca-gregory") == "en-u-ca-gregory");
  assert(NormalizeBcp47Locale("de-x-test") == "de-x-test");
  assert(NormalizeBcp47Locale("en-US-u-nu-latn") == "en-US-u-nu-latn");

  // Private-use only tag starting with initial 'x' singleton.
  assert(NormalizeBcp47Locale("x-custom-ca-latn") == "x-custom-ca-latn");
  assert(NormalizeBcp47Locale("X-Custom-CA-Latn") == "x-custom-ca-latn");

  // Multiple extensions in sequence.
  assert(NormalizeBcp47Locale("en_US_t_ja_u_ca_gregory_x_test_us") ==
         "en-US-t-ja-u-ca-gregory-x-test-us");

  // Android #Hant script handling remains intact alongside extensions.
  assert(NormalizeBcp47Locale("zh_TW_#Hant_u_ca_roc") == "zh-Hant-TW-u-ca-roc");

  // Case-insensitive deduplication of normalized extensions and private-use tags.
  const std::vector<std::string> input = {
      "en-u-ca-gregory",
      "en-U-CA-GREGORY",
      "en-US-u-nu-latn",
      "en_us-U-NU-Latn",
      "de-x-test",
      "DE-X-Test",
      "x-custom-ca-latn",
      "X-CUSTOM-CA-LATN",
  };
  const std::vector<std::string> expected = {
      "en-u-ca-gregory",
      "en-US-u-nu-latn",
      "de-x-test",
      "x-custom-ca-latn",
  };
  assert(NormalizePreferredLanguages(input) == expected);
}

void TestDeduplicationPreservesPriorityOrder() {
  using nativeapi::detail::NormalizePreferredLanguages;

  const std::vector<std::string> input = {
      "en_US.UTF-8",
      "zh_CN_#Hans",
      "en-us",
      "en_US@calendar=gregorian",
      "zh_Hans_CN",
      "de_DE",
      "DE-de",
  };
  const std::vector<std::string> expected = {
      "en-US",
      "zh-Hans-CN",
      "de-DE",
  };
  assert(NormalizePreferredLanguages(input) == expected);
}

void TestSkipsSentinelsAndEmptyEntries() {
  using nativeapi::detail::NormalizePreferredLanguages;

  const std::vector<std::string> input = {
      "",
      "   ",
      "C",
      "POSIX",
      "c.utf-8",
      "posix.UTF-8",
      "ko_KR.UTF-8",
      "C",
  };
  const std::vector<std::string> expected = {"ko-KR"};
  assert(NormalizePreferredLanguages(input) == expected);
}

void TestFallbackBehavior() {
  using nativeapi::detail::NormalizePreferredLanguages;

  // Empty raw list falls back to normalized system locale.
  assert((NormalizePreferredLanguages({}, "en_US.UTF-8") == std::vector<std::string>{"en-US"}));

  // Sentinel-only raw list falls back to normalized system locale.
  assert((NormalizePreferredLanguages({"C", "POSIX", ""}, "zh_Hans_CN") ==
          std::vector<std::string>{"zh-Hans-CN"}));

  // Non-empty normalized list does not append fallback.
  assert((NormalizePreferredLanguages({"fr_FR"}, "en_US") == std::vector<std::string>{"fr-FR"}));

  // Both empty or sentinel-only yields empty vector.
  assert(NormalizePreferredLanguages({}, "").empty());
  assert(NormalizePreferredLanguages({"C", "POSIX"}, "C.UTF-8").empty());
}

void TestLiveNativeInvocation() {
  auto& app = nativeapi::Application::GetInstance();
  const std::string system_locale = app.GetSystemLocale();
  const std::vector<std::string> languages = app.GetPreferredLanguages();

  // Every returned tag must be non-empty, normalized (no '_', '.', '@', or whitespace),
  // and unique.
  std::set<std::string> seen;
  for (const auto& tag : languages) {
    assert(!tag.empty());
    assert(tag != "C" && tag != "POSIX");
    assert(tag.find('_') == std::string::npos);
    assert(tag.find('.') == std::string::npos);
    assert(tag.find('@') == std::string::npos);
    for (char ch : tag) {
      assert(std::isspace(static_cast<unsigned char>(ch)) == 0);
    }
    assert(seen.insert(tag).second);
  }

  // If the system locale is non-empty, GetPreferredLanguages() must be non-empty.
  if (!system_locale.empty()) {
    assert(!languages.empty());
  }

#if defined(__APPLE__) && defined(TARGET_OS_OSX) && TARGET_OS_OSX
  assert(!languages.empty());
#endif
}

}  // namespace

int main() {
  TestOrderAndNormalization();
  TestBcp47ExtensionsAndPrivateUse();
  TestDeduplicationPreservesPriorityOrder();
  TestSkipsSentinelsAndEmptyEntries();
  TestFallbackBehavior();
  TestLiveNativeInvocation();
  std::cout << "application_preferred_languages_test passed" << std::endl;
  return 0;
}
