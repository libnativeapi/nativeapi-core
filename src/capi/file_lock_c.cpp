// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_lock_c.h"
#include "capi_helpers.h"
#include "../file_lock.h"

native_file_lock_t native_file_lock_create(const char* path) {
  return nativeapi::capi::Call<native_file_lock_t>("native_file_lock_create", 0, [&]() -> native_file_lock_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::FileLock>(std::string(path ? path : ""))); });
}

bool native_file_lock_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_file_lock_is_supported", false, [&]() -> bool { return nativeapi::FileLock::IsSupported(); });
}

native_file_lock_id_t native_file_lock_get_id(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, native_file_lock_id_t>(file_lock, "native_file_lock_get_id", 0, [&](const auto& self) -> native_file_lock_id_t { return self->GetId(); });
}

char* native_file_lock_get_path(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, char*>(file_lock, "native_file_lock_get_path", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetPath()); });
}

bool native_file_lock_lock(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, bool>(file_lock, "native_file_lock_lock", false, [&](const auto& self) -> bool { return self->Lock(); });
}

bool native_file_lock_try_lock(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, bool>(file_lock, "native_file_lock_try_lock", false, [&](const auto& self) -> bool { return self->TryLock(); });
}

bool native_file_lock_unlock(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, bool>(file_lock, "native_file_lock_unlock", false, [&](const auto& self) -> bool { return self->Unlock(); });
}

bool native_file_lock_is_locked(native_file_lock_t file_lock) {
  return nativeapi::capi::WithHandle<nativeapi::FileLock, bool>(file_lock, "native_file_lock_is_locked", false, [&](const auto& self) -> bool { return self->IsLocked(); });
}

void native_file_lock_free(native_file_lock_t file_lock) { nativeapi::capi::Release(file_lock); }

