// clang-format off
#include <windows.h>
#include <comdef.h>
#include "gdiplus_compat.h"
// clang-format on
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "../../foundation/geometry.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../image_utils.h"
#include "image_windows.h"
#include "string_utils_windows.h"

#pragma comment(lib, "gdiplus.lib")

namespace nativeapi {

// Thread-safe GDI+ initialization
static ULONG_PTR g_gdiplus_token = 0;

static void EnsureGdiplusInitialized() {
  static std::once_flag once;
  std::call_once(once, [] {
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplus_token, &gdiplusStartupInput, NULL);
  });
}

// Cached image encoder CLSID lookup (avoids GetImageEncoders + heap alloc per encode)
static bool GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
  if (!format || !pClsid) {
    return false;
  }
  EnsureGdiplusInitialized();
  static const std::unordered_map<std::wstring, CLSID> kEncoders = [] {
    std::unordered_map<std::wstring, CLSID> map;
    UINT num = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0 || num == 0) {
      return map;
    }
    std::vector<BYTE> buffer(size);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
    if (Gdiplus::GetImageEncoders(num, size, info) == Gdiplus::Ok) {
      for (UINT j = 0; j < num; ++j) {
        if (info[j].MimeType) {
          map[info[j].MimeType] = info[j].Clsid;
        }
      }
    }
    return map;
  }();

  auto it = kEncoders.find(format);
  if (it == kEncoders.end()) {
    return false;
  }
  *pClsid = it->second;
  return true;
}

namespace {
using FromBgraFn = std::shared_ptr<Image> (*)(const uint8_t*, int, int, int, const std::string&);
using FromEncodedBytesFn =
    std::shared_ptr<Image> (*)(const uint8_t*, size_t, const std::string&, const std::string&);
FromBgraFn g_from_bgra_fn = nullptr;
FromEncodedBytesFn g_from_encoded_bytes_fn = nullptr;
}  // namespace

struct ImageFormatEntry {
  const char* ext;
  const char* format_name;
  const WCHAR* mime_type;
};

static const ImageFormatEntry* LookupImageFormat(const std::string& file_path) {
  static constexpr ImageFormatEntry kFormats[] = {
      {"png", "PNG", L"image/png"},   {"jpg", "JPEG", L"image/jpeg"},
      {"jpeg", "JPEG", L"image/jpeg"}, {"gif", "GIF", L"image/gif"},
      {"bmp", "BMP", L"image/bmp"},   {"tiff", "TIFF", L"image/tiff"},
      {"tif", "TIFF", L"image/tiff"}, {"ico", "ICO", nullptr},
  };
  const size_t dot = file_path.find_last_of('.');
  if (dot == std::string::npos) return nullptr;
  std::string ext = file_path.substr(dot + 1);
  for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const auto& entry : kFormats) {
    if (ext == entry.ext) return &entry;
  }
  return nullptr;
}

static Gdiplus::Bitmap* CloneBitmap(Gdiplus::Bitmap* bitmap) {
  return bitmap ? bitmap->Clone(0, 0, bitmap->GetWidth(), bitmap->GetHeight(),
                                bitmap->GetPixelFormat())
                : nullptr;
}

