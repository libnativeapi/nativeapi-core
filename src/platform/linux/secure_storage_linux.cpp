#include "../../foundation/log.h"
#include "../../secure_storage.h"
#include "../shared/secure_storage_common.h"

#include <dlfcn.h>
#include <gio/gio.h>
#include <glib.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace nativeapi {
namespace {

using namespace secure_storage_detail;

// ABI-stable C definitions matching libsecret-1.so.0 (avoiding a hard compile-time
// dependency on libsecret-1-dev).
enum SecretSchemaFlags : int {
  kSecretSchemaNone = 0,
  kSecretSchemaDontMatchName = 1 << 1,
};

enum SecretSchemaAttributeType : int {
  kSecretSchemaAttributeString = 0,
  kSecretSchemaAttributeInteger = 1,
  kSecretSchemaAttributeBoolean = 2,
};

enum SecretServiceFlags : int {
  kSecretServiceNone = 0,
};

enum SecretSearchFlags : int {
  kSecretSearchNone = 0,
  kSecretSearchAll = 1 << 1,
  kSecretSearchUnlock = 1 << 2,
  kSecretSearchLoadSecrets = 1 << 3,
};

struct SecretSchemaAttribute {
  const gchar* name;
  SecretSchemaAttributeType type;
};

struct SecretSchema {
  const gchar* name;
  SecretSchemaFlags flags;
  SecretSchemaAttribute attributes[32];
  gint reserved;
  gpointer reserved1;
  gpointer reserved2;
  gpointer reserved3;
  gpointer reserved4;
  gpointer reserved5;
  gpointer reserved6;
  gpointer reserved7;
};

struct SecretService;
struct SecretItem;
struct SecretValue;

constexpr const gchar* kSecretCollectionDefault = "default";
constexpr const char* kAttrScope = "nativeapi_scope";
constexpr const char* kAttrKey = "nativeapi_key";
constexpr const char* kPayloadPrefix = "v1:";

const SecretSchema& StorageSchema() {
  static const SecretSchema schema = {
      "org.libnativeapi.SecureStorage",
      kSecretSchemaNone,
      {
          {kAttrScope, kSecretSchemaAttributeString},
          {kAttrKey, kSecretSchemaAttributeString},
          {nullptr, kSecretSchemaAttributeString},
      },
      0,
      nullptr,
      nullptr,
      nullptr,
      nullptr,
      nullptr,
      nullptr,
      nullptr,
  };
  return schema;
}

struct LibSecretApi {
  using ServiceGetSyncFn = SecretService* (*)(SecretServiceFlags, GCancellable*, GError**);
  using PasswordStorevSyncFn = gboolean (*)(const SecretSchema*,
                                            GHashTable*,
                                            const gchar*,
                                            const gchar*,
                                            const gchar*,
                                            GCancellable*,
                                            GError**);
  using PasswordLookupvSyncFn = gchar* (*)(const SecretSchema*,
                                           GHashTable*,
                                           GCancellable*,
                                           GError**);
  using PasswordFreeFn = void (*)(gchar*);
  using PasswordClearvSyncFn = gboolean (*)(const SecretSchema*,
                                            GHashTable*,
                                            GCancellable*,
                                            GError**);
  using ServiceSearchSyncFn = GList* (*)(SecretService*,
                                         const SecretSchema*,
                                         GHashTable*,
                                         SecretSearchFlags,
                                         GCancellable*,
                                         GError**);
  using ItemGetAttributesFn = GHashTable* (*)(SecretItem*);
  using ItemGetSecretFn = SecretValue* (*)(SecretItem*);
  using ItemGetLockedFn = gboolean (*)(SecretItem*);
  using ValueGetTextFn = const gchar* (*)(SecretValue*);
  using ValueUnrefFn = void (*)(gpointer);

  void* handle = nullptr;
  ServiceGetSyncFn service_get_sync = nullptr;
  PasswordStorevSyncFn password_storev_sync = nullptr;
  PasswordLookupvSyncFn password_lookupv_sync = nullptr;
  PasswordFreeFn password_free = nullptr;
  PasswordClearvSyncFn password_clearv_sync = nullptr;
  ServiceSearchSyncFn service_search_sync = nullptr;
  ItemGetAttributesFn item_get_attributes = nullptr;
  ItemGetSecretFn item_get_secret = nullptr;
  ItemGetLockedFn item_get_locked = nullptr;
  ValueGetTextFn value_get_text = nullptr;
  ValueUnrefFn value_unref = nullptr;

