#include "../src/capi/media_library_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"
#include "../src/media_library.h"
#include "../src/media_library_internal.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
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

  bool WaitForAtLeast(size_t target,
                      std::atomic<int>& counter,
                      std::chrono::milliseconds timeout = std::chrono::milliseconds(5000)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (static_cast<size_t>(counter.load(std::memory_order_acquire)) < target) {
      Drain();
      if (static_cast<size_t>(counter.load(std::memory_order_acquire)) >= target) {
        return true;
      }
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
  }

 private:
  std::thread::id main_id_;
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
};

// 1x1 transparent PNG
constexpr const char* kTinyPngBase64 =
    "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==";

std::filesystem::path CreateTempTestDir(const std::string& suffix) {
  const auto now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                       std::chrono::steady_clock::now().time_since_epoch())
                       .count();
  std::filesystem::path dir =
      std::filesystem::temp_directory_path() /
      ("nativeapi_media_library_test_" + suffix + "_" + std::to_string(now));
  std::filesystem::create_directories(dir);
  return dir;
}

std::string ReadWholeFile(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string UriToLocalPathForTest(const std::string& uri) {
  if (uri.rfind("file://", 0) != 0) {
    return {};
  }
  std::string raw = uri.substr(7);
  std::string decoded;
  decoded.reserve(raw.size());
  for (size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] == '%' && i + 2 < raw.size()) {
      const std::string hex = raw.substr(i + 1, 2);
      decoded.push_back(static_cast<char>(std::strtol(hex.c_str(), nullptr, 16)));
      i += 2;
    } else {
      decoded.push_back(raw[i]);
    }
  }
  return decoded;
}

void TestAlbumAndNamingHelpers() {
  Check(detail::SanitizeAlbumName("").empty(), "empty album stays empty");
  Check(detail::SanitizeAlbumName("   ").empty(), "whitespace album becomes empty");
  Check(detail::SanitizeAlbumName("..").empty(), "dotdot album rejected");
  Check(detail::SanitizeAlbumName("../..").empty(), "nested dotdot album rejected");
  Check(detail::SanitizeAlbumName("My Album 2026") == "My Album 2026",
        "normal album name preserved");
  Check(detail::SanitizeAlbumName("../../Secret/Album") == "Secret_Album",
        "traversal stripped from album name");
  Check(detail::SanitizeAlbumName("a:b*c?d").find(':') == std::string::npos,
        "reserved punctuation sanitized");

  Check(detail::InferMediaExtension("/tmp/photo.JPG", false) == "jpg", "uppercase JPG lowered");
  Check(detail::InferMediaExtension("/tmp/clip.MOV", true) == "mov", "uppercase MOV lowered");
  Check(detail::InferMediaExtension("/tmp/no_ext", false) == "png", "image fallback png");
  Check(detail::InferMediaExtension("/tmp/no_ext", true) == "mp4", "video fallback mp4");

  Check(detail::InferMimeType("/tmp/a.jpeg", false) == "image/jpeg", "jpeg mime");
  Check(detail::InferMimeType("/tmp/a.heic", false) == "image/heic", "heic mime");
  Check(detail::InferMimeType("/tmp/a.mov", true) == "video/quicktime", "mov mime");
  Check(detail::InferMimeType("/tmp/a.mp4", true) == "video/mp4", "mp4 mime");

  Check(detail::ExtractTitleStem("/path/to/vacation_pic.png", false) == "vacation_pic",
        "extract title stem");
  Check(detail::ExtractDisplayName("/path/to/clip.MP4", true) == "clip.mp4",
        "extract display name");

  Check(detail::BuildAndroidRelativePath(false, "") == "Pictures", "android pictures root");
  Check(detail::BuildAndroidRelativePath(false, "MyApp") == "Pictures/MyApp",
        "android pictures album");
  Check(detail::BuildAndroidRelativePath(true, "Exports") == "Movies/Exports",
        "android movies album");
  Check(detail::BuildAndroidRelativePath(true, "../escape") == "Movies/escape",
        "android relative path cannot traverse");
}

