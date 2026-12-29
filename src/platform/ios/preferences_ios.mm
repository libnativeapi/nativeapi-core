#import <Foundation/Foundation.h>
#include "../../foundation/log.h"
#include "../../preferences.h"

namespace nativeapi {
namespace {

template <typename T>
T Retain(T value) {
#if !__has_feature(objc_arc)
  [value retain];
#endif
  return value;
}

template <typename T>
void Release(T value) {
#if !__has_feature(objc_arc)
  [value release];
#else
  (void)value;
#endif
}

NSString* ToNSString(const std::string& value) {
  if (value.find('\0') != std::string::npos)
    return nil;
  return [NSString stringWithUTF8String:value.c_str()];
}

std::string FromNSString(NSString* value) {
  if (!value)
    return {};
  const char* utf8 = [value UTF8String];
  return utf8 ? std::string(utf8, [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) : "";
}

}  // namespace

class Preferences::Impl {
 public:
  explicit Impl(const std::string& scope) : scope_(scope) {
    @autoreleasepool {
      if (scope.rfind("group.", 0) == 0) {
        is_app_group_ = true;
        NSString* suite = ToNSString(scope);
        if (suite) {
          suite_name_ = Retain(suite);
          user_defaults_ = [[NSUserDefaults alloc] initWithSuiteName:suite_name_];
        }
        if (!user_defaults_) {
          NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults initWithSuiteName failed for App Group '"
                                                << scope << "'");
        }
      } else {
        is_app_group_ = false;
        user_defaults_ = Retain([NSUserDefaults standardUserDefaults]);
        // A dotted key in scope "a" must never address an entry in scope "a.b".
        key_prefix_ = "nativeapi:" + std::to_string(scope.size()) + ":" + scope + ":";
        NSString* prefix = ToNSString(key_prefix_);
        if (prefix) {
          ns_prefix_ = Retain(prefix);
        }
      }
    }
  }

  ~Impl() {
    Release(user_defaults_);
    Release(suite_name_);
    Release(ns_prefix_);
    user_defaults_ = nil;
    suite_name_ = nil;
    ns_prefix_ = nil;
  }

  bool Set(const std::string& key, const std::string& value) {
    @autoreleasepool {
      @try {
        if (!user_defaults_)
          return false;
        NSString* ns_key = StorageKey(key);
        NSString* ns_value = ToNSString(value);
        if (!ns_key || !ns_value)
          return false;
        [user_defaults_ setObject:ns_value forKey:ns_key];
        return true;
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults Set threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
        return false;
      }
    }
  }

  std::optional<std::string> GetOptional(const std::string& key) const {
    @autoreleasepool {
      @try {
        if (!user_defaults_)
          return std::nullopt;
        NSString* ns_key = StorageKey(key);
        if (!ns_key)
          return std::nullopt;

        id obj = nil;
        if (is_app_group_) {
          NSDictionary* domain = [user_defaults_ persistentDomainForName:suite_name_];
          obj = domain ? [domain objectForKey:ns_key] : nil;
        } else {
          obj = [user_defaults_ objectForKey:ns_key];
        }

        if ([obj isKindOfClass:[NSString class]]) {
          return FromNSString(static_cast<NSString*>(obj));
        }
        return std::nullopt;
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults GetOptional threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
        return std::nullopt;
      }
    }
  }

  std::string Get(const std::string& key, const std::string& default_value) const {
    auto value = GetOptional(key);
    return value.has_value() ? *value : default_value;
  }

  bool Remove(const std::string& key) {
    @autoreleasepool {
      @try {
        if (!user_defaults_)
          return false;
        NSString* ns_key = StorageKey(key);
        if (!ns_key)
          return false;

        id existing = nil;
        if (is_app_group_) {
          NSDictionary* domain = [user_defaults_ persistentDomainForName:suite_name_];
          existing = domain ? [domain objectForKey:ns_key] : nil;
        } else {
          existing = [user_defaults_ objectForKey:ns_key];
        }

        if (!existing)
          return false;

        [user_defaults_ removeObjectForKey:ns_key];
        return true;
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults Remove threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
        return false;
      }
    }
  }