static std::unique_ptr<Gdiplus::Bitmap> CreateOrientedBitmap(Gdiplus::Bitmap* src) {
  if (!src) return nullptr;
  std::unique_ptr<Gdiplus::Bitmap> bmp(CloneBitmap(src));
  if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) {
    return nullptr;
  }
  constexpr PROPID kPropertyTagOrientation = 0x0112;
  const UINT prop_size = bmp->GetPropertyItemSize(kPropertyTagOrientation);
  if (prop_size >= sizeof(Gdiplus::PropertyItem)) {
    std::vector<uint8_t> buf(prop_size);
    auto* item = reinterpret_cast<Gdiplus::PropertyItem*>(buf.data());
    if (bmp->GetPropertyItem(kPropertyTagOrientation, prop_size, item) == Gdiplus::Ok &&
        item->value && item->length >= sizeof(uint16_t)) {
      uint16_t orientation = 1;
      std::memcpy(&orientation, item->value, sizeof(uint16_t));
      Gdiplus::RotateFlipType rf = Gdiplus::RotateNoneFlipNone;
      switch (orientation) {
        case 2: rf = Gdiplus::RotateNoneFlipX; break;
        case 3: rf = Gdiplus::Rotate180FlipNone; break;
        case 4: rf = Gdiplus::Rotate180FlipX; break;
        case 5: rf = Gdiplus::Rotate90FlipX; break;
        case 6: rf = Gdiplus::Rotate90FlipNone; break;
        case 7: rf = Gdiplus::Rotate270FlipX; break;
        case 8: rf = Gdiplus::Rotate270FlipNone; break;
        default: break;
      }
      if (rf != Gdiplus::RotateNoneFlipNone) {
        bmp->RotateFlip(rf);
      }
      bmp->RemovePropertyItem(kPropertyTagOrientation);
    }
  }
  return bmp;
}

static std::unique_ptr<Gdiplus::Bitmap> ScaleBitmap(Gdiplus::Bitmap* src, int dst_w, int dst_h) {
  if (!src || dst_w <= 0 || dst_h <= 0) return nullptr;
  auto dst = std::make_unique<Gdiplus::Bitmap>(dst_w, dst_h, PixelFormat32bppARGB);
  if (dst->GetLastStatus() != Gdiplus::Ok) {
    return nullptr;
  }
  Gdiplus::Graphics graphics(dst.get());
  graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
  graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
  if (graphics.DrawImage(src, 0, 0, dst_w, dst_h) != Gdiplus::Ok) {
    return nullptr;
  }
  return dst;
}

// Windows-specific implementation of Image class using GDI+
class Image::Impl {
 public:
  Gdiplus::Bitmap* bitmap_;
  std::string source_;
  Size size_;
  std::string format_;

  Impl() : bitmap_(nullptr), size_({0, 0}), format_("Unknown") {}

  ~Impl() { delete bitmap_; }

  Impl(const Impl& other)
      : bitmap_(CloneBitmap(other.bitmap_)),
        source_(other.source_),
        size_(other.size_),
        format_(other.format_) {}

  Impl& operator=(const Impl& other) {
    if (this != &other) {
      delete bitmap_;
      bitmap_ = CloneBitmap(other.bitmap_);
      source_ = other.source_;
      size_ = other.size_;
      format_ = other.format_;
    }
    return *this;
  }

