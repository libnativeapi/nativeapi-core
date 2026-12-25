#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace nativeapi {

namespace detail {
struct ContactPickerAccess;
}  // namespace detail

/** @brief Completion status of a system contact picker session. */
enum class ContactPickStatus {
  /** The user selected one or more contacts. */
  Ok,
  /** The user dismissed or cancelled the picker without selecting any contact. */
  Cancelled,
  /** The picker could not be presented or failed to read the selection. */
  Failed,
  /** System contact picking is not supported on this platform. */
  Unsupported,
};

/**
 * @brief Immutable user-selected contact entry returned by ContactPicker.
 *
 * Data is populated strictly from the contact(s) explicitly chosen by the user
 * in the system picker UI, without requesting global address-book permissions
 * (`READ_CONTACTS`, `NSContactsUsageDescription`, or `ohos.permission.READ_CONTACTS`).
 *
 * @code
 * ContactPicker::GetInstance().PickContacts(
 *     false, [](std::shared_ptr<ContactPickSession> session) {
 *       if (session && session->GetStatus() == ContactPickStatus::Ok) {
 *         for (const auto& contact : session->GetContacts()) {
 *           auto name = contact->GetDisplayName();
 *           auto phones = contact->GetPhoneNumbers();
 *         }
 *       }
 *     });
 * @endcode
 */
class PickedContact {
 public:
  ~PickedContact();
  PickedContact(const PickedContact&) = delete;
  PickedContact& operator=(const PickedContact&) = delete;
  PickedContact(PickedContact&&) = delete;
  PickedContact& operator=(PickedContact&&) = delete;

  /**
   * @brief Gets the platform contact identifier, or an empty string if unavailable.
   *
   * On iOS/macOS this is `CNContact.identifier`, on Android the lookup key or
   * contact ID, and on OpenHarmony the contact `key`.
   */
  std::string GetIdentifier() const;

  /**
   * @brief Gets the contact's formatted display name, or an empty string if unavailable.
   */
  std::string GetDisplayName() const;

  /**
   * @brief Gets the phone numbers associated with the contact, or an empty list if none.
   */
  std::vector<std::string> GetPhoneNumbers() const;

  /**
   * @brief Gets the email addresses associated with the contact, or an empty list if none.
   */
  std::vector<std::string> GetEmails() const;

 private:
  class Impl;
  explicit PickedContact(std::unique_ptr<Impl> impl);
  friend class ContactPicker;
  friend struct detail::ContactPickerAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Immutable snapshot of a completed system contact picker session.
 *
 * Inspect GetStatus() to determine whether the user picked contacts, cancelled
 * the picker, encountered an error, or ran on an unsupported platform.
 */
class ContactPickSession {
 public:
  ~ContactPickSession();
  ContactPickSession(const ContactPickSession&) = delete;
  ContactPickSession& operator=(const ContactPickSession&) = delete;
  ContactPickSession(ContactPickSession&&) = delete;
  ContactPickSession& operator=(ContactPickSession&&) = delete;

  /** @brief Gets the completion status of the picker session. */
  ContactPickStatus GetStatus() const;

  /**
   * @brief Gets a diagnostic error message when GetStatus() is Failed or Unsupported,
   * or an empty string otherwise.
   */
  std::string GetErrorMessage() const;

  /**
   * @brief Gets the selected contacts when GetStatus() is Ok, or an empty list otherwise.
   */
  std::vector<std::shared_ptr<PickedContact>> GetContacts() const;

 private:
  class Impl;
  explicit ContactPickSession(std::unique_ptr<Impl> impl);
  friend class ContactPicker;
  friend struct detail::ContactPickerAccess;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief Zero-permission system contact picker singleton.
 *
 * Presents the operating system's out-of-process contact picker so the user
 * can explicitly share one or more contacts with the application without
 * granting broad address-book read permissions.
 *
 * @note Platform availability:
 * - macOS: ⚠️ `CNContactPicker` popover anchored to the active window (single-contact selection; zero `NSContactsUsageDescription`)
 * - Windows: ❌ Not supported - IsSupported() returns false; callback receives ContactPickStatus::Unsupported
 * - Linux: ❌ Not supported - IsSupported() returns false; callback receives ContactPickStatus::Unsupported
 * - Android: ✅ `Intent.ACTION_PICK` via `ContactsContract.Contacts.CONTENT_URI` with temporary URI grant (zero `READ_CONTACTS`)
 * - iOS: ✅ `CNContactPickerViewController` modal supporting single and multiple selection (zero `NSContactsUsageDescription`)
 * - OpenHarmony: ✅ `@kit.ContactsKit` `contact.selectContacts` modal supporting single and multiple selection (zero `ohos.permission.READ_CONTACTS`)
 *
 * @code
 * if (ContactPicker::IsSupported()) {
 *   ContactPicker::GetInstance().PickContacts(
 *       true, [](std::shared_ptr<ContactPickSession> session) {
 *         if (session && session->GetStatus() == ContactPickStatus::Ok) {
 *           auto contacts = session->GetContacts();
 *         }
 *       });
 * }
 * @endcode
 */
class ContactPicker {
 public:
  /** @brief Gets the singleton ContactPicker instance. */
  static ContactPicker& GetInstance();

  /**
   * @brief Checks whether system contact picking is supported on the current platform.
   * @return true when the system picker backend is available, false otherwise.
   */
  static bool IsSupported();

  virtual ~ContactPicker();
  ContactPicker(const ContactPicker&) = delete;
  ContactPicker& operator=(const ContactPicker&) = delete;
  ContactPicker(ContactPicker&&) = delete;
  ContactPicker& operator=(ContactPicker&&) = delete;

  /**
   * @brief Presents the system contact picker asynchronously.
   *
   * Only one picker session may be active at a time; overlapping requests
   * complete with ContactPickStatus::Failed. An empty callback is ignored.
   * Completions are delivered on the main/UI thread when main-thread dispatch
   * is available.
   *
   * @param allow_multiple Whether to allow selecting multiple contacts when
   *                       supported by the platform picker.
   * @param callback Completion callback receiving the immutable ContactPickSession.
   */
  void PickContacts(bool allow_multiple,
                    std::function<void(std::shared_ptr<ContactPickSession>)> callback);

 private:
  ContactPicker();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
