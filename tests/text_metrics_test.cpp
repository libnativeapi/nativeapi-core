#include "../src/view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#define NATIVEAPI_TEST_MACOS_PIXELS 1
#endif
#elif defined(__linux__) && !defined(__ANDROID__)
#include <cairo.h>
#include <pango/pangocairo.h>
#define NATIVEAPI_TEST_LINUX_PIXELS 1
#elif defined(_WIN32)
#include <windows.h>
#include <dwrite_1.h>
#include "../src/platform/windows/dpi_utils_windows.h"
#define NATIVEAPI_TEST_WINDOWS_PIXELS 1
#endif

using nativeapi::EdgeInsets;
using nativeapi::FontMetrics;
using nativeapi::FontMetricsOptions;
using nativeapi::Rectangle;
using nativeapi::Size;
using nativeapi::TextInkMetricsSource;
using nativeapi::TextMeasureOptions;
using nativeapi::TextMetrics;
using nativeapi::View;
using nativeapi::ViewBackend;

namespace {

struct PixelScanResult {
  bool valid = false;
  bool has_ink = false;
  nativeapi::Rectangle ink_bounds = {0.0, 0.0, 0.0, 0.0};
};

bool Near(double a, double b, double eps = 1e-5) {
  return std::fabs(a - b) <= eps;
}

bool ZeroRect(const nativeapi::Rectangle& r) {
  return r.x == 0.0 && r.y == 0.0 && r.width == 0.0 && r.height == 0.0;
}

bool ZeroInsets(const EdgeInsets& e) {
  return e.top == 0.0 && e.right == 0.0 && e.bottom == 0.0 && e.left == 0.0;
}

#if defined(NATIVEAPI_TEST_MACOS_PIXELS)

NSFontWeight TestMacWeight(int weight) {
  if (weight <= 150) return NSFontWeightUltraLight;
  if (weight <= 250) return NSFontWeightThin;
  if (weight <= 350) return NSFontWeightLight;
  if (weight <= 450) return NSFontWeightRegular;
  if (weight <= 550) return NSFontWeightMedium;
  if (weight <= 650) return NSFontWeightSemibold;
  if (weight <= 750) return NSFontWeightBold;
  if (weight <= 850) return NSFontWeightHeavy;
  return NSFontWeightBlack;
}

NSFont* TestResolveMacFont(const TextMeasureOptions& opts) {
  const CGFloat size = opts.font_size > 0.0 ? static_cast<CGFloat>(opts.font_size)
                                            : [NSFont systemFontSize];
  const NSFontWeight w = TestMacWeight(opts.font_weight > 0 ? opts.font_weight : 400);
  NSFont* font = nil;
  if (opts.font_family.empty() || opts.font_family == "system-ui" ||
      opts.font_family == "sans-serif") {
    font = [NSFont systemFontOfSize:size weight:w];
  } else if (opts.font_family == "monospace" || opts.font_family == "ui-monospace") {
    font = [NSFont monospacedSystemFontOfSize:size weight:w];
  } else {
    NSString* name = [NSString stringWithUTF8String:opts.font_family.c_str()];
    if (name) {
      NSFontDescriptor* desc = [NSFontDescriptor fontDescriptorWithFontAttributes:@{
        NSFontFamilyAttribute : name,
        NSFontTraitsAttribute : @{NSFontWeightTrait : @(w)},
      }];
      font = [NSFont fontWithDescriptor:desc size:size];
    }
  }
  if (!font) {
    font = [NSFont systemFontOfSize:size weight:w];
  }
  if (opts.italic && font) {
    NSFont* it = [[NSFontManager sharedFontManager] convertFont:font toHaveTrait:NSItalicFontMask];
    if (it && (it.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) != 0) {
      font = it;
    } else {
      NSFontDescriptor* d = [font.fontDescriptor
          fontDescriptorWithSymbolicTraits:(font.fontDescriptor.symbolicTraits |
                                            NSFontDescriptorTraitItalic)];
      NSFont* df = d ? [NSFont fontWithDescriptor:d size:size] : nil;
      if (df) font = df;
    }
  }
  return font;
}

PixelScanResult MeasureRenderedPixelsMacOS(const std::string& text,
                                           const TextMeasureOptions& opts,
                                           double scale) {
  @autoreleasepool {
    PixelScanResult out{};
    NSString* ns_text = [NSString stringWithUTF8String:text.c_str()];
    if (!ns_text) return out;
    NSFont* font = TestResolveMacFont(opts);

    NSMutableParagraphStyle* ps = [[NSMutableParagraphStyle alloc] init];
    const NSLineBreakMode bm =
        opts.max_width > 0.0 ? NSLineBreakByWordWrapping : NSLineBreakByClipping;
    ps.lineBreakMode = bm;
    ps.lineSpacing = static_cast<CGFloat>(opts.line_spacing);

    NSMutableDictionary* attrs = [NSMutableDictionary dictionaryWithCapacity:5];
    if (font) attrs[NSFontAttributeName] = font;
    attrs[NSParagraphStyleAttributeName] = ps;
    attrs[NSForegroundColorAttributeName] = [NSColor blackColor];
    if (opts.tracking != 0.0) attrs[NSKernAttributeName] = @(opts.tracking);
    if (opts.italic && font &&
        (font.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic) == 0) {
      attrs[NSObliquenessAttributeName] = @(0.2);
    }

    NSTextStorage* st = [[NSTextStorage alloc] initWithString:ns_text attributes:attrs];
    NSLayoutManager* lm = [[NSLayoutManager alloc] init];
    const CGFloat cw = opts.max_width > 0.0 ? static_cast<CGFloat>(opts.max_width) : CGFLOAT_MAX;
    NSTextContainer* tc = [[NSTextContainer alloc] initWithContainerSize:NSMakeSize(cw, CGFLOAT_MAX)];
    tc.lineFragmentPadding = 0.0;
    tc.maximumNumberOfLines = opts.line_limit > 0 ? static_cast<NSUInteger>(opts.line_limit) : 0;
    tc.lineBreakMode = bm;
    [lm addTextContainer:tc];
    [st addLayoutManager:lm];
    [lm ensureLayoutForTextContainer:tc];

    const NSRect used = [lm usedRectForTextContainer:tc];
    const double pad = 40.0;
    const int canvas_w_pt = std::max(1, static_cast<int>(std::ceil(used.size.width + pad * 2.0)));
    const int canvas_h_pt = std::max(1, static_cast<int>(std::ceil(used.size.height + pad * 2.0)));
    const int bmp_w = std::max(1, static_cast<int>(std::ceil(canvas_w_pt * scale)));
    const int bmp_h = std::max(1, static_cast<int>(std::ceil(canvas_h_pt * scale)));

    std::vector<uint8_t> pixels(static_cast<size_t>(bmp_w) * static_cast<size_t>(bmp_h) * 4, 255);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(
        pixels.data(), static_cast<size_t>(bmp_w), static_cast<size_t>(bmp_h), 8,
        static_cast<size_t>(bmp_w) * 4, cs,
        static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);

    if (ctx) {
      CGContextSetRGBFillColor(ctx, 1.0, 1.0, 1.0, 1.0);
      CGContextFillRect(ctx, CGRectMake(0, 0, bmp_w, bmp_h));
      CGContextScaleCTM(ctx, scale, scale);
      CGContextTranslateCTM(ctx, 0.0, static_cast<CGFloat>(canvas_h_pt));
      CGContextScaleCTM(ctx, 1.0, -1.0);

      NSGraphicsContext* prev = [NSGraphicsContext currentContext];
      NSGraphicsContext* gc = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
      [NSGraphicsContext setCurrentContext:gc];
      const NSRange laid = [lm glyphRangeForTextContainer:tc];
      if (laid.length > 0) {
        [lm drawGlyphsForGlyphRange:laid
                            atPoint:NSMakePoint(pad - used.origin.x, pad - used.origin.y)];
      }
      [NSGraphicsContext setCurrentContext:prev];
      CGContextFlush(ctx);
      CGContextRelease(ctx);

      int min_x = bmp_w;
      int min_y = bmp_h;
      int max_x = -1;
      int max_y = -1;
      for (int y = 0; y < bmp_h; ++y) {
        const uint8_t* row = pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(bmp_w) * 4;
        for (int x = 0; x < bmp_w; ++x) {
          const uint8_t r = row[x * 4 + 0];
          const uint8_t g = row[x * 4 + 1];
          const uint8_t b = row[x * 4 + 2];
          if (255 - r > 2 || 255 - g > 2 || 255 - b > 2) {
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
          }
        }
      }
      out.valid = true;
      if (max_x >= min_x && max_y >= min_y) {
        out.has_ink = true;
        out.ink_bounds = nativeapi::Rectangle{
            static_cast<double>(min_x) / scale - pad,
            static_cast<double>(min_y) / scale - pad,
            static_cast<double>(max_x - min_x + 1) / scale,
            static_cast<double>(max_y - min_y + 1) / scale,
        };
      }
    }

#if !__has_feature(objc_arc)
    [tc release];
    [lm release];
    [st release];
    [ps release];
#endif
    return out;
  }
}

#elif defined(NATIVEAPI_TEST_LINUX_PIXELS)

PixelScanResult MeasureRenderedPixelsLinux(const std::string& text,
                                           const TextMeasureOptions& opts,
                                           double scale) {
  PixelScanResult out{};
  const TextMetrics ref = View::MeasureTextMetrics(text, opts);
  if (!ref.valid) return out;

  const double pad = 40.0;
  const int canvas_w_pt =
      std::max(1, static_cast<int>(std::ceil(ref.layout_bounds.width + pad * 2.0)));
  const int canvas_h_pt =
      std::max(1, static_cast<int>(std::ceil(ref.layout_bounds.height + pad * 2.0)));
  const int bmp_w = std::max(1, static_cast<int>(std::ceil(canvas_w_pt * scale)));
  const int bmp_h = std::max(1, static_cast<int>(std::ceil(canvas_h_pt * scale)));

  cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bmp_w, bmp_h);
  if (!surface || cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS) {
    if (surface) cairo_surface_destroy(surface);
    return out;
  }
  cairo_t* cr = cairo_create(surface);
  cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
  cairo_paint(cr);
  cairo_scale(cr, scale, scale);

