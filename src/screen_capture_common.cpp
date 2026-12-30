#include "screen_capture_backend.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <limits>
#include <random>

#include "foundation/log.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace nativeapi::detail {
namespace {
constexpr int kMaxDimension = 32768;
std::string PathToUtf8(const std::filesystem::path& path) {
  auto utf8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}
bool FrameValid(const CaptureFrame& frame) {
  return frame.width > 0 && frame.height > 0 && frame.width <= kMaxDimension &&
      frame.height <= kMaxDimension &&
      frame.pixels.size() == size_t(frame.width) * size_t(frame.height) * 4;
}
bool ValidUtf8(const std::string& s) {
  size_t i = 0;
  while (i < s.size()) {
    uint32_t c = static_cast<uint8_t>(s[i++]);
    if (!c) return false;
    if (c < 0x80) continue;
    int count;
    uint32_t minimum;
    if (c >= 0xc2 && c <= 0xdf) { count = 1; c &= 0x1f; minimum = 0x80; }
    else if (c >= 0xe0 && c <= 0xef) { count = 2; c &= 0x0f; minimum = 0x800; }
    else if (c >= 0xf0 && c <= 0xf4) { count = 3; c &= 7; minimum = 0x10000; }
    else return false;
    while (count--) {
      if (i == s.size()) return false;
      uint8_t next = static_cast<uint8_t>(s[i++]);
      if ((next & 0xc0) != 0x80) return false;
      c = (c << 6) | (next & 0x3f);
    }
    if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return false;
  }
  return true;
}
}  // namespace

