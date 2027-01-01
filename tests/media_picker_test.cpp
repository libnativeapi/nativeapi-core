#include "../src/capi/media_picker_c.h"
#include "../src/foundation/base64.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/handle_table.h"
#include "../src/foundation/id_allocator.h"
#include "../src/media_picker.h"
#include "../src/media_picker_internal.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace nativeapi;

int g_checks = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

class FakeMainThread {
 public:
  FakeMainThread() : main_id_(std::this_thread::get_id()) {
    SetMainThreadDispatcher(
        [this](std::function<void()> fn) {
          std::lock_guard<std::mutex> lock(mutex_);
          queue_.push_back(std::move(fn));
          return true;
        },
        [this]() { return std::this_thread::get_id() == main_id_; });
  }

  ~FakeMainThread() { SetMainThreadDispatcher(nullptr, nullptr); }

  size_t Drain() {
    size_t ran = 0;
    while (true) {
      std::deque<std::function<void()>> batch;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
          break;
        }
        batch.swap(queue_);
      }
      for (auto& fn : batch) {
        if (fn) {
          fn();
          ++ran;
        }
      }
    }
    return ran;
  }

  bool WaitAndDrain(const std::function<bool()>& done, int timeout_ms = 5000) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (!done()) {
      Drain();
      if (done()) {
        return true;
      }
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Drain();
    return true;
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

std::string WriteTempBytes(const std::string& name, const std::vector<uint8_t>& bytes) {
  const std::string path =
      detail::GenerateMediaCacheFilePath(detail::ResolveMediaCacheRoot(), name);
  Check(!path.empty(), "GenerateMediaCacheFilePath returned non-empty path for " + name);
  std::ofstream out(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc);
  Check(static_cast<bool>(out), "open temp file for writing: " + path);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  out.close();
  Check(out.good(), "write temp file succeeded: " + path);
  return path;
}

// Valid 1x1 red PNG image (67 bytes).
std::vector<uint8_t> MakeValid1x1Png() {
  return {
      0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,  // PNG signature
      0x00, 0x00, 0x00, 0x0D, 'I',  'H',  'D',  'R',   // IHDR chunk
      0x00, 0x00, 0x00, 0x01,                          // width = 1
      0x00, 0x00, 0x00, 0x01,                          // height = 1
      0x08, 0x02, 0x00, 0x00, 0x00,                    // 8-bit RGB
      0x90, 0x77, 0x53, 0xDE,                          // IHDR CRC
      0x00, 0x00, 0x00, 0x0C, 'I',  'D',  'A',  'T',   // IDAT chunk
      0x08, 0xD7, 0x63, 0xF8, 0xCF, 0xC0, 0x00, 0x00,
      0x03, 0x01, 0x01, 0x00,
      0x18, 0xDD, 0x8D, 0xB0,                          // IDAT CRC
      0x00, 0x00, 0x00, 0x00, 'I',  'E',  'N',  'D',   // IEND chunk
      0xAE, 0x42, 0x60, 0x82                           // IEND CRC
  };
}

void TestIdTypeTags46And47() {
  static_assert(IdTypeTag<MediaAsset>::value == 46, "MediaAsset IdTypeTag must be slot 46");
  static_assert(IdTypeTag<MediaPickSession>::value == 47,
                "MediaPickSession IdTypeTag must be slot 47");
  Check(IdTypeTag<MediaAsset>::value == 46u, "IdTypeTag<MediaAsset> equals 46");
  Check(IdTypeTag<MediaPickSession>::value == 47u, "IdTypeTag<MediaPickSession> equals 47");

  detail::MediaAssetData asset_data;
  asset_data.media_type = MediaType::Image;
  asset_data.source_uri = "content://media/external/images/42";
  asset_data.local_path = "/tmp/fake_42.jpg";
  asset_data.file_name = "fake_42.jpg";
  asset_data.mime_type = "image/jpeg";
  asset_data.byte_size = 12345;
  asset_data.pixel_size = {1920.0, 1080.0};
  asset_data.owns_local_copy = false;
  auto asset = detail::MediaPickerAccess::CreateAsset(std::move(asset_data));

  auto session = detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, {asset}, {});

  const HandleValue asset_h = HandleTable::GetInstance().Insert(asset);
  const HandleValue session_h = HandleTable::GetInstance().Insert(session);
  Check(asset_h != kInvalidHandle, "MediaAsset inserts into HandleTable");
  Check(session_h != kInvalidHandle, "MediaPickSession inserts into HandleTable");
  Check(HandleTable::GetInstance().GetTypeTag(asset_h) == 46u, "HandleTable tag 46 for MediaAsset");
  Check(HandleTable::GetInstance().GetTypeTag(session_h) == 47u,
        "HandleTable tag 47 for MediaPickSession");

  // Type confusion check: asset handle cannot resolve as MediaPickSession and vice versa.
  Check(HandleTable::GetInstance().Resolve<MediaPickSession>(asset_h) == nullptr,
        "MediaAsset handle rejected as MediaPickSession");
  Check(HandleTable::GetInstance().Resolve<MediaAsset>(session_h) == nullptr,
        "MediaPickSession handle rejected as MediaAsset");

  Check(HandleTable::GetInstance().Release(asset_h), "Release MediaAsset handle");
  Check(HandleTable::GetInstance().Release(session_h), "Release MediaPickSession handle");
}

