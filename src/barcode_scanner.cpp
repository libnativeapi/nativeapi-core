#include "barcode_scanner.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include "barcode_scanner_internal.h"

namespace nativeapi {

// ---------------------------------------------------------------------------
// Barcode & BarcodeScanSession PIMPLs
// ---------------------------------------------------------------------------

class Barcode::Impl {
 public:
  BarcodeFormat format = BarcodeFormat::Unknown;
  std::string text;
  std::string raw_bytes_base64;
  Rectangle bounds{0.0, 0.0, 0.0, 0.0};
};

Barcode::Barcode(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

Barcode::~Barcode() = default;

BarcodeFormat Barcode::GetFormat() const {
  return pimpl_ ? pimpl_->format : BarcodeFormat::Unknown;
}

std::string Barcode::GetText() const {
  return pimpl_ ? pimpl_->text : std::string();
}

std::string Barcode::GetRawBytesBase64() const {
  return pimpl_ ? pimpl_->raw_bytes_base64 : std::string();
}

Rectangle Barcode::GetBounds() const {
  return pimpl_ ? pimpl_->bounds : Rectangle{0.0, 0.0, 0.0, 0.0};
}

class BarcodeScanSession::Impl {
 public:
  BarcodeScanStatus status = BarcodeScanStatus::Failed;
  std::string error_message;
  std::vector<std::shared_ptr<Barcode>> barcodes;
};

BarcodeScanSession::BarcodeScanSession(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {}

BarcodeScanSession::~BarcodeScanSession() = default;

BarcodeScanStatus BarcodeScanSession::GetStatus() const {
  return pimpl_ ? pimpl_->status : BarcodeScanStatus::Failed;
}

std::string BarcodeScanSession::GetErrorMessage() const {
  return pimpl_ ? pimpl_->error_message : std::string();
}

std::vector<std::shared_ptr<Barcode>> BarcodeScanSession::GetBarcodes() const {
  return pimpl_ ? pimpl_->barcodes : std::vector<std::shared_ptr<Barcode>>{};
}

namespace detail {

std::shared_ptr<Barcode> BarcodeAccess::CreateBarcode(BarcodeFormat format,
                                                      std::string text,
                                                      std::string raw_bytes_base64,
                                                      Rectangle bounds) {
  auto impl = std::make_unique<Barcode::Impl>();
  impl->format = format;
  impl->text = std::move(text);
  impl->raw_bytes_base64 = std::move(raw_bytes_base64);
  impl->bounds = bounds;
  return std::shared_ptr<Barcode>(new Barcode(std::move(impl)));
}

std::shared_ptr<Barcode> BarcodeAccess::CreateBarcodeFromData(const BarcodeData& data) {
  std::string b64;
  if (!data.raw_bytes.empty()) {
    b64 = EncodeBase64(data.raw_bytes.data(), data.raw_bytes.size());
  } else if (!data.text.empty()) {
    b64 = EncodeBase64(data.text);
  }
  return CreateBarcode(data.format, data.text, std::move(b64), data.bounds);
}

std::shared_ptr<BarcodeScanSession> BarcodeAccess::CreateSession(
    BarcodeScanStatus status,
    std::string error_message,
    std::vector<std::shared_ptr<Barcode>> barcodes) {
  auto impl = std::make_unique<BarcodeScanSession::Impl>();
  impl->status = status;
  impl->error_message = std::move(error_message);
  impl->barcodes = std::move(barcodes);
  return std::shared_ptr<BarcodeScanSession>(new BarcodeScanSession(std::move(impl)));
}

// ---------------------------------------------------------------------------
// Base64 & Portable Uncompressed PNG Encoder
// ---------------------------------------------------------------------------

std::string EncodeBase64(const uint8_t* data, size_t size) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (!data || size == 0) {
    return {};
  }
  std::string out;
  out.reserve(((size + 2) / 3) * 4);
  for (size_t i = 0; i < size; i += 3) {
    const uint32_t b0 = data[i];
    const uint32_t b1 = (i + 1 < size) ? data[i + 1] : 0u;
    const uint32_t b2 = (i + 2 < size) ? data[i + 2] : 0u;
    const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back((i + 1 < size) ? kAlphabet[(triple >> 6) & 0x3Fu] : '=');
    out.push_back((i + 2 < size) ? kAlphabet[triple & 0x3Fu] : '=');
  }
  return out;
}

std::string EncodeBase64(const std::string& bytes) {
  return EncodeBase64(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

std::vector<uint8_t> DecodeBase64(const std::string& encoded) {
  std::string clean = encoded;
  const size_t comma = clean.find(',');
  if (comma != std::string::npos && clean.rfind("data:", 0) == 0) {
    clean = clean.substr(comma + 1);
  }
  static constexpr int8_t kDecTable[256] = {
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,
      52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
      -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
      15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
      -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
      41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
  };
  std::vector<uint8_t> out;
  out.reserve((clean.size() / 4) * 3);
  uint32_t val = 0;
  int valb = -8;
  for (unsigned char c : clean) {
    if (c == ' ' || c == '\r' || c == '\n' || c == '\t') {
      continue;
    }
    if (c == '=') {
      break;
    }
    const int8_t d = kDecTable[c];
    if (d < 0) {
      return {};
    }
    val = (val << 6) | static_cast<uint32_t>(d);
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<uint8_t>((val >> valb) & 0xFFu));
      valb -= 8;
    }
  }
  return out;
}

namespace {

uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
  static const auto kTable = []() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      t[i] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    c = kTable[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
  }
  return c ^ 0xFFFFFFFFu;
}

void AppendBe32(std::vector<uint8_t>& buf, uint32_t v) {
  buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void AppendPngChunk(std::vector<uint8_t>& out,
                    const char type[4],
                    const uint8_t* data,
                    size_t len) {
  AppendBe32(out, static_cast<uint32_t>(len));
  const size_t type_offset = out.size();
  out.insert(out.end(), type, type + 4);
  if (len > 0 && data) {
    out.insert(out.end(), data, data + len);
  }
  const uint32_t crc = ComputeCrc32(out.data() + type_offset, 4 + len);
  AppendBe32(out, crc);
}

}  // namespace

std::vector<uint8_t> EncodeGrayscaleBitmapToPng(const GrayscaleImage& image) {
  if (!image.IsValid()) {
    return {};
  }
  const int w = image.width;
  const int h = image.height;
  // Raw scanlines: 1 filter byte (0=None) + 3 bytes (RGB) per pixel.
  const size_t row_bytes = 1u + static_cast<size_t>(w) * 3u;
  std::vector<uint8_t> raw;
  raw.resize(row_bytes * static_cast<size_t>(h));
  for (int y = 0; y < h; ++y) {
    uint8_t* dst = raw.data() + static_cast<size_t>(y) * row_bytes;
    dst[0] = 0;  // filter type None
    const uint8_t* src = image.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(w);
    for (int x = 0; x < w; ++x) {
      const uint8_t v = src[x];
      dst[1 + x * 3 + 0] = v;
      dst[1 + x * 3 + 1] = v;
      dst[1 + x * 3 + 2] = v;
    }
  }

  // Zlib stream with uncompressed stored blocks (RFC 1950 + RFC 1951).
  std::vector<uint8_t> zlib;
  zlib.reserve(raw.size() + (raw.size() / 65535u + 1u) * 5u + 6u);
  zlib.push_back(0x78u);  // CMF: deflate, 32K window
  zlib.push_back(0x01u);  // FLG: no preset dict, FCHECK satisfies %31 == 0
  size_t pos = 0;
  while (pos < raw.size()) {
    const size_t chunk = std::min<size_t>(65535u, raw.size() - pos);
    const bool is_final = (pos + chunk >= raw.size());
    zlib.push_back(is_final ? 0x01u : 0x00u);
    const uint16_t len16 = static_cast<uint16_t>(chunk);
    const uint16_t nlen16 = static_cast<uint16_t>(~len16);
    zlib.push_back(static_cast<uint8_t>(len16 & 0xFFu));
    zlib.push_back(static_cast<uint8_t>((len16 >> 8) & 0xFFu));
    zlib.push_back(static_cast<uint8_t>(nlen16 & 0xFFu));
    zlib.push_back(static_cast<uint8_t>((nlen16 >> 8) & 0xFFu));
    zlib.insert(zlib.end(), raw.begin() + static_cast<ptrdiff_t>(pos),
                raw.begin() + static_cast<ptrdiff_t>(pos + chunk));
    pos += chunk;
  }
  uint32_t s1 = 1;
  uint32_t s2 = 0;
  for (uint8_t b : raw) {
    s1 = (s1 + b) % 65521u;
    s2 = (s2 + s1) % 65521u;
  }
  AppendBe32(zlib, (s2 << 16) | s1);

  std::vector<uint8_t> png;
  static constexpr uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  png.insert(png.end(), kSig, kSig + 8);

  std::vector<uint8_t> ihdr;
  AppendBe32(ihdr, static_cast<uint32_t>(w));
  AppendBe32(ihdr, static_cast<uint32_t>(h));
  ihdr.push_back(8);  // bit depth
  ihdr.push_back(2);  // color type: truecolor RGB
  ihdr.push_back(0);  // compression
  ihdr.push_back(0);  // filter
  ihdr.push_back(0);  // interlace
  AppendPngChunk(png, "IHDR", ihdr.data(), ihdr.size());
  AppendPngChunk(png, "IDAT", zlib.data(), zlib.size());
  AppendPngChunk(png, "IEND", nullptr, 0);
  return png;
}

std::string EncodeGrayscaleBitmapToPngDataUri(const GrayscaleImage& image) {
  auto png = EncodeGrayscaleBitmapToPng(image);
  if (png.empty()) {
    return {};
  }
  return "data:image/png;base64," + EncodeBase64(png.data(), png.size());
}

// ---------------------------------------------------------------------------
// Portable Barcode Codec Internals
// ---------------------------------------------------------------------------

namespace {

constexpr int kMaxBarcodeImageDim = 4096;

bool ValidatePixelSize(Size pixel_size, int& out_w, int& out_h) {
  if (!(pixel_size.width > 0.0) || !(pixel_size.height > 0.0)) {
    return false;
  }
  if (!std::isfinite(pixel_size.width) || !std::isfinite(pixel_size.height)) {
    return false;
  }
  out_w = static_cast<int>(std::lround(pixel_size.width));
  out_h = static_cast<int>(std::lround(pixel_size.height));
  if (out_w <= 0 || out_h <= 0 || out_w > kMaxBarcodeImageDim || out_h > kMaxBarcodeImageDim) {
    return false;
  }
  return true;
}

// Renders a 1D bar pattern (1 = black bar, 0 = white space) with quiet zones into
// an exact (w x h) grayscale bitmap.
bool RenderLinearBars(const std::vector<uint8_t>& modules,
                      int quiet_modules,
                      int out_w,
                      int out_h,
                      GrayscaleImage& out_image) {
  if (modules.empty() || out_w <= 0 || out_h <= 0) {
    return false;
  }
  const int total_modules = static_cast<int>(modules.size()) + 2 * quiet_modules;
  out_image.width = out_w;
  out_image.height = out_h;
  out_image.pixels.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 255u);

  // Use integer module scale when it fits comfortably; otherwise scale cleanly across width.
  const int int_scale = out_w / total_modules;
  const int top_pad = std::max(4, out_h / 10);
  const int bottom_pad = std::max(4, out_h / 10);
  const int bar_top = (top_pad + bottom_pad < out_h) ? top_pad : 0;
  const int bar_bottom = (top_pad + bottom_pad < out_h) ? (out_h - bottom_pad) : out_h;

  if (int_scale >= 1) {
    const int drawn_w = total_modules * int_scale;
    const int x_offset = (out_w - drawn_w) / 2;
    for (int m = 0; m < static_cast<int>(modules.size()); ++m) {
      if (!modules[static_cast<size_t>(m)]) {
        continue;
      }
      const int x0 = x_offset + (quiet_modules + m) * int_scale;
      const int x1 = std::min(out_w, x0 + int_scale);
      for (int y = bar_top; y < bar_bottom; ++y) {
        uint8_t* row = out_image.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(out_w);
        for (int x = x0; x < x1; ++x) {
          row[x] = 0u;
        }
      }
    }
  } else {
    // Requested width narrower than total_modules: scale down proportionally.
    for (int x = 0; x < out_w; ++x) {
      const int idx = (x * total_modules) / out_w - quiet_modules;
      if (idx >= 0 && idx < static_cast<int>(modules.size()) &&
          modules[static_cast<size_t>(idx)]) {
        for (int y = bar_top; y < bar_bottom; ++y) {
          out_image.pixels[static_cast<size_t>(y) * static_cast<size_t>(out_w) +
                           static_cast<size_t>(x)] = 0u;
        }
      }
    }
  }
  return true;
}

void AppendRun(std::vector<uint8_t>& modules, bool dark, int count) {
  for (int i = 0; i < count; ++i) {
    modules.push_back(dark ? 1u : 0u);
  }
}

void AppendBitString(std::vector<uint8_t>& modules, const char* bits) {
  for (const char* p = bits; *p; ++p) {
    modules.push_back(*p == '1' ? 1u : 0u);
  }
}

// ===========================================================================
// 1. QR Code (ISO/IEC 18004) — GF(256), Reed-Solomon, Encoder & Decoder
// ===========================================================================

namespace qr {

struct Gf256 {
  std::array<uint8_t, 512> exp{};
  std::array<uint8_t, 256> log{};

  Gf256() {
    uint32_t x = 1;
    for (int i = 0; i < 255; ++i) {
      exp[i] = static_cast<uint8_t>(x);
      log[x] = static_cast<uint8_t>(i);
      x <<= 1;
      if (x & 0x100u) {
        x ^= 0x11Du;
      }
    }
    for (int i = 255; i < 512; ++i) {
      exp[i] = exp[i - 255];
    }
    log[0] = 0;
  }

  uint8_t Mul(uint8_t a, uint8_t b) const {
    if (a == 0 || b == 0) {
      return 0;
    }
    return exp[static_cast<int>(log[a]) + static_cast<int>(log[b])];
  }

  uint8_t Div(uint8_t a, uint8_t b) const {
    if (a == 0) {
      return 0;
    }
    return exp[static_cast<int>(log[a]) + 255 - static_cast<int>(log[b])];
  }

  uint8_t Pow(uint8_t a, int n) const {
    if (n == 0) {
      return 1;
    }
    if (a == 0) {
      return 0;
    }
    int idx = (static_cast<int>(log[a]) * n) % 255;
    if (idx < 0) {
      idx += 255;
    }
    return exp[idx];
  }

  uint8_t Inv(uint8_t a) const { return exp[255 - log[a]]; }
};

const Gf256& GF() {
  static const Gf256 gf;
  return gf;
}

std::vector<uint8_t> RsComputeRemainder(const std::vector<uint8_t>& data, int ec_count) {
  const auto& gf = GF();
  // Generator polynomial in descending degree, leading coeff 1 omitted -> length ec_count.
  std::vector<uint8_t> gen(static_cast<size_t>(ec_count), 0);
  gen.back() = 1;
  uint8_t root = 1;
  for (int i = 0; i < ec_count; ++i) {
    for (int j = 0; j < ec_count; ++j) {
      gen[static_cast<size_t>(j)] = gf.Mul(gen[static_cast<size_t>(j)], root);
      if (j + 1 < ec_count) {
        gen[static_cast<size_t>(j)] ^= gen[static_cast<size_t>(j + 1)];
      }
    }
    root = gf.Mul(root, 2);
  }

  std::vector<uint8_t> rem(static_cast<size_t>(ec_count), 0);
  for (uint8_t b : data) {
    const uint8_t factor = b ^ rem[0];
    rem.erase(rem.begin());
    rem.push_back(0);
    for (int j = 0; j < ec_count; ++j) {
      rem[static_cast<size_t>(j)] ^= gf.Mul(gen[static_cast<size_t>(j)], factor);
    }
  }
  return rem;
}

// Reed-Solomon error correction (Berlekamp-Massey + Chien search + Forney).
bool RsCorrectBlock(std::vector<uint8_t>& block, int ec_count) {
  const auto& gf = GF();
  const int n = static_cast<int>(block.size());
  if (ec_count <= 0 || ec_count >= n) {
    return false;
  }

  // Compute syndromes S_0 .. S_{ec_count-1} at roots alpha^0 .. alpha^{ec_count-1}.
  std::vector<uint8_t> syndromes(static_cast<size_t>(ec_count), 0);
  bool has_error = false;
  for (int i = 0; i < ec_count; ++i) {
    uint8_t eval = 0;
    const uint8_t root = gf.exp[i];
    for (int j = 0; j < n; ++j) {
      eval = gf.Mul(eval, root) ^ block[static_cast<size_t>(j)];
    }
    syndromes[static_cast<size_t>(i)] = eval;
    if (eval != 0) {
      has_error = true;
    }
  }
  if (!has_error) {
    return true;
  }

  // Berlekamp-Massey algorithm to find error locator polynomial C(x).
  std::vector<uint8_t> C = {1};
  std::vector<uint8_t> B = {1};
  int L = 0;
  int m = 1;
  uint8_t b = 1;
  for (int k = 0; k < ec_count; ++k) {
    uint8_t d = syndromes[static_cast<size_t>(k)];
    for (int i = 1; i <= L; ++i) {
      d ^= gf.Mul(C[static_cast<size_t>(i)], syndromes[static_cast<size_t>(k - i)]);
    }
    if (d == 0) {
      ++m;
    } else {
      std::vector<uint8_t> T = C;
      const uint8_t coef = gf.Div(d, b);
      if (C.size() < B.size() + static_cast<size_t>(m)) {
        C.resize(B.size() + static_cast<size_t>(m), 0);
      }
      for (size_t i = 0; i < B.size(); ++i) {
        C[i + static_cast<size_t>(m)] ^= gf.Mul(coef, B[i]);
      }
      if (2 * L <= k) {
        L = k + 1 - L;
        B = std::move(T);
        b = d;
        m = 1;
      } else {
        ++m;
      }
    }
  }
  if (L > ec_count / 2) {
    return false;
  }

  // Chien search: find positions j where C(alpha^{-(n-1-j)}) == 0.
  std::vector<int> err_pos;
  std::vector<uint8_t> x_inv;
  for (int j = 0; j < n; ++j) {
    const int power = n - 1 - j;
    const uint8_t inv_x = gf.exp[(255 - (power % 255)) % 255];
    uint8_t eval = 0;
    uint8_t pow_val = 1;
    for (size_t i = 0; i < C.size(); ++i) {
      eval ^= gf.Mul(C[i], pow_val);
      pow_val = gf.Mul(pow_val, inv_x);
    }
    if (eval == 0) {
      err_pos.push_back(j);
      x_inv.push_back(inv_x);
    }
  }
  if (static_cast<int>(err_pos.size()) != L) {
    return false;
  }

  // Compute error evaluator polynomial Omega(x) = (S(x) * C(x)) mod x^{ec_count}.
  std::vector<uint8_t> omega(static_cast<size_t>(ec_count), 0);
  for (int i = 0; i < ec_count; ++i) {
    for (size_t j = 0; j < C.size() && i + static_cast<int>(j) < ec_count; ++j) {
      omega[static_cast<size_t>(i) + j] ^= gf.Mul(syndromes[static_cast<size_t>(i)], C[j]);
    }
  }

  // Formal derivative C'(x) in GF(2^8): odd indices shift down by 1.
  for (size_t e = 0; e < err_pos.size(); ++e) {
    const uint8_t xi_inv = x_inv[e];
    uint8_t num = 0;
    uint8_t p = 1;
    for (int i = 0; i < ec_count; ++i) {
      num ^= gf.Mul(omega[static_cast<size_t>(i)], p);
      p = gf.Mul(p, xi_inv);
    }
    uint8_t den = 0;
    p = 1;
    for (size_t i = 1; i < C.size(); i += 2) {
      den ^= gf.Mul(C[i], p);
      p = gf.Mul(p, gf.Mul(xi_inv, xi_inv));
    }
    if (den == 0) {
      return false;
    }
    // Forney for first consecutive root alpha^0: e_j = X_j * Omega(X_j^-1) / C'(X_j^-1),
    // wait: with fcr=0, e_j = Omega(X_j^-1) / C'(X_j^-1) * X_j^(1-fcr) = X_j * num / den?
    // Verify: S(x) = sum e_k / (1 - X_k x). Omega(x) = S(x) C(x) = sum e_k prod_{i!=k}(1 - X_i x).
    // At x = X_j^-1: Omega(X_j^-1) = e_j * prod_{i!=j}(1 - X_i / X_j).
    // C'(x) = sum_{k} (-X_k) prod_{i!=k}(1 - X_i x). At x = X_j^-1: C'(X_j^-1) = X_j * prod_{i!=j}(1 - X_i / X_j).
    // Therefore e_j = X_j * Omega(X_j^-1) / C'(X_j^-1) = Omega(X_j^-1) / (X_j^-1 * C'(X_j^-1))!
    const uint8_t err_val = gf.Div(num, gf.Mul(xi_inv, den));
    block[static_cast<size_t>(err_pos[e])] ^= err_val;
  }

  // Re-verify syndromes are all zero.
  for (int i = 0; i < ec_count; ++i) {
    uint8_t eval = 0;
    const uint8_t root = gf.exp[i];
    for (int j = 0; j < n; ++j) {
      eval = gf.Mul(eval, root) ^ block[static_cast<size_t>(j)];
    }
    if (eval != 0) {
      return false;
    }
  }
  return true;
}

// Version 1..10 specs (index = version, 1-based).
constexpr int kMaxQrVersion = 10;

struct VersionEcSpec {
  int ec_per_block;
  int num_blocks;
};

constexpr int kTotalCodewords[kMaxQrVersion + 1] = {
    0, 26, 44, 70, 100, 134, 172, 196, 242, 292, 346,
};

// Indexed by [ec_level][version], where ec_level: 0=L, 1=M, 2=Q, 3=H.
constexpr VersionEcSpec kEcTable[4][kMaxQrVersion + 1] = {
    // L (0)
    {{0, 0}, {7, 1}, {10, 1}, {15, 1}, {20, 1}, {26, 1}, {18, 2}, {20, 2}, {24, 2}, {30, 2}, {18, 4}},
    // M (1)
    {{0, 0}, {10, 1}, {16, 1}, {26, 1}, {18, 2}, {24, 2}, {16, 4}, {18, 4}, {22, 4}, {22, 5}, {26, 5}},
    // Q (2)
    {{0, 0}, {13, 1}, {22, 1}, {18, 2}, {26, 2}, {18, 4}, {24, 4}, {18, 6}, {22, 6}, {20, 8}, {24, 8}},
    // H (3)
    {{0, 0}, {17, 1}, {28, 1}, {22, 2}, {16, 4}, {22, 4}, {28, 4}, {26, 5}, {26, 6}, {24, 8}, {28, 8}},
};

// Format bits for EC level: L=1 (01), M=0 (00), Q=3 (11), H=2 (10).
constexpr int kEcFormatBits[4] = {1, 0, 3, 2};

std::vector<int> AlignmentCoords(int version) {
  switch (version) {
    case 1: return {};
    case 2: return {6, 18};
    case 3: return {6, 22};
    case 4: return {6, 26};
    case 5: return {6, 30};
    case 6: return {6, 34};
    case 7: return {6, 22, 38};
    case 8: return {6, 24, 42};
    case 9: return {6, 26, 46};
    case 10: return {6, 28, 50};
    default: return {};
  }
}

uint32_t ComputeFormatBits(int ec_level, int mask) {
  const uint32_t data = static_cast<uint32_t>((kEcFormatBits[ec_level] << 3) | (mask & 7));
  uint32_t rem = data;
  for (int i = 0; i < 10; ++i) {
    rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
  }
  return ((data << 10) | rem) ^ 0x5412u;
}

uint32_t ComputeVersionBits(int version) {
  uint32_t rem = static_cast<uint32_t>(version);
  for (int i = 0; i < 12; ++i) {
    rem = (rem << 1) ^ ((rem >> 11) * 0x1F25u);
  }
  return (static_cast<uint32_t>(version) << 12) | rem;
}

bool MaskBit(int mask, int r, int c) {
  switch (mask) {
    case 0: return ((r + c) % 2) == 0;
    case 1: return (r % 2) == 0;
    case 2: return (c % 3) == 0;
    case 3: return ((r + c) % 3) == 0;
    case 4: return (((r / 2) + (c / 3)) % 2) == 0;
    case 5: return ((r * c) % 2 + (r * c) % 3) == 0;
    case 6: return ((((r * c) % 2) + ((r * c) % 3)) % 2) == 0;
    case 7: return ((((r + c) % 2) + ((r * c) % 3)) % 2) == 0;
    default: return false;
  }
}

struct QrMatrix {
  int version = 0;
  int size = 0;
  std::vector<uint8_t> modules;      // 1 = dark, 0 = light
  std::vector<uint8_t> is_function;  // 1 = function/reserved, 0 = data

  void Init(int v) {
    version = v;
    size = 4 * v + 17;
    modules.assign(static_cast<size_t>(size * size), 0);
    is_function.assign(static_cast<size_t>(size * size), 0);
  }

  uint8_t Get(int r, int c) const {
    return modules[static_cast<size_t>(r * size + c)];
  }
  bool IsFunc(int r, int c) const {
    return is_function[static_cast<size_t>(r * size + c)] != 0;
  }
  void SetFunc(int r, int c, bool dark) {
    if (r < 0 || r >= size || c < 0 || c >= size) {
      return;
    }
    modules[static_cast<size_t>(r * size + c)] = dark ? 1u : 0u;
    is_function[static_cast<size_t>(r * size + c)] = 1u;
  }
  void SetData(int r, int c, bool dark) {
    modules[static_cast<size_t>(r * size + c)] = dark ? 1u : 0u;
  }
};

void DrawFunctionPatterns(QrMatrix& m) {
  const int n = m.size;
  // Timing patterns
  for (int i = 0; i < n; ++i) {
    m.SetFunc(6, i, (i % 2) == 0);
    m.SetFunc(i, 6, (i % 2) == 0);
  }
  // 3 Finder patterns + separators
  auto draw_finder = [&](int top, int left) {
    for (int dr = -1; dr <= 7; ++dr) {
      for (int dc = -1; dc <= 7; ++dc) {
        const int r = top + dr;
        const int c = left + dc;
        if (r < 0 || r >= n || c < 0 || c >= n) {
          continue;
        }
        const int dist = std::max(std::abs(dr - 3), std::abs(dc - 3));
        const bool dark = (dist != 2 && dist != 4);
        m.SetFunc(r, c, dark);
      }
    }
  };
  draw_finder(0, 0);
  draw_finder(0, n - 7);
  draw_finder(n - 7, 0);

  // Alignment patterns
  const auto coords = AlignmentCoords(m.version);
  for (size_t i = 0; i < coords.size(); ++i) {
    for (size_t j = 0; j < coords.size(); ++j) {
      if ((i == 0 && j == 0) || (i == 0 && j + 1 == coords.size()) ||
          (i + 1 == coords.size() && j == 0)) {
        continue;
      }
      const int cr = coords[i];
      const int cc = coords[j];
      for (int dr = -2; dr <= 2; ++dr) {
        for (int dc = -2; dc <= 2; ++dc) {
          const int dist = std::max(std::abs(dr), std::abs(dc));
          m.SetFunc(cr + dr, cc + dc, dist != 1);
        }
      }
    }
  }

  // Reserve format info modules + dark module
  for (int i = 0; i <= 8; ++i) {
    if (i != 6) {
      m.SetFunc(8, i, false);
      m.SetFunc(i, 8, false);
    }
  }
  for (int i = 0; i < 8; ++i) {
    m.SetFunc(8, n - 1 - i, false);
  }
  for (int i = 0; i < 7; ++i) {
    m.SetFunc(n - 1 - i, 8, false);
  }
  m.SetFunc(n - 8, 8, true);

  // Version info for V >= 7
  if (m.version >= 7) {
    const uint32_t vbits = ComputeVersionBits(m.version);
    for (int i = 0; i < 18; ++i) {
      const bool dark = ((vbits >> i) & 1u) != 0;
      const int a = n - 11 + (i % 3);
      const int b = i / 3;
      m.SetFunc(a, b, dark);
      m.SetFunc(b, a, dark);
    }
  }
}

void DrawFormatBits(QrMatrix& m, int ec_level, int mask) {
  const int n = m.size;
  const uint32_t bits = ComputeFormatBits(ec_level, mask);
  auto bit = [&](int idx) -> bool { return ((bits >> idx) & 1u) != 0; };

  // Copy 1: horizontal (row 8, cols 0..5, 7, 8 -> bits 14..7)
  //         vertical (col 8, rows 7, 5..0 -> bits 6..0)
  for (int c = 0; c <= 5; ++c) {
    m.SetFunc(8, c, bit(14 - c));
  }
  m.SetFunc(8, 7, bit(8));
  m.SetFunc(8, 8, bit(7));
  m.SetFunc(7, 8, bit(6));
  for (int r = 5; r >= 0; --r) {
    m.SetFunc(r, 8, bit(r));
  }

  // Copy 2: vertical bottom-left (col 8, rows n-1..n-7 -> bits 14..8)
  //         horizontal top-right (row 8, cols n-8..n-1 -> bits 7..0)
  for (int i = 0; i < 7; ++i) {
    m.SetFunc(n - 1 - i, 8, bit(14 - i));
  }
  for (int i = 0; i < 8; ++i) {
    m.SetFunc(8, n - 8 + i, bit(7 - i));
  }
}

int ComputeMaskPenalty(const QrMatrix& m) {
  const int n = m.size;
  int penalty = 0;
  // Rule 1: 5+ consecutive same-color modules in rows/cols
  for (int r = 0; r < n; ++r) {
    int run = 1;
    for (int c = 1; c < n; ++c) {
      if (m.Get(r, c) == m.Get(r, c - 1)) {
        ++run;
      } else {
        if (run >= 5) penalty += 3 + (run - 5);
        run = 1;
      }
    }
    if (run >= 5) penalty += 3 + (run - 5);
  }
  for (int c = 0; c < n; ++c) {
    int run = 1;
    for (int r = 1; r < n; ++r) {
      if (m.Get(r, c) == m.Get(r - 1, c)) {
        ++run;
      } else {
        if (run >= 5) penalty += 3 + (run - 5);
        run = 1;
      }
    }
    if (run >= 5) penalty += 3 + (run - 5);
  }
  // Rule 2: 2x2 blocks of same color
  for (int r = 0; r < n - 1; ++r) {
    for (int c = 0; c < n - 1; ++c) {
      const uint8_t v = m.Get(r, c);
      if (v == m.Get(r, c + 1) && v == m.Get(r + 1, c) && v == m.Get(r + 1, c + 1)) {
        penalty += 3;
      }
    }
  }
  // Rule 4: dark ratio balance
  int dark = 0;
  for (uint8_t v : m.modules) {
    dark += (v != 0);
  }
  const int pct = (dark * 100) / (n * n);
  penalty += (std::abs(pct - 50) / 5) * 10;
  return penalty;
}

bool EncodeQrMatrix(const std::string& content, QrMatrix& out_matrix) {
  if (content.empty()) {
    return false;
  }
  // Choose smallest version (1..10) that fits Byte mode; prefer EC Level M, fall back to L.
  int chosen_version = 0;
  int chosen_ec = 1;  // M
  for (int ec_try : {1, 0}) {
    for (int v = 1; v <= kMaxQrVersion; ++v) {
      const auto spec = kEcTable[ec_try][v];
      const int data_cw = kTotalCodewords[v] - spec.ec_per_block * spec.num_blocks;
      const int count_bits = (v <= 9) ? 8 : 16;
      const size_t needed_bits = 4u + static_cast<size_t>(count_bits) + content.size() * 8u;
      if (needed_bits <= static_cast<size_t>(data_cw) * 8u) {
        chosen_version = v;
        chosen_ec = ec_try;
        break;
      }
    }
    if (chosen_version > 0) {
      break;
    }
  }
  if (chosen_version == 0) {
    return false;
  }

  const auto spec = kEcTable[chosen_ec][chosen_version];
  const int total_cw = kTotalCodewords[chosen_version];
  const int data_cw = total_cw - spec.ec_per_block * spec.num_blocks;

  // Build bit stream: Byte mode (0100) + char count + bytes + terminator + padding.
  std::vector<uint8_t> bits;
  bits.reserve(static_cast<size_t>(data_cw) * 8u);
  auto push_bits = [&](uint32_t val, int count) {
    for (int i = count - 1; i >= 0; --i) {
      bits.push_back(static_cast<uint8_t>((val >> i) & 1u));
    }
  };
  push_bits(0b0100u, 4);
  push_bits(static_cast<uint32_t>(content.size()), (chosen_version <= 9) ? 8 : 16);
  for (unsigned char ch : content) {
    push_bits(ch, 8);
  }
  const size_t data_bits = static_cast<size_t>(data_cw) * 8u;
  const size_t term = std::min<size_t>(4u, data_bits - bits.size());
  push_bits(0, static_cast<int>(term));
  while (bits.size() % 8 != 0) {
    bits.push_back(0);
  }
  static constexpr uint8_t kPad[2] = {0xECu, 0x11u};
  int pad_idx = 0;
  while (bits.size() < data_bits) {
    push_bits(kPad[pad_idx], 8);
    pad_idx ^= 1;
  }

  std::vector<uint8_t> data_bytes(static_cast<size_t>(data_cw), 0);
  for (int i = 0; i < data_cw; ++i) {
    uint8_t b = 0;
    for (int k = 0; k < 8; ++k) {
      b = static_cast<uint8_t>((b << 1) | bits[static_cast<size_t>(i * 8 + k)]);
    }
    data_bytes[static_cast<size_t>(i)] = b;
  }

  // Split into RS blocks and interleave.
  const int num_blocks = spec.num_blocks;
  const int short_len = data_cw / num_blocks;
  const int num_long = data_cw % num_blocks;
  const int num_short = num_blocks - num_long;

  std::vector<std::vector<uint8_t>> data_blocks(static_cast<size_t>(num_blocks));
  std::vector<std::vector<uint8_t>> ec_blocks(static_cast<size_t>(num_blocks));
  size_t offset = 0;
  for (int b = 0; b < num_blocks; ++b) {
    const int len = short_len + (b >= num_short ? 1 : 0);
    data_blocks[static_cast<size_t>(b)].assign(
        data_bytes.begin() + static_cast<ptrdiff_t>(offset),
        data_bytes.begin() + static_cast<ptrdiff_t>(offset + static_cast<size_t>(len)));
    offset += static_cast<size_t>(len);
    ec_blocks[static_cast<size_t>(b)] =
        RsComputeRemainder(data_blocks[static_cast<size_t>(b)], spec.ec_per_block);
  }

  std::vector<uint8_t> final_cw;
  final_cw.reserve(static_cast<size_t>(total_cw));
  const int max_data_len = short_len + (num_long > 0 ? 1 : 0);
  for (int i = 0; i < max_data_len; ++i) {
    for (int b = 0; b < num_blocks; ++b) {
      if (i < static_cast<int>(data_blocks[static_cast<size_t>(b)].size())) {
        final_cw.push_back(data_blocks[static_cast<size_t>(b)][static_cast<size_t>(i)]);
      }
    }
  }
  for (int i = 0; i < spec.ec_per_block; ++i) {
    for (int b = 0; b < num_blocks; ++b) {
      final_cw.push_back(ec_blocks[static_cast<size_t>(b)][static_cast<size_t>(i)]);
    }
  }

  QrMatrix base;
  base.Init(chosen_version);
  DrawFunctionPatterns(base);

  // Place data bits in zig-zag right-to-left 2-column strips.
  const int n = base.size;
  size_t bit_idx = 0;
  const size_t total_bits = final_cw.size() * 8u;
  bool upward = true;
  for (int right = n - 1; right >= 1; right -= 2) {
    if (right == 6) {
      right = 5;
    }
    for (int vert = 0; vert < n; ++vert) {
      const int r = upward ? (n - 1 - vert) : vert;
      for (int dx = 0; dx < 2; ++dx) {
        const int c = right - dx;
        if (!base.IsFunc(r, c)) {
          bool dark = false;
          if (bit_idx < total_bits) {
            dark = ((final_cw[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1u) != 0;
            ++bit_idx;
          }
          base.SetData(r, c, dark);
        }
      }
    }
    upward = !upward;
  }

  // Evaluate all 8 masks and choose minimum penalty.
  int best_penalty = std::numeric_limits<int>::max();
  QrMatrix best = base;
  for (int mask = 0; mask < 8; ++mask) {
    QrMatrix cand = base;
    for (int r = 0; r < n; ++r) {
      for (int c = 0; c < n; ++c) {
        if (!cand.IsFunc(r, c) && MaskBit(mask, r, c)) {
          cand.SetData(r, c, cand.Get(r, c) == 0);
        }
      }
    }
    DrawFormatBits(cand, chosen_ec, mask);
    const int p = ComputeMaskPenalty(cand);
    if (p < best_penalty) {
      best_penalty = p;
      best = std::move(cand);
    }
  }
  out_matrix = std::move(best);
  return true;
}

bool RenderQrMatrix(const QrMatrix& m, int out_w, int out_h, GrayscaleImage& out_image) {
  constexpr int kQuiet = 4;
  const int total_mod = m.size + 2 * kQuiet;
  out_image.width = out_w;
  out_image.height = out_h;
  out_image.pixels.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 255u);

  const int min_dim = std::min(out_w, out_h);
  const int scale = min_dim / total_mod;
  if (scale >= 1) {
    const int drawn = total_mod * scale;
    const int ox = (out_w - drawn) / 2;
    const int oy = (out_h - drawn) / 2;
    for (int r = 0; r < m.size; ++r) {
      for (int c = 0; c < m.size; ++c) {
        if (!m.Get(r, c)) {
          continue;
        }
        const int y0 = oy + (r + kQuiet) * scale;
        const int x0 = ox + (c + kQuiet) * scale;
        for (int dy = 0; dy < scale; ++dy) {
          uint8_t* row =
              out_image.pixels.data() + static_cast<size_t>(y0 + dy) * static_cast<size_t>(out_w);
          for (int dx = 0; dx < scale; ++dx) {
            row[x0 + dx] = 0u;
          }
        }
      }
    }
  } else {
    const int side = min_dim;
    const int ox = (out_w - side) / 2;
    const int oy = (out_h - side) / 2;
    for (int y = 0; y < side; ++y) {
      const int mr = (y * total_mod) / side - kQuiet;
      if (mr < 0 || mr >= m.size) continue;
      for (int x = 0; x < side; ++x) {
        const int mc = (x * total_mod) / side - kQuiet;
        if (mc >= 0 && mc < m.size && m.Get(mr, mc)) {
          out_image.pixels[static_cast<size_t>(oy + y) * static_cast<size_t>(out_w) +
                           static_cast<size_t>(ox + x)] = 0u;
        }
      }
    }
  }
  return true;
}

// --- QR Code Decoder ---

struct FinderCandidate {
  double x = 0.0;
  double y = 0.0;
  double module_size = 0.0;
  int count = 1;
};

uint8_t ComputeOtsuThreshold(const GrayscaleImage& img) {
  std::array<uint64_t, 256> hist{};
  for (uint8_t p : img.pixels) {
    ++hist[p];
  }
  const double total = static_cast<double>(img.pixels.size());
  double sum_all = 0.0;
  for (int i = 0; i < 256; ++i) {
    sum_all += static_cast<double>(i) * static_cast<double>(hist[static_cast<size_t>(i)]);
  }
  double w_b = 0.0;
  double sum_b = 0.0;
  double best_var = -1.0;
  int best_t = 128;
  for (int t = 0; t < 256; ++t) {
    w_b += static_cast<double>(hist[static_cast<size_t>(t)]);
    if (w_b <= 0.0) continue;
    const double w_f = total - w_b;
    if (w_f <= 0.0) break;
    sum_b += static_cast<double>(t) * static_cast<double>(hist[static_cast<size_t>(t)]);
    const double m_b = sum_b / w_b;
    const double m_f = (sum_all - sum_b) / w_f;
    const double var = w_b * w_f * (m_b - m_f) * (m_b - m_f);
    if (var > best_var) {
      best_var = var;
      best_t = t;
    }
  }
  return static_cast<uint8_t>(std::clamp(best_t, 16, 240));
}

bool CheckFinderRatio(const int runs[5]) {
  int total = 0;
  for (int i = 0; i < 5; ++i) {
    if (runs[i] <= 0) return false;
    total += runs[i];
  }
  if (total < 7) return false;
  const double mod = static_cast<double>(total) / 7.0;
  const double tol = mod * 0.55;
  return std::abs(runs[0] - mod) <= tol && std::abs(runs[1] - mod) <= tol &&
         std::abs(runs[2] - 3.0 * mod) <= 3.0 * tol && std::abs(runs[3] - mod) <= tol &&
         std::abs(runs[4] - mod) <= tol;
}

bool CrossCheckVertical(const std::vector<uint8_t>& bin,
                        int w,
                        int h,
                        int start_r,
                        int center_c,
                        int max_count,
                        double& out_center_r,
                        double& out_mod_size) {
  if (center_c < 0 || center_c >= w || start_r < 0 || start_r >= h) return false;
  auto is_dark = [&](int r, int c) { return bin[static_cast<size_t>(r * w + c)] != 0; };
  if (!is_dark(start_r, center_c)) return false;

  int counts[5] = {0, 0, 0, 0, 0};
  int r = start_r;
  while (r >= 0 && is_dark(r, center_c)) { ++counts[2]; --r; }
  if (r < 0) return false;
  while (r >= 0 && !is_dark(r, center_c) && counts[1] <= max_count) { ++counts[1]; --r; }
  if (r < 0 || counts[1] > max_count) return false;
  while (r >= 0 && is_dark(r, center_c) && counts[0] <= max_count) { ++counts[0]; --r; }
  if (counts[0] > max_count) return false;

  r = start_r + 1;
  while (r < h && is_dark(r, center_c)) { ++counts[2]; ++r; }
  if (r >= h) return false;
  while (r < h && !is_dark(r, center_c) && counts[3] <= max_count) { ++counts[3]; ++r; }
  if (r >= h || counts[3] > max_count) return false;
  while (r < h && is_dark(r, center_c) && counts[4] <= max_count) { ++counts[4]; ++r; }
  if (counts[4] > max_count) return false;

  if (!CheckFinderRatio(counts)) return false;
  out_center_r = static_cast<double>(r - counts[4] - counts[3]) - counts[2] / 2.0;
  out_mod_size = static_cast<double>(counts[0] + counts[1] + counts[2] + counts[3] + counts[4]) / 7.0;
  return true;
}

bool CrossCheckHorizontal(const std::vector<uint8_t>& bin,
                          int w,
                          int h,
                          int center_r,
                          int start_c,
                          int max_count,
                          double& out_center_c,
                          double& out_mod_size) {
  if (center_r < 0 || center_r >= h || start_c < 0 || start_c >= w) return false;
  auto is_dark = [&](int r, int c) { return bin[static_cast<size_t>(r * w + c)] != 0; };
  if (!is_dark(center_r, start_c)) return false;

  int counts[5] = {0, 0, 0, 0, 0};
  int c = start_c;
  while (c >= 0 && is_dark(center_r, c)) { ++counts[2]; --c; }
  if (c < 0) return false;
  while (c >= 0 && !is_dark(center_r, c) && counts[1] <= max_count) { ++counts[1]; --c; }
  if (c < 0 || counts[1] > max_count) return false;
  while (c >= 0 && is_dark(center_r, c) && counts[0] <= max_count) { ++counts[0]; --c; }
  if (counts[0] > max_count) return false;

  c = start_c + 1;
  while (c < w && is_dark(center_r, c)) { ++counts[2]; ++c; }
  if (c >= w) return false;
  while (c < w && !is_dark(center_r, c) && counts[3] <= max_count) { ++counts[3]; ++c; }
  if (c >= w || counts[3] > max_count) return false;
  while (c < w && is_dark(center_r, c) && counts[4] <= max_count) { ++counts[4]; ++c; }
  if (counts[4] > max_count) return false;

  if (!CheckFinderRatio(counts)) return false;
  out_center_c = static_cast<double>(c - counts[4] - counts[3]) - counts[2] / 2.0;
  out_mod_size = static_cast<double>(counts[0] + counts[1] + counts[2] + counts[3] + counts[4]) / 7.0;
  return true;
}

std::vector<FinderCandidate> FindFinderPatterns(const std::vector<uint8_t>& bin, int w, int h) {
  std::vector<FinderCandidate> centers;
  const int row_step = std::max(1, std::min(3, h / 120));
  for (int r = 0; r < h; r += row_step) {
    int runs[5] = {0, 0, 0, 0, 0};
    int state = 0;
    const uint8_t* row = bin.data() + static_cast<size_t>(r * w);
    for (int c = 0; c < w; ++c) {
      const bool dark = row[c] != 0;
      if (dark) {
        if ((state & 1) == 1) {
          ++state;
        }
        ++runs[state];
      } else {
        if ((state & 1) == 0) {
          if (state == 4) {
            if (CheckFinderRatio(runs)) {
              const double est_c = static_cast<double>(c - runs[4] - runs[3]) - runs[2] / 2.0;
              double v_r = 0.0, v_mod = 0.0;
              double h_c = 0.0, h_mod = 0.0;
              if (CrossCheckVertical(bin, w, h, r, static_cast<int>(est_c), runs[2], v_r, v_mod) &&
                  CrossCheckHorizontal(bin, w, h, static_cast<int>(v_r), static_cast<int>(est_c),
                                       runs[2], h_c, h_mod)) {
                const double mod = (v_mod + h_mod) * 0.5;
                bool merged = false;
                for (auto& existing : centers) {
                  if (std::abs(existing.x - h_c) <= mod * 1.5 &&
                      std::abs(existing.y - v_r) <= mod * 1.5 &&
                      std::abs(existing.module_size - mod) <= std::max(1.5, existing.module_size)) {
                    const double cnt = static_cast<double>(existing.count);
                    existing.x = (existing.x * cnt + h_c) / (cnt + 1.0);
                    existing.y = (existing.y * cnt + v_r) / (cnt + 1.0);
                    existing.module_size = (existing.module_size * cnt + mod) / (cnt + 1.0);
                    ++existing.count;
                    merged = true;
                    break;
                  }
                }
                if (!merged) {
                  centers.push_back({h_c, v_r, mod, 1});
                }
              }
            }
            runs[0] = runs[2];
            runs[1] = runs[3];
            runs[2] = runs[4];
            runs[3] = 1;
            runs[4] = 0;
            state = 3;
          } else {
            ++state;
            ++runs[state];
          }
        } else {
          ++runs[state];
        }
      }
    }
    if (state == 4 && CheckFinderRatio(runs)) {
      const double est_c = static_cast<double>(w - runs[4] - runs[3]) - runs[2] / 2.0;
      double v_r = 0.0, v_mod = 0.0;
      double h_c = 0.0, h_mod = 0.0;
      if (CrossCheckVertical(bin, w, h, r, static_cast<int>(est_c), runs[2], v_r, v_mod) &&
          CrossCheckHorizontal(bin, w, h, static_cast<int>(v_r), static_cast<int>(est_c),
                               runs[2], h_c, h_mod)) {
        const double mod = (v_mod + h_mod) * 0.5;
        bool merged = false;
        for (auto& existing : centers) {
          if (std::abs(existing.x - h_c) <= mod * 1.5 &&
              std::abs(existing.y - v_r) <= mod * 1.5) {
            const double cnt = static_cast<double>(existing.count);
            existing.x = (existing.x * cnt + h_c) / (cnt + 1.0);
            existing.y = (existing.y * cnt + v_r) / (cnt + 1.0);
            existing.module_size = (existing.module_size * cnt + mod) / (cnt + 1.0);
            ++existing.count;
            merged = true;
            break;
          }
        }
        if (!merged) {
          centers.push_back({h_c, v_r, mod, 1});
        }
      }
    }
  }
  std::sort(centers.begin(), centers.end(),
            [](const FinderCandidate& a, const FinderCandidate& b) { return a.count > b.count; });
  return centers;
}

bool DecodeQrBitsToPayload(const std::vector<uint8_t>& data_bytes,
                           int version,
                           std::string& out_text,
                           std::vector<uint8_t>& out_raw) {
  size_t bit_pos = 0;
  const size_t total_bits = data_bytes.size() * 8u;
  auto read_bits = [&](int count, uint32_t& out_val) -> bool {
    if (count < 0 || bit_pos + static_cast<size_t>(count) > total_bits) {
      return false;
    }
    uint32_t v = 0;
    for (int i = 0; i < count; ++i) {
      const uint8_t bit = (data_bytes[bit_pos >> 3] >> (7 - (bit_pos & 7))) & 1u;
      v = (v << 1) | bit;
      ++bit_pos;
    }
    out_val = v;
    return true;
  };

  out_text.clear();
  out_raw.clear();
  static constexpr char kAlnum[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

  while (bit_pos + 4 <= total_bits) {
    uint32_t mode = 0;
    if (!read_bits(4, mode)) break;
    if (mode == 0) {
      break;  // Terminator
    }
    if (mode == 0b0111u) {
      // ECI assignment: skip header
      uint32_t first = 0;
      if (!read_bits(8, first)) return false;
      if ((first & 0x80u) == 0) {
        // 1 byte
      } else if ((first & 0xC0u) == 0x80u) {
        uint32_t dummy = 0;
        if (!read_bits(8, dummy)) return false;
      } else if ((first & 0xE0u) == 0xC0u) {
        uint32_t dummy = 0;
        if (!read_bits(16, dummy)) return false;
      } else {
        return false;
      }
      continue;
    }
    if (mode == 0b0100u) {
      // Byte mode
      const int cc_bits = (version <= 9) ? 8 : 16;
      uint32_t count = 0;
      if (!read_bits(cc_bits, count)) return false;
      for (uint32_t i = 0; i < count; ++i) {
        uint32_t byte_val = 0;
        if (!read_bits(8, byte_val)) return false;
        out_raw.push_back(static_cast<uint8_t>(byte_val));
        out_text.push_back(static_cast<char>(byte_val));
      }
    } else if (mode == 0b0001u) {
      // Numeric mode
      const int cc_bits = (version <= 9) ? 10 : 12;
      uint32_t count = 0;
      if (!read_bits(cc_bits, count)) return false;
      while (count >= 3) {
        uint32_t v = 0;
        if (!read_bits(10, v) || v >= 1000) return false;
        char buf[4] = {static_cast<char>('0' + (v / 100)),
                       static_cast<char>('0' + ((v / 10) % 10)),
                       static_cast<char>('0' + (v % 10)), 0};
        out_text.append(buf, 3);
        out_raw.insert(out_raw.end(), buf, buf + 3);
        count -= 3;
      }
      if (count == 2) {
        uint32_t v = 0;
        if (!read_bits(7, v) || v >= 100) return false;
        char buf[2] = {static_cast<char>('0' + (v / 10)), static_cast<char>('0' + (v % 10))};
        out_text.append(buf, 2);
        out_raw.insert(out_raw.end(), buf, buf + 2);
      } else if (count == 1) {
        uint32_t v = 0;
        if (!read_bits(4, v) || v >= 10) return false;
        const char ch = static_cast<char>('0' + v);
        out_text.push_back(ch);
        out_raw.push_back(static_cast<uint8_t>(ch));
      }
    } else if (mode == 0b0010u) {
      // Alphanumeric mode
      const int cc_bits = (version <= 9) ? 9 : 11;
      uint32_t count = 0;
      if (!read_bits(cc_bits, count)) return false;
      while (count >= 2) {
        uint32_t v = 0;
        if (!read_bits(11, v) || v >= 45 * 45) return false;
        const char c0 = kAlnum[v / 45];
        const char c1 = kAlnum[v % 45];
        out_text.push_back(c0);
        out_text.push_back(c1);
        out_raw.push_back(static_cast<uint8_t>(c0));
        out_raw.push_back(static_cast<uint8_t>(c1));
        count -= 2;
      }
      if (count == 1) {
        uint32_t v = 0;
        if (!read_bits(6, v) || v >= 45) return false;
        const char c0 = kAlnum[v];
        out_text.push_back(c0);
        out_raw.push_back(static_cast<uint8_t>(c0));
      }
    } else {
      return false;
    }
  }
  return !out_raw.empty();
}

int PopCount32(uint32_t x) {
  int c = 0;
  while (x) {
    x &= (x - 1);
    ++c;
  }
  return c;
}

bool DecodeFormatInfo(uint32_t raw_bits_a, uint32_t raw_bits_b, int& out_ec, int& out_mask) {
  int best_dist = 4;
  int best_ec = -1;
  int best_mask = -1;
  for (int ec = 0; ec < 4; ++ec) {
    for (int mask = 0; mask < 8; ++mask) {
      const uint32_t expected = ComputeFormatBits(ec, mask);
      const int d_a = PopCount32(raw_bits_a ^ expected);
      const int d_b = PopCount32(raw_bits_b ^ expected);
      const int d = std::min(d_a, d_b);
      if (d < best_dist) {
        best_dist = d;
        best_ec = ec;
        best_mask = mask;
      }
    }
  }
  if (best_dist > 3 || best_ec < 0) {
    return false;
  }
  out_ec = best_ec;
  out_mask = best_mask;
  return true;
}

bool TryDecodeQrFromMatrix(const QrMatrix& sampled,
                           std::string& out_text,
                           std::vector<uint8_t>& out_raw) {
  const int v = sampled.version;
  if (v < 1 || v > kMaxQrVersion) {
    return false;
  }
  const int n = sampled.size;

  // Read both copies of 15-bit format info.
  uint32_t fmt_a = 0;
  for (int c = 0; c <= 5; ++c) fmt_a = (fmt_a << 1) | sampled.Get(8, c);
  fmt_a = (fmt_a << 1) | sampled.Get(8, 7);
  fmt_a = (fmt_a << 1) | sampled.Get(8, 8);
  fmt_a = (fmt_a << 1) | sampled.Get(7, 8);
  for (int r = 5; r >= 0; --r) fmt_a = (fmt_a << 1) | sampled.Get(r, 8);

  uint32_t fmt_b = 0;
  for (int i = 0; i < 7; ++i) fmt_b = (fmt_b << 1) | sampled.Get(n - 1 - i, 8);
  for (int i = 0; i < 8; ++i) fmt_b = (fmt_b << 1) | sampled.Get(8, n - 8 + i);

  int ec_level = 0;
  int mask = 0;
  if (!DecodeFormatInfo(fmt_a, fmt_b, ec_level, mask)) {
    return false;
  }

  QrMatrix func_mask;
  func_mask.Init(v);
  DrawFunctionPatterns(func_mask);

  const int total_cw = kTotalCodewords[v];
  std::vector<uint8_t> raw_cw(static_cast<size_t>(total_cw), 0);
  size_t bit_idx = 0;
  const size_t total_bits = static_cast<size_t>(total_cw) * 8u;
  bool upward = true;
  for (int right = n - 1; right >= 1; right -= 2) {
    if (right == 6) {
      right = 5;
    }
    for (int vert = 0; vert < n; ++vert) {
      const int r = upward ? (n - 1 - vert) : vert;
      for (int dx = 0; dx < 2; ++dx) {
        const int c = right - dx;
        if (!func_mask.IsFunc(r, c) && bit_idx < total_bits) {
          uint8_t b = sampled.Get(r, c) ? 1u : 0u;
          if (MaskBit(mask, r, c)) {
            b ^= 1u;
          }
          raw_cw[bit_idx >> 3] = static_cast<uint8_t>((raw_cw[bit_idx >> 3] << 1) | b);
          ++bit_idx;
        }
      }
    }
    upward = !upward;
  }

  // De-interleave RS blocks and run Reed-Solomon error correction.
  const auto spec = kEcTable[ec_level][v];
  const int num_blocks = spec.num_blocks;
  const int data_cw = total_cw - spec.ec_per_block * num_blocks;
  const int short_len = data_cw / num_blocks;
  const int num_long = data_cw % num_blocks;
  const int num_short = num_blocks - num_long;

  std::vector<std::vector<uint8_t>> blocks(static_cast<size_t>(num_blocks));
  for (int b = 0; b < num_blocks; ++b) {
    const int dlen = short_len + (b >= num_short ? 1 : 0);
    blocks[static_cast<size_t>(b)].resize(static_cast<size_t>(dlen + spec.ec_per_block), 0);
  }
  size_t cw_pos = 0;
  const int max_dlen = short_len + (num_long > 0 ? 1 : 0);
  for (int i = 0; i < max_dlen; ++i) {
    for (int b = 0; b < num_blocks; ++b) {
      const int dlen = short_len + (b >= num_short ? 1 : 0);
      if (i < dlen && cw_pos < raw_cw.size()) {
        blocks[static_cast<size_t>(b)][static_cast<size_t>(i)] = raw_cw[cw_pos++];
      }
    }
  }
  for (int i = 0; i < spec.ec_per_block; ++i) {
    for (int b = 0; b < num_blocks; ++b) {
      const int dlen = short_len + (b >= num_short ? 1 : 0);
      if (cw_pos < raw_cw.size()) {
        blocks[static_cast<size_t>(b)][static_cast<size_t>(dlen + i)] = raw_cw[cw_pos++];
      }
    }
  }

  std::vector<uint8_t> corrected_data;
  corrected_data.reserve(static_cast<size_t>(data_cw));
  for (int b = 0; b < num_blocks; ++b) {
    if (!RsCorrectBlock(blocks[static_cast<size_t>(b)], spec.ec_per_block)) {
      return false;
    }
    const int dlen = short_len + (b >= num_short ? 1 : 0);
    corrected_data.insert(corrected_data.end(), blocks[static_cast<size_t>(b)].begin(),
                          blocks[static_cast<size_t>(b)].begin() + dlen);
  }

  return DecodeQrBitsToPayload(corrected_data, v, out_text, out_raw);
}

bool DecodeQrCode(const GrayscaleImage& img, BarcodeData& out_data) {
  if (!img.IsValid() || img.width < 21 || img.height < 21) {
    return false;
  }
  const int w = img.width;
  const int h = img.height;
  const uint8_t thresh = ComputeOtsuThreshold(img);
  std::vector<uint8_t> bin(img.pixels.size(), 0);
  for (size_t i = 0; i < img.pixels.size(); ++i) {
    bin[i] = (img.pixels[i] < thresh) ? 1u : 0u;
  }

  const auto centers = FindFinderPatterns(bin, w, h);
  if (centers.size() < 3) {
    return false;
  }

  // Test top finder triples (up to first 6 candidates).
  const size_t limit = std::min<size_t>(centers.size(), 6);
  for (size_t i = 0; i < limit; ++i) {
    for (size_t j = i + 1; j < limit; ++j) {
      for (size_t k = j + 1; k < limit; ++k) {
        const FinderCandidate pts[3] = {centers[i], centers[j], centers[k]};
        auto dist2 = [](const FinderCandidate& a, const FinderCandidate& b) {
          const double dx = a.x - b.x;
          const double dy = a.y - b.y;
          return dx * dx + dy * dy;
        };
        const double d01 = dist2(pts[0], pts[1]);
        const double d12 = dist2(pts[1], pts[2]);
        const double d20 = dist2(pts[2], pts[0]);
        int tl_idx = 0, a_idx = 1, b_idx = 2;
        if (d01 >= d12 && d01 >= d20) {
          tl_idx = 2; a_idx = 0; b_idx = 1;
        } else if (d12 >= d01 && d12 >= d20) {
          tl_idx = 0; a_idx = 1; b_idx = 2;
        } else {
          tl_idx = 1; a_idx = 0; b_idx = 2;
        }
        const auto& tl = pts[tl_idx];
        auto tr = pts[a_idx];
        auto bl = pts[b_idx];
        // Cross product (tr - tl) x (bl - tl) must be > 0 in screen coords (x right, y down).
        const double cross = (tr.x - tl.x) * (bl.y - tl.y) - (tr.y - tl.y) * (bl.x - tl.x);
        if (cross < 0.0) {
          std::swap(tr, bl);
        }

        const double mod_est = (tl.module_size + tr.module_size + bl.module_size) / 3.0;
        if (mod_est < 0.8) continue;
        const double dist_tr = std::hypot(tr.x - tl.x, tr.y - tl.y);
        const double dist_bl = std::hypot(bl.x - tl.x, bl.y - tl.y);
        const double avg_span = (dist_tr + dist_bl) * 0.5;
        const int est_dim = static_cast<int>(std::lround(avg_span / mod_est)) + 7;
        const int est_ver = std::clamp((est_dim - 17 + 2) / 4, 1, kMaxQrVersion);

        // Try est_ver, and +/- 1 in case of rounding.
        for (int dv : {0, -1, 1}) {
          const int v = est_ver + dv;
          if (v < 1 || v > kMaxQrVersion) continue;
          const int n = 4 * v + 17;
          const double span_mod = static_cast<double>(n - 7);
          // Affine mapping from module coords (c, r) to image coords (x, y):
          // Finder centers are at (3.5, 3.5), (n - 3.5, 3.5), (3.5, n - 3.5).
          const double ux = (tr.x - tl.x) / span_mod;
          const double uy = (tr.y - tl.y) / span_mod;
          const double vx = (bl.x - tl.x) / span_mod;
          const double vy = (bl.y - tl.y) / span_mod;

          QrMatrix sampled;
          sampled.Init(v);
          for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
              const double mc = static_cast<double>(c) + 0.5 - 3.5;
              const double mr = static_cast<double>(r) + 0.5 - 3.5;
              const int px = static_cast<int>(std::lround(tl.x + mc * ux + mr * vx));
              const int py = static_cast<int>(std::lround(tl.y + mc * uy + mr * vy));
              if (px >= 0 && px < w && py >= 0 && py < h) {
                sampled.SetData(r, c, bin[static_cast<size_t>(py * w + px)] != 0);
              }
            }
          }

          std::string text;
          std::vector<uint8_t> raw;
          if (TryDecodeQrFromMatrix(sampled, text, raw)) {
            out_data.format = BarcodeFormat::QrCode;
            out_data.text = std::move(text);
            out_data.raw_bytes = std::move(raw);
            // Compute bounding box from the 4 corners of the QR grid.
            const double corners_c[4] = {0.0, static_cast<double>(n), 0.0, static_cast<double>(n)};
            const double corners_r[4] = {0.0, 0.0, static_cast<double>(n), static_cast<double>(n)};
            double min_x = w, min_y = h, max_x = 0, max_y = 0;
            for (int ci = 0; ci < 4; ++ci) {
              const double x = tl.x + (corners_c[ci] - 3.5) * ux + (corners_r[ci] - 3.5) * vx;
              const double y = tl.y + (corners_c[ci] - 3.5) * uy + (corners_r[ci] - 3.5) * vy;
              min_x = std::min(min_x, x);
              min_y = std::min(min_y, y);
              max_x = std::max(max_x, x);
              max_y = std::max(max_y, y);
            }
            min_x = std::clamp(min_x, 0.0, static_cast<double>(w));
            min_y = std::clamp(min_y, 0.0, static_cast<double>(h));
            max_x = std::clamp(max_x, min_x, static_cast<double>(w));
            max_y = std::clamp(max_y, min_y, static_cast<double>(h));
            out_data.bounds = {min_x, min_y, max_x - min_x, max_y - min_y};
            return true;
          }
        }
      }
    }
  }
  return false;
}

}  // namespace qr

// ===========================================================================
// 2. Code 128 (ISO/IEC 15417) — Encoder & Decoder
// ===========================================================================

namespace code128 {

// Standard Code 128 patterns: 106 symbols of 6 bar/space widths (sum = 11),
// plus symbol 106 Stop (7 widths: 2,3,3,1,1,1,2, sum = 13).
constexpr uint8_t kPatterns[106][6] = {
    {2,1,2,2,2,2},{2,2,2,1,2,2},{2,2,2,2,2,1},{1,2,1,2,2,3},{1,2,1,3,2,2},
    {1,3,1,2,2,2},{1,2,2,2,1,3},{1,2,2,3,1,2},{1,3,2,2,1,2},{2,2,1,2,1,3},
    {2,2,1,3,1,2},{2,3,1,2,1,2},{1,1,2,2,3,2},{1,2,2,1,3,2},{1,2,2,2,3,1},
    {1,1,3,2,2,2},{1,2,3,1,2,2},{1,2,3,2,2,1},{2,2,3,2,1,1},{2,2,1,1,3,2},
    {2,2,1,2,3,1},{2,1,3,2,1,2},{2,2,3,1,1,2},{3,1,2,1,3,1},{3,1,1,2,2,2},
    {3,2,1,1,2,2},{3,2,1,2,2,1},{3,1,2,2,1,2},{3,2,2,1,1,2},{3,2,2,2,1,1},
    {2,1,2,1,2,3},{2,1,2,3,2,1},{2,3,2,1,2,1},{1,1,1,3,2,3},{1,3,1,1,2,3},
    {1,3,1,3,2,1},{1,1,2,3,1,3},{1,3,2,1,1,3},{1,3,2,3,1,1},{2,1,1,3,1,3},
    {2,3,1,1,1,3},{2,3,1,3,1,1},{1,1,2,1,3,3},{1,1,2,3,3,1},{1,3,2,1,3,1},
    {1,1,3,1,2,3},{1,1,3,3,2,1},{1,3,3,1,2,1},{3,1,3,1,2,1},{2,1,1,3,3,1},
    {2,3,1,1,3,1},{2,1,3,1,1,3},{2,1,3,3,1,1},{2,1,3,1,3,1},{3,1,1,1,2,3},
    {3,1,1,3,2,1},{3,3,1,1,2,1},{3,1,2,1,1,3},{3,1,2,3,1,1},{3,3,2,1,1,1},
    {3,1,4,1,1,1},{2,2,1,4,1,1},{4,3,1,1,1,1},{1,1,1,2,2,4},{1,1,1,4,2,2},
    {1,2,1,1,2,4},{1,2,1,4,2,1},{1,4,1,1,2,2},{1,4,1,2,2,1},{1,1,2,2,1,4},
    {1,1,2,4,1,2},{1,2,2,1,1,4},{1,2,2,4,1,1},{1,4,2,1,1,2},{1,4,2,2,1,1},
    {2,4,1,2,1,1},{2,2,1,1,1,4},{4,1,3,1,1,1},{2,4,1,1,1,2},{1,3,4,1,1,1},
    {1,1,1,2,4,2},{1,2,1,1,4,2},{1,2,1,2,4,1},{1,1,4,2,1,2},{1,2,4,1,1,2},
    {1,2,4,2,1,1},{4,1,1,2,1,2},{4,2,1,1,1,2},{4,2,1,2,1,1},{2,1,2,1,4,1},
    {2,1,4,1,2,1},{4,1,2,1,2,1},{1,1,1,1,4,3},{1,1,1,3,4,1},{1,3,1,1,4,1},
    {1,1,4,1,1,3},{1,1,4,3,1,1},{4,1,1,1,1,3},{4,1,1,3,1,1},{1,1,3,1,4,1},
    {1,1,4,1,3,1},{3,1,1,1,4,1},{4,1,1,1,3,1},{2,1,1,4,1,2},{2,1,1,2,1,4},
    {2,1,1,2,3,2},
};
constexpr uint8_t kStopPattern[7] = {2, 3, 3, 1, 1, 1, 2};

bool Encode(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (content.empty()) return false;
  for (unsigned char ch : content) {
    if (ch < 32 || ch > 126) return false;
  }
  std::vector<int> codes;
  // Check if all digits and even length >= 4 -> Code C
  bool all_digits = true;
  for (unsigned char ch : content) {
    if (!std::isdigit(ch)) {
      all_digits = false;
      break;
    }
  }
  if (all_digits && content.size() >= 4 && (content.size() % 2 == 0)) {
    codes.push_back(105);  // Start C
    for (size_t i = 0; i < content.size(); i += 2) {
      codes.push_back((content[i] - '0') * 10 + (content[i + 1] - '0'));
    }
  } else {
    codes.push_back(104);  // Start B
    for (unsigned char ch : content) {
      codes.push_back(static_cast<int>(ch) - 32);
    }
  }
  int checksum = codes[0];
  for (size_t i = 1; i < codes.size(); ++i) {
    checksum += static_cast<int>(i) * codes[i];
  }
  codes.push_back(checksum % 103);

  out_modules.clear();
  for (int code : codes) {
    bool dark = true;
    for (int k = 0; k < 6; ++k) {
      AppendRun(out_modules, dark, kPatterns[code][k]);
      dark = !dark;
    }
  }
  bool dark = true;
  for (int k = 0; k < 7; ++k) {
    AppendRun(out_modules, dark, kStopPattern[k]);
    dark = !dark;
  }
  return true;
}

int MatchSymbol(const int* runs, double& out_err) {
  int sum = 0;
  for (int k = 0; k < 6; ++k) sum += runs[k];
  if (sum <= 0) return -1;
  double norm[6];
  for (int k = 0; k < 6; ++k) {
    norm[k] = static_cast<double>(runs[k]) * 11.0 / static_cast<double>(sum);
  }
  int best = -1;
  double best_err = 2.4;
  for (int sym = 0; sym < 106; ++sym) {
    double err = 0.0;
    double max_single = 0.0;
    for (int k = 0; k < 6; ++k) {
      const double d = std::abs(norm[k] - static_cast<double>(kPatterns[sym][k]));
      err += d;
      max_single = std::max(max_single, d);
    }
    if (max_single <= 0.72 && err < best_err) {
      best_err = err;
      best = sym;
    }
  }
  out_err = best_err;
  return best;
}

bool MatchesStop(const int* runs) {
  int sum = 0;
  for (int k = 0; k < 7; ++k) sum += runs[k];
  if (sum <= 0) return false;
  double err = 0.0;
  for (int k = 0; k < 7; ++k) {
    const double d = std::abs(static_cast<double>(runs[k]) * 13.0 / static_cast<double>(sum) -
                              static_cast<double>(kStopPattern[k]));
    if (d > 0.75) return false;
    err += d;
  }
  return err < 2.8;
}

bool DecodeFromRuns(const std::vector<int>& runs,
                    const std::vector<int>& starts,
                    bool first_is_dark,
                    std::string& out_text,
                    int& out_x0,
                    int& out_x1) {
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  for (size_t i = first_bar; i + 19 <= n; i += 2) {
    double err = 0.0;
    const int start_sym = MatchSymbol(&runs[i], err);
    if (start_sym < 103 || start_sym > 105) continue;

    std::vector<int> codes;
    codes.push_back(start_sym);
    size_t pos = i + 6;
    bool found_stop = false;
    while (pos + 7 <= n) {
      if (MatchesStop(&runs[pos])) {
        found_stop = true;
        break;
      }
      if (pos + 6 > n) break;
      double sym_err = 0.0;
      const int sym = MatchSymbol(&runs[pos], sym_err);
      if (sym < 0 || sym >= 103) break;
      codes.push_back(sym);
      pos += 6;
    }
    if (!found_stop || codes.size() < 3) continue;

    // Verify Mod-103 checksum (last code before Stop).
    const int expected_check = codes.back();
    codes.pop_back();
    int checksum = codes[0];
    for (size_t k = 1; k < codes.size(); ++k) {
      checksum += static_cast<int>(k) * codes[k];
    }
    if ((checksum % 103) != expected_check) continue;

    // Decode payload from codes[1..end].
    int mode = (start_sym == 103) ? 0 : (start_sym == 104 ? 1 : 2);  // 0=A, 1=B, 2=C
    bool shift_next = false;
    std::string text;
    for (size_t k = 1; k < codes.size(); ++k) {
      const int c = codes[k];
      int active = mode;
      if (shift_next) {
        active = (mode == 0) ? 1 : 0;
        shift_next = false;
      }
      if (active == 2) {
        if (c == 100) { mode = 1; continue; }
        if (c == 101) { mode = 0; continue; }
        if (c == 102) { continue; }
        if (c < 100) {
          text.push_back(static_cast<char>('0' + (c / 10)));
          text.push_back(static_cast<char>('0' + (c % 10)));
        }
      } else {
        if (c == 98) { shift_next = true; continue; }
        if (c == 99) { mode = 2; continue; }
        if (c == 100 && active == 0) { mode = 1; continue; }
        if (c == 101 && active == 1) { mode = 0; continue; }
        if (c >= 95) continue;
        if (active == 0) {
          if (c < 64) text.push_back(static_cast<char>(c + 32));
          else text.push_back(static_cast<char>(c - 64));
        } else {
          text.push_back(static_cast<char>(c + 32));
        }
      }
    }
    if (!text.empty()) {
      out_text = std::move(text);
      out_x0 = starts[i];
      out_x1 = starts[pos + 6] + runs[pos + 6];
      return true;
    }
  }
  return false;
}

}  // namespace code128

// ===========================================================================
// 3. EAN-13 / UPC-A / EAN-8 — Encoder & Decoder
// ===========================================================================

namespace ean {

constexpr const char* kLCode[10] = {
    "0001101","0011001","0010011","0111101","0100011",
    "0110001","0101111","0111011","0110111","0001011",
};
constexpr const char* kGCode[10] = {
    "0100111","0110011","0011011","0100001","0011101",
    "0111001","0000101","0010001","0001001","0010111",
};
constexpr const char* kRCode[10] = {
    "1110010","1100110","1101100","1000010","1011100",
    "1001110","1010000","1000100","1001000","1110100",
};
// Parity patterns for first digit of EAN-13 (0=L, 1=G).
constexpr uint8_t kParity[10] = {
    0b000000, 0b001011, 0b001101, 0b001110, 0b010011,
    0b011001, 0b011100, 0b010101, 0b010110, 0b011010,
};

// Normalized 4-run widths for L/R codes (sum = 7).
constexpr uint8_t kDigitRuns[10][4] = {
    {3,2,1,1},{2,2,2,1},{2,1,2,2},{1,4,1,1},{1,1,3,2},
    {1,2,3,1},{1,1,1,4},{1,3,1,2},{1,2,1,3},{3,1,1,2},
};

int ComputeEanCheckDigit(const std::string& digits) {
  int sum = 0;
  const bool even_len = (digits.size() % 2 == 0);
  for (size_t i = 0; i < digits.size(); ++i) {
    const int d = digits[i] - '0';
    const int weight = ((i % 2 == 0) == even_len) ? 1 : 3;
    sum += d * weight;
  }
  return (10 - (sum % 10)) % 10;
}

bool AllDigits(const std::string& s) {
  if (s.empty()) return false;
  for (unsigned char ch : s) {
    if (!std::isdigit(ch)) return false;
  }
  return true;
}

bool EncodeEan13(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (!AllDigits(content)) return false;
  std::string digits = content;
  if (digits.size() == 12) {
    digits.push_back(static_cast<char>('0' + ComputeEanCheckDigit(digits)));
  } else if (digits.size() == 13) {
    if ((digits[12] - '0') != ComputeEanCheckDigit(digits.substr(0, 12))) {
      return false;
    }
  } else {
    return false;
  }
  out_modules.clear();
  AppendBitString(out_modules, "101");
  const uint8_t parity = kParity[digits[0] - '0'];
  for (int i = 0; i < 6; ++i) {
    const int d = digits[static_cast<size_t>(i + 1)] - '0';
    const bool use_g = ((parity >> (5 - i)) & 1u) != 0;
    AppendBitString(out_modules, use_g ? kGCode[d] : kLCode[d]);
  }
  AppendBitString(out_modules, "01010");
  for (int i = 7; i < 13; ++i) {
    AppendBitString(out_modules, kRCode[digits[static_cast<size_t>(i)] - '0']);
  }
  AppendBitString(out_modules, "101");
  return true;
}

bool EncodeUpcA(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (!AllDigits(content)) return false;
  if (content.size() != 11 && content.size() != 12) return false;
  return EncodeEan13("0" + content, out_modules);
}

bool EncodeEan8(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (!AllDigits(content)) return false;
  std::string digits = content;
  if (digits.size() == 7) {
    digits.push_back(static_cast<char>('0' + ComputeEanCheckDigit(digits)));
  } else if (digits.size() == 8) {
    if ((digits[7] - '0') != ComputeEanCheckDigit(digits.substr(0, 7))) {
      return false;
    }
  } else {
    return false;
  }
  out_modules.clear();
  AppendBitString(out_modules, "101");
  for (int i = 0; i < 4; ++i) {
    AppendBitString(out_modules, kLCode[digits[static_cast<size_t>(i)] - '0']);
  }
  AppendBitString(out_modules, "01010");
  for (int i = 4; i < 8; ++i) {
    AppendBitString(out_modules, kRCode[digits[static_cast<size_t>(i)] - '0']);
  }
  AppendBitString(out_modules, "101");
  return true;
}

bool MatchGuard3(const int* r, double& mod) {
  const int sum = r[0] + r[1] + r[2];
  if (sum < 3) return false;
  mod = static_cast<double>(sum) / 3.0;
  for (int k = 0; k < 3; ++k) {
    if (std::abs(static_cast<double>(r[k]) - mod) > mod * 0.65) return false;
  }
  return true;
}

bool MatchCenterGuard5(const int* r, double mod) {
  for (int k = 0; k < 5; ++k) {
    if (std::abs(static_cast<double>(r[k]) - mod) > mod * 0.75) return false;
  }
  return true;
}

// Decodes a 4-run digit. Returns 0..9 for L/R, 10..19 for G (reversed L), or -1.
int MatchEanDigit(const int* r, bool allow_g) {
  const int sum = r[0] + r[1] + r[2] + r[3];
  if (sum <= 0) return -1;
  double norm[4];
  for (int k = 0; k < 4; ++k) norm[k] = static_cast<double>(r[k]) * 7.0 / static_cast<double>(sum);
  int best = -1;
  double best_err = 1.6;
  for (int d = 0; d < 10; ++d) {
    double err_l = 0.0;
    double max_l = 0.0;
    for (int k = 0; k < 4; ++k) {
      const double diff = std::abs(norm[k] - static_cast<double>(kDigitRuns[d][k]));
      err_l += diff;
      max_l = std::max(max_l, diff);
    }
    if (max_l <= 0.65 && err_l < best_err) {
      best_err = err_l;
      best = d;
    }
    if (allow_g) {
      double err_g = 0.0;
      double max_g = 0.0;
      for (int k = 0; k < 4; ++k) {
        const double diff = std::abs(norm[k] - static_cast<double>(kDigitRuns[d][3 - k]));
        err_g += diff;
        max_g = std::max(max_g, diff);
      }
      if (max_g <= 0.65 && err_g < best_err) {
        best_err = err_g;
        best = 10 + d;
      }
    }
  }
  return best;
}

bool DecodeEan13FromRuns(const std::vector<int>& runs,
                         const std::vector<int>& starts,
                         bool first_is_dark,
                         std::string& out_digits,
                         int& out_x0,
                         int& out_x1) {
  // EAN-13 has 3 + 24 + 5 + 24 + 3 = 59 runs.
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  for (size_t i = first_bar; i + 59 <= n; i += 2) {
    double mod = 0.0;
    if (!MatchGuard3(&runs[i], mod)) continue;
    if (!MatchCenterGuard5(&runs[i + 27], mod)) continue;
    double end_mod = 0.0;
    if (!MatchGuard3(&runs[i + 56], end_mod)) continue;
    if (std::abs(end_mod - mod) > mod * 0.5) continue;

    uint8_t parity = 0;
    std::string body(12, '0');
    bool ok = true;
    for (int d = 0; d < 6; ++d) {
      const int m = MatchEanDigit(&runs[i + 3 + static_cast<size_t>(d) * 4], true);
      if (m < 0) { ok = false; break; }
      parity = static_cast<uint8_t>((parity << 1) | (m >= 10 ? 1u : 0u));
      body[static_cast<size_t>(d)] = static_cast<char>('0' + (m % 10));
    }
    if (!ok) continue;

    int first_digit = -1;
    for (int p = 0; p < 10; ++p) {
      if (kParity[p] == parity) {
        first_digit = p;
        break;
      }
    }
    if (first_digit < 0) continue;

    for (int d = 0; d < 6; ++d) {
      const int m = MatchEanDigit(&runs[i + 32 + static_cast<size_t>(d) * 4], false);
      if (m < 0) { ok = false; break; }
      body[static_cast<size_t>(6 + d)] = static_cast<char>('0' + m);
    }
    if (!ok) continue;

    const std::string full = std::string(1, static_cast<char>('0' + first_digit)) + body;
    if ((full[12] - '0') != ComputeEanCheckDigit(full.substr(0, 12))) continue;

    out_digits = full;
    out_x0 = starts[i];
    out_x1 = starts[i + 58] + runs[i + 58];
    return true;
  }
  return false;
}

bool DecodeEan8FromRuns(const std::vector<int>& runs,
                        const std::vector<int>& starts,
                        bool first_is_dark,
                        std::string& out_digits,
                        int& out_x0,
                        int& out_x1) {
  // EAN-8 has 3 + 16 + 5 + 16 + 3 = 43 runs.
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  for (size_t i = first_bar; i + 43 <= n; i += 2) {
    double mod = 0.0;
    if (!MatchGuard3(&runs[i], mod)) continue;
    if (!MatchCenterGuard5(&runs[i + 19], mod)) continue;
    double end_mod = 0.0;
    if (!MatchGuard3(&runs[i + 40], end_mod)) continue;
    if (std::abs(end_mod - mod) > mod * 0.5) continue;

    std::string full(8, '0');
    bool ok = true;
    for (int d = 0; d < 4; ++d) {
      const int m = MatchEanDigit(&runs[i + 3 + static_cast<size_t>(d) * 4], false);
      if (m < 0) { ok = false; break; }
      full[static_cast<size_t>(d)] = static_cast<char>('0' + m);
    }
    if (!ok) continue;
    for (int d = 0; d < 4; ++d) {
      const int m = MatchEanDigit(&runs[i + 24 + static_cast<size_t>(d) * 4], false);
      if (m < 0) { ok = false; break; }
      full[static_cast<size_t>(4 + d)] = static_cast<char>('0' + m);
    }
    if (!ok) continue;
    if ((full[7] - '0') != ComputeEanCheckDigit(full.substr(0, 7))) continue;

    out_digits = full;
    out_x0 = starts[i];
    out_x1 = starts[i + 42] + runs[i + 42];
    return true;
  }
  return false;
}

}  // namespace ean

// ===========================================================================
// 4. Code 39, Code 93, ITF, Codabar — Encoders & Decoders
// ===========================================================================

namespace linear1d {

struct Code39Entry {
  char ch;
  const char* pattern;  // 9 elements: 'n'=1, 'w'=3 (alternating bar/space)
};

constexpr Code39Entry kCode39[] = {
    {'0',"nnnwwnwnn"},{'1',"wnnwnnnnw"},{'2',"nnwwnnnnw"},{'3',"wnwwnnnnn"},
    {'4',"nnnwwnnnw"},{'5',"wnnwwnnnn"},{'6',"nnwwwnnnn"},{'7',"nnnwnnwnw"},
    {'8',"wnnwnnwnn"},{'9',"nnwwnnwnn"},{'A',"wnnnnwnnw"},{'B',"nnwnnwnnw"},
    {'C',"wnwnnwnnn"},{'D',"nnnnwwnnw"},{'E',"wnnnwwnnn"},{'F',"nnwnwwnnn"},
    {'G',"nnnnnwwnw"},{'H',"wnnnnwwnn"},{'I',"nnwnnwwnn"},{'J',"nnnnwwwnn"},
    {'K',"wnnnnnnww"},{'L',"nnwnnnnww"},{'M',"wnwnnnnwn"},{'N',"nnnnwnnww"},
    {'O',"wnnnwnnwn"},{'P',"nnwnwnnwn"},{'Q',"nnnnnnwww"},{'R',"wnnnnnwwn"},
    {'S',"nnwnnnwwn"},{'T',"nnnnwnwwn"},{'U',"wwnnnnnnw"},{'V',"nwwnnnnnw"},
    {'W',"wwwnnnnnn"},{'X',"nwnnwnnnw"},{'Y',"wwnnwnnnn"},{'Z',"nwwnwnnnn"},
    {'-',"nwnnnnwnw"},{'.',"wwnnnnwnn"},{' ',"nwwnnnwnn"},{'$',"nwnwnwnnn"},
    {'/',"nwnwnnnwn"},{'+',"nwnnnwnwn"},{'%',"nnnwnwnwn"},{'*',"nwnnwnwnn"},
};

bool EncodeCode39(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (content.empty()) return false;
  std::string upper = content;
  for (char& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  std::string full = "*" + upper + "*";
  out_modules.clear();
  for (size_t i = 0; i < full.size(); ++i) {
    const char* pat = nullptr;
    for (const auto& e : kCode39) {
      if (e.ch == full[i]) {
        pat = e.pattern;
        break;
      }
    }
    if (!pat) return false;
    bool dark = true;
    for (int k = 0; k < 9; ++k) {
      AppendRun(out_modules, dark, pat[k] == 'w' ? 3 : 1);
      dark = !dark;
    }
    if (i + 1 < full.size()) {
      AppendRun(out_modules, false, 1);  // inter-character gap
    }
  }
  return true;
}

bool DecodeCode39FromRuns(const std::vector<int>& runs,
                          const std::vector<int>& starts,
                          bool first_is_dark,
                          std::string& out_text,
                          int& out_x0,
                          int& out_x1) {
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  auto decode_char = [&](size_t idx) -> char {
    if (idx + 9 > n) return 0;
    int sorted[9];
    for (int k = 0; k < 9; ++k) sorted[k] = runs[idx + static_cast<size_t>(k)];
    std::sort(sorted, sorted + 9);
    // 6 narrow, 3 wide: threshold midway between sorted[5] and sorted[6].
    if (sorted[6] < sorted[5] * 1.45) return 0;
    const double thr = (sorted[5] + sorted[6]) * 0.5;
    char pat[10];
    int wide_count = 0;
    for (int k = 0; k < 9; ++k) {
      const bool w = static_cast<double>(runs[idx + static_cast<size_t>(k)]) > thr;
      pat[k] = w ? 'w' : 'n';
      if (w) ++wide_count;
    }
    pat[9] = '\0';
    if (wide_count != 3) return 0;
    for (const auto& e : kCode39) {
      if (std::strcmp(e.pattern, pat) == 0) return e.ch;
    }
    return 0;
  };

  for (size_t i = first_bar; i + 29 <= n; i += 2) {
    if (decode_char(i) != '*') continue;
    std::string text;
    size_t pos = i + 10;
    bool closed = false;
    while (pos + 9 <= n) {
      const char c = decode_char(pos);
      if (c == 0) break;
      if (c == '*') {
        closed = true;
        break;
      }
      text.push_back(c);
      pos += 10;
    }
    if (closed && !text.empty()) {
      out_text = std::move(text);
      out_x0 = starts[i];
      out_x1 = starts[pos + 8] + runs[pos + 8];
      return true;
    }
  }
  return false;
}

// ITF (Interleaved 2 of 5)
constexpr const char* kItfDigits[10] = {
    "nnwwn","wnnnw","nwnnw","wwnnn","nnwnw",
    "wnwnn","nwwnn","nnnww","wnnwn","nwnwn",
};

bool EncodeItf(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (!ean::AllDigits(content)) return false;
  std::string digits = (content.size() % 2 == 1) ? ("0" + content) : content;
  out_modules.clear();
  AppendBitString(out_modules, "1010");
  for (size_t i = 0; i < digits.size(); i += 2) {
    const char* p1 = kItfDigits[digits[i] - '0'];
    const char* p2 = kItfDigits[digits[i + 1] - '0'];
    for (int k = 0; k < 5; ++k) {
      AppendRun(out_modules, true, p1[k] == 'w' ? 3 : 1);
      AppendRun(out_modules, false, p2[k] == 'w' ? 3 : 1);
    }
  }
  AppendBitString(out_modules, "11101");
  return true;
}

bool DecodeItfFromRuns(const std::vector<int>& runs,
                       const std::vector<int>& starts,
                       bool first_is_dark,
                       std::string& out_text,
                       int& out_x0,
                       int& out_x1) {
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  auto match5 = [](const int vals[5]) -> int {
    int s[5] = {vals[0], vals[1], vals[2], vals[3], vals[4]};
    std::sort(s, s + 5);
    if (s[3] < s[2] * 1.45) return -1;
    const double thr = (s[2] + s[3]) * 0.5;
    char pat[6];
    int wc = 0;
    for (int k = 0; k < 5; ++k) {
      const bool w = static_cast<double>(vals[k]) > thr;
      pat[k] = w ? 'w' : 'n';
      if (w) ++wc;
    }
    pat[5] = '\0';
    if (wc != 2) return -1;
    for (int d = 0; d < 10; ++d) {
      if (std::strcmp(kItfDigits[d], pat) == 0) return d;
    }
    return -1;
  };

  for (size_t i = first_bar; i + 17 <= n; i += 2) {
    // Start 1010: 4 narrow runs
    const double avg = (runs[i] + runs[i + 1] + runs[i + 2] + runs[i + 3]) / 4.0;
    bool is_start = avg >= 1.0;
    for (int k = 0; k < 4 && is_start; ++k) {
      if (std::abs(static_cast<double>(runs[i + static_cast<size_t>(k)]) - avg) > avg * 0.55) {
        is_start = false;
      }
    }
    if (!is_start) continue;

    std::string digits;
    size_t pos = i + 4;
    bool stopped = false;
    while (pos + 3 <= n) {
      // Check Stop: wide bar, narrow space, narrow bar, followed by quiet zone (or end of scanline).
      const bool has_quiet_after =
          (pos + 3 == n) || (static_cast<double>(runs[pos + 3]) >= avg * 4.0);
      if (has_quiet_after && static_cast<double>(runs[pos]) > avg * 1.6 &&
          static_cast<double>(runs[pos + 1]) < avg * 1.6 &&
          static_cast<double>(runs[pos + 2]) < avg * 1.6 && digits.size() >= 4) {
        stopped = true;
        break;
      }
      if (pos + 10 > n) break;
      int bars[5], spaces[5];
      for (int k = 0; k < 5; ++k) {
        bars[k] = runs[pos + static_cast<size_t>(k * 2)];
        spaces[k] = runs[pos + static_cast<size_t>(k * 2 + 1)];
      }
      const int d1 = match5(bars);
      const int d2 = match5(spaces);
      if (d1 < 0 || d2 < 0) break;
      digits.push_back(static_cast<char>('0' + d1));
      digits.push_back(static_cast<char>('0' + d2));
      pos += 10;
    }
    if (stopped && digits.size() >= 4) {
      out_text = std::move(digits);
      out_x0 = starts[i];
      out_x1 = starts[pos + 2] + runs[pos + 2];
      return true;
    }
  }
  return false;
}

// Codabar
struct CodabarEntry {
  char ch;
  const char* pattern;  // 7 elements: 'n'=1, 'w'=2 (alternating bar/space)
};

constexpr CodabarEntry kCodabar[] = {
    {'0',"nnnnnww"},{'1',"nnnnwwn"},{'2',"nnnwnnw"},{'3',"wwnnnnn"},
    {'4',"nnwnnwn"},{'5',"wnnnnwn"},{'6',"nwnnnnw"},{'7',"nwnnwnn"},
    {'8',"nwwnnnn"},{'9',"wnnwnnn"},{'-',"nnnwwnn"},{'$',"nnwwnnn"},
    {':',"wnnnwnw"},{'/',"wnwnnnw"},{'.',"wnwnwnn"},{'+',"nnwnwnw"},
    {'A',"nnwwnwn"},{'B',"nwnwnnw"},{'C',"nnnwnww"},{'D',"nnnwwwn"},
};

bool EncodeCodabar(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (content.empty()) return false;
  std::string s = content;
  for (char& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  auto is_delim = [](char c) { return c == 'A' || c == 'B' || c == 'C' || c == 'D'; };
  if (s.size() < 2 || !is_delim(s.front()) || !is_delim(s.back())) {
    s = "A" + s + "A";
  }
  out_modules.clear();
  for (size_t i = 0; i < s.size(); ++i) {
    const char* pat = nullptr;
    for (const auto& e : kCodabar) {
      if (e.ch == s[i]) { pat = e.pattern; break; }
    }
    if (!pat) return false;
    bool dark = true;
    for (int k = 0; k < 7; ++k) {
      AppendRun(out_modules, dark, pat[k] == 'w' ? 3 : 1);
      dark = !dark;
    }
    if (i + 1 < s.size()) {
      AppendRun(out_modules, false, 1);
    }
  }
  return true;
}

bool DecodeCodabarFromRuns(const std::vector<int>& runs,
                           const std::vector<int>& starts,
                           bool first_is_dark,
                           std::string& out_text,
                           int& out_x0,
                           int& out_x1) {
  const size_t n = runs.size();
  const size_t first_bar = first_is_dark ? 0 : 1;
  auto is_delim = [](char c) { return c == 'A' || c == 'B' || c == 'C' || c == 'D'; };
  auto decode_char = [&](size_t idx) -> char {
    if (idx + 7 > n) return 0;
    int min_r = runs[idx], max_r = runs[idx];
    for (int k = 1; k < 7; ++k) {
      min_r = std::min(min_r, runs[idx + static_cast<size_t>(k)]);
      max_r = std::max(max_r, runs[idx + static_cast<size_t>(k)]);
    }
    if (max_r < min_r * 1.5) return 0;
    const double thr = (min_r + max_r) * 0.5;
    char pat[8];
    for (int k = 0; k < 7; ++k) {
      pat[k] = static_cast<double>(runs[idx + static_cast<size_t>(k)]) > thr ? 'w' : 'n';
    }
    pat[7] = '\0';
    for (const auto& e : kCodabar) {
      if (std::strcmp(e.pattern, pat) == 0) return e.ch;
    }
    return 0;
  };

  for (size_t i = first_bar; i + 23 <= n; i += 2) {
    const char start_c = decode_char(i);
    if (!is_delim(start_c)) continue;
    std::string body;
    size_t pos = i + 8;
    bool closed = false;
    while (pos + 7 <= n) {
      const char c = decode_char(pos);
      if (c == 0) break;
      if (is_delim(c)) {
        closed = true;
        break;
      }
      body.push_back(c);
      pos += 8;
    }
    if (closed && !body.empty()) {
      out_text = std::move(body);
      out_x0 = starts[i];
      out_x1 = starts[pos + 6] + runs[pos + 6];
      return true;
    }
  }
  return false;
}

// Code 93 encoder (48 symbols, 9 modules each + C/K check digits + stop bar)
constexpr const char* kCode93Alphabet =
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-. $/+%";
constexpr uint16_t kCode93Bits[48] = {
    0x114,0x148,0x144,0x142,0x128,0x124,0x122,0x150,0x112,0x10A,
    0x1A8,0x1A4,0x1A2,0x194,0x192,0x18A,0x168,0x164,0x162,0x134,
    0x11A,0x158,0x14C,0x146,0x12C,0x116,0x1B4,0x1B2,0x1AC,0x1A6,
    0x196,0x19A,0x16C,0x166,0x136,0x13A,0x12E,0x1D4,0x1D2,0x1CA,
    0x16E,0x176,0x1AE,0x126,0x1DA,0x1D6,0x132,0x15E,
};

bool EncodeCode93(const std::string& content, std::vector<uint8_t>& out_modules) {
  if (content.empty()) return false;
  std::vector<int> vals;
  vals.reserve(content.size() + 2);
  for (unsigned char ch : content) {
    const char up = static_cast<char>(std::toupper(ch));
    const char* p = std::strchr(kCode93Alphabet, up);
    if (!p) return false;
    vals.push_back(static_cast<int>(p - kCode93Alphabet));
  }
  auto check_digit = [&](int max_weight) {
    int sum = 0;
    int weight = 1;
    for (int i = static_cast<int>(vals.size()) - 1; i >= 0; --i) {
      sum += vals[static_cast<size_t>(i)] * weight;
      if (++weight > max_weight) weight = 1;
    }
    return sum % 47;
  };
  vals.push_back(check_digit(20));
  vals.push_back(check_digit(15));

  out_modules.clear();
  auto emit_sym = [&](int idx) {
    const uint16_t bits = kCode93Bits[idx];
    for (int b = 8; b >= 0; --b) {
      out_modules.push_back(((bits >> b) & 1u) ? 1u : 0u);
    }
  };
  emit_sym(47);  // Start
  for (int v : vals) emit_sym(v);
  emit_sym(47);  // Stop
  out_modules.push_back(1u);  // Termination bar
  return true;
}

}  // namespace linear1d

// Extract dark/light run lengths along a single scanline.
void ExtractScanlineRuns(const uint8_t* line,
                         int length,
                         int stride,
                         std::vector<int>& out_runs,
                         std::vector<int>& out_starts,
                         bool& out_first_is_dark) {
  out_runs.clear();
  out_starts.clear();
  if (length <= 0) return;

  uint8_t min_v = 255, max_v = 0;
  for (int i = 0; i < length; ++i) {
    const uint8_t v = line[i * stride];
    min_v = std::min(min_v, v);
    max_v = std::max(max_v, v);
  }
  if (max_v - min_v < 24) return;
  const uint8_t thr = static_cast<uint8_t>((static_cast<int>(min_v) + static_cast<int>(max_v)) / 2);

  bool cur_dark = line[0] < thr;
  out_first_is_dark = cur_dark;
  int run_start = 0;
  int run_len = 1;
  for (int i = 1; i < length; ++i) {
    const bool d = line[i * stride] < thr;
    if (d == cur_dark) {
      ++run_len;
    } else {
      out_runs.push_back(run_len);
      out_starts.push_back(run_start);
      cur_dark = d;
      run_start = i;
      run_len = 1;
    }
  }
  out_runs.push_back(run_len);
  out_starts.push_back(run_start);
}

void TryDecode1DScanline(const std::vector<int>& runs,
                         const std::vector<int>& starts,
                         bool first_is_dark,
                         bool reversed,
                         int line_len,
                         int line_coord,
                         bool vertical,
                         uint32_t format_mask,
                         std::vector<BarcodeData>& out_results) {
  if (runs.size() < 15) return;

  auto record = [&](BarcodeFormat fmt, const std::string& text, int x0, int x1) {
    int a0 = reversed ? (line_len - x1) : x0;
    int a1 = reversed ? (line_len - x0) : x1;
    if (a0 > a1) std::swap(a0, a1);
    const Rectangle rect = vertical
                               ? Rectangle{static_cast<double>(line_coord), static_cast<double>(a0),
                                           1.0, static_cast<double>(a1 - a0)}
                               : Rectangle{static_cast<double>(a0), static_cast<double>(line_coord),
                                           static_cast<double>(a1 - a0), 1.0};
    for (auto& existing : out_results) {
      if (existing.format == fmt && existing.text == text) {
        const double nx0 = std::min(existing.bounds.x, rect.x);
        const double ny0 = std::min(existing.bounds.y, rect.y);
        const double nx1 =
            std::max(existing.bounds.x + existing.bounds.width, rect.x + rect.width);
        const double ny1 =
            std::max(existing.bounds.y + existing.bounds.height, rect.y + rect.height);
        existing.bounds = {nx0, ny0, nx1 - nx0, ny1 - ny0};
        return;
      }
    }
    BarcodeData item;
    item.format = fmt;
    item.text = text;
    item.raw_bytes.assign(text.begin(), text.end());
    item.bounds = rect;
    out_results.push_back(std::move(item));
  };

  std::string text;
  int x0 = 0, x1 = 0;

  if (FormatMatchesMask(BarcodeFormat::Code128, format_mask) &&
      code128::DecodeFromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    record(BarcodeFormat::Code128, text, x0, x1);
  }
  const bool want_ean13 = FormatMatchesMask(BarcodeFormat::Ean13, format_mask);
  const bool want_upca = FormatMatchesMask(BarcodeFormat::UpcA, format_mask);
  if ((want_ean13 || want_upca) &&
      ean::DecodeEan13FromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    if (want_upca && !want_ean13 && text.size() == 13 && text[0] == '0') {
      record(BarcodeFormat::UpcA, text.substr(1), x0, x1);
    } else if (want_ean13) {
      record(BarcodeFormat::Ean13, text, x0, x1);
    }
  }
  if (FormatMatchesMask(BarcodeFormat::Ean8, format_mask) &&
      ean::DecodeEan8FromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    record(BarcodeFormat::Ean8, text, x0, x1);
  }
  if (FormatMatchesMask(BarcodeFormat::Code39, format_mask) &&
      linear1d::DecodeCode39FromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    record(BarcodeFormat::Code39, text, x0, x1);
  }
  if (FormatMatchesMask(BarcodeFormat::Itf, format_mask) &&
      linear1d::DecodeItfFromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    record(BarcodeFormat::Itf, text, x0, x1);
  }
  if (FormatMatchesMask(BarcodeFormat::Codabar, format_mask) &&
      linear1d::DecodeCodabarFromRuns(runs, starts, first_is_dark, text, x0, x1)) {
    record(BarcodeFormat::Codabar, text, x0, x1);
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Public Internal Codec Entry Points
// ---------------------------------------------------------------------------

bool EncodeBarcodeBitmap(const std::string& content,
                         BarcodeFormat format,
                         Size pixel_size,
                         GrayscaleImage& out_image) {
  int w = 0;
  int h = 0;
  if (content.empty() || !ValidatePixelSize(pixel_size, w, h)) {
    return false;
  }
  switch (format) {
    case BarcodeFormat::QrCode: {
      qr::QrMatrix matrix;
      if (!qr::EncodeQrMatrix(content, matrix)) {
        return false;
      }
      return qr::RenderQrMatrix(matrix, w, h, out_image);
    }
    case BarcodeFormat::Code128: {
      std::vector<uint8_t> modules;
      if (!code128::Encode(content, modules)) return false;
      return RenderLinearBars(modules, 10, w, h, out_image);
    }
    case BarcodeFormat::Ean13: {
      std::vector<uint8_t> modules;
      if (!ean::EncodeEan13(content, modules)) return false;
      return RenderLinearBars(modules, 9, w, h, out_image);
    }
    case BarcodeFormat::UpcA: {
      std::vector<uint8_t> modules;
      if (!ean::EncodeUpcA(content, modules)) return false;
      return RenderLinearBars(modules, 9, w, h, out_image);
    }
    case BarcodeFormat::Ean8: {
      std::vector<uint8_t> modules;
      if (!ean::EncodeEan8(content, modules)) return false;
      return RenderLinearBars(modules, 7, w, h, out_image);
    }
    case BarcodeFormat::Code39: {
      std::vector<uint8_t> modules;
      if (!linear1d::EncodeCode39(content, modules)) return false;
      return RenderLinearBars(modules, 10, w, h, out_image);
    }
    case BarcodeFormat::Code93: {
      std::vector<uint8_t> modules;
      if (!linear1d::EncodeCode93(content, modules)) return false;
      return RenderLinearBars(modules, 10, w, h, out_image);
    }
    case BarcodeFormat::Itf: {
      std::vector<uint8_t> modules;
      if (!linear1d::EncodeItf(content, modules)) return false;
      return RenderLinearBars(modules, 10, w, h, out_image);
    }
    case BarcodeFormat::Codabar: {
      std::vector<uint8_t> modules;
      if (!linear1d::EncodeCodabar(content, modules)) return false;
      return RenderLinearBars(modules, 10, w, h, out_image);
    }
    case BarcodeFormat::Aztec:
    case BarcodeFormat::DataMatrix:
    case BarcodeFormat::Pdf417:
    case BarcodeFormat::UpcE:
    case BarcodeFormat::Unknown:
      return false;
  }
  return false;
}

std::vector<BarcodeData> DecodeBarcodesFromGrayscale(const GrayscaleImage& image,
                                                     uint32_t format_mask) {
  std::vector<BarcodeData> results;
  if (!image.IsValid()) {
    return results;
  }

  if (FormatMatchesMask(BarcodeFormat::QrCode, format_mask)) {
    BarcodeData qr_item;
    if (qr::DecodeQrCode(image, qr_item)) {
      results.push_back(std::move(qr_item));
    }
  }

  const uint32_t linear_mask =
      static_cast<uint32_t>(BarcodeFormat::Code128) | static_cast<uint32_t>(BarcodeFormat::Ean13) |
      static_cast<uint32_t>(BarcodeFormat::UpcA) | static_cast<uint32_t>(BarcodeFormat::Ean8) |
      static_cast<uint32_t>(BarcodeFormat::Code39) | static_cast<uint32_t>(BarcodeFormat::Itf) |
      static_cast<uint32_t>(BarcodeFormat::Codabar);
  if (format_mask == 0 || (format_mask & linear_mask) != 0) {
    std::vector<int> runs;
    std::vector<int> starts;
    bool first_dark = false;
    static constexpr double kFractions[] = {0.50, 0.35, 0.65, 0.25, 0.75, 0.18, 0.82};

    for (double frac : kFractions) {
      const int y = std::clamp(static_cast<int>(image.height * frac), 0, image.height - 1);
      const uint8_t* row =
          image.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(image.width);
      ExtractScanlineRuns(row, image.width, 1, runs, starts, first_dark);
      TryDecode1DScanline(runs, starts, first_dark, false, image.width, y, false, format_mask,
                          results);
      if (runs.size() >= 15) {
        std::vector<int> rev_runs(runs.rbegin(), runs.rend());
        std::vector<int> rev_starts(rev_runs.size(), 0);
        int acc = 0;
        for (size_t k = 0; k < rev_runs.size(); ++k) {
          rev_starts[k] = acc;
          acc += rev_runs[k];
        }
        const bool rev_first_dark = ((runs.size() % 2 == 1) ? first_dark : !first_dark);
        TryDecode1DScanline(rev_runs, rev_starts, rev_first_dark, true, image.width, y, false,
                            format_mask, results);
      }
    }

    if (results.empty()) {
      for (double frac : kFractions) {
        const int x = std::clamp(static_cast<int>(image.width * frac), 0, image.width - 1);
        ExtractScanlineRuns(image.pixels.data() + x, image.height, image.width, runs, starts,
                            first_dark);
        TryDecode1DScanline(runs, starts, first_dark, false, image.height, x, true, format_mask,
                            results);
      }
    }
  }

  return results;
}

// ---------------------------------------------------------------------------
// Platform Format Mappings (Android GMS & OpenHarmony ScanKit)
// ---------------------------------------------------------------------------

int32_t MapAndroidGmsFormatMask(uint32_t format_mask) {
  // Google ML Kit / Code Scanner Barcode.FORMAT_* constants.
  if (format_mask == 0) {
    return 0;  // FORMAT_ALL_FORMATS
  }
  int32_t gms = 0;
  if (FormatMatchesMask(BarcodeFormat::Code128, format_mask)) gms |= 1;
  if (FormatMatchesMask(BarcodeFormat::Code39, format_mask)) gms |= 2;
  if (FormatMatchesMask(BarcodeFormat::Code93, format_mask)) gms |= 4;
  if (FormatMatchesMask(BarcodeFormat::Codabar, format_mask)) gms |= 8;
  if (FormatMatchesMask(BarcodeFormat::DataMatrix, format_mask)) gms |= 16;
  if (FormatMatchesMask(BarcodeFormat::Ean13, format_mask)) gms |= 32;
  if (FormatMatchesMask(BarcodeFormat::Ean8, format_mask)) gms |= 64;
  if (FormatMatchesMask(BarcodeFormat::Itf, format_mask)) gms |= 128;
  if (FormatMatchesMask(BarcodeFormat::QrCode, format_mask)) gms |= 256;
  if (FormatMatchesMask(BarcodeFormat::UpcA, format_mask)) gms |= 512;
  if (FormatMatchesMask(BarcodeFormat::UpcE, format_mask)) gms |= 1024;
  if (FormatMatchesMask(BarcodeFormat::Pdf417, format_mask)) gms |= 2048;
  if (FormatMatchesMask(BarcodeFormat::Aztec, format_mask)) gms |= 4096;
  return gms;
}

BarcodeFormat FromAndroidGmsFormat(int32_t gms_format) {
  switch (gms_format) {
    case 1: return BarcodeFormat::Code128;
    case 2: return BarcodeFormat::Code39;
    case 4: return BarcodeFormat::Code93;
    case 8: return BarcodeFormat::Codabar;
    case 16: return BarcodeFormat::DataMatrix;
    case 32: return BarcodeFormat::Ean13;
    case 64: return BarcodeFormat::Ean8;
    case 128: return BarcodeFormat::Itf;
    case 256: return BarcodeFormat::QrCode;
    case 512: return BarcodeFormat::UpcA;
    case 1024: return BarcodeFormat::UpcE;
    case 2048: return BarcodeFormat::Pdf417;
    case 4096: return BarcodeFormat::Aztec;
    default: return BarcodeFormat::Unknown;
  }
}

int32_t ToOhosScanType(BarcodeFormat format) {
  // @kit.ScanKit scanCore.ScanType enum values.
  switch (format) {
    case BarcodeFormat::Aztec: return 1;       // AZTEC_CODE
    case BarcodeFormat::Codabar: return 2;     // CODABAR_CODE
    case BarcodeFormat::Code39: return 3;      // CODE39_CODE
    case BarcodeFormat::Code93: return 4;      // CODE93_CODE
    case BarcodeFormat::Code128: return 5;     // CODE128_CODE
    case BarcodeFormat::DataMatrix: return 6;  // DATAMATRIX_CODE
    case BarcodeFormat::Ean8: return 7;        // EAN8_CODE
    case BarcodeFormat::Ean13: return 8;       // EAN13_CODE
    case BarcodeFormat::Itf: return 9;         // ITF14_CODE
    case BarcodeFormat::Pdf417: return 10;     // PDF417_CODE
    case BarcodeFormat::QrCode: return 11;     // QR_CODE
    case BarcodeFormat::UpcA: return 12;       // UPC_A_CODE
    case BarcodeFormat::UpcE: return 13;       // UPC_E_CODE
    case BarcodeFormat::Unknown: return 0;     // FORMAT_UNKNOWN
  }
  return 0;
}

BarcodeFormat FromOhosScanType(int32_t scan_type) {
  switch (scan_type) {
    case 1: return BarcodeFormat::Aztec;
    case 2: return BarcodeFormat::Codabar;
    case 3: return BarcodeFormat::Code39;
    case 4: return BarcodeFormat::Code93;
    case 5: return BarcodeFormat::Code128;
    case 6: return BarcodeFormat::DataMatrix;
    case 7: return BarcodeFormat::Ean8;
    case 8: return BarcodeFormat::Ean13;
    case 9: return BarcodeFormat::Itf;
    case 10: return BarcodeFormat::Pdf417;
    case 11: return BarcodeFormat::QrCode;
    case 12: return BarcodeFormat::UpcA;
    case 13: return BarcodeFormat::UpcE;
    default: return BarcodeFormat::Unknown;
  }
}

std::vector<int32_t> MapOhosScanTypes(uint32_t format_mask) {
  if (format_mask == 0) {
    return {1001};  // scanCore.ScanType.ALL
  }
  static constexpr BarcodeFormat kAllFormats[] = {
      BarcodeFormat::QrCode,  BarcodeFormat::Aztec,   BarcodeFormat::DataMatrix,
      BarcodeFormat::Pdf417,  BarcodeFormat::Code128, BarcodeFormat::Code39,
      BarcodeFormat::Code93,  BarcodeFormat::Codabar, BarcodeFormat::Ean13,
      BarcodeFormat::Ean8,    BarcodeFormat::Itf,     BarcodeFormat::UpcA,
      BarcodeFormat::UpcE,
  };
  std::vector<int32_t> out;
  for (BarcodeFormat fmt : kAllFormats) {
    if (FormatMatchesMask(fmt, format_mask)) {
      const int32_t code = ToOhosScanType(fmt);
      if (code > 0) {
        out.push_back(code);
      }
    }
  }
  if (out.empty()) {
    out.push_back(1001);  // ALL
  }
  return out;
}

}  // namespace detail
}  // namespace nativeapi