  bool loaded = false;

  LibSecretApi() {
    handle = dlopen("libsecret-1.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!handle) {
      return;
    }
    auto load = [this](const char* sym) -> void* { return dlsym(handle, sym); };
    service_get_sync = reinterpret_cast<ServiceGetSyncFn>(load("secret_service_get_sync"));
    password_storev_sync =
        reinterpret_cast<PasswordStorevSyncFn>(load("secret_password_storev_sync"));
    password_lookupv_sync =
        reinterpret_cast<PasswordLookupvSyncFn>(load("secret_password_lookupv_sync"));
    password_free = reinterpret_cast<PasswordFreeFn>(load("secret_password_free"));
    password_clearv_sync =
        reinterpret_cast<PasswordClearvSyncFn>(load("secret_password_clearv_sync"));
    service_search_sync =
        reinterpret_cast<ServiceSearchSyncFn>(load("secret_service_search_sync"));
    item_get_attributes =
        reinterpret_cast<ItemGetAttributesFn>(load("secret_item_get_attributes"));
    item_get_secret = reinterpret_cast<ItemGetSecretFn>(load("secret_item_get_secret"));
    item_get_locked = reinterpret_cast<ItemGetLockedFn>(load("secret_item_get_locked"));
    value_get_text = reinterpret_cast<ValueGetTextFn>(load("secret_value_get_text"));
    value_unref = reinterpret_cast<ValueUnrefFn>(load("secret_value_unref"));

    loaded = service_get_sync && password_storev_sync && password_lookupv_sync && password_free &&
             password_clearv_sync && service_search_sync && item_get_attributes &&
             item_get_secret && item_get_locked && value_get_text && value_unref;
  }
};

const LibSecretApi& GetLibSecret() {
  static LibSecretApi api;
  return api;
}

GHashTable* MakeAttributes(const std::string& scope, const std::string* key) {
  GHashTable* attrs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
  g_hash_table_insert(attrs, g_strdup(kAttrScope), g_strdup(scope.c_str()));
  if (key != nullptr) {
    g_hash_table_insert(attrs, g_strdup(kAttrKey), g_strdup(key->c_str()));
  }
  return attrs;
}

bool DecodeStoredPayload(const char* secret_text, std::string& out_value) {
  if (!secret_text) {
    return false;
  }
  const std::string raw(secret_text);
  const size_t prefix_len = std::strlen(kPayloadPrefix);
  if (raw.size() < prefix_len || raw.compare(0, prefix_len, kPayloadPrefix) != 0) {
    return false;
  }
  return Base64Decode(raw.substr(prefix_len), out_value);
}

SecureStorageStatus MapGError(GError* error) {
  if (!error) {
    return SecureStorageStatus::IoError;
  }
  if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
    return SecureStorageStatus::DeviceLocked;
  }
  const std::string msg = error->message ? std::string(error->message) : std::string();
  if (msg.find("locked") != std::string::npos || msg.find("Locked") != std::string::npos ||
      msg.find("dismiss") != std::string::npos || msg.find("cancelled") != std::string::npos) {
    return SecureStorageStatus::DeviceLocked;
  }
  if (msg.find("org.freedesktop.secrets") != std::string::npos ||
      msg.find("ServiceUnknown") != std::string::npos ||
      msg.find("Cannot autolaunch") != std::string::npos ||
      msg.find("No such service") != std::string::npos) {
    return SecureStorageStatus::Unsupported;
  }
  if (msg.find("denied") != std::string::npos || msg.find("Denied") != std::string::npos ||
      msg.find("permission") != std::string::npos) {
    return SecureStorageStatus::AccessDenied;
  }
  return SecureStorageStatus::IoError;
}

SecretService* AcquireSecretService(SecureStorageStatus& out_status) {
  const auto& api = GetLibSecret();
  if (!api.loaded) {
    out_status = SecureStorageStatus::Unsupported;
    return nullptr;
  }
  GError* error = nullptr;
  SecretService* service = api.service_get_sync(kSecretServiceNone, nullptr, &error);
  if (!service) {
    out_status = error ? MapGError(error) : SecureStorageStatus::Unsupported;
    if (error) {
      g_error_free(error);
    }
    return nullptr;
  }
  out_status = SecureStorageStatus::Ok;
  return service;
}

}  // namespace

class SecureStorage::Impl {
 public:
  explicit Impl(std::string scope) : scope_(std::move(scope)) {}

  ~Impl() = default;