void TestAssetAndSessionGetters() {
  detail::MediaAssetData live;
  live.media_type = MediaType::LivePhoto;
  live.source_uri = "ph://live-123";
  live.local_path = "/tmp/live_123.heic";
  live.file_name = "live_123.heic";
  live.mime_type = "image/heic";
  live.byte_size = 987654;
  live.pixel_size = {4032.0, 3024.0};
  live.duration = 0.0;
  live.paired_video_local_path = "/tmp/live_123.mov";
  live.owns_local_copy = false;
  auto live_asset = detail::MediaPickerAccess::CreateAsset(std::move(live));

  Check(live_asset->GetMediaType() == MediaType::LivePhoto, "LivePhoto media type");
  Check(live_asset->GetSourceUri() == "ph://live-123", "source URI preserved");
  Check(live_asset->GetLocalPath() == "/tmp/live_123.heic", "local path preserved");
  Check(live_asset->GetFileName() == "live_123.heic", "file name preserved");
  Check(live_asset->GetMimeType() == "image/heic", "MIME type preserved");
  Check(live_asset->GetByteSize() == 987654, "byte size preserved");
  Check(live_asset->GetPixelSize().width == 4032.0 && live_asset->GetPixelSize().height == 3024.0,
        "pixel size preserved");
  Check(live_asset->GetDuration() == 0.0, "still duration is 0");
  Check(live_asset->GetPairedVideoLocalPath().has_value() &&
            *live_asset->GetPairedVideoLocalPath() == "/tmp/live_123.mov",
        "paired video path preserved");

  detail::MediaAssetData vid;
  vid.source_uri = "file://media/video/9.mp4";
  vid.local_path = "/tmp/clip.mp4";
  vid.byte_size = 104857600;
  vid.pixel_size = {3840.0, 2160.0};
  vid.duration = 42.5;
  vid.owns_local_copy = false;
  auto vid_asset = detail::MediaPickerAccess::CreateAsset(std::move(vid));
  Check(vid_asset->GetMediaType() == MediaType::Video, "inferred Video type");
  Check(vid_asset->GetMimeType() == "video/mp4", "inferred video/mp4 MIME");
  Check(vid_asset->GetFileName() == "clip.mp4", "inferred file name");
  Check(vid_asset->GetDuration() == 42.5, "video duration preserved");
  Check(!vid_asset->GetPairedVideoLocalPath().has_value(), "video has no paired video");

  auto session = detail::MediaPickerAccess::CreateSession(
      MediaPickStatus::Ok, {live_asset, vid_asset}, {});
  Check(session->GetStatus() == MediaPickStatus::Ok, "session status Ok");
  Check(session->GetErrorMessage().empty(), "session error empty on Ok");
  const auto assets = session->GetAssets();
  Check(assets.size() == 2 && assets[0] == live_asset && assets[1] == vid_asset,
        "session preserves asset order");

  auto failed = detail::MediaPickerAccess::CreateSession(
      MediaPickStatus::PermissionDenied, {}, "Camera permission denied");
  Check(failed->GetStatus() == MediaPickStatus::PermissionDenied, "failed session status");
  Check(failed->GetErrorMessage() == "Camera permission denied", "failed session error message");
  Check(failed->GetAssets().empty(), "failed session has no assets");
}