  static std::shared_ptr<Image> WrapBitmap(Gdiplus::Bitmap* bitmap,
                                           const std::string& format,
                                           const std::string& source) {
    if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) {
      delete bitmap;
      return nullptr;
    }
    auto image = std::shared_ptr<Image>(new Image());
    image->pimpl_->bitmap_ = bitmap;
    image->pimpl_->source_ = source;
    image->pimpl_->size_ = {static_cast<double>(bitmap->GetWidth()),
                            static_cast<double>(bitmap->GetHeight())};
    image->pimpl_->format_ = format;
    return image;
  }

  static std::shared_ptr<Image> CreateFromBgra(const uint8_t* bgra,
                                               int width,
                                               int height,
                                               int stride,
                                               const std::string& format) {
    if (!bgra || width <= 0 || height <= 0) {
      return nullptr;
    }
    const int src_stride = stride > 0 ? stride : width * 4;
    if (src_stride < width * 4) {
      return nullptr;
    }
    EnsureGdiplusInitialized();
    auto* bitmap = new Gdiplus::Bitmap(width, height, PixelFormat32bppARGB);
    if (bitmap->GetLastStatus() != Gdiplus::Ok) {
      delete bitmap;
      return nullptr;
    }
    Gdiplus::Rect rect(0, 0, width, height);
    Gdiplus::BitmapData data{};
    if (bitmap->LockBits(&rect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) !=
        Gdiplus::Ok) {
      delete bitmap;
      return nullptr;
    }
    const size_t row_bytes = static_cast<size_t>(width) * 4;
    auto* dst = static_cast<uint8_t*>(data.Scan0);
    for (int y = 0; y < height; ++y) {
      std::memcpy(dst + static_cast<ptrdiff_t>(y) * data.Stride,
                  bgra + static_cast<size_t>(y) * src_stride, row_bytes);
    }
    bitmap->UnlockBits(&data);
    return WrapBitmap(bitmap, format, {});
  }

  static std::shared_ptr<Image> CreateFromEncodedBytes(const uint8_t* bytes,
                                                       size_t size,
                                                       const std::string& format,
                                                       const std::string& source) {
    if (!bytes || size == 0) {
      return nullptr;
    }
    EnsureGdiplusInitialized();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hMem) {
      return nullptr;
    }
    void* pMem = GlobalLock(hMem);
    if (!pMem) {
      GlobalFree(hMem);
      return nullptr;
    }
    std::memcpy(pMem, bytes, size);
    GlobalUnlock(hMem);

    IStream* pStream = nullptr;
    HRESULT hr = CreateStreamOnHGlobal(hMem, TRUE, &pStream);
    if (hr != S_OK) {
      NATIVEAPI_LOG_WARN("Image", "CreateStreamOnHGlobal failed, hr=0x"
                                      << std::hex << static_cast<unsigned long>(hr) << std::dec);
      GlobalFree(hMem);
      return nullptr;
    }

    Gdiplus::Bitmap* bitmap = Gdiplus::Bitmap::FromStream(pStream);
    pStream->Release();
    if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) {
      NATIVEAPI_LOG_WARN("Image", "Bitmap::FromStream failed, status="
                                      << (bitmap ? static_cast<int>(bitmap->GetLastStatus()) : -1));
      delete bitmap;
      return nullptr;
    }
    return WrapBitmap(bitmap, format, source);
  }

  inline static const bool kRegistered = [] {
    g_from_bgra_fn = &CreateFromBgra;
    g_from_encoded_bytes_fn = &CreateFromEncodedBytes;
    return true;
  }();
};

namespace detail {

std::shared_ptr<Image> CreateImageFromBgraPixels(const uint8_t* bgra,
                                                 int width,
                                                 int height,
                                                 int stride,
                                                 const std::string& format) {
  return g_from_bgra_fn ? g_from_bgra_fn(bgra, width, height, stride, format) : nullptr;
}

std::shared_ptr<Image> CreateImageFromEncodedBytes(const uint8_t* bytes,
                                                   size_t size,
                                                   const std::string& format) {
  return g_from_encoded_bytes_fn ? g_from_encoded_bytes_fn(bytes, size, format, {}) : nullptr;
}

bool EncodeImageToPngBytes(const Image& image, std::vector<uint8_t>& out) {
  out.clear();
  auto* bitmap = static_cast<Gdiplus::Bitmap*>(image.GetNativeObject());
  if (!bitmap) {
    return false;
  }

  CLSID pngClsid;
  if (!GetEncoderClsid(L"image/png", &pngClsid)) {
    return false;
  }

  IStream* pStream = nullptr;
  if (CreateStreamOnHGlobal(NULL, TRUE, &pStream) != S_OK) {
    return false;
  }

  Gdiplus::Status status = bitmap->Save(pStream, &pngClsid, NULL);
  if (status != Gdiplus::Ok) {
    pStream->Release();
    return false;
  }

  STATSTG statstg{};
  if (pStream->Stat(&statstg, STATFLAG_NONAME) != S_OK || statstg.cbSize.QuadPart == 0) {
    pStream->Release();
    return false;
  }

  HGLOBAL hMem = nullptr;
  if (GetHGlobalFromStream(pStream, &hMem) == S_OK && hMem) {
    const auto* raw = static_cast<const uint8_t*>(GlobalLock(hMem));
    if (raw) {
      const size_t length = static_cast<size_t>(statstg.cbSize.QuadPart);
      out.assign(raw, raw + length);
      GlobalUnlock(hMem);
      pStream->Release();
      return !out.empty();
    }
  }

  LARGE_INTEGER li = {0};
  pStream->Seek(li, STREAM_SEEK_SET, NULL);
  out.resize(statstg.cbSize.LowPart);
  ULONG bytesRead = 0;
  pStream->Read(out.data(), statstg.cbSize.LowPart, &bytesRead);
  pStream->Release();
  out.resize(bytesRead);
  return bytesRead > 0;
}

}  // namespace detail

