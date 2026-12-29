#include "contact_picker_impl.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "foundation/dispatcher.h"
#include "foundation/log.h"

namespace nativeapi {

PickedContact::PickedContact(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

PickedContact::~PickedContact() = default;

std::string PickedContact::GetIdentifier() const {
  return pimpl_ ? pimpl_->identifier : std::string();
}

std::string PickedContact::GetDisplayName() const {
  return pimpl_ ? pimpl_->display_name : std::string();
}

std::vector<std::string> PickedContact::GetPhoneNumbers() const {
  return pimpl_ ? pimpl_->phone_numbers : std::vector<std::string>();
}

std::vector<std::string> PickedContact::GetEmails() const {
  return pimpl_ ? pimpl_->emails : std::vector<std::string>();
}

ContactPickSession::ContactPickSession(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

ContactPickSession::~ContactPickSession() = default;

ContactPickStatus ContactPickSession::GetStatus() const {
  return pimpl_ ? pimpl_->status : ContactPickStatus::Failed;
}

std::string ContactPickSession::GetErrorMessage() const {
  return pimpl_ ? pimpl_->error_message : std::string();
}

std::vector<std::shared_ptr<PickedContact>> ContactPickSession::GetContacts() const {
  return pimpl_ ? pimpl_->contacts : std::vector<std::shared_ptr<PickedContact>>();
}

ContactPicker& ContactPicker::GetInstance() {
  static ContactPicker instance;
  return instance;
}

namespace detail {

std::shared_ptr<PickedContact> ContactPickerAccess::MakeContact(
    std::string identifier,
    std::string display_name,
    std::vector<std::string> phone_numbers,
    std::vector<std::string> emails) {
  auto impl = std::make_unique<PickedContact::Impl>();
  impl->identifier = std::move(identifier);
  impl->display_name = std::move(display_name);
  impl->phone_numbers = std::move(phone_numbers);
  impl->emails = std::move(emails);
  return std::shared_ptr<PickedContact>(new PickedContact(std::move(impl)));
}

std::shared_ptr<ContactPickSession> ContactPickerAccess::MakeSession(
    ContactPickStatus status,
    std::string error_message,
    std::vector<std::shared_ptr<PickedContact>> contacts) {
  auto impl = std::make_unique<ContactPickSession::Impl>();
  impl->status = status;
  impl->error_message = std::move(error_message);
  impl->contacts = std::move(contacts);
  return std::shared_ptr<ContactPickSession>(new ContactPickSession(std::move(impl)));
}

void AppendUniqueNonEmpty(std::vector<std::string>& out, std::string value) {
  if (value.empty()) {
    return;
  }
  if (std::find(out.begin(), out.end(), value) == out.end()) {
    out.push_back(std::move(value));
  }
}

void DeliverContactPickSession(
    std::function<void(std::shared_ptr<ContactPickSession>)> callback,
    std::shared_ptr<ContactPickSession> session) {
  if (!callback) {
    return;
  }
  auto shared_invoke = std::make_shared<std::function<void()>>(
      [callback = std::move(callback), session = std::move(session)]() mutable {
        try {
          callback(std::move(session));
        } catch (const std::exception& e) {
          NATIVEAPI_LOG_ERROR("ContactPicker", "Callback threw exception: " << e.what());
        } catch (...) {
          NATIVEAPI_LOG_ERROR("ContactPicker", "Callback threw unknown exception");
        }
      });
  if (!IsMainThreadDispatchSupported() ||
      !RunOnMainThread([shared_invoke]() { (*shared_invoke)(); })) {
    (*shared_invoke)();
  }
}

}  // namespace detail

}  // namespace nativeapi
