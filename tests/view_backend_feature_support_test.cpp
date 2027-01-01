#include "../src/application.h"
#include "../src/canvas_view.h"
#include "../src/foundation/dispatcher.h"
#include "../src/screen_capturer.h"
#include "../src/view.h"
#include "../src/window.h"

#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#ifdef _WIN32
#include <windows.h>
#include <thread>
#endif

#if defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
#include <pango/pango.h>
#include "gtk_test_compat.h"
#endif

#include <array>
#include <iostream>
#include <memory>

namespace {

using nativeapi::Application;
using nativeapi::CanvasView;
using nativeapi::Label;
using nativeapi::ScreenCapturer;
using nativeapi::TextView;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::ViewFeature;
using nativeapi::ViewFeatureSupport;
using nativeapi::Window;

constexpr std::array<ViewFeature, 7> kAllFeatures = {
    ViewFeature::FixedLineHeight,
    ViewFeature::TextTruncation,
    ViewFeature::FontWeightResolution,
    ViewFeature::RoundedCornerClipping,
    ViewFeature::Antialiasing,
    ViewFeature::PartialCapture,
    ViewFeature::FrameNotification,
};

const char* FeatureName(ViewFeature feature) {
  switch (feature) {
    case ViewFeature::FixedLineHeight: return "FixedLineHeight";
    case ViewFeature::TextTruncation: return "TextTruncation";
    case ViewFeature::FontWeightResolution: return "FontWeightResolution";
    case ViewFeature::RoundedCornerClipping: return "RoundedCornerClipping";
    case ViewFeature::Antialiasing: return "Antialiasing";
    case ViewFeature::PartialCapture: return "PartialCapture";
    case ViewFeature::FrameNotification: return "FrameNotification";
  }
  return "InvalidFeature";
}

const char* SupportName(ViewFeatureSupport support) {
  switch (support) {
    case ViewFeatureSupport::Unknown: return "Unknown";
    case ViewFeatureSupport::Native: return "Native";
    case ViewFeatureSupport::Approximate: return "Approximate";
    case ViewFeatureSupport::StoredOnly: return "StoredOnly";
    case ViewFeatureSupport::Unavailable: return "Unavailable";
  }
  return "InvalidSupport";
}

struct Checker {
  int failures = 0;

  void Expect(bool condition, const char* what) {
    if (!condition) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  }

  void ExpectSupport(ViewFeatureSupport actual,
                     ViewFeatureSupport expected,
                     const char* context,
                     ViewFeature feature) {
    if (actual != expected) {
      std::cerr << "FAIL: " << context << " [" << FeatureName(feature) << "] expected "
                << SupportName(expected) << ", got " << SupportName(actual) << std::endl;
      ++failures;
    }
  }
};

void CheckInvalidInputs(Checker& c) {
  const auto invalid_feature = static_cast<ViewFeature>(999);
  const auto negative_feature = static_cast<ViewFeature>(-1);
  const auto invalid_backend = static_cast<ViewBackend>(100);

  c.Expect(!View::IsBackendSupported(invalid_backend),
           "View::IsBackendSupported rejects invalid backend");
  c.Expect(!View::SetDefaultBackend(invalid_backend),
           "View::SetDefaultBackend rejects invalid backend");

  c.Expect(View::GetBackendFeatureSupport(ViewBackend::Native, invalid_feature) ==
               ViewFeatureSupport::Unknown,
           "invalid ViewFeature returns Unknown on Native");
  c.Expect(View::GetBackendFeatureSupport(ViewBackend::Native, negative_feature) ==
               ViewFeatureSupport::Unknown,
           "negative ViewFeature returns Unknown on Native");
  c.Expect(View::GetBackendFeatureSupport(ViewBackend::WinUI3, invalid_feature) ==
               ViewFeatureSupport::Unknown,
           "invalid ViewFeature returns Unknown on WinUI3");
  c.Expect(View::GetBackendFeatureSupport(invalid_backend, invalid_feature) ==
               ViewFeatureSupport::Unknown,
           "invalid ViewFeature + invalid ViewBackend returns Unknown");

  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(invalid_backend, f),
                    ViewFeatureSupport::Unavailable, "invalid ViewBackend", f);
  }
}

