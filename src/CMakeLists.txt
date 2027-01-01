# The Flutter tooling requires that developers have CMake 3.10 or later
# installed. You should not increase this version, as doing so will cause
# the plugin to fail to compile for some customers of the plugin.
cmake_minimum_required(VERSION 3.10)

project(nativeapi VERSION 0.0.1 LANGUAGES CXX)

option(NATIVEAPI_ENABLE_WINUI3 "Use WinUI 3 for Windows UI components (MSVC only)" OFF)
option(NATIVEAPI_APPLE_PERMISSION_CAMERA "Include Apple AVFoundation camera permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_MICROPHONE "Include Apple AVFoundation microphone permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_PHOTOS "Include Apple Photos permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_LOCATION "Include Apple CoreLocation permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_BLUETOOTH "Include Apple CoreBluetooth permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_CONTACTS "Include Apple Contacts permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_CALENDAR "Include Apple EventKit calendar permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_REMINDERS "Include Apple EventKit reminders permission support" ON)
option(NATIVEAPI_APPLE_PERMISSION_SENSORS "Include Apple CoreMotion sensors permission support (iOS)" ON)
option(NATIVEAPI_APP_STORE "Exclude Mac App Store restricted APIs (Accessibility trust checks)" OFF)
set(NATIVEAPI_LINUX_BACKEND "GTK4" CACHE STRING "Linux GTK backend (GTK4 or GTK3)")
set_property(CACHE NATIVEAPI_LINUX_BACKEND PROPERTY STRINGS GTK4 GTK3)
set(NATIVEAPI_INCLUDE_MODULES "" CACHE STRING "Comma/semicolon-separated module stems to include (with automatic dependency resolution)")
set(NATIVEAPI_EXCLUDE_MODULES "" CACHE STRING "Comma/semicolon-separated module stems or features to exclude")
set(NATIVEAPI_MOBILE_EXCLUDE_MODULES
    "tray_icon,tray_manager,window_taskbar,launch_at_login,screen_capturer,screen_recorder,audio_capturer"
    CACHE STRING "Desktop-only module stems excluded when NATIVEAPI_MOBILE_PRESET is enabled")
option(NATIVEAPI_MOBILE_PRESET
    "Exclude desktop-only modules (NATIVEAPI_MOBILE_EXCLUDE_MODULES) for leaner mobile builds" OFF)

# Enable Objective-C++
if(APPLE)
    enable_language(OBJCXX)
endif()

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Common source files
file(GLOB COMMON_SOURCES "*.cpp" "foundation/*.cpp")
list(FILTER COMMON_SOURCES EXCLUDE REGEX "platform/*")

# C API source files
file(GLOB CAPI_SOURCES "capi/*.cpp" "capi/*.c")

# Platform-specific source files
if(WASI OR CMAKE_SYSTEM_NAME STREQUAL "WASI")
    file(GLOB PLATFORM_SOURCES "platform/wasi/*.cpp")
elseif(ANDROID)
    file(GLOB PLATFORM_SOURCES "platform/android/*.cpp")
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    file(GLOB PLATFORM_SOURCES "platform/ios/*.mm")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    string(TOUPPER "${NATIVEAPI_LINUX_BACKEND}" _NATIVEAPI_LINUX_BACKEND_UPPER)
    if(_NATIVEAPI_LINUX_BACKEND_UPPER STREQUAL "GTK4")
        set(NATIVEAPI_LINUX_GTK_PACKAGE "gtk4")
        set(NATIVEAPI_LINUX_GTK_DEFINE "NATIVEAPI_LINUX_GTK4")
    elseif(_NATIVEAPI_LINUX_BACKEND_UPPER STREQUAL "GTK3")
        set(NATIVEAPI_LINUX_GTK_PACKAGE "gtk+-3.0")
        set(NATIVEAPI_LINUX_GTK_DEFINE "NATIVEAPI_LINUX_GTK3")
    else()
        message(FATAL_ERROR
            "Invalid NATIVEAPI_LINUX_BACKEND='${NATIVEAPI_LINUX_BACKEND}'. Expected GTK4 or GTK3.")
    endif()
    file(GLOB PLATFORM_SOURCES "platform/linux/*.cpp")
    # Find packages for Linux
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK REQUIRED IMPORTED_TARGET ${NATIVEAPI_LINUX_GTK_PACKAGE} gio-unix-2.0)
    pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
    pkg_check_modules(XI REQUIRED IMPORTED_TARGET xi)
    # HttpClient is optional on Linux: it is built on libcurl when pkg-config finds it.
    pkg_check_modules(CURL IMPORTED_TARGET libcurl)
    if(TARGET PkgConfig::CURL)
      set(NATIVEAPI_LINUX_HAVE_CURL ON)
    endif()