Image::Image() : pimpl_(std::make_unique<Impl>()) {
  EnsureGdiplusInitialized();
}

Image::~Image() = default;

Image::Image(const Image& other) : pimpl_(std::make_unique<Impl>(*other.pimpl_)) {}

Image::Image(Image&& other) noexcept : pimpl_(std::move(other.pimpl_)) {}

std::shared_ptr<Image> Image::FromFile(const std::string& file_path) {
  EnsureGdiplusInitialized();
  Gdiplus::Bitmap* bitmap = Gdiplus::Bitmap::FromFile(StringToWString(file_path).c_str());
  if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok) {
    NATIVEAPI_LOG_WARN("Image", "Bitmap::FromFile failed for '"
                                    << file_path << "', status="
                                    << (bitmap ? static_cast<int>(bitmap->GetLastStatus()) : -1));
    delete bitmap;
    return nullptr;
  }
  const auto* entry = LookupImageFormat(file_path);
  return Impl::WrapBitmap(bitmap, entry ? entry->format_name : "Unknown", file_path);
}

// Helper function to decode base64
static std::vector<unsigned char> DecodeBase64(const std::string& base64_data) {
  std::vector<unsigned char> result;

  // Calculate the expected output size
  DWORD dwOutLen = 0;
  if (!CryptStringToBinaryA(base64_data.c_str(), 0, CRYPT_STRING_BASE64, NULL, &dwOutLen, NULL,
                            NULL)) {
    return result;
  }

  result.resize(dwOutLen);
  if (!CryptStringToBinaryA(base64_data.c_str(), 0, CRYPT_STRING_BASE64, result.data(), &dwOutLen,
                            NULL, NULL)) {
    result.clear();
  }

  return result;
}

std::shared_ptr<Image> Image::FromBase64(const std::string& base64_data) {
  EnsureGdiplusInitialized();

  // Remove data URI prefix if present
  std::string cleanBase64 = base64_data;
  size_t commaPos = base64_data.find(',');
  if (commaPos != std::string::npos) {
    cleanBase64 = base64_data.substr(commaPos + 1);
  }

  // Decode base64
  std::vector<unsigned char> imageData = DecodeBase64(cleanBase64);
  if (imageData.empty()) {
    return nullptr;
  }

  return Impl::CreateFromEncodedBytes(imageData.data(), imageData.size(), "PNG", base64_data);
}

std::shared_ptr<Image> Image::FromBytes(const std::vector<uint8_t>& data) {
  if (data.empty()) {
    return nullptr;
  }
  EnsureGdiplusInitialized();
  const std::string format = detail::DetectImageFormatFromBytes(data.data(), data.size());
  return Impl::CreateFromEncodedBytes(data.data(), data.size(), format, {});
}

Size Image::GetSize() const {
  return pimpl_->size_;
}

std::string Image::GetFormat() const {
  return pimpl_->format_;
}

// Helper function to encode to base64
static std::string EncodeBase64(const unsigned char* data, size_t length) {
  DWORD dwOutLen = 0;
  DWORD dwLength = static_cast<DWORD>(length);
  if (!CryptBinaryToStringA((BYTE*)data, dwLength, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL,
                            &dwOutLen)) {
    return "";
  }

  std::string result(dwOutLen, '\0');
  if (!CryptBinaryToStringA((BYTE*)data, dwLength, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF,
                            &result[0], &dwOutLen)) {
    return "";
  }

  // The second CryptBinaryToStringA call returns the character count excluding
  // the NUL terminator, whereas the initial sizing call includes it.
  result.resize(dwOutLen);
  while (!result.empty() && result.back() == '\0') {
    result.pop_back();
  }
  return result;
}

