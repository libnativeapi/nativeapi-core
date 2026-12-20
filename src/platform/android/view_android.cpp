// Views are not available on Android: IsSupported() is false and every call is a
// no-op, so the interface layer links and the bindings behave predictably.

#include "../../view.h"
#include "../../view_impl.h"
#include "../../window.h"

namespace nativeapi {

// Shared layout batching; this backend schedules painting itself (or is a stub).
void View::Impl::BeginNativeUpdates() {}
void View::Impl::EndNativeUpdates(bool) {}

bool View::Impl::RequestNativeUpdate() {
  return false;
}

Size View::Impl::MeasureNativeText(const std::string& text, const TextMeasureOptions& options) {
  return MeasureTextFallback(text, options);
}

FontMetrics View::Impl::MeasureNativeFontMetrics(const FontMetricsOptions&) {
  return FontMetrics{};
}

struct View::Impl::Platform {};

View::Impl::Impl(View* owner, void* native, bool owned)
    : owner(owner), native(nullptr), owned(owned), id(IdAllocator::Allocate<View>()) {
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

void View::Impl::StartNativeListening() {}

void View::Impl::StopNativeListening() {}

void View::Impl::ObserveNativeResize(bool) {}

bool View::IsSupported() {
  return false;
}

bool View::IsBackendSupported(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

bool View::SetDefaultBackend(ViewBackend backend) {
  return backend == ViewBackend::Native;
}

ViewBackend View::GetDefaultBackend() {
  return ViewBackend::Native;
}

std::shared_ptr<View> Window::GetContentView() const {
  return nullptr;
}

Label::Label(const std::string&) : View(NativeControl{nullptr}) {}
void Label::SetText(const std::string&) {}
std::string Label::GetText() const {
  return "";
}
void Label::SetTextColor(Color) {}
Color Label::GetTextColor() const {
  return Color{0, 0, 0, 0};
}
void Label::SetFontSize(double) {}
double Label::GetFontSize() const {
  return 0.0;
}
void Label::SetFontFamily(const std::optional<std::string>&) {}
std::optional<std::string> Label::GetFontFamily() const {
  return std::nullopt;
}
void Label::SetFontWeight(int) {}
int Label::GetFontWeight() const {
  return 0;
}
void Label::SetTextAlignment(TextAlignment) {}
TextAlignment Label::GetTextAlignment() const {
  return TextAlignment::Start;
}
void Label::SetLineLimit(int) {}
int Label::GetLineLimit() const {
  return 0;
}
void Label::SetLineHeight(double) {}
double Label::GetLineHeight() const {
  return 0.0;
}
void Label::SetLineSpacing(double) {}
double Label::GetLineSpacing() const {
  return 0.0;
}
void Label::SetTracking(double) {}
double Label::GetTracking() const {
  return 0.0;
}
void Label::SetTextRuns(const std::vector<TextRun>&) {}
void Label::ClearTextRuns() {}

Button::Button(const std::string&) : View(NativeControl{nullptr}) {}
void Button::SetText(const std::string&) {}
std::string Button::GetText() const {
  return "";
}
void Button::SetFontSize(double) {}
double Button::GetFontSize() const {
  return 0.0;
}
void Button::SetFontFamily(const std::optional<std::string>&) {}
std::optional<std::string> Button::GetFontFamily() const {
  return std::nullopt;
}
void Button::SetFontWeight(int) {}
int Button::GetFontWeight() const {
  return 0;
}

TextView::TextView(const std::string&) : View(NativeControl{nullptr}) {
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
}

TextField::TextField(const std::string&) : View(NativeControl{nullptr}) {}
void TextField::SetText(const std::string&) {}
std::string TextField::GetText() const {
  return "";
}
void TextField::SetTextColor(Color) {}
Color TextField::GetTextColor() const {
  return Color{0, 0, 0, 0};
}
void TextField::SetFontSize(double) {}
double TextField::GetFontSize() const {
  return 0.0;
}
void TextField::SetFontFamily(const std::optional<std::string>&) {}
std::optional<std::string> TextField::GetFontFamily() const {
  return std::nullopt;
}
void TextField::SetFontWeight(int) {}
int TextField::GetFontWeight() const {
  return 0;
}
void TextField::SetTextAlignment(TextAlignment) {}
TextAlignment TextField::GetTextAlignment() const {
  return TextAlignment::Start;
}
void TextField::SetPlaceholder(const std::optional<std::string>&) {}
std::optional<std::string> TextField::GetPlaceholder() const {
  return std::nullopt;
}
void TextField::SetEditable(bool) {}
bool TextField::IsEditable() const {
  return false;
}
void TextField::SetSecure(bool) {}
bool TextField::IsSecure() const {
  return false;
}
void TextField::SetMultiline(bool) {}
bool TextField::IsMultiline() const {
  return false;
}
void TextField::SetBordered(bool) {}
bool TextField::IsBordered() const {
  return false;
}
void TextField::SetSelection(TextRange) {}
TextRange TextField::GetSelection() const {
  return TextRange{0, 0};
}
bool TextField::IsComposing() const {
  return false;
}

ImageView::ImageView() : View(NativeControl{nullptr}) {}
void ImageView::SetImage(std::shared_ptr<Image>) {}
std::shared_ptr<Image> ImageView::GetImage() const {
  return nullptr;
}

}  // namespace nativeapi
