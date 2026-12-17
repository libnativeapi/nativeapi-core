#include "../src/drop_target.h"

using namespace nativeapi;

int main() {
  DropTarget target(nullptr);
  if (!target.IsEnabled() || target.IsActive())
    return 1;
  target.SetEnabled(false);
  target.SetDropOperation(DragOperation::Link);
  if (target.IsEnabled())
    return 2;
  target.SetEnabled(true);
  if (target.GetDropOperation() != DragOperation::Link)
    return 3;
  DropTargetFailedEvent failure(17, {3, 4}, "timeout");
  if (failure.GetMessage() != "timeout" || failure.GetWindowId() != 17 ||
      failure.GetPosition().x != 3)
    return 4;
  return 0;
}
