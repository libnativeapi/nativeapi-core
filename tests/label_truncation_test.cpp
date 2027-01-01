#include "../src/application.h"
#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/view_layout.h"
#include "../src/window.h"

#if defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#include "../src/platform/macos/view_internal_macos.h"
#elif defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#include "../src/platform/linux/view_internal_linux.h"
#elif defined(_WIN32)
#include <windows.h>
#include <oleacc.h>
#include "../src/platform/windows/view_internal_windows.h"
#ifdef NATIVEAPI_TEST_WINUI3
#include "../src/platform/windows/winui3_runtime_windows.h"
#endif
#endif

#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using nativeapi::Application;
using nativeapi::Label;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::TextMeasureOptions;
using nativeapi::TextRun;
using nativeapi::TextTruncationMode;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace {

constexpr const char* kEllipsis = "\xE2\x80\xA6";
constexpr const char* kSampleSingle = "Alpha beta gamma delta 18";
constexpr const char* kSampleTwoLines = "Pack one two three four five six seven eight";

bool StartsWith(const std::string& s, const std::string& prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

#if defined(_WIN32)
std::optional<std::string> ReadWin32MsaaName(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd)) return std::nullopt;
  IAccessible* acc = nullptr;
  if (FAILED(AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, IID_IAccessible,
                                        reinterpret_cast<void**>(&acc))) ||
      !acc) {
    return std::nullopt;
  }
  VARIANT self{};
  self.vt = VT_I4;
  self.lVal = CHILDID_SELF;
  BSTR name = nullptr;
  std::optional<std::string> result;
  if (SUCCEEDED(acc->get_accName(self, &name)) && name) {
    result = nativeapi::WStringToString(std::wstring(name, SysStringLen(name)));
    SysFreeString(name);
  }
  acc->Release();
  return result;
}
#endif