bool ValidCaptureOptions(const ScreenCaptureOptions& options) {
  if (!options.crop_enabled) return true;
  auto r = options.crop;
  for (double n : {r.x, r.y, r.width, r.height})
    if (!std::isfinite(n) || std::floor(n) != n || n < 0 || n > kMaxDimension) return false;
  return r.width > 0 && r.height > 0;
}
bool ValidRecordingOptions(const ScreenRecordingOptions& options) {
  return ValidCaptureOptions(options.capture) && std::isfinite(options.frame_rate) &&
      options.frame_rate >= 0.1 && options.frame_rate <= 240.0 &&
      options.video_bitrate <= std::numeric_limits<uint32_t>::max();
}
bool ValidRecordingPath(const std::string& path) {
  if (path.empty() || !ValidUtf8(path)) return false;
  try {
    auto p = std::filesystem::u8path(path);
    if (!p.is_absolute()) return false;
    auto extension = PathToUtf8(p.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return extension == ".mp4";
  } catch (...) { return false; }
}
bool CropCaptureFrame(const CaptureFrame& input, const ScreenCaptureOptions& options,
                      CaptureFrame& output) {
  if (!FrameValid(input) || !ValidCaptureOptions(options)) return false;
  Rectangle r = options.crop_enabled ? options.crop :
      Rectangle{0, 0, double(input.width), double(input.height)};
  if (r.x + r.width > input.width || r.y + r.height > input.height) return false;
  output.width = int(r.width);
  output.height = int(r.height);
  output.time = input.time;
  const size_t total_bytes = size_t(output.width) * size_t(output.height) * 4;
  output.pixels.resize(total_bytes);
  // Fast path: full-frame copy when uncropped or crop covers entire input.
  if (int(r.x) == 0 && int(r.y) == 0 && output.width == input.width &&
      output.height == input.height) {
    if (output.pixels.data() != input.pixels.data()) {
      std::memcpy(output.pixels.data(), input.pixels.data(), total_bytes);
    }
    return true;
  }
  const size_t row_bytes = size_t(output.width) * 4;
  for (int y = 0; y < output.height; ++y)
    std::memcpy(output.pixels.data() + size_t(y) * row_bytes,
        input.pixels.data() + (size_t(y + int(r.y)) * input.width + int(r.x)) * 4,
        row_bytes);
  return true;
}
bool FitCaptureFrame(const CaptureFrame& input, int width, int height, CaptureFrame& output) {
  if (!FrameValid(input) || width <= 0 || height <= 0 ||
      width > kMaxDimension || height > kMaxDimension) return false;
  output.width = width;
  output.height = height;
  output.time = input.time;
  const size_t total_bytes = size_t(width) * size_t(height) * 4;

  // Fast path 1: exact 1:1 dimensions — copy pixels directly with opaque alpha.
  if (width == input.width && height == input.height) {
    output.pixels.resize(total_bytes);
    const uint8_t* src = input.pixels.data();
    uint8_t* dst = output.pixels.data();
    if (dst == src) {
      for (size_t i = 3; i < total_bytes; i += 4) dst[i] = 255;
    } else {
      for (size_t i = 0; i < total_bytes; i += 4) {
        dst[i + 0] = src[i + 0];
        dst[i + 1] = src[i + 1];
        dst[i + 2] = src[i + 2];
        dst[i + 3] = 255;
      }
    }
    return true;
  }

  // Fast path 2: first-frame odd-dimension 1px padding (scale == 1.0) without resampling.
  const bool pad_only = (width - input.width <= 1 && width >= input.width &&
                         height - input.height <= 1 && height >= input.height);
  if (pad_only) {
    output.pixels.resize(total_bytes);
    const int left = (width - input.width) / 2;
    const int top = (height - input.height) / 2;
    const size_t src_row_bytes = size_t(input.width) * 4;
    const size_t dst_row_bytes = size_t(width) * 4;
    auto fill_black = [](uint8_t* ptr, size_t byte_count) {
      std::memset(ptr, 0, byte_count);
      for (size_t i = 3; i < byte_count; i += 4) ptr[i] = 255;
    };
    if (top > 0) {
      fill_black(output.pixels.data(), size_t(top) * dst_row_bytes);
    }
    for (int y = 0; y < input.height; ++y) {
      const uint8_t* src_row = input.pixels.data() + size_t(y) * src_row_bytes;
      uint8_t* dst_row = output.pixels.data() + size_t(y + top) * dst_row_bytes;
      if (left > 0) {
        fill_black(dst_row, size_t(left) * 4);
      }
      uint8_t* dst_inner = dst_row + size_t(left) * 4;
      for (size_t i = 0; i < src_row_bytes; i += 4) {
        dst_inner[i + 0] = src_row[i + 0];
        dst_inner[i + 1] = src_row[i + 1];
        dst_inner[i + 2] = src_row[i + 2];
        dst_inner[i + 3] = 255;
      }
      const int right_start = left + input.width;
      if (right_start < width) {
        fill_black(dst_row + size_t(right_start) * 4, size_t(width - right_start) * 4);
      }
    }
    for (int y = top + input.height; y < height; ++y) {
      fill_black(output.pixels.data() + size_t(y) * dst_row_bytes, dst_row_bytes);
    }
    return true;
  }

  output.pixels.assign(total_bytes, 0);
  for (size_t i = 3; i < total_bytes; i += 4) output.pixels[i] = 255;
  const double scale = std::min(double(width) / input.width, double(height) / input.height);
  const int w = std::max(1, int(std::floor(input.width * scale)));
  const int h = std::max(1, int(std::floor(input.height * scale)));
  const int left = (width - w) / 2, top = (height - h) / 2;
  struct SampleX {
    int x0;
    int x1;
    double wx;
  };
  std::vector<SampleX> xs(static_cast<size_t>(w));
  for (int x = 0; x < w; ++x) {
    const double sx = std::clamp((x + 0.5) / scale - 0.5, 0.0, double(input.width - 1));
    const int x0 = int(sx);
    xs[size_t(x)] = {x0 * 4, std::min(x0 + 1, input.width - 1) * 4, sx - x0};
  }
  const size_t in_stride = size_t(input.width) * 4;
  const size_t out_stride = size_t(width) * 4;
  for (int y = 0; y < h; ++y) {
    const double sy = std::clamp((y + 0.5) / scale - 0.5, 0.0, double(input.height - 1));
    const int y0 = int(sy);
    const int y1 = std::min(y0 + 1, input.height - 1);
    const double wy = sy - y0;
    const double wy0 = 1.0 - wy;
    const uint8_t* row0 = input.pixels.data() + size_t(y0) * in_stride;
    const uint8_t* row1 = input.pixels.data() + size_t(y1) * in_stride;
    uint8_t* dst_row = output.pixels.data() + size_t(y + top) * out_stride + size_t(left) * 4;
    for (int x = 0; x < w; ++x) {
      const SampleX& s = xs[size_t(x)];
      const double wx = s.wx;
      const double wx0 = 1.0 - wx;
      const uint8_t* p00 = row0 + s.x0;
      const uint8_t* p10 = row0 + s.x1;
      const uint8_t* p01 = row1 + s.x0;
      const uint8_t* p11 = row1 + s.x1;
      uint8_t* dst = dst_row + size_t(x) * 4;
      for (int c = 0; c < 3; ++c) {
        const double a = p00[c] * wx0 + p10[c] * wx;
        const double b = p01[c] * wx0 + p11[c] * wx;
        dst[c] = static_cast<uint8_t>(a * wy0 + b * wy + 0.5);
      }
    }
  }
  return true;
}

ViewCaptureStatus ValidateViewCaptureOptions(const ViewCaptureOptions& options,
                                             ViewCaptureMethod resolved_method,
                                             std::string& error) {
  if (options.method != ViewCaptureMethod::Auto &&
      options.method != ViewCaptureMethod::DirectSnapshot &&
      options.method != ViewCaptureMethod::WindowCrop) {
    error = "Unknown view capture method";
    return ViewCaptureStatus::Unsupported;
  }
  if (resolved_method != ViewCaptureMethod::DirectSnapshot &&
      resolved_method != ViewCaptureMethod::WindowCrop) {
    error = "Unsupported resolved view capture method";
    return ViewCaptureStatus::Unsupported;
  }
  if (resolved_method == ViewCaptureMethod::DirectSnapshot) {
    if (options.include_cursor) {
      error = "DirectSnapshot cannot include the hardware cursor";
      return ViewCaptureStatus::Unsupported;
    }
    if (options.window_source) {
      error = "window_source is only supported with ViewCaptureMethod::WindowCrop";
      return ViewCaptureStatus::Unsupported;
    }
  } else if (resolved_method == ViewCaptureMethod::WindowCrop) {
    if (!options.clip_to_ancestors) {
      error = "WindowCrop cannot disable ancestor or window clipping";
      return ViewCaptureStatus::Unsupported;
    }
  }
  if (options.region_enabled) {
    const Rectangle& r = options.region;
    if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.width) ||
        !std::isfinite(r.height)) {
      error = "View capture region contains non-finite values";
      return ViewCaptureStatus::InvalidRegion;
    }
    if (r.x < 0.0 || r.y < 0.0 || r.width <= 0.0 || r.height <= 0.0) {
      error = "View capture region must have non-negative origin and positive size";
      return ViewCaptureStatus::InvalidRegion;
    }
  }
  return ViewCaptureStatus::Succeeded;
}

