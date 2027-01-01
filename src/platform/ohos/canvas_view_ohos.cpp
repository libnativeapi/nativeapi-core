// CanvasView on OpenHarmony: hosts an ArkUI container node while retaining
// canonical drawing state in shared CanvasView.

#include "../../canvas_view.h"
#include "../../view_impl.h"

namespace nativeapi {

View::NativeControl CanvasView::CreateNativeCanvas() {
  return ViewInternal::NativeControl{ViewInternal::Impl::CreateNativeContainer()};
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
