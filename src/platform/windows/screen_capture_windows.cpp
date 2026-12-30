#ifndef NOMINMAX
#define NOMINMAX
#endif
// C++/WinRT headers included under C++17 pull in <experimental/coroutine>,
// which MSVC 14.52+ (VS 2026) rejects with STL1011 unless silenced.
#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <combaseapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <roapi.h>
#include <shobjidl.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <wincodec.h>
#include <winrt/Windows.Foundation.Metadata.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>

#include "../../display.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../screen_capture_backend.h"
#include "../../screen_capturer.h"
#include "../../view.h"
#include "../../view_impl.h"
#include "../../window.h"
#include "dpi_utils_windows.h"
#include "image_windows.h"
#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi::detail {
namespace {
using namespace winrt;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
using winrt::Windows::Foundation::Metadata::ApiInformation;

struct Apartment {
  HRESULT result;
  explicit Apartment(RO_INIT_TYPE type = RO_INIT_MULTITHREADED) : result(S_OK) {
    // Keep the process MTA alive across RoUninitialize() calls so C++/WinRT's
    // static activation-factory cache is never left with dangling pointers,
    // without calling clear_factory_cache() (which emits 16-byte atomic libcalls
    // under Clang/SwiftPM on Windows).
    static std::once_flag mta_once;
    static CO_MTA_USAGE_COOKIE mta_cookie = nullptr;
    std::call_once(mta_once, [] { (void)CoIncrementMTAUsage(&mta_cookie); });
    result = RoInitialize(type);
  }
  ~Apartment() {
    if (SUCCEEDED(result)) {
      RoUninitialize();
    }
  }
};
struct MediaFoundation {
  HRESULT result = MFStartup(MF_VERSION, MFSTARTUP_FULL);
  ~MediaFoundation() { if (SUCCEEDED(result)) MFShutdown(); }
};
std::string Failure(const hresult_error& error) { return to_string(error.message()); }

float Half(uint16_t value) {
  uint32_t sign = uint32_t(value & 0x8000) << 16;
  int exponent = (value >> 10) & 31;
  uint32_t fraction = value & 1023;
  uint32_t bits;
  if (!exponent) {
    if (!fraction) bits = sign;
    else {
      exponent = -14;
      while (!(fraction & 1024)) { fraction <<= 1; --exponent; }
      bits = sign | (uint32_t(exponent + 127) << 23) | ((fraction & 1023) << 13);
    }
  } else bits = sign | (uint32_t(exponent == 31 ? 255 : exponent + 112) << 23) | (fraction << 13);
  float result;
  std::memcpy(&result, &bits, sizeof(result));
  return std::isfinite(result) ? std::max(0.0f, result) : 0.0f;
}
uint8_t Srgb(float value) {
  value = value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
  return uint8_t(std::lround(std::clamp(value, 0.0f, 1.0f) * 255));
}
// 64KB LUT mapping every IEEE-754 binary16 value directly to sRGB u8.
// Eliminates per-pixel Half() + std::pow() + std::lround() on SDR pixels.
const std::array<uint8_t, 65536>& HalfToSrgbLut() {
  static const std::array<uint8_t, 65536> kLut = [] {
    std::array<uint8_t, 65536> table{};
    for (uint32_t i = 0; i < 65536; ++i) {
      table[i] = Srgb(Half(static_cast<uint16_t>(i)));
    }
    return table;
  }();
  return kLut;
}

class WindowsStream : public CaptureStream {
 public:
  explicit WindowsStream(GraphicsCaptureItem item, std::shared_ptr<std::atomic<bool>> closed)
      : item_(std::move(item)), closed_(std::move(closed)) {}
  bool Start(const ScreenCaptureOptions& options, std::string& error) {
    try {
      include_cursor_ = options.include_cursor;
      D3D_FEATURE_LEVEL level;
      HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
          D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
          device_.put(), &level, context_.put());
      if (FAILED(hr)) check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
          D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
          device_.put(), &level, context_.put()));
      auto dxgi = device_.as<IDXGIDevice>();
      com_ptr<IInspectable> inspectable;
      check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
      native_device_ = inspectable.as<IDirect3DDevice>();
      size_ = item_.Size();
      if (size_.Width <= 0 || size_.Height <= 0) { error = "Capture target has no image"; return false; }
      pool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(native_device_,
          DirectXPixelFormat::R16G16B16A16Float, 2, size_);
      session_ = pool_.CreateCaptureSession(item_);
      session_.IsCursorCaptureEnabled(options.include_cursor);
      DisableCaptureBorder();
      if (options.exclude_own_windows) {
        ApplyOwnWindowExclusion();
      }
      session_.StartCapture();
      return true;
    } catch (const hresult_error& e) {
      error = Failure(e);
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "Capture stream start failed: " << error);
      return false;
    }
  }
  std::shared_ptr<CaptureFrame> NextFrame(int timeout, std::string& error) override {
    try {
      auto deadline = CaptureClock::now() + std::chrono::milliseconds(timeout);
      do {
        if (closed_->load()) { error = "The capture target was closed"; return nullptr; }
        auto sample = pool_.TryGetNextFrame();
        if (!sample) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
        auto size = sample.ContentSize();
        if (size.Width <= 0 || size.Height <= 0 || size.Width > 32768 || size.Height > 32768) {
          sample.Close(); error = "Invalid capture dimensions"; return nullptr;
        }
        auto access = sample.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture;
        check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        D3D11_TEXTURE2D_DESC description;
        texture->GetDesc(&description);
        bool resize = size.Width != size_.Width || size.Height != size_.Height;
        if (UINT(size.Width) > description.Width || UINT(size.Height) > description.Height) {
          sample.Close();
          sample = nullptr;
          access = nullptr;
          texture = nullptr;
          if (resize) {
            size_ = size;
            Resize();
          }
          continue;
        }
        if (!staging_ || staging_size_.Width != size.Width || staging_size_.Height != size.Height) {
          description.Width = size.Width;
          description.Height = size.Height;
          description.Usage = D3D11_USAGE_STAGING;
          description.BindFlags = 0;
          description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
          description.MiscFlags = 0;
          staging_ = nullptr;
          check_hresult(device_->CreateTexture2D(&description, nullptr, staging_.put()));
          staging_size_ = size;
        }
        D3D11_BOX box{0, 0, 0, UINT(size.Width), UINT(size.Height), 1};
        context_->CopySubresourceRegion(staging_.get(), 0, 0, 0, 0, texture.get(), 0, &box);
        sample.Close();
        sample = nullptr;
        access = nullptr;
        texture = nullptr;
        if (resize) {
          size_ = size;
          Resize();
        }
        auto frame = std::make_shared<CaptureFrame>();
        frame->width = size.Width;
        frame->height = size.Height;
        frame->time = CaptureClock::now();
        frame->pixels.resize(size_t(size.Width) * size.Height * 4);
        D3D11_MAPPED_SUBRESOURCE mapped;
        check_hresult(context_->Map(staging_.get(), 0, D3D11_MAP_READ, 0, &mapped));
        // WGC float surfaces are linear scRGB. Preserve SDR via the 64KB FP16->sRGB
        // LUT (zero powf/lround per pixel) and tone-map HDR highlights (> 1.0f) with
        // a luminance-based extended Reinhard shoulder.
        const auto& srgb_lut = HalfToSrgbLut();
        for (int y = 0; y < size.Height; ++y) {
          const auto* row = reinterpret_cast<const uint16_t*>(
              static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch);
          uint8_t* dst = frame->pixels.data() + size_t(y) * size.Width * 4;
          for (int x = 0; x < size.Width; ++x, row += 4, dst += 4) {
            const uint16_t hr = row[0], hg = row[1], hb = row[2];
            // IEEE-754 binary16 finite values > 1.0f lie strictly in [0x3C01, 0x7BFF].
            if ((hr | hg | hb) <= 0x3C00u ||
                (static_cast<uint16_t>(hr - 0x3C01u) >= 0x3FFFu &&
                 static_cast<uint16_t>(hg - 0x3C01u) >= 0x3FFFu &&
                 static_cast<uint16_t>(hb - 0x3C01u) >= 0x3FFFu)) {
              dst[0] = srgb_lut[hb];
              dst[1] = srgb_lut[hg];
              dst[2] = srgb_lut[hr];
              dst[3] = 255;
            } else {
              float r = Half(hr), g = Half(hg), b = Half(hb);
              float luminance = 0.2126f * r + 0.7152f * g + 0.0722f * b;
              float mapped_luminance =
                  luminance * (1.0f + luminance / (12.5f * 12.5f)) / (1.0f + luminance);
              float factor = luminance > 0.0f ? mapped_luminance / luminance : 1.0f;
              r *= factor;
              g *= factor;
              b *= factor;
              dst[0] = Srgb(b);
              dst[1] = Srgb(g);
              dst[2] = Srgb(r);
              dst[3] = 255;
            }
          }
        }
        context_->Unmap(staging_.get(), 0);
        return frame;
      } while (CaptureClock::now() < deadline);
    } catch (const hresult_error& e) {
      error = Failure(e);
      NATIVEAPI_LOG_WARN("ScreenCapturer", "NextFrame failed: " << error);
    }
    return nullptr;
  }
  bool Stop(std::string& error) override {
    RestoreOwnWindowExclusion();
    try {
      if (session_) { session_.Close(); session_ = nullptr; }
      if (pool_) { pool_.Close(); pool_ = nullptr; }
      return true;
    } catch (const hresult_error& e) {
      error = Failure(e);
      NATIVEAPI_LOG_WARN("ScreenCapturer", "Capture stream stop failed: " << error);
      return false;
    }
  }
  ~WindowsStream() override { std::string ignored; Stop(ignored); }
 private:
  void ApplyOwnWindowExclusion() {
    struct Context {
      DWORD pid;
      std::vector<std::pair<HWND, DWORD>>* saved;
    } ctx{GetCurrentProcessId(), &excluded_windows_};
    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL {
          auto* c = reinterpret_cast<Context*>(lparam);
          DWORD pid = 0;
          GetWindowThreadProcessId(hwnd, &pid);
          if (pid == c->pid && IsWindowVisible(hwnd)) {
            DWORD prev = WDA_NONE;
            if (GetWindowDisplayAffinity(hwnd, &prev) && prev != WDA_EXCLUDEFROMCAPTURE) {
              if (SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)) {
                c->saved->push_back({hwnd, prev});
              }
            }
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
  }
  void RestoreOwnWindowExclusion() {
    for (const auto& [hwnd, prev] : excluded_windows_) {
      if (IsWindow(hwnd)) SetWindowDisplayAffinity(hwnd, prev);
    }
    excluded_windows_.clear();
  }
  void DisableCaptureBorder() {
    try {
      if (ApiInformation::IsPropertyPresent(
              L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsBorderRequired")) {
        session_.IsBorderRequired(false);
      }
    } catch (...) {
    }
  }
  void Resize() {
    // Recreate alone can leave a static target with no new damage/frame after
    // the oversized transition frame was discarded. Restart consumption of
    // the same authorized item so its complete new image is delivered.
    session_.Close();
    session_ = nullptr;
    pool_.Close();
    pool_ = Direct3D11CaptureFramePool::CreateFreeThreaded(native_device_,
        DirectXPixelFormat::R16G16B16A16Float, 2, size_);
    session_ = pool_.CreateCaptureSession(item_);
    session_.IsCursorCaptureEnabled(include_cursor_);
    DisableCaptureBorder();
    session_.StartCapture();
  }
  bool include_cursor_ = false;
  Apartment apartment_;
  GraphicsCaptureItem item_{nullptr};
  std::shared_ptr<std::atomic<bool>> closed_;
  com_ptr<ID3D11Device> device_;
  com_ptr<ID3D11DeviceContext> context_;
  com_ptr<ID3D11Texture2D> staging_;
  winrt::Windows::Graphics::SizeInt32 staging_size_{};
  IDirect3DDevice native_device_{nullptr};
  Direct3D11CaptureFramePool pool_{nullptr};
  GraphicsCaptureSession session_{nullptr};
  winrt::Windows::Graphics::SizeInt32 size_{};
  std::vector<std::pair<HWND, DWORD>> excluded_windows_;
};

class WindowsTarget : public CaptureTarget {
 public:
  GraphicsCaptureItem item{nullptr};
  CaptureSourceType kind = CaptureSourceType::Unknown;
  std::shared_ptr<std::atomic<bool>> closed = std::make_shared<std::atomic<bool>>(false);
  event_token token{};
  std::shared_ptr<Window> window;
  HWND raw_hwnd = nullptr;
  std::shared_ptr<Display> display;
  void Observe() { token = item.Closed([alive = closed](auto&&, auto&&) { alive->store(true); }); }
  ~WindowsTarget() override { try { if (item) item.Closed(token); } catch (...) {} }
  CaptureSourceType Type() const override { return closed->load() ? CaptureSourceType::None : kind; }
  bool MatchesNativeWindow(void* native_window) const override {
    if (!native_window || closed->load() || kind != CaptureSourceType::Window) {
      return false;
    }
    HWND target_hwnd = raw_hwnd;
    if (!target_hwnd && window) {
      target_hwnd = static_cast<HWND>(window->GetNativeObject());
    }
    return target_hwnd != nullptr && IsWindow(target_hwnd) &&
           target_hwnd == static_cast<HWND>(native_window);
  }
  std::string Name() const override {
    if (closed->load()) return {};
    if (window) return window->GetTitle();
    if (display) return display->GetName();
    return to_string(item.DisplayName());
  }
  std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions& options, double,
      const std::atomic<bool>& cancel, std::string& error) override {
    if (closed->load()) { error = "Capture source is unavailable"; return nullptr; }
    if (cancel) return nullptr;
    auto stream = std::make_unique<WindowsStream>(item, closed);
    if (!stream->Start(options, error)) return nullptr;
    return stream;
  }
};