ViewCaptureStatus ResolveViewLocalRegion(const Size& view_logical_size,
                                         const ViewCaptureOptions& options,
                                         Rectangle& out_local_region,
                                         std::string& error) {
  if (!std::isfinite(view_logical_size.width) || !std::isfinite(view_logical_size.height) ||
      view_logical_size.width <= 0.0 || view_logical_size.height <= 0.0) {
    error = "Target view has an empty logical area";
    return ViewCaptureStatus::EmptyRegion;
  }
  if (!options.region_enabled) {
    out_local_region = Rectangle{0.0, 0.0, view_logical_size.width, view_logical_size.height};
    return ViewCaptureStatus::Succeeded;
  }
  const Rectangle& r = options.region;
  if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.width) ||
      !std::isfinite(r.height) || r.x < 0.0 || r.y < 0.0 || r.width <= 0.0 || r.height <= 0.0) {
    error = "View capture region must have finite non-negative origin and positive size";
    return ViewCaptureStatus::InvalidRegion;
  }
  constexpr double kBoundsEps = 1e-6;
  if (r.x + r.width > view_logical_size.width + kBoundsEps ||
      r.y + r.height > view_logical_size.height + kBoundsEps) {
    error = "View capture region extends outside the view's logical bounds";
    return ViewCaptureStatus::InvalidRegion;
  }
  const double clamped_w = std::min(r.width, std::max(0.0, view_logical_size.width - r.x));
  const double clamped_h = std::min(r.height, std::max(0.0, view_logical_size.height - r.y));
  if (clamped_w <= 0.0 || clamped_h <= 0.0) {
    error = "View capture region resolves to an empty area";
    return ViewCaptureStatus::EmptyRegion;
  }
  out_local_region = Rectangle{r.x, r.y, clamped_w, clamped_h};
  return ViewCaptureStatus::Succeeded;
}