  PangoLayout* layout = pango_cairo_create_layout(cr);
  pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
  PangoFontDescription* desc = pango_font_description_new();
  const std::string fam =
      (opts.font_family.empty() || opts.font_family == "system-ui") ? "Sans" : opts.font_family;
  pango_font_description_set_family(desc, fam.c_str());
  const double sz = opts.font_size > 0.0 ? opts.font_size : 13.0;
  pango_font_description_set_absolute_size(desc, static_cast<gint>(std::lround(sz * PANGO_SCALE)));
  pango_font_description_set_weight(
      desc, static_cast<PangoWeight>(opts.font_weight > 0 ? opts.font_weight : 400));
  pango_font_description_set_style(desc, opts.italic ? PANGO_STYLE_ITALIC : PANGO_STYLE_NORMAL);
  pango_layout_set_font_description(layout, desc);
  if (opts.max_width > 0.0) {
    pango_layout_set_width(layout, static_cast<int>(std::lround(opts.max_width * PANGO_SCALE)));
  }
  if (opts.line_spacing != 0.0) {
    pango_layout_set_spacing(layout,
                             static_cast<int>(std::lround(opts.line_spacing * PANGO_SCALE)));
  }
  if (opts.tracking != 0.0) {
    PangoAttrList* attrs = pango_attr_list_new();
    pango_attr_list_insert(
        attrs, pango_attr_letter_spacing_new(static_cast<int>(std::lround(opts.tracking * PANGO_SCALE))));
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);
  }
  pango_layout_set_text(layout, text.c_str(), static_cast<int>(text.size()));

  cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
  const int total_lines = pango_layout_get_line_count(layout);
  const int max_lines =
      opts.line_limit > 0 ? std::min(total_lines, opts.line_limit) : total_lines;
  PangoLayoutIter* iter = pango_layout_get_iter(layout);
  int count = 0;
  if (iter && max_lines > 0) {
    do {
      PangoRectangle line_logical = {};
      pango_layout_iter_get_line_extents(iter, nullptr, &line_logical);
      const int bl = pango_layout_iter_get_baseline(iter);
      cairo_move_to(cr, pad + static_cast<double>(line_logical.x) / PANGO_SCALE,
                    pad + static_cast<double>(bl) / PANGO_SCALE);
      pango_cairo_show_layout_line(cr, pango_layout_iter_get_line_readonly(iter));
      ++count;
    } while (count < max_lines && pango_layout_iter_next_line(iter));
  }
  if (iter) pango_layout_iter_free(iter);

  cairo_surface_flush(surface);
  const uint8_t* data = cairo_image_surface_get_data(surface);
  const int stride = cairo_image_surface_get_stride(surface);

  int min_x = bmp_w;
  int min_y = bmp_h;
  int max_x = -1;
  int max_y = -1;
  for (int y = 0; y < bmp_h; ++y) {
    const auto* row = reinterpret_cast<const uint32_t*>(data + y * stride);
    for (int x = 0; x < bmp_w; ++x) {
      const uint32_t px = row[x];
      const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
      const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
      const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
      if (255 - r > 2 || 255 - g > 2 || 255 - b > 2) {
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
      }
    }
  }

  out.valid = true;
  if (max_x >= min_x && max_y >= min_y) {
    out.has_ink = true;
    out.ink_bounds = nativeapi::Rectangle{
        static_cast<double>(min_x) / scale - pad,
        static_cast<double>(min_y) / scale - pad,
        static_cast<double>(max_x - min_x + 1) / scale,
        static_cast<double>(max_y - min_y + 1) / scale,
    };
  }

  pango_font_description_free(desc);
  g_object_unref(layout);
  cairo_destroy(cr);
  cairo_surface_destroy(surface);
  return out;
}