void TestMetadataAndProbingHelpers() {
  Check(detail::InferMediaMimeType("IMG_001.HEIC") == "image/heic", "HEIC MIME");
  Check(detail::InferMediaMimeType("clip.MOV") == "video/quicktime", "MOV MIME");
  Check(detail::InferMediaMimeType("photo.webp") == "image/webp", "WebP MIME");
  Check(detail::InferMediaTypeFromMimeOrName("image/jpeg", "x") == MediaType::Image,
        "image/jpeg -> Image");
  Check(detail::InferMediaTypeFromMimeOrName("video/mp4", "x") == MediaType::Video,
        "video/mp4 -> Video");
  Check(detail::InferMediaTypeFromMimeOrName("", "movie.mkv") == MediaType::Video,
        "mkv fallback -> Video");

  const auto img_exts = detail::GetMediaExtensionsForFilter(MediaFilter::Images);
  const auto vid_exts = detail::GetMediaExtensionsForFilter(MediaFilter::Videos);
  const auto both_exts = detail::GetMediaExtensionsForFilter(MediaFilter::ImagesAndVideos);
  Check(!img_exts.empty() && !vid_exts.empty(), "filter extension lists non-empty");
  Check(both_exts.size() == img_exts.size() + vid_exts.size(),
        "ImagesAndVideos combines Images and Videos");

  Check(std::fabs(detail::ClampImageQuality(-0.5) - 0.9) < 1e-9, "negative quality -> 0.9");
  Check(std::fabs(detail::ClampImageQuality(std::numeric_limits<double>::quiet_NaN()) - 0.9) < 1e-9,
        "NaN quality -> 0.9");
  Check(std::fabs(detail::ClampImageQuality(1.5) - 1.0) < 1e-9, "quality > 1 -> 1.0");
  Check(std::fabs(detail::ClampImageQuality(0.75) - 0.75) < 1e-9, "quality 0.75 preserved");

  Check(detail::NormalizeThumbnailMaxDimension(0) == 256, "0 max_dim -> 256");
  Check(detail::NormalizeThumbnailMaxDimension(99999) == 4096, "clamped upper max_dim -> 4096");
  Check(detail::NormalizeThumbnailMaxDimension(320) == 320, "normal max_dim preserved");

  const Size scaled = detail::ComputeScaledDimensions({4000.0, 2000.0}, 1000);
  Check(scaled.width == 1000.0 && scaled.height == 500.0, "scaled 4000x2000 -> 1000x500");
  const Size not_upscaled = detail::ComputeScaledDimensions({300.0, 200.0}, 1000);
  Check(not_upscaled.width == 300.0 && not_upscaled.height == 200.0, "never upscales smaller image");

  // Header-only pixel probing: PNG (320x240)
  std::vector<uint8_t> png_hdr = {
      0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
      0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R',
      0x00, 0x00, 0x01, 0x40,  // 320
      0x00, 0x00, 0x00, 0xF0,  // 240
  };
  const std::string png_path = WriteTempBytes("probe.png", png_hdr);
  const Size png_sz = detail::ProbeImagePixelSizeFromFile(png_path);
  Check(png_sz.width == 320.0 && png_sz.height == 240.0, "PNG header probe 320x240");
  Check(detail::RemoveMediaCacheFile(png_path), "cleanup probe.png");

  // Header-only pixel probing: GIF (640x480)
  std::vector<uint8_t> gif_hdr = {'G', 'I', 'F', '8', '9', 'a', 0x80, 0x02, 0xE0, 0x01};
  const std::string gif_path = WriteTempBytes("probe.gif", gif_hdr);
  const Size gif_sz = detail::ProbeImagePixelSizeFromFile(gif_path);
  Check(gif_sz.width == 640.0 && gif_sz.height == 480.0, "GIF header probe 640x480");
  Check(detail::RemoveMediaCacheFile(gif_path), "cleanup probe.gif");

  // Header-only pixel probing: JPEG SOF0 (800x600) + Motion Photo MP4 trailer extraction
  std::vector<uint8_t> jpeg_motion = {
      0xFF, 0xD8,                                // SOI
      0xFF, 0xC0, 0x00, 0x0B, 0x08,              // SOF0 header
      0x02, 0x58,                                // height = 600
      0x03, 0x20,                                // width = 800
      0x01, 0x01, 0x11, 0x00,
      0xFF, 0xD9,                                // EOI
      // Embedded MP4 trailer: 20-byte ftyp box + 8-byte mdat
      0x00, 0x00, 0x00, 0x14, 'f', 't', 'y', 'p',
      'm',  'p',  '4',  '2',  0x00, 0x00, 0x00, 0x00, 'm', 'p', '4', '2',
      0x00, 0x00, 0x00, 0x08, 'm', 'd', 'a', 't',
  };
  const std::string motion_path = WriteTempBytes("motion.jpg", jpeg_motion);
  const Size jpeg_sz = detail::ProbeImagePixelSizeFromFile(motion_path);
  Check(jpeg_sz.width == 800.0 && jpeg_sz.height == 600.0, "JPEG SOF0 header probe 800x600");

  const std::string extracted_mp4 =
      detail::GenerateMediaCacheFilePath(detail::ResolveMediaCacheRoot(), "extracted.mp4");
  Check(detail::ExtractEmbeddedMotionPhotoVideo(motion_path, extracted_mp4),
        "ExtractEmbeddedMotionPhotoVideo extracts MP4 trailer");
  std::ifstream mp4_in(std::filesystem::u8path(extracted_mp4), std::ios::binary);
  std::vector<uint8_t> mp4_bytes((std::istreambuf_iterator<char>(mp4_in)), {});
  mp4_in.close();
  Check(mp4_bytes.size() == 28 && mp4_bytes[4] == 'f' && mp4_bytes[5] == 't' &&
            mp4_bytes[6] == 'y' && mp4_bytes[7] == 'p',
        "extracted MP4 trailer starts with ftyp box and matches exact length");
  Check(detail::RemoveMediaCacheFile(motion_path), "cleanup motion.jpg");
  Check(detail::RemoveMediaCacheFile(extracted_mp4), "cleanup extracted.mp4");
}