#if defined(_WIN32)
void CheckWin32Controls(Checker& c) {
  const ViewFeatureSupport expected_capture =
      ScreenCapturer::IsSupported() ? ViewFeatureSupport::Native : ViewFeatureSupport::Unavailable;

  // Classic Win32 backend-level queries must be independent of WinUI 3 state.
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::StoredOnly, "Win32 backend", ViewFeature::FixedLineHeight);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::TextTruncation),
                  ViewFeatureSupport::Approximate, "Win32 backend", ViewFeature::TextTruncation);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FontWeightResolution),
      ViewFeatureSupport::Approximate, "Win32 backend", ViewFeature::FontWeightResolution);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::RoundedCornerClipping),
      ViewFeatureSupport::Approximate, "Win32 backend", ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::Antialiasing),
                  ViewFeatureSupport::Approximate, "Win32 backend", ViewFeature::Antialiasing);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture),
                  expected_capture, "Win32 backend", ViewFeature::PartialCapture);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FrameNotification),
      ViewFeatureSupport::Approximate, "Win32 backend", ViewFeature::FrameNotification);

  // Capture permission is separate from feature support: HasPermission() is always false on Windows.
  c.Expect(!ScreenCapturer::HasPermission(),
           "Windows ScreenCapturer::HasPermission reports false (no shared grant)");
  c.Expect(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture) ==
               expected_capture,
           "Windows PartialCapture support is independent of HasPermission()");

  auto box = std::make_shared<View>();
  auto label = std::make_shared<Label>("Win32 label");
  auto editor = std::make_shared<TextView>("Win32 editor");
  auto canvas = std::make_shared<CanvasView>();

  c.Expect(box->GetBackend() == ViewBackend::Native, "Win32 box backend is Native");
  c.Expect(label->GetBackend() == ViewBackend::Native, "Win32 label backend is Native");
  c.Expect(editor->GetBackend() == ViewBackend::Native, "Win32 TextView backend is Native");
  c.Expect(canvas->GetBackend() == ViewBackend::Native, "Win32 CanvasView backend is Native");

  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::StoredOnly, "Win32 Label", ViewFeature::FixedLineHeight);
  c.ExpectSupport(editor->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::StoredOnly, "Win32 TextView", ViewFeature::FixedLineHeight);
  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::TextTruncation),
                  ViewFeatureSupport::Approximate, "Win32 Label", ViewFeature::TextTruncation);
  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::FontWeightResolution),
                  ViewFeatureSupport::Approximate, "Win32 Label",
                  ViewFeature::FontWeightResolution);
  c.ExpectSupport(box->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                  ViewFeatureSupport::Approximate, "Win32 Container",
                  ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                  ViewFeatureSupport::StoredOnly, "Win32 Label",
                  ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(box->GetFeatureSupport(ViewFeature::Antialiasing),
                  ViewFeatureSupport::Approximate, "Win32 Container", ViewFeature::Antialiasing);
  c.ExpectSupport(canvas->GetFeatureSupport(ViewFeature::Antialiasing), ViewFeatureSupport::Native,
                  "Win32 CanvasView", ViewFeature::Antialiasing);
  c.ExpectSupport(box->GetFeatureSupport(ViewFeature::PartialCapture), expected_capture,
                  "Win32 Container", ViewFeature::PartialCapture);
  c.ExpectSupport(box->GetFeatureSupport(ViewFeature::FrameNotification),
                  ViewFeatureSupport::Approximate, "Win32 Container (owning thread)",
                  ViewFeature::FrameNotification);

  // FrameNotification on Win32 matches actual RequestUpdate() behavior on the owning thread.
  c.Expect(box->RequestUpdate(), "Win32 box RequestUpdate succeeds on owning UI thread");
  box->CancelUpdate();

  // Off the owning UI thread, ScheduleViewUpdate rejects scheduling -> Unavailable.
  ViewFeatureSupport off_thread_frame = ViewFeatureSupport::Unknown;
  std::thread worker([&] {
    off_thread_frame = box->GetFeatureSupport(ViewFeature::FrameNotification);
  });
  worker.join();
  c.ExpectSupport(off_thread_frame, ViewFeatureSupport::Unavailable,
                  "Win32 Container (off owning thread)", ViewFeature::FrameNotification);

  // Unbacked/null native handle -> Unknown for rendering, Unavailable for FrameNotification.
  auto unbacked = std::make_shared<View>(static_cast<void*>(nullptr));
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::Unknown, "Win32 unbacked View", ViewFeature::FixedLineHeight);
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FrameNotification),
                  ViewFeatureSupport::Unavailable, "Win32 unbacked View",
                  ViewFeature::FrameNotification);
  c.Expect(unbacked->GetFeatureSupport(static_cast<ViewFeature>(999)) ==
               ViewFeatureSupport::Unknown,
           "Win32 invalid ViewFeature on instance returns Unknown");
}
#endif