elseif(APPLE)
    file(GLOB PLATFORM_SOURCES "platform/macos/*.mm")
elseif(CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    file(GLOB PLATFORM_SOURCES CONFIGURE_DEPENDS "platform/ohos/*.cpp")
elseif(WIN32)
    file(GLOB PLATFORM_SOURCES "platform/windows/*.cpp")
    list(FILTER PLATFORM_SOURCES EXCLUDE REGEX "(menu_winui3|message_dialog_winui3|system_colors_winui3|window_winui3|winui3_runtime|view_winui3)_windows\\.cpp$")
    if(NATIVEAPI_ENABLE_WINUI3)
      list(FILTER PLATFORM_SOURCES EXCLUDE REGEX "message_dialog_windows\\.cpp$")
    endif()
else()
    set(PLATFORM_SOURCES "")
endif()

# Apply optional mobile pruning preset before module filtering.
set(_nativeapi_mobile_preset "${NATIVEAPI_MOBILE_PRESET}")
if(NOT _nativeapi_mobile_preset AND DEFINED ENV{NATIVEAPI_MOBILE_PRESET})
  string(TOUPPER "$ENV{NATIVEAPI_MOBILE_PRESET}" _env_mobile_preset)
  if(_env_mobile_preset STREQUAL "1" OR _env_mobile_preset STREQUAL "ON" OR
     _env_mobile_preset STREQUAL "TRUE" OR _env_mobile_preset STREQUAL "YES")
    set(_nativeapi_mobile_preset ON)
  endif()
endif()
if(_nativeapi_mobile_preset)
  set(_effective_exclude "${NATIVEAPI_EXCLUDE_MODULES}")
  if("${_effective_exclude}" STREQUAL "" AND DEFINED ENV{NATIVEAPI_EXCLUDE_MODULES})
    set(_effective_exclude "$ENV{NATIVEAPI_EXCLUDE_MODULES}")
  endif()
  if("${_effective_exclude}" STREQUAL "")
    set(NATIVEAPI_EXCLUDE_MODULES "${NATIVEAPI_MOBILE_EXCLUDE_MODULES}")
  else()
    set(NATIVEAPI_EXCLUDE_MODULES "${_effective_exclude},${NATIVEAPI_MOBILE_EXCLUDE_MODULES}")
  endif()
endif()

# Apply optional module include/exclude filtering before creating the library target.
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/ModuleFilter.cmake")
nativeapi_filter_modules(
  "${CMAKE_CURRENT_SOURCE_DIR}"
  COMMON_SOURCES
  CAPI_SOURCES
  PLATFORM_SOURCES
  NATIVEAPI_MODULE_DEFINES
)

# Add library target
add_library(nativeapi STATIC
  ${COMMON_SOURCES}
  ${PLATFORM_SOURCES}
  ${CAPI_SOURCES}
)

if(NATIVEAPI_MODULE_DEFINES)
  target_compile_definitions(nativeapi PUBLIC ${NATIVEAPI_MODULE_DEFINES})
endif()

if(NATIVEAPI_APP_STORE)
  target_compile_definitions(nativeapi PUBLIC NATIVEAPI_APP_STORE=1)
endif()

if(NATIVEAPI_ENABLE_WINUI3)
  include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/WinUI3.cmake")
endif()

# Set library properties
# Propagate the language requirement to anything that links nativeapi.
#
# The CMAKE_CXX_STANDARD variables above are directory-scoped: they govern this
# subdirectory's own targets and nothing else. Consumers (tests, examples, and
# any downstream project doing add_subdirectory or find_package) were therefore
# compiled at the toolchain default, which is how a header using std::optional
# could fail to compile in a target that links this library.
target_compile_features(nativeapi PUBLIC cxx_std_17)

set_target_properties(nativeapi PROPERTIES
  PUBLIC_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/../include/**/*.h"
)

# Set library include directories
target_include_directories(nativeapi PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>
  $<INSTALL_INTERFACE:include>
)

if (WASI OR CMAKE_SYSTEM_NAME STREQUAL "WASI")
    target_include_directories(nativeapi PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/platform/wasi/compat>
    )
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_compile_definitions(nativeapi PUBLIC ${NATIVEAPI_LINUX_GTK_DEFINE})
    target_include_directories(nativeapi PUBLIC ${GTK_INCLUDE_DIRS})
endif ()

# Link required frameworks and libraries
if(ANDROID)
    target_link_libraries(nativeapi PUBLIC log android)
    # The emulator test hosts are shared objects (clipboard_android_test and
    # clipboard_android_writer). A static library linked into one has to be
    # position independent, which the NDK does not default to on x86_64.
    set_target_properties(nativeapi PROPERTIES POSITION_INDEPENDENT_CODE ON)
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_link_libraries(nativeapi PUBLIC "-framework UIKit" "-framework Foundation" "-framework CoreGraphics" "-framework CoreMedia" "-framework UserNotifications" "-framework AVFoundation" "-framework AudioToolbox" "-framework CoreAudio" "-weak_framework CoreHaptics" "-weak_framework CoreNFC")
    target_compile_definitions(nativeapi PRIVATE
      NATIVEAPI_APPLE_PERMISSION_CAMERA=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CAMERA}>
      NATIVEAPI_APPLE_PERMISSION_MICROPHONE=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_MICROPHONE}>
      NATIVEAPI_APPLE_PERMISSION_PHOTOS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_PHOTOS}>
      NATIVEAPI_APPLE_PERMISSION_LOCATION=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_LOCATION}>
      NATIVEAPI_APPLE_PERMISSION_BLUETOOTH=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_BLUETOOTH}>
      NATIVEAPI_APPLE_PERMISSION_CONTACTS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CONTACTS}>
      NATIVEAPI_APPLE_PERMISSION_CALENDAR=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CALENDAR}>
      NATIVEAPI_APPLE_PERMISSION_REMINDERS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_REMINDERS}>
      NATIVEAPI_APPLE_PERMISSION_SENSORS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_SENSORS}>
    )
    if(NATIVEAPI_APPLE_PERMISSION_CAMERA OR NATIVEAPI_APPLE_PERMISSION_MICROPHONE)
      target_link_libraries(nativeapi PUBLIC "-weak_framework AVFoundation")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_PHOTOS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework Photos")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_LOCATION)
      target_link_libraries(nativeapi PUBLIC "-weak_framework CoreLocation")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_BLUETOOTH)
      target_link_libraries(nativeapi PUBLIC "-weak_framework CoreBluetooth")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_CONTACTS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework Contacts")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_CALENDAR OR NATIVEAPI_APPLE_PERMISSION_REMINDERS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework EventKit")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_SENSORS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework CoreMotion")
    endif()
    if(NOT "NATIVEAPI_EXCLUDE_SPEECH_RECOGNIZER=1" IN_LIST NATIVEAPI_MODULE_DEFINES)
      target_link_libraries(nativeapi PUBLIC "-weak_framework Speech")
    endif()
    if(NOT "NATIVEAPI_EXCLUDE_MEDIA_PICKER=1" IN_LIST NATIVEAPI_MODULE_DEFINES)
      target_link_libraries(nativeapi PUBLIC "-weak_framework PhotosUI")
    endif()
    target_link_libraries(nativeapi PUBLIC "-framework UIKit" "-framework Foundation" "-framework CoreGraphics" "-framework MediaPlayer" "-framework ImageIO" "-framework Security" "-framework LocalAuthentication" "-framework UserNotifications" "-framework StoreKit" "-framework Network" "-framework CoreTelephony" "-framework Contacts" "-framework ContactsUI" "-framework AuthenticationServices"
      "-weak_framework UniformTypeIdentifiers")

    target_compile_options(nativeapi PRIVATE "-x" "objective-c++")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(nativeapi PUBLIC PkgConfig::GTK PkgConfig::X11 PkgConfig::XI pthread ${CMAKE_DL_LIBS})
    if(NATIVEAPI_LINUX_HAVE_CURL)
      target_compile_definitions(nativeapi PRIVATE NATIVEAPI_LINUX_HAVE_CURL=1)
      target_link_libraries(nativeapi PUBLIC PkgConfig::CURL)
    endif()
