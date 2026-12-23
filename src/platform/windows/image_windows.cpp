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
#include "image_windows.h"

#pragma comment(lib, "gdiplus.lib")

namespace nativeapi {

// Forward declaration for Windows-specific helper function
HICON ImageToHICON(const Image* image, int width, int height);

// Helper function to convert std::string to std::wstring
static std::wstring StringToWString(const std::string& str) {
  if (str.empty())
    return std::wstring();
  int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
  std::wstring wstrTo(size_needed, 0);
  MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
  return wstrTo;
}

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

// Windows-specific implementation of Image class using GDI+
class Image::Impl {
 public:
  Gdiplus::Bitmap* bitmap_;
  std::string source_;
  Size size_;
  std::string format_;

  Impl() : bitmap_(nullptr), size_({0, 0}), format_("Unknown") {}

  ~Impl() {
    if (bitmap_) {
      delete bitmap_;
    }
  }

  Impl(const Impl& other)
      : bitmap_(nullptr), source_(other.source_), size_(other.size_), format_(other.format_) {
    if (other.bitmap_) {
      bitmap_ = other.bitmap_->Clone(0, 0, other.bitmap_->GetWidth(), other.bitmap_->GetHeight(),
                                     other.bitmap_->GetPixelFormat());
    }
  }

  Impl& operator=(const Impl& other) {
    if (this != &other) {
      if (bitmap_) {
        delete bitmap_;
      }
      bitmap_ = nullptr;
      source_ = other.source_;
      size_ = other.size_;
      format_ = other.format_;
      if (other.bitmap_) {
        bitmap_ = other.bitmap_->Clone(0, 0, other.bitmap_->GetWidth(), other.bitmap_->GetHeight(),
                                       other.bitmap_->GetPixelFormat());
      }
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
  auto image = std::shared_ptr<Image>(new Image());

  std::wstring wFilePath = StringToWString(file_path);
  Gdiplus::Bitmap* bitmap = Gdiplus::Bitmap::FromFile(wFilePath.c_str());

  if (bitmap && bitmap->GetLastStatus() == Gdiplus::Ok) {
    image->pimpl_->bitmap_ = bitmap;
    image->pimpl_->source_ = file_path;

    // Get actual image size
    UINT width = bitmap->GetWidth();
    UINT height = bitmap->GetHeight();
    image->pimpl_->size_ = {static_cast<double>(width), static_cast<double>(height)};

    // Determine format from file extension
    size_t dotPos = file_path.find_last_of('.');
    if (dotPos != std::string::npos) {
      std::string extension = file_path.substr(dotPos + 1);
      // Convert to lowercase
      for (auto& c : extension) {
        c = std::tolower(c);
      }

      if (extension == "png") {
        image->pimpl_->format_ = "PNG";
      } else if (extension == "jpg" || extension == "jpeg") {
        image->pimpl_->format_ = "JPEG";
      } else if (extension == "gif") {
        image->pimpl_->format_ = "GIF";
      } else if (extension == "bmp") {
        image->pimpl_->format_ = "BMP";
      } else if (extension == "tiff" || extension == "tif") {
        image->pimpl_->format_ = "TIFF";
      } else if (extension == "ico") {
        image->pimpl_->format_ = "ICO";
      } else {
        image->pimpl_->format_ = "Unknown";
      }
    }
  } else {
    NATIVEAPI_LOG_WARN("Image", "Bitmap::FromFile failed for '"
                                    << file_path << "', status="
                                    << (bitmap ? static_cast<int>(bitmap->GetLastStatus()) : -1));
    if (bitmap) {
      delete bitmap;
    }
    return nullptr;
  }

  return image;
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

  // Remove trailing null characters
  result.resize(dwOutLen - 1);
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

bool Image::SaveToFile(const std::string& file_path) const {
  if (!pimpl_->bitmap_) {
    return false;
  }

  // Determine file type from extension
  size_t dotPos = file_path.find_last_of('.');
  std::wstring mimeType = L"image/png";  // default

  if (dotPos != std::string::npos) {
    std::string extension = file_path.substr(dotPos + 1);
    // Convert to lowercase
    for (auto& c : extension) {
      c = std::tolower(c);
    }

    if (extension == "jpg" || extension == "jpeg") {
      mimeType = L"image/jpeg";
    } else if (extension == "png") {
      mimeType = L"image/png";
    } else if (extension == "bmp") {
      mimeType = L"image/bmp";
    } else if (extension == "gif") {
      mimeType = L"image/gif";
    } else if (extension == "tiff" || extension == "tif") {
      mimeType = L"image/tiff";
    }
  }

  // Get encoder CLSID
  CLSID encoderClsid;
  if (!GetEncoderClsid(mimeType.c_str(), &encoderClsid)) {
    NATIVEAPI_LOG_WARN("Image", "SaveToFile failed: no GDI+ encoder for '" << file_path << "'");
    return false;
  }

  // Convert file path to wide string
  std::wstring wFilePath = StringToWString(file_path);

  // Set quality for JPEG
  Gdiplus::EncoderParameters encoderParams;
  ULONG quality = 90;

  Gdiplus::Status status;
  if (mimeType == L"image/jpeg") {
    encoderParams.Count = 1;
    encoderParams.Parameter[0].Guid = Gdiplus::EncoderQuality;
    encoderParams.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    encoderParams.Parameter[0].NumberOfValues = 1;
    encoderParams.Parameter[0].Value = &quality;

    status = pimpl_->bitmap_->Save(wFilePath.c_str(), &encoderClsid, &encoderParams);
  } else {
    status = pimpl_->bitmap_->Save(wFilePath.c_str(), &encoderClsid, NULL);
  }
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

// Windows-specific helper function to convert Image to HICON
// Uses only the public GetNativeObject() API to avoid private access
HICON ImageToHICON(const Image* image, int width, int height) {
  if (!image) {
    return nullptr;
  }

  // Retrieve native bitmap via public API
  void* native = image->GetNativeObject();
  Gdiplus::Bitmap* bitmap = static_cast<Gdiplus::Bitmap*>(native);
  if (!bitmap) {
    return nullptr;
  }

  // Scale bitmap if necessary
  Gdiplus::Bitmap* scaledBitmap = bitmap;
  bool needsScaling = (bitmap->GetWidth() != static_cast<UINT>(width) ||
                       bitmap->GetHeight() != static_cast<UINT>(height));

  if (needsScaling) {
    scaledBitmap = new Gdiplus::Bitmap(width, height, bitmap->GetPixelFormat());
    Gdiplus::Graphics graphics(scaledBitmap);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.DrawImage(bitmap, 0, 0, width, height);
  }

  // Convert to HICON
  HICON hIcon = nullptr;
  scaledBitmap->GetHICON(&hIcon);

  // Clean up scaled bitmap if we created one
  if (needsScaling && scaledBitmap) {
    delete scaledBitmap;
  }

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
