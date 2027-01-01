#include <atomic>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "../src/capi/contact_picker_c.h"
#include "../src/capi/common_c.h"
#include "../src/contact_picker.h"
#include "../src/contact_picker_impl.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"

namespace {

using namespace nativeapi;

int g_failures = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  } else {
    std::cout << "  ok: " << what << std::endl;
  }
}

struct ScopedFakeMainThread {
  std::deque<std::function<void()>> queue;

  ScopedFakeMainThread() {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          queue.push_back(std::move(fn));
          return true;
        },
        []() { return true; });
  }

  ~ScopedFakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  void DrainAll() {
    while (!queue.empty()) {
      auto fn = std::move(queue.front());
      queue.pop_front();
      if (fn) {
        fn();
      }
    }
  }
};

void TestIdTypeTags() {
  std::cout << "[tags] IdTypeTag slots 55 and 56" << std::endl;
  static_assert(IdTypeTag<PickedContact>::value == 55, "PickedContact tag must be 55");
  static_assert(IdTypeTag<ContactPickSession>::value == 56, "ContactPickSession tag must be 56");
  static_assert(IdTypeTag<PickedContact>::value != IdTypeTag<ContactPickSession>::value,
                "PickedContact and ContactPickSession tags must be distinct");
  Check(IdAllocator::IsValidType(IdTypeTag<PickedContact>::value), "PickedContact tag is valid");
  Check(IdAllocator::IsValidType(IdTypeTag<ContactPickSession>::value),
        "ContactPickSession tag is valid");
}

void TestStatusEnumAndCConversions() {
  std::cout << "[enum] ContactPickStatus values and C ABI round-trip" << std::endl;
  Check(static_cast<int>(ContactPickStatus::Ok) == 0, "Ok == 0");
  Check(static_cast<int>(ContactPickStatus::Cancelled) == 1, "Cancelled == 1");
  Check(static_cast<int>(ContactPickStatus::Failed) == 2, "Failed == 2");
  Check(static_cast<int>(ContactPickStatus::Unsupported) == 3, "Unsupported == 3");

  Check(to_cpp_contact_pick_status(to_c_contact_pick_status(ContactPickStatus::Ok)) ==
            ContactPickStatus::Ok,
        "Ok round-trips through C ABI");
  Check(to_cpp_contact_pick_status(to_c_contact_pick_status(ContactPickStatus::Cancelled)) ==
            ContactPickStatus::Cancelled,
        "Cancelled round-trips through C ABI");
  Check(to_cpp_contact_pick_status(to_c_contact_pick_status(ContactPickStatus::Failed)) ==
            ContactPickStatus::Failed,
        "Failed round-trips through C ABI");
  Check(to_cpp_contact_pick_status(to_c_contact_pick_status(ContactPickStatus::Unsupported)) ==
            ContactPickStatus::Unsupported,
        "Unsupported round-trips through C ABI");
}

void TestAppendUniqueNonEmpty() {
  std::cout << "[helper] AppendUniqueNonEmpty" << std::endl;
  std::vector<std::string> items;
  detail::AppendUniqueNonEmpty(items, "");
  detail::AppendUniqueNonEmpty(items, "+1-555-0100");
  detail::AppendUniqueNonEmpty(items, "+1-555-0100");
  detail::AppendUniqueNonEmpty(items, "+86-13800138000");
  detail::AppendUniqueNonEmpty(items, "");
  detail::AppendUniqueNonEmpty(items, "+1-555-0100");

  Check(items.size() == 2, "deduplicates and skips empty strings");
  Check(items[0] == "+1-555-0100" && items[1] == "+86-13800138000", "preserves insertion order");
}