elseif(APPLE)
    target_link_libraries(nativeapi PUBLIC "-framework Cocoa" "-framework CoreServices" "-framework ImageIO" "-framework Security" "-framework StoreKit")
    target_link_libraries(nativeapi PUBLIC "-weak_framework ScreenCaptureKit" "-framework AVFoundation"
      "-framework CoreAudio" "-framework CoreMedia" "-framework CoreVideo" "-framework VideoToolbox"
      "-framework MediaPlayer" "-framework AudioToolbox")
    target_link_libraries(nativeapi PUBLIC "-framework QuartzCore")
    target_link_libraries(nativeapi PUBLIC "-framework Carbon")
    target_link_libraries(nativeapi PUBLIC "-framework IOKit")
    target_link_libraries(nativeapi PUBLIC "-framework LocalAuthentication" "-framework Contacts" "-framework ContactsUI")
    target_link_libraries(nativeapi PUBLIC "-weak_framework ServiceManagement"
      "-weak_framework UniformTypeIdentifiers" "-weak_framework Network" "-weak_framework AuthenticationServices")
    target_compile_definitions(nativeapi PRIVATE
      NATIVEAPI_APPLE_PERMISSION_CAMERA=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CAMERA}>
      NATIVEAPI_APPLE_PERMISSION_MICROPHONE=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_MICROPHONE}>
      NATIVEAPI_APPLE_PERMISSION_PHOTOS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_PHOTOS}>
      NATIVEAPI_APPLE_PERMISSION_LOCATION=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_LOCATION}>
      NATIVEAPI_APPLE_PERMISSION_BLUETOOTH=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_BLUETOOTH}>
      NATIVEAPI_APPLE_PERMISSION_CONTACTS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CONTACTS}>
      NATIVEAPI_APPLE_PERMISSION_CALENDAR=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_CALENDAR}>
      NATIVEAPI_APPLE_PERMISSION_REMINDERS=$<BOOL:${NATIVEAPI_APPLE_PERMISSION_REMINDERS}>
      NATIVEAPI_APPLE_PERMISSION_SENSORS=0
    )
    if(NATIVEAPI_APPLE_PERMISSION_PHOTOS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework Photos")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_LOCATION)
      target_link_libraries(nativeapi PUBLIC "-weak_framework CoreLocation")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_BLUETOOTH)
      target_link_libraries(nativeapi PUBLIC "-weak_framework CoreBluetooth")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_CONTACTS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework Contacts")
    endif()
    if(NATIVEAPI_APPLE_PERMISSION_CALENDAR OR NATIVEAPI_APPLE_PERMISSION_REMINDERS)
      target_link_libraries(nativeapi PUBLIC "-weak_framework EventKit")
    endif()
    target_compile_options(nativeapi PRIVATE "-x" "objective-c++")
elseif(CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    # Full Preferences enumeration/flush requires API 23; display queries use
    # API 14+, and clipboard/ArkTS dispatch use the public NDK/N-API services.
    target_link_libraries(nativeapi PUBLIC hilog_ndk.z deviceinfo_ndk.z
      native_display_manager native_window_manager ohpreferences pasteboard udmf ace_napi.z uv dl
      image_source image_packer pixelmap image_common asset_ndk.z huks_ndk.z ohfileuri ace_ndk.z ohinput ohaudio
      net_connection ohvibrator.z ohsensor)

    set_target_properties(nativeapi PROPERTIES POSITION_INDEPENDENT_CODE ON)
elseif(WIN32)
    target_link_libraries(nativeapi PUBLIC user32 shell32 shlwapi ole32 uuid comctl32 dwmapi gdiplus crypt32 advapi32 version ws2_32 winhttp)
    target_link_libraries(nativeapi PUBLIC d3d11 dxgi windowsapp runtimeobject mfplat mfreadwrite mfuuid windowscodecs)
endif ()
