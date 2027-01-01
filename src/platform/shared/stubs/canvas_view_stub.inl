// Shared unsupported-platform stub implementation.

#include "../../../canvas_view.h"
#include "../../../view_impl.h"

namespace nativeapi {

View::NativeControl CanvasView::CreateNativeCanvas() {
  return ViewInternal::NativeControl{nullptr};
}

void CanvasView::AttachNativeCanvas() {}

void CanvasView::DetachNativeCanvas() {}

void CanvasView::InvalidateNativeCanvas() {}

bool CanvasView::IsAntialiasingControlSupported() {
  return false;
}

bool CanvasView::IsNativeAntialiasingControlSupported() const {
  return false;
}

}  // namespace nativeapi