void TestThumbnailAndReleaseLocalCopy() {
  FakeMainThread main_thread;
  const std::string img_path = WriteTempBytes("thumb_src.png", MakeValid1x1Png());
  const std::string paired_path = WriteTempBytes("thumb_paired.mov", {'m', 'o', 'v', '!'});

  detail::MediaAssetData data;
  data.media_type = MediaType::LivePhoto;
  data.source_uri = "file://" + img_path;
  data.local_path = img_path;
  data.file_name = "thumb_src.png";
  data.mime_type = "image/png";
  data.byte_size = static_cast<int64_t>(MakeValid1x1Png().size());
  data.pixel_size = {1.0, 1.0};
  data.paired_video_local_path = paired_path;
  data.owns_local_copy = true;
  auto asset = detail::MediaPickerAccess::CreateAsset(std::move(data));

  std::atomic<bool> called{false};
  bool thumb_ok = false;
  std::shared_ptr<Image> thumb_img;
  asset->LoadThumbnail(128, [&](bool ok, std::shared_ptr<Image> img) {
    Check(IsMainThread(), "LoadThumbnail callback runs on main thread");
    thumb_ok = ok;
    thumb_img = std::move(img);
    called.store(true, std::memory_order_release);
  });
  Check(main_thread.WaitAndDrain([&] { return called.load(std::memory_order_acquire); }),
        "LoadThumbnail callback completed");
  Check(thumb_ok && thumb_img != nullptr, "LoadThumbnail decoded 1x1 PNG thumbnail");
  Check(thumb_img->GetSize().width >= 1.0 && thumb_img->GetSize().height >= 1.0,
        "Decoded thumbnail has positive dimensions");

  // ReleaseLocalCopy deletes both primary local copy and paired video copy.
  Check(std::filesystem::exists(std::filesystem::u8path(img_path)), "primary cache exists before release");
  Check(std::filesystem::exists(std::filesystem::u8path(paired_path)), "paired cache exists before release");
  Check(asset->ReleaseLocalCopy(), "ReleaseLocalCopy succeeds first time");
  Check(!std::filesystem::exists(std::filesystem::u8path(img_path)), "primary cache removed");
  Check(!std::filesystem::exists(std::filesystem::u8path(paired_path)), "paired cache removed");
  Check(asset->GetLocalPath().empty(), "local path cleared after ReleaseLocalCopy");
  Check(!asset->GetPairedVideoLocalPath().has_value(), "paired video path cleared after ReleaseLocalCopy");
  Check(!asset->ReleaseLocalCopy(), "second ReleaseLocalCopy returns false");

  // LoadThumbnail on released asset fails cleanly.
  std::atomic<bool> fail_called{false};
  bool fail_ok = true;
  asset->LoadThumbnail(64, [&](bool ok, std::shared_ptr<Image> img) {
    fail_ok = ok;
    Check(img == nullptr, "released asset thumbnail is nullptr");
    fail_called.store(true, std::memory_order_release);
  });
  Check(main_thread.WaitAndDrain([&] { return fail_called.load(std::memory_order_acquire); }),
        "LoadThumbnail on released asset completes");
  Check(!fail_ok, "LoadThumbnail on released asset reports ok == false");
}