#elif defined(NATIVEAPI_TEST_WINDOWS_PIXELS)

std::wstring TestUtf8ToWide(const std::string& utf8) {
  if (utf8.empty()) return {};
  const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                         nullptr, 0);
  if (needed <= 0) return {};
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
  return out;
}

PixelScanResult MeasureRenderedPixelsWin32Gdi(const std::string& text,
                                              const TextMeasureOptions& opts) {
  PixelScanResult out{};
  const std::wstring wide = TestUtf8ToWide(text);
  const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
  const double monitor_scale = primary ? nativeapi::GetScaleFactorForMonitor(primary) : 1.0;
  const double scale = monitor_scale > 0.0 ? monitor_scale : 1.0;

  const double sz = opts.font_size > 0.0 ? opts.font_size : 12.0;
  const std::wstring face =
      opts.font_family.empty() ? L"Segoe UI" : TestUtf8ToWide(opts.font_family);
  const int height_px = -static_cast<int>(std::lround(sz * scale));
  HFONT hfont = CreateFontW(height_px, 0, 0, 0, opts.font_weight > 0 ? opts.font_weight : 400,
                            opts.italic ? TRUE : FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, face.c_str());
  if (!hfont) return out;

  HDC dc = CreateCompatibleDC(nullptr);
  if (!dc) {
    DeleteObject(hfont);
    return out;
  }
  HGDIOBJ prev_font = SelectObject(dc, hfont);
  RECT calc_rc = {0, 0, opts.max_width > 0.0 ? static_cast<LONG>(std::ceil(opts.max_width * scale)) : 0, 0};
  UINT calc_flags = DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS;
  if (opts.max_width > 0.0) calc_flags |= DT_WORDBREAK | DT_EDITCONTROL;
  if (!wide.empty()) {
    DrawTextW(dc, wide.c_str(), static_cast<int>(wide.size()), &calc_rc, calc_flags);
  }
  const int pad_px = static_cast<int>(std::ceil(40.0 * scale));
  const int dib_w = (std::max)(1L, calc_rc.right - calc_rc.left) + pad_px * 2;
  const int dib_h = (std::max)(1L, calc_rc.bottom - calc_rc.top) + pad_px * 2;

  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = dib_w;
  bmi.bmiHeader.biHeight = -dib_h;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (dib && bits) {
    HGDIOBJ prev_bmp = SelectObject(dc, dib);
    // Solid white background with black text (independent of internal black/white probe).
    RECT full_rc = {0, 0, dib_w, dib_h};
    HBRUSH white_brush = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &full_rc, white_brush);
    DeleteObject(white_brush);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    if (!wide.empty()) {
      RECT draw_rc = {pad_px, pad_px,
                      pad_px + (opts.max_width > 0.0 ? static_cast<LONG>(std::ceil(opts.max_width * scale))
                                                     : (std::max)(1L, calc_rc.right - calc_rc.left)),
                      pad_px + (std::max)(1L, calc_rc.bottom - calc_rc.top)};
      UINT draw_flags = DT_NOPREFIX | DT_EXPANDTABS | DT_NOCLIP;
      if (opts.max_width > 0.0) draw_flags |= DT_WORDBREAK | DT_EDITCONTROL;
      DrawTextW(dc, wide.c_str(), static_cast<int>(wide.size()), &draw_rc, draw_flags);
    }
    GdiFlush();

    const auto* pixels = static_cast<const uint32_t*>(bits);
    int min_x = dib_w;
    int min_y = dib_h;
    int max_x = -1;
    int max_y = -1;
    for (int y = 0; y < dib_h; ++y) {
      const uint32_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
      for (int x = 0; x < dib_w; ++x) {
        const uint32_t px = row[x];
        const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
        const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
        const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
        if (255 - r > 2 || 255 - g > 2 || 255 - b > 2) {
          if (x < min_x) min_x = x;
          if (x > max_x) max_x = x;
          if (y < min_y) min_y = y;
          if (y > max_y) max_y = y;
        }
      }
    }
    out.valid = true;
    if (max_x >= min_x && max_y >= min_y) {
      out.has_ink = true;
      out.ink_bounds = nativeapi::Rectangle{
          static_cast<double>(min_x - pad_px) / scale,
          static_cast<double>(min_y - pad_px) / scale,
          static_cast<double>(max_x - min_x + 1) / scale,
          static_cast<double>(max_y - min_y + 1) / scale,
      };
    }
    SelectObject(dc, prev_bmp);
    DeleteObject(dib);
  }

  SelectObject(dc, prev_font);
  DeleteDC(dc);
  DeleteObject(hfont);
  return out;
}

