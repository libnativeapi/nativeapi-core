#include <cassert>
#include <iostream>

#include "nativeapi.h"
#include "../src/capi/application_c.h"

int main() {
  const auto frontmost = nativeapi::Application::GetInstance().GetFrontmostApplication();
#if defined(__APPLE__)
  // On macOS desktop sessions there is always a frontmost application (even headless/CI).
  if (frontmost.process_id > 0) {
    assert(!frontmost.identifier.empty() || !frontmost.name.empty());
  }
#endif

  native_frontmost_application_t raw = native_application_get_frontmost_application();
  if (raw.process_id > 0) {
    assert(raw.identifier != nullptr);
    assert(raw.name != nullptr);
  }
  native_frontmost_application_free(&raw);
  assert(raw.identifier == nullptr);
  assert(raw.name == nullptr);

  std::cout << "application_frontmost_test passed (pid=" << frontmost.process_id
            << ", id=" << frontmost.identifier << ", name=" << frontmost.name << ")\n";
  return 0;
}
