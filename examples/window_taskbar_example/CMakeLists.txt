cmake_minimum_required(VERSION 3.16)
project(window_taskbar_example)

set(CMAKE_CXX_STANDARD 17)

include_directories(${CMAKE_SOURCE_DIR}/../../include)

add_executable(window_taskbar_example main.cpp)
target_link_libraries(window_taskbar_example nativeapi)

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
elseif(APPLE)
  find_library(COCOA_LIBRARY Cocoa)
  target_link_libraries(window_taskbar_example ${COCOA_LIBRARY})
elseif(WIN32)
  target_link_libraries(window_taskbar_example user32 kernel32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GTK3 REQUIRED gtk+-3.0)
  target_include_directories(window_taskbar_example PRIVATE ${GTK3_INCLUDE_DIRS})
  target_link_libraries(window_taskbar_example ${GTK3_LIBRARIES})
elseif(ANDROID)
  target_link_libraries(window_taskbar_example log android)
endif()