static int RunTests(int argc, char** argv) {
  Checker c;
  CheckInvalidInputs(c);

#if defined(__wasi__)
  (void)argc;
  (void)argv;
  c.Expect(!View::IsSupported(), "WASI View::IsSupported is false");
  c.Expect(!View::IsBackendSupported(ViewBackend::Native),
           "WASI View::IsBackendSupported(Native) is false");
  c.Expect(!View::IsBackendSupported(ViewBackend::WinUI3),
           "WASI View::IsBackendSupported(WinUI3) is false");
  auto view = std::make_shared<View>();
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, f),
                    ViewFeatureSupport::Unavailable, "WASI Native backend", f);
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unavailable, "WASI WinUI3 backend", f);
    c.ExpectSupport(view->GetFeatureSupport(f), ViewFeatureSupport::Unavailable, "WASI View", f);
  }
  c.Expect(view->GetFeatureSupport(static_cast<ViewFeature>(42)) == ViewFeatureSupport::Unknown,
           "WASI invalid feature on instance returns Unknown");
  return c.failures == 0 ? 0 : 1;

#elif defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
  (void)argc;
  (void)argv;
  c.Expect(!View::IsSupported(), "Mobile stub View::IsSupported is false");
  auto view = std::make_shared<View>();
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, f),
                    ViewFeatureSupport::Unavailable, "Mobile Native backend", f);
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unavailable, "Mobile WinUI3 backend", f);
    c.ExpectSupport(view->GetFeatureSupport(f), ViewFeatureSupport::Unavailable, "Mobile View", f);
  }
  return c.failures == 0 ? 0 : 1;

#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
  // Before GTK/GdkDisplay initialization, backend queries must reflect uninitialized host state
  // without triggering gtk_init_check() as a side effect.
  c.Expect(View::IsSupported(), "Linux View::IsSupported is true");
  c.Expect(View::IsBackendSupported(ViewBackend::Native),
           "Linux View::IsBackendSupported(Native) is true");
  c.Expect(!View::IsBackendSupported(ViewBackend::WinUI3),
           "Linux View::IsBackendSupported(WinUI3) is false");
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unavailable, "Linux WinUI3 backend", f);
  }

  const bool pango_150 =
#if PANGO_VERSION_CHECK(1, 50, 0)
      (pango_version_check(1, 50, 0) == nullptr);
#else
      false;
