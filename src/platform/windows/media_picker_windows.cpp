#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wincodec.h>
#include <wrl/client.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../file_dialog.h"
#include "../../foundation/base64.h"
#include "../../foundation/log.h"
#include "../../media_picker.h"
#include "../../media_picker_internal.h"
#include "../shared/file_io_common.h"
#include "file_io_windows.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

struct ScopedComInit {
  HRESULT hr = E_FAIL;
  ScopedComInit() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ScopedComInit() {
    if (SUCCEEDED(hr)) {
      CoUninitialize();
    }
  }
};

Size ProbeWindowsImagePixelSize(const std::string& path) {
  ScopedComInit com;
  Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory))) ||
      !factory) {
    return detail::ProbeImagePixelSizeFromFile(path);
  }
  const std::wstring wide = win_file_io::Utf8PathToWide(path);
  Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(factory->CreateDecoderFromFilename(wide.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder)) ||
      !decoder) {
    return detail::ProbeImagePixelSizeFromFile(path);
  }
  Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
  UINT w = 0;
  UINT h = 0;
  if (SUCCEEDED(decoder->GetFrame(0, &frame)) && frame && SUCCEEDED(frame->GetSize(&w, &h)) &&
      w > 0 && h > 0) {
    return {static_cast<double>(w), static_cast<double>(h)};
  }
  return detail::ProbeImagePixelSizeFromFile(path);
}

void ProbeWindowsVideoMetadata(const std::string& path, Size& size_out, double& duration_out) {
  size_out = {0.0, 0.0};
  duration_out = 0.0;
  ScopedComInit com;
  if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET))) {
    return;
  }
  {
    const std::wstring wide = win_file_io::Utf8PathToWide(path);
    Microsoft::WRL::ComPtr<IMFSourceReader> reader;
    if (SUCCEEDED(MFCreateSourceReaderFromURL(wide.c_str(), nullptr, &reader)) && reader) {
      PROPVARIANT var;
      PropVariantInit(&var);
      if (SUCCEEDED(reader->GetPresentationAttribute(
              static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &var))) {
        if (var.vt == VT_UI8) {
          duration_out = static_cast<double>(var.uhVal.QuadPart) / 10000000.0;
        } else if (var.vt == VT_I8) {
          duration_out = static_cast<double>(var.hVal.QuadPart) / 10000000.0;
        }
        PropVariantClear(&var);
      }

      Microsoft::WRL::ComPtr<IMFMediaType> media_type;
      if (SUCCEEDED(reader->GetNativeMediaType(
              static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, &media_type)) &&
          media_type) {
        UINT32 w = 0;
        UINT32 h = 0;
        if (SUCCEEDED(MFGetAttributeSize(media_type.Get(), MF_MT_FRAME_SIZE, &w, &h)) && w > 0 &&
            h > 0) {
          size_out = {static_cast<double>(w), static_cast<double>(h)};
        }
      }
    }
  }
  MFShutdown();
}

