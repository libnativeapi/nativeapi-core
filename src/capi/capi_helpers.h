// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "common_c.h"
#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/handle_table.h"
#include "../foundation/log.h"

namespace nativeapi::capi {

template <typename Ret, typename Fn>
inline Ret Call(const char* fn, Ret fallback, Fn&& body) {
  try {
    return body();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", fn << ": unexpected exception: " << e.what());
    return fallback;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", fn << ": unexpected exception");
    return fallback;
  }
}

template <typename Fn>
inline void CallVoid(const char* fn, Fn&& body) {
  try {
    body();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", fn << ": unexpected exception: " << e.what());
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", fn << ": unexpected exception");
  }
}

template <typename T, typename Ret, typename Fn>
inline Ret WithHandle(uint64_t handle, const char* fn, Ret fallback, Fn&& body) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<T>(handle);
  if (!self) return fallback;
  return Call<Ret>(fn, std::move(fallback), [&]() -> Ret { return body(self); });
}

template <typename T, typename Fn>
inline void WithHandleVoid(uint64_t handle, const char* fn, Fn&& body) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<T>(handle);
  if (!self) return;
  CallVoid(fn, [&] { body(self); });
}

template <typename T>
inline uint64_t Insert(std::shared_ptr<T> obj) {
  return nativeapi::HandleTable::GetInstance().Insert(std::move(obj));
}

template <typename T>
inline uint64_t InsertValue(T value) {
  return nativeapi::HandleTable::GetInstance().Insert(std::make_shared<T>(std::move(value)));
}

template <typename T>
inline uint64_t InsertOptional(const std::optional<std::shared_ptr<T>>& value) {
  return value ? nativeapi::HandleTable::GetInstance().Insert(*value) : 0;
}

inline char* OptionalToCStr(const std::optional<std::string>& value) {
  return value ? (value->empty() ? new char[1]{0} : to_c_str(*value)) : nullptr;
}

inline void Release(uint64_t handle) {
  nativeapi::HandleTable::GetInstance().Release(handle);
}

template <typename T>
inline void* GetNativeObject(uint64_t handle) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<T>(handle);
  return self ? self->GetNativeObject() : nullptr;
}

template <typename ListT, typename ElemT, ElemT* ListT::*Field, typename T>
inline ListT MakeSharedHandleList(const std::vector<std::shared_ptr<T>>& items) {
  ListT list = {};
  if (items.empty()) return list;
  list.*Field = new (std::nothrow) ElemT[items.size()]();
  if (!(list.*Field)) return list;
  size_t inserted = 0;
  try {
    for (size_t i = 0; i < items.size(); ++i) {
      (list.*Field)[i] = Insert(items[i]);
      ++inserted;
    }
  } catch (...) {
    for (size_t i = 0; i < inserted; ++i) Release((list.*Field)[i]);
    delete[] (list.*Field);
    list.*Field = nullptr;
    list.count = 0;
    throw;
  }
  list.count = static_cast<long>(items.size());
  return list;
}

template <typename ListT, typename ElemT, ElemT* ListT::*Field, typename T>
inline ListT MakeValueHandleList(const std::vector<T>& items) {
  ListT list = {};
  if (items.empty()) return list;
  list.*Field = new (std::nothrow) ElemT[items.size()]();
  if (!(list.*Field)) return list;
  size_t inserted = 0;
  try {
    for (size_t i = 0; i < items.size(); ++i) {
      (list.*Field)[i] = InsertValue(items[i]);
      ++inserted;
    }
  } catch (...) {
    for (size_t i = 0; i < inserted; ++i) Release((list.*Field)[i]);
    delete[] (list.*Field);
    list.*Field = nullptr;
    list.count = 0;
    throw;
  }
  list.count = static_cast<long>(items.size());
  return list;
}

template <typename ListT, typename ElemT, ElemT* ListT::*Field>
inline void FreeHandleList(ListT* list) {
  if (!list || !(list->*Field)) return;
  for (long i = 0; i < list->count; ++i) Release((list->*Field)[i]);
  delete[] (list->*Field);
  list->*Field = nullptr;
  list->count = 0;
}

template <typename ListT, typename ElemT, ElemT* ListT::*Field>
inline void ReleaseHandleList(ListT* list) {
  if (!list) return;
  delete[] (list->*Field);
  list->*Field = nullptr;
  list->count = 0;
}

template <typename ListT>
inline void FreeEnumList(ListT* list) {
  if (!list) return;
  std::free(list->values);
  list->values = nullptr;
  list->count = 0;
}

template <typename T, void (*FreeFn)(T*)>
struct EventGuard {
  T* value;
  ~EventGuard() { FreeFn(value); }
};

template <typename EventT, typename CEventT, bool (*ConvertFn)(const EventT&, CEventT*),
          void (*FreeFn)(CEventT*), typename EmitterT, typename CallbackT>
inline native_listener_id_t AddSyncListener(EmitterT& emitter, CallbackT callback,
                                          std::shared_ptr<UserData> holder) {
  if (!callback) return 0;
  try {
    return static_cast<native_listener_id_t>(emitter.template AddListener<EventT>(
        [callback, holder = std::move(holder)](const EventT& event) {
          if (holder->revoked()) return;
          CEventT c_event = {};
          EventGuard<CEventT, FreeFn> guard{&c_event};
          if (!ConvertFn(event, &c_event)) return;
          callback(&c_event, holder->get());
        }));
  } catch (...) {
    return 0;
  }
}

#ifdef NATIVEAPI_CAPI_HAS_EVENT_DELIVERY
template <typename EventT, typename CEventT, bool (*ConvertFn)(const EventT&, CEventT*),
          void (*FreeFn)(CEventT*), typename EmitterT, typename CallbackT, typename ExtractReqFn>
inline native_listener_id_t AddAsyncListener(EmitterT& emitter, CallbackT callback,
                                           std::shared_ptr<UserData> holder,
                                           ExtractReqFn&& extract_req) {
  if (!callback) return 0;
  try {
    auto registration = std::make_shared<EventDeliveryRegistration>(std::move(holder));
    return static_cast<native_listener_id_t>(
        nativeapi::detail::EventListenerDispatch::AddListener<EventT>(
            emitter,
            [callback, registration, extract = std::forward<ExtractReqFn>(extract_req)](
                const EventT& event) {
              if (registration->context->holder->revoked()) return;
              std::shared_ptr<nativeapi::EventRequest> request = extract(event);
              auto vote = request && request->IsCancelable() ? request->Defer() : nullptr;
              native_event_delivery_t delivery = 0;
              try {
                auto payload = std::shared_ptr<CEventT>(
                    new CEventT{}, [](CEventT* value) { FreeFn(value); delete value; });
                if (!ConvertFn(event, payload.get())) {
                  if (request) request->Cancel();
                  return;
                }
                auto* event_pointer = payload.get();
                auto lease = std::make_shared<EventDelivery>(
                    registration->context, std::move(payload), std::move(vote));
                delivery = Insert(lease);
                callback(event_pointer, delivery, registration->context->holder->get());
              } catch (...) {
                if (request) request->Cancel();
                if (delivery) native_event_delivery_complete(delivery, false);
              }
            },
            registration->context->active));
  } catch (...) {
    return 0;
  }
}
#endif

template <typename EmitterT>
inline bool RemoveListener(EmitterT& emitter, native_listener_id_t listener_id) {
  try {
    return emitter.RemoveListener(static_cast<size_t>(listener_id));
  } catch (...) {
    return false;
  }
}

}  // namespace nativeapi::capi
