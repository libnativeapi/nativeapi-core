// VirtualList on OpenHarmony: hosts an ArkUI container node while retaining
// canonical state in shared VirtualList.

#include "../../virtual_list.h"
#include "../../view_impl.h"

namespace nativeapi {

View::NativeControl VirtualList::CreateNativeList() {
  return ViewInternal::NativeControl{ViewInternal::Impl::CreateNativeContainer()};
}

void VirtualList::AttachNativeList() {}

void VirtualList::DetachNativeList() {}

void VirtualList::RefreshNativeList(bool) {}

void VirtualList::NativeAttachSlotView(int64_t, const std::shared_ptr<View>&) {}

void VirtualList::NativeDetachSlotView(int64_t, const std::shared_ptr<View>&) {}

void VirtualList::NativePositionSlotView(int64_t, Rectangle, bool) {}

void VirtualList::NativeScrollToIndex(int, double, bool) {}

Point VirtualList::NativeGetScrollOffset() const {
  return state_ ? state_->scroll_offset_point : Point{0.0, 0.0};
}

Rectangle VirtualList::NativeGetSlotFrame(int64_t) const {
  return Rectangle{0.0, 0.0, 0.0, 0.0};
}

}  // namespace nativeapi