#endif
  const bool pango_144 = (pango_version_check(1, 44, 0) == nullptr);
  const bool gtk4 = (GTK_MAJOR_VERSION >= 4);
  const bool gtk_46 = gtk4 && (gtk_check_version(4, 6, 0) == nullptr);

  if (gdk_display_get_default() == nullptr) {
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FixedLineHeight),
        pango_150 ? ViewFeatureSupport::Unknown : ViewFeatureSupport::StoredOnly,
        "Linux pre-display", ViewFeature::FixedLineHeight);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::TextTruncation),
        ViewFeatureSupport::Unknown, "Linux pre-display", ViewFeature::TextTruncation);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FontWeightResolution),
        ViewFeatureSupport::Unknown, "Linux pre-display", ViewFeature::FontWeightResolution);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::RoundedCornerClipping),
        gtk4 ? ViewFeatureSupport::Unknown : ViewFeatureSupport::StoredOnly,
        "Linux pre-display", ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::Antialiasing),
                    ViewFeatureSupport::Unknown, "Linux pre-display", ViewFeature::Antialiasing);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture),
        gtk4 ? ViewFeatureSupport::Unknown : ViewFeatureSupport::Unavailable,
        "Linux pre-display", ViewFeature::PartialCapture);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FrameNotification),
        nativeapi::IsMainThreadDispatchSupported() ? ViewFeatureSupport::Approximate
                                                   : ViewFeatureSupport::Unavailable,
        "Linux pre-display", ViewFeature::FrameNotification);
    c.Expect(gdk_display_get_default() == nullptr,
             "Pre-display backend queries must not implicitly initialize GdkDisplay");
  }

  if (!GtkTestInit(&argc, &argv)) {
    return c.failures == 0 ? 77 : 1;
  }
  Application::GetInstance();

  // After GTK display initialization, the context token changes and invalidates pre-display cache.
  const ViewFeatureSupport expected_line_height =
      pango_150 ? ViewFeatureSupport::Native : ViewFeatureSupport::StoredOnly;
  const ViewFeatureSupport expected_weight =
      pango_144 ? ViewFeatureSupport::Native : ViewFeatureSupport::Approximate;
  const ViewFeatureSupport expected_clip =
      gtk4 ? ViewFeatureSupport::Native : ViewFeatureSupport::StoredOnly;
  const ViewFeatureSupport expected_capture =
      (gtk4 && ScreenCapturer::IsSupported()) ? ViewFeatureSupport::Approximate
                                              : ViewFeatureSupport::Unavailable;

  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FixedLineHeight),
      expected_line_height, "Linux post-init backend", ViewFeature::FixedLineHeight);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::TextTruncation),
                  ViewFeatureSupport::Native, "Linux post-init backend",
                  ViewFeature::TextTruncation);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FontWeightResolution),
      expected_weight, "Linux post-init backend", ViewFeature::FontWeightResolution);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::RoundedCornerClipping),
      expected_clip, "Linux post-init backend", ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::Antialiasing),
                  ViewFeatureSupport::Native, "Linux post-init backend", ViewFeature::Antialiasing);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture),
                  expected_capture, "Linux post-init backend", ViewFeature::PartialCapture);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FrameNotification),
      ViewFeatureSupport::Approximate, "Linux post-init backend", ViewFeature::FrameNotification);

  // Capture permission is separate from feature support on Linux too.
  c.Expect(!ScreenCapturer::HasPermission(), "Linux HasPermission is false (no shared grant)");
  c.Expect(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture) ==
               expected_capture,
           "Linux PartialCapture support is independent of HasPermission()");

  auto box = std::make_shared<View>();
  auto label = std::make_shared<Label>("Linux label");
  auto editor = std::make_shared<TextView>("Linux editor");
  auto canvas = std::make_shared<CanvasView>();

  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::FixedLineHeight), expected_line_height,
                  "Linux Label", ViewFeature::FixedLineHeight);
  c.ExpectSupport(editor->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  gtk_46 ? ViewFeatureSupport::Native : ViewFeatureSupport::StoredOnly,
                  "Linux TextView", ViewFeature::FixedLineHeight);
  c.ExpectSupport(box->GetFeatureSupport(ViewFeature::RoundedCornerClipping), expected_clip,
                  "Linux Container", ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(canvas->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                  gtk4 ? ViewFeatureSupport::Approximate : ViewFeatureSupport::StoredOnly,
                  "Linux CanvasView", ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(label->GetFeatureSupport(ViewFeature::FrameNotification),
                  ViewFeatureSupport::Approximate, "Linux Label", ViewFeature::FrameNotification);
  c.Expect(label->RequestUpdate(), "Linux Label RequestUpdate succeeds");
  label->CancelUpdate();

  auto unbacked = std::make_shared<View>(static_cast<void*>(nullptr));
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::Unknown, "Linux unbacked View", ViewFeature::FixedLineHeight);
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FrameNotification),
                  ViewFeatureSupport::Unavailable, "Linux unbacked View",
                  ViewFeature::FrameNotification);

  return c.failures == 0 ? 0 : 1;

