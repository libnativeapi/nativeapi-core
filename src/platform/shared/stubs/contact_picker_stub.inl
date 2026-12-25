#include "../../../contact_picker_impl.h"

namespace nativeapi {

class ContactPicker::Impl {};

ContactPicker::ContactPicker() : pimpl_(std::make_unique<Impl>()) {}

ContactPicker::~ContactPicker() = default;

bool ContactPicker::IsSupported() {
  return false;
}

void ContactPicker::PickContacts(
    bool /*allow_multiple*/,
    std::function<void(std::shared_ptr<ContactPickSession>)> callback) {
  if (!callback) {
    return;
  }
  detail::DeliverContactPickSession(
      std::move(callback),
      detail::ContactPickerAccess::MakeSession(
          ContactPickStatus::Unsupported,
          "Contact picker is not supported on this platform"));
}

}  // namespace nativeapi