void TestUriAndXdgAndOhosHelpers() {
  Check(detail::EncodeFileUri("/Users/alice/Pictures/my photo (1).png") ==
            "file:///Users/alice/Pictures/my%20photo%20%281%29.png",
        "POSIX file URI percent-encoding");
  Check(detail::DecodeFileUriPath("file:///Users/alice/Pictures/my%20photo%20%281%29.png") ==
            "/Users/alice/Pictures/my photo (1).png",
        "POSIX file URI round-trip decoding");
  Check(detail::EncodeFileUri("C:\\Users\\alice\\Pictures\\a b.png") ==
            "file:///C:/Users/alice/Pictures/a%20b.png",
        "Windows drive path file URI");
  Check(detail::DecodeFileUriPath("file:///C:/Users/alice/Pictures/a%20b.png") ==
            "C:/Users/alice/Pictures/a b.png",
        "Windows drive path file URI round-trip decoding");

  const std::string xdg_sample =
      "# comment\n"
      "XDG_PICTURES_DIR=\"$HOME/My Photos\"\n"
      "XDG_VIDEOS_DIR=\"/mnt/media/Videos/\"\n";
  Check(detail::ParseXdgUserDirsContent(xdg_sample, "XDG_PICTURES_DIR", "/home/bob") ==
            "/home/bob/My Photos",
        "XDG_PICTURES_DIR expands $HOME");
  Check(detail::ParseXdgUserDirsContent(xdg_sample, "XDG_VIDEOS_DIR", "/home/bob") ==
            "/mnt/media/Videos",
        "XDG_VIDEOS_DIR parses absolute path and trims trailing slash");

  Check(detail::MapOhosErrorToStatus(13900042, "") == MediaSaveStatus::Cancelled,
        "OHOS cancel code maps to Cancelled");
  Check(detail::MapOhosErrorToStatus(0, "User cancelled request") == MediaSaveStatus::Cancelled,
        "OHOS cancel message maps to Cancelled");
  Check(detail::MapOhosErrorToStatus(201, "") == MediaSaveStatus::PermissionDenied,
        "OHOS 201 maps to PermissionDenied");
  Check(detail::MapOhosErrorToStatus(13900001, "disk full") == MediaSaveStatus::IoError,
        "OHOS generic error maps to IoError");
}

void TestDesktopAtomicSaveAndCollisionHandling() {
  const auto root = CreateTempTestDir("desktop");
  const auto src_dir = root / "src";
  const auto dest_base = root / "Pictures";
  std::filesystem::create_directories(src_dir);

  // Create a >64KB file so streaming loop iterates multiple chunks.
  const auto src_video = src_dir / "sample clip.mp4";
  std::string payload(150 * 1024 + 137, '\0');
  for (size_t i = 0; i < payload.size(); ++i) {
    payload[i] = static_cast<char>((i * 31 + 7) & 0xFF);
  }
  {
    std::ofstream out(src_video, std::ios::binary);
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
  }

  // First save into album.
  const MediaSaveResult r1 = detail::SaveMediaFileToDesktopDirectory(
      src_video.string(), dest_base.string(), "Trip 2026", /*is_video=*/true);
  Check(r1.status == MediaSaveStatus::Ok, "first video save succeeds");
  Check(r1.asset_uri.rfind("file://", 0) == 0, "returns file:// URI");
  Check(r1.error_message.empty(), "no error message on success");

  const std::filesystem::path saved1 = UriToLocalPathForTest(r1.asset_uri);
  Check(std::filesystem::exists(saved1), "first saved file exists");
  Check(saved1.parent_path().filename() == "Trip 2026", "saved under album subdirectory");
  Check(saved1.filename() == "sample clip.mp4", "preserves original filename");
  Check(ReadWholeFile(saved1) == payload, "streamed 150KB+ payload matches byte-for-byte");

  // Second save of same file into same album must NOT clobber first file.
  const MediaSaveResult r2 = detail::SaveMediaFileToDesktopDirectory(
      src_video.string(), dest_base.string(), "Trip 2026", /*is_video=*/true);
  Check(r2.status == MediaSaveStatus::Ok, "second save succeeds without clobber");
  Check(r2.asset_uri != r1.asset_uri, "second save generates unique URI");
  const std::filesystem::path saved2 = UriToLocalPathForTest(r2.asset_uri);
  Check(std::filesystem::exists(saved2), "second saved file exists");
  Check(saved2.filename() == "sample clip (1).mp4", "collision gets (1) suffix");
  Check(ReadWholeFile(saved2) == payload, "second payload matches byte-for-byte");

  // SaveImage from Image::FromBase64.
  auto img = Image::FromBase64(kTinyPngBase64);
  Check(img != nullptr, "tiny PNG decoded by Image::FromBase64");
  const MediaSaveResult r3 =
      detail::SaveMediaImageToDesktopDirectory(img, dest_base.string(), "Posters");
  Check(r3.status == MediaSaveStatus::Ok, "SaveMediaImageToDesktopDirectory succeeds");
  const std::filesystem::path saved3 = UriToLocalPathForTest(r3.asset_uri);
  Check(std::filesystem::exists(saved3) && std::filesystem::file_size(saved3) > 0,
        "encoded PNG file exists and is non-empty");
  Check(saved3.extension() == ".png", "saved image has .png extension");

  // Ensure no leftover staging temp files remain in destination directories.
  for (const auto& entry : std::filesystem::recursive_directory_iterator(dest_base)) {
    const std::string name = entry.path().filename().string();
    Check(name.rfind(".nativeapi_tmp_", 0) != 0, "no leftover temp staging files");
  }

  std::error_code ec;
  std::filesystem::remove_all(root, ec);
}

