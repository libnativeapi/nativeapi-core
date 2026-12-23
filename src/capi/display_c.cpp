// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "display_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../display.h"

native_display_t native_display_create(void* display) {
  return nativeapi::capi::Call<native_display_t>("native_display_create", 0, [&]() -> native_display_t { return nativeapi::capi::Insert(std::make_shared<nativeapi::Display>(display)); });
}

native_display_id_t native_display_get_id(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, native_display_id_t>(display, "native_display_get_id", 0, [&](const auto& self) -> native_display_id_t { return self->GetId(); });
}

char* native_display_get_name(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, char*>(display, "native_display_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

native_point_t native_display_get_position(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, native_point_t>(display, "native_display_get_position", native_point_t{}, [&](const auto& self) -> native_point_t { return to_c_point(self->GetPosition()); });
}

native_size_t native_display_get_size(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, native_size_t>(display, "native_display_get_size", native_size_t{}, [&](const auto& self) -> native_size_t { return to_c_size(self->GetSize()); });
}

native_rectangle_t native_display_get_work_area(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, native_rectangle_t>(display, "native_display_get_work_area", native_rectangle_t{}, [&](const auto& self) -> native_rectangle_t { return to_c_rectangle(self->GetWorkArea()); });
}

double native_display_get_scale_factor(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, double>(display, "native_display_get_scale_factor", 0, [&](const auto& self) -> double { return self->GetScaleFactor(); });
}

bool native_display_is_primary(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, bool>(display, "native_display_is_primary", false, [&](const auto& self) -> bool { return self->IsPrimary(); });
}

native_display_orientation_t native_display_get_orientation(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, native_display_orientation_t>(display, "native_display_get_orientation", static_cast<native_display_orientation_t>(NATIVE_DISPLAY_ORIENTATION_PORTRAIT), [&](const auto& self) -> native_display_orientation_t { return to_c_display_orientation(self->GetOrientation()); });
}

int native_display_get_refresh_rate(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, int>(display, "native_display_get_refresh_rate", 0, [&](const auto& self) -> int { return self->GetRefreshRate(); });
}

int native_display_get_bit_depth(native_display_t display) {
  return nativeapi::capi::WithHandle<nativeapi::Display, int>(display, "native_display_get_bit_depth", 0, [&](const auto& self) -> int { return self->GetBitDepth(); });
}

void* native_display_get_native_object(native_display_t display) { return nativeapi::capi::GetNativeObject<nativeapi::Display>(display); }
void native_display_free(native_display_t display) { nativeapi::capi::Release(display); }
void native_display_list_free(native_display_list_t* list) { nativeapi::capi::FreeHandleList<native_display_list_t, native_display_t, &native_display_list_t::displays>(list); }
void native_display_list_release(native_display_list_t* list) { nativeapi::capi::ReleaseHandleList<native_display_list_t, native_display_t, &native_display_list_t::displays>(list); }

bool to_c_display_event(const nativeapi::DisplayEvent& event, native_display_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_display_event_t{};
  out->display = nativeapi::HandleTable::GetInstance().Insert(event.GetDisplay());
  if (const auto* typed = dynamic_cast<const nativeapi::DisplayAddedEvent*>(&event)) {
    out->type = NATIVE_DISPLAY_EVENT_TYPE_ADDED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DisplayRemovedEvent*>(&event)) {
    out->type = NATIVE_DISPLAY_EVENT_TYPE_REMOVED;
    (void)typed;
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::DisplayChangedEvent*>(&event)) {
    out->type = NATIVE_DISPLAY_EVENT_TYPE_CHANGED;
    (void)typed;
    return true;
  }
  return false;
}

void free_c_display_event(native_display_event_t* value) {
  if (!value) {
    return;
  }
  nativeapi::HandleTable::GetInstance().Release(value->display);
  value->display = 0;
}