bool IntersectLogicalRect(const Rectangle& a, const Rectangle& b, Rectangle& out) {
  if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.width) ||
      !std::isfinite(a.height) || !std::isfinite(b.x) || !std::isfinite(b.y) ||
      !std::isfinite(b.width) || !std::isfinite(b.height)) {
    out = Rectangle{0.0, 0.0, 0.0, 0.0};
    return false;
  }
  const double left = std::max(a.x, b.x);
  const double top = std::max(a.y, b.y);
  const double right = std::min(a.x + a.width, b.x + b.width);
  const double bottom = std::min(a.y + a.height, b.y + b.height);
  if (right <= left || bottom <= top) {
    out = Rectangle{0.0, 0.0, 0.0, 0.0};
    return false;
  }
  out = Rectangle{left, top, right - left, bottom - top};
  return true;
}

bool LogicalRectToPixelRect(const Rectangle& logical_rect,
                            double scale_factor,
                            int surface_pixel_width,
                            int surface_pixel_height,
                            Rectangle& out_pixel_rect) {
  if (!std::isfinite(scale_factor) || scale_factor <= 0.0 ||
      !std::isfinite(logical_rect.x) || !std::isfinite(logical_rect.y) ||
      !std::isfinite(logical_rect.width) || !std::isfinite(logical_rect.height) ||
      logical_rect.width <= 0.0 || logical_rect.height <= 0.0) {
    out_pixel_rect = Rectangle{0.0, 0.0, 0.0, 0.0};
    return false;
  }
  constexpr double kRoundEps = 1e-9;
  const double scaled_left = logical_rect.x * scale_factor;
  const double scaled_top = logical_rect.y * scale_factor;
  const double scaled_right = (logical_rect.x + logical_rect.width) * scale_factor;
  const double scaled_bottom = (logical_rect.y + logical_rect.height) * scale_factor;
  if (!std::isfinite(scaled_left) || !std::isfinite(scaled_top) ||
      !std::isfinite(scaled_right) || !std::isfinite(scaled_bottom)) {
    out_pixel_rect = Rectangle{0.0, 0.0, 0.0, 0.0};
    return false;
  }
  long long left = static_cast<long long>(std::floor(scaled_left + kRoundEps));
  long long top = static_cast<long long>(std::floor(scaled_top + kRoundEps));
  long long right = static_cast<long long>(std::ceil(scaled_right - kRoundEps));
  long long bottom = static_cast<long long>(std::ceil(scaled_bottom - kRoundEps));
  if (surface_pixel_width > 0 && surface_pixel_height > 0) {
    left = std::clamp<long long>(left, 0, surface_pixel_width);
    top = std::clamp<long long>(top, 0, surface_pixel_height);
    right = std::clamp<long long>(right, 0, surface_pixel_width);
    bottom = std::clamp<long long>(bottom, 0, surface_pixel_height);
  }
  const long long width = right - left;
  const long long height = bottom - top;
  if (width <= 0 || height <= 0 || width > kMaxDimension || height > kMaxDimension) {
    out_pixel_rect = Rectangle{0.0, 0.0, 0.0, 0.0};
    return false;
  }
  out_pixel_rect = Rectangle{static_cast<double>(left), static_cast<double>(top),
                             static_cast<double>(width), static_cast<double>(height)};
  return true;
}

void UnpremultiplyBgraToStraight(uint8_t* pixels, size_t pixel_count) {
  if (!pixels) return;
  for (size_t i = 0; i < pixel_count; ++i) {
    uint8_t* p = pixels + i * 4;
    const uint8_t a = p[3];
    if (a == 0) {
      p[0] = 0;
      p[1] = 0;
      p[2] = 0;
    } else if (a < 255) {
      p[0] = static_cast<uint8_t>(std::min<unsigned>(255u, (p[0] * 255u + a / 2u) / a));
      p[1] = static_cast<uint8_t>(std::min<unsigned>(255u, (p[1] * 255u + a / 2u) / a));
      p[2] = static_cast<uint8_t>(std::min<unsigned>(255u, (p[2] * 255u + a / 2u) / a));
    }
  }
}

