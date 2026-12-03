// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "capture_source_c.h"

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
#include "../display.h"
#include "display_c.h"
#include "../window.h"
#include "window_c.h"
#include "../capture_source.h"

native_capture_source_t native_capture_source_from_display(native_display_t display) {
  try {
    auto display_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Display>(display);
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::CaptureSource::FromDisplay(display_cpp));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_from_display: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_from_display: unexpected exception");
    return 0;
  }
}

native_capture_source_t native_capture_source_from_window(native_window_t window) {
  try {
    auto window_cpp = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::Window>(window);
    return nativeapi::HandleTable::GetInstance().Insert(nativeapi::CaptureSource::FromWindow(window_cpp));
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_from_window: unexpected exception: " << e.what());
    return 0;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_from_window: unexpected exception");
    return 0;
  }
}

native_capture_source_type_t native_capture_source_get_type(native_capture_source_t capture_source) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CaptureSource>(capture_source);
  if (!self) {
    return (native_capture_source_type_t)NATIVE_CAPTURE_SOURCE_TYPE_NONE;
  }
  try {
    return to_c_capture_source_type(self->GetType());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_get_type: unexpected exception: " << e.what());
    return (native_capture_source_type_t)NATIVE_CAPTURE_SOURCE_TYPE_NONE;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_get_type: unexpected exception");
    return (native_capture_source_type_t)NATIVE_CAPTURE_SOURCE_TYPE_NONE;
  }
}

char* native_capture_source_get_name(native_capture_source_t capture_source) {
  auto self = nativeapi::HandleTable::GetInstance().Resolve<nativeapi::CaptureSource>(capture_source);
  if (!self) {
    return nullptr;
  }
  try {
    return to_c_str(self->GetName());
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_get_name: unexpected exception: " << e.what());
    return nullptr;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_capture_source_get_name: unexpected exception");
    return nullptr;
  }
}

void native_capture_source_free(native_capture_source_t capture_source) {
  // The table invalidates the handle itself, so releasing an unknown or
  // already-released one is a no-op rather than a double free.
  nativeapi::HandleTable::GetInstance().Release(capture_source);
}

