// Compile the Apple backend with deterministic substitutes for the entitlement
// and SecItem calls. Never inspect, change or prompt for a real credential.
#import <LocalAuthentication/LocalAuthentication.h>
#import <Security/SecTask.h>
#import <Security/Security.h>

#include <iostream>
#include <string>

namespace {
int failures = 0;
int calls = 0;
bool signed_host = true;
bool silent = true;
OSStatus read_status = errSecSuccess;
OSStatus update_status = errSecItemNotFound;
OSStatus add_status = errSecSuccess;
std::string writes;

void Check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::cerr << "FAIL: " << what << '\n';
  }
}

CFTypeRef TestEntitlement(SecTaskRef, CFStringRef name, CFErrorRef*) {
  Check(CFEqual(name, CFSTR("com.apple.application-identifier")), "use signed app ID");
  return signed_host ? CFRetain(CFSTR("TEAM.example.dev")) : nullptr;
}

void CheckQuery(CFDictionaryRef query) {
  ++calls;
  if (@available(macOS 10.15, *)) {
    Check(CFDictionaryGetValue(query, kSecUseDataProtectionKeychain) == kCFBooleanTrue,
          "always select the Data Protection Keychain");
  }
  Check(!CFDictionaryContainsKey(query, kSecAttrSynchronizable), "no synchronization");
  auto group = CFDictionaryGetValue(query, kSecAttrAccessGroup);
  Check(group && CFEqual(group, CFSTR("TEAM.example.dev")), "private access group");
  auto service = CFDictionaryGetValue(query, kSecAttrService);
  Check(service && CFEqual(service, CFSTR("test.scope")), "scope is preserved");
  LAContext* context =
      (__bridge LAContext*)CFDictionaryGetValue(query, kSecUseAuthenticationContext);
  Check(silent ? (context && context.interactionNotAllowed) : !context, "per-instance interaction");
}

OSStatus TestUpdate(CFDictionaryRef query, CFDictionaryRef attributes) {
  CheckQuery(query);
  writes += 'U';
  Check(CFDictionaryGetValue(attributes, kSecAttrAccessible) ==
            kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
        "update retains accessibility");
  Check(!CFDictionaryContainsKey(attributes, kSecUseAuthenticationContext),
        "context only in query");
  const auto result = update_status;
  update_status = errSecSuccess;
  return result;
}

OSStatus TestAdd(CFDictionaryRef query, CFTypeRef*) {
  CheckQuery(query);
  writes += 'A';
  Check(CFDictionaryGetValue(query, kSecAttrAccessible) ==
            kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
        "add retains accessibility");
  return add_status;
}

OSStatus TestCopy(CFDictionaryRef query, CFTypeRef* out) {
  CheckQuery(query);
  if (read_status != errSecSuccess)
    return read_status;
  if (CFDictionaryContainsKey(query, kSecReturnData)) {
    *out = CFRetain((__bridge CFDataRef)[@"value" dataUsingEncoding:NSUTF8StringEncoding]);
  } else {
    *out = CFRetain((__bridge CFArrayRef) @[ @{(__bridge NSString*)kSecAttrAccount : @"key"} ]);
  }
  return errSecSuccess;
}

OSStatus TestDelete(CFDictionaryRef query) {
  CheckQuery(query);
  writes += CFDictionaryContainsKey(query, kSecAttrAccount) ? 'D' : 'C';
  return errSecSuccess;
}
}  // namespace

#define SecTaskCopyValueForEntitlement TestEntitlement
#define SecItemUpdate TestUpdate
#define SecItemAdd TestAdd
#define SecItemCopyMatching TestCopy
#define SecItemDelete TestDelete
#include "../src/platform/shared/secure_storage_apple.inl"

int main() {
  @autoreleasepool {
    using namespace nativeapi;
    if (!SecureStorage::IsSupported())
      return 0;
    SecureStorage store("test.scope");
    store.SetInteractionAllowed(false);
    store.SetAccessibility(SecureStorageAccessibility::WhenUnlockedThisDeviceOnly);
    LAContext* probe = [[LAContext alloc] init];
    probe.interactionNotAllowed = YES;
    const bool configured = probe.interactionNotAllowed;
#if !__has_feature(objc_arc)
    [probe release];
#endif
    if (!configured) {
      Check(store.Read("key").status == SecureStorageStatus::Unsupported &&
                !store.Set("key", "value") && !store.Clear() && calls == 0,
            "unavailable authentication context fails before any Keychain call");
      std::cout << "Verified unavailable LocalAuthentication service\n";
      return failures == 0 ? 0 : 1;
    }
    Check(store.Set("key", "value") && writes == "UA", "update then add");
    writes.clear();
    update_status = errSecItemNotFound;
    add_status = errSecDuplicateItem;
    Check(store.WriteBase64("key", "dmFsdWU=") && writes == "UAU", "concurrent insert");
    writes.clear();
    update_status = errSecInteractionNotAllowed;
    Check(!store.Set("key", "replacement") && writes == "U", "no add or delete after denial");
    Check(store.Get("key") == "value" && store.ReadBase64("key").value == "dmFsdWU=", "reads");
    Check(store.Contains("key") && store.GetSize() == 1 && store.GetKeysWithPrefix("k").size() == 1,
          "metadata queries");
    Check(store.GetAll()["key"] == "value", "batch read");
    Check(store.Remove("key") && store.Clear() && writes == "UDC", "delete one or entire scope");

    for (auto status : {errSecInteractionNotAllowed, errSecMissingEntitlement, errSecAuthFailed}) {
      read_status = status;
      const int before = calls;
      Check(store.Read("key").status == SecureStorageStatus::AccessDenied &&
                store.ReadBase64("key").status == SecureStorageStatus::AccessDenied &&
                calls == before + 2,
            "no retry or false NotFound on denial");
    }
    read_status = errSecItemNotFound;
    Check(store.Read("key").status == SecureStorageStatus::NotFound, "actual missing key");
    silent = false;
    SecureStorage interactive("test.scope");
    read_status = errSecInteractionNotAllowed;
    Check(interactive.Read("key").status == SecureStorageStatus::DeviceLocked, "default handling");
    signed_host = false;
    const int before = calls;
    Check(store.Read("key").status == SecureStorageStatus::AccessDenied &&
              !store.Set("key", "value") && !store.Clear() && !interactive.Contains("key") &&
              calls == before,
          "unprovisioned host fails before SecItem access");
    return failures == 0 ? 0 : 1;
  }
}