class TestDWriteBitmapRenderer final : public IDWriteTextRenderer {
 public:
  TestDWriteBitmapRenderer(IDWriteBitmapRenderTarget* target,
                           IDWriteRenderingParams* params,
                           FLOAT pad_dips)
      : target_(target), params_(params), pad_(pad_dips) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) ||
        riid == __uuidof(IDWriteTextRenderer)) {
      *ppv = static_cast<IDWriteTextRenderer*>(this);
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* isDisabled) override {
    *isDisabled = FALSE;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) override {
    return target_->GetCurrentTransform(transform);
  }
  HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) override {
    *pixelsPerDip = target_->GetPixelsPerDip();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*,
                                         FLOAT bl_x,
                                         FLOAT bl_y,
                                         DWRITE_MEASURING_MODE mode,
                                         DWRITE_GLYPH_RUN const* run,
                                         DWRITE_GLYPH_RUN_DESCRIPTION const*,
                                         IUnknown*) override {
    return target_->DrawGlyphRun(bl_x + pad_, bl_y + pad_, mode, run, params_, RGB(0, 0, 0),
                                 nullptr);
  }
  HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, DWRITE_UNDERLINE const*,
                                          IUnknown*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, DWRITE_STRIKETHROUGH const*,
                                              IUnknown*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL,
                                             IUnknown*) override {
    return S_OK;
  }

 private:
  IDWriteBitmapRenderTarget* target_;
  IDWriteRenderingParams* params_;
  FLOAT pad_;
};

PixelScanResult MeasureRenderedPixelsDirectWrite(const std::string& text,
                                                 const TextMeasureOptions& opts,
                                                 double scale) {
  PixelScanResult out{};
  HMODULE mod = LoadLibraryW(L"dwrite.dll");
  if (!mod) return out;
  using CreateFn = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
  auto create_fn = reinterpret_cast<CreateFn>(GetProcAddress(mod, "DWriteCreateFactory"));
  if (!create_fn) return out;
  IUnknown* unk = nullptr;
  if (FAILED(create_fn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &unk)) || !unk) {
    return out;
  }
  auto* factory = static_cast<IDWriteFactory*>(unk);

  const std::wstring wide = TestUtf8ToWide(text);
  const std::wstring face =
      opts.font_family.empty() ? L"Segoe UI" : TestUtf8ToWide(opts.font_family);
  const FLOAT sz = static_cast<FLOAT>(opts.font_size > 0.0 ? opts.font_size : 14.0);
  IDWriteTextFormat* fmt = nullptr;
  if (FAILED(factory->CreateTextFormat(
          face.c_str(), nullptr,
          static_cast<DWRITE_FONT_WEIGHT>(opts.font_weight > 0 ? opts.font_weight : 400),
          opts.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
          DWRITE_FONT_STRETCH_NORMAL, sz, L"en-us", &fmt)) ||
      !fmt) {
    factory->Release();
    return out;
  }
  fmt->SetWordWrapping(opts.max_width > 0.0 ? DWRITE_WORD_WRAPPING_WRAP
                                            : DWRITE_WORD_WRAPPING_NO_WRAP);

  IDWriteTextLayout* layout = nullptr;
  const FLOAT max_w = opts.max_width > 0.0 ? static_cast<FLOAT>(opts.max_width)
                                           : (std::numeric_limits<float>::max)();
  if (FAILED(factory->CreateTextLayout(wide.c_str(), static_cast<UINT32>(wide.size()), fmt, max_w,
                                       (std::numeric_limits<float>::max)(), &layout)) ||
      !layout) {
    fmt->Release();
    factory->Release();
    return out;
  }

  DWRITE_TEXT_METRICS dm = {};
  layout->GetMetrics(&dm);
  const double pad = 40.0;
  const int dib_w =
      (std::max)(1, static_cast<int>(std::ceil((dm.widthIncludingTrailingWhitespace + pad * 2.0) * scale)));
  const int dib_h =
      (std::max)(1, static_cast<int>(std::ceil((dm.height + pad * 2.0) * scale)));

  IDWriteGdiInterop* interop = nullptr;
  IDWriteBitmapRenderTarget* target = nullptr;
  IDWriteRenderingParams* params = nullptr;
  if (SUCCEEDED(factory->GetGdiInterop(&interop)) && interop &&
      SUCCEEDED(interop->CreateBitmapRenderTarget(nullptr, dib_w, dib_h, &target)) && target &&
      SUCCEEDED(factory->CreateRenderingParams(&params)) && params) {
    target->SetPixelsPerDip(static_cast<FLOAT>(scale));
    HDC dc = target->GetMemoryDC();
    RECT full_rc = {0, 0, dib_w, dib_h};
    HBRUSH white_brush = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &full_rc, white_brush);
    DeleteObject(white_brush);

    TestDWriteBitmapRenderer renderer(target, params, static_cast<FLOAT>(pad));
    layout->Draw(nullptr, &renderer, 0.0f, 0.0f);
    GdiFlush();

    HDC copy_dc = CreateCompatibleDC(dc);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dib_w;
    bmi.bmiHeader.biHeight = -dib_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* copy_bits = nullptr;
    HBITMAP copy_bmp =
        copy_dc ? CreateDIBSection(copy_dc, &bmi, DIB_RGB_COLORS, &copy_bits, nullptr, 0) : nullptr;
    if (copy_dc && copy_bmp && copy_bits) {
      HGDIOBJ prev_copy = SelectObject(copy_dc, copy_bmp);
      BitBlt(copy_dc, 0, 0, dib_w, dib_h, dc, 0, 0, SRCCOPY);
      GdiFlush();

      const auto* pixels = static_cast<const uint32_t*>(copy_bits);
      int min_x = dib_w;
      int min_y = dib_h;
      int max_x = -1;
      int max_y = -1;
      for (int y = 0; y < dib_h; ++y) {
        const uint32_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(dib_w);
        for (int x = 0; x < dib_w; ++x) {
          const uint32_t px = row[x];
          const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
          const uint8_t g = static_cast<uint8_t>((px >> 8) & 0xFFu);
          const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
          if (255 - r > 2 || 255 - g > 2 || 255 - b > 2) {
            if (x < min_x) min_x = x;
            if (x > max_x) max_x = x;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
          }
        }
      }
      out.valid = true;
      if (max_x >= min_x && max_y >= min_y) {
        out.has_ink = true;
        out.ink_bounds = nativeapi::Rectangle{
            static_cast<double>(min_x) / scale - pad,
            static_cast<double>(min_y) / scale - pad,
            static_cast<double>(max_x - min_x + 1) / scale,
            static_cast<double>(max_y - min_y + 1) / scale,
        };
      }
      SelectObject(copy_dc, prev_copy);
    }
    if (copy_bmp) DeleteObject(copy_bmp);
    if (copy_dc) DeleteDC(copy_dc);
  }
  if (params) params->Release();
  if (target) target->Release();
  if (interop) interop->Release();
  layout->Release();
  fmt->Release();
  factory->Release();
  return out;
}