std::string Image::ToBase64() const {
  std::vector<uint8_t> buffer;
  if (!detail::EncodeImageToPngBytes(*this, buffer) || buffer.empty()) {
    return "";
  }

  // Convert to base64
  std::string base64String = EncodeBase64(buffer.data(), buffer.size());
  return "data:image/png;base64," + base64String;
}

std::vector<uint8_t> Image::ToPngData() const {
  std::vector<uint8_t> buffer;
  if (!detail::EncodeImageToPngBytes(*this, buffer)) {
    return {};
  }
  return buffer;
}

std::shared_ptr<Image> Image::MakeThumbnail(int max_pixel_size) const {
  if (max_pixel_size <= 0 || !pimpl_->bitmap_) {
    return nullptr;
  }
  EnsureGdiplusInitialized();
  auto oriented = CreateOrientedBitmap(pimpl_->bitmap_);
  if (!oriented) {
    return nullptr;
  }
  const int src_w = static_cast<int>(oriented->GetWidth());
  const int src_h = static_cast<int>(oriented->GetHeight());
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(src_w, src_h, max_pixel_size, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) {
    return nullptr;
  }
  if (dst_w == src_w && dst_h == src_h) {
    return Impl::WrapBitmap(oriented.release(), pimpl_->format_, {});
  }
  auto scaled = ScaleBitmap(oriented.get(), dst_w, dst_h);
  if (!scaled) {
    return nullptr;
  }
  return Impl::WrapBitmap(scaled.release(), pimpl_->format_, {});
}

ImageRGBABuffer Image::DecodeOrientedRGBA(int max_dimension) const {
  ImageRGBABuffer result;
  if (max_dimension < 0 || !pimpl_->bitmap_) {
    return result;
  }
  EnsureGdiplusInitialized();
  auto oriented = CreateOrientedBitmap(pimpl_->bitmap_);
  if (!oriented) {
    return result;
  }
  const int src_w = static_cast<int>(oriented->GetWidth());
  const int src_h = static_cast<int>(oriented->GetHeight());
  int dst_w = 0;
  int dst_h = 0;
  detail::ComputeScaledDimensions(src_w, src_h, max_dimension, dst_w, dst_h);
  if (dst_w <= 0 || dst_h <= 0) {
    return result;
  }
  Gdiplus::Bitmap* target = oriented.get();
  std::unique_ptr<Gdiplus::Bitmap> scaled;
  if (dst_w != src_w || dst_h != src_h) {
    scaled = ScaleBitmap(oriented.get(), dst_w, dst_h);
    if (!scaled) {
      return result;
    }
    target = scaled.get();
  }
  Gdiplus::Rect rect(0, 0, dst_w, dst_h);
  Gdiplus::BitmapData lock{};
  if (target->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &lock) !=
      Gdiplus::Ok) {
    return result;
  }
  std::vector<uint8_t> pixels(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4);
  const auto* base = static_cast<const uint8_t*>(lock.Scan0);
  for (int y = 0; y < dst_h; ++y) {
    const uint8_t* row = base + static_cast<ptrdiff_t>(y) * lock.Stride;
    uint8_t* out = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(dst_w) * 4;
    for (int x = 0; x < dst_w; ++x) {
      // PixelFormat32bppARGB in little-endian memory is B, G, R, A.
      out[x * 4 + 0] = row[x * 4 + 2];
      out[x * 4 + 1] = row[x * 4 + 1];
      out[x * 4 + 2] = row[x * 4 + 0];
      out[x * 4 + 3] = row[x * 4 + 3];
    }
  }
  target->UnlockBits(&lock);
  result.width = dst_w;
  result.height = dst_h;
  result.pixels = std::move(pixels);
  return result;
}

