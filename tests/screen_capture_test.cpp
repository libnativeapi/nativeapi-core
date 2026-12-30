// Shared contracts use a deterministic backend; desktop smoke tests exercise codecs.
#include "../src/screen_capture_backend.h"
#include "../src/foundation/dispatcher.h"
#include "../src/image.h"

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)
using namespace nativeapi;
using namespace nativeapi::detail;
namespace {
std::atomic<bool> fail_open{false}, wait_open{false}, fail_encode{false};
std::atomic<bool> wait_encode{false}, entered_encode{false};
std::atomic<int> opened{0}, stopped{0};
std::atomic<bool> view_capture_supported{true};
std::atomic<bool> view_mounted_now{true};
std::atomic<bool> view_wait_async{false};
std::atomic<bool> view_permission_denied{false};
std::atomic<bool> view_cancel_hook_called{false};
std::atomic<int> view_start_count{0};
class FakeStream : public CaptureStream {
 public:
  bool first = true;
  std::shared_ptr<CaptureFrame> NextFrame(int, std::string&) override {
    if (!first) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); return nullptr; }
    first = false;
    auto frame = std::make_shared<CaptureFrame>();
    frame->width = 3; frame->height = 3; frame->time = CaptureClock::now();
    frame->pixels.assign(36, 255);
    return frame;
  }
  bool Stop(std::string&) override { ++stopped; return true; }
};
class FakeTarget : public CaptureTarget {
 public:
  CaptureSourceType Type() const override { return CaptureSourceType::Display; }
  std::string Name() const override { return "Test display"; }
  std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions&, double,
      const std::atomic<bool>& cancel, std::string& error) override {
    ++opened;
    while (wait_open && !cancel) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (fail_open) { error = "Test startup failure"; return nullptr; }
    if (cancel) return nullptr;
    return std::make_unique<FakeStream>();
  }
};
class FakeEncoder : public CaptureEncoder {
 public:
  explicit FakeEncoder(const std::string& path) : output(std::filesystem::u8path(path), std::ios::binary) {}
  std::ofstream output;
  bool Append(const CaptureFrame&, double, std::string& error) override {
    entered_encode = true;
    while (wait_encode) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (fail_encode) { error = "Test encode failure"; return false; }
    output << "frame"; return bool(output);
  }
  bool Finish(double, std::string&) override { output << "finished"; output.close(); return true; }
};
template <typename F> void Until(F predicate) {
  auto deadline = CaptureClock::now() + std::chrono::seconds(5);
  while (!predicate() && CaptureClock::now() < deadline) RunMainThreadLoopFor(5);
  CHECK(predicate());
}
std::shared_ptr<CaptureSource> Source() { return CaptureAccess::Wrap(std::make_shared<FakeTarget>()); }
}  // namespace

namespace nativeapi::detail {
bool CaptureBackendSupported() { return true; }
bool CaptureDirectSupported(CaptureSourceType type) {
  return type == CaptureSourceType::Display || type == CaptureSourceType::Window;
}
bool CapturePickerSupported() { return true; }
bool CaptureEncodingSupported() { return true; }
std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display>) { return nullptr; }
std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window>) { return nullptr; }
void SelectCaptureTarget(const CaptureSourceSelectionOptions&,
    std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback) { callback(true, nullptr); }
std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame&) { return nullptr; }
std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string& path, int, int,
    const ScreenRecordingOptions&, std::string&) { return std::make_unique<FakeEncoder>(path); }