void ScalePremultipliedBgraAlpha(uint8_t* pixels, size_t pixel_count, double alpha) {
  if (!pixels) return;
  const double clamped = std::clamp(alpha, 0.0, 1.0);
  if (clamped >= 1.0) return;
  if (clamped <= 0.0) {
    std::memset(pixels, 0, pixel_count * 4);
    return;
  }
  const uint32_t scale255 = static_cast<uint32_t>(std::lround(clamped * 255.0));
  for (size_t i = 0; i < pixel_count * 4; ++i) {
    pixels[i] = static_cast<uint8_t>((static_cast<uint32_t>(pixels[i]) * scale255 + 127u) / 255u);
  }
}

bool DecomposeAffine2D(double a,
                       double b,
                       double c,
                       double d,
                       double tx,
                       double ty,
                       DecomposedAffine2D& out) {
  out = DecomposedAffine2D{};
  if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || !std::isfinite(d) ||
      !std::isfinite(tx) || !std::isfinite(ty)) {
    return false;
  }
  const double det = a * d - b * c;
  if (!std::isfinite(det) || std::abs(det) <= 1e-12) {
    return false;
  }

  constexpr double kEps = 1e-6;
  constexpr double kAngleEpsDeg = 1e-4;
  constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;

  out.tx = tx;
  out.ty = ty;
  out.has_translate = (std::abs(tx) > kEps || std::abs(ty) > kEps);

  const double col_dot = a * c + b * d;
  const double frob_sq = a * a + b * b + c * c + d * d;

  if (std::abs(b) <= kEps && std::abs(c) <= kEps) {
    // Axis-aligned scale / identity / axis reflection.
    out.pre_rotate_deg = 0.0;
    out.scale_x = a;
    out.scale_y = d;
    out.post_rotate_deg = 0.0;
  } else if (std::abs(col_dot) <= kEps * std::max(1.0, frob_sq)) {
    // Orthogonal columns: pure R(theta) * S(sx, sy) with zero shear.
    const double sx = std::hypot(a, b);
    const double sy = (det >= 0.0 ? 1.0 : -1.0) * std::hypot(c, d);
    if (sx <= kEps || std::abs(sy) <= kEps) {
      return false;
    }
    out.pre_rotate_deg = std::atan2(b, a) * kRadToDeg;
    out.scale_x = sx;
    out.scale_y = sy;
    out.post_rotate_deg = 0.0;
  } else {
    // General 2x2 SVD: A = R(theta) * diag(s1, s2) * R(phi).
    const double e = 0.5 * (a + d);
    const double f = 0.5 * (a - d);
    const double g = 0.5 * (b + c);
    const double h = 0.5 * (b - c);
    const double q = std::hypot(e, h);
    const double r = std::hypot(f, g);
    const double s1 = q + r;
    const double s2 = q - r;
    if (std::abs(s1) <= kEps || std::abs(s2) <= kEps) {
      return false;
    }
    if (r <= kEps * std::max(1.0, q)) {
      out.pre_rotate_deg = std::atan2(h, e) * kRadToDeg;
      out.scale_x = q;
      out.scale_y = q;
      out.post_rotate_deg = 0.0;
    } else if (q <= kEps * std::max(1.0, r)) {
      out.pre_rotate_deg = std::atan2(g, f) * kRadToDeg;
      out.scale_x = r;
      out.scale_y = -r;
      out.post_rotate_deg = 0.0;
    } else {
      const double a1 = std::atan2(g, f);
      const double a2 = std::atan2(h, e);
      out.pre_rotate_deg = 0.5 * (a2 + a1) * kRadToDeg;
      out.post_rotate_deg = 0.5 * (a2 - a1) * kRadToDeg;
      out.scale_x = s1;
      out.scale_y = s2;
    }
  }

  if (std::abs(out.pre_rotate_deg) <= kAngleEpsDeg) {
    out.pre_rotate_deg = 0.0;
  }
  if (std::abs(out.post_rotate_deg) <= kAngleEpsDeg) {
    out.post_rotate_deg = 0.0;
  }
  out.has_pre_rotate = std::abs(out.pre_rotate_deg) > kAngleEpsDeg;
  out.has_post_rotate = std::abs(out.post_rotate_deg) > kAngleEpsDeg;
  out.has_scale = (std::abs(out.scale_x - 1.0) > kEps || std::abs(out.scale_y - 1.0) > kEps);
  return true;
}