#elif defined(__APPLE__)
  (void)argc;
  (void)argv;
  Application::GetInstance();

  c.Expect(View::IsSupported(), "macOS View::IsSupported is true");
  c.Expect(View::IsBackendSupported(ViewBackend::Native),
           "macOS View::IsBackendSupported(Native) is true");
  c.Expect(!View::IsBackendSupported(ViewBackend::WinUI3),
           "macOS View::IsBackendSupported(WinUI3) is false");
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unavailable, "macOS WinUI3 backend", f);
  }

  const ViewFeatureSupport expected_capture =
      ScreenCapturer::IsSupported() ? ViewFeatureSupport::Native : ViewFeatureSupport::Unavailable;

  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FixedLineHeight),
      ViewFeatureSupport::Native, "macOS backend", ViewFeature::FixedLineHeight);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::TextTruncation),
                  ViewFeatureSupport::Native, "macOS backend", ViewFeature::TextTruncation);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FontWeightResolution),
      ViewFeatureSupport::Native, "macOS backend", ViewFeature::FontWeightResolution);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::RoundedCornerClipping),
      ViewFeatureSupport::Native, "macOS backend", ViewFeature::RoundedCornerClipping);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::Antialiasing),
                  ViewFeatureSupport::Native, "macOS backend", ViewFeature::Antialiasing);
  c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::PartialCapture),
                  expected_capture, "macOS backend", ViewFeature::PartialCapture);
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FrameNotification),
      ViewFeatureSupport::Approximate, "macOS backend", ViewFeature::FrameNotification);

  auto box = std::make_shared<View>();
  auto label = std::make_shared<Label>("macOS label");
  auto editor = std::make_shared<TextView>("macOS editor");
  auto canvas = std::make_shared<CanvasView>();

  c.Expect(box->GetBackend() == ViewBackend::Native, "macOS view backend is Native");
  for (const auto& v : std::array<std::shared_ptr<View>, 4>{box, label, editor, canvas}) {
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::FixedLineHeight), ViewFeatureSupport::Native,
                    "macOS control", ViewFeature::FixedLineHeight);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::TextTruncation), ViewFeatureSupport::Native,
                    "macOS control", ViewFeature::TextTruncation);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::FontWeightResolution),
                    ViewFeatureSupport::Native, "macOS control",
                    ViewFeature::FontWeightResolution);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Native, "macOS control",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::Antialiasing), ViewFeatureSupport::Native,
                    "macOS control", ViewFeature::Antialiasing);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::PartialCapture), expected_capture,
                    "macOS control", ViewFeature::PartialCapture);
    c.ExpectSupport(v->GetFeatureSupport(ViewFeature::FrameNotification),
                    ViewFeatureSupport::Approximate, "macOS control",
                    ViewFeature::FrameNotification);
  }
  // Permission check must stay separate from PartialCapture support.
  (void)ScreenCapturer::HasPermission();
  c.Expect(label->GetFeatureSupport(ViewFeature::PartialCapture) == expected_capture,
           "macOS PartialCapture matches ScreenCapturer::IsSupported() regardless of permission");

  c.Expect(label->RequestUpdate(), "macOS Label RequestUpdate succeeds");
  label->CancelUpdate();

  auto unbacked = std::make_shared<View>(static_cast<void*>(nullptr));
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FixedLineHeight),
                  ViewFeatureSupport::Unknown, "macOS unbacked View", ViewFeature::FixedLineHeight);
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::FrameNotification),
                  ViewFeatureSupport::Unavailable, "macOS unbacked View",
                  ViewFeature::FrameNotification);
  c.ExpectSupport(unbacked->GetFeatureSupport(ViewFeature::PartialCapture), expected_capture,
                  "macOS unbacked View", ViewFeature::PartialCapture);
  c.Expect(unbacked->GetFeatureSupport(static_cast<ViewFeature>(999)) ==
               ViewFeatureSupport::Unknown,
           "macOS invalid ViewFeature on instance returns Unknown");

  return c.failures == 0 ? 0 : 1;

