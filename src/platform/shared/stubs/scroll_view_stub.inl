// Shared unsupported-platform stub implementation.

#include "../../../scroll_view.h"

#include <functional>

#include "../../../view_impl.h"

namespace nativeapi {
namespace detail {

ViewInternal::NativeControl CreateNativeScrollView() {
  return ViewInternal::NativeControl{nullptr};
}
void AttachNativeScrollContent(ViewInternal::Impl&, ViewInternal::Impl&) {}
void DetachNativeScrollContent(ViewInternal::Impl&, ViewInternal::Impl&) {}
void ApplyNativeScrollContentSize(ViewInternal::Impl&, ViewInternal::Impl& content_impl, Size size) {
  content_impl.frame = Rectangle{0.0, 0.0, size.width, size.height};
  content_impl.has_frame = true;
}
void ApplyNativeScrollPolicy(ViewInternal::Impl&, bool, bool, bool) {}
void ApplyNativeScrollOffset(ViewInternal::Impl&, Point, bool) {}
Point ReadNativeScrollOffset(const ViewInternal::Impl&, Point fallback) { return fallback; }
void HookNativeScrollView(ViewInternal::Impl&, std::function<void(double, double)>) {}

}  // namespace detail
}  // namespace nativeapi