#endif

void VerifyDerivedInvariants(const TextMetrics& m,
                             const std::string& label,
                             int& failures) {
  auto check = [&](bool ok, const std::string& msg) {
    if (!ok) {
      std::cerr << "FAIL [" << label << "]: " << msg << std::endl;
      ++failures;
    }
  };

  check(m.valid, "metrics.valid");
  check(m.layout_bounds.x == 0.0 && m.layout_bounds.y == 0.0, "layout origin is (0, 0)");
  check(m.layout_bounds.width >= 0.0 && m.layout_bounds.height >= 0.0, "layout size >= 0");
  check(m.first_baseline >= 0.0 && m.last_baseline >= m.first_baseline - 1e-6,
        "baselines non-negative and monotonic");
  check(m.ink_overhang.top >= 0.0 && m.ink_overhang.right >= 0.0 && m.ink_overhang.bottom >= 0.0 &&
            m.ink_overhang.left >= 0.0,
        "ink_overhang non-negative");
  check(m.safety_margin.top >= m.ink_overhang.top - 1e-6 &&
            m.safety_margin.right >= m.ink_overhang.right - 1e-6 &&
            m.safety_margin.bottom >= m.ink_overhang.bottom - 1e-6 &&
            m.safety_margin.left >= m.ink_overhang.left - 1e-6,
        "safety_margin covers ink_overhang on every edge");

  if (!m.has_ink) {
    check(ZeroRect(m.ink_bounds), "!has_ink implies zero ink_bounds");
    check(ZeroRect(m.clipped_ink_bounds), "!has_ink implies zero clipped_ink_bounds");
    check(ZeroInsets(m.ink_overhang), "!has_ink implies zero ink_overhang");
  } else {
    check(m.ink_source != TextInkMetricsSource::Unavailable, "has_ink requires available source");
    check(m.ink_bounds.width > 0.0 && m.ink_bounds.height > 0.0, "has_ink implies positive size");
    const double exp_l = (std::max)(0.0, m.layout_bounds.x - m.ink_bounds.x);
    const double exp_t = (std::max)(0.0, m.layout_bounds.y - m.ink_bounds.y);
    const double exp_r =
        (std::max)(0.0, (m.ink_bounds.x + m.ink_bounds.width) -
                            (m.layout_bounds.x + m.layout_bounds.width));
    const double exp_b =
        (std::max)(0.0, (m.ink_bounds.y + m.ink_bounds.height) -
                            (m.layout_bounds.y + m.layout_bounds.height));
    check(Near(m.ink_overhang.left, exp_l) && Near(m.ink_overhang.top, exp_t) &&
              Near(m.ink_overhang.right, exp_r) && Near(m.ink_overhang.bottom, exp_b),
          "ink_overhang matches ink_bounds vs layout_bounds");
    if (m.clipped_ink_bounds.width > 0.0 && m.clipped_ink_bounds.height > 0.0) {
      check(m.clipped_ink_bounds.x >= m.layout_bounds.x - 1e-6 &&
                m.clipped_ink_bounds.y >= m.layout_bounds.y - 1e-6 &&
                m.clipped_ink_bounds.x + m.clipped_ink_bounds.width <=
                    m.layout_bounds.width + 1e-6 &&
                m.clipped_ink_bounds.y + m.clipped_ink_bounds.height <=
                    m.layout_bounds.height + 1e-6,
            "clipped_ink_bounds stays inside layout_bounds");
    }
  }
}

