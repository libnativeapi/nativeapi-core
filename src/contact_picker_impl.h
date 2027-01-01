#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "contact_picker.h"

namespace nativeapi {

class PickedContact::Impl {
 public:
  std::string identifier;
  std::string display_name;
  std::vector<std::string> phone_numbers;
  std::vector<std::string> emails;
};

class ContactPickSession::Impl {
 public:
  ContactPickStatus status = ContactPickStatus::Failed;
  std::string error_message;
  std::vector<std::shared_ptr<PickedContact>> contacts;
};

namespace detail {

struct ContactPickerAccess {
  static std::shared_ptr<PickedContact> MakeContact(
      std::string identifier,
      std::string display_name,
      std::vector<std::string> phone_numbers,
      std::vector<std::string> emails);

  static std::shared_ptr<ContactPickSession> MakeSession(
      ContactPickStatus status,
      std::string error_message,
      std::vector<std::shared_ptr<PickedContact>> contacts = {});
};

void AppendUniqueNonEmpty(std::vector<std::string>& out, std::string value);

void DeliverContactPickSession(
    std::function<void(std::shared_ptr<ContactPickSession>)> callback,
    std::shared_ptr<ContactPickSession> session);

}  // namespace detail

}  // namespace nativeapi