bool ValidateSnapshotPixelBuffer(int pixel_width,
                                 int pixel_height,
                                 const void* pixel_data,
                                 size_t byte_length,
                                 size_t& out_expected_bytes,
                                 std::string& out_error) {
  out_expected_bytes = 0;
  if (pixel_width <= 0 || pixel_height <= 0 || pixel_width > kMaxDimension ||
      pixel_height > kMaxDimension) {
    out_error = "RenderTargetBitmap produced invalid pixel dimensions (" +
                std::to_string(pixel_width) + "x" + std::to_string(pixel_height) + ")";
    return false;
  }
  const uint64_t expected_u64 =
      static_cast<uint64_t>(pixel_width) * static_cast<uint64_t>(pixel_height) * 4ull;
  if (expected_u64 > std::numeric_limits<size_t>::max()) {
    out_error = "RenderTargetBitmap pixel buffer size overflow";
    return false;
  }
  out_expected_bytes = static_cast<size_t>(expected_u64);
  if (byte_length < out_expected_bytes) {
    out_error = "RenderTargetBitmap returned truncated pixels (got " +
                std::to_string(byte_length) + " bytes, expected " +
                std::to_string(out_expected_bytes) + " for " + std::to_string(pixel_width) +
                "x" + std::to_string(pixel_height) + ")";
    return false;
  }
  if (!pixel_data) {
    out_error = "RenderTargetBitmap returned a null pixel buffer";
    return false;
  }
  return true;
}

double ResolveEffectiveSnapshotScale(int actual_pixel_width,
                                     int actual_pixel_height,
                                     double logical_width,
                                     double logical_height,
                                     double expected_scale) {
  if (!std::isfinite(expected_scale) || expected_scale <= 0.0) {
    if (actual_pixel_width > 0 && std::isfinite(logical_width) && logical_width > 0.0) {
      return static_cast<double>(actual_pixel_width) / logical_width;
    }
    return 1.0;
  }
  if (actual_pixel_width <= 0 || actual_pixel_height <= 0 || !std::isfinite(logical_width) ||
      !std::isfinite(logical_height) || logical_width <= 0.0 || logical_height <= 0.0) {
    return expected_scale;
  }
  const double expected_w = logical_width * expected_scale;
  const double expected_h = logical_height * expected_scale;
  if (std::abs(static_cast<double>(actual_pixel_width) - expected_w) <= 1.0 &&
      std::abs(static_cast<double>(actual_pixel_height) - expected_h) <= 1.0) {
    return expected_scale;
  }
  return static_cast<double>(actual_pixel_width) / logical_width;
}