bool CaptureViewBackendSupported(ViewBackend, ViewCaptureMethod) {
  return view_capture_supported.load();
}
bool IsViewMountedNow(const std::shared_ptr<View>&) { return view_mounted_now.load(); }
void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions&,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)> set_cancel_hook,
    std::function<void(ViewCaptureResult)> finish) {
  ++view_start_count;
  const ViewBackend backend = view ? view->GetBackend() : ViewBackend::Native;
  if (view_permission_denied.load()) {
    ViewCaptureResult r;
    r.status = ViewCaptureStatus::PermissionDenied;
    r.method = resolved_method;
    r.view_backend = backend;
    r.error_message = "Test permission denied";
    finish(std::move(r));
    return;
  }
  if (!view_mounted_now.load()) {
    ViewCaptureResult r;
    r.status = was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted;
    r.method = resolved_method;
    r.view_backend = backend;
    r.error_message = was_mounted ? "Test window destroyed" : "Test view not mounted";
    finish(std::move(r));
    return;
  }
  if (view_wait_async.load()) {
    set_cancel_hook([cancel]() {
      view_cancel_hook_called.store(true);
      cancel->store(true);
    });
    std::thread([cancel, resolved_method, backend, finish = std::move(finish)]() mutable {
      while (view_wait_async.load() && !cancel->load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
      ViewCaptureResult r;
      r.status = cancel->load() ? ViewCaptureStatus::Cancelled : ViewCaptureStatus::Succeeded;
      r.method = resolved_method;
      r.view_backend = backend;
      if (r.status == ViewCaptureStatus::Succeeded) {
        r.pixel_size = {20, 10};
        r.scale_factor = 2.0;
        r.pixel_format = ViewCapturePixelFormat::Bgra8Premultiplied;
        r.color_space = ViewCaptureColorSpace::Srgb;
        r.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
        r.logical_bounds = {0, 0, 10, 5};
        r.pixel_bounds = {0, 0, 20, 10};
        r.preserves_transparency = true;
      }
      finish(std::move(r));
    }).detach();
    return;
  }
  ViewCaptureResult r;
  r.status = ViewCaptureStatus::Succeeded;
  r.method = resolved_method;
  r.view_backend = backend;
  r.pixel_size = {16, 8};
  r.scale_factor = 2.0;
  r.pixel_format = ViewCapturePixelFormat::Bgra8Premultiplied;
  r.color_space = ViewCaptureColorSpace::Srgb;
  r.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
  r.logical_bounds = {0, 0, 8, 4};
  r.pixel_bounds = {0, 0, 16, 8};
  r.preserves_transparency = true;
  finish(std::move(r));
}
}  // namespace nativeapi::detail