void RunBackendSuite(const std::string& tag,
                     ViewBackend expected_backend,
                     const std::string& explicit_italic_family,
                     int& failures) {
  auto check = [&](bool ok, const std::string& msg) {
    if (!ok) {
      std::cerr << "FAIL [" << tag << "]: " << msg << std::endl;
      ++failures;
    }
  };

  TextMeasureOptions base;
  base.font_size = 16.0;

  // 1. Empty string.
  {
    const TextMetrics m = View::MeasureTextMetrics("", base);
    const nativeapi::Size legacy = View::MeasureText("", base);
    VerifyDerivedInvariants(m, tag + "/empty", failures);
    check(m.backend == expected_backend, "empty reports expected backend");
    check(m.ink_source == TextInkMetricsSource::NativeGlyphBounds, "empty ink source native");
    check(!m.has_ink && !m.is_truncated && m.line_count == 0, "empty has no ink/lines");
    check(ZeroRect(m.layout_bounds) && ZeroInsets(m.safety_margin),
          "empty has zero layout and safety margin");
    check(Near(m.measured_size.width, legacy.width) && Near(m.measured_size.height, legacy.height),
          "empty MeasureText compatibility");
  }

  // 2. Whitespace-only strings: layout width > 0, no visible ink.
  for (const std::string& ws : {"   ", "     "}) {
    const TextMetrics m = View::MeasureTextMetrics(ws, base);
    const nativeapi::Size legacy = View::MeasureText(ws, base);
    VerifyDerivedInvariants(m, tag + "/spaces", failures);
    check(m.backend == expected_backend, "spaces reports expected backend");
    check(m.ink_source == TextInkMetricsSource::NativeGlyphBounds, "spaces ink source native");
    check(m.layout_bounds.width > 0.0 && m.layout_bounds.height > 0.0,
          "whitespace-only has positive layout width and height");
    check(!m.has_ink && ZeroRect(m.ink_bounds),
          "whitespace-only has layout width without visible ink");
    check(m.line_count == 1 && m.first_baseline > 0.0, "whitespace-only has 1 line and baseline");
    check(Near(m.measured_size.width, legacy.width) && Near(m.measured_size.height, legacy.height),
          "whitespace-only MeasureText compatibility");
  }

  // 3. Leading & trailing spaces.
  {
    const std::string padded = "   Hello   ";
    const TextMetrics m = View::MeasureTextMetrics(padded, base);
    const TextMetrics tight = View::MeasureTextMetrics("Hello", base);
    const nativeapi::Size legacy = View::MeasureText(padded, base);
    VerifyDerivedInvariants(m, tag + "/leading_trailing_spaces", failures);
    check(m.has_ink && tight.has_ink, "padded and tight text have ink");
    check(m.layout_bounds.width > tight.layout_bounds.width,
          "leading/trailing spaces increase layout width");
    check(m.ink_bounds.x > tight.ink_bounds.x + 1.0,
          "leading spaces shift ink_bounds.x strictly right");
    check(m.layout_bounds.width > m.ink_bounds.width + 1.0,
          "layout_bounds.width exceeds ink_bounds.width for padded text");
    check(Near(m.measured_size.width, legacy.width) && Near(m.measured_size.height, legacy.height),
          "leading/trailing spaces MeasureText compatibility");
  }

  // 4. Italic overhang (negative left offset and/or right overhang beyond layout box).
  {
    TextMeasureOptions it_opts;
    it_opts.font_family = explicit_italic_family;
    it_opts.font_size = 36.0;
    it_opts.italic = true;

    bool saw_overhang = false;
    for (const std::string& sample : {"f", "fff", "j", "AVW", "gjpqy"}) {
      const TextMetrics m = View::MeasureTextMetrics(sample, it_opts);
      const nativeapi::Size legacy = View::MeasureText(sample, it_opts);
      VerifyDerivedInvariants(m, tag + "/italic/" + sample, failures);
      check(m.has_ink, "italic sample has ink: " + sample);
      check(Near(m.measured_size.width, legacy.width) && Near(m.measured_size.height, legacy.height),
            "italic sample MeasureText compatibility: " + sample);
      if (m.ink_overhang.left > 0.0 || m.ink_overhang.right > 0.0 || m.ink_bounds.x < 0.0) {
        saw_overhang = true;
      }
    }
    check(saw_overhang, "italic samples exhibit horizontal overhang beyond layout box");
  }

  // 5. Descenders: ink extends below baseline and aligns with FontMetrics.
  {
    TextMeasureOptions desc_opts = base;
    desc_opts.font_size = 24.0;
    const TextMetrics desc = View::MeasureTextMetrics("Agjpqy", desc_opts);
    const TextMetrics caps = View::MeasureTextMetrics("AHO", desc_opts);
    FontMetricsOptions fm_opts;
    fm_opts.font_size = 24.0;
    const FontMetrics fm = View::MeasureFontMetrics(fm_opts);
    VerifyDerivedInvariants(desc, tag + "/descenders", failures);
    VerifyDerivedInvariants(caps, tag + "/caps", failures);
    check(desc.has_ink && caps.has_ink, "descender and cap samples have ink");
    const double desc_bottom = desc.ink_bounds.y + desc.ink_bounds.height;
    const double caps_bottom = caps.ink_bounds.y + caps.ink_bounds.height;
    check(desc_bottom > desc.first_baseline + 1.0,
          "descender ink extends strictly below first_baseline");
    check(desc_bottom > caps_bottom + 1.0,
          "descender sample reaches lower than uppercase-only sample");
    check(desc.ink_bounds.y < desc.first_baseline,
          "ascender ink starts above first_baseline");
    if (fm.valid) {
      check(std::fabs(desc.first_baseline - fm.ascent) <= 4.0,
            "first_baseline aligns with MeasureFontMetrics ascent");
    }
  }

  // 6. Mixed CJK + Latin (unwrapped and wrapped).
  {
    const std::string mixed = "Hello 世界 gjpqy 测试文本 Mixed 排版";
    const TextMetrics single = View::MeasureTextMetrics(mixed, base);
    TextMeasureOptions wrapped_opts = base;
    wrapped_opts.max_width = 120.0;
    const TextMetrics wrapped = View::MeasureTextMetrics(mixed, wrapped_opts);
    const nativeapi::Size legacy_single = View::MeasureText(mixed, base);
    const nativeapi::Size legacy_wrapped = View::MeasureText(mixed, wrapped_opts);
    VerifyDerivedInvariants(single, tag + "/mixed_single", failures);
    VerifyDerivedInvariants(wrapped, tag + "/mixed_wrapped", failures);
    check(single.has_ink && wrapped.has_ink, "mixed CJK+Latin has ink");
    check(wrapped.line_count >= 2 && wrapped.layout_bounds.height > single.layout_bounds.height,
          "mixed CJK+Latin wraps into multiple lines");
    check(wrapped.last_baseline > wrapped.first_baseline,
          "multi-line mixed text advances last_baseline below first_baseline");
    check(wrapped.ink_bounds.height > single.ink_bounds.height,
          "multi-line mixed text increases ink height");
    check(Near(single.measured_size.width, legacy_single.width) &&
              Near(single.measured_size.height, legacy_single.height),
          "mixed single MeasureText compatibility");
    check(Near(wrapped.measured_size.width, legacy_wrapped.width) &&
              Near(wrapped.measured_size.height, legacy_wrapped.height),
          "mixed wrapped MeasureText compatibility");
  }

  // 7. Multi-line truncation (line_limit with max_width and explicit newlines).
  {
    const std::string multi = "Line one gjpqy\nLine two 世界\nLine three extra\nLine four";
    TextMeasureOptions lim2 = base;
    lim2.line_limit = 2;
    const TextMetrics full = View::MeasureTextMetrics(multi, base);
    const TextMetrics trunc = View::MeasureTextMetrics(multi, lim2);
    VerifyDerivedInvariants(full, tag + "/multiline_full", failures);
    VerifyDerivedInvariants(trunc, tag + "/multiline_trunc", failures);
    check(full.line_count == 4 && !full.is_truncated, "unlimited 4 lines not truncated");
    check(trunc.line_count == 2 && trunc.is_truncated, "line_limit=2 truncates 4 lines");
    check(trunc.layout_bounds.height < full.layout_bounds.height,
          "truncated layout height < full layout height");
    check(trunc.ink_bounds.height < full.ink_bounds.height,
          "truncated ink height excludes dropped lines");

    // Wrapped paragraph truncation.
    const std::string para =
        "Hello world from nativeapi typography metrics testing multi line truncation behavior";
    TextMeasureOptions wrap_all = base;
    wrap_all.max_width = 110.0;
    TextMeasureOptions wrap_lim1 = wrap_all;
    wrap_lim1.line_limit = 1;
    const TextMetrics m_all = View::MeasureTextMetrics(para, wrap_all);
    const TextMetrics m_lim1 = View::MeasureTextMetrics(para, wrap_lim1);
    VerifyDerivedInvariants(m_all, tag + "/wrap_all", failures);
    VerifyDerivedInvariants(m_lim1, tag + "/wrap_lim1", failures);
    check(m_all.line_count >= 2 && !m_all.is_truncated, "wrapped paragraph spans multiple lines");
    check(m_lim1.is_truncated && m_lim1.line_count == 1, "wrapped line_limit=1 truncates");
    check(m_lim1.layout_bounds.height < m_all.layout_bounds.height,
          "wrapped line_limit=1 reduces layout height");
    check(m_lim1.ink_bounds.height < m_all.ink_bounds.height,
          "wrapped line_limit=1 reduces ink height");
  }

  // 8. Backend-specific protection margins.
#if defined(__linux__) && !defined(__ANDROID__)
  {
    const TextMetrics m = View::MeasureTextMetrics("Hello", base);
    check(m.safety_margin.right >= m.ink_overhang.right + 3.0 - 1e-6,
          "Linux Pango preserves +3.0 right protection margin");
    check(m.measured_size.width >= std::ceil(m.layout_bounds.width) + 3.0 - 1e-6,
          "Linux Pango MeasureText applies ceil + 3.0");
  }
#elif defined(_WIN32)
  if (expected_backend == ViewBackend::Native) {
    const TextMetrics m = View::MeasureTextMetrics("Hello", base);
    check(m.safety_margin.right >= m.ink_overhang.right + 2.0 - 1e-6,
          "Win32 GDI preserves +2.0 right protection margin");
    check(m.safety_margin.bottom >= m.ink_overhang.bottom + 1.0 - 1e-6,
          "Win32 GDI preserves +1.0 bottom protection margin");
  } else if (expected_backend == ViewBackend::WinUI3) {
    const TextMetrics m = View::MeasureTextMetrics("Hello", base);
    check(m.safety_margin.right - m.ink_overhang.right <= 0.5 + 1e-6,
          "WinUI 3 does not inherit Win32 GDI +2.0 right margin");
    check(m.safety_margin.bottom - m.ink_overhang.bottom <= 1e-6,
          "WinUI 3 does not inherit Win32 GDI +1.0 bottom margin");
    // Independently verify descenders are not clipped inside WinUI 3 layout box.
    TextMeasureOptions desc_opts = base;
    desc_opts.font_size = 20.0;
    const TextMetrics desc = View::MeasureTextMetrics("Agjpqy", desc_opts);
    check(desc.has_ink, "WinUI 3 descenders have ink");
    check(desc.ink_bounds.y + desc.ink_bounds.height <=
              desc.layout_bounds.height + desc.safety_margin.bottom + 1e-6,
          "WinUI 3 descenders fit within layout_bounds + safety_margin");
  }
#endif

  // 9. Cache consistency & sanitization.
  {
    TextMeasureOptions opts = base;
    opts.line_spacing = 0.0;
    opts.tracking = 0.0;
    const TextMetrics a = View::MeasureTextMetrics("Cache sample gjpqy", opts);
    opts.line_spacing = -0.0;
    opts.tracking = -0.0;
    const TextMetrics b = View::MeasureTextMetrics("Cache sample gjpqy", opts);
    check(a.valid && b.valid && Near(a.layout_bounds.width, b.layout_bounds.width) &&
              Near(a.ink_bounds.x, b.ink_bounds.x) && Near(a.ink_bounds.width, b.ink_bounds.width),
          "-0.0 canonicalization and cache hit match");

    TextMeasureOptions weird;
    weird.font_size = std::numeric_limits<double>::quiet_NaN();
    weird.max_width = std::numeric_limits<double>::infinity();
    weird.line_spacing = std::numeric_limits<double>::quiet_NaN();
    weird.tracking = std::numeric_limits<double>::quiet_NaN();
    weird.line_limit = -5;
    weird.font_weight = -10;
    const TextMetrics w = View::MeasureTextMetrics("Sanitized", weird);
    VerifyDerivedInvariants(w, tag + "/sanitized", failures);
  }
}

