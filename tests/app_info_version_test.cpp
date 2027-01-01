#include <iostream>

#include "../src/app_info.h"

int main() {
  const auto& info = nativeapi::AppInfo::GetInstance();
#ifdef FILE_VERSION_ONLY
  const char* expected_version = "3.4.5.97";
#else
  const char* expected_version = "3.4.5.6";
#endif
  // The file build is independent of the fourth component of ProductVersion.
  if (info.GetVersion() != expected_version || info.GetBuildNumber() != "97") {
    std::cerr << "Expected " << expected_version << " and build 97, got "
              << info.GetVersion() << " and build " << info.GetBuildNumber() << '\n';
    return 1;
  }
  return 0;
}