  void SetAccessibility(SecureStorageAccessibility accessibility) {
    std::lock_guard<std::mutex> lock(mutex_);
    accessibility_ = accessibility;
  }

  SecureStorageAccessibility GetAccessibility() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return accessibility_;
  }

  bool Set(const std::string& key, const std::string& value) {
    if (!IsValidScope(scope_) || !IsValidKey(key) || !IsValidValueSize(value.size())) {
      return false;
    }
    SecureStorageStatus probe_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(probe_status);
    if (!service) {
      return false;
    }
    g_object_unref(service);

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, &key);
    const std::string label = "nativeapi:" + scope_ + ":" + key;
    const std::string encoded = std::string(kPayloadPrefix) + Base64Encode(value);

    GError* error = nullptr;
    const gboolean ok = api.password_storev_sync(
        &StorageSchema(), attrs, kSecretCollectionDefault, label.c_str(), encoded.c_str(), nullptr,
        &error);
    g_hash_table_unref(attrs);
    if (!ok) {
      if (error) {
        NATIVEAPI_LOG_ERROR("SecureStorage",
                            "libsecret store failed: " << (error->message ? error->message : ""));
        g_error_free(error);
      }
      return false;
    }
    return true;
  }

  SecureReadResult Read(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return {SecureStorageStatus::InvalidArgument, {}};
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return {svc_status, {}};
    }
    g_object_unref(service);

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, &key);
    GError* error = nullptr;
    gchar* secret = api.password_lookupv_sync(&StorageSchema(), attrs, nullptr, &error);
    g_hash_table_unref(attrs);

    if (error) {
      const SecureStorageStatus st = MapGError(error);
      NATIVEAPI_LOG_ERROR("SecureStorage",
                          "libsecret lookup failed: " << (error->message ? error->message : ""));
      g_error_free(error);
      if (secret) {
        api.password_free(secret);
      }
      return {st, {}};
    }
    if (!secret) {
      return {SecureStorageStatus::NotFound, {}};
    }

    std::string decoded;
    const bool valid = DecodeStoredPayload(secret, decoded);
    api.password_free(secret);
    if (!valid) {
      return {SecureStorageStatus::AccessDenied, {}};
    }
    return {SecureStorageStatus::Ok, std::move(decoded)};
  }

  bool Remove(const std::string& key) {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return false;
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return false;
    }
    g_object_unref(service);

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, &key);
    GError* error = nullptr;
    const gboolean removed = api.password_clearv_sync(&StorageSchema(), attrs, nullptr, &error);
    g_hash_table_unref(attrs);
    if (error) {
      NATIVEAPI_LOG_ERROR("SecureStorage",
                          "libsecret clear failed: " << (error->message ? error->message : ""));
      g_error_free(error);
      return false;
    }
    return removed == TRUE;
  }

  bool Clear() {
    if (!IsValidScope(scope_)) {
      return false;
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return false;
    }
    g_object_unref(service);

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, nullptr);
    GError* error = nullptr;
    (void)api.password_clearv_sync(&StorageSchema(), attrs, nullptr, &error);
    g_hash_table_unref(attrs);
    if (error) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "libsecret Clear failed: "
                                               << (error->message ? error->message : ""));
      g_error_free(error);
      return false;
    }
    return true;
  }

  bool Contains(const std::string& key) const {
    if (!IsValidScope(scope_) || !IsValidKey(key)) {
      return false;
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return false;
    }

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, &key);
    GError* error = nullptr;
    GList* items = api.service_search_sync(service, &StorageSchema(), attrs, kSecretSearchNone,
                                           nullptr, &error);
    g_hash_table_unref(attrs);
    g_object_unref(service);
    if (error) {
      g_error_free(error);
      if (items) {
        g_list_free_full(items, g_object_unref);
      }
      return false;
    }
    const bool found = items != nullptr;
    if (items) {
      g_list_free_full(items, g_object_unref);
    }
    return found;
  }

  std::vector<std::string> GetKeys() const {
    std::vector<std::string> keys;
    if (!IsValidScope(scope_)) {
      return keys;
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return keys;
    }

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, nullptr);
    GError* error = nullptr;
    GList* items = api.service_search_sync(service, &StorageSchema(), attrs, kSecretSearchAll,
                                           nullptr, &error);
    g_hash_table_unref(attrs);
    g_object_unref(service);
    if (error) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "libsecret GetKeys failed: "
                                               << (error->message ? error->message : ""));
      g_error_free(error);
      if (items) {
        g_list_free_full(items, g_object_unref);
      }
      return keys;
    }

    for (GList* it = items; it != nullptr; it = it->next) {
      auto* item = static_cast<SecretItem*>(it->data);
      if (!item) continue;
      GHashTable* item_attrs = api.item_get_attributes(item);
      if (!item_attrs) continue;
      const auto* key_val =
          static_cast<const gchar*>(g_hash_table_lookup(item_attrs, kAttrKey));
      if (key_val) {
        keys.emplace_back(key_val);
      }
      g_hash_table_unref(item_attrs);
    }
    if (items) {
      g_list_free_full(items, g_object_unref);
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
  }

  std::map<std::string, std::string> GetAll() const {
    std::map<std::string, std::string> values;
    if (!IsValidScope(scope_)) {
      return values;
    }
    SecureStorageStatus svc_status = SecureStorageStatus::Ok;
    SecretService* service = AcquireSecretService(svc_status);
    if (!service) {
      return values;
    }

    const auto& api = GetLibSecret();
    GHashTable* attrs = MakeAttributes(scope_, nullptr);
    GError* error = nullptr;
    const auto flags = static_cast<SecretSearchFlags>(
        kSecretSearchAll | kSecretSearchUnlock | kSecretSearchLoadSecrets);
    GList* items =
        api.service_search_sync(service, &StorageSchema(), attrs, flags, nullptr, &error);
    g_hash_table_unref(attrs);
    g_object_unref(service);
    if (error) {
      NATIVEAPI_LOG_ERROR("SecureStorage", "libsecret GetAll failed: "
                                               << (error->message ? error->message : ""));
      g_error_free(error);
      if (items) {
        g_list_free_full(items, g_object_unref);
      }
      return values;
    }

    for (GList* it = items; it != nullptr; it = it->next) {
      auto* item = static_cast<SecretItem*>(it->data);
      if (!item || api.item_get_locked(item)) continue;
      GHashTable* item_attrs = api.item_get_attributes(item);
      if (!item_attrs) continue;
      const auto* key_val =
          static_cast<const gchar*>(g_hash_table_lookup(item_attrs, kAttrKey));
      std::string key;
      const bool has_key = key_val != nullptr;
      if (has_key) {
        key.assign(key_val);
      }
      g_hash_table_unref(item_attrs);
      if (!has_key) continue;

      SecretValue* sv = api.item_get_secret(item);
      if (!sv) continue;
      std::string decoded;
      if (DecodeStoredPayload(api.value_get_text(sv), decoded)) {
        values.emplace(std::move(key), std::move(decoded));
      }
      api.value_unref(sv);
    }
    if (items) {
      g_list_free_full(items, g_object_unref);
    }
    return values;
  }

  std::string GetScope() const { return scope_; }

 private:
  std::string scope_;
  mutable std::mutex mutex_;
  SecureStorageAccessibility accessibility_ = SecureStorageAccessibility::AfterFirstUnlock;
};

