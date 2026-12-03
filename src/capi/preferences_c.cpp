// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "preferences_c.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/log.h"
#include "../foundation/handle_table.h"
#include "../preferences.h"

native_preferences_t native_preferences_create(void) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Preferences>());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_create: unexpected exception");
    return 0;
  }
}

native_preferences_t native_preferences_create_with_scope(const char* scope) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Preferences>(std::string(scope ? scope : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_create_with_scope: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_create_with_scope: unexpected exception");
    return 0;
  }
}

bool native_preferences_set(native_preferences_t preferences, const char* key, const char* value) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return false;
  }
  try {
    return self->Set(std::string(key ? key : ""), std::string(value ? value : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_set: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_set: unexpected exception");
    return false;
  }
}

char* native_preferences_get(native_preferences_t preferences, const char* key, const char* default_value) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->Get(std::string(key ? key : ""), std::string(default_value ? default_value : "")));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get: unexpected exception");
    return nullptr;
  }
}

bool native_preferences_remove(native_preferences_t preferences, const char* key) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return false;
  }
  try {
    return self->Remove(std::string(key ? key : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_remove: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_remove: unexpected exception");
    return false;
  }
}

bool native_preferences_clear(native_preferences_t preferences) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return false;
  }
  try {
    return self->Clear();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_clear: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_clear: unexpected exception");
    return false;
  }
}

bool native_preferences_contains(native_preferences_t preferences, const char* key) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return false;
  }
  try {
    return self->Contains(std::string(key ? key : ""));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_contains: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_contains: unexpected exception");
    return false;
  }
}

native_string_list_t native_preferences_get_keys(native_preferences_t preferences) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    native_string_list_t empty = {};
    return empty;
  }
  try {
    return to_c_string_list(self->GetKeys());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_keys: unexpected exception: " << e.what());
    native_string_list_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_keys: unexpected exception");
    native_string_list_t empty = {};
    return empty;
  }
}

unsigned long native_preferences_get_size(native_preferences_t preferences) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return 0;
  }
  try {
    return self->GetSize();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_size: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_size: unexpected exception");
    return 0;
  }
}

native_string_map_t native_preferences_get_all(native_preferences_t preferences) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    native_string_map_t empty = {};
    return empty;
  }
  try {
    return to_c_string_map(self->GetAll());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_all: unexpected exception: " << e.what());
    native_string_map_t empty = {};
    return empty;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_all: unexpected exception");
    native_string_map_t empty = {};
    return empty;
  }
}

char* native_preferences_get_scope(native_preferences_t preferences) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Preferences>(preferences);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetScope());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_scope: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_preferences_get_scope: unexpected exception");
    return nullptr;
  }
}

void native_preferences_free(native_preferences_t preferences) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(preferences);
}

