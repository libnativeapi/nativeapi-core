#include <cstdlib>
#include <iostream>
#include <string>

#include "../src/application.h"

namespace {

int Expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    return 1;
  }
  return 0;
}

}  // namespace

int main() {
  using nativeapi::Application;

  auto& app = Application::GetInstance();
  int failures = 0;

  // Reading before any SetIdentifier() call must be side-effect free.
  const std::string initial_first = app.GetIdentifier();
  const std::string initial_second = app.GetIdentifier();
  failures += Expect(initial_first == initial_second,
                     "GetIdentifier() should be side-effect free across repeated reads");

  // Invalid inputs must be rejected on all platforms without mutating state.
  failures += Expect(!app.SetIdentifier(""), "empty identifier must return false");
  failures += Expect(!app.SetIdentifier(std::string("NativeAPI.Test\0Hidden", 21)),
                     "identifier with embedded NUL must return false");
  failures += Expect(!app.SetIdentifier(std::string(129, 'a')),
                     "identifier exceeding 128 characters must return false");
  failures += Expect(!app.SetIdentifier(std::string(600, 'a')),
                     "oversized identifier must return false");
  failures += Expect(!app.SetIdentifier(std::string("\xFF\xFE", 2)),
                     "invalid UTF-8 identifier must return false");
  failures += Expect(!app.SetIdentifier(" "),
                     "space-only identifier must return false");
  failures += Expect(!app.SetIdentifier("NativeAPI.Bad ID"),
                     "identifier containing ASCII spaces must return false");
  failures += Expect(app.GetIdentifier() == initial_first,
                     "invalid SetIdentifier() calls must not modify current identifier");

#if defined(_WIN32)
  // Isolated Windows process AUMID roundtrip.
  const std::string first_id = "NativeAPI.Test.ProcessIdentifier";
  failures += Expect(app.SetIdentifier(first_id),
                     "Windows SetIdentifier() should succeed for valid AUMID");
  failures += Expect(app.GetIdentifier() == first_id,
                     "Windows GetIdentifier() should return the newly set AUMID");

  // Invalid calls after a valid set must not clobber the active AUMID.
  failures += Expect(!app.SetIdentifier(""),
                     "Windows empty SetIdentifier() after valid set must return false");
  failures += Expect(!app.SetIdentifier(std::string("NativeAPI\0Bad", 13)),
                     "Windows embedded-NUL SetIdentifier() after valid set must return false");
  failures += Expect(!app.SetIdentifier(" "),
                     "Windows space-only SetIdentifier() after valid set must return false");
  failures += Expect(!app.SetIdentifier("NativeAPI.Bad ID"),
                     "Windows SetIdentifier() with ASCII space after valid set must return false");
  failures += Expect(app.GetIdentifier() == first_id,
                     "Windows GetIdentifier() should remain unchanged after rejected calls");

  const std::string second_id = "NativeAPI.Test.ProcessIdentifier.V2";
  failures += Expect(app.SetIdentifier(second_id),
                     "Windows SetIdentifier() should allow updating to another valid AUMID");
  failures += Expect(app.GetIdentifier() == second_id,
                     "Windows GetIdentifier() should reflect updated AUMID");
#else
  // Unsupported platforms must return false and an empty identifier.
  failures += Expect(initial_first.empty(),
                     "unsupported platforms should return empty GetIdentifier()");
  failures += Expect(!app.SetIdentifier("NativeAPI.Test.ProcessIdentifier"),
                     "unsupported platforms should return false from SetIdentifier()");
  failures += Expect(app.GetIdentifier().empty(),
                     "unsupported platforms should keep GetIdentifier() empty after SetIdentifier()");
#endif

  if (failures != 0) {
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}