void TestOnceCallbackAndMainThreadDelivery() {
  FakeMainThread fake_main;
  const std::thread::id main_id = std::this_thread::get_id();
  std::atomic<int> count{0};
  std::thread::id delivered_thread;
  MediaSaveResult captured;

  detail::OnceMediaSaveCallback once([&](const MediaSaveResult& res) {
    delivered_thread = std::this_thread::get_id();
    captured = res;
    count.fetch_add(1, std::memory_order_acq_rel);
  });

  std::thread worker([once]() {
    once.Complete(MediaSaveStatus::Ok, "file:///tmp/a.png", {});
    // Duplicate completion must be ignored.
    once.Complete(MediaSaveStatus::IoError, {}, "duplicate");
  });
  worker.join();

  Check(fake_main.WaitForAtLeast(1, count), "callback delivered via main thread dispatcher");
  Check(count.load() == 1, "callback invoked exactly once");
  Check(delivered_thread == main_id, "callback ran on main thread");
  Check(captured.status == MediaSaveStatus::Ok && captured.asset_uri == "file:///tmp/a.png",
        "first result preserved");
}

void TestPublicApiValidationAndCAbi() {
  FakeMainThread fake_main;

  Check(MediaLibrary::IsSupported(), "MediaLibrary::IsSupported() is true on host desktop");
  Check(native_media_library_is_supported(), "C ABI native_media_library_is_supported() is true");

  auto& lib = MediaLibrary::GetInstance();

  // Null Image -> IoError
  {
    std::atomic<int> done{0};
    MediaSaveResult res;
    lib.SaveImage(nullptr, "Album", [&](const MediaSaveResult& r) {
      res = r;
      done.fetch_add(1, std::memory_order_acq_rel);
    });
    Check(fake_main.WaitForAtLeast(1, done), "null SaveImage callback fires");
    Check(res.status == MediaSaveStatus::IoError, "null SaveImage yields IoError");
    Check(!res.error_message.empty(), "null SaveImage includes diagnostic error message");
  }

  // Non-existent image file -> IoError
  {
    std::atomic<int> done{0};
    MediaSaveResult res;
    lib.SaveImageFile("/nonexistent/nativeapi/file_159.png", "", [&](const MediaSaveResult& r) {
      res = r;
      done.fetch_add(1, std::memory_order_acq_rel);
    });
    Check(fake_main.WaitForAtLeast(1, done), "missing SaveImageFile callback fires");
    Check(res.status == MediaSaveStatus::IoError, "missing SaveImageFile yields IoError");
  }

  // Non-existent video file -> IoError via C ABI (verifying event_delivery_complete & user_data release)
  {
    struct CState {
      std::atomic<int> done{0};
      std::atomic<int> released{0};
      native_media_save_status_t status = NATIVE_MEDIA_SAVE_STATUS_OK;
    } state;

    native_media_library_save_video_file(
        "/nonexistent/nativeapi/video_159.mp4", "MyAlbum",
        [](const native_media_save_result_t* res,
           native_event_delivery_t delivery,
           void* user_data) {
          auto* s = static_cast<CState*>(user_data);
          if (res) {
            s->status = res->status;
          }
          native_event_delivery_complete(delivery, false);
          s->done.fetch_add(1, std::memory_order_acq_rel);
        },
        &state,
        [](void* user_data) {
          auto* s = static_cast<CState*>(user_data);
          s->released.fetch_add(1, std::memory_order_acq_rel);
        });
    Check(fake_main.WaitForAtLeast(1, state.done), "C ABI SaveVideoFile callback fires");
    Check(fake_main.WaitForAtLeast(1, state.released), "C ABI user_data release callback fires");
    Check(state.status == NATIVE_MEDIA_SAVE_STATUS_IO_ERROR,
          "C ABI missing SaveVideoFile yields NATIVE_MEDIA_SAVE_STATUS_IO_ERROR");
  }
}

}  // namespace

int main() {
  TestAlbumAndNamingHelpers();
  TestUriAndXdgAndOhosHelpers();
  TestDesktopAtomicSaveAndCollisionHandling();
  TestOnceCallbackAndMainThreadDelivery();
  TestPublicApiValidationAndCAbi();
  std::cout << "media_library_test: " << g_checks << " checks passed" << std::endl;
  return 0;
}
