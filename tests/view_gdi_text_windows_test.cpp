// Regression tests for Issue #230: classic Win32/GDI text measurement and
// Label painting with negative, zero, and positive tracking, wrapping,
// explicit newlines, CRLF, empty lines, line limits, line spacing, and
// 100% / 150% / 200% DPI pixel rounding without last-line descender clipping.

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../src/application.h"
#include "../src/platform/windows/dpi_utils_windows.h"
#include "../src/platform/windows/gdi_text_layout_windows.h"
#include "../src/platform/windows/string_utils_windows.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::Color;
using nativeapi::GdiLengthToPixels;
using nativeapi::GdiPixelsToLogicalSize;
using nativeapi::GdiSignedDeltaToPixels;
using nativeapi::GdiTextLayoutOptions;
using nativeapi::GdiTextLayoutResult;
using nativeapi::GdiTextRunSpec;
using nativeapi::Label;
using nativeapi::LayoutGdiText;
using nativeapi::Size;
using nativeapi::StringToWString;
using nativeapi::TextMeasureOptions;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;

namespace {

struct DibSurface {
  HDC dc = nullptr;
  HBITMAP bmp = nullptr;
  HGDIOBJ old_bmp = nullptr;
  uint32_t* pixels = nullptr;
  int width = 0;
  int height = 0;

  bool Create(int w, int h) {
    Destroy();
    if (w <= 0 || h <= 0) {
      return false;
    }
    dc = CreateCompatibleDC(nullptr);
    if (!dc) {
      return false;
    }
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
      Destroy();
      return false;
    }
    old_bmp = SelectObject(dc, bmp);
    pixels = static_cast<uint32_t*>(bits);
    width = w;
    height = h;
    ClearWhite();
    return true;
  }

  void ClearWhite() {
    if (!pixels || width <= 0 || height <= 0) {
      return;
    }
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < count; ++i) {
      pixels[i] = 0x00FFFFFFu;
    }
  }

  void Destroy() {
    if (dc && old_bmp) {
      SelectObject(dc, old_bmp);
      old_bmp = nullptr;
    }
    if (bmp) {
      DeleteObject(bmp);
      bmp = nullptr;
    }
    if (dc) {
      DeleteDC(dc);
      dc = nullptr;
    }
    pixels = nullptr;
    width = 0;
    height = 0;
  }

  ~DibSurface() { Destroy(); }
};

struct InkBounds {
  int min_y = -1;
  int max_y = -1;
  int ink_pixels = 0;
};

InkBounds MeasureInk(const DibSurface& surface, int y_begin = 0, int y_end = -1) {
  InkBounds bounds;
  if (!surface.pixels || surface.width <= 0 || surface.height <= 0) {
    return bounds;
  }
  const int lo = (std::max)(0, y_begin);
  const int hi = y_end < 0 ? surface.height : (std::min)(surface.height, y_end);
  for (int y = lo; y < hi; ++y) {
    const uint32_t* row = surface.pixels + static_cast<size_t>(y) * static_cast<size_t>(surface.width);
    for (int x = 0; x < surface.width; ++x) {
      if ((row[x] & 0x00FFFFFFu) != 0x00FFFFFFu) {
        if (bounds.min_y < 0) {
          bounds.min_y = y;
        }
        bounds.max_y = y;
        ++bounds.ink_pixels;
      }
    }
  }
  return bounds;
}

LOGFONTW BuildTestSystemFont(double font_size_pt, double scale) {
  LOGFONTW lf = {};
  NONCLIENTMETRICSW ncm = {};
  ncm.cbSize = sizeof(ncm);
  if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
    lf = ncm.lfMessageFont;
  } else {
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(lf), &lf);
  }
  lf.lfHeight = -GdiLengthToPixels(font_size_pt, scale);
  lf.lfWeight = FW_NORMAL;
  lf.lfItalic = FALSE;
  return lf;
}