bool EncodeWicScaledImageToPngBytes(const std::string& path,
                                    int max_dimension_px,
                                    std::vector<uint8_t>& out_png) {
  ScopedComInit com;
  Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory))) ||
      !factory) {
    return false;
  }
  const std::wstring wide = win_file_io::Utf8PathToWide(path);
  Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(factory->CreateDecoderFromFilename(wide.c_str(), nullptr, GENERIC_READ,
                                                WICDecodeMetadataCacheOnDemand, &decoder)) ||
      !decoder) {
    return false;
  }
  Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, &frame)) || !frame) {
    return false;
  }
  UINT w = 0;
  UINT h = 0;
  if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0) {
    return false;
  }

  const Size target = detail::ComputeScaledDimensions(
      {static_cast<double>(w), static_cast<double>(h)}, max_dimension_px);
  const UINT dst_w = static_cast<UINT>(std::max(1.0, target.width));
  const UINT dst_h = static_cast<UINT>(std::max(1.0, target.height));

  Microsoft::WRL::ComPtr<IWICBitmapSource> source = frame;
  if (dst_w != w || dst_h != h) {
    Microsoft::WRL::ComPtr<IWICBitmapScaler> scaler;
    if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) && scaler &&
        SUCCEEDED(scaler->Initialize(frame.Get(), dst_w, dst_h, WICBitmapInterpolationModeFant))) {
      source = scaler;
    }
  }

  Microsoft::WRL::ComPtr<IStream> mem_stream;
  if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &mem_stream)) || !mem_stream) {
    return false;
  }
  Microsoft::WRL::ComPtr<IWICBitmapEncoder> encoder;
  if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) || !encoder ||
      FAILED(encoder->Initialize(mem_stream.Get(), WICBitmapEncoderNoCache))) {
    return false;
  }
  Microsoft::WRL::ComPtr<IWICBitmapFrameEncode> encode_frame;
  if (FAILED(encoder->CreateNewFrame(&encode_frame, nullptr)) || !encode_frame ||
      FAILED(encode_frame->Initialize(nullptr)) ||
      FAILED(encode_frame->SetSize(dst_w, dst_h)) ||
      FAILED(encode_frame->WriteSource(source.Get(), nullptr)) ||
      FAILED(encode_frame->Commit()) || FAILED(encoder->Commit())) {
    return false;
  }

  HGLOBAL hglobal = nullptr;
  if (FAILED(GetHGlobalFromStream(mem_stream.Get(), &hglobal)) || !hglobal) {
    return false;
  }
  const SIZE_T byte_len = GlobalSize(hglobal);
  void* ptr = GlobalLock(hglobal);
  if (!ptr || byte_len == 0) {
    if (ptr) GlobalUnlock(hglobal);
    return false;
  }
  out_png.assign(static_cast<const uint8_t*>(ptr),
                 static_cast<const uint8_t*>(ptr) + byte_len);
  GlobalUnlock(hglobal);
  return true;
}

std::shared_ptr<MediaAsset> ImportDesktopFileOnWorker(const std::string& src_path,
                                                      const MediaPickOptions& options,
                                                      const std::string& cache_root) {
  if (src_path.empty()) {
    return nullptr;
  }
  const std::string file_name = file_io::ExtractDisplayName(src_path);
  const std::string mime_type = detail::InferMediaMimeType(file_name);
  const MediaType media_type = detail::InferMediaTypeFromMimeOrName(mime_type, file_name);

  const std::string dst_path = detail::GenerateMediaCacheFilePath(cache_root, file_name);
  if (dst_path.empty()) {
    return nullptr;
  }

  int64_t written = 0;
  if (win_file_io::StreamCopyWindowsFile(src_path, dst_path, &written) != FileReadTextStatus::Ok) {
    return nullptr;
  }

  Size pixel_size{0.0, 0.0};
  double duration = 0.0;
  if (media_type == MediaType::Image) {
    pixel_size = ProbeWindowsImagePixelSize(dst_path);
    if (options.max_dimension_px > 0 &&
        std::max(pixel_size.width, pixel_size.height) >
            static_cast<double>(options.max_dimension_px)) {
      std::vector<uint8_t> scaled_png;
      if (EncodeWicScaledImageToPngBytes(dst_path, options.max_dimension_px, scaled_png) &&
          !scaled_png.empty()) {
        const std::string tmp_path = dst_path + ".tmp";
        const std::wstring wide_tmp = win_file_io::Utf8PathToWide(tmp_path);
        const std::wstring wide_dst = win_file_io::Utf8PathToWide(dst_path);
        HANDLE h = CreateFileW(wide_tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
          DWORD dw_written = 0;
          const BOOL write_ok =
              WriteFile(h, scaled_png.data(), static_cast<DWORD>(scaled_png.size()), &dw_written,
                        nullptr) &&
              dw_written == scaled_png.size();
          CloseHandle(h);
          if (write_ok && MoveFileExW(wide_tmp.c_str(), wide_dst.c_str(),
                                      MOVEFILE_REPLACE_EXISTING)) {
            written = static_cast<int64_t>(dw_written);
            pixel_size = ProbeWindowsImagePixelSize(dst_path);
          } else {
            DeleteFileW(wide_tmp.c_str());
          }
        }
      }
    }
  } else if (media_type == MediaType::Video) {
    ProbeWindowsVideoMetadata(dst_path, pixel_size, duration);
  }

  detail::MediaAssetData data;
  data.media_type = media_type;
  data.source_uri = "file:///" + src_path;
  data.local_path = dst_path;
  data.file_name = file_name;
  data.mime_type = mime_type;
  data.byte_size = written;
  data.pixel_size = pixel_size;
  data.duration = duration;
  data.owns_local_copy = true;
  return detail::MediaPickerAccess::CreateAsset(std::move(data));
}

}  // namespace