void TestPlatformSupportAndCAbi() {
  FakeMainThread main_thread;

#if defined(__APPLE__) && !defined(TARGET_OS_IPHONE)
  Check(MediaPicker::IsSupported(), "macOS MediaPicker::IsSupported() == true");
  Check(!MediaPicker::IsCameraSupported(), "macOS MediaPicker::IsCameraSupported() == false");
#endif
  Check(native_media_picker_is_supported() == MediaPicker::IsSupported(),
        "C ABI native_media_picker_is_supported matches C++");
  Check(native_media_picker_is_camera_supported() == MediaPicker::IsCameraSupported(),
        "C ABI native_media_picker_is_camera_supported matches C++");

  // C++ CaptureFromCamera on desktop reports Unsupported.
  if (!MediaPicker::IsCameraSupported()) {
    std::atomic<bool> cpp_done{false};
    MediaPickStatus cpp_status = MediaPickStatus::Ok;
    CameraCaptureOptions cap_opts;
    cap_opts.capture_type = MediaType::Image;
    cap_opts.preferred_camera = CameraDevice::Front;
    MediaPicker::GetInstance().CaptureFromCamera(cap_opts, [&](const CameraCaptureResult& res) {
      Check(IsMainThread(), "CaptureFromCamera callback runs on main thread");
      cpp_status = res.status;
      Check(res.asset == nullptr, "unsupported capture returns null asset");
      Check(!res.error_message.empty(), "unsupported capture includes error message");
      cpp_done.store(true, std::memory_order_release);
    });
    Check(main_thread.WaitAndDrain([&] { return cpp_done.load(std::memory_order_acquire); }),
          "C++ CaptureFromCamera completed");
    Check(cpp_status == MediaPickStatus::Unsupported, "desktop CaptureFromCamera status Unsupported");

    // C ABI CaptureFromCamera + delivery lease + user_data release check.
    struct Ctx {
      std::atomic<bool> called{false};
      std::atomic<int> released{0};
      native_media_pick_status_t status = NATIVE_MEDIA_PICK_STATUS_OK;
    } ctx;

    native_camera_capture_options_t c_opts{};
    c_opts.capture_type = NATIVE_MEDIA_TYPE_VIDEO;
    c_opts.preferred_camera = NATIVE_CAMERA_DEVICE_REAR;
    c_opts.max_video_duration_seconds = 30.0;
    c_opts.image_quality = 0.85;

    native_media_picker_capture_from_camera(
        c_opts,
        [](const native_camera_capture_result_t* res, native_event_delivery_t delivery,
           void* user_data) {
          auto* c = static_cast<Ctx*>(user_data);
          Check(res != nullptr, "C ABI result pointer non-null");
          c->status = res->status;
          Check(res->asset == NATIVE_INVALID_MEDIA_ASSET, "C ABI unsupported asset is invalid handle");
          Check(native_event_delivery_complete(delivery, true), "delivery complete returns true");
          c->called.store(true, std::memory_order_release);
        },
        &ctx,
        [](void* user_data) {
          auto* c = static_cast<Ctx*>(user_data);
          c->released.fetch_add(1, std::memory_order_acq_rel);
        });
    Check(main_thread.WaitAndDrain(
              [&] { return ctx.called.load(std::memory_order_acquire) && ctx.released.load() == 1; }),
          "C ABI CaptureFromCamera callback and user_data release completed");
    Check(ctx.status == NATIVE_MEDIA_PICK_STATUS_UNSUPPORTED,
          "C ABI CaptureFromCamera reports NATIVE_MEDIA_PICK_STATUS_UNSUPPORTED");
  }

  // Exercise C ABI MediaPickSession & MediaAsset handle getters + list free.
  detail::MediaAssetData a_data;
  a_data.media_type = MediaType::Image;
  a_data.source_uri = "file:///sample.jpg";
  a_data.local_path = "/tmp/sample.jpg";
  a_data.file_name = "sample.jpg";
  a_data.mime_type = "image/jpeg";
  a_data.byte_size = 4096;
  a_data.pixel_size = {640.0, 480.0};
  a_data.duration = 0.0;
  a_data.owns_local_copy = false;
  auto asset = detail::MediaPickerAccess::CreateAsset(std::move(a_data));
  auto session = detail::MediaPickerAccess::CreateSession(MediaPickStatus::Ok, {asset}, {});
  const native_media_pick_session_t sess_h = HandleTable::GetInstance().Insert(session);

  Check(native_media_pick_session_get_status(sess_h) == NATIVE_MEDIA_PICK_STATUS_OK,
        "C ABI session status Ok");
  native_media_asset_list_t list = native_media_pick_session_get_assets(sess_h);
  Check(list.count == 1 && list.media_assets != nullptr, "C ABI session returns 1 asset");
  const native_media_asset_t ah = list.media_assets[0];
  Check(native_media_asset_get_media_type(ah) == NATIVE_MEDIA_TYPE_IMAGE, "C ABI asset type");
  Check(native_media_asset_get_byte_size(ah) == 4096, "C ABI asset byte size");
  const native_size_t c_px = native_media_asset_get_pixel_size(ah);
  Check(c_px.width == 640.0 && c_px.height == 480.0, "C ABI asset pixel size");
  char* c_name = native_media_asset_get_file_name(ah);
  Check(c_name != nullptr && std::strcmp(c_name, "sample.jpg") == 0, "C ABI asset file name");
  free_c_str(c_name);
  char* c_paired = native_media_asset_get_paired_video_local_path(ah);
  Check(c_paired == nullptr, "C ABI absent paired video returns nullptr");
  native_media_asset_list_free(&list);
  native_media_pick_session_free(sess_h);
}

}  // namespace

int main() {
  TestIdTypeTags46And47();
  TestAssetAndSessionGetters();
  TestMetadataAndProbingHelpers();
  TestThumbnailAndReleaseLocalCopy();
  TestPlatformSupportAndCAbi();
  std::cout << "PASS: media_picker_test (" << g_checks << " checks)" << std::endl;
  return 0;
}
