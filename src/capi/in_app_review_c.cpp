// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "in_app_review_c.h"
#include "capi_helpers.h"
#include "../in_app_review.h"

bool native_in_app_review_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_in_app_review_is_supported", false, [&]() -> bool { return nativeapi::InAppReview::GetInstance().IsSupported(); });
}

void native_in_app_review_request_review(native_in_app_review_request_review_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_in_app_review_request_review", [&]() {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::InAppReview::GetInstance().RequestReview(callback_cpp);
  });
}

void native_in_app_review_open_store_listing(const char* app_id, native_in_app_review_open_store_listing_callback_t callback, void* callback_user_data, native_release_user_data_t callback_release_user_data) {
  auto callback_holder = nativeapi::capi::UserData::Make(callback_user_data, callback_release_user_data);
  nativeapi::capi::CallVoid("native_in_app_review_open_store_listing", [&]() {
    std::function<void(bool)> callback_cpp;
    if (callback) {
      callback_cpp = [callback, callback_holder](bool arg0) { if (!callback_holder->revoked()) callback(arg0, callback_holder->get()); };
    }
    nativeapi::InAppReview::GetInstance().OpenStoreListing(std::string(app_id ? app_id : ""), callback_cpp);
  });
}