class MediaPicker::Impl {};

MediaPicker::MediaPicker() : pimpl_(std::make_unique<Impl>()) {}

MediaPicker::~MediaPicker() = default;

MediaPicker& MediaPicker::GetInstance() {
  static MediaPicker instance;
  return instance;
}

bool MediaPicker::IsSupported() {
  return true;
}

bool MediaPicker::IsCameraSupported() {
  return false;
}

void MediaPicker::PickMedia(const MediaPickOptions& options,
                            std::function<void(std::shared_ptr<MediaPickSession>)> callback) {
  detail::OnceMediaCallback<std::shared_ptr<MediaPickSession>> once(std::move(callback));

  const FileDialogMode mode =
      (options.max_selection == 1) ? FileDialogMode::OpenFile : FileDialogMode::OpenFiles;
  auto dialog = std::make_shared<FileDialog>(mode);
  dialog->SetFileTypes(detail::GetMediaExtensionsForFilter(options.filter));

  dialog->OpenAsync([dialog, options, once](bool accepted) {
    const FileDialogResult res = dialog->GetResult();
    if (!accepted || res != FileDialogResult::Accepted) {
      if (res == FileDialogResult::Cancelled) {
        once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      } else if (res == FileDialogResult::PermissionDenied) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::PermissionDenied, {}, dialog->GetLastError()));
      } else if (res == FileDialogResult::Unsupported) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Unsupported, {}, dialog->GetLastError()));
      } else {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, dialog->GetLastError()));
      }
      return;
    }

    std::vector<std::string> paths = dialog->GetPaths();
    if (paths.empty()) {
      once.Complete(detail::MediaPickerAccess::CreateSession(MediaPickStatus::Cancelled));
      return;
    }
    if (options.max_selection > 0 &&
        paths.size() > static_cast<size_t>(options.max_selection)) {
      paths.resize(static_cast<size_t>(options.max_selection));
    }

    const std::string cache_root = detail::ResolveMediaCacheRoot();
    (void)IsMainThread();
    std::thread([paths = std::move(paths), options, cache_root, once]() {
      std::vector<std::shared_ptr<MediaAsset>> assets;
      assets.reserve(paths.size());
      for (const auto& path : paths) {
        auto asset = ImportDesktopFileOnWorker(path, options, cache_root);
        if (asset) {
          assets.push_back(std::move(asset));
        }
      }
      if (assets.empty()) {
        once.Complete(detail::MediaPickerAccess::CreateSession(
            MediaPickStatus::Failed, {}, "Failed to cache selected media files"));
        return;
      }
      once.Complete(
          detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, std::move(assets)));
    }).detach();
  });
}

void MediaPicker::CaptureFromCamera(const CameraCaptureOptions& /*options*/,
                                    std::function<void(const CameraCaptureResult&)> callback) {
  detail::OnceMediaCallback<CameraCaptureResult> once(std::move(callback));
  once.Complete(CameraCaptureResult{
      MediaPickStatus::Unsupported, nullptr, "Camera capture is not supported on Windows"});
}

namespace detail {

std::shared_ptr<Image> LoadMediaThumbnailPlatform(const MediaAssetData& data,
                                                  int max_dimension_px) {
  if (data.local_path.empty() || data.media_type == MediaType::Video) {
    return nullptr;
  }
  std::vector<uint8_t> png_bytes;
  if (EncodeWicScaledImageToPngBytes(data.local_path, max_dimension_px, png_bytes) &&
      !png_bytes.empty()) {
    const std::string b64 = "data:image/png;base64," +
                            detail::Base64(png_bytes.data(), png_bytes.size());
    auto img = Image::FromBase64(b64);
    if (img) {
      return img;
    }
  }
  return Image::FromFile(data.local_path);
}

}  // namespace detail
}  // namespace nativeapi