void CrossCheckPixels(const std::string& label,
                      const TextMetrics& metrics,
                      const PixelScanResult& pixels,
                      double tolerance_pt,
                      int& failures) {
  auto check = [&](bool ok, const std::string& msg) {
    if (!ok) {
      std::cerr << "FAIL [pixel/" << label << "]: " << msg
                << " | api=(" << metrics.ink_bounds.x << "," << metrics.ink_bounds.y << ","
                << metrics.ink_bounds.width << "," << metrics.ink_bounds.height << ")"
                << " px=(" << pixels.ink_bounds.x << "," << pixels.ink_bounds.y << ","
                << pixels.ink_bounds.width << "," << pixels.ink_bounds.height << ")" << std::endl;
      ++failures;
    }
  };

  if (!pixels.valid) {
    return;
  }
  check(metrics.valid, "metrics valid for pixel cross-check");
  check(metrics.has_ink == pixels.has_ink, "has_ink agrees with independent pixel scan");
  if (metrics.has_ink && pixels.has_ink) {
    const double api_r = metrics.ink_bounds.x + metrics.ink_bounds.width;
    const double api_b = metrics.ink_bounds.y + metrics.ink_bounds.height;
    const double px_r = pixels.ink_bounds.x + pixels.ink_bounds.width;
    const double px_b = pixels.ink_bounds.y + pixels.ink_bounds.height;
    check(std::fabs(metrics.ink_bounds.x - pixels.ink_bounds.x) <= tolerance_pt,
          "left ink edge matches pixel scan within AA tolerance");
    check(std::fabs(metrics.ink_bounds.y - pixels.ink_bounds.y) <= tolerance_pt,
          "top ink edge matches pixel scan within AA tolerance");
    check(std::fabs(api_r - px_r) <= tolerance_pt,
          "right ink edge matches pixel scan within AA tolerance");
    check(std::fabs(api_b - px_b) <= tolerance_pt,
          "bottom ink edge matches pixel scan within AA tolerance");
  }
}

}  // namespace