class WindowsEncoder : public CaptureEncoder {
 public:
  Apartment apartment;
  MediaFoundation media;
  com_ptr<IMFSinkWriter> writer;
  DWORD index = 0;
  double rate = 30;
  // Hold the pre-encoded NV12 IMFMediaBuffer for the previous sample so we neither
  // deep-copy 33MB CaptureFrames in Append() nor re-encode in Finish().
  com_ptr<IMFMediaBuffer> pending_buffer;
  double last_time = -1;

  // Convert BGRA to BT.709 limited-range NV12 using 16-bit integer fixed-point
  // arithmetic in a single pass over row pairs (zero double / std::lround per pixel).
  com_ptr<IMFMediaBuffer> EncodeNv12Buffer(const CaptureFrame& frame, std::string& error) {
    try {
      const int width = frame.width;
      const int height = frame.height;
      const DWORD length = DWORD(size_t(width) * height * 3 / 2);
      com_ptr<IMFMediaBuffer> buffer;
      check_hresult(MFCreateMemoryBuffer(length, buffer.put()));
      BYTE* bytes = nullptr;
      check_hresult(buffer->Lock(&bytes, nullptr, nullptr));

      const uint8_t* src = frame.pixels.data();
      const size_t row_bytes = size_t(width) * 4;
      BYTE* y_plane = bytes;
      BYTE* uv_plane = bytes + size_t(width) * height;

      // BT.709 limited range (Y in [16..235], UV in [16..240]), Q16 fixed-point:
      // Y = 16  + (11966*R + 40254*G + 4064*B + 32768) >> 16
      // U = 128 + (-6596*sumR - 22189*sumG + 28784*sumB + 131072) >> 18
      // V = 128 + (28784*sumR - 26145*sumG - 2639*sumB + 131072) >> 18
      constexpr int32_t kYOffset = (16 << 16) + 32768;
      constexpr int32_t kUvRound = 1 << 17;

      const int pairs_y = height & ~1;
      const int pairs_x = width & ~1;
      for (int y = 0; y < pairs_y; y += 2) {
        const uint8_t* row0 = src + size_t(y) * row_bytes;
        const uint8_t* row1 = row0 + row_bytes;
        BYTE* y0 = y_plane + size_t(y) * width;
        BYTE* y1 = y0 + width;
        BYTE* uv = uv_plane + size_t(y / 2) * width;

        for (int x = 0; x < pairs_x; x += 2) {
          const uint8_t* p00 = row0 + size_t(x) * 4;
          const uint8_t* p01 = p00 + 4;
          const uint8_t* p10 = row1 + size_t(x) * 4;
          const uint8_t* p11 = p10 + 4;

          const int32_t b00 = p00[0], g00 = p00[1], r00 = p00[2];
          const int32_t b01 = p01[0], g01 = p01[1], r01 = p01[2];
          const int32_t b10 = p10[0], g10 = p10[1], r10 = p10[2];
          const int32_t b11 = p11[0], g11 = p11[1], r11 = p11[2];

          y0[x]     = static_cast<BYTE>((11966 * r00 + 40254 * g00 + 4064 * b00 + kYOffset) >> 16);
          y0[x + 1] = static_cast<BYTE>((11966 * r01 + 40254 * g01 + 4064 * b01 + kYOffset) >> 16);
          y1[x]     = static_cast<BYTE>((11966 * r10 + 40254 * g10 + 4064 * b10 + kYOffset) >> 16);
          y1[x + 1] = static_cast<BYTE>((11966 * r11 + 40254 * g11 + 4064 * b11 + kYOffset) >> 16);

          const int32_t sr = r00 + r01 + r10 + r11;
          const int32_t sg = g00 + g01 + g10 + g11;
          const int32_t sb = b00 + b01 + b10 + b11;
          uv[x]     = static_cast<BYTE>(128 + ((-6596 * sr - 22189 * sg + 28784 * sb + kUvRound) >> 18));
          uv[x + 1] = static_cast<BYTE>(128 + ((28784 * sr - 26145 * sg - 2639 * sb + kUvRound) >> 18));
        }
        if (pairs_x < width) {
          const uint8_t* p0 = row0 + size_t(pairs_x) * 4;
          const uint8_t* p1 = row1 + size_t(pairs_x) * 4;
          y0[pairs_x] = static_cast<BYTE>((11966 * p0[2] + 40254 * p0[1] + 4064 * p0[0] + kYOffset) >> 16);
          y1[pairs_x] = static_cast<BYTE>((11966 * p1[2] + 40254 * p1[1] + 4064 * p1[0] + kYOffset) >> 16);
        }
      }
      if (pairs_y < height) {
        const uint8_t* row = src + size_t(pairs_y) * row_bytes;
        BYTE* yrow = y_plane + size_t(pairs_y) * width;
        for (int x = 0; x < width; ++x) {
          const uint8_t* p = row + size_t(x) * 4;
          yrow[x] = static_cast<BYTE>((11966 * p[2] + 40254 * p[1] + 4064 * p[0] + kYOffset) >> 16);
        }
      }

      check_hresult(buffer->Unlock());
      check_hresult(buffer->SetCurrentLength(length));
      return buffer;
    } catch (const hresult_error& e) {
      error = Failure(e);
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "Encoder NV12 conversion failed: " << error);
      return nullptr;
    }
  }

  bool WriteBuffer(const com_ptr<IMFMediaBuffer>& buffer,
                   double seconds,
                   double duration,
                   std::string& error) {
    try {
      com_ptr<IMFSample> sample;
      check_hresult(MFCreateSample(sample.put()));
      check_hresult(sample->AddBuffer(buffer.get()));
      check_hresult(sample->SetSampleTime(LONGLONG(std::llround(seconds * 10000000))));
      check_hresult(sample->SetSampleDuration(
          std::max<LONGLONG>(1, LONGLONG(std::llround(duration * 10000000)))));
      check_hresult(writer->WriteSample(index, sample.get()));
      return true;
    } catch (const hresult_error& e) {
      error = Failure(e);
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "Encoder WriteSample failed: " << error);
      return false;
    }
  }

  bool Append(const CaptureFrame& frame, double seconds, std::string& error) override {
    // Hold one encoded buffer so its duration is the actual next timestamp, not a guessed FPS.
    if (pending_buffer && !WriteBuffer(pending_buffer, last_time, seconds - last_time, error)) {
      return false;
    }
    pending_buffer = EncodeNv12Buffer(frame, error);
    if (!pending_buffer) {
      return false;
    }
    last_time = seconds;
    return true;
  }

  bool Finish(double end, std::string& error) override {
    if (!pending_buffer) return false;
    // Some H.264 MFTs replace the final input sample's duration with one
    // nominal frame period. A timestamped tail sample preserves a static
    // scene through Stop even with those encoders (without duplicating every
    // missing frame). Intermediate durations follow the next timestamp.
    double tail = end - 1.0 / rate;
    if (tail > last_time + 0.0001) {
      if (!WriteBuffer(pending_buffer, last_time, tail - last_time, error) ||
          !WriteBuffer(pending_buffer, tail, end - tail, error))
        return false;
    } else if (!WriteBuffer(pending_buffer, last_time, end - last_time, error)) {
      return false;
    }
    pending_buffer = nullptr;
    HRESULT hr = writer->Finalize();
    if (FAILED(hr)) {
      error = Failure(hresult_error(hr));
      NATIVEAPI_LOG_ERROR("ScreenCapturer",
                          "IMFSinkWriter::Finalize failed, hr=0x"
                              << std::hex << static_cast<unsigned long>(hr) << std::dec);
      return false;
    }
    writer = nullptr;
    return true;
  }
};
}  // namespace

