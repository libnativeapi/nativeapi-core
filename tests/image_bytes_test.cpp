#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/capi/image_c.h"
#include "../src/image.h"
#include "../src/image_utils.h"

namespace {

uint32_t Crc32(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1u) ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
    }
  }
  return crc ^ 0xFFFFFFFFu;
}

uint32_t Adler32(const uint8_t* data, size_t len) {
  uint32_t a = 1;
  uint32_t b = 0;
  for (size_t i = 0; i < len; ++i) {
    a = (a + data[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  return (b << 16) | a;
}

void AppendBE32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void AppendPngChunk(std::vector<uint8_t>& out,
                    const char type[4],
                    const std::vector<uint8_t>& payload) {
  AppendBE32(out, static_cast<uint32_t>(payload.size()));
  size_t crc_start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), payload.begin(), payload.end());
  uint32_t crc = Crc32(out.data() + crc_start, out.size() - crc_start);
  AppendBE32(out, crc);
}

// Encodes an RGBA8888 image as a valid uncompressed-zlib PNG.
std::vector<uint8_t> EncodeTestPng(int width,
                                   int height,
                                   const std::vector<uint8_t>& rgba) {
  std::vector<uint8_t> png = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

  std::vector<uint8_t> ihdr;
  AppendBE32(ihdr, static_cast<uint32_t>(width));
  AppendBE32(ihdr, static_cast<uint32_t>(height));
  ihdr.push_back(8);  // bit depth
  ihdr.push_back(6);  // RGBA
  ihdr.push_back(0);  // compression
  ihdr.push_back(0);  // filter
  ihdr.push_back(0);  // interlace
  AppendPngChunk(png, "IHDR", ihdr);

  // Raw scanlines: 1 filter byte (0) + width * 4 bytes per row.
  std::vector<uint8_t> raw;
  raw.reserve(static_cast<size_t>(height) * (1 + static_cast<size_t>(width) * 4));
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    const uint8_t* row = rgba.data() + static_cast<size_t>(y) * width * 4;
    raw.insert(raw.end(), row, row + static_cast<size_t>(width) * 4);
  }

  // Zlib stream with stored (uncompressed) deflate blocks.
  std::vector<uint8_t> zlib;
  zlib.push_back(0x78);
  zlib.push_back(0x01);
  size_t offset = 0;
  while (offset < raw.size()) {
    size_t chunk = std::min<size_t>(65535, raw.size() - offset);
    bool is_final = (offset + chunk) >= raw.size();
    zlib.push_back(is_final ? 0x01 : 0x00);
    uint16_t len = static_cast<uint16_t>(chunk);
    uint16_t nlen = static_cast<uint16_t>(~len);
    zlib.push_back(static_cast<uint8_t>(len & 0xFF));
    zlib.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
    zlib.push_back(static_cast<uint8_t>(nlen & 0xFF));
    zlib.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
    zlib.insert(zlib.end(), raw.begin() + offset, raw.begin() + offset + chunk);
    offset += chunk;
  }
  AppendBE32(zlib, Adler32(raw.data(), raw.size()));
  AppendPngChunk(png, "IDAT", zlib);
  AppendPngChunk(png, "IEND", {});
  return png;
}