bool Image::SaveToFile(const std::string& file_path) const {
  if (!pimpl_->bitmap_) {
    return false;
  }
  const auto* entry = LookupImageFormat(file_path);
  const WCHAR* mimeType = (entry && entry->mime_type) ? entry->mime_type : L"image/png";

  CLSID encoderClsid;
  if (!GetEncoderClsid(mimeType, &encoderClsid)) {
    NATIVEAPI_LOG_WARN("Image", "SaveToFile failed: no GDI+ encoder for '" << file_path << "'");
    return false;
  }

  const std::wstring wFilePath = StringToWString(file_path);
  Gdiplus::EncoderParameters encoderParams{};
  ULONG quality = 90;
  Gdiplus::EncoderParameters* params_ptr = nullptr;
  if (std::wcscmp(mimeType, L"image/jpeg") == 0) {
    encoderParams.Count = 1;
    encoderParams.Parameter[0].Guid = Gdiplus::EncoderQuality;
    encoderParams.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    encoderParams.Parameter[0].NumberOfValues = 1;
    encoderParams.Parameter[0].Value = &quality;
    params_ptr = &encoderParams;
  }
  const Gdiplus::Status status = pimpl_->bitmap_->Save(wFilePath.c_str(), &encoderClsid, params_ptr);
  if (status != Gdiplus::Ok) {
    NATIVEAPI_LOG_WARN("Image", "Bitmap::Save failed for '" << file_path << "', status="
                                                            << static_cast<int>(status));
    return false;
  }
  return true;
}

void* Image::GetNativeObjectInternal() const {
  return pimpl_->bitmap_;
}

HICON ImageToHICON(const Image* image, int width, int height) {
  auto* bitmap = image ? static_cast<Gdiplus::Bitmap*>(image->GetNativeObject()) : nullptr;
  if (!bitmap) return nullptr;

  std::unique_ptr<Gdiplus::Bitmap> owned_scaled;
  Gdiplus::Bitmap* target = bitmap;
  if (bitmap->GetWidth() != static_cast<UINT>(width) ||
      bitmap->GetHeight() != static_cast<UINT>(height)) {
    owned_scaled = std::make_unique<Gdiplus::Bitmap>(width, height, bitmap->GetPixelFormat());
    Gdiplus::Graphics graphics(owned_scaled.get());
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.DrawImage(bitmap, 0, 0, width, height);
    target = owned_scaled.get();
  }
  HICON hIcon = nullptr;
  target->GetHICON(&hIcon);
  return hIcon;
}

// Render a separate bitmap: shared Image objects keep their original pixels.
HICON ImageToTemplateHICON(const Image* image, int width, int height, COLORREF foreground) {
  auto* bitmap = image ? static_cast<Gdiplus::Bitmap*>(image->GetNativeObject()) : nullptr;
  if (!bitmap)
    return nullptr;
  Gdiplus::Bitmap rendered(width, height, PixelFormat32bppARGB);
  Gdiplus::Graphics graphics(&rendered);
  graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
  graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  Gdiplus::ColorMatrix matrix = {{
      {0, 0, 0, 0, 0},
      {0, 0, 0, 0, 0},
      {0, 0, 0, 0, 0},
      {0, 0, 0, 1, 0},
      {GetRValue(foreground) / 255.0f, GetGValue(foreground) / 255.0f,
       GetBValue(foreground) / 255.0f, 0, 1},
  }};
  Gdiplus::ImageAttributes attributes;
  attributes.SetColorMatrix(&matrix);
  graphics.DrawImage(bitmap, Gdiplus::Rect(0, 0, width, height), 0, 0, bitmap->GetWidth(),
                     bitmap->GetHeight(), Gdiplus::UnitPixel, &attributes);
  HICON icon = nullptr;
  rendered.GetHICON(&icon);
  return icon;
}

}  // namespace nativeapi
