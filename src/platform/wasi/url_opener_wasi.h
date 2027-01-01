#pragma once

// Private, single-threaded URL-opener host bridge for WASI browser reactors.
// Plain WASI commands never link url_opener_web_wasi.cpp and report unsupported.
#include <cstddef>

namespace nativeapi::wasi {

struct UrlOpenerHost {
  bool (*open)(const char* url, size_t length) = nullptr;
};

UrlOpenerHost& GetUrlOpenerHost();
bool AttachUrlOpenerHost(bool (*open)(const char* url, size_t length));
void DetachUrlOpenerHost();

}  // namespace nativeapi::wasi