std::vector<uint8_t> MakeSyntheticExifJpeg(bool little_endian, uint16_t orientation) {
  std::vector<uint8_t> tiff;
  if (little_endian) {
    tiff = {'I', 'I', 0x2A, 0x00, 0x08, 0x00, 0x00, 0x00};
    // 1 IFD entry
    tiff.push_back(0x01);
    tiff.push_back(0x00);
    // Tag 0x0112 (Orientation), type SHORT (3), count 1, value = orientation
    tiff.push_back(0x12);
    tiff.push_back(0x01);
    tiff.push_back(0x03);
    tiff.push_back(0x00);
    tiff.push_back(0x01);
    tiff.push_back(0x00);
    tiff.push_back(0x00);
    tiff.push_back(0x00);
    tiff.push_back(static_cast<uint8_t>(orientation & 0xFF));
    tiff.push_back(static_cast<uint8_t>((orientation >> 8) & 0xFF));
    tiff.push_back(0x00);
    tiff.push_back(0x00);
  } else {
    tiff = {'M', 'M', 0x00, 0x2A, 0x00, 0x00, 0x00, 0x08};
    // 1 IFD entry
    tiff.push_back(0x00);
    tiff.push_back(0x01);
    // Tag 0x0112, type SHORT (3), count 1, value = orientation
    tiff.push_back(0x01);
    tiff.push_back(0x12);
    tiff.push_back(0x00);
    tiff.push_back(0x03);
    tiff.push_back(0x00);
    tiff.push_back(0x00);
    tiff.push_back(0x00);
    tiff.push_back(0x01);
    tiff.push_back(static_cast<uint8_t>((orientation >> 8) & 0xFF));
    tiff.push_back(static_cast<uint8_t>(orientation & 0xFF));
    tiff.push_back(0x00);
    tiff.push_back(0x00);
  }

  std::vector<uint8_t> jpeg = {0xFF, 0xD8, 0xFF, 0xE1};
  uint16_t seg_len = static_cast<uint16_t>(2 + 6 + tiff.size());
  jpeg.push_back(static_cast<uint8_t>((seg_len >> 8) & 0xFF));
  jpeg.push_back(static_cast<uint8_t>(seg_len & 0xFF));
  const uint8_t exif_hdr[6] = {'E', 'x', 'i', 'f', 0x00, 0x00};
  jpeg.insert(jpeg.end(), exif_hdr, exif_hdr + 6);
  jpeg.insert(jpeg.end(), tiff.begin(), tiff.end());
  jpeg.push_back(0xFF);
  jpeg.push_back(0xD9);
  return jpeg;
}

void TestImageUtils() {
  using namespace nativeapi::detail;

  std::vector<uint8_t> png_sig = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
  assert(DetectImageFormatFromBytes(png_sig.data(), png_sig.size()) == "PNG");

  std::vector<uint8_t> jpg_sig = {0xFF, 0xD8, 0xFF, 0xE0};
  assert(DetectImageFormatFromBytes(jpg_sig.data(), jpg_sig.size()) == "JPEG");

  std::vector<uint8_t> webp_sig = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
  assert(DetectImageFormatFromBytes(webp_sig.data(), webp_sig.size()) == "WEBP");

  assert(DetectImageFormatFromBytes(nullptr, 0) == "Unknown");

  int w = 0, h = 0;
  ComputeScaledDimensions(400, 200, 100, w, h);
  assert(w == 100 && h == 50);

  ComputeScaledDimensions(200, 400, 100, w, h);
  assert(w == 50 && h == 100);

  ComputeScaledDimensions(40, 20, 100, w, h);
  assert(w == 40 && h == 20);

  ComputeScaledDimensions(40, 20, 0, w, h);
  assert(w == 40 && h == 20);

  auto exif6 = MakeSyntheticExifJpeg(true, 6);
  auto exif8 = MakeSyntheticExifJpeg(false, 8);
  assert(ReadExifOrientation(exif6.data(), exif6.size()) == 6);
  assert(ReadExifOrientation(exif8.data(), exif8.size()) == 8);
  assert(ReadExifOrientation(png_sig.data(), png_sig.size()) == 1);

  std::vector<uint8_t> src(4 * 4 * 4, 200);
  auto dst = DownsampleRgbaBilinear(src.data(), 4, 4, 2, 2);
  assert(dst.size() == 2 * 2 * 4);
  assert(dst[0] == 200 && dst[3] == 200);
}