void TestPickedContactAndSessionValueModel() {
  std::cout << "[model] PickedContact and ContactPickSession immutable accessors" << std::endl;

  auto c1 = detail::ContactPickerAccess::MakeContact(
      "id-1", "Alice Zhang (张爱丽)", {"+1-555-0101", "+86-13800138000"},
      {"alice@example.com", "alice.work@example.com"});
  auto c2 = detail::ContactPickerAccess::MakeContact("id-2", "Bob", {}, {"bob@example.com"});

  Check(c1 != nullptr && c2 != nullptr, "MakeContact returns valid shared_ptr");
  Check(c1->GetIdentifier() == "id-1", "GetIdentifier returns expected value");
  Check(c1->GetDisplayName() == "Alice Zhang (张爱丽)", "GetDisplayName preserves UTF-8/CJK");
  Check(c1->GetPhoneNumbers().size() == 2 && c1->GetPhoneNumbers()[0] == "+1-555-0101" &&
            c1->GetPhoneNumbers()[1] == "+86-13800138000",
        "GetPhoneNumbers returns all numbers in order");
  Check(c1->GetEmails().size() == 2 && c1->GetEmails()[0] == "alice@example.com" &&
            c1->GetEmails()[1] == "alice.work@example.com",
        "GetEmails returns all emails in order");
  Check(c2->GetPhoneNumbers().empty(), "contact with no phones returns empty vector");

  auto ok_session =
      detail::ContactPickerAccess::MakeSession(ContactPickStatus::Ok, "", {c1, c2});
  Check(ok_session->GetStatus() == ContactPickStatus::Ok, "Ok session status");
  Check(ok_session->GetErrorMessage().empty(), "Ok session has empty error message");
  Check(ok_session->GetContacts().size() == 2 &&
            ok_session->GetContacts()[0]->GetIdentifier() == "id-1" &&
            ok_session->GetContacts()[1]->GetIdentifier() == "id-2",
        "Ok session preserves contact list");

  auto cancelled = detail::ContactPickerAccess::MakeSession(ContactPickStatus::Cancelled, "");
  Check(cancelled->GetStatus() == ContactPickStatus::Cancelled, "Cancelled session status");
  Check(cancelled->GetContacts().empty(), "Cancelled session has empty contacts");

  auto failed =
      detail::ContactPickerAccess::MakeSession(ContactPickStatus::Failed, "picker failed");
  Check(failed->GetStatus() == ContactPickStatus::Failed, "Failed session status");
  Check(failed->GetErrorMessage() == "picker failed", "Failed session carries error message");
  Check(failed->GetContacts().empty(), "Failed session has empty contacts");

  auto unsupported =
      detail::ContactPickerAccess::MakeSession(ContactPickStatus::Unsupported, "not supported");
  Check(unsupported->GetStatus() == ContactPickStatus::Unsupported, "Unsupported session status");
  Check(unsupported->GetErrorMessage() == "not supported",
        "Unsupported session carries error message");
}

void TestCAbiHandlesAndGetters() {
  std::cout << "[capi] PickedContact and ContactPickSession C ABI handle round-trip" << std::endl;

  auto contact = detail::ContactPickerAccess::MakeContact(
      "capi-42", "Carol", {"+1-555-0199"}, {"carol@example.com"});
  auto session =
      detail::ContactPickerAccess::MakeSession(ContactPickStatus::Ok, "", {contact});

  const native_contact_pick_session_t session_handle =
      HandleTable::GetInstance().Insert(session);
  Check(session_handle != NATIVE_INVALID_CONTACT_PICK_SESSION, "session handle inserted");
  Check(native_contact_pick_session_get_status(session_handle) == NATIVE_CONTACT_PICK_STATUS_OK,
        "C ABI session status is OK");

  char* err = native_contact_pick_session_get_error_message(session_handle);
  Check(err == nullptr || std::strlen(err) == 0, "C ABI OK session error message is empty");
  free_c_str(err);

  native_picked_contact_list_t list = native_contact_pick_session_get_contacts(session_handle);
  Check(list.count == 1 && list.picked_contacts != nullptr, "C ABI returns 1 contact");
  if (list.count == 1 && list.picked_contacts != nullptr) {
    const native_picked_contact_t contact_handle = list.picked_contacts[0];
    char* id = native_picked_contact_get_identifier(contact_handle);
    char* name = native_picked_contact_get_display_name(contact_handle);
    native_string_list_t phones = native_picked_contact_get_phone_numbers(contact_handle);
    native_string_list_t emails = native_picked_contact_get_emails(contact_handle);

    Check(id != nullptr && std::string(id) == "capi-42", "C ABI contact identifier");
    Check(name != nullptr && std::string(name) == "Carol", "C ABI contact display name");
    Check(phones.count == 1 && phones.items && std::string(phones.items[0]) == "+1-555-0199",
          "C ABI contact phone number");
    Check(emails.count == 1 && emails.items && std::string(emails.items[0]) == "carol@example.com",
          "C ABI contact email");

    free_c_str(id);
    free_c_str(name);
    native_string_list_free(&phones);
    native_string_list_free(&emails);
  }
  native_picked_contact_list_free(&list);
  native_contact_pick_session_free(session_handle);

  // Released / invalid handles must fail safely without crashing.
  Check(native_picked_contact_get_identifier(NATIVE_INVALID_PICKED_CONTACT) == nullptr,
        "invalid PickedContact handle returns nullptr");
  Check(native_contact_pick_session_get_error_message(session_handle) == nullptr,
        "freed ContactPickSession handle returns nullptr");
  native_picked_contact_free(NATIVE_INVALID_PICKED_CONTACT);
  native_contact_pick_session_free(session_handle);
}