bool CaptureBackendSupported() {
  static const bool supported = [] {
    try {
      Apartment apartment;
      return GraphicsCaptureSession::IsSupported() && ApiInformation::IsPropertyPresent(
          L"Windows.Graphics.Capture.GraphicsCaptureSession", L"IsCursorCaptureEnabled");
    } catch (const hresult_error& e) {
      NATIVEAPI_LOG_WARN("ScreenCapturer", "CaptureBackendSupported failed: " << Failure(e));
      return false;
    } catch (...) {
      NATIVEAPI_LOG_WARN("ScreenCapturer", "CaptureBackendSupported threw unknown exception");
      return false;
    }
  }();
  return supported;
}
bool CaptureDirectSupported(CaptureSourceType type) {
  return (type == CaptureSourceType::Display || type == CaptureSourceType::Window) &&
      CaptureBackendSupported();
}
bool CapturePickerSupported() { return CaptureBackendSupported(); }
bool CaptureEncodingSupported() {
  static const bool supported = [] {
    Apartment apartment;
    MediaFoundation media;
    if (FAILED(media.result)) return false;
    MFT_REGISTER_TYPE_INFO output{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** encoders = nullptr;
    UINT32 count = 0;
    HRESULT hr = MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_ALL, nullptr, &output, &encoders, &count);
    for (UINT32 i = 0; i < count; ++i) encoders[i]->Release();
    CoTaskMemFree(encoders);
    return SUCCEEDED(hr) && count > 0;
  }();
  return supported;
}
std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display> display) {
  if (!display || !CaptureBackendSupported()) return nullptr;
  Apartment apartment;
  auto monitor = static_cast<HMONITOR>(display->GetNativeObject());
  MONITORINFO info{sizeof(info)};
  if (!GetMonitorInfoW(monitor, &info)) return nullptr;
  auto target = std::make_shared<WindowsTarget>();
  auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
  check_hresult(factory->CreateForMonitor(monitor, guid_of<GraphicsCaptureItem>(), put_abi(target->item)));
  target->kind = CaptureSourceType::Display;
  target->display = std::move(display);
  target->Observe();
  return target;
}
std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window> window) {
  if (!window || !CaptureBackendSupported()) return nullptr;
  Apartment apartment;
  auto hwnd = static_cast<HWND>(window->GetNativeObject());
  if (!IsWindow(hwnd)) return nullptr;
  auto target = std::make_shared<WindowsTarget>();
  auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
  check_hresult(factory->CreateForWindow(hwnd, guid_of<GraphicsCaptureItem>(), put_abi(target->item)));
  target->kind = CaptureSourceType::Window;
  target->window = std::move(window);
  target->raw_hwnd = hwnd;
  target->Observe();
  return target;
}
void SelectCaptureTarget(const CaptureSourceSelectionOptions& options,
    std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) {
  if (!options.allow_displays || !options.allow_windows || !options.parent_window) {
    callback(false, nullptr); return;
  }
  // Keep COM initialized until the asynchronous picker completes. The picker
  // runs on the UI thread (typically STA); request STA rather than MTA.
  const DWORD owner_thread = GetCurrentThreadId();
  auto apartment = std::shared_ptr<Apartment>(
      new Apartment(RO_INIT_SINGLETHREADED), [owner_thread](Apartment* value) {
    if (GetCurrentThreadId() == owner_thread) delete value;
    else {
      // COM initialization must be balanced on its originating thread. If
      // the UI dispatcher is gone, the OS reclaims this at process teardown.
      RunOnMainThread([value] { delete value; });
    }
  });
  auto hwnd = static_cast<HWND>(options.parent_window->GetNativeObject());
  if (!IsWindow(hwnd)) { callback(false, nullptr); return; }
  GraphicsCapturePicker picker;
  check_hresult(picker.as<IInitializeWithWindow>()->Initialize(hwnd));
  auto operation = picker.PickSingleItemAsync();
  operation.Completed([callback, parent = options.parent_window, apartment](auto operation, auto status) {
    std::shared_ptr<CaptureTarget> result;
    bool ok = false;
    try {
      if (status == winrt::Windows::Foundation::AsyncStatus::Completed &&
          IsWindow(static_cast<HWND>(parent->GetNativeObject()))) {
        auto item = operation.GetResults();
        if (item) {
          auto target = std::make_shared<WindowsTarget>();
          target->item = item;
          target->Observe();
          result = target;
        }
        ok = true;
      }
    } catch (const hresult_error& e) {
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "SelectCaptureTarget failed: " << Failure(e));
    } catch (...) {
      NATIVEAPI_LOG_ERROR("ScreenCapturer", "SelectCaptureTarget threw unknown exception");
    }
    // Release the originating apartment on the UI thread as well.
    RunOnMainThread([callback, result, ok, apartment] { callback(ok, result); });
  });
}
std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame& frame) {
  if (frame.width <= 0 || frame.height <= 0 ||
      frame.pixels.size() < static_cast<size_t>(frame.width) * frame.height * 4) {
    return nullptr;
  }
  return CreateImageFromBgraPixels(frame.pixels.data(), frame.width, frame.height,
                                   frame.width * 4, "PNG");
}
std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string& path, int width, int height,
    const ScreenRecordingOptions& options, std::string& error) {
  try {
    auto encoder = std::make_unique<WindowsEncoder>();
    check_hresult(encoder->media.result);
    encoder->rate = options.frame_rate;
    com_ptr<IMFAttributes> attributes;
    check_hresult(MFCreateAttributes(attributes.put(), 2));
    check_hresult(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
    check_hresult(MFCreateSinkWriterFromURL(to_hstring(path).c_str(), nullptr, attributes.get(), encoder->writer.put()));
    com_ptr<IMFMediaType> output;
    check_hresult(MFCreateMediaType(output.put()));
    check_hresult(output->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    check_hresult(output->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
    check_hresult(output->SetUINT32(MF_MT_AVG_BITRATE, options.video_bitrate ? UINT32(options.video_bitrate) :
        UINT32(std::clamp(double(width) * height * options.frame_rate * .15, 1000000.0, 50000000.0))));
    check_hresult(output->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    check_hresult(MFSetAttributeSize(output.get(), MF_MT_FRAME_SIZE, width, height));
    check_hresult(MFSetAttributeRatio(output.get(), MF_MT_FRAME_RATE, UINT32(std::lround(options.frame_rate * 1000)), 1000));
    check_hresult(MFSetAttributeRatio(output.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    check_hresult(output->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
    check_hresult(output->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
    check_hresult(output->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_sRGB));
    check_hresult(output->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
    check_hresult(encoder->writer->AddStream(output.get(), &encoder->index));
    com_ptr<IMFMediaType> input;
    check_hresult(MFCreateMediaType(input.put()));
    check_hresult(output->CopyAllItems(input.get()));
    check_hresult(input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    check_hresult(encoder->writer->SetInputMediaType(encoder->index, input.get(), nullptr));
    check_hresult(encoder->writer->BeginWriting());
    return encoder;
  } catch (const hresult_error& e) {
    error = Failure(e);
    NATIVEAPI_LOG_ERROR("ScreenCapturer", "CreateCaptureEncoder failed: " << error);
    return nullptr;
  }
}

namespace {

struct Win32ResolvedView {
  HWND view_hwnd = nullptr;
  HWND owning_hwnd = nullptr;
  Rectangle local_region = {0.0, 0.0, 0.0, 0.0};
  Rectangle effective_content_rect = {0.0, 0.0, 0.0, 0.0};
  Rectangle client_pixel_rect = {0.0, 0.0, 0.0, 0.0};
  int client_pixel_width = 0;
  int client_pixel_height = 0;
  double scale_factor = 1.0;
};

ViewCaptureStatus ResolveWin32View(const std::shared_ptr<View>& view,
                                   const ViewCaptureOptions& options,
                                   bool was_mounted,
                                   Win32ResolvedView& out,
                                   std::string& error) {
  HWND hwnd = view ? static_cast<HWND>(view->GetNativeObject()) : nullptr;
  HWND root = (hwnd && IsWindow(hwnd)) ? GetAncestor(hwnd, GA_ROOT) : nullptr;
  HWND hidden_host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!hwnd || !IsWindow(hwnd) || !root || !IsWindow(root) || root == hidden_host) {
    error = was_mounted ? "Owning Win32 window was destroyed before capture completed"
                        : "Target Win32 view is not mounted in a window";
    return was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted;
  }
  if (!IsWindowVisible(root) || IsIconic(root) || !IsWindowVisible(hwnd)) {
    error = "Target Win32 view or its owning window is hidden or minimized";
    return ViewCaptureStatus::Hidden;
  }
  for (auto cur = view; cur; cur = cur->GetParent()) {
    if (!cur->IsVisible()) {
      error = "Target Win32 view or an ancestor view is hidden";
      return ViewCaptureStatus::Hidden;
    }
  }

  UpdateWindow(root);

  const double scale = ScaleFor(root);
  RECT root_client{};
  GetClientRect(root, &root_client);
  const int client_px_w = root_client.right - root_client.left;
  const int client_px_h = root_client.bottom - root_client.top;
  if (client_px_w <= 0 || client_px_h <= 0) {
    error = "Owning Win32 window has an empty client area";
    return ViewCaptureStatus::EmptyRegion;
  }

  double view_x = 0.0;
  double view_y = 0.0;
  double view_w = 0.0;
  double view_h = 0.0;
  if (hwnd == root) {
    view_w = static_cast<double>(client_px_w) / scale;
    view_h = static_cast<double>(client_px_h) / scale;
  } else {
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr)) {
      error = "Failed to query Win32 view bounds";
      return ViewCaptureStatus::Failed;
    }
    MapWindowPoints(nullptr, root, reinterpret_cast<POINT*>(&wr), 2);
    view_x = static_cast<double>(wr.left) / scale;
    view_y = static_cast<double>(wr.top) / scale;
    view_w = static_cast<double>(wr.right - wr.left) / scale;
    view_h = static_cast<double>(wr.bottom - wr.top) / scale;
  }

  const ViewCaptureStatus region_status =
      ResolveViewLocalRegion(Size{view_w, view_h}, options, out.local_region, error);
  if (region_status != ViewCaptureStatus::Succeeded) {
    return region_status;
  }

  Rectangle effective{
      view_x + out.local_region.x,
      view_y + out.local_region.y,
      out.local_region.width,
      out.local_region.height,
  };

  if (hwnd != root) {
    for (HWND anc = GetAncestor(hwnd, GA_PARENT); anc && IsWindow(anc);
         anc = GetAncestor(anc, GA_PARENT)) {
      RECT arc{};
      GetClientRect(anc, &arc);
      MapWindowPoints(anc, root, reinterpret_cast<POINT*>(&arc), 2);
      const Rectangle anc_rect{
          static_cast<double>(arc.left) / scale,
          static_cast<double>(arc.top) / scale,
          static_cast<double>(arc.right - arc.left) / scale,
          static_cast<double>(arc.bottom - arc.top) / scale,
      };
      if (!IntersectLogicalRect(effective, anc_rect, effective)) {
        error = "Target Win32 view is completely clipped by an ancestor HWND or scroll viewport";
        return ViewCaptureStatus::EmptyRegion;
      }
      if (anc == root) {
        break;
      }
    }
  }
  const Rectangle root_logical{
      0.0,
      0.0,
      static_cast<double>(client_px_w) / scale,
      static_cast<double>(client_px_h) / scale,
  };
  if (!IntersectLogicalRect(effective, root_logical, effective)) {
    error = "Target Win32 view lies outside the owning window client area";
    return ViewCaptureStatus::EmptyRegion;
  }

  if (!LogicalRectToPixelRect(effective, scale, client_px_w, client_px_h, out.client_pixel_rect)) {
    error = "Target Win32 view rounded to an empty pixel region";
    return ViewCaptureStatus::EmptyRegion;
  }

  out.view_hwnd = hwnd;
  out.owning_hwnd = root;
  out.effective_content_rect = effective;
  out.client_pixel_width = client_px_w;
  out.client_pixel_height = client_px_h;
  out.scale_factor = scale;
  return ViewCaptureStatus::Succeeded;
}

void CaptureWin32DirectSnapshot(const std::shared_ptr<View>& view,
                                const ViewCaptureOptions& options,
                                bool was_mounted,
                                const std::shared_ptr<std::atomic<bool>>& cancel,
                                std::function<void(ViewCaptureResult)> finish) {
  auto fail = [&](ViewCaptureStatus status, const std::string& message) {
    ViewCaptureResult r;
    r.status = status;
    r.method = ViewCaptureMethod::DirectSnapshot;
    r.view_backend = ViewBackend::Native;
    r.error_message = message;
    finish(std::move(r));
  };
  if (cancel->load()) {
    fail(ViewCaptureStatus::Cancelled, "View capture was cancelled");
    return;
  }
  if (options.preserve_transparency) {
    fail(ViewCaptureStatus::Unsupported,
         "Classic Win32 GDI DirectSnapshot flattens transparent backgrounds to opaque; "
         "use WinUI 3 DirectSnapshot for per-pixel transparency");
    return;
  }
  if (!options.clip_to_ancestors) {
    fail(ViewCaptureStatus::Unsupported,
         "Classic Win32 child HWNDs are inherently clipped by ancestor HWNDs and window bounds");
    return;
  }

  Win32ResolvedView resolved;
  std::string error;
  const ViewCaptureStatus status = ResolveWin32View(view, options, was_mounted, resolved, error);
  if (status != ViewCaptureStatus::Succeeded) {
    fail(status, error);
    return;
  }

  HDC screen_dc = GetDC(nullptr);
  HDC mem_dc = screen_dc ? CreateCompatibleDC(screen_dc) : nullptr;
  if (!screen_dc || !mem_dc) {
    if (mem_dc) DeleteDC(mem_dc);
    if (screen_dc) ReleaseDC(nullptr, screen_dc);
    fail(ViewCaptureStatus::Failed, "Failed to create Win32 memory DC for DirectSnapshot");
    return;
  }

  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = resolved.client_pixel_width;
  bmi.bmiHeader.biHeight = -resolved.client_pixel_height;  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;

  void* dib_bits = nullptr;
  HBITMAP dib = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &dib_bits, nullptr, 0);
  if (!dib || !dib_bits) {
    if (dib) DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(nullptr, screen_dc);
    fail(ViewCaptureStatus::Failed, "Failed to allocate Win32 DIB section");
    return;
  }

  HGDIOBJ old_obj = SelectObject(mem_dc, dib);
  std::memset(dib_bits, 0,
              static_cast<size_t>(resolved.client_pixel_width) *
                  static_cast<size_t>(resolved.client_pixel_height) * 4);

  // PW_CLIENTONLY | PW_RENDERFULLCONTENT renders the window's composed DWM client
  // surface (including child HWNDs and layered child views) without external occlusion.
  constexpr UINT kPwRenderFullContent = 0x00000002;
  BOOL printed = PrintWindow(resolved.owning_hwnd, mem_dc, PW_CLIENTONLY | kPwRenderFullContent);
  if (!printed) {
    printed = PrintWindow(resolved.owning_hwnd, mem_dc, PW_CLIENTONLY);
  }
  GdiFlush();

  std::shared_ptr<Image> image;
  const int cx = static_cast<int>(resolved.client_pixel_rect.x);
  const int cy = static_cast<int>(resolved.client_pixel_rect.y);
  const int cw = static_cast<int>(resolved.client_pixel_rect.width);
  const int ch = static_cast<int>(resolved.client_pixel_rect.height);

  if (printed && IsWindow(resolved.owning_hwnd)) {
    std::vector<uint8_t> cropped(static_cast<size_t>(cw) * static_cast<size_t>(ch) * 4);
    const auto* src_base = static_cast<const uint8_t*>(dib_bits);
    const size_t src_stride = static_cast<size_t>(resolved.client_pixel_width) * 4;
    const size_t dst_stride = static_cast<size_t>(cw) * 4;
    for (int y = 0; y < ch; ++y) {
      const uint8_t* srow =
          src_base + static_cast<size_t>(y + cy) * src_stride + static_cast<size_t>(cx) * 4;
      uint8_t* drow = cropped.data() + static_cast<size_t>(y) * dst_stride;
      for (int x = 0; x < cw; ++x) {
        drow[x * 4 + 0] = srow[x * 4 + 0];
        drow[x * 4 + 1] = srow[x * 4 + 1];
        drow[x * 4 + 2] = srow[x * 4 + 2];
        drow[x * 4 + 3] = 255;
      }
    }
    image = CreateImageFromBgraPixels(cropped.data(), cw, ch, cw * 4, "PNG");
  }

  SelectObject(mem_dc, old_obj);
  DeleteObject(dib);
  DeleteDC(mem_dc);
  ReleaseDC(nullptr, screen_dc);

  if (!IsWindow(resolved.owning_hwnd)) {
    fail(ViewCaptureStatus::WindowDestroyed, "Owning Win32 window was destroyed during capture");
    return;
  }
  if (!printed || !image) {
    fail(ViewCaptureStatus::Failed, "Win32 PrintWindow DirectSnapshot failed");
    return;
  }

  ViewCaptureResult result;
  result.status = ViewCaptureStatus::Succeeded;
  result.method = ViewCaptureMethod::DirectSnapshot;
  result.view_backend = ViewBackend::Native;
  result.image = std::move(image);
  result.pixel_size = Size{static_cast<double>(cw), static_cast<double>(ch)};
  result.scale_factor = resolved.scale_factor;
  result.pixel_format = ViewCapturePixelFormat::Bgra8Straight;
  result.color_space = ViewCaptureColorSpace::Srgb;
  result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
  result.logical_bounds = resolved.effective_content_rect;
  result.pixel_bounds = resolved.client_pixel_rect;
  result.preserves_transparency = false;
  finish(std::move(result));
}

void StartWindowsWindowCrop(ViewBackend view_backend,
                            HWND owning_hwnd,
                            const Rectangle& effective_content_rect,
                            double scale_factor,
                            const ViewCaptureOptions& options,
                            std::shared_ptr<std::atomic<bool>> cancel,
                            std::function<void(std::function<void()>)> set_cancel_hook,
                            std::function<void(ViewCaptureResult)> finish) {
  auto fail = [&](ViewCaptureStatus status, const std::string& message) {
    ViewCaptureResult r;
    r.status = status;
    r.method = ViewCaptureMethod::WindowCrop;
    r.view_backend = view_backend;
    r.error_message = message;
    finish(std::move(r));
  };

  if (!CaptureBackendSupported()) {
    fail(ViewCaptureStatus::Unsupported,
         "WindowCrop requires Windows.Graphics.Capture (Windows 10 2004+ desktop session)");
    return;
  }
  if (options.preserve_transparency) {
    fail(ViewCaptureStatus::Unsupported,
         "Windows.Graphics.Capture WindowCrop outputs opaque window frames and cannot preserve "
         "transparent backgrounds");
    return;
  }
  if (!owning_hwnd || !IsWindow(owning_hwnd)) {
    fail(ViewCaptureStatus::WindowDestroyed, "Owning window was destroyed before WindowCrop");
    return;
  }

  POINT client_origin{0, 0};
  if (!ClientToScreen(owning_hwnd, &client_origin)) {
    fail(ViewCaptureStatus::Failed, "Failed to map client origin to screen coordinates");
    return;
  }
  RECT win_rect{};
  GetWindowRect(owning_hwnd, &win_rect);
  RECT ext_rect = win_rect;
  if (FAILED(DwmGetWindowAttribute(owning_hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &ext_rect,
                                   sizeof(ext_rect)))) {
    ext_rect = win_rect;
  }
  const int ext_w = ext_rect.right - ext_rect.left;
  const int ext_h = ext_rect.bottom - ext_rect.top;
  const int ext_dx = client_origin.x - ext_rect.left;
  const int ext_dy = client_origin.y - ext_rect.top;
  const int win_w = win_rect.right - win_rect.left;
  const int win_h = win_rect.bottom - win_rect.top;
  const int win_dx = client_origin.x - win_rect.left;
  const int win_dy = client_origin.y - win_rect.top;

  std::shared_ptr<CaptureLease> lease;
  std::shared_ptr<CaptureTarget> target;
  if (options.window_source) {
    lease = std::make_shared<CaptureLease>(options.window_source);
    if (!lease->target) {
      fail(ViewCaptureStatus::Failed, "Provided window_source is invalid or busy");
      return;
    }
    if (!lease->target->MatchesNativeWindow(owning_hwnd)) {
      lease.reset();
      fail(ViewCaptureStatus::Failed,
           "Provided window_source does not match the target view's owning window");
      return;
    }
    target = lease->target;
  } else {
    try {
      Apartment apartment;
      auto win_target = std::make_shared<WindowsTarget>();
      auto factory = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
      check_hresult(factory->CreateForWindow(owning_hwnd, guid_of<GraphicsCaptureItem>(),
                                             put_abi(win_target->item)));
      win_target->kind = CaptureSourceType::Window;
      win_target->raw_hwnd = owning_hwnd;
      win_target->Observe();
      target = std::move(win_target);
    } catch (const hresult_error& e) {
      const HRESULT hr = e.code().value;
      fail(hr == E_ACCESSDENIED ? ViewCaptureStatus::PermissionDenied : ViewCaptureStatus::Failed,
           Failure(e));
      return;
    } catch (...) {
      fail(ViewCaptureStatus::Failed, "Failed to create GraphicsCaptureItem for owning window");
      return;
    }
  }

  set_cancel_hook([cancel]() { cancel->store(true); });

  ScreenCaptureOptions wgc_opts;
  wgc_opts.include_cursor = options.include_cursor;

  try {
    std::thread([target = std::move(target), lease = std::move(lease), wgc_opts, view_backend,
                 owning_hwnd, effective_content_rect, scale_factor, ext_w, ext_h, ext_dx, ext_dy,
                 win_w, win_h, win_dx, win_dy, cancel, finish = std::move(finish)]() mutable {
      ViewCaptureResult result;
      result.method = ViewCaptureMethod::WindowCrop;
      result.view_backend = view_backend;
      try {
        std::string open_error;
        auto stream = target->Open(wgc_opts, 30.0, *cancel, open_error);
        if (!stream) {
          if (!IsWindow(owning_hwnd)) {
            result.status = ViewCaptureStatus::WindowDestroyed;
            result.error_message = "Owning window was destroyed during WindowCrop";
          } else if (cancel->load()) {
            result.status = ViewCaptureStatus::Cancelled;
            result.error_message = "View capture was cancelled";
          } else {
            result.status = ViewCaptureStatus::Failed;
            result.error_message =
                open_error.empty() ? "Failed to open Windows Graphics Capture stream" : open_error;
          }
        } else {
          auto deadline = CaptureClock::now() + std::chrono::seconds(15);
          std::shared_ptr<CaptureFrame> frame;
          std::string frame_error;
          while (CaptureClock::now() < deadline && frame_error.empty() && !cancel->load() &&
                 IsWindow(owning_hwnd)) {
            frame = stream->NextFrame(100, frame_error);
            if (frame) break;
          }
          std::string stop_error;
          stream->Stop(stop_error);
          stream.reset();

          if (!IsWindow(owning_hwnd)) {
            result.status = ViewCaptureStatus::WindowDestroyed;
            result.error_message = "Owning window was destroyed during WindowCrop";
          } else if (cancel->load()) {
            result.status = ViewCaptureStatus::Cancelled;
            result.error_message = "View capture was cancelled";
          } else if (!frame_error.empty()) {
            result.status = ViewCaptureStatus::Failed;
            result.error_message = frame_error;
          } else if (!frame) {
            result.status = ViewCaptureStatus::Failed;
            result.error_message = "Timed out waiting for WGC window frame";
          } else {
            int offset_x = ext_dx;
            int offset_y = ext_dy;
            if (frame->width == win_w && frame->height == win_h &&
                !(frame->width == ext_w && frame->height == ext_h)) {
              offset_x = win_dx;
              offset_y = win_dy;
            }
            Rectangle client_px{0.0, 0.0, 0.0, 0.0};
            if (!LogicalRectToPixelRect(effective_content_rect, scale_factor, 0, 0, client_px)) {
              result.status = ViewCaptureStatus::EmptyRegion;
              result.error_message = "View bounds rounded to an empty pixel region";
            } else {
              const double left =
                  std::clamp(client_px.x + static_cast<double>(offset_x), 0.0,
                             static_cast<double>(frame->width));
              const double top =
                  std::clamp(client_px.y + static_cast<double>(offset_y), 0.0,
                             static_cast<double>(frame->height));
              const double right =
                  std::clamp(client_px.x + client_px.width + static_cast<double>(offset_x), 0.0,
                             static_cast<double>(frame->width));
              const double bottom =
                  std::clamp(client_px.y + client_px.height + static_cast<double>(offset_y), 0.0,
                             static_cast<double>(frame->height));
              if (right <= left || bottom <= top) {
                result.status = ViewCaptureStatus::EmptyRegion;
                result.error_message = "View bounds fall outside the captured WGC window frame";
              } else {
                const Rectangle crop_px{left, top, right - left, bottom - top};
                ScreenCaptureOptions crop_opts;
                crop_opts.crop_enabled = true;
                crop_opts.crop = crop_px;
                CaptureFrame cropped;
                if (!CropCaptureFrame(*frame, crop_opts, cropped)) {
                  result.status = ViewCaptureStatus::Failed;
                  result.error_message = "Failed to crop WGC window frame to view bounds";
                } else {
                  auto image = CaptureFrameImage(cropped);
                  if (!image) {
                    result.status = ViewCaptureStatus::Failed;
                    result.error_message = "Failed to create Image from cropped WGC frame";
                  } else {
                    result.status = ViewCaptureStatus::Succeeded;
                    result.image = std::move(image);
                    result.pixel_size = Size{static_cast<double>(cropped.width),
                                             static_cast<double>(cropped.height)};
                    result.scale_factor = scale_factor;
                    result.pixel_format = ViewCapturePixelFormat::Bgra8Straight;
                    result.color_space = ViewCaptureColorSpace::Srgb;
                    result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
                    result.logical_bounds = effective_content_rect;
                    result.pixel_bounds = crop_px;
                    result.preserves_transparency = false;
                  }
                }
              }
            }
          }
        }
      } catch (const hresult_error& e) {
        result.status = e.code().value == E_ACCESSDENIED ? ViewCaptureStatus::PermissionDenied
                                                         : ViewCaptureStatus::Failed;
        result.error_message = Failure(e);
      } catch (const std::exception& e) {
        result.status = ViewCaptureStatus::Failed;
        result.error_message = e.what();
      } catch (...) {
        result.status = ViewCaptureStatus::Failed;
        result.error_message = "Unexpected error during Windows WindowCrop";
      }
      lease.reset();
      finish(std::move(result));
    }).detach();
  } catch (...) {
    lease.reset();
    fail(ViewCaptureStatus::Failed, "Failed to start WindowCrop worker thread");
  }
}

}  // namespace

bool CaptureViewBackendSupported(ViewBackend backend, ViewCaptureMethod method) {
  if (backend != ViewBackend::Native && backend != ViewBackend::WinUI3) {
    return false;
  }
  if (!View::IsBackendSupported(backend)) {
    return false;
  }
  if (method == ViewCaptureMethod::Auto || method == ViewCaptureMethod::DirectSnapshot) {
    return true;
  }
  if (method == ViewCaptureMethod::WindowCrop) {
    return CaptureBackendSupported();
  }
  return false;
}

bool IsViewMountedNow(const std::shared_ptr<View>& view) {
  if (!view) {
    return false;
  }
  auto& impl = ViewInternal::Of(*view);
  if (view->GetBackend() == ViewBackend::WinUI3) {
    return impl.platform && impl.platform->xaml && impl.platform->xaml->IsMountedForCapture();
  }
  HWND hwnd = static_cast<HWND>(view->GetNativeObject());
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  HWND root = GetAncestor(hwnd, GA_ROOT);
  HWND hidden_host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  return root != nullptr && IsWindow(root) && root != hidden_host;
}

void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)> set_cancel_hook,
    std::function<void(ViewCaptureResult)> finish) {
  const ViewBackend backend = view->GetBackend();
  auto& impl = ViewInternal::Of(*view);

  // Independent WinUI 3 path (ViewBackend::WinUI3).
  if (backend == ViewBackend::WinUI3) {
    if (!impl.platform || !impl.platform->xaml) {
      ViewCaptureResult r;
      r.status = ViewCaptureStatus::Unsupported;
      r.method = resolved_method;
      r.view_backend = ViewBackend::WinUI3;
      r.error_message = "WinUI 3 XamlView backend is unavailable for this view";
      finish(std::move(r));
      return;
    }
    if (resolved_method == ViewCaptureMethod::DirectSnapshot) {
      impl.platform->xaml->CaptureDirectSnapshot(options, was_mounted, std::move(cancel),
                                                 std::move(set_cancel_hook), std::move(finish));
      return;
    }
    WinUI3ViewCaptureInfo info;
    std::string error;
    const ViewCaptureStatus status =
        impl.platform->xaml->ResolveCaptureInfo(options, was_mounted, info, error);
    if (status != ViewCaptureStatus::Succeeded) {
      ViewCaptureResult r;
      r.status = status;
      r.method = ViewCaptureMethod::WindowCrop;
      r.view_backend = ViewBackend::WinUI3;
      r.error_message = error;
      finish(std::move(r));
      return;
    }
    StartWindowsWindowCrop(ViewBackend::WinUI3, static_cast<HWND>(info.owning_hwnd),
                           info.effective_content_rect, info.scale_factor, options,
                           std::move(cancel), std::move(set_cancel_hook), std::move(finish));
    return;
  }

  // Independent Classic Win32/GDI path (ViewBackend::Native).
  if (resolved_method == ViewCaptureMethod::DirectSnapshot) {
    CaptureWin32DirectSnapshot(view, options, was_mounted, cancel, std::move(finish));
    return;
  }

  Win32ResolvedView resolved;
  std::string error;
  const ViewCaptureStatus status = ResolveWin32View(view, options, was_mounted, resolved, error);
  if (status != ViewCaptureStatus::Succeeded) {
    ViewCaptureResult r;
    r.status = status;
    r.method = ViewCaptureMethod::WindowCrop;
    r.view_backend = ViewBackend::Native;
    r.error_message = error;
    finish(std::move(r));
    return;
  }
  StartWindowsWindowCrop(ViewBackend::Native, resolved.owning_hwnd, resolved.effective_content_rect,
                         resolved.scale_factor, options, std::move(cancel),
                         std::move(set_cancel_hook), std::move(finish));
}
}  // namespace nativeapi::detail

namespace nativeapi {
bool ScreenCapturer::HasPermission() { return false; }
bool ScreenCapturer::RequestPermission() { return false; }
bool ScreenCapturer::OpenPermissionSettings() {
  return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open",
      L"ms-settings:privacy-graphicsCaptureProgrammatic", nullptr, nullptr, SW_SHOW)) > 32;
}
}  // namespace nativeapi
