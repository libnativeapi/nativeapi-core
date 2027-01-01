#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include "../src/capi/share_manager_c.h"
#include "../src/foundation/dispatcher.h"
#include "../src/share_manager.h"
#include "../src/share_manager_impl.h"

namespace {

int g_failures = 0;

void Expect(bool condition, const char* expr, int line) {
  if (!condition) {
    std::cerr << "FAIL [line " << line << "]: " << expr << "\n";
    ++g_failures;
  }
}

#define EXPECT(cond) Expect((cond), #cond, __LINE__)

void TestValidationHelpers() {
  using namespace nativeapi;
  using namespace nativeapi::share_internal;

  std::string err;
  ShareContent empty;
  EXPECT(!HasShareableContent(empty));
  EXPECT(!ValidateShareContent(empty, err));
  EXPECT(!err.empty());

  ShareContent empty_strings;
  empty_strings.text = "";
  empty_strings.url = "";
  empty_strings.title = "Title alone is not shareable";
  empty_strings.file_paths = {"", ""};
  err.clear();
  EXPECT(!HasShareableContent(empty_strings));
  EXPECT(!ValidateShareContent(empty_strings, err));
  EXPECT(!err.empty());

  ShareContent with_text;
  with_text.text = "Hello";
  err.clear();
  EXPECT(HasShareableContent(with_text));
  EXPECT(ValidateShareContent(with_text, err));
  EXPECT(err.empty());

  ShareContent with_url;
  with_url.url = "https://example.com";
  EXPECT(HasShareableContent(with_url));
  EXPECT(ValidateShareContent(with_url, err));

  ShareContent with_file;
  with_file.file_paths = {"/tmp/report.pdf"};
  EXPECT(HasShareableContent(with_file));
  EXPECT(ValidateShareContent(with_file, err));

  ShareContent bad_nul;
  std::string nul_path = "/tmp/bad";
  nul_path.push_back('\0');
  nul_path += "file.txt";
  bad_nul.file_paths = {nul_path};
  err.clear();
  EXPECT(!ValidateShareContent(bad_nul, err));
  EXPECT(!err.empty());
}

void TestCombineAndMimeHelpers() {
  using namespace nativeapi;
  using namespace nativeapi::share_internal;

  EXPECT(CombineTextAndUrl(std::nullopt, std::nullopt).empty());
  EXPECT(CombineTextAndUrl(std::string("Hello"), std::nullopt) == "Hello");
  EXPECT(CombineTextAndUrl(std::nullopt, std::string("https://example.com")) ==
         "https://example.com");
  EXPECT(CombineTextAndUrl(std::string("See"), std::string("https://example.com")) ==
         "See\nhttps://example.com");
  EXPECT(CombineTextAndUrl(std::string("See https://example.com now"),
                           std::string("https://example.com")) ==
         "See https://example.com now");

  ShareContent text_only;
  text_only.text = "hi";
  EXPECT(NormalizeShareMimeType(text_only) == "text/plain");

  ShareContent explicit_mime;
  explicit_mime.file_paths = {"/tmp/data.bin"};
  explicit_mime.mime_type = "application/pdf";
  EXPECT(NormalizeShareMimeType(explicit_mime) == "application/pdf");

  ShareContent single_pdf;
  single_pdf.file_paths = {"/tmp/report.pdf"};
  EXPECT(NormalizeShareMimeType(single_pdf) == "application/pdf");

  ShareContent same_images;
  same_images.file_paths = {"/tmp/a.png", "/tmp/b.png"};
  EXPECT(NormalizeShareMimeType(same_images) == "image/png");

  ShareContent mixed_images;
  mixed_images.file_paths = {"/tmp/a.png", "/tmp/b.jpg"};
  EXPECT(NormalizeShareMimeType(mixed_images) == "image/*");

  ShareContent mixed_all;
  mixed_all.file_paths = {"/tmp/a.png", "/tmp/b.pdf"};
  EXPECT(NormalizeShareMimeType(mixed_all) == "*/*");
}

void TestCoordinateAndAnchorHelpers() {
  using namespace nativeapi;
  using namespace nativeapi::share_internal;

  // Non-flipped AppKit NSView: y=20, height=40 inside view_height=500 -> bottom y = 500 - 60 = 440.
  const Rectangle non_flipped =
      ConvertTopLeftRectToCocoaViewRect(Rectangle{10.0, 20.0, 100.0, 40.0}, 500.0, false);
  EXPECT(std::abs(non_flipped.x - 10.0) < 1e-6);
  EXPECT(std::abs(non_flipped.y - 440.0) < 1e-6);
  EXPECT(std::abs(non_flipped.width - 100.0) < 1e-6);
  EXPECT(std::abs(non_flipped.height - 40.0) < 1e-6);

  // Flipped NSView preserves top-left coordinates.
  const Rectangle flipped =
      ConvertTopLeftRectToCocoaViewRect(Rectangle{10.0, 20.0, 100.0, 40.0}, 500.0, true);
  EXPECT(std::abs(flipped.x - 10.0) < 1e-6);
  EXPECT(std::abs(flipped.y - 20.0) < 1e-6);

  // Zero/negative/NaN dimensions clamp safely to >= 1.0.
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const Rectangle clamped =
      ConvertTopLeftRectToCocoaViewRect(Rectangle{nan, -5.0, 0.0, -10.0}, 300.0, false);
  EXPECT(std::abs(clamped.x - 0.0) < 1e-6);
  EXPECT(std::abs(clamped.width - 1.0) < 1e-6);
  EXPECT(std::abs(clamped.height - 1.0) < 1e-6);

  // Centered fallback for iPad (extent=0) and macOS (extent=1).
  const Rectangle ipad_center = ComputeCenteredFallbackRect(1024.0, 768.0, 0.0);
  EXPECT(std::abs(ipad_center.x - 512.0) < 1e-6);
  EXPECT(std::abs(ipad_center.y - 384.0) < 1e-6);
  EXPECT(std::abs(ipad_center.width - 0.0) < 1e-6);
  EXPECT(std::abs(ipad_center.height - 0.0) < 1e-6);

  const Rectangle mac_center = ComputeCenteredFallbackRect(800.0, 600.0, 1.0);
  EXPECT(std::abs(mac_center.x - 400.0) < 1e-6);
  EXPECT(std::abs(mac_center.y - 300.0) < 1e-6);
  EXPECT(std::abs(mac_center.width - 1.0) < 1e-6);
  EXPECT(std::abs(mac_center.height - 1.0) < 1e-6);
}

void TestShareCacheCleanup() {
#if !defined(__wasi__)
  using namespace nativeapi::share_internal;

  std::error_code ec;
  const std::filesystem::path temp_root =
      std::filesystem::temp_directory_path(ec) / "nativeapi_share_test_root";
  std::filesystem::remove_all(temp_root, ec);

  const auto utf8_root = temp_root.u8string();
  const std::string root_str(reinterpret_cast<const char*>(utf8_root.data()), utf8_root.size());
  const std::string share_dir = MakeShareCacheDirectory(root_str);
  EXPECT(!share_dir.empty());

  const std::string stale_path = GenerateUniqueShareFilePath(share_dir, "stale.png");
  const std::string fresh_path = GenerateUniqueShareFilePath(share_dir, "fresh.png");
  EXPECT(!stale_path.empty());
  EXPECT(!fresh_path.empty());
  EXPECT(stale_path != fresh_path);

  {
    std::ofstream out(std::filesystem::u8path(stale_path), std::ios::binary);
    out << "old";
  }
  {
    std::ofstream out(std::filesystem::u8path(fresh_path), std::ios::binary);
    out << "new";
  }

  // Backdate stale_path by 48 hours.
  const auto old_time =
      std::filesystem::file_time_type::clock::now() - std::chrono::hours(48);
  std::filesystem::last_write_time(std::filesystem::u8path(stale_path), old_time, ec);
  EXPECT(!ec);

  CleanupStaleShareCacheDir(share_dir, std::chrono::hours(24));

  EXPECT(!std::filesystem::exists(std::filesystem::u8path(stale_path), ec));
  EXPECT(std::filesystem::exists(std::filesystem::u8path(fresh_path), ec));

  std::filesystem::remove_all(temp_root, ec);
#endif
}

void TestManagerRuntimeBehavior() {
  using namespace nativeapi;

  ShareManager& mgr1 = ShareManager::GetInstance();
  ShareManager& mgr2 = ShareManager::GetInstance();
  EXPECT(&mgr1 == &mgr2);

  std::vector<std::function<void()>> queued;
  SetMainThreadDispatcher(
      [&queued](std::function<void()> fn) {
        queued.push_back(std::move(fn));
        return true;
      },
      []() { return true; });

  auto drain = [&queued]() {
    while (!queued.empty()) {
      auto batch = std::move(queued);
      queued.clear();
      for (auto& fn : batch) {
        if (fn) fn();
      }
    }
  };

  // Empty content check via Share()
  {
    ShareContent empty;
    bool called = false;
    ShareResult received;
    mgr1.Share(empty, [&](const ShareResult& res) {
      called = true;
      received = res;
    });
    drain();
    EXPECT(called);
    if (ShareManager::IsSupported()) {
      EXPECT(received.status == ShareStatus::Failed);
      EXPECT(!received.error_message.empty());
    } else {
      EXPECT(received.status == ShareStatus::Unsupported);
    }
  }

  // Empty content check via ShareAnchored()
  {
    ShareContent empty;
    empty.text = "";
    empty.url = "";
    empty.file_paths = {""};
    bool called = false;
    ShareResult received;
    mgr1.ShareAnchored(empty, Rectangle{10, 20, 40, 40}, [&](const ShareResult& res) {
      called = true;
      received = res;
    });
    drain();
    EXPECT(called);
    if (ShareManager::IsSupported()) {
      EXPECT(received.status == ShareStatus::Failed);
      EXPECT(!received.error_message.empty());
    } else {
      EXPECT(received.status == ShareStatus::Unsupported);
    }
  }

  // Null/empty callback must never crash.
  {
    ShareContent empty;
    mgr1.Share(empty, nullptr);
    mgr1.ShareAnchored(empty, Rectangle{0, 0, 10, 10}, nullptr);
    drain();
  }

#if defined(__APPLE__) && !TARGET_OS_IPHONE
  EXPECT(ShareManager::IsSupported());
  // On macOS without an active NSWindow, sharing text fails deterministically without crashing.
  {
    ShareContent text_content;
    text_content.text = "Headless test";
    bool called = false;
    ShareResult received;
    mgr1.Share(text_content, [&](const ShareResult& res) {
      called = true;
      received = res;
    });
    drain();
    EXPECT(called);
    EXPECT(received.status == ShareStatus::Failed);
    EXPECT(!received.error_message.empty());
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  EXPECT(!ShareManager::IsSupported());
#elif defined(__wasi__)
  EXPECT(!ShareManager::IsSupported());
#endif

  SetMainThreadDispatcher(nullptr, nullptr);
}

void TestCApiEmptyValidation() {
  using namespace nativeapi;

  EXPECT(native_share_manager_is_supported() == ShareManager::IsSupported());

  std::vector<std::function<void()>> queued;
  SetMainThreadDispatcher(
      [&queued](std::function<void()> fn) {
        queued.push_back(std::move(fn));
        return true;
      },
      []() { return true; });

  auto drain = [&queued]() {
    while (!queued.empty()) {
      auto batch = std::move(queued);
      queued.clear();
      for (auto& fn : batch) {
        if (fn) fn();
      }
    }
  };

  struct CCallbackCapture {
    bool called = false;
    native_share_status_t status = NATIVE_SHARE_STATUS_NONE;
    std::string error_message;
    bool released = false;
  };

  auto on_result = [](const native_share_result_t* res,
                      native_event_delivery_t delivery,
                      void* user_data) {
    auto* cap = static_cast<CCallbackCapture*>(user_data);
    cap->called = true;
    if (res) {
      cap->status = res->status;
      if (res->error_message) {
        cap->error_message = res->error_message;
      }
    }
    native_event_delivery_complete(delivery, false);
  };
  auto on_release = [](void* user_data) {
    auto* cap = static_cast<CCallbackCapture*>(user_data);
    cap->released = true;
  };

  {
    CCallbackCapture cap;
    native_share_content_t content = {};
    native_share_manager_share(content, on_result, &cap, on_release);
    drain();
    EXPECT(cap.called);
    EXPECT(cap.released);
    if (ShareManager::IsSupported()) {
      EXPECT(cap.status == NATIVE_SHARE_STATUS_FAILED);
      EXPECT(!cap.error_message.empty());
    } else {
      EXPECT(cap.status == NATIVE_SHARE_STATUS_UNSUPPORTED);
    }
  }

  {
    CCallbackCapture cap;
    native_share_content_t content = {};
    native_rectangle_t anchor = {10.0, 20.0, 40.0, 40.0};
    native_share_manager_share_anchored(content, anchor, on_result, &cap, on_release);
    drain();
    EXPECT(cap.called);
    EXPECT(cap.released);
    if (ShareManager::IsSupported()) {
      EXPECT(cap.status == NATIVE_SHARE_STATUS_FAILED);
      EXPECT(!cap.error_message.empty());
    } else {
      EXPECT(cap.status == NATIVE_SHARE_STATUS_UNSUPPORTED);
    }
  }

  SetMainThreadDispatcher(nullptr, nullptr);
}

}  // namespace

int main() {
  TestValidationHelpers();
  TestCombineAndMimeHelpers();
  TestCoordinateAndAnchorHelpers();
  TestShareCacheCleanup();
  TestManagerRuntimeBehavior();
  TestCApiEmptyValidation();

  if (g_failures != 0) {
    std::cerr << g_failures << " assertion(s) failed\n";
    return 1;
  }
  std::cout << "share_manager_test: all assertions passed\n";
  return 0;
}
