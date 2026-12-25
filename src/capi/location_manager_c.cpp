// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "location_manager_c.h"
#include "event_delivery.h"
#define NATIVEAPI_CAPI_HAS_EVENT_DELIVERY 1
#include "capi_helpers.h"
#include "../location_manager.h"

void native_location_options_free(native_location_options_t* value) { (void)value; }

void native_location_free(native_location_t* value) { (void)value; }

void native_location_query_result_free(native_location_query_result_t* value) {
  if (!value) return;
  native_location_free(&value->location);
  free_c_str(value->error_message);
  value->error_message = nullptr;
}

char* native_geo_place_get_name(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_name", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetName()); });
}

char* native_geo_place_get_formatted_address(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_formatted_address", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetFormattedAddress()); });
}

char* native_geo_place_get_country(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_country", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCountry()); });
}

char* native_geo_place_get_country_code(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_country_code", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetCountryCode()); });
}

char* native_geo_place_get_administrative_area(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_administrative_area", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetAdministrativeArea()); });
}

char* native_geo_place_get_locality(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_locality", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetLocality()); });
}

char* native_geo_place_get_sub_locality(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_sub_locality", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetSubLocality()); });
}

char* native_geo_place_get_thoroughfare(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_thoroughfare", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetThoroughfare()); });
}

char* native_geo_place_get_postal_code(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, char*>(geo_place, "native_geo_place_get_postal_code", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetPostalCode()); });
}

double native_geo_place_get_latitude(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, double>(geo_place, "native_geo_place_get_latitude", 0, [&](const auto& self) -> double { return self->GetLatitude(); });
}

double native_geo_place_get_longitude(native_geo_place_t geo_place) {
  return nativeapi::capi::WithHandle<nativeapi::GeoPlace, double>(geo_place, "native_geo_place_get_longitude", 0, [&](const auto& self) -> double { return self->GetLongitude(); });
}

void native_geo_place_free(native_geo_place_t geo_place) { nativeapi::capi::Release(geo_place); }
void native_geo_place_list_free(native_geo_place_list_t* list) { nativeapi::capi::FreeHandleList<native_geo_place_list_t, native_geo_place_t, &native_geo_place_list_t::geo_places>(list); }
void native_geo_place_list_release(native_geo_place_list_t* list) { nativeapi::capi::ReleaseHandleList<native_geo_place_list_t, native_geo_place_t, &native_geo_place_list_t::geo_places>(list); }

native_location_status_t native_geocode_session_get_status(native_geocode_session_t geocode_session) {
  return nativeapi::capi::WithHandle<nativeapi::GeocodeSession, native_location_status_t>(geocode_session, "native_geocode_session_get_status", static_cast<native_location_status_t>(NATIVE_LOCATION_STATUS_OK), [&](const auto& self) -> native_location_status_t { return to_c_location_status(self->GetStatus()); });
}

char* native_geocode_session_get_error_message(native_geocode_session_t geocode_session) {
  return nativeapi::capi::WithHandle<nativeapi::GeocodeSession, char*>(geocode_session, "native_geocode_session_get_error_message", nullptr, [&](const auto& self) -> char* { return to_c_str(self->GetErrorMessage()); });
}

native_geo_place_list_t native_geocode_session_get_places(native_geocode_session_t geocode_session) {
  return nativeapi::capi::WithHandle<nativeapi::GeocodeSession, native_geo_place_list_t>(geocode_session, "native_geocode_session_get_places", native_geo_place_list_t{}, [&](const auto& self) -> native_geo_place_list_t { return nativeapi::capi::MakeSharedHandleList<native_geo_place_list_t, native_geo_place_t, &native_geo_place_list_t::geo_places>(self->GetPlaces()); });
}

void native_geocode_session_free(native_geocode_session_t geocode_session) { nativeapi::capi::Release(geocode_session); }

bool native_location_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_location_manager_is_supported", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().IsSupported(); });
}

bool native_location_manager_is_geocoding_supported(void) {
  return nativeapi::capi::Call<bool>("native_location_manager_is_geocoding_supported", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().IsGeocodingSupported(); });
}

bool native_location_manager_is_location_service_enabled(void) {
  return nativeapi::capi::Call<bool>("native_location_manager_is_location_service_enabled", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().IsLocationServiceEnabled(); });
}

native_location_request_id_t native_location_manager_request_single_location(native_location_options_t options, native_location_manager_request_single_location_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  return nativeapi::capi::Call<native_location_request_id_t>("native_location_manager_request_single_location", 0, [&]() -> native_location_request_id_t {
    nativeapi::LocationOptions options_cpp = {};
    if (!try_to_cpp_location_options(options, options_cpp)) {
        return 0;
    }
    std::function<void(nativeapi::LocationQueryResult)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](nativeapi::LocationQueryResult arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_location_query_result_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            native_location_query_result_free(&value->arg0);
            delete value;
          });
          payload->arg0 = to_c_location_query_result(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(&payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    return nativeapi::LocationManager::GetInstance().RequestSingleLocation(options_cpp, callback_cpp);
  });
}