bool RenderLabelToDib(HWND hwnd, DibSurface* surface) {
  if (!hwnd || !IsWindow(hwnd) || !surface) {
    return false;
  }
  RECT rc = {};
  GetClientRect(hwnd, &rc);
  const int w = rc.right - rc.left;
  const int h = rc.bottom - rc.top;
  if (!surface->Create(w, h)) {
    return false;
  }
  SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(surface->dc),
               PRF_CLIENT | PRF_ERASEBKGND);
  GdiFlush();
  return true;
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const std::string& what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  nativeapi::EnsureProcessDpiAwareness();
  Application::GetInstance();

  const ViewBackend previous_backend = View::GetDefaultBackend();
  check(View::IsBackendSupported(ViewBackend::Native), "Classic Win32/GDI Native backend supported");
  check(View::SetDefaultBackend(ViewBackend::Native), "SetDefaultBackend(ViewBackend::Native)");
  check(View::GetDefaultBackend() == ViewBackend::Native,
        "Default backend is ViewBackend::Native");

  const double host_scale = []() {
    const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const double s = primary ? nativeapi::GetScaleFactorForMonitor(primary) : 0.0;
    return s > 0.0 ? s : 1.0;
  }();
  std::cout << "view_gdi_text_windows_test: backend=Native (Win32/GDI), host_scale=" << host_scale
            << std::endl;

  // -------------------------------------------------------------------------
  // 1. Issue #230 repro: "Hgx 18 text\nAlpha beta", 13pt, max_width=124pt,
  //    tracking = -0.5, 0.0, +2.0, unlimited lines.
  // -------------------------------------------------------------------------
  const std::string repro_text = "Hgx 18 text\nAlpha beta";
  const std::string repro_crlf = "Hgx 18 text\r\nAlpha beta";
  const std::string first_line_only = "Hgx 18 text";

  {
    auto window = std::make_shared<Window>();
    window->SetContentSize(Size{360.0, 260.0});
    auto root = window->GetContentView();
    check(root != nullptr && root->GetBackend() == ViewBackend::Native,
          "Window root view uses classic Win32/GDI Native backend");

    auto label = std::make_shared<Label>(repro_text);
    check(label->GetBackend() == ViewBackend::Native, "Label uses classic Win32/GDI Native backend");
    HWND label_hwnd = static_cast<HWND>(label->GetNativeObject());
    check(label_hwnd != nullptr && IsWindow(label_hwnd) != FALSE, "Label owns a Win32 HWND");
    label->SetFontSize(13.0);
    label->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
    label->SetTextColor(Color::FromRGBA(0, 0, 0, 255));
    if (root) {
      root->AddSubview(label);
    }

    for (double tracking : {-0.5, 0.0, 2.0}) {
      TextMeasureOptions opts;
      opts.font_size = 13.0;
      opts.max_width = 124.0;
      opts.tracking = tracking;

      const Size two_line = View::MeasureText(repro_text, opts);
      const Size two_line_crlf = View::MeasureText(repro_crlf, opts);
      const Size one_line = View::MeasureText(first_line_only, opts);

      const std::string tag = "tracking=" + std::to_string(tracking);
      check(two_line.width > 0.0 && two_line.width <= 124.0,
            "Repro width within max_width (" + tag + ")");
      check(two_line.height > one_line.height * 1.5,
            "Repro two-line height > 1.5x single-line height (" + tag + ")");
      check(std::fabs(two_line.width - two_line_crlf.width) < 1e-6 &&
                std::fabs(two_line.height - two_line_crlf.height) < 1e-6,
            "CRLF matches LF measurement (" + tag + ")");

      // Apply measured height to the real Win32/GDI Label at both max_width and
      // measured.width, then verify via WM_PRINTCLIENT DIB that both lines paint
      // and no pixels are clipped below the measured height.
      label->SetText(repro_text);
      label->SetTracking(tracking);
      label->SetLineLimit(0);
      label->SetLineSpacing(0.0);

      for (double frame_w : {124.0, two_line.width}) {
        const std::string wtag = tag + ", frame_w=" + std::to_string(frame_w);
        label->SetFrame(nativeapi::Rectangle{0.0, 0.0, frame_w, two_line.height});
        DibSurface measured_dib;
        check(RenderLabelToDib(label_hwnd, &measured_dib),
              "RenderLabelToDib at measured height (" + wtag + ")");

        label->SetFrame(nativeapi::Rectangle{0.0, 0.0, frame_w, two_line.height + 40.0});
        DibSurface tall_dib;
        check(RenderLabelToDib(label_hwnd, &tall_dib),
              "RenderLabelToDib at tall height (" + wtag + ")");

        const int mid_y = measured_dib.height / 2;
        const InkBounds top_band = MeasureInk(measured_dib, 0, mid_y);
        const InkBounds bottom_band = MeasureInk(measured_dib, mid_y, measured_dib.height);
        const InkBounds measured_all = MeasureInk(measured_dib);
        const InkBounds tall_all = MeasureInk(tall_dib);

        check(top_band.ink_pixels > 0, "Line 1 has visible ink pixels (" + wtag + ")");
        check(bottom_band.ink_pixels > 0, "Line 2 has visible ink pixels (" + wtag + ")");
        check(tall_all.max_y >= 0 && tall_all.max_y < measured_dib.height,
              "Tall render ink fits completely inside measured height (" + wtag + ")");
        check(measured_all.ink_pixels == tall_all.ink_pixels,
              "Measured height clips zero ink pixels compared to tall render (" + wtag + ")");
      }
    }

    // -----------------------------------------------------------------------
    // 2. Descender clipping check on last line ("Top line\ngjpqy descenders")
    //    with negative/zero/positive tracking and positive/negative/fractional
    //    line spacing.
    // -----------------------------------------------------------------------
    const std::string descender_text = "Top line\ngjpqy descenders";
    for (double tracking : {-0.5, 0.0, 2.0}) {
      for (double spacing : {0.0, 0.4, 4.0, -1.5}) {
        TextMeasureOptions opts;
        opts.font_size = 13.0;
        opts.max_width = 160.0;
        opts.tracking = tracking;
        opts.line_spacing = spacing;
        const Size measured = View::MeasureText(descender_text, opts);

        label->SetText(descender_text);
        label->SetTracking(tracking);
        label->SetLineSpacing(spacing);
        label->SetLineLimit(0);

        label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 160.0, measured.height});
        DibSurface measured_dib;
        check(RenderLabelToDib(label_hwnd, &measured_dib), "Descender DIB measured");

        label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 160.0, measured.height + 40.0});
        DibSurface tall_dib;
        check(RenderLabelToDib(label_hwnd, &tall_dib), "Descender DIB tall");

        const InkBounds m_ink = MeasureInk(measured_dib);
        const InkBounds t_ink = MeasureInk(tall_dib);
        const std::string dtag =
            "descenders tracking=" + std::to_string(tracking) + ", spacing=" + std::to_string(spacing);
        check(m_ink.ink_pixels > 0 && t_ink.max_y >= 0 && t_ink.max_y < measured_dib.height,
              "Last-line descenders not clipped (" + dtag + ")");
        check(m_ink.ink_pixels == t_ink.ink_pixels,
              "Descender ink count matches tall render (" + dtag + ")");
      }
    }

    // -----------------------------------------------------------------------
    // 3. Tracking width monotonicity (unconstrained), auto-wrapping, long word
    //    & CJK wrapping, explicit empty lines, line_limit, line_spacing.
    // -----------------------------------------------------------------------
    {
      TextMeasureOptions u_neg;
      u_neg.font_size = 13.0;
      u_neg.tracking = -0.5;
      TextMeasureOptions u_zero = u_neg;
      u_zero.tracking = 0.0;
      TextMeasureOptions u_pos = u_neg;
      u_pos.tracking = 2.0;

      const Size s_neg = View::MeasureText(repro_text, u_neg);
      const Size s_zero = View::MeasureText(repro_text, u_zero);
      const Size s_pos = View::MeasureText(repro_text, u_pos);
      check(s_neg.width < s_zero.width && s_zero.width < s_pos.width,
            "Unconstrained width increases with tracking (-0.5 < 0 < +2.0)");

      // Auto-wrapping across narrower widths under negative, zero, and positive tracking.
      const std::string paragraph =
          "Alpha beta gamma delta epsilon zeta eta theta iota kappa lambda";
      for (double tracking : {-0.5, 0.0, 2.0}) {
        TextMeasureOptions w240;
        w240.font_size = 13.0;
        w240.max_width = 240.0;
        w240.tracking = tracking;
        TextMeasureOptions w120 = w240;
        w120.max_width = 120.0;
        TextMeasureOptions w72 = w240;
        w72.max_width = 72.0;

        const Size m240 = View::MeasureText(paragraph, w240);
        const Size m120 = View::MeasureText(paragraph, w120);
        const Size m72 = View::MeasureText(paragraph, w72);
        const std::string ptag = "tracking=" + std::to_string(tracking);
        check(m240.width <= 240.0 && m120.width <= 120.0 && m72.width <= 72.0,
              "Auto-wrap widths stay within max_width (" + ptag + ")");
        check(m72.height > m120.height && m120.height > m240.height,
              "Auto-wrap height grows as max_width shrinks (" + ptag + ")");
      }

      // Long word without spaces + CJK text with non-zero tracking must still wrap.
      const std::string long_word = "SupercalifragilisticexpialidociousLongIdentifierToken";
      const std::string cjk_text =
          "你好世界这是一段用于验证经典Win32GDI非零字距自动换行与末行不裁切的测试文本。";
      for (double tracking : {-0.5, 0.0, 2.0}) {
        TextMeasureOptions single_opts;
        single_opts.font_size = 13.0;
        single_opts.tracking = tracking;
        TextMeasureOptions wrap_opts = single_opts;
        wrap_opts.max_width = 80.0;

        const Size lw_single = View::MeasureText(long_word, single_opts);
        const Size lw_wrap = View::MeasureText(long_word, wrap_opts);
        const Size cjk_single = View::MeasureText(cjk_text, single_opts);
        const Size cjk_wrap = View::MeasureText(cjk_text, wrap_opts);
        const std::string wtag = "tracking=" + std::to_string(tracking);
        check(lw_wrap.width <= 80.0 && lw_wrap.height > lw_single.height,
              "Long unbroken word wraps under " + wtag);
        check(cjk_wrap.width <= 80.0 && cjk_wrap.height > cjk_single.height,
              "CJK text wraps under " + wtag);
      }

      // Explicit empty lines and CRLF empty lines.
      for (double tracking : {-0.5, 0.0, 2.0}) {
        TextMeasureOptions opts;
        opts.font_size = 13.0;
        opts.max_width = 160.0;
        opts.tracking = tracking;
        const Size two_l = View::MeasureText("Line 1\nLine 3", opts);
        const Size three_lf = View::MeasureText("Line 1\n\nLine 3", opts);
        const Size three_crlf = View::MeasureText("Line 1\r\n\r\nLine 3", opts);
        const std::string etag = "tracking=" + std::to_string(tracking);
        check(three_lf.height > two_l.height,
              "Explicit empty line increases height (" + etag + ")");
        check(std::fabs(three_lf.height - three_crlf.height) < 1e-6 &&
                  std::fabs(three_lf.width - three_crlf.width) < 1e-6,
              "CRLF empty line matches LF empty line (" + etag + ")");
      }

      // Line limit (1 < 2 < unlimited) + line spacing interaction.
      const std::string three_lines = "First line\nSecond line\nThird gjpqy line";
      for (double tracking : {-0.5, 0.0, 2.0}) {
        TextMeasureOptions lim1;
        lim1.font_size = 13.0;
        lim1.max_width = 160.0;
        lim1.tracking = tracking;
        lim1.line_limit = 1;
        TextMeasureOptions lim2 = lim1;
        lim2.line_limit = 2;
        TextMeasureOptions lim0 = lim1;
        lim0.line_limit = 0;

        const Size h1 = View::MeasureText(three_lines, lim1);
        const Size h2 = View::MeasureText(three_lines, lim2);
        const Size h0 = View::MeasureText(three_lines, lim0);
        const std::string ltag = "tracking=" + std::to_string(tracking);
        check(h1.height > 0.0 && h1.height < h2.height && h2.height < h0.height,
              "line_limit 1 < 2 < unlimited (" + ltag + ")");

        // Line spacing does not affect single-line height, but scales multi-line height.
        TextMeasureOptions lim1_spaced = lim1;
        lim1_spaced.line_spacing = 6.0;
        TextMeasureOptions lim0_neg = lim0;
        lim0_neg.line_spacing = -2.0;
        TextMeasureOptions lim0_pos = lim0;
        lim0_pos.line_spacing = 6.0;
        const Size h1_sp = View::MeasureText(three_lines, lim1_spaced);
        const Size h0_neg = View::MeasureText(three_lines, lim0_neg);
        const Size h0_pos = View::MeasureText(three_lines, lim0_pos);
        check(std::fabs(h1_sp.height - h1.height) < 1e-6,
              "line_spacing does not change 1-line height (" + ltag + ")");
        check(h0_neg.height < h0.height && h0.height < h0_pos.height,
              "line_spacing (-2 < 0 < +6) adjusts multi-line height (" + ltag + ")");
      }

      // Single-line limit with explicit newline and non-zero tracking renders 1 line (not 2).
      {
        TextMeasureOptions lim1_opts;
        lim1_opts.font_size = 13.0;
        lim1_opts.max_width = 160.0;
        lim1_opts.tracking = 2.0;
        lim1_opts.line_limit = 1;
        const Size lim1_sz = View::MeasureText(repro_text, lim1_opts);

        label->SetText(repro_text);
        label->SetTracking(2.0);
        label->SetLineSpacing(0.0);
        label->SetLineLimit(1);
        label->SetFrame(nativeapi::Rectangle{0.0, 0.0, 160.0, lim1_sz.height + 40.0});
        DibSurface dib;
        check(RenderLabelToDib(label_hwnd, &dib), "line_limit=1 tracked DIB render");
        const double label_scale = nativeapi::GetScaleFactorForWindow(label_hwnd);
        const int one_line_px =
            GdiLengthToPixels(lim1_sz.height, label_scale > 0.0 ? label_scale : host_scale);
        const InkBounds ink = MeasureInk(dib);
        check(ink.ink_pixels > 0 && ink.max_y < one_line_px,
              "line_limit=1 with tracking and newline paints only line 1");
      }

      // Fixed line height support status on classic Win32/GDI:
      // stored-only on Label (native GDI line height used for both measurement and paint).
      {
        label->SetText(repro_text);
        label->SetTracking(-0.5);
        label->SetLineSpacing(0.0);
        label->SetLineLimit(0);
        label->SetLineHeight(0.0);
        const Size intrinsic_auto = label->GetIntrinsicSize();
        label->SetLineHeight(28.0);
        check(label->GetLineHeight() == 28.0, "Label::SetLineHeight stores value on Win32/GDI");
        const Size intrinsic_fixed = label->GetIntrinsicSize();
        check(std::fabs(intrinsic_fixed.height - intrinsic_auto.height) < 1e-6,
              "Classic Win32/GDI keeps native line height (SetLineHeight is stored-only)");
        label->SetLineHeight(0.0);

        // Intrinsic size reflects tracking and line spacing on classic Win32/GDI.
        label->SetTracking(0.0);
        const Size intr_t0 = label->GetIntrinsicSize();
        label->SetTracking(2.0);
        const Size intr_t2 = label->GetIntrinsicSize();
        label->SetLineSpacing(6.0);
        const Size intr_sp6 = label->GetIntrinsicSize();
        check(intr_t2.width > intr_t0.width, "Label::GetIntrinsicSize reflects positive tracking");
        check(intr_sp6.height > intr_t2.height, "Label::GetIntrinsicSize reflects line spacing");
      }
    }

    if (root) {
      root->RemoveSubview(label);
    }
    window->Close();
  }

  // -------------------------------------------------------------------------
  // 4. Multi-scale (100%, 150%, 200%) real-GDI layout, pixel rounding, and
  //    offscreen DIB verification for both non-zero and zero tracking paths.
  // -------------------------------------------------------------------------
  for (double scale : {1.0, 1.5, 2.0}) {
    const std::string stag = "scale=" + std::to_string(static_cast<int>(scale * 100)) + "%";
    HDC mem_dc = CreateCompatibleDC(nullptr);
    check(mem_dc != nullptr, "CreateCompatibleDC for " + stag);
    if (!mem_dc) {
      continue;
    }
    const LOGFONTW lf = BuildTestSystemFont(13.0, scale);
    HFONT hfont = CreateFontIndirectW(&lf);
    check(hfont != nullptr, "CreateFontIndirectW for " + stag);
    if (!hfont) {
      DeleteDC(mem_dc);
      continue;
    }
    HGDIOBJ old_font = SelectObject(mem_dc, hfont);
    TEXTMETRICW tm = {};
    check(GetTextMetricsW(mem_dc, &tm) != FALSE, "GetTextMetricsW for " + stag);
    const int line_h_px = (std::max)(1, static_cast<int>(tm.tmHeight + tm.tmExternalLeading));

    struct ScaleCase {
      const char* name;
      std::string text;
      double max_width;
      double tracking;
      double line_spacing;
      int line_limit;
      size_t min_lines;
    };
    const std::vector<ScaleCase> cases = {
        {"repro_neg0_5", "Hgx 18 text\nAlpha beta", 124.0, -0.5, 0.0, 0, 2},
        {"repro_zero", "Hgx 18 text\nAlpha beta", 124.0, 0.0, 0.0, 0, 2},
        {"repro_pos2", "Hgx 18 text\nAlpha beta", 124.0, 2.0, 0.0, 0, 2},
        {"descenders_neg0_5", "Hgx 18 text\ngjpqy descenders", 140.0, -0.5, 0.0, 0, 2},
        {"descenders_zero", "Hgx 18 text\ngjpqy descenders", 140.0, 0.0, 0.0, 0, 2},
        {"descenders_pos2", "Hgx 18 text\ngjpqy descenders", 140.0, 2.0, 0.0, 0, 2},
        {"fractional_spacing", "Line 1\nLine 2\nLine 3\nLine 4\ngjpqy 5", 140.0, -0.5, 0.4, 0, 5},
        {"negative_spacing", "Line 1\nLine 2\ngjpqy 3", 140.0, -0.5, -1.5, 0, 3},
        {"narrow_wrap_neg", "Alpha beta gamma delta gjpqy", 72.0, -0.5, 0.0, 0, 2},
        {"narrow_wrap_pos", "Alpha beta gamma delta gjpqy", 72.0, 2.0, 0.0, 0, 3},
        {"empty_line_crlf", "First\r\n\r\ngjpqy", 140.0, -0.5, 0.0, 0, 3},
        {"limited_2", "Line 1\ngjpqy 2\nLine 3", 140.0, -0.5, 3.0, 2, 2},
    };

    for (const auto& tc : cases) {
      const std::string ctag = stag + " " + tc.name;
      const std::wstring wide = StringToWString(tc.text);
      const bool use_custom =
          tc.tracking != 0.0 || tc.line_spacing != 0.0 || tc.line_limit > 0;

      int measured_w_px = 0;
      int measured_h_px = 0;
      GdiTextLayoutResult layout;
      if (use_custom) {
        const int extra_px = GdiSignedDeltaToPixels(tc.tracking, scale);
        SetTextCharacterExtra(mem_dc, extra_px);
        std::vector<GdiTextRunSpec> specs(1);
        specs[0].text = wide;
        specs[0].ascent_px = tm.tmAscent;
        specs[0].descent_px = tm.tmDescent;
        specs[0].line_height_px = line_h_px;
        specs[0].extra_px = extra_px;

        GdiTextLayoutOptions opts;
        opts.max_width_px =
            tc.max_width > 0.0 ? (std::max)(1, GdiLengthToPixels(tc.max_width, scale)) : 0;
        opts.line_limit = tc.line_limit;
        opts.line_spacing_px = GdiSignedDeltaToPixels(tc.line_spacing, scale);
        opts.append_ellipsis = false;

        layout = LayoutGdiText(specs, opts, [&](size_t, const std::wstring& piece) -> int {
          SIZE sz = {0, 0};
          GetTextExtentPoint32W(mem_dc, piece.c_str(), static_cast<int>(piece.size()), &sz);
          return static_cast<int>(sz.cx);
        });
        SetTextCharacterExtra(mem_dc, 0);
        measured_w_px = layout.width_px;
        measured_h_px = layout.height_px;
        check(layout.lines.size() >= tc.min_lines,
              "Line count >= expected (" + ctag + ")");
      } else {
        RECT rc = {0, 0, 0, 0};
        UINT flags = DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS;
        if (tc.max_width > 0.0) {
          rc.right = (std::max)(1, GdiLengthToPixels(tc.max_width, scale));
          flags |= DT_WORDBREAK | DT_EDITCONTROL;
        }
        DrawTextW(mem_dc, wide.c_str(), static_cast<int>(wide.size()), &rc, flags);
        measured_w_px = (std::max)(0, static_cast<int>(rc.right - rc.left));
        measured_h_px = (std::max)(0, static_cast<int>(rc.bottom - rc.top));
        check(measured_h_px >= static_cast<int>(tc.min_lines) * tm.tmHeight,
              "DrawTextW multi-line height >= expected (" + ctag + ")");
      }

      const Size logical = GdiPixelsToLogicalSize(measured_w_px, measured_h_px, tc.max_width, scale);
      const int frame_w_px = GdiLengthToPixels(logical.width, scale);
      const int frame_h_px = GdiLengthToPixels(logical.height, scale);
      check(frame_h_px >= measured_h_px + 1,
            "Round-tripped frame height covers full layout + cushion (" + ctag + ")");

      // Verify painting into a tall DIB fits strictly within frame_h_px.
      const int paint_w_px =
          tc.max_width > 0.0 ? GdiLengthToPixels(tc.max_width, scale) : frame_w_px;
      DibSurface dib;
      check(dib.Create(paint_w_px, frame_h_px + 40), "Create DIB (" + ctag + ")");
      if (dib.dc) {
        HGDIOBJ prev_dib_font = SelectObject(dib.dc, hfont);
        SetBkMode(dib.dc, TRANSPARENT);
        SetTextColor(dib.dc, RGB(0, 0, 0));
        RECT tall_rc = {0, 0, paint_w_px, frame_h_px + 40};
        if (use_custom) {
          const int extra_px = GdiSignedDeltaToPixels(tc.tracking, scale);
          SetTextCharacterExtra(dib.dc, extra_px);
          // Re-run layout at frame_w_px to verify SetFrame(measured.width) keeps
          // the exact same line count without introducing an unexpected extra wrap.
          std::vector<GdiTextRunSpec> specs(1);
          specs[0].text = wide;
          specs[0].ascent_px = tm.tmAscent;
          specs[0].descent_px = tm.tmDescent;
          specs[0].line_height_px = line_h_px;
          specs[0].extra_px = extra_px;
          GdiTextLayoutOptions re_opts;
          re_opts.max_width_px = frame_w_px;
          re_opts.line_limit = tc.line_limit;
          re_opts.line_spacing_px = GdiSignedDeltaToPixels(tc.line_spacing, scale);
          re_opts.append_ellipsis = true;
          const GdiTextLayoutResult painted =
              LayoutGdiText(specs, re_opts, [&](size_t, const std::wstring& piece) -> int {
                SIZE sz = {0, 0};
                GetTextExtentPoint32W(dib.dc, piece.c_str(), static_cast<int>(piece.size()), &sz);
                return static_cast<int>(sz.cx);
              });
          check(painted.lines.size() == layout.lines.size(),
                "Paint line count matches measured line count at frame_w_px (" + ctag + ")");
          for (const auto& line : painted.lines) {
            int x = 0;
            for (const auto& sp : line.spans) {
              ExtTextOutW(dib.dc, x, line.y_px, ETO_CLIPPED, &tall_rc, sp.text.c_str(),
                          static_cast<UINT>(sp.text.size()), nullptr);
              x += sp.width_px;
            }
          }
          SetTextCharacterExtra(dib.dc, 0);
        } else {
          UINT flags = DT_LEFT | DT_NOPREFIX | DT_EXPANDTABS;
          if (tc.max_width > 0.0) {
            flags |= DT_WORDBREAK | DT_EDITCONTROL;
          }
          DrawTextW(dib.dc, wide.c_str(), static_cast<int>(wide.size()), &tall_rc, flags);
        }
        SelectObject(dib.dc, prev_dib_font);
        GdiFlush();

        const InkBounds all_ink = MeasureInk(dib);
        check(all_ink.ink_pixels > 0, "Painted DIB has ink (" + ctag + ")");
        check(all_ink.max_y >= 0 && all_ink.max_y < frame_h_px,
              "No ink or descenders extend past frame_h_px (" + ctag + ")");
        if (tc.min_lines >= 2) {
          const int line2_top =
              use_custom
                  ? (std::max)(1, line_h_px + GdiSignedDeltaToPixels(tc.line_spacing, scale))
                  : tm.tmHeight;
          const InkBounds line2_ink = MeasureInk(dib, line2_top, frame_h_px);
          check(line2_ink.ink_pixels > 0,
                "Second/later lines visibly painted (" + ctag + ")");
        }
      }
    }

    SelectObject(mem_dc, old_font);
    DeleteObject(hfont);
    DeleteDC(mem_dc);
  }

  View::SetDefaultBackend(previous_backend);

  if (failures == 0) {
    std::cout << "view_gdi_text_windows_test: all passed" << std::endl;
    return 0;
  }
  std::cerr << "view_gdi_text_windows_test: " << failures << " failure(s)" << std::endl;
  return 1;
}
