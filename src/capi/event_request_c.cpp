// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "event_request_c.h"
#include "capi_helpers.h"
#include "../foundation/event_request.h"

bool native_event_decision_accept(native_event_decision_t event_decision) {
  return nativeapi::capi::WithHandle<nativeapi::EventDecision, bool>(event_decision, "native_event_decision_accept", false, [&](const auto& self) -> bool { return self->Accept(); });
}

bool native_event_decision_cancel(native_event_decision_t event_decision) {
  return nativeapi::capi::WithHandle<nativeapi::EventDecision, bool>(event_decision, "native_event_decision_cancel", false, [&](const auto& self) -> bool { return self->Cancel(); });
}

bool native_event_decision_is_pending(native_event_decision_t event_decision) {
  return nativeapi::capi::WithHandle<nativeapi::EventDecision, bool>(event_decision, "native_event_decision_is_pending", false, [&](const auto& self) -> bool { return self->IsPending(); });
}

void native_event_decision_free(native_event_decision_t event_decision) { nativeapi::capi::Release(event_decision); }

bool native_event_request_is_cancelable(native_event_request_t event_request) {
  return nativeapi::capi::WithHandle<nativeapi::EventRequest, bool>(event_request, "native_event_request_is_cancelable", false, [&](const auto& self) -> bool { return self->IsCancelable(); });
}

bool native_event_request_is_cancelled(native_event_request_t event_request) {
  return nativeapi::capi::WithHandle<nativeapi::EventRequest, bool>(event_request, "native_event_request_is_cancelled", false, [&](const auto& self) -> bool { return self->IsCancelled(); });
}

bool native_event_request_is_pending(native_event_request_t event_request) {
  return nativeapi::capi::WithHandle<nativeapi::EventRequest, bool>(event_request, "native_event_request_is_pending", false, [&](const auto& self) -> bool { return self->IsPending(); });
}

bool native_event_request_cancel(native_event_request_t event_request) {
  return nativeapi::capi::WithHandle<nativeapi::EventRequest, bool>(event_request, "native_event_request_cancel", false, [&](const auto& self) -> bool { return self->Cancel(); });
}

native_event_decision_t native_event_request_defer(native_event_request_t event_request) {
  return nativeapi::capi::WithHandle<nativeapi::EventRequest, native_event_decision_t>(event_request, "native_event_request_defer", 0, [&](const auto& self) -> native_event_decision_t { return nativeapi::capi::Insert(self->Defer()); });
}

void native_event_request_free(native_event_request_t event_request) { nativeapi::capi::Release(event_request); }