CaptureOutputFile::~CaptureOutputFile() { std::string ignored; Discard(ignored); }
bool CaptureOutputFile::Create(const std::string& destination, std::string& error) {
  if (!temporary_.empty() || !ValidRecordingPath(destination)) {
    error = "Invalid recording output path"; return false;
  }
  try {
    auto path = std::filesystem::u8path(destination);
    std::error_code ec;
    auto status = std::filesystem::symlink_status(path, ec);
    if (status.type() != std::filesystem::file_type::not_found ||
        !std::filesystem::is_directory(path.parent_path())) {
      NATIVEAPI_LOG_ERROR(
          "ScreenRecorder",
          "Cannot prepare recording output '" << destination
                                              << "': already exists or parent directory unavailable"
                                              << (ec ? " (" + ec.message() + ")" : ""));
      error = "Output already exists or parent directory is unavailable";
      return false;
    }
    std::random_device random;
    for (int attempt = 0; attempt < 32; ++attempt) {
      auto directory = path.parent_path() /
          (".nativeapi-recording-" + std::to_string(random()) + "-" + std::to_string(random()));
      if (std::filesystem::create_directory(directory, ec)) {
        directory_ = PathToUtf8(directory);
        temporary_ = PathToUtf8(directory / "video.mp4");
        destination_ = destination;
        return true;
      }
      if (ec && ec != std::errc::file_exists) break;
    }
    NATIVEAPI_LOG_ERROR("ScreenRecorder",
                        "create_directory failed for recording temp dir in '"
                            << PathToUtf8(path.parent_path()) << "': "
                            << (ec ? ec.message() : "exhausted attempts"));
    error = "Cannot reserve a temporary recording directory";
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("ScreenRecorder",
                        "CaptureOutputFile::Create failed for '" << destination
                                                                 << "': " << e.what());
    error = "Cannot prepare the recording output";
  } catch (...) {
    NATIVEAPI_LOG_ERROR("ScreenRecorder",
                        "CaptureOutputFile::Create failed for '" << destination
                                                                 << "': unknown exception");
    error = "Cannot prepare the recording output";
  }
  return false;
}
bool CaptureOutputFile::Publish(std::string& error) {
  if (temporary_.empty()) { error = "Missing temporary recording"; return false; }
  try {
#ifdef _WIN32
    bool ok = MoveFileExW(std::filesystem::u8path(temporary_).c_str(),
        std::filesystem::u8path(destination_).c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
    DWORD last_error = ok ? 0 : GetLastError();
    if (ok) temporary_.clear();
    if (!ok) {
      NATIVEAPI_LOG_ERROR("ScreenRecorder",
                          "MoveFileExW failed publishing '" << destination_
                                                            << "', error=" << last_error);
      error = "Cannot publish recording without replacing an existing file";
      return false;
    }
#elif defined(__APPLE__)
    // renameatx_np with RENAME_EXCL is atomic, never overwrites, and works on
    // filesystems without hard-link support (e.g. exFAT, SMB).
    bool ok = renameatx_np(AT_FDCWD, temporary_.c_str(),
        AT_FDCWD, destination_.c_str(), RENAME_EXCL) == 0;
    int last_errno = ok ? 0 : errno;
    if (ok) temporary_.clear();
    if (!ok) {
      NATIVEAPI_LOG_ERROR("ScreenRecorder",
                          "renameatx_np failed publishing '" << destination_
                                                             << "', errno=" << last_errno << " ("
                                                             << std::strerror(last_errno) << ")");
      error = "Cannot publish recording without replacing an existing file";
      return false;
    }
#else
    // link is atomic and fails with EEXIST, unlike an overwriting rename.
    bool ok = link(temporary_.c_str(), destination_.c_str()) == 0;
    int last_errno = ok ? 0 : errno;
    if (!ok) {
      NATIVEAPI_LOG_ERROR("ScreenRecorder",
                          "link failed publishing '" << destination_ << "', errno=" << last_errno
                                                     << " (" << std::strerror(last_errno) << ")");
      error = "Cannot publish recording without replacing an existing file";
      return false;
    }
#endif
    // Publication has committed. Never remove destination_, and do not fail
    // the recording if best-effort cleanup of the empty temp directory fails.
    std::string ignored;
    Discard(ignored);
    return true;
  } catch (const std::exception& e) {
    NATIVEAPI_LOG_ERROR("ScreenRecorder",
                        "CaptureOutputFile::Publish failed for '" << destination_
                                                                  << "': " << e.what());
    error = "Recording publication failed";
    return false;
  } catch (...) {
    NATIVEAPI_LOG_ERROR("ScreenRecorder",
                        "CaptureOutputFile::Publish failed for '" << destination_
                                                                  << "': unknown exception");
    error = "Recording publication failed";
    return false;
  }
}
bool CaptureOutputFile::Discard(std::string& error) {
  if (directory_.empty()) return true;
  std::error_code ec;
  if (!temporary_.empty()) std::filesystem::remove(std::filesystem::u8path(temporary_), ec);
  if (!ec) std::filesystem::remove(std::filesystem::u8path(directory_), ec);
  if (ec) {
    NATIVEAPI_LOG_WARN("ScreenRecorder",
                       "Failed to remove temporary recording '" << directory_
                                                                << "': " << ec.message());
    error = "Failed to remove temporary recording: " + directory_;
    return false;
  }
  temporary_.clear();
  directory_.clear();
  return true;
}
}  // namespace nativeapi::detail
