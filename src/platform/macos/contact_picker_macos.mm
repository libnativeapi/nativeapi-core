#import <AppKit/AppKit.h>
#import <Contacts/Contacts.h>
#import <ContactsUI/ContactsUI.h>
#import <Foundation/Foundation.h>

#include <atomic>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../../contact_picker_impl.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"

asm(".linker_option \"-framework\", \"Contacts\"");
asm(".linker_option \"-framework\", \"ContactsUI\"");

namespace {

using namespace nativeapi;

inline void* RetainObjC(id obj) {
  if (!obj) {
    return nullptr;
  }
#if __has_feature(objc_arc)
  return (__bridge_retained void*)obj;
#else
  return (void*)[obj retain];
#endif
}

inline void ReleaseObjC(void* ptr) {
  if (!ptr) {
    return;
  }
#if __has_feature(objc_arc)
  (void)(__bridge_transfer id)ptr;
#else
  [(id)ptr release];
#endif
}

std::string FromNSString(NSString* value) {
  if (!value) {
    return {};
  }
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8) : std::string();
}

std::shared_ptr<PickedContact> ExtractContact(CNContact* contact) {
  if (!contact) {
    return nullptr;
  }
  std::string identifier;
  std::string display_name;
  std::vector<std::string> phone_numbers;
  std::vector<std::string> emails;

  @try {
    if ([contact isKeyAvailable:CNContactIdentifierKey]) {
      identifier = FromNSString(contact.identifier);
    }

    id<CNKeyDescriptor> full_name_key =
        [CNContactFormatter descriptorForRequiredKeysForStyle:CNContactFormatterStyleFullName];
    if (full_name_key && [contact areKeysAvailable:@[ full_name_key ]]) {
      display_name = FromNSString([CNContactFormatter stringFromContact:contact
                                                                  style:CNContactFormatterStyleFullName]);
    }
    if (display_name.empty()) {
      std::string given =
          [contact isKeyAvailable:CNContactGivenNameKey] ? FromNSString(contact.givenName) : "";
      std::string family =
          [contact isKeyAvailable:CNContactFamilyNameKey] ? FromNSString(contact.familyName) : "";
      if (!given.empty() && !family.empty()) {
        display_name = given + " " + family;
      } else if (!given.empty()) {
        display_name = std::move(given);
      } else if (!family.empty()) {
        display_name = std::move(family);
      } else if ([contact isKeyAvailable:CNContactOrganizationNameKey]) {
        display_name = FromNSString(contact.organizationName);
      }
    }

    if ([contact isKeyAvailable:CNContactPhoneNumbersKey]) {
      for (CNLabeledValue<CNPhoneNumber*>* labeled in contact.phoneNumbers) {
        if (labeled && labeled.value) {
          detail::AppendUniqueNonEmpty(phone_numbers, FromNSString(labeled.value.stringValue));
        }
      }
    }

    if ([contact isKeyAvailable:CNContactEmailAddressesKey]) {
      for (CNLabeledValue<NSString*>* labeled in contact.emailAddresses) {
        if (labeled && labeled.value) {
          detail::AppendUniqueNonEmpty(emails, FromNSString(labeled.value));
        }
      }
    }
  } @catch (NSException* exception) {
    NATIVEAPI_LOG_WARN("ContactPicker",
                       "Exception reading CNContact fields: "
                           << FromNSString(exception.reason));
  }

  return detail::ContactPickerAccess::MakeContact(std::move(identifier), std::move(display_name),
                                                  std::move(phone_numbers), std::move(emails));
}

NSView* FindAnchorView() {
  if (!NSApp) {
    return nil;
  }
  NSWindow* key_window = [NSApp keyWindow];
  if (key_window && [key_window isVisible] && [key_window contentView]) {
    return [key_window contentView];
  }
  NSWindow* main_window = [NSApp mainWindow];
  if (main_window && [main_window isVisible] && [main_window contentView]) {
    return [main_window contentView];
  }
  for (NSWindow* window in [NSApp orderedWindows]) {
    if (window && [window isVisible] && [window contentView]) {
      return [window contentView];
    }
  }
  return nil;
}

struct MacPickCompletion {
  std::atomic<bool> done{false};
  std::function<void()> on_cleanup;
  std::function<void(std::shared_ptr<ContactPickSession>)> callback;

  void Finish(ContactPickStatus status,
              std::string error_message,
              std::vector<std::shared_ptr<PickedContact>> contacts) {
    if (done.exchange(true)) {
      return;
    }
    auto cleanup = std::move(on_cleanup);
    auto cb = std::move(callback);
    on_cleanup = nullptr;
    callback = nullptr;
    if (cleanup) {
      cleanup();
    }
    detail::DeliverContactPickSession(
        std::move(cb),
        detail::ContactPickerAccess::MakeSession(status, std::move(error_message),
                                                 std::move(contacts)));
  }
};

}  // namespace

@interface NativeApiMacContactPickerDelegate : NSObject <CNContactPickerDelegate> {
 @private
  std::shared_ptr<MacPickCompletion> _completion;
}
- (instancetype)initWithCompletion:(std::shared_ptr<MacPickCompletion>)completion;
@end

