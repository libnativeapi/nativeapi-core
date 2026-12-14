// Exercise the same include as the native assets build, before any other header.
#include "../src/platform/windows/gdiplus_compat.h"

#if defined(NOMINMAX) && (defined(min) || defined(max))
#error "The compatibility header must respect NOMINMAX"
#endif

int main() {
  Gdiplus::Rect first(0, 0, 10, 10);
  Gdiplus::Rect second(5, 2, 10, 4);
  return first.Intersect(second) && first.Equals(Gdiplus::Rect(5, 2, 5, 4)) ? 0 : 1;
}
