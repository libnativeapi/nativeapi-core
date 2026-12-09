// CanvasView stub on Android: state is stored in shared CanvasView.

#include "../../canvas_view.h"
#include "../../view_impl.h"

namespace nativeapi {

View::NativeControl CanvasView::CreateNativeCanvas() {
  return ViewInternal::NativeControl{nullptr};
}

void CanvasView::AttachNativeCanvas() {}

void CanvasView::DetachNativeCanvas() {}

void CanvasView::InvalidateNativeCanvas() {}

}  // namespace nativeapi
