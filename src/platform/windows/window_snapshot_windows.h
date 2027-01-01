#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace nativeapi::detail {

// Captures the live client area of |hwnd| into a top-down 32-bit BGRA buffer
// using PrintWindow(PW_CLIENTONLY | PW_RENDERFULLCONTENT) without capturing
// overlapping external windows or requiring WGC authorization.
//
// When |force_opaque| is true, every pixel's alpha channel is set to 255.
// Otherwise, if all captured alpha bytes are 0 (the common Win32 GDI result
// when painting into a 32-bit DIB), alpha is normalized to 255 so opaque
// content is not treated as fully transparent.
inline bool CaptureWin32ClientAreaBgra(HWND hwnd,
                                       int& out_width,
                                       int& out_height,
                                       std::vector<uint8_t>& out_bgra,
                                       bool force_opaque = false) {
  out_width = 0;
  out_height = 0;
  out_bgra.clear();

  if (!hwnd || !::IsWindow(hwnd) || ::IsIconic(hwnd)) {
    return false;
  }

  RECT client_rect{};
  if (!::GetClientRect(hwnd, &client_rect)) {
    return false;
  }
  const int width = client_rect.right - client_rect.left;
  const int height = client_rect.bottom - client_rect.top;
  if (width <= 0 || height <= 0) {
    return false;
  }

  HDC screen_dc = ::GetDC(nullptr);
  HDC mem_dc = screen_dc ? ::CreateCompatibleDC(screen_dc) : nullptr;
  if (!screen_dc || !mem_dc) {
    if (mem_dc) ::DeleteDC(mem_dc);
    if (screen_dc) ::ReleaseDC(nullptr, screen_dc);
    return false;
  }

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* dib_bits = nullptr;
  HBITMAP dib = ::CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
  if (!dib || !dib_bits) {
    if (dib) ::DeleteObject(dib);
    ::DeleteDC(mem_dc);
    ::ReleaseDC(nullptr, screen_dc);
    return false;
  }

  const size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
  HGDIOBJ old_obj = ::SelectObject(mem_dc, dib);
  std::memset(dib_bits, 0, byte_count);

  // PW_CLIENTONLY | PW_RENDERFULLCONTENT renders the window's composed DWM
  // client surface (including child HWNDs, layered views, and XAML Islands)
  // without external window occlusion.
  constexpr UINT kPwRenderFullContent = 0x00000002;
  BOOL printed = ::PrintWindow(hwnd, mem_dc, PW_CLIENTONLY | kPwRenderFullContent);
  if (!printed) {
    printed = ::PrintWindow(hwnd, mem_dc, PW_CLIENTONLY);
  }
  ::GdiFlush();

  bool ok = false;
  if (printed && ::IsWindow(hwnd)) {
    out_bgra.resize(byte_count);
    std::memcpy(out_bgra.data(), dib_bits, byte_count);

    const size_t pixel_count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (force_opaque) {
      for (size_t i = 0; i < pixel_count; ++i) {
        out_bgra[i * 4 + 3] = 255;
      }
    } else {
      bool has_alpha = false;
      for (size_t i = 0; i < pixel_count; ++i) {
        if (out_bgra[i * 4 + 3] != 0) {
          has_alpha = true;
          break;
        }
      }
      if (!has_alpha) {
        for (size_t i = 0; i < pixel_count; ++i) {
          out_bgra[i * 4 + 3] = 255;
        }
      }
    }

    out_width = width;
    out_height = height;
    ok = true;
  }

  ::SelectObject(mem_dc, old_obj);
  ::DeleteObject(dib);
  ::DeleteDC(mem_dc);
  ::ReleaseDC(nullptr, screen_dc);
  return ok;
}

}  // namespace nativeapi::detail