#elif defined(_WIN32)
  (void)argc;
  (void)argv;
  Application::GetInstance();

  c.Expect(View::IsSupported(), "Windows View::IsSupported is true");
  c.Expect(View::IsBackendSupported(ViewBackend::Native),
           "Windows View::IsBackendSupported(Native) is true");

#ifdef NATIVEAPI_TEST_WINUI3
  c.Expect(View::IsBackendSupported(ViewBackend::WinUI3),
           "WinUI3 build reports View::IsBackendSupported(WinUI3) == true");
  c.Expect(View::GetDefaultBackend() == ViewBackend::WinUI3,
           "WinUI3 build defaults to ViewBackend::WinUI3");

  // Before any WinUI 3 view is created, WinUI 3 runtime state is unknown on this thread.
  // Querying must not initialize WinUI 3 or fabricate support.
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unknown, "WinUI3 pre-init backend", f);
  }
  // Classic Win32 remains independently queryable even while WinUI 3 is uninitialized.
  c.ExpectSupport(
      View::GetBackendFeatureSupport(ViewBackend::Native, ViewFeature::FixedLineHeight),
      ViewFeatureSupport::StoredOnly, "Win32 backend (pre-WinUI3-init)",
      ViewFeature::FixedLineHeight);

  // Trigger real view creation with default WinUI 3 backend.
  auto first_label = std::make_shared<Label>("WinUI3 probe");
  const ViewFeatureSupport expected_capture =
      ScreenCapturer::IsSupported() ? ViewFeatureSupport::Native : ViewFeatureSupport::Unavailable;

  if (first_label->GetBackend() == ViewBackend::WinUI3) {
    // WinUI 3 runtime started: pre-init Unknown cache must be invalidated immediately.
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::FixedLineHeight),
        ViewFeatureSupport::Approximate, "WinUI3 backend", ViewFeature::FixedLineHeight);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::TextTruncation),
        ViewFeatureSupport::Native, "WinUI3 backend", ViewFeature::TextTruncation);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::FontWeightResolution),
        ViewFeatureSupport::Native, "WinUI3 backend", ViewFeature::FontWeightResolution);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::RoundedCornerClipping),
        ViewFeatureSupport::Approximate, "WinUI3 backend", ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::Antialiasing),
                    ViewFeatureSupport::Native, "WinUI3 backend", ViewFeature::Antialiasing);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::PartialCapture),
        expected_capture, "WinUI3 backend", ViewFeature::PartialCapture);
    c.ExpectSupport(
        View::GetBackendFeatureSupport(ViewBackend::WinUI3, ViewFeature::FrameNotification),
        ViewFeatureSupport::Approximate, "WinUI3 backend", ViewFeature::FrameNotification);

    auto winui_box = std::make_shared<View>();
    auto winui_editor = std::make_shared<TextView>("WinUI3 editor");
    auto winui_canvas = std::make_shared<CanvasView>();
    auto winui_image = std::make_shared<nativeapi::ImageView>();

    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::FixedLineHeight),
                    ViewFeatureSupport::Approximate, "WinUI3 Label", ViewFeature::FixedLineHeight);
    c.ExpectSupport(winui_editor->GetFeatureSupport(ViewFeature::FixedLineHeight),
                    ViewFeatureSupport::StoredOnly, "WinUI3 TextView",
                    ViewFeature::FixedLineHeight);
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::TextTruncation),
                    ViewFeatureSupport::Native, "WinUI3 Label", ViewFeature::TextTruncation);
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::FontWeightResolution),
                    ViewFeatureSupport::Native, "WinUI3 Label",
                    ViewFeature::FontWeightResolution);
    c.ExpectSupport(winui_box->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Native, "WinUI3 Container",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(winui_canvas->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Native, "WinUI3 CanvasView",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Native, "WinUI3 Label",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(winui_image->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Native, "WinUI3 ImageView",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(winui_editor->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                    ViewFeatureSupport::Approximate, "WinUI3 TextView",
                    ViewFeature::RoundedCornerClipping);
    c.ExpectSupport(winui_canvas->GetFeatureSupport(ViewFeature::Antialiasing),
                    ViewFeatureSupport::Native, "WinUI3 CanvasView", ViewFeature::Antialiasing);
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::PartialCapture), expected_capture,
                    "WinUI3 Label", ViewFeature::PartialCapture);

    // Non-root WinUI 3 views cannot schedule RequestUpdate() -> Unavailable.
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::FrameNotification),
                    ViewFeatureSupport::Unavailable, "WinUI3 non-root Label",
                    ViewFeature::FrameNotification);
    c.Expect(!first_label->RequestUpdate(), "WinUI3 non-root RequestUpdate returns false");

    // Root WinUI 3 view wraps the window HWND and supports DWM-paced RequestUpdate().
    {
      auto win = std::make_shared<Window>();
      auto root = win->GetContentView();
      c.Expect(root != nullptr && root->GetBackend() == ViewBackend::WinUI3,
               "WinUI3 Window root view uses WinUI3 backend");
      if (root) {
        c.ExpectSupport(root->GetFeatureSupport(ViewFeature::RoundedCornerClipping),
                        ViewFeatureSupport::Approximate, "WinUI3 root View",
                        ViewFeature::RoundedCornerClipping);
        c.ExpectSupport(root->GetFeatureSupport(ViewFeature::FrameNotification),
                        ViewFeatureSupport::Approximate, "WinUI3 root View",
                        ViewFeature::FrameNotification);
        c.Expect(root->RequestUpdate(), "WinUI3 root RequestUpdate succeeds");
        root->CancelUpdate();
      }
      win->Close();
    }

    // Switching default backend to Native must keep Win32 and WinUI 3 views independent.
    c.Expect(View::SetDefaultBackend(ViewBackend::Native),
             "SetDefaultBackend(Native) succeeds in WinUI3 build");
    CheckWin32Controls(c);
    // Existing WinUI 3 instance still reports WinUI 3 capabilities.
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::FixedLineHeight),
                    ViewFeatureSupport::Approximate,
                    "Existing WinUI3 Label after SetDefaultBackend(Native)",
                    ViewFeature::FixedLineHeight);
    c.Expect(View::SetDefaultBackend(ViewBackend::WinUI3),
             "Restore SetDefaultBackend(WinUI3)");
  } else {
    // WinUI 3 runtime failed and fell back to classic Win32:
    // WinUI 3 backend queries must now report Unavailable (cache invalidated!),
    // and the fallback instance must report classic Win32 capabilities only.
    std::cout << "view_backend_feature_support_test: WinUI3 runtime fell back to classic Win32"
              << std::endl;
    c.Expect(first_label->GetBackend() == ViewBackend::Native,
             "Fallback view reports ViewBackend::Native");
    for (ViewFeature f : kAllFeatures) {
      c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                      ViewFeatureSupport::Unavailable, "WinUI3 backend after fallback", f);
    }
    c.ExpectSupport(first_label->GetFeatureSupport(ViewFeature::FixedLineHeight),
                    ViewFeatureSupport::StoredOnly, "Fallback Win32 Label",
                    ViewFeature::FixedLineHeight);
    CheckWin32Controls(c);
  }
#else
  c.Expect(!View::IsBackendSupported(ViewBackend::WinUI3),
           "Non-WinUI3 build reports View::IsBackendSupported(WinUI3) == false");
  for (ViewFeature f : kAllFeatures) {
    c.ExpectSupport(View::GetBackendFeatureSupport(ViewBackend::WinUI3, f),
                    ViewFeatureSupport::Unavailable, "Non-WinUI3 build WinUI3 backend", f);
  }
  CheckWin32Controls(c);
#endif

  return c.failures == 0 ? 0 : 1;
#else
  (void)argc;
  (void)argv;
  return c.failures == 0 ? 0 : 1;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  const int result = RunTests(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  if (result == 0) {
    std::cout << "view_backend_feature_support_test: all passed" << std::endl;
  }
  return result;
}
