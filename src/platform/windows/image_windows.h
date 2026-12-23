#pragma once

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../../image.h"

namespace nativeapi {

HICON ImageToHICON(const Image* image, int width, int height);
HICON ImageToTemplateHICON(const Image* image, int width, int height, COLORREF foreground);

namespace detail {

// Creates an Image directly from top-down 32-bit BGRA pixels (e.g. WGC capture
// frames) without PNG or Base64 encoding/decoding round-trips.
std::shared_ptr<Image> CreateImageFromBgraPixels(const uint8_t* bgra,
                                                 int width,
                                                 int height,
                                                 int stride = 0,
                                                 const std::string& format = "PNG");

// Creates an Image directly from encoded image bytes in memory (PNG, BMP, etc.)
// without Base64 encoding/decoding round-trips.
std::shared_ptr<Image> CreateImageFromEncodedBytes(const uint8_t* bytes,
                                                   size_t size,
                                                   const std::string& format = "PNG");

// Encodes an Image's native GDI+ bitmap directly to PNG bytes in memory without
// Base64 encoding/decoding round-trips.
bool EncodeImageToPngBytes(const Image& image, std::vector<uint8_t>& out);

}  // namespace detail
}  // namespace nativeapi