int main() {
  int failures = 0;

#if defined(__wasi__) || defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
  {
    TextMeasureOptions opts;
    opts.font_size = 16.0;
    const TextMetrics m = View::MeasureTextMetrics("Hello", opts);
    if (m.valid || m.ink_source != TextInkMetricsSource::Unavailable || m.has_ink ||
        !ZeroRect(m.layout_bounds) || !ZeroRect(m.ink_bounds)) {
      std::cerr << "FAIL: unsupported platform must explicitly report unavailable TextMetrics"
                << std::endl;
      ++failures;
    }
  }
#elif defined(__APPLE__)
  RunBackendSuite("macos", ViewBackend::Native, "Helvetica", failures);
  for (double scale : {1.0, 2.0}) {
    const double tol = scale >= 2.0 ? 2.0 : 2.5;
    struct Sample {
      const char* name;
      const char* text;
      const char* family;
      double size;
      bool italic;
    };
    const Sample samples[] = {
        {"spaces", "   ", "Helvetica", 20.0, false},
        {"padded", "   Hello   ", "Helvetica", 20.0, false},
        {"descenders", "Agjpqy", "Helvetica", 24.0, false},
        {"italic_f", "fff", "Helvetica", 32.0, true},
        {"mixed_cjk", "Hello 世界 gjpqy", "Helvetica", 20.0, false},
    };
    for (const auto& s : samples) {
      TextMeasureOptions o;
      o.font_family = s.family;
      o.font_size = s.size;
      o.italic = s.italic;
      const TextMetrics m = View::MeasureTextMetrics(s.text, o);
      const PixelScanResult px = MeasureRenderedPixelsMacOS(s.text, o, scale);
      CrossCheckPixels(std::string("macos_") + (scale >= 2.0 ? "2x_" : "1x_") + s.name, m, px, tol,
                       failures);
    }
  }
#elif defined(__linux__) && !defined(__ANDROID__)
  RunBackendSuite("linux_pango", ViewBackend::Native, "Serif", failures);
  for (double scale : {1.0, 2.0}) {
    const double tol = scale >= 2.0 ? 2.0 : 2.5;
    struct Sample {
      const char* name;
      const char* text;
      const char* family;
      double size;
      bool italic;
    };
    const Sample samples[] = {
        {"spaces", "   ", "Sans", 20.0, false},
        {"padded", "   Hello   ", "Sans", 20.0, false},
        {"descenders", "Agjpqy", "Sans", 24.0, false},
        {"italic_f", "fff", "Serif", 32.0, true},
        {"mixed_cjk", "Hello 世界 gjpqy", "Sans", 20.0, false},
    };
    for (const auto& s : samples) {
      TextMeasureOptions o;
      o.font_family = s.family;
      o.font_size = s.size;
      o.italic = s.italic;
      const TextMetrics m = View::MeasureTextMetrics(s.text, o);
      const PixelScanResult px = MeasureRenderedPixelsLinux(s.text, o, scale);
      CrossCheckPixels(std::string("linux_") + (scale >= 2.0 ? "2x_" : "1x_") + s.name, m, px, tol,
                       failures);
    }
  }
#elif defined(_WIN32)
  const ViewBackend initial_backend = View::GetDefaultBackend();

  // Classic Win32/GDI backend (independent path).
  if (View::IsBackendSupported(ViewBackend::Native)) {
    View::SetDefaultBackend(ViewBackend::Native);
    RunBackendSuite("win32_gdi", ViewBackend::Native, "Georgia", failures);
    struct Sample {
      const char* name;
      const char* text;
      const char* family;
      double size;
      bool italic;
    };
    const Sample samples[] = {
        {"spaces", "   ", "Segoe UI", 20.0, false},
        {"padded", "   Hello   ", "Segoe UI", 20.0, false},
        {"descenders", "Agjpqy", "Segoe UI", 24.0, false},
        {"italic_f", "fff", "Georgia", 32.0, true},
        {"mixed_cjk", "Hello 世界 gjpqy", "Segoe UI", 20.0, false},
    };
    for (const auto& s : samples) {
      TextMeasureOptions o;
      o.font_family = s.family;
      o.font_size = s.size;
      o.italic = s.italic;
      const TextMetrics m = View::MeasureTextMetrics(s.text, o);
      const PixelScanResult px = MeasureRenderedPixelsWin32Gdi(s.text, o);
      CrossCheckPixels(std::string("win32_gdi_") + s.name, m, px, 2.5, failures);
    }
  }

  // WinUI 3 / DirectWrite backend (independent path when compiled with NATIVEAPI_ENABLE_WINUI3).
  if (View::IsBackendSupported(ViewBackend::WinUI3)) {
    View::SetDefaultBackend(ViewBackend::WinUI3);
    RunBackendSuite("winui3_dwrite", ViewBackend::WinUI3, "Georgia", failures);
    for (double scale : {1.0, 2.0}) {
      const double tol = scale >= 2.0 ? 2.0 : 2.5;
      struct Sample {
        const char* name;
        const char* text;
        const char* family;
        double size;
        bool italic;
      };
      const Sample samples[] = {
          {"spaces", "   ", "Arial", 20.0, false},
          {"padded", "   Hello   ", "Arial", 20.0, false},
          {"descenders", "Agjpqy", "Arial", 24.0, false},
          {"italic_f", "fff", "Georgia", 32.0, true},
          {"mixed_cjk", "Hello 世界 gjpqy", "Arial", 20.0, false},
      };
      for (const auto& s : samples) {
        TextMeasureOptions o;
        o.font_family = s.family;
        o.font_size = s.size;
        o.italic = s.italic;
        const TextMetrics m = View::MeasureTextMetrics(s.text, o);
        const PixelScanResult px = MeasureRenderedPixelsDirectWrite(s.text, o, scale);
        CrossCheckPixels(std::string("winui3_") + (scale >= 2.0 ? "2x_" : "1x_") + s.name, m, px,
                         tol, failures);
      }
    }
  }

  View::SetDefaultBackend(initial_backend);
#endif

  if (failures == 0) {
    std::cout << "PASS: text_metrics_test" << std::endl;
    return 0;
  }
  std::cerr << "FAILED: text_metrics_test (" << failures << " failure(s))" << std::endl;
  return 1;
}