@implementation NativeApiMacContactPickerDelegate

- (instancetype)initWithCompletion:(std::shared_ptr<MacPickCompletion>)completion {
  self = [super init];
  if (self) {
    _completion = std::move(completion);
  }
  return self;
}

- (void)dealloc {
  if (_completion) {
    _completion->Finish(ContactPickStatus::Cancelled, {}, {});
  }
#if !__has_feature(objc_arc)
  [super dealloc];
#endif
}

- (void)contactPicker:(CNContactPicker*)picker didSelectContact:(CNContact*)contact {
  (void)picker;
  auto completion = _completion;
  if (!completion) {
    return;
  }
  std::vector<std::shared_ptr<PickedContact>> contacts;
  if (auto extracted = ExtractContact(contact)) {
    contacts.push_back(std::move(extracted));
  }
  if (contacts.empty()) {
    completion->Finish(ContactPickStatus::Cancelled, {}, {});
  } else {
    completion->Finish(ContactPickStatus::Ok, {}, std::move(contacts));
  }
}

- (void)contactPickerDidClose:(CNContactPicker*)picker {
  (void)picker;
  auto completion = _completion;
  if (completion) {
    completion->Finish(ContactPickStatus::Cancelled, {}, {});
  }
}

@end

namespace nativeapi {

class ContactPicker::Impl {
 public:
  std::mutex mutex;
  bool in_flight = false;
  void* active_picker = nullptr;
  void* active_delegate = nullptr;

  ~Impl() {
    void* picker = nullptr;
    void* delegate = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      picker = active_picker;
      delegate = active_delegate;
      active_picker = nullptr;
      active_delegate = nullptr;
      in_flight = false;
    }
    if (picker) {
      CNContactPicker* obj = (__bridge CNContactPicker*)picker;
      obj.delegate = nil;
      ReleaseObjC(picker);
    }
    ReleaseObjC(delegate);
  }

  void ReleaseActiveDeferred() {
    void* picker = nullptr;
    void* delegate = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      picker = active_picker;
      delegate = active_delegate;
      active_picker = nullptr;
      active_delegate = nullptr;
      in_flight = false;
    }
    auto release_both = [picker, delegate]() {
      if (picker) {
        CNContactPicker* obj = (__bridge CNContactPicker*)picker;
        obj.delegate = nil;
        ReleaseObjC(picker);
      }
      ReleaseObjC(delegate);
    };
    if (picker || delegate) {
      if (!RunOnMainThread(release_both)) {
        release_both();
      }
    }
  }
};

ContactPicker::ContactPicker() : pimpl_(std::make_unique<Impl>()) {}

ContactPicker::~ContactPicker() = default;

bool ContactPicker::IsSupported() {
  return true;
}

void ContactPicker::PickContacts(
    bool /*allow_multiple*/,
    std::function<void(std::shared_ptr<ContactPickSession>)> callback) {
  if (!callback) {
    return;
  }

  auto* impl = pimpl_.get();
  {
    std::lock_guard<std::mutex> lock(impl->mutex);
    if (impl->in_flight) {
      detail::DeliverContactPickSession(
          std::move(callback),
          detail::ContactPickerAccess::MakeSession(
              ContactPickStatus::Failed, "A contact picker session is already in progress"));
      return;
    }
    impl->in_flight = true;
  }

  auto completion = std::make_shared<MacPickCompletion>();
  completion->callback = std::move(callback);
  completion->on_cleanup = [impl]() { impl->ReleaseActiveDeferred(); };

  auto present = [impl, completion]() {
    @autoreleasepool {
      NSView* anchor_view = FindAnchorView();
      if (!anchor_view) {
        completion->Finish(ContactPickStatus::Failed,
                           "No visible window available to anchor the contact picker popover", {});
        return;
      }

      CNContactPicker* picker = [[CNContactPicker alloc] init];
      NativeApiMacContactPickerDelegate* delegate =
          [[NativeApiMacContactPickerDelegate alloc] initWithCompletion:completion];

      if (!picker || !delegate) {
#if !__has_feature(objc_arc)
        [picker release];
        [delegate release];
#endif
        completion->Finish(ContactPickStatus::Failed,
                           "Failed to initialize CNContactPicker", {});
        return;
      }

      // Leaving displayedKeys empty instructs CNContactPicker to select whole CNContact objects
      // and invoke contactPicker:didSelectContact: instead of expanding individual properties.
      picker.displayedKeys = @[];
      picker.delegate = delegate;

      {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->active_picker = RetainObjC(picker);
        impl->active_delegate = RetainObjC(delegate);
      }

      const NSRect bounds = anchor_view.bounds;
      const NSRect anchor_rect =
          NSMakeRect(NSMidX(bounds), NSMidY(bounds), 1.0, 1.0);
      [picker showRelativeToRect:anchor_rect ofView:anchor_view preferredEdge:NSRectEdgeMinY];

#if !__has_feature(objc_arc)
      [picker release];
      [delegate release];
#endif
    }
  };

  if (!RunOnMainThread(std::move(present))) {
    completion->Finish(ContactPickStatus::Failed,
                       "Failed to dispatch contact picker presentation to the main thread", {});
  }
}

}  // namespace nativeapi
