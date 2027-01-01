// Focused policy regression for WindowDragSession::IsRecommendedForCapturedGesture()
// (nativeapi-core #247 / nativeapi #270). Requires no desktop or display-server interaction.
#include <iostream>

#include "nativeapi.h"

namespace {
int failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  failures += !ok;
}
}  // namespace

int main() {
  const bool first = nativeapi::WindowDragSession::IsRecommendedForCapturedGesture();
  const bool second = nativeapi::WindowDragSession::IsRecommendedForCapturedGesture();
  Check(first == second, "IsRecommendedForCapturedGesture is deterministic across calls");

#if defined(_WIN32)
  Check(first, "Windows recommends WindowDragSession for already-captured gestures");
#elif defined(__APPLE__)
  Check(!first, "macOS/Apple does not recommend WindowDragSession for already-captured gestures");
#elif defined(__linux__)
  Check(!first, "Linux does not recommend WindowDragSession for already-captured gestures");
#else
  Check(!first, "Non-Windows platforms do not recommend WindowDragSession for already-captured gestures");
#endif

  std::cout << (failures ? "FAILED" : "ALL PASS") << std::endl;
  return failures ? 1 : 0;
}