void TestSingletonAndHeadlessPickFlow() {
  std::cout << "[picker] singleton, IsSupported, empty callback, and headless PickContacts"
            << std::endl;

  auto& a = ContactPicker::GetInstance();
  auto& b = ContactPicker::GetInstance();
  Check(&a == &b, "GetInstance returns the same singleton");
  Check(native_contact_picker_is_supported() == ContactPicker::IsSupported(),
        "C ABI IsSupported matches C++ IsSupported");

#if defined(__APPLE__)
  Check(ContactPicker::IsSupported(), "IsSupported() is true on Apple platforms");
#elif defined(_WIN32) || defined(__wasi__) || \
    (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
  Check(!ContactPicker::IsSupported(), "IsSupported() is false on stub platforms");
#endif

  ScopedFakeMainThread fake_main;

  // Empty callback must be ignored cleanly and not hold in-flight state.
  a.PickContacts(false, nullptr);
  fake_main.DrainAll();

  std::shared_ptr<ContactPickSession> first_result;
  a.PickContacts(false, [&](std::shared_ptr<ContactPickSession> session) {
    first_result = std::move(session);
  });

#if defined(__APPLE__)
  // While the first main-thread presentation task is still queued (before DrainAll),
  // a second overlapping request must be rejected cleanly with Failed.
  std::shared_ptr<ContactPickSession> overlap_result;
  a.PickContacts(true, [&](std::shared_ptr<ContactPickSession> session) {
    overlap_result = std::move(session);
  });
#endif
  fake_main.DrainAll();

#if defined(__APPLE__) || defined(__ANDROID__) || defined(__OHOS__)
  Check(first_result != nullptr, "first headless request completed");
  Check(first_result && first_result->GetStatus() == ContactPickStatus::Failed,
        "headless request without a presentation host returns Failed");
  Check(first_result && !first_result->GetErrorMessage().empty(),
        "headless Failed session provides diagnostic error message");
  Check(first_result && first_result->GetContacts().empty(),
        "headless Failed session returns no contacts");

#if defined(__APPLE__)
  Check(overlap_result != nullptr && overlap_result->GetStatus() == ContactPickStatus::Failed,
        "overlapping request while session in flight returns Failed");
  Check(overlap_result && !overlap_result->GetErrorMessage().empty(),
        "overlapping Failed session provides diagnostic error message");

  // After completion, in_flight must be released so subsequent requests succeed in entering.
  std::shared_ptr<ContactPickSession> third_result;
  a.PickContacts(true, [&](std::shared_ptr<ContactPickSession> session) {
    third_result = std::move(session);
  });
  fake_main.DrainAll();
  Check(third_result != nullptr && third_result->GetStatus() == ContactPickStatus::Failed,
        "subsequent request after completion runs cleanly");
#endif
#else
  Check(first_result != nullptr, "stub platform request completed");
  Check(first_result && first_result->GetStatus() == ContactPickStatus::Unsupported,
        "stub platform returns Unsupported");
  Check(first_result && !first_result->GetErrorMessage().empty(),
        "stub platform Unsupported session has diagnostic error message");
  Check(first_result && first_result->GetContacts().empty(),
        "stub platform Unsupported session returns no contacts");
#endif
}

struct CAbiCallbackState {
  int invocations = 0;
  int releases = 0;
  native_contact_pick_status_t status = NATIVE_CONTACT_PICK_STATUS_OK;
  bool has_error = false;
  long contact_count = -1;
};

void OnCAbiContactPick(native_contact_pick_session_t session,
                       native_event_delivery_t delivery,
                       void* user_data) {
  auto* state = static_cast<CAbiCallbackState*>(user_data);
  if (state) {
    ++state->invocations;
    state->status = native_contact_pick_session_get_status(session);
    char* err = native_contact_pick_session_get_error_message(session);
    state->has_error = (err != nullptr && std::strlen(err) > 0);
    free_c_str(err);
    native_picked_contact_list_t contacts = native_contact_pick_session_get_contacts(session);
    state->contact_count = contacts.count;
    native_picked_contact_list_free(&contacts);
  }
  native_event_delivery_complete(delivery, false);
}

void OnCAbiReleaseUserData(void* user_data) {
  auto* state = static_cast<CAbiCallbackState*>(user_data);
  if (state) {
    ++state->releases;
  }
}

void TestCAbiPickContactsCallbackAndRelease() {
  std::cout << "[capi] native_contact_picker_pick_contacts delivery and user_data release"
            << std::endl;

  ScopedFakeMainThread fake_main;
  CAbiCallbackState state;

  native_contact_picker_pick_contacts(true, &OnCAbiContactPick, &state, &OnCAbiReleaseUserData);
  fake_main.DrainAll();

  Check(state.invocations == 1, "C ABI callback invoked exactly once");
  Check(state.releases == 1, "C ABI user_data released exactly once");
  Check(state.has_error, "C ABI headless/stub session reports error message");
  Check(state.contact_count == 0, "C ABI headless/stub session has 0 contacts");
#if defined(__APPLE__) || defined(__ANDROID__) || defined(__OHOS__)
  Check(state.status == NATIVE_CONTACT_PICK_STATUS_FAILED,
        "C ABI headless status is FAILED");
#else
  Check(state.status == NATIVE_CONTACT_PICK_STATUS_UNSUPPORTED,
        "C ABI stub platform status is UNSUPPORTED");
#endif
}

}  // namespace

int main() {
  TestIdTypeTags();
  TestStatusEnumAndCConversions();
  TestAppendUniqueNonEmpty();
  TestPickedContactAndSessionValueModel();
  TestCAbiHandlesAndGetters();
  TestSingletonAndHeadlessPickFlow();
  TestCAbiPickContactsCallbackAndRelease();

  if (g_failures != 0) {
    std::cerr << g_failures << " check(s) failed." << std::endl;
    return 1;
  }
  std::cout << "All contact_picker checks passed." << std::endl;
  return 0;
}
