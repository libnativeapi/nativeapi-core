#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace nativeapi::detail {

inline std::string DetectImageFormatFromBytes(const uint8_t* data, size_t size) {
  if (!data || size < 4) {
    return "Unknown";
  }
  if (size >= 8 && data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47 &&
      data[4] == 0x0D && data[5] == 0x0A && data[6] == 0x1A && data[7] == 0x0A) {
    return "PNG";
  }
  if (data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
    return "JPEG";
  }
  if (size >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
    return "WEBP";
  }
  if (size >= 6 &&
      (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0)) {
    return "GIF";
  }
  if (data[0] == 'B' && data[1] == 'M') {
    return "BMP";
  }
  if ((data[0] == 'I' && data[1] == 'I' && data[2] == 0x2A && data[3] == 0x00) ||
      (data[0] == 'M' && data[1] == 'M' && data[2] == 0x00 && data[3] == 0x2A)) {
    return "TIFF";
  }
  if (data[0] == 0x00 && data[1] == 0x00 && data[2] == 0x01 && data[3] == 0x00) {
    return "ICO";
  }
  if (size >= 12 && std::memcmp(data + 4, "ftyp", 4) == 0 &&
      (std::memcmp(data + 8, "heic", 4) == 0 || std::memcmp(data + 8, "heix", 4) == 0 ||
       std::memcmp(data + 8, "mif1", 4) == 0)) {
    return "HEIC";
  }
  return "Unknown";
}

inline void ComputeScaledDimensions(int src_w,
                                    int src_h,
                                    int max_dim,
                                    int& out_w,
                                    int& out_h) {
  if (src_w <= 0 || src_h <= 0) {
    out_w = 0;
    out_h = 0;
    return;
  }
  if (max_dim <= 0 || (src_w <= max_dim && src_h <= max_dim)) {
    out_w = src_w;
    out_h = src_h;
    return;
  }
  const double scale =
      static_cast<double>(max_dim) / static_cast<double>((std::max)(src_w, src_h));
  out_w = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(src_w) * scale)));
  out_h = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(src_h) * scale)));
}

inline uint16_t ReadU16(const uint8_t* p, bool little_endian) {
  return little_endian
             ? static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8))
             : static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t ReadU32(const uint8_t* p, bool little_endian) {
  if (little_endian) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
  }
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline int ReadTiffOrientation(const uint8_t* tiff, size_t len) {
  if (!tiff || len < 8) return 1;
  bool le = false;
  if (tiff[0] == 'I' && tiff[1] == 'I') {
    le = true;
  } else if (tiff[0] == 'M' && tiff[1] == 'M') {
    le = false;
  } else {
    return 1;
  }
  if (ReadU16(tiff + 2, le) != 0x002A) return 1;
  const uint32_t ifd_offset = ReadU32(tiff + 4, le);
  if (ifd_offset > len || len - ifd_offset < 2) return 1;
  const uint16_t count = ReadU16(tiff + ifd_offset, le);
  size_t pos = static_cast<size_t>(ifd_offset) + 2;
  for (uint16_t i = 0; i < count; ++i, pos += 12) {
    if (pos + 12 > len) break;
    const uint16_t tag = ReadU16(tiff + pos, le);
    if (tag == 0x0112) {
      const uint16_t type = ReadU16(tiff + pos + 2, le);
      const uint32_t num = ReadU32(tiff + pos + 4, le);
      if (type == 3 && num >= 1) {
        const uint16_t val = ReadU16(tiff + pos + 8, le);
        if (val >= 1 && val <= 8) return static_cast<int>(val);
      }
      return 1;
    }
  }
  return 1;
}

// Reads the EXIF orientation tag (1..8) from JPEG or TIFF bytes; defaults to 1.
inline int ReadExifOrientation(const uint8_t* data, size_t size) {
  if (!data || size < 12) return 1;
  if ((data[0] == 'I' && data[1] == 'I') || (data[0] == 'M' && data[1] == 'M')) {
    return ReadTiffOrientation(data, size);
  }
  if (data[0] != 0xFF || data[1] != 0xD8) return 1;
  size_t pos = 2;
  while (pos + 4 <= size) {
    if (data[pos] != 0xFF) break;
    while (pos < size && data[pos] == 0xFF) ++pos;
    if (pos >= size) break;
    const uint8_t marker = data[pos++];
    if (marker == 0xD9 || marker == 0xDA) break;  // EOI / SOS
    if (marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7)) continue;
    if (pos + 2 > size) break;
    const uint16_t seg_len = ReadU16(data + pos, false);
    if (seg_len < 2 || pos + seg_len > size) break;
    if (marker == 0xE1 && seg_len >= 8 && std::memcmp(data + pos + 2, "Exif\0\0", 6) == 0) {
      return ReadTiffOrientation(data + pos + 8, static_cast<size_t>(seg_len) - 8);
    }
    pos += seg_len;
  }
  return 1;
}

inline std::vector<uint8_t> DownsampleRgbaBilinear(const uint8_t* src,
                                                   int src_w,
                                                   int src_h,
                                                   int dst_w,
                                                   int dst_h) {
  if (!src || src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0) {
    return {};
  }
  if (src_w == dst_w && src_h == dst_h) {
    const size_t total = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 4;
    return std::vector<uint8_t>(src, src + total);
  }
  std::vector<uint8_t> dst(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4);
  const double scale_x = static_cast<double>(src_w) / static_cast<double>(dst_w);
  const double scale_y = static_cast<double>(src_h) / static_cast<double>(dst_h);
  for (int y = 0; y < dst_h; ++y) {
    const double sy = (static_cast<double>(y) + 0.5) * scale_y - 0.5;
    const int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, src_h - 1);
    const int y1 = (std::min)(y0 + 1, src_h - 1);
    const double wy = std::clamp(sy - static_cast<double>(y0), 0.0, 1.0);
    for (int x = 0; x < dst_w; ++x) {
      const double sx = (static_cast<double>(x) + 0.5) * scale_x - 0.5;
      const int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, src_w - 1);
      const int x1 = (std::min)(x0 + 1, src_w - 1);
      const double wx = std::clamp(sx - static_cast<double>(x0), 0.0, 1.0);

      const uint8_t* p00 = src + (static_cast<size_t>(y0) * src_w + x0) * 4;
      const uint8_t* p10 = src + (static_cast<size_t>(y0) * src_w + x1) * 4;
      const uint8_t* p01 = src + (static_cast<size_t>(y1) * src_w + x0) * 4;
      const uint8_t* p11 = src + (static_cast<size_t>(y1) * src_w + x1) * 4;
      uint8_t* out = dst.data() + (static_cast<size_t>(y) * dst_w + x) * 4;
      for (int c = 0; c < 4; ++c) {
        const double top = p00[c] * (1.0 - wx) + p10[c] * wx;
        const double bot = p01[c] * (1.0 - wx) + p11[c] * wx;
        const double val = top * (1.0 - wy) + bot * wy;
        out[c] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(val)), 0, 255));
      }
    }
  }
  return dst;
}

}  // namespace nativeapi::detail