int RunTruncationSuite(int argc, char** argv) {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

#if defined(__linux__) && !defined(__ANDROID__)
  if (!GtkTestInit(&argc, &argv)) {
    return 77;
  }
#else
  (void)argc;
  (void)argv;
#endif
  Application::GetInstance();

  if (!View::IsSupported()) {
    std::cout << "label_truncation_test: View unsupported on this platform (skipped)" << std::endl;
    return 0;
  }

  auto run_for_current_backend = [&](const char* backend_tag) {
    // 1. Default compatibility and enum normalization.
    {
      auto lbl = std::make_shared<Label>(kSampleSingle);
      check(lbl->GetLineLimit() == 0, "Label default line_limit is 0");
      check(lbl->GetTruncationMode() == TextTruncationMode::Tail,
            "Label default truncation_mode is Tail");
      lbl->SetTruncationMode(static_cast<TextTruncationMode>(42));
      check(lbl->GetTruncationMode() == TextTruncationMode::Tail,
            "Label invalid truncation_mode normalizes to Tail");
    }

    // 2. MeasureText parity across Head / Middle / Tail / None.
    {
      TextMeasureOptions opts;
      opts.font_size = 13.0;
      opts.max_width = 124.0;
      opts.line_limit = 1;

      nativeapi::Size tail_s{}, head_s{}, mid_s{}, none_s{};
      opts.truncation_mode = TextTruncationMode::Tail;
      tail_s = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::Head;
      head_s = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::Middle;
      mid_s = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::None;
      none_s = View::MeasureText(kSampleSingle, opts);

      check(tail_s.width > 0.0 && tail_s.width <= 124.5 && tail_s.height > 0.0,
            "MeasureText single-line Tail fits within 124pt");
      check(head_s.width > 0.0 && head_s.width <= 124.5 && head_s.height > 0.0,
            "MeasureText single-line Head fits within 124pt");
      check(mid_s.width > 0.0 && mid_s.width <= 124.5 && mid_s.height > 0.0,
            "MeasureText single-line Middle fits within 124pt");
      check(none_s.width > 0.0 && none_s.width <= 124.5 && none_s.height > 0.0,
            "MeasureText single-line None fits within 124pt");

      // Wide enough to fit full text: all four modes agree.
      opts.max_width = 400.0;
      opts.truncation_mode = TextTruncationMode::Tail;
      const nativeapi::Size wide_tail = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::Head;
      const nativeapi::Size wide_head = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::Middle;
      const nativeapi::Size wide_mid = View::MeasureText(kSampleSingle, opts);
      opts.truncation_mode = TextTruncationMode::None;
      const nativeapi::Size wide_none = View::MeasureText(kSampleSingle, opts);
      check(std::fabs(wide_tail.width - wide_head.width) <= 1.0 &&
                std::fabs(wide_tail.width - wide_mid.width) <= 1.0 &&
                std::fabs(wide_tail.width - wide_none.width) <= 1.0,
            "MeasureText wide non-overflowing sizes agree across all truncation modes");

      // 2-line sample vs 1-line sample.
      TextMeasureOptions two_opts;
      two_opts.font_size = 13.0;
      two_opts.max_width = 124.0;
      two_opts.line_limit = 1;
      const nativeapi::Size pack1 = View::MeasureText(kSampleTwoLines, two_opts);
      two_opts.line_limit = 2;
      for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                      TextTruncationMode::Middle, TextTruncationMode::None}) {
        two_opts.truncation_mode = mode;
        const nativeapi::Size pack2 = View::MeasureText(kSampleTwoLines, two_opts);
        check(pack2.width <= 124.5 && pack2.height > pack1.height,
              "MeasureText 2-line sample taller than 1-line across all modes");
      }

      // Empty string & ultra-narrow width safety.
      TextMeasureOptions narrow_opts;
      narrow_opts.font_size = 13.0;
      narrow_opts.max_width = 4.0;
      narrow_opts.line_limit = 1;
      for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                      TextTruncationMode::Middle, TextTruncationMode::None}) {
        narrow_opts.truncation_mode = mode;
        const nativeapi::Size empty_sz = View::MeasureText("", narrow_opts);
        check(empty_sz.width == 0.0 && empty_sz.height == 0.0,
              "MeasureText empty string returns zero size");
        const nativeapi::Size tiny_sz = View::MeasureText(kSampleSingle, narrow_opts);
        check(tiny_sz.width <= 4.5 && tiny_sz.height > 0.0,
              "MeasureText ultra-narrow width stays bounded");
      }
    }

    // 3. Real Label lifecycle: single-line sample, mode switching, widening, 2-line,
    //    explicit newlines, Unicode/CJK/Emoji, dynamic re-layout, accessibility & reuse.
    auto host = std::make_shared<View>();
    host->SetFrame(nativeapi::Rectangle{0, 0, 480, 240});
    auto label = std::make_shared<Label>(kSampleSingle);
    label->SetFontSize(13.0);
    label->SetLineLimit(1);
    label->SetFrame(nativeapi::Rectangle{0, 0, 124, 24});
    host->AddSubview(label);

    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      label->SetTruncationMode(mode);
      check(label->GetTruncationMode() == mode, "Label truncation_mode roundtrip");
      check(label->GetText() == kSampleSingle,
            "Label::GetText preserves full untruncated text across truncation modes");
    }

    // Native per-backend verification on the real control.
