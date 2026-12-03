// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "display_c.h"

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
#include "../foundation/geometry.h"
#include "geometry_c.h"
#include "../display.h"

native_display_t native_display_create(void* display) {
  try {
    return nativeapi::HandleTable::GetInstance().Insert(
        std::make_shared<nativeapi::Display>(display));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_create: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_create: unexpected exception");
    return 0;
  }
}

native_display_id_t native_display_get_id(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return 0;
  }
  try {
    return self->GetId();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_id: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_id: unexpected exception");
    return 0;
  }
}

char* native_display_get_name(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_name: unexpected exception");
    return nullptr;
  }
}

native_point_t native_display_get_position(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    native_point_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetPosition();
    return to_c_point(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_position: unexpected exception: " << e.what());
    native_point_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_position: unexpected exception");
    native_point_t result = {};
    return result;
  }
}

native_size_t native_display_get_size(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    native_size_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetSize();
    return to_c_size(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_size: unexpected exception: " << e.what());
    native_size_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_size: unexpected exception");
    native_size_t result = {};
    return result;
  }
}

native_rectangle_t native_display_get_work_area(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    native_rectangle_t result = {};
    return result;
  }
  try {
    const auto cpp_result = self->GetWorkArea();
    return to_c_rectangle(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_work_area: unexpected exception: " << e.what());
    native_rectangle_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_work_area: unexpected exception");
    native_rectangle_t result = {};
    return result;
  }
}

double native_display_get_scale_factor(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return 0;
  }
  try {
    return self->GetScaleFactor();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_scale_factor: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_scale_factor: unexpected exception");
    return 0;
  }
}

bool native_display_is_primary(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return false;
  }
  try {
    return self->IsPrimary();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_is_primary: unexpected exception: " << e.what());
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_is_primary: unexpected exception");
    return false;
  }
}

native_display_orientation_t native_display_get_orientation(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return (native_display_orientation_t)NATIVE_DISPLAY_ORIENTATION_PORTRAIT;
  }
  try {
    return to_c_display_orientation(self->GetOrientation());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_orientation: unexpected exception: " << e.what());
    return (native_display_orientation_t)NATIVE_DISPLAY_ORIENTATION_PORTRAIT;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_orientation: unexpected exception");
    return (native_display_orientation_t)NATIVE_DISPLAY_ORIENTATION_PORTRAIT;
  }
}

int native_display_get_refresh_rate(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return 0;
  }
  try {
    return self->GetRefreshRate();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_refresh_rate: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_refresh_rate: unexpected exception");
    return 0;
  }
}

int native_display_get_bit_depth(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return 0;
  }
  try {
    return self->GetBitDepth();
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_bit_depth: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_display_get_bit_depth: unexpected exception");
    return 0;
  }
}

void* native_display_get_native_object(native_display_t display) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
  if (!self) {
    return nullptr;
  }
  return self->GetNativeObject();
}

void native_display_free(native_display_t display) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(display);
}

void native_display_list_free(native_display_list_t* list) {
  if (!list || !list->displays) {
    return;
  }
  for (long i = 0; i < list->count; ++i) {
    nativeapi::HandleTable::GetInstance().Release(list->displays[i]);
  }
  delete[] list->displays;
  list->displays = nullptr;
  list->count = 0;
}

void native_display_list_release(native_display_list_t* list) {
  if (!list) {
    return;
  }
  delete[] list->displays;
  list->displays = nullptr;
  list->count = 0;
}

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