int main() {
  try {
    SetMainThread();
    auto directory = std::filesystem::temp_directory_path() /
        ("nativeapi-capture-test-" + std::to_string(CaptureClock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    auto path = [&](const char* name) { return (directory / name).u8string(); };
    ScreenCaptureOptions crop;
    crop.crop_enabled = true;
    crop.crop = {0, 0, 2, 2};
    CHECK(ValidCaptureOptions(crop));
    crop.crop.width = .5; CHECK(!ValidCaptureOptions(crop));
    crop.crop.width = NAN; CHECK(!ValidCaptureOptions(crop));
    crop.crop = {0, 0, 4, 2};
    CaptureFrame input, output;
    input.width = 3; input.height = 3; input.pixels.assign(36, 255);
    CHECK(!CropCaptureFrame(input, crop, output));
    // Uncropped fast path in CropCaptureFrame preserves pixels identically.
    ScreenCaptureOptions uncropped;
    CHECK(CropCaptureFrame(input, uncropped, output));
    CHECK(output.width == 3 && output.height == 3 && output.pixels == input.pixels);
    // Odd-dimension 1px padding fast path in FitCaptureFrame.
    CHECK(FitCaptureFrame(input, 4, 4, output));
    CHECK(output.pixels[0] == 255 && output.pixels[12] == 0 && output.pixels[15] == 255);
    // Exact 1:1 fast path in FitCaptureFrame copies BGR identically and sets alpha=255.
    {
      CaptureFrame even_in, even_out;
      even_in.width = 16;
      even_in.height = 12;
      even_in.pixels.resize(size_t(even_in.width) * even_in.height * 4);
      for (size_t i = 0; i < even_in.pixels.size(); i += 4) {
        even_in.pixels[i + 0] = static_cast<uint8_t>((i / 4) & 0xFF);
        even_in.pixels[i + 1] = static_cast<uint8_t>(((i / 4) * 3) & 0xFF);
        even_in.pixels[i + 2] = static_cast<uint8_t>(((i / 4) * 7) & 0xFF);
        even_in.pixels[i + 3] = 42;
      }
      CHECK(FitCaptureFrame(even_in, 16, 12, even_out));
      CHECK(even_out.width == 16 && even_out.height == 12);
      for (size_t i = 0; i < even_out.pixels.size(); i += 4) {
        CHECK(even_out.pixels[i + 0] == even_in.pixels[i + 0]);
        CHECK(even_out.pixels[i + 1] == even_in.pixels[i + 1]);
        CHECK(even_out.pixels[i + 2] == even_in.pixels[i + 2]);
        CHECK(even_out.pixels[i + 3] == 255);
      }
      // General rescaling path still produces opaque letterboxed output.
      CaptureFrame scaled_out;
      CHECK(FitCaptureFrame(even_in, 8, 6, scaled_out));
      CHECK(scaled_out.width == 8 && scaled_out.height == 6 &&
            scaled_out.pixels.size() == 8 * 6 * 4);
      for (size_t i = 3; i < scaled_out.pixels.size(); i += 4) {
        CHECK(scaled_out.pixels[i] == 255);
      }
    }
    CHECK(!ValidRecordingPath("relative.mp4"));
    CHECK(!ValidRecordingPath(path("video.png")));
    CHECK(!ValidRecordingPath(path("video.mp4") + std::string(1, '\0')));

    { CaptureOutputFile file; std::string error;
      CHECK(file.Create(path("race.mp4"), error));
      std::ofstream(std::filesystem::u8path(file.TemporaryPath())) << "new";
      std::ofstream(std::filesystem::u8path(path("race.mp4"))) << "original";
      CHECK(!file.Publish(error)); CHECK(file.Discard(error));
      std::ifstream saved(std::filesystem::u8path(path("race.mp4"))); std::string text; saved >> text;
      CHECK(text == "original");
    }

    bool selected = false, inline_call = true;
    ScreenCapturer::SelectSource({}, [&](bool ok, auto source) {
      CHECK(!inline_call && ok && !source); selected = true;
    });
    inline_call = false; Until([&] { return selected; });
    auto source = Source();
    auto lease = std::make_shared<CaptureLease>(source);
    CHECK(lease->target);
    bool rejected = false;
    ScreenCapturer::Capture(source, {}, [&](bool ok, auto image) { CHECK(!ok && !image); rejected = true; });
    Until([&] { return rejected; });
    lease.reset();

    { ScreenRecorder recorder;
      CHECK(!recorder.Start(source, "relative.mp4", {}));
      CHECK(recorder.GetState() == ScreenRecordingState::Idle);
      CHECK(!recorder.Stop() && !recorder.Cancel());
      int starts = 0, completes = 0, failures = 0;
      recorder.AddListener<ScreenRecordingStartedEvent>([&](const auto&) { ++starts; });
      recorder.AddListener<ScreenRecordingCompletedEvent>([&](const auto& event) {
        ++completes; CHECK(event.GetFilePath() == path("success.mp4")); CHECK(event.GetDuration() > 0);
      });
      recorder.AddListener<ScreenRecordingFailedEvent>([&](const auto&) { ++failures; });
      CHECK(recorder.Start(source, path("success.mp4"), {}));
      CHECK(!recorder.Start(source, path("again.mp4"), {}));
      Until([&] { return starts == 1; });
      CHECK(recorder.IsActive());
      CHECK(recorder.Stop()); CHECK(!recorder.Cancel() && !recorder.Stop());
      Until([&] { return completes == 1 || failures; });
      CHECK(completes == 1 && failures == 0 && !recorder.IsActive());
      CHECK(std::filesystem::exists(std::filesystem::u8path(path("success.mp4"))));
      CHECK(!recorder.Start(source, path("again.mp4"), {}));
    }
    { ScreenRecorder recorder; int cancels = 0;
      wait_open = true;
      recorder.AddListener<ScreenRecordingCancelledEvent>([&](const auto&) { ++cancels; });
      CHECK(recorder.Start(source, path("cancel.mp4"), {}));
      CHECK(!recorder.Stop()); CHECK(recorder.Cancel());
      Until([&] { return cancels == 1; }); wait_open = false;
      CHECK(!std::filesystem::exists(std::filesystem::u8path(path("cancel.mp4"))));
    }
    { ScreenRecorder recorder; int failures = 0;
      fail_encode = true;
      recorder.AddListener<ScreenRecordingFailedEvent>([&](const auto& event) {
        CHECK(!event.GetMessage().empty()); ++failures;
      });
      CHECK(recorder.Start(source, path("fail.mp4"), {}));
      Until([&] { return failures == 1; }); fail_encode = false;
      CHECK(recorder.GetState() == ScreenRecordingState::Failed);
      CHECK(!std::filesystem::exists(std::filesystem::u8path(path("fail.mp4"))));
    }
    { ScreenRecorder recorder; int failures = 0, cancels = 0;
      fail_encode = true; wait_encode = true; entered_encode = false;
      recorder.AddListener<ScreenRecordingFailedEvent>([&](const auto& event) {
        CHECK(event.GetMessage() == "Test encode failure"); ++failures;
      });
      recorder.AddListener<ScreenRecordingCancelledEvent>([&](const auto&) { ++cancels; });
      CHECK(recorder.Start(source, path("cancel-with-encode-error.mp4"), {}));
      Until([&] { return entered_encode.load(); });
      CHECK(recorder.Cancel());
      wait_encode = false;
      Until([&] { return failures == 1; });
      fail_encode = false;
      CHECK(cancels == 0 && recorder.GetState() == ScreenRecordingState::Failed);
      CHECK(!std::filesystem::exists(std::filesystem::u8path(path("cancel-with-encode-error.mp4"))));
    }
    { wait_open = true;
      auto recorder = std::make_unique<ScreenRecorder>();
      CHECK(recorder->Start(source, path("destroy.mp4"), {}));
      recorder.reset(); wait_open = false;
      Until([&] { CaptureLease next(source); return next.target != nullptr; });
      CHECK(!std::filesystem::exists(std::filesystem::u8path(path("destroy.mp4"))));
    }
    for (const auto& entry : std::filesystem::directory_iterator(directory))
      CHECK(entry.path().filename().string().find(".nativeapi-recording-") != 0);
    std::filesystem::remove_all(directory);

    // Shared ViewCapture geometry, rounding, option validation, and async lifecycle contracts.
    {
      std::string err;
      ViewCaptureOptions opts;
      CHECK(ValidateViewCaptureOptions(opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::Succeeded);

      // DirectSnapshot rejects include_cursor and window_source.
      opts.include_cursor = true;
      CHECK(ValidateViewCaptureOptions(opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::Unsupported);
      opts.include_cursor = false;
      opts.window_source = source;
      CHECK(ValidateViewCaptureOptions(opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::Unsupported);
      opts.window_source.reset();

      // WindowCrop rejects clip_to_ancestors == false.
      opts.method = ViewCaptureMethod::WindowCrop;
      opts.clip_to_ancestors = false;
      CHECK(ValidateViewCaptureOptions(opts, ViewCaptureMethod::WindowCrop, err) ==
            ViewCaptureStatus::Unsupported);
      opts.clip_to_ancestors = true;
      CHECK(ValidateViewCaptureOptions(opts, ViewCaptureMethod::WindowCrop, err) ==
            ViewCaptureStatus::Succeeded);

      // Unknown enum value is rejected explicitly.
      ViewCaptureOptions bad_enum;
      bad_enum.method = static_cast<ViewCaptureMethod>(99);
      CHECK(ValidateViewCaptureOptions(bad_enum, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::Unsupported);

      // Invalid regions: NaN, negative origin, zero size, out of view bounds.
      ViewCaptureOptions reg_opts;
      reg_opts.region_enabled = true;
      reg_opts.region = {NAN, 0, 10, 10};
      CHECK(ValidateViewCaptureOptions(reg_opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::InvalidRegion);
      reg_opts.region = {-1, 0, 10, 10};
      CHECK(ValidateViewCaptureOptions(reg_opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::InvalidRegion);
      reg_opts.region = {0, 0, 0, 10};
      CHECK(ValidateViewCaptureOptions(reg_opts, ViewCaptureMethod::DirectSnapshot, err) ==
            ViewCaptureStatus::InvalidRegion);

      Rectangle local_reg{};
      CHECK(ResolveViewLocalRegion({0, 10}, {}, local_reg, err) == ViewCaptureStatus::EmptyRegion);
      reg_opts.region = {50, 0, 60, 10};
      CHECK(ResolveViewLocalRegion({100, 50}, reg_opts, local_reg, err) ==
            ViewCaptureStatus::InvalidRegion);
      reg_opts.region = {10, 5, 40, 20};
      CHECK(ResolveViewLocalRegion({100, 50}, reg_opts, local_reg, err) ==
            ViewCaptureStatus::Succeeded);
      CHECK(local_reg.x == 10 && local_reg.y == 5 && local_reg.width == 40 &&
            local_reg.height == 20);

      // Logical intersection.
      Rectangle clipped{};
      CHECK(IntersectLogicalRect({10, 10, 100, 50}, {50, 20, 80, 100}, clipped));
      CHECK(clipped.x == 50 && clipped.y == 20 && clipped.width == 60 && clipped.height == 40);
      CHECK(!IntersectLogicalRect({0, 0, 20, 20}, {20, 0, 20, 20}, clipped));

      // Logical-to-pixel rounding contract: floor(min * s + 1e-9), ceil(max * s - 1e-9).
      Rectangle px{};
      CHECK(LogicalRectToPixelRect({10.0, 20.0, 100.0, 50.0}, 1.5, 1000, 800, px));
      CHECK(px.x == 15 && px.y == 30 && px.width == 150 && px.height == 75);
      // Fractional logical boundaries round outward to enclose partial pixels.
      CHECK(LogicalRectToPixelRect({10.25, 20.5, 30.25, 15.0}, 1.5, 1000, 800, px));
      CHECK(px.x == 15 && px.y == 30 && px.width == 46 && px.height == 24);
      // Surface clamping prevents extending outside window bounds.
      CHECK(LogicalRectToPixelRect({80.0, 0.0, 40.0, 20.0}, 1.0, 100, 50, px));
      CHECK(px.x == 80 && px.y == 0 && px.width == 20 && px.height == 20);
      // Completely outside surface fails as empty.
      CHECK(!LogicalRectToPixelRect({100.0, 0.0, 20.0, 20.0}, 1.0, 100, 50, px));
      CHECK(!LogicalRectToPixelRect({0.0, 0.0, 10.0, 10.0}, 0.0, 100, 50, px));

      // Alpha scaling and unpremultiplication round-trip.
      uint8_t bgra[8] = {128, 64, 32, 128, 0, 0, 0, 0};
      UnpremultiplyBgraToStraight(bgra, 2);
      CHECK(bgra[0] == 255 && bgra[1] == 128 && bgra[2] == 64 && bgra[3] == 128);
      CHECK(bgra[4] == 0 && bgra[5] == 0 && bgra[6] == 0 && bgra[7] == 0);
      uint8_t premul[4] = {200, 100, 50, 255};
      ScalePremultipliedBgraAlpha(premul, 1, 0.5);
      CHECK(premul[3] >= 127 && premul[3] <= 128 && premul[0] >= 99 && premul[0] <= 101);

      // Empty callback returns 0 immediately.
      CHECK(ScreenCapturer::CaptureView(nullptr, {}, nullptr) == 0);
      CHECK(!ScreenCapturer::CancelViewCapture(0));
      CHECK(!ScreenCapturer::IsViewCapturePending(0));

      // Null view settles asynchronously on a later UI turn with NotMounted (never inline).
      if (View::IsSupported()) {
        int calls = 0;
        bool inline_flag = true;
        ViewCaptureStatus got_status = ViewCaptureStatus::None;
        auto req = ScreenCapturer::CaptureView(nullptr, {}, [&](const ViewCaptureResult& r) {
          CHECK(!inline_flag);
          ++calls;
          got_status = r.status;
          CHECK(!r.image);
        });
        inline_flag = false;
        CHECK(req != 0);
        Until([&] { return calls == 1; });
        CHECK(got_status == ViewCaptureStatus::NotMounted);
        CHECK(!ScreenCapturer::IsViewCapturePending(req));

        // Immediate cancellation before UI turn settles once with Cancelled.
        calls = 0;
        got_status = ViewCaptureStatus::None;
        auto cancel_req =
            ScreenCapturer::CaptureView(nullptr, {}, [&](const ViewCaptureResult& r) {
              ++calls;
              got_status = r.status;
            });
        CHECK(cancel_req != 0 && ScreenCapturer::IsViewCapturePending(cancel_req));
        CHECK(ScreenCapturer::CancelViewCapture(cancel_req));
        CHECK(!ScreenCapturer::CancelViewCapture(cancel_req));
        CHECK(!ScreenCapturer::IsViewCapturePending(cancel_req));
        Until([&] { return calls == 1; });
        CHECK(got_status == ViewCaptureStatus::Cancelled);

        // In-flight async cancellation invokes cancel hook and suppresses late completion.
        View::SetDefaultBackend(ViewBackend::Native);
        auto dummy_view = std::make_shared<View>(static_cast<void*>(nullptr));
        view_mounted_now.store(true);
        view_permission_denied.store(false);
        view_wait_async.store(true);
        view_cancel_hook_called.store(false);
        view_start_count.store(0);
        calls = 0;
        got_status = ViewCaptureStatus::None;
        auto async_req =
            ScreenCapturer::CaptureView(dummy_view, {}, [&](const ViewCaptureResult& r) {
              ++calls;
              got_status = r.status;
            });
        Until([&] { return view_start_count.load() == 1; });
        CHECK(ScreenCapturer::IsViewCapturePending(async_req));
        CHECK(ScreenCapturer::CancelViewCapture(async_req));
        view_wait_async.store(false);
        Until([&] { return calls == 1; });
        RunMainThreadLoopFor(20);
        CHECK(calls == 1 && got_status == ViewCaptureStatus::Cancelled &&
              view_cancel_hook_called.load());

        // Window destroyed between submission (was_mounted=true) and execution -> WindowDestroyed.
        view_mounted_now.store(true);
        calls = 0;
        got_status = ViewCaptureStatus::None;
        auto destroy_req =
            ScreenCapturer::CaptureView(dummy_view, {}, [&](const ViewCaptureResult& r) {
              ++calls;
              got_status = r.status;
            });
        CHECK(destroy_req != 0);
        view_mounted_now.store(false);
        Until([&] { return calls == 1; });
        CHECK(got_status == ViewCaptureStatus::WindowDestroyed);

        // PermissionDenied propagation.
        view_mounted_now.store(true);
        view_permission_denied.store(true);
        calls = 0;
        got_status = ViewCaptureStatus::None;
        ViewCaptureOptions wc_opts;
        wc_opts.method = ViewCaptureMethod::WindowCrop;
        (void)ScreenCapturer::CaptureView(dummy_view, wc_opts, [&](const ViewCaptureResult& r) {
          ++calls;
          got_status = r.status;
        });
        Until([&] { return calls == 1; });
        CHECK(got_status == ViewCaptureStatus::PermissionDenied);
        view_permission_denied.store(false);
      }
    }

    std::cout << "PASS: screen capture shared contracts\n";
    return 0;
  } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
