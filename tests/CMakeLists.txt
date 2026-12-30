add_executable(url_opener_test url_opener_test.cpp)
target_link_libraries(url_opener_test PRIVATE nativeapi Threads::Threads)
add_test(NAME url_opener_test COMMAND url_opener_test)

if(WASI OR CMAKE_SYSTEM_NAME STREQUAL "WASI")
  # Link every object, including the generated C ABI: building a static archive
  # alone cannot detect missing platform implementations.
  add_executable(wasi_smoke_test wasi_smoke_test.cpp wasi_c_smoke_test.c)
  target_link_libraries(wasi_smoke_test PRIVATE
    -Wl,--whole-archive nativeapi -Wl,--no-whole-archive -Wl,--no-gc-sections)
  add_test(NAME wasi_smoke_test COMMAND wasi_smoke_test)

  add_executable(wasi_window_test wasi_window_test.cpp)
  target_link_libraries(wasi_window_test PRIVATE nativeapi)
  add_test(NAME wasi_window_test COMMAND wasi_window_test)

  add_executable(wasi_file_dialog_test wasi_file_dialog_test.cpp)
  target_link_libraries(wasi_file_dialog_test PRIVATE nativeapi)
  add_test(NAME wasi_file_dialog_test COMMAND wasi_file_dialog_test)

  add_executable(wasi_clipboard_test wasi_clipboard_test.cpp)
  target_link_libraries(wasi_clipboard_test PRIVATE nativeapi)
  add_test(NAME wasi_clipboard_test COMMAND wasi_clipboard_test)

  # These tests exercise shared arithmetic without desktop APIs or threads.
  foreach(test window_shape view_layout screen_layout positioning_strategy ohos_window_mask window_shadow_blur menu_backend_support secure_storage in_app_review window_mobile biometric_auth contact_picker canvas_stroke_style)
    add_executable(${test}_test ${test}_test.cpp)
    target_link_libraries(${test}_test PRIVATE nativeapi)
    add_test(NAME ${test}_test COMMAND ${test}_test)
  endforeach()
  return()
endif()

# Objective-C++ tests, on macOS and the iOS clipboard host. The language must be
# enabled in this directory: enable_language() in src/ is scoped to that sibling,
# and a target here that compiles .mm or is marked LANGUAGE OBJCXX makes CMake
# generate fail with a missing CMAKE_OBJCXX_COMPILE_OBJECT.
if(APPLE)
  enable_language(OBJCXX)
endif()

add_executable(drop_target_test drop_target_test.cpp)
target_link_libraries(drop_target_test PRIVATE nativeapi)
add_test(NAME drop_target_test COMMAND drop_target_test)

