// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#include "file_manager_c.h"

#include <cstdio>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "string_utils_c.h"
#include "user_data.h"
#include "../foundation/handle_table.h"
#include "../file_manager.h"

bool native_file_manager_is_supported(void) {
  try {
    return nativeapi::FileManager::GetInstance().IsSupported();
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_file_manager_is_supported");
    return false;
  }
}

bool native_file_manager_reveal(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().Reveal(std::string(path ? path : ""));
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_file_manager_reveal");
    return false;
  }
}

bool native_file_manager_open_path(const char* path) {
  try {
    return nativeapi::FileManager::GetInstance().OpenPath(std::string(path ? path : ""));
  } catch (...) {
    fprintf(stderr, "[nativeapi] %s: unexpected exception\n", "native_file_manager_open_path");
    return false;
  }
}