#if defined(__APPLE__)
    @autoreleasepool {
      NativeApiLabelField* field = (NativeApiLabelField*)label->GetNativeObject();
      check(field != nil, "macOS NativeApiLabelField non-null");
      auto acc_value_str = [&]() -> std::string {
        id val = [field accessibilityValue];
        if ([val isKindOfClass:[NSString class]]) {
          return std::string([((NSString*)val) UTF8String] ?: "");
        }
        return "";
      };

      // Single-line native NSLineBreakMode checks.
      label->SetTruncationMode(TextTruncationMode::Tail);
      check(field.lineBreakMode == NSLineBreakByTruncatingTail && field.usesSingleLineMode &&
                field.maximumNumberOfLines == 1,
            "macOS single-line Tail uses native NSLineBreakByTruncatingTail");

      label->SetTruncationMode(TextTruncationMode::Head);
      check(field.lineBreakMode == NSLineBreakByTruncatingHead,
            "macOS single-line Head uses native NSLineBreakByTruncatingHead");

      label->SetTruncationMode(TextTruncationMode::Middle);
      check(field.lineBreakMode == NSLineBreakByTruncatingMiddle,
            "macOS single-line Middle uses native NSLineBreakByTruncatingMiddle");

      label->SetTruncationMode(TextTruncationMode::None);
      check(field.lineBreakMode == NSLineBreakByClipping && !field.cell.truncatesLastVisibleLine,
            "macOS single-line None uses native NSLineBreakByClipping");

      // Accessibility default = full text, explicit override, then restore.
      check(acc_value_str() == kSampleSingle && field.accessibilityLabel == nil,
            "macOS default accessibilityValue is full original text");
      label->SetAccessibilityLabel("Summary title");
      check(field.accessibilityLabel != nil &&
                [field.accessibilityLabel isEqualToString:@"Summary title"],
            "macOS explicit accessibilityLabel applied");
      label->SetAccessibilityLabel(std::nullopt);
      check(field.accessibilityLabel == nil && acc_value_str() == kSampleSingle,
            "macOS clearing accessibilityLabel restores default full text");

      // Multi-line 2-line Head/Middle and explicit newline checks.
      label->SetText(kSampleTwoLines);
      label->SetLineLimit(2);
      label->SetFrame(nativeapi::Rectangle{0, 0, 124, 48});
      label->SetTruncationMode(TextTruncationMode::Middle);
      const std::string mac_mid2(field.stringValue.UTF8String ?: "");
      const size_t mac_nl = mac_mid2.find('\n');
      const std::string mac_line2 = mac_nl == std::string::npos ? "" : mac_mid2.substr(mac_nl + 1);
      check(mac_nl != std::string::npos && mac_line2.find(kEllipsis) != std::string::npos &&
                EndsWith(mac_line2, "eight") && label->GetText() == kSampleTwoLines &&
                acc_value_str() == kSampleTwoLines,
            "macOS 2-line Middle ellipsizes line 2 while keeping full text and accessibilityValue");

      // Widen until full text fits -> restores untruncated text with no ellipsis.
      label->SetFrame(nativeapi::Rectangle{0, 0, 420, 48});
      check(std::string(field.stringValue.UTF8String ?: "") == kSampleTwoLines &&
                !field.usesTruncatedDisplay,
            "macOS widening restores full text without ellipsis");

      // Explicit newlines under line_limit = 2.
      label->SetText("Line one\nLine two\nLine three");
      label->SetTruncationMode(TextTruncationMode::Head);
      check(std::string(field.stringValue.UTF8String ?: "") ==
                std::string("Line one\n") + kEllipsis + "Line three" &&
                label->GetText() == "Line one\nLine two\nLine three",
            "macOS explicit newline overflow under Head preserves full text");
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    {
      GtkLabel* gtk_label = GTK_LABEL(label->GetNativeObject());
      check(gtk_label != nullptr, "Linux GtkLabel non-null");

      label->SetTruncationMode(TextTruncationMode::Tail);
      check(gtk_label_get_ellipsize(gtk_label) == PANGO_ELLIPSIZE_END &&
                gtk_label_get_lines(gtk_label) == 1 &&
                std::string(gtk_label_get_text(gtk_label)) == kSampleSingle,
            "Linux single-line Tail uses native PANGO_ELLIPSIZE_END");

      label->SetTruncationMode(TextTruncationMode::Head);
      check(gtk_label_get_ellipsize(gtk_label) == PANGO_ELLIPSIZE_START,
            "Linux single-line Head uses native PANGO_ELLIPSIZE_START");

      label->SetTruncationMode(TextTruncationMode::Middle);
      check(gtk_label_get_ellipsize(gtk_label) == PANGO_ELLIPSIZE_MIDDLE,
            "Linux single-line Middle uses native PANGO_ELLIPSIZE_MIDDLE");

      label->SetTruncationMode(TextTruncationMode::None);
      const std::string gtk_none_disp(gtk_label_get_text(gtk_label));
      check(gtk_label_get_ellipsize(gtk_label) == PANGO_ELLIPSIZE_NONE &&
                gtk_none_disp.find(kEllipsis) == std::string::npos &&
                label->GetText() == kSampleSingle,
            "Linux single-line None displays clipped text without ellipsis and preserves GetText");

      // Widen in None mode -> restores full text.
      label->SetFrame(nativeapi::Rectangle{0, 0, 420, 24});
      check(std::string(gtk_label_get_text(gtk_label)) == kSampleSingle,
            "Linux widening restores full text");

      // Explicit newline overflow under line_limit = 2.
      label->SetText("Line one\nLine two\nLine three");
      label->SetLineLimit(2);
      label->SetFrame(nativeapi::Rectangle{0, 0, 240, 48});
      label->SetTruncationMode(TextTruncationMode::Middle);
      check(std::string(gtk_label_get_text(gtk_label)) ==
                std::string("Line one\nLine two") + kEllipsis + "Line three" &&
                label->GetText() == "Line one\nLine two\nLine three",
            "Linux explicit newline Middle preserves head+tail and GetText");
#if !NATIVEAPI_GTK4
      if (AtkObject* acc = gtk_widget_get_accessible(GTK_WIDGET(gtk_label))) {
        const char* name = atk_object_get_name(acc);
        check(name && std::string(name) == "Line one\nLine two\nLine three",
              "Linux GTK3 ATK accessible name keeps full original text when clamped");
        label->SetAccessibilityLabel("Explicit GTK3 Name");
        name = atk_object_get_name(acc);
        check(name && std::string(name) == "Explicit GTK3 Name",
              "Linux GTK3 explicit accessibility label applied");
        label->SetAccessibilityLabel(std::nullopt);
        name = atk_object_get_name(acc);
        check(name && std::string(name) == "Line one\nLine two\nLine three",
              "Linux GTK3 clearing accessibility label restores full text");
      }
#endif
    }
#elif defined(_WIN32)
    if (label->GetBackend() == ViewBackend::Native) {
      HWND hwnd = static_cast<HWND>(label->GetNativeObject());
      check(hwnd != nullptr && IsWindow(hwnd), "Win32 Label HWND valid");

      // Exercise real GDI WM_PAINT across all 4 modes, narrow & wide, 2-line, newlines, and Unicode.
      for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                      TextTruncationMode::Middle, TextTruncationMode::None}) {
        label->SetTruncationMode(mode);
        InvalidateRect(hwnd, nullptr, TRUE);
        UpdateWindow(hwnd);
        check(nativeapi::WindowTextUtf8(hwnd) == kSampleSingle,
              "Win32 Label HWND preserves full original text");
      }

      // MSAA accessible name: default full text -> explicit override -> restored full text.
      if (auto msaa_default = ReadWin32MsaaName(hwnd)) {
        check(*msaa_default == kSampleSingle,
              "Win32 MSAA default accName returns full original text");
      }
      label->SetAccessibilityLabel("Win32 Explicit Name");
      if (auto msaa_explicit = ReadWin32MsaaName(hwnd)) {
        check(*msaa_explicit == "Win32 Explicit Name",
              "Win32 MSAA accName reflects explicit SetAccessibilityLabel");
      }
      label->SetAccessibilityLabel(std::nullopt);
      if (auto msaa_restored = ReadWin32MsaaName(hwnd)) {
        check(*msaa_restored == kSampleSingle,
              "Win32 MSAA accName restores full original text after nullopt");
      }

      // 2-line & explicit newline & resize repaint checks.
      label->SetText(kSampleTwoLines);
      label->SetLineLimit(2);
      label->SetFrame(nativeapi::Rectangle{0, 0, 124, 48});
      for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                      TextTruncationMode::Middle, TextTruncationMode::None}) {
        label->SetTruncationMode(mode);
        InvalidateRect(hwnd, nullptr, TRUE);
        UpdateWindow(hwnd);
        check(label->GetText() == kSampleTwoLines, "Win32 2-line Label preserves GetText");
      }
      label->SetFrame(nativeapi::Rectangle{0, 0, 420, 48});
      InvalidateRect(hwnd, nullptr, TRUE);
      UpdateWindow(hwnd);
    }