bool native_location_manager_cancel_single_location(native_location_request_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_location_manager_cancel_single_location", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().CancelSingleLocation(request_id); });
}

bool native_location_manager_is_single_location_pending(native_location_request_id_t request_id) {
  return nativeapi::capi::Call<bool>("native_location_manager_is_single_location_pending", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().IsSingleLocationPending(request_id); });
}

bool native_location_manager_start_updating(native_location_options_t options) {
  return nativeapi::capi::Call<bool>("native_location_manager_start_updating", false, [&]() -> bool {
    nativeapi::LocationOptions options_cpp = {};
    if (!try_to_cpp_location_options(options, options_cpp)) {
        return false;
    }
    return nativeapi::LocationManager::GetInstance().StartUpdating(options_cpp);
  });
}

void native_location_manager_stop_updating(void) {
  nativeapi::capi::CallVoid("native_location_manager_stop_updating", [&]() { nativeapi::LocationManager::GetInstance().StopUpdating(); });
}

bool native_location_manager_is_updating(void) {
  return nativeapi::capi::Call<bool>("native_location_manager_is_updating", false, [&]() -> bool { return nativeapi::LocationManager::GetInstance().IsUpdating(); });
}

void native_location_manager_reverse_geocode(double latitude, double longitude, const char* locale, native_location_manager_reverse_geocode_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_location_manager_reverse_geocode", [&]() {
    std::function<void(std::shared_ptr<nativeapi::GeocodeSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::GeocodeSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_geocode_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::LocationManager::GetInstance().ReverseGeocode(latitude, longitude, std::string(locale ? locale : ""), callback_cpp);
  });
}

void native_location_manager_geocode_address(const char* address, const char* locale, native_location_manager_geocode_address_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_location_manager_geocode_address", [&]() {
    std::function<void(std::shared_ptr<nativeapi::GeocodeSession>)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, holder = callback_holder](std::shared_ptr<nativeapi::GeocodeSession> arg0) {
        if (holder->revoked()) return;
        native_event_delivery_t delivery = 0;
        try {
          struct Payload {
            native_geocode_session_t arg0{};
          };
          auto payload = std::shared_ptr<Payload>(new Payload{}, [](Payload* value) {
            nativeapi::HandleTable::GetInstance().Release(value->arg0); value->arg0 = 0;
            delete value;
          });
          payload->arg0 = nativeapi::HandleTable::GetInstance().Insert(arg0);
          auto context = std::make_shared<nativeapi::capi::EventDeliveryContext>(holder);
          auto lease = std::make_shared<nativeapi::capi::EventDelivery>(context, payload, nullptr);
          delivery = nativeapi::HandleTable::GetInstance().Insert(lease);
          callback(payload->arg0, delivery, holder->get());
        } catch (...) {
          if (delivery) native_event_delivery_complete(delivery, false);
        }
      };
    }
    nativeapi::LocationManager::GetInstance().GeocodeAddress(std::string(address ? address : ""), std::string(locale ? locale : ""), callback_cpp);
  });
}

native_listener_id_t native_location_manager_add_listener(native_location_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddSyncListener<nativeapi::LocationEvent, native_location_event_t, to_c_location_event, free_c_location_event>(nativeapi::LocationManager::GetInstance(), callback, std::move(holder));
}

native_listener_id_t native_location_manager_add_listener_async(native_location_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data) {
  auto holder = nativeapi::capi::UserData::Make(user_data, release_user_data);
  return nativeapi::capi::AddAsyncListener<nativeapi::LocationEvent, native_location_event_t, to_c_location_event, free_c_location_event>(nativeapi::LocationManager::GetInstance(), callback, std::move(holder), [](const nativeapi::LocationEvent&) -> std::shared_ptr<nativeapi::EventRequest> { return nullptr; });
}

bool native_location_manager_remove_listener(native_listener_id_t listener_id) {
  return nativeapi::capi::RemoveListener(nativeapi::LocationManager::GetInstance(), listener_id);
}

bool to_c_location_event(const nativeapi::LocationEvent& event, native_location_event_t* out) {
  if (!out) {
    return false;
  }
  *out = native_location_event_t{};
  if (const auto* typed = dynamic_cast<const nativeapi::LocationUpdatedEvent*>(&event)) {
    out->type = NATIVE_LOCATION_EVENT_TYPE_UPDATED;
    out->data.updated.location = to_c_location(typed->GetLocation());
    return true;
  }
  if (const auto* typed = dynamic_cast<const nativeapi::LocationFailedEvent*>(&event)) {
    out->type = NATIVE_LOCATION_EVENT_TYPE_FAILED;
    out->data.failed.status = to_c_location_status(typed->GetStatus());
    out->data.failed.message = to_c_str(typed->GetMessage());
    return true;
  }
  return false;
}

void free_c_location_event(native_location_event_t* value) {
  if (!value) {
    return;
  }
  if (value->type == NATIVE_LOCATION_EVENT_TYPE_FAILED) {
    free_c_str(value->data.failed.message);
    value->data.failed.message = nullptr;
  }
}