void TestImageBytesRoundTrip() {
  using nativeapi::Image;

  assert(Image::FromBytes({}) == nullptr);
  assert(Image::FromBytes({1, 2, 3, 4}) == nullptr);

  const int kW = 40;
  const int kH = 20;
  std::vector<uint8_t> rgba(static_cast<size_t>(kW) * kH * 4, 0);
  for (int y = 0; y < kH; ++y) {
    for (int x = 0; x < kW; ++x) {
      size_t idx = (static_cast<size_t>(y) * kW + x) * 4;
      if (x < kW / 2) {
        rgba[idx + 0] = 240;
        rgba[idx + 1] = 20;
        rgba[idx + 2] = 30;
        rgba[idx + 3] = 255;
      } else {
        rgba[idx + 0] = 10;
        rgba[idx + 1] = 80;
        rgba[idx + 2] = 220;
        rgba[idx + 3] = 255;
      }
    }
  }

  std::vector<uint8_t> png = EncodeTestPng(kW, kH, rgba);
  auto image = Image::FromBytes(png);
  assert(image != nullptr);
  assert(image->GetFormat() == "PNG");
  auto size = image->GetSize();
  assert(std::abs(size.width - kW) < 0.5);
  assert(std::abs(size.height - kH) < 0.5);

  auto encoded = image->ToPngData();
  assert(encoded.size() > 8);
  assert(encoded[0] == 0x89 && encoded[1] == 0x50 && encoded[2] == 0x4E &&
         encoded[3] == 0x47);

  auto roundtripped = Image::FromBytes(encoded);
  assert(roundtripped != nullptr);
  assert(std::abs(roundtripped->GetSize().width - kW) < 0.5);
  assert(std::abs(roundtripped->GetSize().height - kH) < 0.5);

  assert(image->MakeThumbnail(0) == nullptr);
  assert(image->MakeThumbnail(-10) == nullptr);

  auto thumb = image->MakeThumbnail(20);
  assert(thumb != nullptr);
  auto thumb_size = thumb->GetSize();
  assert(std::abs(thumb_size.width - 20.0) < 0.5);
  assert(std::abs(thumb_size.height - 10.0) < 0.5);

  // Must not upscale.
  auto no_upscale = image->MakeThumbnail(100);
  assert(no_upscale != nullptr);
  assert(std::abs(no_upscale->GetSize().width - kW) < 0.5);
  assert(std::abs(no_upscale->GetSize().height - kH) < 0.5);

  auto decoded = image->DecodeOrientedRGBA(0);
  assert(decoded.width == kW);
  assert(decoded.height == kH);
  assert(decoded.pixels.size() == static_cast<size_t>(kW) * kH * 4);
  // Check left (reddish) and right (bluish) pixels.
  size_t left_idx = (static_cast<size_t>(10) * kW + 5) * 4;
  size_t right_idx = (static_cast<size_t>(10) * kW + 35) * 4;
  assert(decoded.pixels[left_idx + 0] > 200);
  assert(decoded.pixels[left_idx + 2] < 60);
  assert(decoded.pixels[left_idx + 3] == 255);
  assert(decoded.pixels[right_idx + 0] < 50);
  assert(decoded.pixels[right_idx + 2] > 180);
  assert(decoded.pixels[right_idx + 3] == 255);

  auto decoded_small = image->DecodeOrientedRGBA(20);
  assert(decoded_small.width == 20);
  assert(decoded_small.height == 10);
  assert(decoded_small.pixels.size() == 20u * 10u * 4u);

  // Exercise C ABI wrappers directly.
  native_bytes_view_t view = {png.data(), png.size()};
  native_image_t handle = native_image_from_bytes(view);
  assert(handle != NATIVE_INVALID_IMAGE);
  native_bytes_t c_png = native_image_to_png_data(handle);
  assert(c_png.data != nullptr && c_png.length > 8);
  free_native_bytes(c_png);
  native_image_t c_thumb = native_image_make_thumbnail(handle, 16);
  assert(c_thumb != NATIVE_INVALID_IMAGE);
  native_size_t c_thumb_size = native_image_get_size(c_thumb);
  assert(std::abs(c_thumb_size.width - 16.0) < 0.5);
  assert(std::abs(c_thumb_size.height - 8.0) < 0.5);
  native_image_free(c_thumb);
  native_image_rgba_buffer_t c_rgba = native_image_decode_oriented_rgba(handle, 20);
  assert(c_rgba.width == 20 && c_rgba.height == 10);
  assert(c_rgba.pixels.length == 20u * 10u * 4u);
  native_image_rgba_buffer_free(&c_rgba);
  native_image_free(handle);
}

}  // namespace

int main() {
  TestImageUtils();
#if !defined(__wasi__)
  TestImageBytesRoundTrip();
#endif
  std::cout << "image_bytes_test passed" << std::endl;
  return 0;
}
