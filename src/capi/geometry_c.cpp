// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "geometry_c.h"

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

void native_point_free(native_point_t* value) {
  if (!value) {
    return;
  }
}

void native_size_free(native_size_t* value) {
  if (!value) {
    return;
  }
}

void native_rectangle_free(native_rectangle_t* value) {
  if (!value) {
    return;
  }
}

native_edge_insets_t native_edge_insets_all(double value) {
  try {
    const auto cpp_result = nativeapi::EdgeInsets::All(value);
    return to_c_edge_insets(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_edge_insets_all: unexpected exception: " << e.what());
    native_edge_insets_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_edge_insets_all: unexpected exception");
    native_edge_insets_t result = {};
    return result;
  }
}

native_edge_insets_t native_edge_insets_symmetric(double vertical, double horizontal) {
  try {
    const auto cpp_result = nativeapi::EdgeInsets::Symmetric(vertical, horizontal);
    return to_c_edge_insets(cpp_result);
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("CApi", "native_edge_insets_symmetric: unexpected exception: " << e.what());
    native_edge_insets_t result = {};
    return result;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("CApi", "native_edge_insets_symmetric: unexpected exception");
    native_edge_insets_t result = {};
    return result;
  }
}

void native_edge_insets_free(native_edge_insets_t* value) {
  if (!value) {
    return;
  }
}