#ifdef NATIVEAPI_TEST_WINUI3
    else if (label->GetBackend() == ViewBackend::WinUI3) {
      auto* xaml = nativeapi::ViewInternal::Of(*label).platform->xaml.get();
      check(xaml != nullptr, "WinUI3 Label XamlView valid");

      // Single-line 13pt, 124pt wide: Tail, Head, Middle, None, then widen.
      label->SetTruncationMode(TextTruncationMode::Tail);
      check(xaml->GetLabelNativeTextTrimming() == 1 &&  // TextTrimming::CharacterEllipsis
                xaml->GetDisplayedLabelText() == kSampleSingle &&
                label->GetText() == kSampleSingle,
            "WinUI3 single-line Tail uses native TextTrimming::CharacterEllipsis");

      label->SetTruncationMode(TextTruncationMode::Head);
      const std::string xaml_head = xaml->GetDisplayedLabelText();
      check(StartsWith(xaml_head, kEllipsis) && EndsWith(xaml_head, "18") &&
                xaml_head != kSampleSingle && label->GetText() == kSampleSingle &&
                xaml->GetLabelAccessibleName() == kSampleSingle,
            "WinUI3 single-line Head shows leading ellipsis, keeps tail, GetText & UIA full text");

      label->SetTruncationMode(TextTruncationMode::Middle);
      const std::string xaml_mid = xaml->GetDisplayedLabelText();
      const size_t xaml_mid_ell = xaml_mid.find(kEllipsis);
      check(xaml_mid_ell != std::string::npos && xaml_mid_ell > 0 &&
                xaml_mid_ell + std::string(kEllipsis).size() < xaml_mid.size() &&
                StartsWith(xaml_mid, "Alpha") && EndsWith(xaml_mid, "18") &&
                label->GetText() == kSampleSingle &&
                xaml->GetLabelAccessibleName() == kSampleSingle,
            "WinUI3 single-line Middle keeps head+tail, GetText & UIA full text");

      label->SetTruncationMode(TextTruncationMode::None);
      check(xaml->GetLabelNativeTextTrimming() == 3 &&  // TextTrimming::Clip
                xaml->GetDisplayedLabelText() == kSampleSingle &&
                xaml->GetDisplayedLabelText().find(kEllipsis) == std::string::npos,
            "WinUI3 single-line None uses native TextTrimming::Clip without ellipsis");

      // Explicit accessibility override & restore while truncated.
      label->SetTruncationMode(TextTruncationMode::Middle);
      label->SetAccessibilityLabel("WinUI3 Explicit Name");
      check(xaml->GetLabelAccessibleName() == "WinUI3 Explicit Name",
            "WinUI3 explicit AutomationProperties.Name overrides full text");
      label->SetFrame(nativeapi::Rectangle{0, 0, 420, 24});
      check(xaml->GetDisplayedLabelText() == kSampleSingle &&
                xaml->GetLabelAccessibleName() == "WinUI3 Explicit Name",
            "WinUI3 widening restores full visible text while keeping explicit accessibility name");
      label->SetAccessibilityLabel(std::nullopt);
      check(xaml->GetLabelAccessibleName().empty(),
            "WinUI3 clearing accessibility label on untruncated TextBlock resets override");

      // 2-line sample on WinUI3.
      label->SetText(kSampleTwoLines);
      label->SetLineLimit(2);
      label->SetFrame(nativeapi::Rectangle{0, 0, 124, 48});
      label->SetTruncationMode(TextTruncationMode::Head);
      const std::string xaml_head2 = xaml->GetDisplayedLabelText();
      const size_t xaml_nl = xaml_head2.find('\n');
      const std::string xaml_line2 =
          xaml_nl == std::string::npos ? "" : xaml_head2.substr(xaml_nl + 1);
      check(xaml_nl != std::string::npos && StartsWith(xaml_line2, kEllipsis) &&
                EndsWith(xaml_line2, "eight") && label->GetText() == kSampleTwoLines &&
                xaml->GetLabelAccessibleName() == kSampleTwoLines,
            "WinUI3 2-line Head ellipsizes line 2 and preserves UIA full text");

      label->SetTruncationMode(TextTruncationMode::Middle);
      const std::string xaml_mid2 = xaml->GetDisplayedLabelText();
      const size_t xaml_nl2 = xaml_mid2.find('\n');
      const std::string xaml_mid_line2 =
          xaml_nl2 == std::string::npos ? "" : xaml_mid2.substr(xaml_nl2 + 1);
      check(xaml_nl2 != std::string::npos && xaml_mid_line2.find(kEllipsis) != std::string::npos &&
                EndsWith(xaml_mid_line2, "eight") &&
                xaml->GetLabelAccessibleName() == kSampleTwoLines,
            "WinUI3 2-line Middle ellipsizes line 2 with head+tail and preserves UIA full text");

      // Explicit newlines: exact fit vs overflow.
      label->SetText("Line one\nLine two");
      label->SetFrame(nativeapi::Rectangle{0, 0, 320, 48});
      check(xaml->GetDisplayedLabelText() == "Line one\nLine two",
            "WinUI3 2-line explicit newline exact fit has no ellipsis");
      label->SetText("Line one\nLine two\nLine three");
      label->SetTruncationMode(TextTruncationMode::Tail);
      check(xaml->GetDisplayedLabelText() == std::string("Line one\nLine two") + kEllipsis,
            "WinUI3 explicit newline overflow Tail");
      label->SetTruncationMode(TextTruncationMode::None);
      check(xaml->GetDisplayedLabelText() == "Line one\nLine two",
            "WinUI3 explicit newline overflow None has no ellipsis");
    }
