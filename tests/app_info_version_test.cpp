#include <cstdlib>
#include <iostream>
#include <string>

#include "../src/app_info.h"
#include "../src/platform/shared/flutter_version_json.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  }
}

}  // namespace

int main() {
  using nativeapi::detail::FlutterVersionMetadata;
  using nativeapi::detail::ParseFlutterVersionJson;
  using nativeapi::detail::SplitVersionAndBuildNumber;

  // 1. Windows/Flutter ProductVersion splitting ("1.2.3+45", prerelease, 4-part, bare).
  {
    std::string ver, build;
    SplitVersionAndBuildNumber("1.2.3+45", ver, build);
    Check(ver == "1.2.3" && build == "45", "splits pubspec version+build");

    SplitVersionAndBuildNumber("2.0.0-beta.1+108", ver, build);
    Check(ver == "2.0.0-beta.1" && build == "108", "splits prerelease version+build");

    SplitVersionAndBuildNumber("1.4.2.99", ver, build);
    Check(ver == "1.4.2" && build == "99", "splits 4-part Windows version");

    SplitVersionAndBuildNumber("3.1.0", ver, build);
    Check(ver == "3.1.0" && build.empty(), "preserves bare semver with empty build");

    SplitVersionAndBuildNumber("  1.0.5 + 7  ", ver, build);
    Check(ver == "1.0.5" && build == "7", "trims surrounding whitespace around +");
  }

  // 2. Flutter data/flutter_assets/version.json parsing.
  {
    FlutterVersionMetadata meta;
    const std::string json =
        R"({"app_name":"My Player","version":"1.5.2","build_number":"42","package_name":"com.example.my_player"})";
    Check(ParseFlutterVersionJson(json, meta), "parses standard Flutter version.json");
    Check(meta.app_name == "My Player", "extracts app_name");
    Check(meta.version == "1.5.2", "extracts version");
    Check(meta.build_number == "42", "extracts build_number");
    Check(meta.package_name == "com.example.my_player", "extracts package_name");
  }

  // 3. Combined version+build inside version.json and Unicode escapes.
  {
    FlutterVersionMetadata meta;
    const std::string json =
        R"({"app_name":"App \"Test\" \u4e2d\u6587","version":"2.3.4+9","package_name":"demo"})";
    Check(ParseFlutterVersionJson(json, meta), "parses escaped version.json");
    Check(meta.app_name == "App \"Test\" 中文", "decodes JSON escapes and UTF-8");
    Check(meta.version == "2.3.4" && meta.build_number == "9",
          "splits version+build when build_number is absent");
  }

  // 4. Live AppInfo singleton smoke check.
  {
    auto& info = nativeapi::AppInfo::GetInstance();
    (void)info.GetName();
    (void)info.GetIdentifier();
    (void)info.GetVersion();
    (void)info.GetBuildNumber();
  }

  if (g_failures == 0) {
    std::cout << "app_info_version_test: all passed" << std::endl;
  }
  return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
