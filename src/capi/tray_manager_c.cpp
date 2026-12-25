// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "tray_manager_c.h"
#include "capi_helpers.h"
#include "../tray_icon.h"
#include "tray_icon_c.h"
#include "../tray_manager.h"

bool native_tray_manager_is_supported(void) {
  return nativeapi::capi::Call<bool>("native_tray_manager_is_supported", false, [&]() -> bool { return nativeapi::TrayManager::GetInstance().IsSupported(); });
}

native_tray_icon_t native_tray_manager_get(native_tray_icon_id_t id) {
#if defined(NATIVEAPI_EXCLUDE_TRAY_ICON)
  (void)id;
  return 0;
#else
  return nativeapi::capi::Call<native_tray_icon_t>("native_tray_manager_get", 0, [&]() -> native_tray_icon_t { return nativeapi::capi::Insert(nativeapi::TrayManager::GetInstance().Get(id)); });
#endif
}

native_tray_icon_list_t native_tray_manager_get_all(void) {
#if defined(NATIVEAPI_EXCLUDE_TRAY_ICON)
  return native_tray_icon_list_t{};
#else
  return nativeapi::capi::Call<native_tray_icon_list_t>("native_tray_manager_get_all", native_tray_icon_list_t{}, [&]() -> native_tray_icon_list_t { return nativeapi::capi::MakeSharedHandleList<native_tray_icon_list_t, native_tray_icon_t, &native_tray_icon_list_t::tray_icons>(nativeapi::TrayManager::GetInstance().GetAll()); });
#endif
}