bool SecureStorage::IsSupported() {
  SecureStorageStatus status = SecureStorageStatus::Ok;
  SecretService* service = AcquireSecretService(status);
  if (!service) {
    return false;
  }
  g_object_unref(service);
  return true;
}

SecureStorage::SecureStorage() : SecureStorage("default") {}

SecureStorage::SecureStorage(const std::string& scope) : pimpl_(std::make_unique<Impl>(scope)) {}

SecureStorage::~SecureStorage() = default;

void SecureStorage::SetAccessibility(SecureStorageAccessibility accessibility) {
  pimpl_->SetAccessibility(accessibility);
}

SecureStorageAccessibility SecureStorage::GetAccessibility() const {
  return pimpl_->GetAccessibility();
}

bool SecureStorage::Set(const std::string& key, const std::string& value) {
  return pimpl_->Set(key, value);
}

SecureReadResult SecureStorage::Read(const std::string& key) const {
  return pimpl_->Read(key);
}

bool SecureStorage::Remove(const std::string& key) {
  return pimpl_->Remove(key);
}

bool SecureStorage::Clear() {
  return pimpl_->Clear();
}

bool SecureStorage::Contains(const std::string& key) const {
  return pimpl_->Contains(key);
}

std::vector<std::string> SecureStorage::GetKeys() const {
  return pimpl_->GetKeys();
}

std::map<std::string, std::string> SecureStorage::GetAll() const {
  return pimpl_->GetAll();
}

std::string SecureStorage::GetScope() const {
  return pimpl_->GetScope();
}

}  // namespace nativeapi
