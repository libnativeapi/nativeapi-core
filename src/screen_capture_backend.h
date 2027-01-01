#pragma once

// Private platform seam; deliberately absent from API_HEADERS.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "screen_recorder.h"

namespace nativeapi::detail {
using CaptureClock = std::chrono::steady_clock;

// Owned, tightly packed, top-down SDR BGRA pixels. No borrowed native surfaces.
struct CaptureFrame {
  int width = 0;
  int height = 0;
  CaptureClock::time_point time;
  std::vector<uint8_t> pixels;
};

class CaptureStream {
 public:
  virtual ~CaptureStream() = default;
  // Called from one worker. nullptr + empty error is a normal idle timeout.
  virtual std::shared_ptr<CaptureFrame> NextFrame(int timeout_ms, std::string& error) = 0;
  virtual bool Stop(std::string& error) = 0;
};

class CaptureTarget {
 public:
  virtual ~CaptureTarget() = default;
  virtual CaptureSourceType Type() const = 0;
  virtual std::string Name() const = 0;
  // Returns true only when this target is provably bound to the exact native
  // top-level window handle (NSWindow*, HWND, GtkWidget*).
  virtual bool MatchesNativeWindow(void* native_window) const {
    (void)native_window;
    return false;
  }
  // Worker-only; must honor cancellation and bound native startup waits.
  // Cancellation returns nullptr with an empty error; independent failures
  // keep their diagnostics even when cancellation is concurrently requested.
  virtual std::unique_ptr<CaptureStream> Open(const ScreenCaptureOptions& options,
      double frame_rate, const std::atomic<bool>& cancel, std::string& error) = 0;
};

class CaptureEncoder {
 public:
  virtual ~CaptureEncoder() = default;
  virtual bool Append(const CaptureFrame& frame, double seconds, std::string& error) = 0;
  // Extends the final sample through end_seconds, including a static trailing scene.
  virtual bool Finish(double end_seconds, std::string& error) = 0;
};

bool CaptureBackendSupported();
bool CaptureDirectSupported(CaptureSourceType type);
bool CapturePickerSupported();
bool CaptureEncodingSupported();
std::shared_ptr<CaptureTarget> CaptureDisplayTarget(std::shared_ptr<Display> display);
std::shared_ptr<CaptureTarget> CaptureWindowTarget(std::shared_ptr<Window> window);
void SelectCaptureTarget(const CaptureSourceSelectionOptions& options,
                        std::function<void(bool, std::shared_ptr<CaptureTarget>)> callback);
std::shared_ptr<Image> CaptureFrameImage(const CaptureFrame& frame);
std::unique_ptr<CaptureEncoder> CreateCaptureEncoder(const std::string& temporary_path,
    int width, int height, const ScreenRecordingOptions& options, std::string& error);

// Platform view-capture seam (implemented on all 6 platforms + WASI).
bool CaptureViewBackendSupported(ViewBackend backend, ViewCaptureMethod method);
bool IsViewMountedNow(const std::shared_ptr<View>& view);
void StartPlatformViewCapture(
    std::shared_ptr<View> view,
    const ViewCaptureOptions& options,
    ViewCaptureMethod resolved_method,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)> set_cancel_hook,
    std::function<void(ViewCaptureResult)> finish);

// The shared source state is separate from platform resources, and outlives tasks.
struct CaptureAccess {
  static std::shared_ptr<CaptureSource> Wrap(std::shared_ptr<CaptureTarget> target);
  static std::shared_ptr<CaptureTarget> Acquire(const std::shared_ptr<CaptureSource>& source);
  static void Release(const std::shared_ptr<CaptureSource>& source);
};
class CaptureLease {
 public:
  explicit CaptureLease(std::shared_ptr<CaptureSource> source);
  ~CaptureLease();
  CaptureLease(const CaptureLease&) = delete;
  CaptureLease& operator=(const CaptureLease&) = delete;
  std::shared_ptr<CaptureTarget> target;
 private:
  std::shared_ptr<CaptureSource> source_;
};

bool ValidCaptureOptions(const ScreenCaptureOptions& options);
bool ValidRecordingOptions(const ScreenRecordingOptions& options);
bool ValidRecordingPath(const std::string& path);
bool CropCaptureFrame(const CaptureFrame& input, const ScreenCaptureOptions& options,
                      CaptureFrame& output);
bool FitCaptureFrame(const CaptureFrame& input, int width, int height, CaptureFrame& output);

// Shared view-capture validation, logical clipping, pixel rounding, and alpha helpers.
ViewCaptureStatus ValidateViewCaptureOptions(const ViewCaptureOptions& options,
                                             ViewCaptureMethod resolved_method,
                                             std::string& error);
ViewCaptureStatus ResolveViewLocalRegion(const Size& view_logical_size,
                                         const ViewCaptureOptions& options,
                                         Rectangle& out_local_region,
                                         std::string& error);
bool IntersectLogicalRect(const Rectangle& a, const Rectangle& b, Rectangle& out);
bool LogicalRectToPixelRect(const Rectangle& logical_rect,
                            double scale_factor,
                            int surface_pixel_width,
                            int surface_pixel_height,
                            Rectangle& out_pixel_rect);
void UnpremultiplyBgraToStraight(uint8_t* pixels, size_t pixel_count);
void ScalePremultipliedBgraAlpha(uint8_t* pixels, size_t pixel_count, double alpha);

// Exact 2D affine decomposition M = T(tx, ty) * R(pre_rotate_deg) * S(scale_x, scale_y) *
// R(post_rotate_deg) into pure 2D translate/rotate/scale steps (avoids 4x4 matrix transforms
// such as GTK 4's gsk_transform_matrix which gsk_cairo_renderer renders as solid hot pink).
struct DecomposedAffine2D {
  double tx = 0.0;
  double ty = 0.0;
  double pre_rotate_deg = 0.0;
  double scale_x = 1.0;
  double scale_y = 1.0;
  double post_rotate_deg = 0.0;
  bool has_translate = false;
  bool has_pre_rotate = false;
  bool has_scale = false;
  bool has_post_rotate = false;
};

// Decomposes the 2D column-basis affine transform:
//   x' = a * x + c * y + tx
//   y' = b * x + d * y + ty
// Returns false if any entry is non-finite or the linear part is degenerate.
bool DecomposeAffine2D(double a,
                       double b,
                       double c,
                       double d,
                       double tx,
                       double ty,
                       DecomposedAffine2D& out);

// Validates a tightly packed 4-byte-per-pixel snapshot buffer against reported dimensions.
bool ValidateSnapshotPixelBuffer(int pixel_width,
                                 int pixel_height,
                                 const void* pixel_data,
                                 size_t byte_length,
                                 size_t& out_expected_bytes,
                                 std::string& out_error);

// Resolves the effective capture scale factor from actual rendered pixel dimensions vs logical
// element size and expected DPI scale, preserving expected_scale within ±1 px rounding tolerance.
double ResolveEffectiveSnapshotScale(int actual_pixel_width,
                                     int actual_pixel_height,
                                     double logical_width,
                                     double logical_height,
                                     double expected_scale);

// Exclusively owns a temporary file; publication never overwrites an existing entry.
class CaptureOutputFile {
 public:
  ~CaptureOutputFile();
  bool Create(const std::string& destination, std::string& error);
  bool Publish(std::string& error);
  bool Discard(std::string& error);
  const std::string& TemporaryPath() const { return temporary_; }
 private:
  std::string destination_;
  std::string temporary_;
  std::string directory_;
};
}  // namespace nativeapi::detail
