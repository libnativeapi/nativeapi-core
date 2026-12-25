// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "common_c.h"
#include <cstring>
#include <new>
#include "event_delivery.h"
#include "../foundation/dispatcher.h"
#include "../foundation/handle_table.h"
#include "user_data.h"

uint64_t native_handle_retain(uint64_t handle) { try { return nativeapi::HandleTable::GetInstance().Retain(handle); } catch (...) { return 0; } }
bool native_event_delivery_is_active(native_event_delivery_t delivery) {
  auto value = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::capi::EventDelivery>(delivery);
  return value && value->IsActive();
}

bool native_event_delivery_complete(native_event_delivery_t delivery, bool accept) {
  auto& table = nativeapi::HandleTable::GetInstance();
  auto value = table.Resolve<nativeapi::capi::EventDelivery>(delivery);
  if (!value || !value->Complete(accept)) return false;
  table.Release(delivery);
  return true;
}

void native_handle_finalize_u64(uint64_t handle) {
  const auto value = static_cast<nativeapi::HandleValue>(handle);
  // Always posted, even from the main thread: destroying a platform object
  // off it is unsafe, and a runtime shutting down revokes its callbacks in
  // its other finalizers first, which the destruction may otherwise call.
  auto release = [value] { nativeapi::HandleTable::GetInstance().Release(value); };
  if (!nativeapi::RunOnMainThread(release) && !nativeapi::IsMainThreadDispatchSupported()) release();
}

void native_handle_finalize(void* handle) {
  native_handle_finalize_u64(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle)));
}

void* native_handle_box(uint64_t handle) {
  return new (std::nothrow) uint64_t(handle);
}

void native_handle_box_free(void* boxed_handle) {
  delete static_cast<uint64_t*>(boxed_handle);
}

void native_handle_finalize_box(void* boxed_handle) {
  if (!boxed_handle) return;
  auto* box = static_cast<uint64_t*>(boxed_handle);
  const auto value = *box;
  delete box;
  native_handle_finalize_u64(value);
}

void native_user_data_revoke(void* user_data) {
  nativeapi::capi::RevokedUserData::Revoke(user_data);
}

native_bytes_t to_c_bytes(const std::vector<uint8_t>& value) {
  native_bytes_t result = {nullptr, 0};
  if (value.empty()) return result;
  result.data = new (std::nothrow) uint8_t[value.size()];
  if (!result.data) return result;
  std::memcpy(result.data, value.data(), value.size());
  result.length = value.size();
  return result;
}

void free_native_bytes(native_bytes_t bytes) {
  delete[] bytes.data;
}