  bool Clear() {
    @autoreleasepool {
      @try {
        if (!user_defaults_)
          return false;
        if (is_app_group_) {
          [user_defaults_ removePersistentDomainForName:suite_name_];
          return true;
        }
        if (!ns_prefix_)
          return false;
        NSDictionary* dict = [user_defaults_ dictionaryRepresentation];
        for (NSString* key in dict) {
          if ([key hasPrefix:ns_prefix_]) {
            [user_defaults_ removeObjectForKey:key];
          }
        }
        return true;
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults Clear threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
        return false;
      }
    }
  }

  bool Contains(const std::string& key) const {
    @autoreleasepool {
      @try {
        if (!user_defaults_)
          return false;
        NSString* ns_key = StorageKey(key);
        if (!ns_key)
          return false;
        if (is_app_group_) {
          NSDictionary* domain = [user_defaults_ persistentDomainForName:suite_name_];
          return domain != nil && [domain objectForKey:ns_key] != nil;
        }
        return [user_defaults_ objectForKey:ns_key] != nil;
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults Contains threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
        return false;
      }
    }
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    auto all = GetAll();
    keys.reserve(all.size());
    for (const auto& entry : all) {
      keys.push_back(entry.first);
    }
    return keys;
  }

  size_t GetSize() const { return GetAll().size(); }

  std::map<std::string, std::string> GetAll() const {
    @autoreleasepool {
      std::map<std::string, std::string> result;
      @try {
        if (!user_defaults_)
          return result;
        if (is_app_group_) {
          NSDictionary* domain = [user_defaults_ persistentDomainForName:suite_name_];
          for (NSString* key in domain) {
            id value = [domain objectForKey:key];
            if ([value isKindOfClass:[NSString class]]) {
              result[FromNSString(key)] = FromNSString(static_cast<NSString*>(value));
            }
          }
          return result;
        }
        if (!ns_prefix_)
          return result;
        NSDictionary* dict = [user_defaults_ dictionaryRepresentation];
        const NSUInteger prefix_len = [ns_prefix_ length];
        for (NSString* key in dict) {
          if (![key hasPrefix:ns_prefix_])
            continue;
          id value = [dict objectForKey:key];
          if ([value isKindOfClass:[NSString class]]) {
            NSString* stripped = [key substringFromIndex:prefix_len];
            result[FromNSString(stripped)] = FromNSString(static_cast<NSString*>(value));
          }
        }
      } @catch (NSException* e) {
        NATIVEAPI_LOG_WARN("Preferences", "NSUserDefaults GetAll threw exception: "
                                              << (e.reason ? [e.reason UTF8String] : "unknown"));
      }
      return result;
    }
  }

  const std::string& GetScope() const { return scope_; }

 private:
  NSString* StorageKey(const std::string& key) const {
    if (is_app_group_) {
      return ToNSString(key);
    }
    if (!ns_prefix_)
      return nil;
    return ToNSString(key_prefix_ + key);
  }

  std::string scope_;
  std::string key_prefix_;
  bool is_app_group_ = false;
  NSUserDefaults* user_defaults_ = nil;
  NSString* suite_name_ = nil;
  NSString* ns_prefix_ = nil;
};

bool Preferences::IsSupported() {
  return true;
}

Preferences::Preferences() : Preferences("default") {}

Preferences::Preferences(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

Preferences::~Preferences() = default;

bool Preferences::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

std::string Preferences::Get(const std::string& key, const std::string& default_value) const {
  return pimpl_->Get(key, default_value);
}

std::optional<std::string> Preferences::GetOptional(const std::string& key) const {
  return pimpl_->GetOptional(key);
}

bool Preferences::Remove(const std::string& key) {
  return pimpl_->Remove(key);
}

bool Preferences::Clear() {
  return pimpl_->Clear();
}

bool Preferences::Contains(const std::string& key) const {
  return pimpl_->Contains(key);
}

std::vector<std::string> Preferences::GetKeys() const {
  return pimpl_->GetKeys();
}

size_t Preferences::GetSize() const {
  return pimpl_->GetSize();
}

std::map<std::string, std::string> Preferences::GetAll() const {
  return pimpl_->GetAll();
}

std::string Preferences::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