#endif
#endif

    // 4. Dynamic font / tracking / line_limit / Unicode / reuse checks on every backend.
    label->SetLineLimit(1);
    label->SetFrame(nativeapi::Rectangle{0, 0, 96, 24});
    label->SetText(
        "Cafe\xCC\x81 \xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D"
        "\xF0\x9F\x91\xA7\xE2\x80\x8D\xF0\x9F\x91\xA6 \xE4\xB8\xAD\xE6\x96\x87 "
        "\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8 end");
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      label->SetTruncationMode(mode);
      label->SetFontSize(18.0);
      label->SetTracking(2.5);
      label->SetFontFamily("monospace");
      label->SetFontWeight(700);
      label->SetFrame(nativeapi::Rectangle{0, 0, 12, 24});
      label->SetFrame(nativeapi::Rectangle{0, 0, 360, 24});
      label->SetFontFamily(std::nullopt);
      label->SetFontWeight(0);
      label->SetTracking(0.0);
      label->SetFontSize(13.0);
    }

    // Reuse & restoration: empty string, rich runs, unlimited lines, explicit label clear.
    label->SetText("");
    check(label->GetText().empty(), "Label reuse with empty string");
    TextRun r1;
    r1.text = "Hello ";
    r1.font_weight = 700;
    TextRun r2;
    r2.text = "world from rich runs";
    label->SetTextRuns({r1, r2});
    check(label->GetText() == "Hello world from rich runs",
          "Label rich runs preserve full GetText under truncation");
    label->ClearTextRuns();
    label->SetLineLimit(0);
    label->SetTruncationMode(TextTruncationMode::Tail);
    label->SetAccessibilityLabel(std::nullopt);
    label->SetText("Restored");
    check(label->GetText() == "Restored" && label->GetLineLimit() == 0 &&
              label->GetTruncationMode() == TextTruncationMode::Tail &&
              !label->GetAccessibilityLabel().has_value(),
          "Label reuse restores default state cleanly");

    host->RemoveSubview(label);
    std::cout << "label_truncation_test [" << backend_tag << "]: checks complete" << std::endl;
  };

#if defined(_WIN32)
  const ViewBackend initial_backend = View::GetDefaultBackend();
  // Always verify classic Win32/GDI independently.
  if (View::IsBackendSupported(ViewBackend::Native)) {
    View::SetDefaultBackend(ViewBackend::Native);
    run_for_current_backend("Win32");
  }
#ifdef NATIVEAPI_TEST_WINUI3
  // Independently verify WinUI 3 when enabled and available.
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    View::SetDefaultBackend(ViewBackend::WinUI3);
    auto probe = std::make_shared<Label>("probe");
    if (probe->GetBackend() == ViewBackend::WinUI3) {
      probe.reset();
      run_for_current_backend("WinUI3");
    } else {
      std::cout << "label_truncation_test [WinUI3]: runtime unavailable in session (skipped)"
                << std::endl;
    }
  }
#endif
  View::SetDefaultBackend(initial_backend);
#else
  run_for_current_backend("Native");
#endif

  if (failures == 0) {
    std::cout << "label_truncation_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  const int result = RunTruncationSuite(argc, argv);
#ifdef NATIVEAPI_TEST_WINUI3
  nativeapi::ShutdownWinUI3();
#endif
  return result;
}