add_executable(in_app_review_test in_app_review_test.cpp)
target_link_libraries(in_app_review_test PRIVATE nativeapi)
add_test(NAME in_app_review_test COMMAND in_app_review_test)
add_executable(file_manager_watch_test file_manager_watch_test.cpp)
target_link_libraries(file_manager_watch_test PRIVATE nativeapi)
add_test(NAME file_manager_watch_test COMMAND file_manager_watch_test)
set_tests_properties(file_manager_watch_test PROPERTIES TIMEOUT 20)
add_executable(file_manager_read_utf8_test file_manager_read_utf8_test.cpp)
target_link_libraries(file_manager_read_utf8_test PRIVATE nativeapi)
add_test(NAME file_manager_read_utf8_test COMMAND file_manager_read_utf8_test)
add_executable(file_manager_disk_space_test file_manager_disk_space_test.cpp)
target_link_libraries(file_manager_disk_space_test PRIVATE nativeapi)
add_test(NAME file_manager_disk_space_test COMMAND file_manager_disk_space_test)
add_executable(file_manager_directories_test file_manager_directories_test.cpp)
target_link_libraries(file_manager_directories_test PRIVATE nativeapi)
add_test(NAME file_manager_directories_test COMMAND file_manager_directories_test)
add_executable(audio_capturer_test audio_capturer_test.cpp)
target_link_libraries(audio_capturer_test PRIVATE nativeapi)
add_test(NAME audio_capturer_test COMMAND audio_capturer_test)
set_tests_properties(audio_capturer_test PROPERTIES TIMEOUT 30)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME audio_capturer_test_pipewire
           COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/audio_pipewire_fixture.sh $<TARGET_FILE:audio_capturer_test>)
  set_tests_properties(audio_capturer_test_pipewire PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
endif()

add_executable(screen_capture_test screen_capture_test.cpp)
target_link_libraries(screen_capture_test PRIVATE nativeapi)
add_test(NAME screen_capture_test COMMAND screen_capture_test)
set_tests_properties(screen_capture_test PROPERTIES TIMEOUT 40)

if(WIN32)
  # AppInfo reads the running executable, so each version resource needs its own binary.
  foreach(test app_info_version_test app_info_file_version_test)
    add_executable(${test} app_info_version_test.cpp app_info_version.rc)
    target_link_libraries(${test} PRIVATE nativeapi)
    add_test(NAME ${test} COMMAND ${test})
  endforeach()
  target_compile_definitions(app_info_file_version_test PRIVATE FILE_VERSION_ONLY)
endif()

add_executable(protocol_handler_test protocol_handler_test.cpp)
target_link_libraries(protocol_handler_test PRIVATE nativeapi)
add_test(NAME protocol_handler_test COMMAND protocol_handler_test)

add_executable(preferences_test preferences_test.cpp)
target_link_libraries(preferences_test PRIVATE nativeapi)
add_test(NAME preferences_test COMMAND preferences_test)
set_tests_properties(preferences_test PROPERTIES TIMEOUT 20)

add_executable(web_auth_session_test web_auth_session_test.cpp)
target_link_libraries(web_auth_session_test PRIVATE nativeapi)
add_test(NAME web_auth_session_test COMMAND web_auth_session_test)
set_tests_properties(web_auth_session_test PROPERTIES TIMEOUT 20)

add_executable(contact_picker_test contact_picker_test.cpp)
target_link_libraries(contact_picker_test PRIVATE nativeapi)
add_test(NAME contact_picker_test COMMAND contact_picker_test)
set_tests_properties(contact_picker_test PROPERTIES TIMEOUT 20)

add_executable(network_monitor_test network_monitor_test.cpp)
target_link_libraries(network_monitor_test PRIVATE nativeapi)
add_test(NAME network_monitor_test COMMAND network_monitor_test)
set_tests_properties(network_monitor_test PROPERTIES TIMEOUT 20)

add_executable(window_shape_test window_shape_test.cpp)
target_link_libraries(window_shape_test PRIVATE nativeapi)
add_test(NAME window_shape_test COMMAND window_shape_test)

add_executable(window_mobile_test window_mobile_test.cpp)
target_link_libraries(window_mobile_test PRIVATE nativeapi)
add_test(NAME window_mobile_test COMMAND window_mobile_test)

add_executable(menu_backend_support_test menu_backend_support_test.cpp)
target_link_libraries(menu_backend_support_test PRIVATE nativeapi)
add_test(NAME menu_backend_support_test COMMAND menu_backend_support_test)

# SDK-independent polygon/raster math; no window/input or OHOS headers required.
add_executable(ohos_window_mask_test ohos_window_mask_test.cpp)
target_link_libraries(ohos_window_mask_test PRIVATE nativeapi)
add_test(NAME ohos_window_mask_test COMMAND ohos_window_mask_test)

add_executable(view_layout_test view_layout_test.cpp)
target_link_libraries(view_layout_test PRIVATE nativeapi)
add_test(NAME view_layout_test COMMAND view_layout_test)

add_executable(positioning_strategy_test positioning_strategy_test.cpp)
target_link_libraries(positioning_strategy_test PRIVATE nativeapi)
add_test(NAME positioning_strategy_test COMMAND positioning_strategy_test)

add_executable(canvas_stroke_style_test canvas_stroke_style_test.cpp)
target_link_libraries(canvas_stroke_style_test PRIVATE nativeapi)
add_test(NAME canvas_stroke_style_test COMMAND canvas_stroke_style_test)
set_tests_properties(canvas_stroke_style_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  add_executable(view_api_test view_api_test.cpp)
  target_link_libraries(view_api_test PRIVATE nativeapi)
  if(MSVC)
    # The CJK measurement fixture is UTF-8 regardless of the build machine's code page.
    target_compile_options(view_api_test PRIVATE /utf-8)
  endif()
  if(WIN32 AND NATIVEAPI_ENABLE_WINUI3)
    target_sources(view_api_test PRIVATE "../cmake/winui3-example.manifest")
    target_compile_definitions(view_api_test PRIVATE NATIVEAPI_TEST_WINUI3)
    nativeapi_deploy_winui3(view_api_test)
  endif()
  add_test(NAME view_api_test COMMAND view_api_test)
  set_tests_properties(view_api_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

  add_executable(font_metrics_test font_metrics_test.cpp)
  target_link_libraries(font_metrics_test PRIVATE nativeapi)
  add_test(NAME font_metrics_test COMMAND font_metrics_test)
  set_tests_properties(font_metrics_test PROPERTIES TIMEOUT 20)

  add_executable(font_manager_test font_manager_test.cpp)
  target_link_libraries(font_manager_test PRIVATE nativeapi)
  add_test(NAME font_manager_test COMMAND font_manager_test)
  set_tests_properties(font_manager_test PROPERTIES TIMEOUT 20)

  add_executable(system_typography_test system_typography_test.cpp)
  target_link_libraries(system_typography_test PRIVATE nativeapi)
  add_test(NAME system_typography_test COMMAND system_typography_test)
  set_tests_properties(system_typography_test PROPERTIES TIMEOUT 20)

  add_executable(window_geometry_test window_geometry_test.cpp)
  target_link_libraries(window_geometry_test PRIVATE nativeapi)
  add_test(NAME window_geometry_test COMMAND window_geometry_test)
  set_tests_properties(window_geometry_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

  add_executable(view_controls_test view_controls_test.cpp)
  target_link_libraries(view_controls_test PRIVATE nativeapi)
  add_test(NAME view_controls_test COMMAND view_controls_test)
  set_tests_properties(view_controls_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

  add_executable(scroll_view_test scroll_view_test.cpp)
  target_link_libraries(scroll_view_test PRIVATE nativeapi)
  add_test(NAME scroll_view_test COMMAND scroll_view_test)
  set_tests_properties(scroll_view_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

  add_executable(virtual_list_test virtual_list_test.cpp)
  target_link_libraries(virtual_list_test PRIVATE nativeapi)
  add_test(NAME virtual_list_test COMMAND virtual_list_test)
  set_tests_properties(virtual_list_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)

  add_executable(canvas_view_test canvas_view_test.cpp)
  target_link_libraries(canvas_view_test PRIVATE nativeapi)
  if(WIN32 AND NATIVEAPI_ENABLE_WINUI3)
    target_sources(canvas_view_test PRIVATE "../cmake/winui3-example.manifest")
    target_compile_definitions(canvas_view_test PRIVATE NATIVEAPI_TEST_WINUI3)
    nativeapi_deploy_winui3(canvas_view_test)
  endif()
  add_test(NAME canvas_view_test COMMAND canvas_view_test)
  set_tests_properties(canvas_view_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)

  add_executable(view_cursor_test view_cursor_test.cpp)
  target_link_libraries(view_cursor_test PRIVATE nativeapi)
  add_test(NAME view_cursor_test COMMAND view_cursor_test)
  set_tests_properties(view_cursor_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
endif()

# Plain arithmetic behind the Windows screen coordinates; runs everywhere.
add_executable(screen_layout_test screen_layout_test.cpp)
target_link_libraries(screen_layout_test PRIVATE nativeapi)
add_test(NAME screen_layout_test COMMAND screen_layout_test)

# window_manager#412 / #572 (#75): Maximize() before the first show.
if(WIN32)
  add_executable(window_cross_thread_dialog_windows_test window_cross_thread_dialog_windows_test.cpp)
  target_link_libraries(window_cross_thread_dialog_windows_test PRIVATE nativeapi ole32 uuid)
  add_test(NAME window_cross_thread_dialog_windows_test COMMAND window_cross_thread_dialog_windows_test)
  set_tests_properties(window_cross_thread_dialog_windows_test PROPERTIES TIMEOUT 120)
  add_executable(view_update_scheduler_windows_test view_update_scheduler_windows_test.cpp)
  target_link_libraries(view_update_scheduler_windows_test PRIVATE nativeapi)
  add_test(NAME view_update_scheduler_windows_test COMMAND view_update_scheduler_windows_test)
  set_tests_properties(view_update_scheduler_windows_test PROPERTIES TIMEOUT 10)
  add_executable(view_updates_windows_test view_updates_windows_test.cpp)
  target_link_libraries(view_updates_windows_test PRIVATE nativeapi comctl32)
  add_test(NAME view_updates_windows_test COMMAND view_updates_windows_test)
  set_tests_properties(view_updates_windows_test PROPERTIES TIMEOUT 30)
  # Explicit interactive-desktop integration; never run under session-0 CTest.
  add_executable(screen_capture_windows_smoke screen_capture_windows_smoke.cpp)
  target_link_libraries(screen_capture_windows_smoke PRIVATE nativeapi propsys)
  add_executable(image_base64_windows_test image_base64_windows_test.cpp)
  target_link_libraries(image_base64_windows_test PRIVATE nativeapi)
  add_test(NAME image_base64_windows_test COMMAND image_base64_windows_test)
  set_tests_properties(image_base64_windows_test PROPERTIES TIMEOUT 20)
  add_executable(tray_template_windows_test tray_template_windows_test.cpp)
  target_link_libraries(tray_template_windows_test PRIVATE nativeapi)
  add_test(NAME tray_template_windows_test COMMAND tray_template_windows_test)
  set_tests_properties(tray_template_windows_test PROPERTIES TIMEOUT 20)
  add_executable(tray_taskbar_restart_windows_test tray_taskbar_restart_windows_test.cpp)
  target_link_libraries(tray_taskbar_restart_windows_test PRIVATE nativeapi)
  add_test(NAME tray_taskbar_restart_windows_test COMMAND tray_taskbar_restart_windows_test)
  set_tests_properties(tray_taskbar_restart_windows_test PROPERTIES TIMEOUT 20)
  add_executable(menu_item_icon_windows_test menu_item_icon_windows_test.cpp)
  target_link_libraries(menu_item_icon_windows_test PRIVATE nativeapi)
  add_test(NAME menu_item_icon_windows_test COMMAND menu_item_icon_windows_test)
  set_tests_properties(menu_item_icon_windows_test PROPERTIES TIMEOUT 20)
  foreach(test gdiplus_compat_windows_test gdiplus_compat_nominmax_windows_test)
    add_executable(${test} gdiplus_compat_windows_test.cpp)
    target_link_libraries(${test} PRIVATE gdiplus)
    add_test(NAME ${test} COMMAND ${test})
  endforeach()
  target_compile_definitions(gdiplus_compat_nominmax_windows_test PRIVATE NOMINMAX)

  add_executable(ui_thread_gdiplus_windows_test ui_thread_gdiplus_windows_test.cpp)
  target_link_libraries(ui_thread_gdiplus_windows_test PRIVATE nativeapi gdiplus)
  add_test(NAME ui_thread_gdiplus_windows_test COMMAND ui_thread_gdiplus_windows_test)
  set_tests_properties(ui_thread_gdiplus_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_startup_maximize_windows_test window_startup_maximize_windows_test.cpp)
  target_link_libraries(window_startup_maximize_windows_test PRIVATE nativeapi comctl32)
  add_test(NAME window_startup_maximize_windows_test COMMAND window_startup_maximize_windows_test)
  set_tests_properties(window_startup_maximize_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_geometry_coalesce_windows_test window_geometry_coalesce_windows_test.cpp)
  target_link_libraries(window_geometry_coalesce_windows_test PRIVATE nativeapi comctl32)
  add_test(NAME window_geometry_coalesce_windows_test COMMAND window_geometry_coalesce_windows_test)
  set_tests_properties(window_geometry_coalesce_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_hidden_titlebar_nccalcsize_windows_test window_hidden_titlebar_nccalcsize_windows_test.cpp)
  target_link_libraries(window_hidden_titlebar_nccalcsize_windows_test PRIVATE nativeapi comctl32)
  add_test(NAME window_hidden_titlebar_nccalcsize_windows_test COMMAND window_hidden_titlebar_nccalcsize_windows_test)
  set_tests_properties(window_hidden_titlebar_nccalcsize_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_hidden_titlebar_border_windows_test window_hidden_titlebar_border_windows_test.cpp)
  target_link_libraries(window_hidden_titlebar_border_windows_test PRIVATE nativeapi dwmapi)
  add_test(NAME window_hidden_titlebar_border_windows_test COMMAND window_hidden_titlebar_border_windows_test)
  set_tests_properties(window_hidden_titlebar_border_windows_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_executable(drop_target_ui_thread_windows_test drop_target_ui_thread_windows_test.cpp)
  target_link_libraries(drop_target_ui_thread_windows_test PRIVATE nativeapi ole32 uuid)
  add_test(NAME drop_target_ui_thread_windows_test COMMAND drop_target_ui_thread_windows_test)
  set_tests_properties(drop_target_ui_thread_windows_test PROPERTIES TIMEOUT 20)
endif()

# window_manager#569 (#77): WS_POPUP windows and their caption.
# window_manager#534 (#78): Application::SetIcon on the application's windows.
if(WIN32)
  add_executable(application_icon_windows_test application_icon_windows_test.cpp)
  target_link_libraries(application_icon_windows_test PRIVATE nativeapi)
  target_compile_options(application_icon_windows_test PRIVATE /utf-8)
  add_test(NAME application_icon_windows_test COMMAND application_icon_windows_test)
  set_tests_properties(application_icon_windows_test PROPERTIES TIMEOUT 20)
  add_executable(application_system_events_windows_test application_system_events_windows_test.cpp)
  target_link_libraries(application_system_events_windows_test PRIVATE nativeapi)
  target_compile_options(application_system_events_windows_test PRIVATE /utf-8)
  add_test(NAME application_system_events_windows_test COMMAND application_system_events_windows_test)
  set_tests_properties(application_system_events_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_popup_caption_windows_test window_popup_caption_windows_test.cpp)
  target_link_libraries(window_popup_caption_windows_test PRIVATE nativeapi)
  add_test(NAME window_popup_caption_windows_test COMMAND window_popup_caption_windows_test)
  set_tests_properties(window_popup_caption_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_frameless_shadow_and_activate_windows_test window_frameless_shadow_and_activate_windows_test.cpp)
  target_link_libraries(window_frameless_shadow_and_activate_windows_test PRIVATE nativeapi)
  target_compile_options(window_frameless_shadow_and_activate_windows_test PRIVATE /utf-8)
  add_test(NAME window_frameless_shadow_and_activate_windows_test COMMAND window_frameless_shadow_and_activate_windows_test)
  set_tests_properties(window_frameless_shadow_and_activate_windows_test PROPERTIES TIMEOUT 20)
endif()

# SetMaximizeButtonBounds (#70): Windows hit testing and forwarding; unsupported elsewhere.
add_executable(window_maximize_button_test window_maximize_button_test.cpp)
target_link_libraries(window_maximize_button_test PRIVATE nativeapi)
add_test(NAME window_maximize_button_test COMMAND window_maximize_button_test)
set_tests_properties(window_maximize_button_test PROPERTIES TIMEOUT 20)

add_executable(window_taskbar_test window_taskbar_test.cpp)
target_link_libraries(window_taskbar_test PRIVATE nativeapi)
add_test(NAME window_taskbar_test COMMAND window_taskbar_test)
set_tests_properties(window_taskbar_test PROPERTIES TIMEOUT 20)

# Occlusion on a real desktop; puts windows on screen, so run by hand (77 = skipped).
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_occlusion_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_occlusion_test window_occlusion_test.cpp)
  target_link_libraries(window_occlusion_test PRIVATE nativeapi)
endif()

# WindowPropertyChangedEvent from setters and direct native changes; unshown windows.
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_property_changed_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_property_changed_test window_property_changed_test.cpp)
  target_link_libraries(window_property_changed_test PRIVATE nativeapi)
  add_test(NAME window_property_changed_test COMMAND window_property_changed_test)
  set_tests_properties(window_property_changed_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_content_protection_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_content_protection_test window_content_protection_test.cpp)
  target_link_libraries(window_content_protection_test PRIVATE nativeapi)
  add_test(NAME window_content_protection_test COMMAND window_content_protection_test)
  set_tests_properties(window_content_protection_test PROPERTIES SKIP_RETURN_CODE 77)
  add_executable(window_corner_preference_unsupported_test window_corner_preference_unsupported_test.cpp)
  target_link_libraries(window_corner_preference_unsupported_test PRIVATE nativeapi)
  add_test(NAME window_corner_preference_unsupported_test COMMAND window_corner_preference_unsupported_test)
  set_tests_properties(window_corner_preference_unsupported_test PROPERTIES SKIP_RETURN_CODE 77)
endif()

add_executable(window_shadow_blur_test window_shadow_blur_test.cpp)
target_link_libraries(window_shadow_blur_test PRIVATE nativeapi)
add_test(NAME window_shadow_blur_test COMMAND window_shadow_blur_test)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # Explicit desktop integration: captures only its own colored test window.
  add_executable(screen_capture_macos_smoke screen_capture_macos_smoke.mm)
  target_link_libraries(screen_capture_macos_smoke PRIVATE nativeapi)
  add_executable(tray_template_macos_test tray_template_macos_test.mm)
  target_compile_options(tray_template_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(tray_template_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME tray_template_macos_test COMMAND tray_template_macos_test)
  set_tests_properties(tray_template_macos_test PROPERTIES TIMEOUT 20)
  add_executable(shortcut_release_macos_test shortcut_release_macos_test.mm)
  target_link_libraries(shortcut_release_macos_test PRIVATE nativeapi "-framework Carbon" "-framework Cocoa")
  add_test(NAME shortcut_release_macos_test COMMAND shortcut_release_macos_test)
  set_tests_properties(shortcut_release_macos_test PROPERTIES TIMEOUT 10)
  # Optional host compatibility check against the installed Flutter framework.
  set(NATIVEAPI_FLUTTER_FRAMEWORK_DIR "" CACHE PATH "Directory containing FlutterMacOS.framework for tests")
  if(NATIVEAPI_FLUTTER_FRAMEWORK_DIR)
    find_library(NATIVEAPI_TEST_FLUTTER_FRAMEWORK FlutterMacOS
                 PATHS "${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}" NO_DEFAULT_PATH)
    if(NOT NATIVEAPI_TEST_FLUTTER_FRAMEWORK)
      message(FATAL_ERROR "FlutterMacOS.framework not found in NATIVEAPI_FLUTTER_FRAMEWORK_DIR")
    endif()
    add_executable(application_flutter_delegate_macos_test application_flutter_delegate_macos_test.mm)
    target_compile_options(application_flutter_delegate_macos_test PRIVATE -fobjc-arc "-F${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
    target_link_libraries(application_flutter_delegate_macos_test PRIVATE nativeapi "${NATIVEAPI_TEST_FLUTTER_FRAMEWORK}")
    set_target_properties(application_flutter_delegate_macos_test PROPERTIES BUILD_RPATH "${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
    add_test(NAME application_flutter_delegate_macos_test COMMAND application_flutter_delegate_macos_test)
    set_tests_properties(application_flutter_delegate_macos_test PROPERTIES TIMEOUT 10)
    # Explicit headless integration; its Dart assets are prepared separately.
    add_executable(application_flutter_engine_macos_test application_flutter_engine_macos_test.mm)
    target_compile_options(application_flutter_engine_macos_test PRIVATE -fobjc-arc "-F${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
    target_link_libraries(application_flutter_engine_macos_test PRIVATE nativeapi "${NATIVEAPI_TEST_FLUTTER_FRAMEWORK}")
    set_target_properties(application_flutter_engine_macos_test PROPERTIES BUILD_RPATH "${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
    # The actual Dart binding loads its bundled native asset. Do not link a
    # second core here: that would create an unrelated handle table/registry.
    add_executable(window_flutter_engine_macos_test window_flutter_engine_macos_test.mm)
    target_compile_options(window_flutter_engine_macos_test PRIVATE -fobjc-arc "-F${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
    target_link_libraries(window_flutter_engine_macos_test PRIVATE "${NATIVEAPI_TEST_FLUTTER_FRAMEWORK}" "-framework Cocoa")
    set_target_properties(window_flutter_engine_macos_test PROPERTIES BUILD_RPATH "${NATIVEAPI_FLUTTER_FRAMEWORK_DIR}")
  endif()
  add_executable(application_host_delegate_macos_test application_host_delegate_macos_test.mm)
  target_link_libraries(application_host_delegate_macos_test PRIVATE nativeapi)
  add_test(NAME application_host_delegate_macos_test COMMAND application_host_delegate_macos_test)
  set_tests_properties(application_host_delegate_macos_test PROPERTIES TIMEOUT 10)
  add_test(NAME application_late_host_delegate_macos_test COMMAND application_host_delegate_macos_test --late)
  set_tests_properties(application_late_host_delegate_macos_test PROPERTIES TIMEOUT 10)
  add_executable(application_system_events_macos_test application_system_events_macos_test.mm)
  target_link_libraries(application_system_events_macos_test PRIVATE nativeapi)
  add_test(NAME application_system_events_macos_test COMMAND application_system_events_macos_test)
  set_tests_properties(application_system_events_macos_test PROPERTIES TIMEOUT 20)
  # Explicit guarded GUI integration; no automatic CTest registration.
  add_executable(window_title_bar_double_click_gui_macos_test window_title_bar_double_click_gui_macos_test.mm)
  target_link_libraries(window_title_bar_double_click_gui_macos_test PRIVATE nativeapi)
  add_executable(window_title_bar_double_click_macos_test window_title_bar_double_click_macos_test.mm)
  target_link_libraries(window_title_bar_double_click_macos_test PRIVATE nativeapi)
  add_test(NAME window_title_bar_double_click_macos_test COMMAND window_title_bar_double_click_macos_test)
  add_executable(window_lifecycle_macos_test window_lifecycle_macos_test.mm)
  target_link_libraries(window_lifecycle_macos_test PRIVATE nativeapi)
  add_test(NAME window_lifecycle_macos_test COMMAND window_lifecycle_macos_test)
  set_tests_properties(window_lifecycle_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_mouse_forwarding_macos_test window_mouse_forwarding_macos_test.mm)
  target_link_libraries(window_mouse_forwarding_macos_test PRIVATE nativeapi)
  add_test(NAME window_mouse_forwarding_macos_test COMMAND window_mouse_forwarding_macos_test)
  set_tests_properties(window_mouse_forwarding_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_system_menu_unsupported_test window_system_menu_unsupported_test.cpp)
  target_link_libraries(window_system_menu_unsupported_test PRIVATE nativeapi)
  add_test(NAME window_system_menu_unsupported_test COMMAND window_system_menu_unsupported_test)
  # Changes the active application; run by hand on a desktop (exit 77 = skipped).
  add_executable(window_focus_return_macos_test window_focus_return_macos_test.mm)
  target_link_libraries(window_focus_return_macos_test PRIVATE nativeapi)
  add_executable(window_shape_macos_test window_shape_macos_test.mm)
  target_link_libraries(window_shape_macos_test PRIVATE nativeapi)
  add_test(NAME window_shape_macos_test COMMAND window_shape_macos_test)
  add_executable(window_modifiers_macos_test window_modifiers_macos_test.mm)
  target_compile_options(window_modifiers_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(window_modifiers_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME window_modifiers_macos_test COMMAND window_modifiers_macos_test)
  set_tests_properties(window_modifiers_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_brightness_macos_test window_brightness_macos_test.mm)
  target_link_libraries(window_brightness_macos_test PRIVATE nativeapi)
  add_test(NAME window_brightness_macos_test COMMAND window_brightness_macos_test)
  set_tests_properties(window_brightness_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_mobile_macos_test window_mobile_macos_test.mm)
  target_link_libraries(window_mobile_macos_test PRIVATE nativeapi)
  add_test(NAME window_mobile_macos_test COMMAND window_mobile_macos_test)
  set_tests_properties(window_mobile_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_focus_snapshot_macos_test window_focus_snapshot_macos_test.mm)
  target_compile_options(window_focus_snapshot_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(window_focus_snapshot_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME window_focus_snapshot_macos_test COMMAND window_focus_snapshot_macos_test)
  set_tests_properties(window_focus_snapshot_macos_test PROPERTIES TIMEOUT 10)
  add_executable(window_text_composing_macos_test window_text_composing_macos_test.mm)
  target_compile_options(window_text_composing_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(window_text_composing_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME window_text_composing_macos_test COMMAND window_text_composing_macos_test)
  set_tests_properties(window_text_composing_macos_test PROPERTIES TIMEOUT 10)
  add_executable(accessibility_display_preferences_macos_test
                 accessibility_display_preferences_macos_test.mm)
  target_link_libraries(accessibility_display_preferences_macos_test PRIVATE nativeapi)
  add_test(NAME accessibility_display_preferences_macos_test
           COMMAND accessibility_display_preferences_macos_test)
  set_tests_properties(accessibility_display_preferences_macos_test PROPERTIES TIMEOUT 10)
  add_executable(accessibility_announcement_macos_test accessibility_announcement_macos_test.mm)
  target_link_libraries(accessibility_announcement_macos_test PRIVATE nativeapi)
  add_test(NAME accessibility_announcement_macos_test COMMAND accessibility_announcement_macos_test)
  set_tests_properties(accessibility_announcement_macos_test PROPERTIES TIMEOUT 10)
endif()

# Links the full library because EventEmitter now routes async delivery through
# the platform dispatcher. The test installs its own dispatcher (see
# FakeMainThread) so no run loop is required at runtime.
find_package(Threads REQUIRED)
if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(application_quit_request_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(application_quit_request_test application_quit_request_test.cpp)
  target_link_libraries(application_quit_request_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME application_quit_request_test COMMAND application_quit_request_test)
  set_tests_properties(application_quit_request_test PROPERTIES TIMEOUT 10)
endif()
add_executable(event_delivery_test event_delivery_test.cpp)
target_link_libraries(event_delivery_test PRIVATE nativeapi Threads::Threads)
add_test(NAME event_delivery_test COMMAND event_delivery_test)
set_tests_properties(event_delivery_test PROPERTIES TIMEOUT 10)
add_executable(event_request_test event_request_test.cpp)
target_link_libraries(event_request_test PRIVATE nativeapi Threads::Threads)
add_test(NAME event_request_test COMMAND event_request_test)
set_tests_properties(event_request_test PROPERTIES TIMEOUT 10)
add_executable(event_emitter_test event_emitter_test.cpp)
target_link_libraries(event_emitter_test PRIVATE nativeapi Threads::Threads)
add_test(NAME event_emitter_test COMMAND event_emitter_test)
set_tests_properties(event_emitter_test PROPERTIES TIMEOUT 120)

add_executable(id_allocator_test id_allocator_test.cpp)
target_link_libraries(id_allocator_test PRIVATE nativeapi Threads::Threads)
add_test(NAME id_allocator_test COMMAND id_allocator_test)

# Portable state-machine tests for the OHOS & iOS private runtime seams.
add_executable(ohos_runtime_test ohos_runtime_test.cpp)
target_link_libraries(ohos_runtime_test PRIVATE nativeapi Threads::Threads)
add_test(NAME ohos_runtime_test COMMAND ohos_runtime_test)

add_executable(ios_runtime_test ios_runtime_test.cpp)
target_link_libraries(ios_runtime_test PRIVATE nativeapi Threads::Threads)
add_test(NAME ios_runtime_test COMMAND ios_runtime_test)

add_executable(object_registry_test object_registry_test.cpp)
target_link_libraries(object_registry_test PRIVATE nativeapi Threads::Threads)
add_test(NAME object_registry_test COMMAND object_registry_test)

add_executable(biometric_auth_test biometric_auth_test.cpp)
target_link_libraries(biometric_auth_test PRIVATE nativeapi Threads::Threads)
add_test(NAME biometric_auth_test COMMAND biometric_auth_test)
set_tests_properties(biometric_auth_test PROPERTIES TIMEOUT 20)

add_executable(log_test log_test.cpp)
target_link_libraries(log_test PRIVATE nativeapi)
add_test(NAME log_test COMMAND log_test)
set_tests_properties(log_test PROPERTIES TIMEOUT 10)

add_executable(handle_table_test handle_table_test.cpp)
target_link_libraries(handle_table_test PRIVATE nativeapi Threads::Threads)
add_test(NAME handle_table_test COMMAND handle_table_test)
set_tests_properties(handle_table_test PROPERTIES TIMEOUT 120)

add_executable(shortcut_accelerator_test shortcut_accelerator_test.cpp)
target_link_libraries(shortcut_accelerator_test PRIVATE nativeapi)
add_test(NAME shortcut_accelerator_test COMMAND shortcut_accelerator_test)

add_executable(callback_lifetime_test callback_lifetime_test.cpp)
target_link_libraries(callback_lifetime_test PRIVATE nativeapi Threads::Threads)
add_test(NAME callback_lifetime_test COMMAND callback_lifetime_test)
set_tests_properties(callback_lifetime_test PROPERTIES TIMEOUT 20)

if(WIN32)
  # Global shortcuts reach the OS: the hotkey is held while registered and
  # released by Unregister.
  add_executable(shortcut_manager_windows_test shortcut_manager_windows_test.cpp)
  target_link_libraries(shortcut_manager_windows_test PRIVATE nativeapi)
  add_test(NAME shortcut_manager_windows_test COMMAND shortcut_manager_windows_test)
  set_tests_properties(shortcut_manager_windows_test PROPERTIES TIMEOUT 20)
endif()

# The registry side of launch-at-login: the Run value, the StartupApproved flag that
# Task Manager toggles, and a non-ASCII identifier. Writes only under HKCU, under a
# test-only identifier, and removes what it writes.
if(WIN32)
  add_executable(launch_at_login_test launch_at_login_test.cpp)
  target_link_libraries(launch_at_login_test PRIVATE nativeapi)
  add_test(NAME launch_at_login_test COMMAND launch_at_login_test)
endif()

# Interactive: with any argument it opens real menus and closes them from a timer
# (no input needed, but it does need a desktop session). A no-op without arguments.
if(WIN32)
  add_executable(menu_lifetime_test menu_lifetime_test.cpp)
  target_link_libraries(menu_lifetime_test PRIVATE nativeapi)
  add_test(NAME menu_lifetime_test COMMAND menu_lifetime_test)
endif()

# Interactive: with a round name it opens a real menu and waits for
# tools/gui/core_menu_backend_test.ps1 to work it with the mouse. Without arguments
# it is a no-op, so CTest can run it.
if(WIN32)
  add_executable(menu_click_test menu_click_test.cpp)
  target_link_libraries(menu_click_test PRIVATE nativeapi)
  add_test(NAME menu_click_test COMMAND menu_click_test)
endif()

if(WIN32)
  add_executable(menu_backend_test menu_backend_test.cpp)
  target_link_libraries(menu_backend_test PRIVATE nativeapi)
  add_test(NAME menu_backend_test COMMAND menu_backend_test)
  if(NATIVEAPI_ENABLE_WINUI3)
    target_sources(menu_backend_test PRIVATE "../cmake/winui3-example.manifest")
    nativeapi_deploy_winui3(menu_backend_test)
  endif()
endif()

# Explicit desktop integration test; not part of headless CTest runs.
if(WIN32 AND NATIVEAPI_ENABLE_WINUI3)
  add_executable(winui3_dialog_test winui3_dialog_test.cpp ../cmake/winui3-example.manifest)
  target_link_libraries(winui3_dialog_test PRIVATE nativeapi)
  nativeapi_deploy_winui3(winui3_dialog_test)
  add_executable(winui3_root_key_and_backdrop_windows_test
                 winui3_root_key_and_backdrop_windows_test.cpp ../cmake/winui3-example.manifest)
  target_link_libraries(winui3_root_key_and_backdrop_windows_test PRIVATE nativeapi)
  nativeapi_deploy_winui3(winui3_root_key_and_backdrop_windows_test)
  add_test(NAME winui3_root_key_and_backdrop_windows_test
           COMMAND winui3_root_key_and_backdrop_windows_test)
  set_tests_properties(winui3_root_key_and_backdrop_windows_test
                       PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()

if(WIN32)
  add_executable(window_title_bar_double_click_windows_test window_title_bar_double_click_windows_test.cpp)
  target_link_libraries(window_title_bar_double_click_windows_test PRIVATE nativeapi)
  add_executable(window_mouse_forwarding_windows_test window_mouse_forwarding_windows_test.cpp)
  target_link_libraries(window_mouse_forwarding_windows_test PRIVATE nativeapi)
  add_test(NAME window_mouse_forwarding_windows_test COMMAND window_mouse_forwarding_windows_test)
  set_tests_properties(window_mouse_forwarding_windows_test PROPERTIES TIMEOUT 10)
  add_executable(window_mouse_policy_windows_test window_mouse_policy_windows_test.cpp)
  target_link_libraries(window_mouse_policy_windows_test PRIVATE nativeapi)
  add_test(NAME window_mouse_policy_windows_test COMMAND window_mouse_policy_windows_test)
  set_tests_properties(window_mouse_policy_windows_test PROPERTIES TIMEOUT 10)
  add_executable(window_manager_get_current_windows_test window_manager_get_current_windows_test.cpp)
  target_link_libraries(window_manager_get_current_windows_test PRIVATE nativeapi)
  add_test(NAME window_manager_get_current_windows_test COMMAND window_manager_get_current_windows_test)
  set_tests_properties(window_manager_get_current_windows_test PROPERTIES TIMEOUT 10)
  add_executable(window_manager_tray_stability_windows_test window_manager_tray_stability_windows_test.cpp)
  target_link_libraries(window_manager_tray_stability_windows_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME window_manager_tray_stability_windows_test COMMAND window_manager_tray_stability_windows_test)
  set_tests_properties(window_manager_tray_stability_windows_test PROPERTIES TIMEOUT 15)
  add_executable(window_system_menu_windows_test window_system_menu_windows_test.cpp)
  target_link_libraries(window_system_menu_windows_test PRIVATE nativeapi)
  # Explicit desktop regression; captures only a pixel inside its own windows.
  add_executable(window_content_protection_windows_test window_content_protection_windows_test.cpp)
  target_link_libraries(window_content_protection_windows_test PRIVATE nativeapi)
  # Explicit desktop regression; --preview shows all four DWM policies.
  add_executable(window_corner_preference_windows_test window_corner_preference_windows_test.cpp)
  target_link_libraries(window_corner_preference_windows_test PRIVATE nativeapi)
  add_executable(desktop_features_test desktop_features_test.cpp)
  target_link_libraries(desktop_features_test PRIVATE nativeapi)
  add_test(NAME desktop_features_test COMMAND desktop_features_test)
  set_tests_properties(desktop_features_test PROPERTIES TIMEOUT 20)
  if(NATIVEAPI_ENABLE_WINUI3)
    target_sources(desktop_features_test PRIVATE ../cmake/winui3-example.manifest)
    nativeapi_deploy_winui3(desktop_features_test)
  endif()
endif()

# Explicit desktop integration test for the classic Win32 title-bar backend.
if(WIN32 AND NOT NATIVEAPI_ENABLE_WINUI3)
  add_executable(window_maximize_test window_maximize_test.cpp)
  target_link_libraries(window_maximize_test PRIVATE nativeapi)
endif()

# Explicit desktop test: temporarily switches the app theme and restores it.
# Not registered with CTest because it needs an interactive desktop.
if(WIN32)
  add_executable(menu_theme_test menu_theme_test.cpp)
  target_link_libraries(menu_theme_test PRIVATE nativeapi)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  string(TOUPPER "${NATIVEAPI_LINUX_BACKEND}" _NATIVEAPI_TEST_LINUX_BACKEND)
  if(_NATIVEAPI_TEST_LINUX_BACKEND STREQUAL "GTK3")
    set(_NATIVEAPI_LINUX_GTK3 TRUE)
  else()
    set(_NATIVEAPI_LINUX_GTK3 FALSE)
  endif()
else()
  set(_NATIVEAPI_LINUX_GTK3 FALSE)
endif()

# Explicit desktop integration test; requires a running window manager.
if(_NATIVEAPI_LINUX_GTK3)
  # Inspect real server input regions without injecting input into the desktop.
  add_executable(window_title_bar_double_click_linux_test window_title_bar_double_click_linux_test.cpp)
  target_link_libraries(window_title_bar_double_click_linux_test PRIVATE nativeapi)
  add_executable(window_mouse_forwarding_linux_test window_mouse_forwarding_linux_test.cpp)
  target_link_libraries(window_mouse_forwarding_linux_test PRIVATE nativeapi)
  add_test(NAME window_mouse_forwarding_linux_test COMMAND window_mouse_forwarding_linux_test)
  set_tests_properties(window_mouse_forwarding_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_executable(window_mouse_passthrough_linux_test window_mouse_passthrough_linux_test.cpp)
  target_link_libraries(window_mouse_passthrough_linux_test PRIVATE nativeapi Xext)
  add_test(NAME window_mouse_passthrough_linux_test COMMAND window_mouse_passthrough_linux_test)
  set_tests_properties(window_mouse_passthrough_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  # Explicit integration in a private Xvfb session or Wayland negative path.
  add_executable(window_system_menu_linux_test window_system_menu_linux_test.cpp)
  target_link_libraries(window_system_menu_linux_test PRIVATE nativeapi)
  add_executable(window_size_constraints_linux_test window_size_constraints_linux_test.cpp)
  target_link_libraries(window_size_constraints_linux_test PRIVATE nativeapi)
  add_executable(window_minimum_restore_linux_test window_minimum_restore_linux_test.cpp)
  target_link_libraries(window_minimum_restore_linux_test PRIVATE nativeapi)
endif()

if(WIN32)
  add_executable(window_size_constraints_windows_test window_size_constraints_windows_test.cpp)
  target_link_libraries(window_size_constraints_windows_test PRIVATE nativeapi)
endif()

# Explicit desktop integration test; requires a running window manager.
if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_resizable_linux_test window_resizable_linux_test.cpp)
  target_link_libraries(window_resizable_linux_test PRIVATE nativeapi)
endif()

# Explicit desktop integration test; creates windows but sends no input.
if(WIN32 OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_resizable_desktop_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_resizable_desktop_test window_resizable_desktop_test.cpp)
  target_link_libraries(window_resizable_desktop_test PRIVATE nativeapi)
endif()

if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_controls_linux_test window_controls_linux_test.cpp)
  target_link_libraries(window_controls_linux_test PRIVATE nativeapi)
endif()

if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_restore_linux_test window_restore_linux_test.cpp)
  target_link_libraries(window_restore_linux_test PRIVATE nativeapi)
endif()

# Explicit desktop integration test; requires a running compositor (meant for one that
# sends tiled states to floating windows, such as Hyprland).
if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_shadow_remap_linux_test window_shadow_remap_linux_test.cpp)
  target_link_libraries(window_shadow_remap_linux_test PRIVATE nativeapi)
  add_executable(window_shadow_visual_linux_test window_shadow_visual_linux_test.cpp)
  target_link_libraries(window_shadow_visual_linux_test PRIVATE nativeapi Xext)
  # Real GTK helper/backend regression; skips when no display is available.
  # Build the internal helper in one translation unit so its GDK writes can be
  # counted without changing or interposing the public nativeapi library.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SHADOW_GTK REQUIRED IMPORTED_TARGET gtk+-3.0)
  add_executable(window_shadow_gutter_linux_test
    window_shadow_gutter_linux_test.cpp ../src/window_shape.cpp ../src/window_shadow.cpp)
  target_compile_features(window_shadow_gutter_linux_test PRIVATE cxx_std_17)
  target_compile_definitions(window_shadow_gutter_linux_test PRIVATE NATIVEAPI_LINUX_GTK3)
  target_link_libraries(window_shadow_gutter_linux_test PRIVATE PkgConfig::SHADOW_GTK)
  add_test(NAME window_shadow_gutter_linux_test COMMAND window_shadow_gutter_linux_test)
  set_tests_properties(window_shadow_gutter_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10)
endif()

# Explicit desktop integration test; creates windows but sends no input.
if(WIN32 OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_aspect_ratio_desktop_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_aspect_ratio_desktop_test window_aspect_ratio_desktop_test.cpp)
  target_link_libraries(window_aspect_ratio_desktop_test PRIVATE nativeapi)
endif()

if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_aspect_ratio_linux_test window_aspect_ratio_linux_test.cpp)
  target_link_libraries(window_aspect_ratio_linux_test PRIVATE nativeapi)
endif()

# The C ABI releases every callback's user_data exactly once, on the main
# thread, after the core lets the callback go.
add_executable(user_data_release_test user_data_release_test.cpp)
target_link_libraries(user_data_release_test PRIVATE nativeapi)
add_test(NAME user_data_release_test COMMAND user_data_release_test)
set_tests_properties(user_data_release_test PROPERTIES TIMEOUT 20)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(window_manager_hooks_linux_test window_manager_hooks_linux_test.cpp)
  target_link_libraries(window_manager_hooks_linux_test PRIVATE nativeapi)
  add_test(NAME window_manager_hooks_linux_test COMMAND window_manager_hooks_linux_test)
  set_tests_properties(window_manager_hooks_linux_test PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(shortcut_shutdown_linux_test shortcut_shutdown_linux_test.cpp)
  target_link_libraries(shortcut_shutdown_linux_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME shortcut_shutdown_linux_test COMMAND shortcut_shutdown_linux_test)
  set_tests_properties(shortcut_shutdown_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 8)
endif()

# Explicit desktop regression; --clicks is driven by the guarded GUI harness.
if(WIN32 OR _NATIVEAPI_LINUX_GTK3)
  add_executable(window_focus_policy_test window_focus_policy_test.cpp)
  target_link_libraries(window_focus_policy_test PRIVATE nativeapi)
  # Focus()/Blur() across processes; changes the foreground window, run by hand.
  add_executable(window_focus_return_test window_focus_return_test.cpp)
  target_link_libraries(window_focus_return_test PRIVATE nativeapi)
endif()

# Real SNI properties and initial watcher registration, on a private session bus.
# No desktop or tray panel required.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(tray_template_linux_test tray_template_linux_test.cpp)
  target_link_libraries(tray_template_linux_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME tray_template_linux_test COMMAND tray_template_linux_test)
  set_tests_properties(tray_template_linux_test PROPERTIES TIMEOUT 30)
  add_executable(tray_identifier_linux_test tray_identifier_linux_test.cpp)
  target_link_libraries(tray_identifier_linux_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME tray_identifier_linux_test COMMAND tray_identifier_linux_test)
  set_tests_properties(tray_identifier_linux_test PROPERTIES TIMEOUT 30)
endif()

# Explicit desktop test: macOS status items require an AppKit session.
if(WIN32 OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(tray_identifier_desktop_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(tray_identifier_desktop_test tray_identifier_desktop_test.cpp)
  target_link_libraries(tray_identifier_desktop_test PRIVATE nativeapi)
endif()

add_executable(window_close_request_test window_close_request_test.cpp)
target_link_libraries(window_close_request_test PRIVATE nativeapi Threads::Threads)
add_test(NAME window_close_request_test COMMAND window_close_request_test)
set_tests_properties(window_close_request_test PROPERTIES TIMEOUT 10)
if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(window_close_macos_test window_close_macos_test.mm)
  target_link_libraries(window_close_macos_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME window_close_macos_test COMMAND window_close_macos_test)
  set_tests_properties(window_close_macos_test PROPERTIES TIMEOUT 10)
endif()
if(WIN32)
  add_executable(window_close_windows_test window_close_windows_test.cpp)
  target_link_libraries(window_close_windows_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME window_close_windows_test COMMAND window_close_windows_test)
  set_tests_properties(window_close_windows_test PROPERTIES TIMEOUT 10)
  add_executable(window_destroy_quit_windows_test window_destroy_quit_windows_test.cpp)
  target_link_libraries(window_destroy_quit_windows_test PRIVATE nativeapi comctl32)
  add_test(NAME window_destroy_quit_windows_test COMMAND window_destroy_quit_windows_test)
  set_tests_properties(window_destroy_quit_windows_test PROPERTIES TIMEOUT 15)
  # WindowManager first touched from a thread that never reads Win32 messages: the
  # WinEvent hooks and the geometry subclass still have to end up on the thread
  # that owns the windows.
  add_executable(window_manager_ui_thread_windows_test window_manager_ui_thread_windows_test.cpp)
  target_link_libraries(window_manager_ui_thread_windows_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME window_manager_ui_thread_windows_test COMMAND window_manager_ui_thread_windows_test)
  set_tests_properties(window_manager_ui_thread_windows_test PROPERTIES TIMEOUT 30)
  # Deferred work from the thread that loaded the library, which never pumps, lands
  # on the thread that owns this process's windows.
  add_executable(run_on_main_thread_windows_test run_on_main_thread_windows_test.cpp)
  target_link_libraries(run_on_main_thread_windows_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME run_on_main_thread_windows_test COMMAND run_on_main_thread_windows_test)
  set_tests_properties(run_on_main_thread_windows_test PROPERTIES TIMEOUT 30)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(window_close_linux_test window_close_linux_test.cpp)
  target_link_libraries(window_close_linux_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME window_close_linux_test COMMAND window_close_linux_test)
  set_tests_properties(window_close_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10)
  add_executable(window_close_manager_first_linux_test window_close_manager_first_linux_test.cpp)
  target_link_libraries(window_close_manager_first_linux_test PRIVATE nativeapi)
  add_test(NAME window_close_manager_first_linux_test COMMAND window_close_manager_first_linux_test)
  set_tests_properties(window_close_manager_first_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10)
  add_executable(drop_target_linux_test drop_target_linux_test.cpp)
  target_link_libraries(drop_target_linux_test PRIVATE nativeapi)
  add_test(NAME drop_target_linux_test COMMAND drop_target_linux_test)
  set_tests_properties(drop_target_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10)
endif()

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(application_native_quit_macos_test application_native_quit_macos_test.mm)
  target_link_libraries(application_native_quit_macos_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME application_native_quit_macos_test COMMAND application_native_quit_macos_test)
  set_tests_properties(application_native_quit_macos_test PROPERTIES TIMEOUT 10)
endif()

add_executable(clipboard_validation_test clipboard_validation_test.cpp)
target_link_libraries(clipboard_validation_test PRIVATE nativeapi)
add_test(NAME clipboard_validation_test COMMAND clipboard_validation_test)

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  add_executable(clipboard_scope_test clipboard_scope_test.cpp)
  target_link_libraries(clipboard_scope_test PRIVATE nativeapi)
  add_test(NAME clipboard_scope_test COMMAND clipboard_scope_test)
  set_tests_properties(clipboard_scope_test PROPERTIES TIMEOUT 20)
endif()

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # Manually run: snapshots and restores every native pasteboard item/type.
  add_executable(clipboard_macos_test clipboard_macos_test.mm)
  target_compile_options(clipboard_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(clipboard_macos_test PRIVATE nativeapi "-framework Cocoa")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # UIKit host; run explicitly in a simulator, never in headless CTest.
  add_executable(clipboard_ios_test MACOSX_BUNDLE clipboard_ios_test.mm)
  target_compile_options(clipboard_ios_test PRIVATE -fobjc-arc)
  target_link_libraries(clipboard_ios_test PRIVATE nativeapi)
  set_target_properties(clipboard_ios_test PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER dev.nativeapi.clipboard-test
    MACOSX_BUNDLE_BUNDLE_NAME clipboard_ios_test
    MACOSX_BUNDLE_BUNDLE_VERSION 1)
endif()

if(_NATIVEAPI_LINUX_GTK3)
  # Explicit private Xvfb integration; changes that display's clipboard.
  add_executable(clipboard_linux_test clipboard_linux_test.cpp)
  target_link_libraries(clipboard_linux_test PRIVATE nativeapi)
  # Explicit private Xvfb integration; drives the in-process GTK chooser.
  add_executable(file_dialog_linux_test file_dialog_linux_test.cpp)
  target_link_libraries(file_dialog_linux_test PRIVATE nativeapi)
endif()

if(ANDROID)
  # C++ NativeActivity hosts; package/run explicitly in an emulator, not CTest.
  add_library(clipboard_android_test SHARED clipboard_android_test.cpp)
  target_link_libraries(clipboard_android_test PRIVATE nativeapi)
  add_library(clipboard_android_writer SHARED clipboard_android_test.cpp)
  target_compile_definitions(clipboard_android_writer PRIVATE NATIVEAPI_CLIPBOARD_WRITER=1)
  target_link_libraries(clipboard_android_writer PRIVATE nativeapi)
  add_library(android_runtime_test SHARED android_runtime_test.cpp)
  target_link_libraries(android_runtime_test PRIVATE nativeapi)
endif()

# Portable Android Runtime requestCode router, handler-chain, and weak
# Activity stack lifecycle logic (runs on all desktop hosts without JNI/NDK).
add_executable(android_runtime_router_test android_runtime_router_test.cpp)
target_compile_features(android_runtime_router_test PRIVATE cxx_std_17)
target_link_libraries(android_runtime_router_test PRIVATE Threads::Threads)
add_test(NAME android_runtime_router_test COMMAND android_runtime_router_test)
set_tests_properties(android_runtime_router_test PROPERTIES TIMEOUT 20)

# Controlled platform seam: distinguish an enumeration error from an empty topology.
add_executable(display_enumeration_failure_test
  display_enumeration_failure_test.cpp ../src/display_manager.cpp)
target_compile_features(display_enumeration_failure_test PRIVATE cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(display_enumeration_failure_test PRIVATE Threads::Threads)
add_test(NAME display_enumeration_failure_test COMMAND display_enumeration_failure_test)

# Backend refusal must preserve the public registration so removal can be retried.
add_executable(shortcut_unregister_failure_test
  shortcut_unregister_failure_test.cpp ../src/shortcut_manager.cpp ../src/shortcut.cpp)
target_compile_features(shortcut_unregister_failure_test PRIVATE cxx_std_17)
target_link_libraries(shortcut_unregister_failure_test PRIVATE Threads::Threads)
add_test(NAME shortcut_unregister_failure_test COMMAND shortcut_unregister_failure_test)
set_tests_properties(shortcut_unregister_failure_test PROPERTIES TIMEOUT 10)

add_executable(shortcut_registration_request_test
  shortcut_registration_request_test.cpp ../src/shortcut_manager.cpp ../src/shortcut.cpp)
target_compile_features(shortcut_registration_request_test PRIVATE cxx_std_17)
target_link_libraries(shortcut_registration_request_test PRIVATE Threads::Threads)
add_test(NAME shortcut_registration_request_test COMMAND shortcut_registration_request_test)
set_tests_properties(shortcut_registration_request_test PROPERTIES TIMEOUT 10)

# Shared value/ABI contract suite; also executed inside both OHOS guest types.
add_executable(foundation_values_test foundation_values_test.cpp)
target_link_libraries(foundation_values_test PRIVATE nativeapi Threads::Threads)
add_test(NAME foundation_values_test COMMAND foundation_values_test)
set_tests_properties(foundation_values_test PROPERTIES TIMEOUT 20)

# Public-SDK shadow image math, including shape clipping and straight RGBA.
add_executable(ohos_shadow_raster_test ohos_shadow_raster_test.cpp)
target_link_libraries(ohos_shadow_raster_test PRIVATE nativeapi)
add_test(NAME ohos_shadow_raster_test COMMAND ohos_shadow_raster_test)

# Migrated appbar, keyboard-grab and macOS frame/space capabilities. Manual:
# creates windows and briefly reserves desktop space; sends no synthetic input.
if(WIN32 OR _NATIVEAPI_LINUX_GTK3 OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_migration_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_migration_test window_migration_test.cpp)
  target_link_libraries(window_migration_test PRIVATE nativeapi)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(shortcut_native_linux_test shortcut_native_linux_test.cpp)
  target_link_libraries(shortcut_native_linux_test PRIVATE nativeapi X11 Threads::Threads)
  add_test(NAME shortcut_native_linux_test COMMAND shortcut_native_linux_test)
  set_tests_properties(shortcut_native_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_executable(shortcut_portal_linux_test shortcut_portal_linux_test.cpp)
  target_compile_definitions(shortcut_portal_linux_test PRIVATE NATIVEAPI_PORTAL_MANAGER_TEST=1)
  target_link_libraries(shortcut_portal_linux_test PRIVATE nativeapi Threads::Threads)
  add_test(NAME shortcut_portal_linux_test COMMAND shortcut_portal_linux_test)
  set_tests_properties(shortcut_portal_linux_test PROPERTIES TIMEOUT 30)
  add_executable(shortcut_portal_live_linux_probe shortcut_portal_live_linux_probe.cpp)
  target_link_libraries(shortcut_portal_live_linux_probe PRIVATE nativeapi Threads::Threads)
endif()

# Manual no-input caption group/policy checks; requires a desktop compositor.
if(WIN32 OR _NATIVEAPI_LINUX_GTK3 OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  if(APPLE)
    set_source_files_properties(window_controls_test.cpp PROPERTIES LANGUAGE OBJCXX)
  endif()
  add_executable(window_controls_test window_controls_test.cpp)
  target_link_libraries(window_controls_test PRIVATE nativeapi)
endif()

if(_NATIVEAPI_LINUX_GTK3)
  add_executable(window_startup_state_linux_test window_startup_state_linux_test.cpp)
  target_link_libraries(window_startup_state_linux_test PRIVATE nativeapi)
  add_executable(window_controls_x11_test window_controls_x11_test.cpp)
  target_link_libraries(window_controls_x11_test PRIVATE nativeapi)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Private display integration; never sends synthetic input. Skip without GTK.
  add_executable(tray_context_menu_linux_test tray_context_menu_linux_test.cpp)
  target_link_libraries(tray_context_menu_linux_test PRIVATE nativeapi)
  add_test(NAME tray_context_menu_linux_test COMMAND tray_context_menu_linux_test)
  set_tests_properties(tray_context_menu_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  if(NOT _NATIVEAPI_LINUX_GTK3)
    add_executable(gtk4_features_linux_test gtk4_features_linux_test.cpp)
    target_link_libraries(gtk4_features_linux_test PRIVATE nativeapi)
    add_test(NAME gtk4_features_linux_test COMMAND gtk4_features_linux_test)
    set_tests_properties(gtk4_features_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  endif()
endif()

add_executable(message_dialog_extended_test message_dialog_extended_test.cpp)
target_link_libraries(message_dialog_extended_test PRIVATE nativeapi)
add_test(NAME message_dialog_extended_test COMMAND message_dialog_extended_test)
set_tests_properties(message_dialog_extended_test PROPERTIES TIMEOUT 10)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(message_dialog_macos_sheet_test message_dialog_macos_sheet_test.mm)
  target_compile_options(message_dialog_macos_sheet_test PRIVATE -fobjc-arc)
  target_link_libraries(message_dialog_macos_sheet_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME message_dialog_macos_sheet_test COMMAND message_dialog_macos_sheet_test)
  set_tests_properties(message_dialog_macos_sheet_test PROPERTIES TIMEOUT 15)
  add_executable(text_view_macos_test text_view_macos_test.mm)
  target_compile_options(text_view_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(text_view_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME text_view_macos_test COMMAND text_view_macos_test)

  add_executable(view_input_macos_test view_input_macos_test.mm)
  target_compile_options(view_input_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(view_input_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME view_input_macos_test COMMAND view_input_macos_test)

  add_executable(menu_roles_macos_test menu_roles_macos_test.mm)
  target_compile_options(menu_roles_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(menu_roles_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME menu_roles_macos_test COMMAND menu_roles_macos_test)

  add_executable(drop_target_macos_test drop_target_macos_test.mm)
  target_compile_options(drop_target_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(drop_target_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME drop_target_macos_test COMMAND drop_target_macos_test)
  add_executable(file_dialog_macos_test file_dialog_macos_test.mm)
  target_compile_options(file_dialog_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(file_dialog_macos_test PRIVATE nativeapi "-framework Cocoa"
    "-weak_framework UniformTypeIdentifiers")
  add_test(NAME file_dialog_macos_test COMMAND file_dialog_macos_test)
  set_tests_properties(file_dialog_macos_test PROPERTIES TIMEOUT 20)
endif()

if(WIN32)
  add_executable(window_fullscreen_hidden_titlebar_windows_test
                 window_fullscreen_hidden_titlebar_windows_test.cpp)
  target_link_libraries(window_fullscreen_hidden_titlebar_windows_test PRIVATE nativeapi)
  add_test(NAME window_fullscreen_hidden_titlebar_windows_test
           COMMAND window_fullscreen_hidden_titlebar_windows_test)
  set_tests_properties(window_fullscreen_hidden_titlebar_windows_test PROPERTIES TIMEOUT 20)
  add_executable(window_geometry_and_shadow_windows_test
                 window_geometry_and_shadow_windows_test.cpp)
  target_link_libraries(window_geometry_and_shadow_windows_test PRIVATE nativeapi)
  add_test(NAME window_geometry_and_shadow_windows_test
           COMMAND window_geometry_and_shadow_windows_test)
  set_tests_properties(window_geometry_and_shadow_windows_test PROPERTIES TIMEOUT 30)
  add_executable(canvas_view_stroke_windows_test canvas_view_stroke_windows_test.cpp)
  target_link_libraries(canvas_view_stroke_windows_test PRIVATE nativeapi)
  add_test(NAME canvas_view_stroke_windows_test COMMAND canvas_view_stroke_windows_test)
  set_tests_properties(canvas_view_stroke_windows_test PROPERTIES TIMEOUT 20)
  if(NATIVEAPI_ENABLE_WINUI3)
    add_executable(canvas_view_stroke_winui3_windows_test
                   canvas_view_stroke_winui3_windows_test.cpp ../cmake/winui3-example.manifest)
    add_dependencies(canvas_view_stroke_winui3_windows_test nativeapi_winui3_projection)
    target_include_directories(canvas_view_stroke_winui3_windows_test PRIVATE
      "${PROJECT_BINARY_DIR}/src/winui3-projection"
      "${NATIVEAPI_WINAPPSDK_DIR}/include")
    target_compile_definitions(canvas_view_stroke_winui3_windows_test PRIVATE NOMINMAX)
    target_link_libraries(canvas_view_stroke_winui3_windows_test PRIVATE nativeapi windowsapp)
    nativeapi_deploy_winui3(canvas_view_stroke_winui3_windows_test)
    add_test(NAME canvas_view_stroke_winui3_windows_test
             COMMAND canvas_view_stroke_winui3_windows_test)
    set_tests_properties(canvas_view_stroke_winui3_windows_test
                         PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
  endif()
endif()

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux" OR (APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS"))
  add_executable(application_single_instance_test application_single_instance_test.cpp)
  target_link_libraries(application_single_instance_test PRIVATE nativeapi)
  add_test(NAME application_single_instance_test COMMAND application_single_instance_test)
  set_tests_properties(application_single_instance_test PROPERTIES TIMEOUT 20)

  add_executable(application_frontmost_test application_frontmost_test.cpp)
  target_link_libraries(application_frontmost_test PRIVATE nativeapi)
  add_test(NAME application_frontmost_test COMMAND application_frontmost_test)
  set_tests_properties(application_frontmost_test PROPERTIES TIMEOUT 20)
endif()

add_executable(notification_manager_test notification_manager_test.cpp)
target_link_libraries(notification_manager_test PRIVATE nativeapi)
add_test(NAME notification_manager_test COMMAND notification_manager_test)

add_executable(secure_storage_test secure_storage_test.cpp)
target_link_libraries(secure_storage_test PRIVATE nativeapi)
add_test(NAME secure_storage_test COMMAND secure_storage_test)
set_tests_properties(secure_storage_test PROPERTIES TIMEOUT 20)

if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(secure_storage_apple_test secure_storage_apple_test.mm)
  target_link_libraries(secure_storage_apple_test PRIVATE nativeapi)
  add_test(NAME secure_storage_apple_test COMMAND secure_storage_apple_test)
endif()

add_executable(power_monitor_test power_monitor_test.cpp)
target_link_libraries(power_monitor_test PRIVATE nativeapi)
add_test(NAME power_monitor_test COMMAND power_monitor_test)
set_tests_properties(power_monitor_test PROPERTIES TIMEOUT 15)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(canvas_view_stroke_linux_test canvas_view_stroke_linux_test.cpp)
  target_link_libraries(canvas_view_stroke_linux_test PRIVATE nativeapi)
  add_test(NAME canvas_view_stroke_linux_test COMMAND canvas_view_stroke_linux_test)
  set_tests_properties(canvas_view_stroke_linux_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
  add_executable(application_system_events_linux_test application_system_events_linux_test.cpp)
  target_link_libraries(application_system_events_linux_test PRIVATE nativeapi)
  add_test(NAME application_system_events_linux_test COMMAND application_system_events_linux_test)
  set_tests_properties(application_system_events_linux_test PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
  find_program(DBUS_RUN_SESSION dbus-run-session)
  if(DBUS_RUN_SESSION AND EXISTS "/usr/bin/python3")
    add_test(NAME notification_service_linux_test COMMAND ${DBUS_RUN_SESSION} --
      /usr/bin/python3 ${CMAKE_CURRENT_SOURCE_DIR}/notification_service_linux.py
      $<TARGET_FILE:notification_manager_test>)
    add_test(NAME notification_omarchy_linux_test COMMAND ${DBUS_RUN_SESSION} --
      /usr/bin/python3 ${CMAKE_CURRENT_SOURCE_DIR}/notification_service_linux.py
      $<TARGET_FILE:notification_manager_test> --omarchy)
    set_tests_properties(notification_service_linux_test notification_omarchy_linux_test
      PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
  endif()
endif()
if(APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
  add_executable(notification_manager_macos_test MACOSX_BUNDLE notification_manager_macos_test.mm)
  set_target_properties(notification_manager_macos_test PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.nativeapi.notification-test")
  target_compile_options(notification_manager_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(notification_manager_macos_test PRIVATE nativeapi "-framework UserNotifications")
  add_test(NAME notification_manager_macos_test COMMAND notification_manager_macos_test)

  add_executable(canvas_view_stroke_macos_test canvas_view_stroke_macos_test.mm)
  target_compile_options(canvas_view_stroke_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(canvas_view_stroke_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME canvas_view_stroke_macos_test COMMAND canvas_view_stroke_macos_test)
  set_tests_properties(canvas_view_stroke_macos_test PROPERTIES TIMEOUT 20)

  add_executable(power_monitor_macos_test power_monitor_macos_test.mm)
  target_compile_options(power_monitor_macos_test PRIVATE -fobjc-arc)
  target_link_libraries(power_monitor_macos_test PRIVATE nativeapi "-framework Cocoa")
  add_test(NAME power_monitor_macos_test COMMAND power_monitor_macos_test)
  set_tests_properties(power_monitor_macos_test PROPERTIES TIMEOUT 15)
endif()
