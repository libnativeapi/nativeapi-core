// Shared unsupported-platform View stub implementation.

#include "../../../view.h"
#include "../../../view_impl.h"
#include "../../../window.h"

namespace nativeapi {

// Shared layout batching; this backend schedules painting itself (or is a stub).
void View::Impl::BeginNativeUpdates() {}
void View::Impl::EndNativeUpdates(bool) {}

bool View::Impl::RequestNativeUpdate() {
  return false;
}

ViewFrameStage View::Impl::GetGuaranteedNativeFrameStage() const {
  return ViewFrameStage::None;
}

ViewFrameNotificationStatus View::Impl::QueryNativeFrameWindowState() const {
  return ViewFrameNotificationStatus::Unsupported;
}

void View::Impl::BeginNativeFrameFence(uint64_t fence_token, ViewFrameStage) {
  CompleteNativeFrameFence(fence_token, ViewFrameStage::None,
                           ViewFrameNotificationStatus::Unsupported);
}

void View::Impl::CancelNativeFrameFence() {}

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  return MeasureTextFallback(text, options);
}

TextMetrics View::Impl::MeasureNativeTextMetrics(const std::string&, const TextMeasureOptions&) {
  return TextMetrics{};
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions&) {
  return FontMetrics{};
}

TextLayoutMetrics View::Impl::MeasureNativeTextLayout(const std::string&,
                                                      const TextLayoutOptions&) {
  return TextLayoutMetrics{};
}

TextLayoutMetrics View::Impl::MeasureNativeTextRunsLayout(const std::vector<TextRun>&,
                                                          const TextLayoutOptions&) {
  return TextLayoutMetrics{};
}

TextLayoutMetrics View::Impl::GetNativeLabelTextLayoutMetrics() const {
  return TextLayoutMetrics{};
}

uint64_t View::Impl::GetNativeFeatureContextToken(ViewBackend) {
  return 0;
}

ViewFeatureSupport View::Impl::QueryNativeBackendFeatureSupport(ViewBackend, ViewFeature) {
  return ViewFeatureSupport::Unavailable;
}

ViewFeatureSupport View::Impl::QueryNativeFeatureSupport(ViewFeature) const {
  return ViewFeatureSupport::Unavailable;
}
ControlMeasureResult View::Impl::MeasureNativeControl(const ControlMeasureOptions&,
                                                      const std::vector<std::string>&,
                                                      const std::shared_ptr<Window>&) {
  return ControlMeasureResult{};
}

void View::Impl::ReleaseNativeControlMeasureResources() {}

struct View::Impl::Platform {};

View::Impl::Impl(View* owner, void* native, bool owned)
    : owner(owner),
      native(nullptr),
      owned(owned),
      requested_backend(View::GetDefaultBackend()),
      id(IdAllocator::Allocate<View>()) {
  (void)native;
}

View::Impl::~Impl() = default;

void* View::Impl::CreateNativeContainer() {
  return nullptr;
}

void View::Impl::SetNativeFrame(Rectangle) {}

Rectangle View::Impl::GetNativeFrame() const {
  return Rectangle{0, 0, 0, 0};
}

Rectangle View::Impl::GetNativeBoundsInRoot(const Impl&) const {
  return Rectangle{0, 0, 0, 0};
}

ViewDiagnostics View::Impl::GetNativeDiagnostics() const {
  ViewDiagnostics diag{};
  FillSharedDiagnosticsBase(diag);
  diag.valid = false;
  diag.mounted = false;
  diag.backend_name = "Unsupported";
  FinalizeDiagnostics(diag);
  return diag;
}

Size View::Impl::GetNativeIntrinsicSize() const {
  return Size{0, 0};
}

void View::Impl::AddNativeSubview(Impl&, size_t) {}

void View::Impl::RemoveNativeSubview(Impl&) {}

void View::Impl::SetNativeVisible(bool) {}

void View::Impl::SetNativeEnabled(bool) {}

bool View::Impl::IsNativeEnabled() const {
  return false;
}

void View::Impl::SetNativeBackgroundColor(Color) {}
void View::Impl::SetNativeBorder(Color, double) {}
void View::Impl::SetNativeCornerRadius(double) {}
void View::Impl::SetNativeOpacity(double) {}
void View::Impl::SetNativeClipToBounds(bool) {}
void View::Impl::SetNativeHitTestVisible(bool) {}
void View::Impl::SetNativeCursor(ViewCursor) {}
void View::Impl::SetNativeInactiveHoverEnabled(bool) {}
void View::Impl::SetNativeShadow(bool, Color, double, double, double) {}
void View::Impl::SetNativeTransform(double, double, double) {}

void View::Impl::SetNativeTooltip(const std::optional<std::string>&) {}

void View::Impl::SetNativeAccessibilityLabel(const std::optional<std::string>&) {}

void View::Impl::NativeFocus() {}

void View::Impl::NativeBlur() {}

bool View::Impl::IsNativeFocused() const {
  return false;
}

ViewInteractionState View::Impl::GetNativeInteractionState() const {
  return ViewInteractionState{};
}

void View::Impl::ResetNativeTransientInteractionState() {}

void View::Impl::SyncNativeWindowObservation() {}

void View::Impl::StartNativeListening() {}

void View::Impl::StopNativeListening() {}

void View::Impl::ObserveNativeResize(bool) {}
void View::Impl::ApplyNativeTextColor() {}
void View::Impl::ApplyNativeFont() {}
void View::Impl::ApplyNativeTextAlignment() {}
void View::Impl::ApplyNativeTextVerticalAlignment() {}
void View::Impl::ApplyNativeLabelTypography(double) {}

bool View::IsSupported() {
  return false;
}

bool View::IsBackendSupported(ViewBackend backend) {
#if defined(__wasi__)
  (void)backend;
  return false;
#else
  return backend == ViewBackend::Native;
#endif
}

bool View::SetDefaultBackend(ViewBackend backend) {
#if defined(__wasi__)
  (void)backend;
  return false;
#else
  return backend == ViewBackend::Native;
#endif
}

ViewBackend View::GetDefaultBackend() {
  return ViewBackend::Native;
}

std::shared_ptr<View> Window::GetContentView() const {
  return nullptr;
}

Label::Label(const std::string&) : View(NativeControl{nullptr}) {}
void Label::SetText(const std::string&) {}
std::string Label::GetText() const { return ""; }
void Label::SetTextRuns(const std::vector<TextRun>&) {}
void Label::ClearTextRuns() {}

Button::Button(const std::string&) : View(NativeControl{nullptr}) {}
void Button::SetText(const std::string&) {}
std::string Button::GetText() const { return ""; }

TextView::TextView(const std::string&) : View(NativeControl{nullptr}) {
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
}

TextField::TextField(const std::string&) : View(NativeControl{nullptr}) {}
void TextField::SetText(const std::string&) {}
std::string TextField::GetText() const { return ""; }
void TextField::SetPlaceholder(const std::optional<std::string>&) {}
void TextField::SetEditable(bool) {}
void TextField::SetSecure(bool) {}
void TextField::SetMultiline(bool) {}
void TextField::SetBordered(bool) {}
void TextField::SetSelection(TextRange) {}
TextRange TextField::GetSelection() const { return TextRange{0, 0}; }
bool TextField::IsComposing() const { return false; }

ImageView::ImageView() : View(NativeControl{nullptr}) {}
void ImageView::SetImage(std::shared_ptr<Image>) {}

}  // namespace nativeapi
