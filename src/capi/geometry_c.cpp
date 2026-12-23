// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "geometry_c.h"
#include "capi_helpers.h"
#include "../foundation/geometry.h"

void native_point_free(native_point_t* value) { (void)value; }

void native_size_free(native_size_t* value) { (void)value; }

void native_rectangle_free(native_rectangle_t* value) { (void)value; }

native_edge_insets_t native_edge_insets_all(double value) {
  return nativeapi::capi::Call<native_edge_insets_t>("native_edge_insets_all", native_edge_insets_t{}, [&]() -> native_edge_insets_t { return to_c_edge_insets(nativeapi::EdgeInsets::All(value)); });
}

native_edge_insets_t native_edge_insets_symmetric(double vertical, double horizontal) {
  return nativeapi::capi::Call<native_edge_insets_t>("native_edge_insets_symmetric", native_edge_insets_t{}, [&]() -> native_edge_insets_t { return to_c_edge_insets(nativeapi::EdgeInsets::Symmetric(vertical, horizontal)); });
}

void native_edge_insets_free(native_edge_insets_t* value) { (void)value; }

