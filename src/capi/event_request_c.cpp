// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "event_request_c.h"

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
#include "../foundation/event_request.h"

bool native_event_decision_accept(native_event_decision_t event_decision) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventDecision>(event_decision);
  if (!self) {
    return false;
  }
  try {
    return self->Accept();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_accept: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_accept: unexpected exception");
    return false;
  }
}

bool native_event_decision_cancel(native_event_decision_t event_decision) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventDecision>(event_decision);
  if (!self) {
    return false;
  }
  try {
    return self->Cancel();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_cancel: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_cancel: unexpected exception");
    return false;
  }
}

bool native_event_decision_is_pending(native_event_decision_t event_decision) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventDecision>(event_decision);
  if (!self) {
    return false;
  }
  try {
    return self->IsPending();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_is_pending: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_decision_is_pending: unexpected exception");
    return false;
  }
}

void native_event_decision_free(native_event_decision_t event_decision) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(event_decision);
}

bool native_event_request_is_cancelable(native_event_request_t event_request) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventRequest>(event_request);
  if (!self) {
    return false;
  }
  try {
    return self->IsCancelable();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_cancelable: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_cancelable: unexpected exception");
    return false;
  }
}

bool native_event_request_is_cancelled(native_event_request_t event_request) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventRequest>(event_request);
  if (!self) {
    return false;
  }
  try {
    return self->IsCancelled();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_cancelled: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_cancelled: unexpected exception");
    return false;
  }
}

bool native_event_request_is_pending(native_event_request_t event_request) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventRequest>(event_request);
  if (!self) {
    return false;
  }
  try {
    return self->IsPending();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_pending: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_is_pending: unexpected exception");
    return false;
  }
}

bool native_event_request_cancel(native_event_request_t event_request) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventRequest>(event_request);
  if (!self) {
    return false;
  }
  try {
    return self->Cancel();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_cancel: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_cancel: unexpected exception");
    return false;
  }
}

native_event_decision_t native_event_request_defer(native_event_request_t event_request) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::EventRequest>(event_request);
  if (!self) {
    return 0;
  }
  try {
    return nativeapi::HandleTable::GetInstance().Insert(self->Defer());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_defer: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_event_request_defer: unexpected exception");
    return 0;
  }
}

void native_event_request_free(native_event_request_t event_request) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(event_request);
}

