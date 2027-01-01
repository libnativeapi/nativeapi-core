#pragma once

// clang-format off
#include <windows.h>
#if defined(__has_include)
#  if __has_include(<dwrite_3.h>)
#    include <dwrite_3.h>
#    define NATIVEAPI_HAS_DWRITE3 1
#    define NATIVEAPI_HAS_DWRITE2 1
#  elif __has_include(<dwrite_2.h>)
#    include <dwrite_2.h>
#    define NATIVEAPI_HAS_DWRITE2 1
#  else
#    include <dwrite_1.h>
#  endif
#else
#  include <dwrite_1.h>
#endif
// clang-format on

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../font_manager.h"
#include "../../foundation/font_runtime_state.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace windows_font {

inline std::string ToLowerAscii(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (unsigned char ch : input) {
    out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

inline int ToPixels(double points, double scale) {
  return static_cast<int>(std::floor(points * scale + 0.5 + 1e-8));
}

inline double QuerySystemScale() {
  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (user32) {
    using GetDpiForSystemFn = UINT(WINAPI*)();
    auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(user32, "GetDpiForSystem"));
    if (fn) {
      const UINT dpi = fn();
      if (dpi > 0) {
        return static_cast<double>(dpi) / 96.0;
      }
    }
  }
  HDC hdc = GetDC(nullptr);
  if (hdc) {
    const int dpi = GetDeviceCaps(hdc, LOGPIXELSY);
    ReleaseDC(nullptr, hdc);
    if (dpi > 0) {
      return static_cast<double>(dpi) / 96.0;
    }
  }
  return 1.0;
}

struct SystemMessageFontInfo {
  LOGFONTW logfont = {};
  bool from_metrics = false;
};

inline SystemMessageFontInfo GetSystemMessageFont() {
  static std::mutex mutex;
  static uint64_t cached_epoch = 0;
  static SystemMessageFontInfo cached{};
  const uint64_t epoch = detail::GetFontCacheEpoch();
  std::lock_guard<std::mutex> lock(mutex);
  if (cached_epoch == epoch) {
    return cached;
  }
  SystemMessageFontInfo next{};
  NONCLIENTMETRICSW metrics = {};
  metrics.cbSize = sizeof(metrics);
  if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) {
    next.logfont = metrics.lfMessageFont;
    next.from_metrics = true;
  } else {
    GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(next.logfont), &next.logfont);
  }
  cached = next;
  cached_epoch = epoch;
  return cached;
}

inline IDWriteFactory* GetDirectWriteFactory() {
  static IDWriteFactory* factory = []() -> IDWriteFactory* {
    HMODULE module = LoadLibraryW(L"dwrite.dll");
    if (!module) {
      return nullptr;
    }
    using DWriteCreateFactoryFn = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);
    auto create_fn =
        reinterpret_cast<DWriteCreateFactoryFn>(GetProcAddress(module, "DWriteCreateFactory"));
    if (!create_fn) {
      return nullptr;
    }
    IUnknown* unknown = nullptr;
    if (FAILED(create_fn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &unknown)) ||
        !unknown) {
      return nullptr;
    }
    return static_cast<IDWriteFactory*>(unknown);
  }();
  return factory;
}

inline IDWriteFontCollection* GetSystemFontCollection(IDWriteFactory* factory,
                                                      bool force_check = false) {
  if (!factory) return nullptr;
  static std::atomic<uint64_t> last_checked_epoch{0};
  const uint64_t epoch = detail::GetFontCacheEpoch();
  const bool need_check =
      force_check || (last_checked_epoch.exchange(epoch, std::memory_order_acq_rel) != epoch);
  IDWriteFontCollection* collection = nullptr;
  if (FAILED(factory->GetSystemFontCollection(&collection, need_check ? TRUE : FALSE)) ||
      !collection) {
    return nullptr;
  }
  return collection;
}

inline std::wstring GetUserLocaleName() {
  wchar_t buf[LOCALE_NAME_MAX_LENGTH] = {};
  if (GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0 && buf[0] != L'\0') {
    return std::wstring(buf);
  }
  return L"en-US";
}

inline std::string ReadLocalizedString(IDWriteLocalizedStrings* strings, const wchar_t* locale) {
  if (!strings || strings->GetCount() == 0) {
    return {};
  }
  UINT32 index = 0;
  BOOL exists = FALSE;
  if (!locale || FAILED(strings->FindLocaleName(locale, &index, &exists)) || !exists) {
    index = 0;
  }
  UINT32 length = 0;
  if (FAILED(strings->GetStringLength(index, &length)) || length == 0) {
    return {};
  }
  std::wstring buffer(length + 1, L'\0');
  if (FAILED(strings->GetString(index, buffer.data(), length + 1))) {
    return {};
  }
  buffer.resize(length);
  return WStringToString(buffer);
}

inline std::string ReadFontFamilyName(IDWriteFontFamily* family) {
  if (!family) return {};
  IDWriteLocalizedStrings* names = nullptr;
  std::string result;
  if (SUCCEEDED(family->GetFamilyNames(&names)) && names) {
    result = ReadLocalizedString(names, L"en-US");
    names->Release();
  }
  return result;
}

inline std::string ReadFontFaceName(IDWriteFont* font) {
  if (!font) return {};
  IDWriteLocalizedStrings* names = nullptr;
  std::string result;
  if (SUCCEEDED(font->GetFaceNames(&names)) && names) {
    result = ReadLocalizedString(names, L"en-US");
    names->Release();
  }
  return result;
}

inline std::string ReadFontPostScriptName(IDWriteFont* font) {
  if (!font) return {};
  IDWriteLocalizedStrings* strings = nullptr;
  BOOL exists = FALSE;
  std::string result;
  if (SUCCEEDED(font->GetInformationalStrings(DWRITE_INFORMATIONAL_STRING_POSTSCRIPT_NAME,
                                              &strings, &exists)) &&
      exists && strings) {
    result = ReadLocalizedString(strings, L"en-US");
    strings->Release();
  }
  if (result.empty()) {
    strings = nullptr;
    exists = FALSE;
    if (SUCCEEDED(font->GetInformationalStrings(DWRITE_INFORMATIONAL_STRING_FULL_NAME, &strings,
                                                &exists)) &&
        exists && strings) {
      result = ReadLocalizedString(strings, L"en-US");
      strings->Release();
    }
  }
  return result;
}

inline bool ReadFontVariableWeightAxis(IDWriteFont* font, int* out_min, int* out_max) {
  if (out_min) *out_min = 0;
  if (out_max) *out_max = 0;
  if (!font) return false;
#if defined(NATIVEAPI_HAS_DWRITE3) && defined(NTDDI_WIN10_RS3) && !defined(__MINGW32__)
  IDWriteFontFace* face = nullptr;
  if (FAILED(font->CreateFontFace(&face)) || !face) {
    return false;
  }
  bool is_variable = false;
  IDWriteFontFace5* face5 = nullptr;
  if (SUCCEEDED(face->QueryInterface(__uuidof(IDWriteFontFace5),
                                     reinterpret_cast<void**>(&face5))) &&
      face5) {
    if (face5->HasVariations()) {
      IDWriteFontResource* resource = nullptr;
      if (SUCCEEDED(face5->GetFontResource(&resource)) && resource) {
        const UINT32 axis_count = resource->GetFontAxisCount();
        if (axis_count > 0 && axis_count <= 64) {
          std::vector<DWRITE_FONT_AXIS_RANGE> ranges(axis_count);
          if (SUCCEEDED(resource->GetFontAxisRanges(ranges.data(), axis_count))) {
            for (const auto& r : ranges) {
              if (r.axisTag == DWRITE_FONT_AXIS_TAG_WEIGHT && r.maxValue > r.minValue) {
                const int min_w =
                    (std::clamp)(static_cast<int>(std::lround(r.minValue)), 1, 1000);
                const int max_w =
                    (std::clamp)(static_cast<int>(std::lround(r.maxValue)), 1, 1000);
                if (out_min) *out_min = min_w;
                if (out_max) *out_max = max_w;
                is_variable = true;
                break;
              }
            }
          }
        }
        resource->Release();
      }
    }
    face5->Release();
  }
  face->Release();
  return is_variable;
#else
  return false;
#endif
}

inline bool IsSystemUiAlias(const std::string& family, bool is_winui3) {
  if (family.empty() || family == "system-ui" || family == "-apple-system" ||
      family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
      family == "SF Pro" || family == "SF Pro Text" || family == "SF Pro Display" ||
      family == ".AppleSystemUIFont") {
    return true;
  }
  if (is_winui3 && (family == "Segoe UI" || family == "Segoe UI Variable" ||
                    family == "Segoe UI Variable Text")) {
    return true;
  }
  return false;
}

inline bool IsMonospaceAlias(const std::string& family) {
  return family == "monospace" || family == "ui-monospace" || family == "SF Mono" ||
         family == "Menlo";
}

inline bool IsSerifAlias(const std::string& family) {
  return family == "serif" || family == "ui-serif" || family == "New York";
}

inline bool IsGenericAlias(const std::string& family, bool is_winui3) {
  return IsSystemUiAlias(family, is_winui3) || IsMonospaceAlias(family) || IsSerifAlias(family);
}

inline std::wstring ResolveDefaultSystemFamilyName(IDWriteFontCollection* collection,
                                                   bool is_winui3) {
  if (is_winui3 && collection) {
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(collection->FindFamilyName(L"Segoe UI Variable Text", &index, &exists)) &&
        exists) {
      return L"Segoe UI Variable Text";
    }
  }
  const auto sys = GetSystemMessageFont();
  if (sys.from_metrics && sys.logfont.lfFaceName[0] != L'\0') {
    return std::wstring(sys.logfont.lfFaceName);
  }
  return L"Segoe UI";
}

inline std::wstring ResolveTargetFamilyName(IDWriteFontCollection* collection,
                                            const std::string& family,
                                            bool is_winui3) {
  if (IsSystemUiAlias(family, is_winui3)) {
    return ResolveDefaultSystemFamilyName(collection, is_winui3);
  }
  if (IsMonospaceAlias(family)) {
    return L"Consolas";
  }
  if (IsSerifAlias(family)) {
    return L"Georgia";
  }
  std::wstring wide = StringToWString(family);
  return wide.empty() ? ResolveDefaultSystemFamilyName(collection, is_winui3) : wide;
}

inline double ResolveFontSizeDips(double font_size, bool is_winui3) {
  if (std::isfinite(font_size) && font_size > 0.0) {
    return font_size;
  }
  if (is_winui3) {
    return 14.0;
  }
  const auto sys = GetSystemMessageFont();
  if (sys.from_metrics && sys.logfont.lfHeight != 0) {
    const double scale = QuerySystemScale();
    const double dips = std::abs(static_cast<double>(sys.logfont.lfHeight)) / scale;
    if (dips > 0.0) {
      return dips;
    }
  }
  return 12.0;
}

inline bool FindFamilyIndex(IDWriteFontCollection* collection,
                            const std::wstring& target,
                            UINT32* out_index) {
  if (!collection || target.empty() || !out_index) return false;
  UINT32 index = 0;
  BOOL exists = FALSE;
  if (SUCCEEDED(collection->FindFamilyName(target.c_str(), &index, &exists)) && exists) {
    *out_index = index;
    return true;
  }
  // Fallback case-insensitive search over en-US and user-locale names.
  const std::string target_lower = ToLowerAscii(WStringToString(target));
  const std::wstring user_locale = GetUserLocaleName();
  const UINT32 count = collection->GetFontFamilyCount();
  for (UINT32 i = 0; i < count; ++i) {
    IDWriteFontFamily* fam = nullptr;
    if (FAILED(collection->GetFontFamily(i, &fam)) || !fam) continue;
    IDWriteLocalizedStrings* names = nullptr;
    bool matched = false;
    if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
      const std::string en = ReadLocalizedString(names, L"en-US");
      const std::string loc = ReadLocalizedString(names, user_locale.c_str());
      matched = (ToLowerAscii(en) == target_lower) || (ToLowerAscii(loc) == target_lower);
      names->Release();
    }
    fam->Release();
    if (matched) {
      *out_index = i;
      return true;
    }
  }
  return false;
}

struct DirectWriteResolvedFont {
  IDWriteFont* font = nullptr;              // Caller must Release()
  IDWriteFontFamily* family = nullptr;      // Caller must Release()
  std::string canonical_family;
  std::string face_name;
  std::string postscript_name;
  int native_weight = 400;
  bool native_italic = false;
  bool is_variable = false;
  int min_weight = 400;
  int max_weight = 400;
  DWRITE_FONT_SIMULATIONS simulations = DWRITE_FONT_SIMULATIONS_NONE;
  bool is_family_fallback = false;

  void Release() {
    if (font) {
      font->Release();
      font = nullptr;
    }
    if (family) {
      family->Release();
      family = nullptr;
    }
  }
};

inline bool ResolveDirectWriteFont(IDWriteFactory* factory,
                                   IDWriteFontCollection* collection,
                                   const std::string& requested_family,
                                   int requested_weight,
                                   bool italic,
                                   bool is_winui3,
                                   DirectWriteResolvedFont& out) {
  out = DirectWriteResolvedFont{};
  if (!factory || !collection) return false;

  const bool is_generic = IsGenericAlias(requested_family, is_winui3);
  const std::wstring target_family = ResolveTargetFamilyName(collection, requested_family, is_winui3);

  UINT32 family_index = 0;
  bool found = FindFamilyIndex(collection, target_family, &family_index);
  if (!found) {
    if (!is_generic) {
      out.is_family_fallback = true;
    }
    const std::wstring fallback_family = ResolveDefaultSystemFamilyName(collection, is_winui3);
    found = FindFamilyIndex(collection, fallback_family, &family_index);
    if (!found) {
      found = FindFamilyIndex(collection, L"Segoe UI", &family_index);
    }
    if (!found) {
      if (collection->GetFontFamilyCount() == 0) {
        return false;
      }
      family_index = 0;
      found = true;
    }
  }

  IDWriteFontFamily* dw_family = nullptr;
  if (FAILED(collection->GetFontFamily(family_index, &dw_family)) || !dw_family) {
    return false;
  }

  const int clamped_weight =
      requested_weight <= 0 ? 400 : (std::clamp)(requested_weight, 100, 900);
  const auto dw_weight = static_cast<DWRITE_FONT_WEIGHT>(clamped_weight);
  const DWRITE_FONT_STYLE dw_style =
      italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;

  IDWriteFont* dw_font = nullptr;
  if (FAILED(dw_family->GetFirstMatchingFont(dw_weight, DWRITE_FONT_STRETCH_NORMAL, dw_style,
                                             &dw_font)) ||
      !dw_font) {
    dw_family->Release();
    return false;
  }

  out.family = dw_family;
  out.font = dw_font;
  out.canonical_family = ReadFontFamilyName(dw_family);
  out.face_name = ReadFontFaceName(dw_font);
  out.postscript_name = ReadFontPostScriptName(dw_font);
  out.native_weight = static_cast<int>(dw_font->GetWeight());
  out.native_italic = (dw_font->GetStyle() != DWRITE_FONT_STYLE_NORMAL);
  out.simulations = dw_font->GetSimulations();

  int min_w = 0;
  int max_w = 0;
  if (ReadFontVariableWeightAxis(dw_font, &min_w, &max_w)) {
    out.is_variable = true;
    out.min_weight = min_w;
    out.max_weight = max_w;
  } else {
    out.is_variable = false;
    out.min_weight = out.native_weight;
    out.max_weight = out.native_weight;
  }
  return true;
}

/// Builds a GDI LOGFONTW for classic Win32/GDI rendering and measurement using
/// DirectWrite's IDWriteGdiInterop::ConvertFontToLOGFONT so GDI selects the
/// actual typographic weight face (e.g. Segoe UI Light / Semilight / Semibold /
/// Black, Microsoft YaHei UI Light) rather than collapsing to GDI's 4-style
/// Regular/Bold family, and uses CLEARTYPE_NATURAL_QUALITY + OUT_TT_PRECIS to
/// prevent legacy GDI hdmx hinted width inversions (such as 13 -> 14 pt).
inline LOGFONTW BuildResolvedGdiLogFont(const std::optional<std::string>& font_family,
                                        double font_size,
                                        int font_weight,
                                        bool italic,
                                        double scale,
                                        bool underline = false,
                                        bool strikethrough = false,
                                        bool* out_is_family_fallback = nullptr) {
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  const double effective_size = ResolveFontSizeDips(font_size, /*is_winui3=*/false);
  const int clamped_weight = font_weight <= 0 ? 400 : (std::clamp)(font_weight, 100, 900);
  const std::string requested_family = font_family ? *font_family : std::string();

  LOGFONTW lf{};
  bool converted = false;
  bool is_family_fallback = false;

  if (IDWriteFactory* factory = GetDirectWriteFactory()) {
    if (IDWriteFontCollection* collection = GetSystemFontCollection(factory, false)) {
      DirectWriteResolvedFont dw{};
      if (ResolveDirectWriteFont(factory, collection, requested_family, clamped_weight, italic,
                                 /*is_winui3=*/false, dw)) {
        is_family_fallback = dw.is_family_fallback;
        IDWriteGdiInterop* gdi_interop = nullptr;
        if (SUCCEEDED(factory->GetGdiInterop(&gdi_interop)) && gdi_interop) {
          BOOL is_sys = FALSE;
          if (SUCCEEDED(gdi_interop->ConvertFontToLOGFONT(dw.font, &lf, &is_sys))) {
            converted = true;
            if ((dw.simulations & DWRITE_FONT_SIMULATIONS_BOLD) != 0 && lf.lfWeight < FW_BOLD) {
              lf.lfWeight = (std::max)(static_cast<LONG>(FW_BOLD),
                                       static_cast<LONG>(clamped_weight));
            }
            if (italic || (dw.simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) != 0) {
              lf.lfItalic = TRUE;
            }
          }
          gdi_interop->Release();
        }
        dw.Release();
      }
      collection->Release();
    }
  }

  if (!converted) {
    lf = GetSystemMessageFont().logfont;
    lf.lfWeight = clamped_weight;
    lf.lfItalic = italic ? TRUE : FALSE;
    if (!requested_family.empty() && !IsSystemUiAlias(requested_family, false)) {
      const std::wstring target = ResolveTargetFamilyName(nullptr, requested_family, false);
      if (!target.empty()) {
        wcsncpy_s(lf.lfFaceName, LF_FACESIZE, target.c_str(), _TRUNCATE);
      }
    }
  }

  lf.lfHeight = -ToPixels(effective_size, safe_scale);
  lf.lfWidth = 0;
  lf.lfEscapement = 0;
  lf.lfOrientation = 0;
  lf.lfUnderline = underline ? TRUE : FALSE;
  lf.lfStrikeOut = strikethrough ? TRUE : FALSE;
  lf.lfOutPrecision = OUT_TT_PRECIS;
  lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
#ifdef CLEARTYPE_NATURAL_QUALITY
  lf.lfQuality = CLEARTYPE_NATURAL_QUALITY;
#else
  lf.lfQuality = 6;
#endif

  if (out_is_family_fallback) {
    *out_is_family_fallback = is_family_fallback;
  }
  return lf;
}

#if defined(NATIVEAPI_HAS_DWRITE2) && defined(NTDDI_WINBLUE)
class StackTextAnalysisSource final : public IDWriteTextAnalysisSource {
 public:
  StackTextAnalysisSource(const std::wstring& text, const std::wstring& locale)
      : text_(text), locale_(locale) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv_object) override {
    if (!ppv_object) return E_POINTER;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWriteTextAnalysisSource)) {
      *ppv_object = static_cast<IDWriteTextAnalysisSource*>(this);
      return S_OK;
    }
    *ppv_object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

  HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 text_position,
                                              WCHAR const** text_string,
                                              UINT32* text_length) override {
    if (text_position >= text_.size()) {
      *text_string = nullptr;
      *text_length = 0;
    } else {
      *text_string = text_.c_str() + text_position;
      *text_length = static_cast<UINT32>(text_.size() - text_position);
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 text_position,
                                                  WCHAR const** text_string,
                                                  UINT32* text_length) override {
    if (text_position == 0 || text_position > text_.size()) {
      *text_string = nullptr;
      *text_length = 0;
    } else {
      *text_string = text_.c_str();
      *text_length = text_position;
    }
    return S_OK;
  }

  DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
  }

  HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 text_position,
                                          UINT32* text_length,
                                          WCHAR const** locale_name) override {
    *text_length =
        text_position < text_.size() ? static_cast<UINT32>(text_.size() - text_position) : 0;
    *locale_name = locale_.c_str();
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE GetNumberSubstitution(
      UINT32 text_position,
      UINT32* text_length,
      IDWriteNumberSubstitution** number_substitution) override {
    *text_length =
        text_position < text_.size() ? static_cast<UINT32>(text_.size() - text_position) : 0;
    *number_substitution = nullptr;
    return S_OK;
  }

 private:
  const std::wstring& text_;
  const std::wstring& locale_;
};
#endif

inline FontFallbackGranularity InspectWindowsGlyphFallback(
    IDWriteFactory* factory,
    IDWriteFontCollection* collection,
    const std::string& primary_family,
    int weight,
    bool italic,
    const std::string& sample_text,
    std::vector<std::string>& out_fallback_families) {
  out_fallback_families.clear();
#if defined(NATIVEAPI_HAS_DWRITE2) && defined(NTDDI_WINBLUE)
  if (!factory || !collection) {
    return FontFallbackGranularity::Face;
  }
  IDWriteFactory2* factory2 = nullptr;
  if (FAILED(factory->QueryInterface(__uuidof(IDWriteFactory2),
                                     reinterpret_cast<void**>(&factory2))) ||
      !factory2) {
    return FontFallbackGranularity::Face;
  }
  IDWriteFontFallback* fallback = nullptr;
  const HRESULT fb_hr = factory2->GetSystemFontFallback(&fallback);
  factory2->Release();
  if (FAILED(fb_hr) || !fallback) {
    return FontFallbackGranularity::Face;
  }

  if (!sample_text.empty()) {
    const std::wstring wide_sample = StringToWString(sample_text);
    const std::wstring wide_family = StringToWString(primary_family);
    const std::wstring locale = GetUserLocaleName();
    StackTextAnalysisSource source(wide_sample, locale);
    const std::string primary_lower = ToLowerAscii(primary_family);
    std::unordered_set<std::string> seen;

    UINT32 pos = 0;
    while (pos < wide_sample.size()) {
      const UINT32 remaining = static_cast<UINT32>(wide_sample.size() - pos);
      UINT32 mapped_length = 0;
      IDWriteFont* mapped_font = nullptr;
      FLOAT scale = 1.0f;
      const HRESULT map_hr = fallback->MapCharacters(
          &source, pos, remaining, collection, wide_family.c_str(),
          static_cast<DWRITE_FONT_WEIGHT>((std::clamp)(weight, 100, 900)),
          italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
          DWRITE_FONT_STRETCH_NORMAL, &mapped_length, &mapped_font, &scale);
      if (FAILED(map_hr)) {
        break;
      }
      if (mapped_font) {
        IDWriteFontFamily* mapped_family = nullptr;
        if (SUCCEEDED(mapped_font->GetFontFamily(&mapped_family)) && mapped_family) {
          const std::string name = ReadFontFamilyName(mapped_family);
          if (!name.empty()) {
            const std::string lowered = ToLowerAscii(name);
            if (lowered != primary_lower && seen.insert(lowered).second) {
              out_fallback_families.push_back(name);
            }
          }
          mapped_family->Release();
        }
        mapped_font->Release();
      }
      pos += (mapped_length > 0 ? mapped_length : 1);
    }
  }

  fallback->Release();
  return FontFallbackGranularity::GlyphRun;
#else
  (void)factory;
  (void)collection;
  (void)primary_family;
  (void)weight;
  (void)italic;
  (void)sample_text;
  return FontFallbackGranularity::Face;
#endif
}

inline FontMatchResult ResolveWindowsFontMatch(const FontMatchOptions& options, bool is_winui3) {
  FontMatchResult result;
  result.backend = is_winui3 ? "DirectWrite/WinUI3" : "Win32/GDI";
  result.requested_family = options.font_family;
  result.requested_weight = options.font_weight;
  result.requested_italic = options.italic;
  result.fallback_granularity = FontFallbackGranularity::Unavailable;

  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) {
    result.status = FontMatchStatus::Unavailable;
    result.is_available = false;
    return result;
  }
  IDWriteFontCollection* collection = GetSystemFontCollection(factory, false);
  if (!collection) {
    result.status = FontMatchStatus::Unavailable;
    result.is_available = false;
    return result;
  }

  const double effective_size = ResolveFontSizeDips(options.font_size, is_winui3);
  const int requested_weight =
      options.font_weight <= 0 ? 400 : (std::clamp)(options.font_weight, 100, 900);

  if (is_winui3) {
    DirectWriteResolvedFont dw{};
    if (!ResolveDirectWriteFont(factory, collection, options.font_family, requested_weight,
                                options.italic, /*is_winui3=*/true, dw)) {
      collection->Release();
      return result;
    }

    result.status = FontMatchStatus::Resolved;
    result.is_available = true;
    result.resolved_family = dw.canonical_family;
    result.resolved_face = dw.face_name;
    result.postscript_name = dw.postscript_name;
    result.font_size = effective_size;
    result.is_family_fallback = dw.is_family_fallback;
    result.is_variable_font = dw.is_variable;

    if (dw.is_variable && dw.max_weight > dw.min_weight) {
      const int clamped_var_w = (std::clamp)(requested_weight, dw.min_weight, dw.max_weight);
      result.resolved_weight = clamped_var_w;
      if (clamped_var_w != dw.native_weight) {
        result.resolved_face =
            (dw.face_name.empty() ? std::string("Variable") : dw.face_name) + " (wght=" +
            std::to_string(clamped_var_w) + ")";
      }
      result.is_synthetic_bold =
          (requested_weight > dw.max_weight) &&
          ((dw.simulations & DWRITE_FONT_SIMULATIONS_BOLD) != 0);
      result.is_weight_approximated =
          (result.resolved_weight != requested_weight) || result.is_synthetic_bold;
    } else {
      result.resolved_weight = dw.native_weight;
      result.is_synthetic_bold = (dw.simulations & DWRITE_FONT_SIMULATIONS_BOLD) != 0;
      result.is_weight_approximated =
          (result.resolved_weight != requested_weight) || result.is_synthetic_bold;
    }

    result.is_synthetic_italic = (dw.simulations & DWRITE_FONT_SIMULATIONS_OBLIQUE) != 0;
    result.resolved_italic = dw.native_italic || result.is_synthetic_italic;

    result.fallback_granularity = InspectWindowsGlyphFallback(
        factory, collection, result.resolved_family, requested_weight, options.italic,
        options.sample_text, result.glyph_fallback_families);
    result.is_glyph_fallback = !result.glyph_fallback_families.empty();
    result.is_fallback = result.is_family_fallback || result.is_weight_approximated ||
                         result.is_glyph_fallback || result.is_synthetic_bold ||
                         result.is_synthetic_italic;
    dw.Release();
    collection->Release();
    return result;
  }

  // Classic Win32/GDI path: build the exact LOGFONTW used by GDI rendering and
  // measurement, select the HFONT into a DC, and inspect the realized GDI face.
  bool is_family_fallback = false;
  const double scale = QuerySystemScale();
  const std::optional<std::string> fam_opt =
      options.font_family.empty() ? std::nullopt : std::optional<std::string>(options.font_family);
  const LOGFONTW lf = BuildResolvedGdiLogFont(fam_opt, effective_size, requested_weight,
                                              options.italic, scale, false, false,
                                              &is_family_fallback);

  HDC mem_dc = CreateCompatibleDC(nullptr);
  HFONT hfont = CreateFontIndirectW(&lf);
  if (!mem_dc || !hfont) {
    if (hfont) DeleteObject(hfont);
    if (mem_dc) DeleteDC(mem_dc);
    collection->Release();
    return result;
  }

  HGDIOBJ prev_font = SelectObject(mem_dc, hfont);
  wchar_t realized_face_buf[LF_FACESIZE + 1] = {};
  GetTextFaceW(mem_dc, LF_FACESIZE, realized_face_buf);
  TEXTMETRICW tm = {};
  const bool got_tm = GetTextMetricsW(mem_dc, &tm) != FALSE;

  std::string otm_family;
  std::string otm_style;
  std::string otm_full;
  const UINT otm_bytes = GetOutlineTextMetricsW(mem_dc, 0, nullptr);
  if (otm_bytes > sizeof(OUTLINETEXTMETRICW)) {
    std::vector<uint8_t> buf(otm_bytes);
    auto* otm = reinterpret_cast<OUTLINETEXTMETRICW*>(buf.data());
    otm->otmSize = otm_bytes;
    if (GetOutlineTextMetricsW(mem_dc, otm_bytes, otm) != 0) {
      auto read_otm_str = [&](PSTR offset_ptr) -> std::string {
        const auto offset = reinterpret_cast<uintptr_t>(offset_ptr);
        if (offset >= sizeof(OUTLINETEXTMETRICW) && offset < otm_bytes) {
          return WStringToString(reinterpret_cast<const wchar_t*>(buf.data() + offset));
        }
        return {};
      };
      otm_family = read_otm_str(otm->otmpFamilyName);
      otm_style = read_otm_str(otm->otmpStyleName);
      otm_full = read_otm_str(otm->otmpFullName);
    }
  }

  if (prev_font) SelectObject(mem_dc, prev_font);
  DeleteObject(hfont);
  DeleteDC(mem_dc);

  // Cross-check the realized GDI LOGFONT through DirectWrite GDI interop to
  // obtain exact canonical family, PostScript name, native weight & simulations.
  LOGFONTW realized_lf = lf;
  if (realized_face_buf[0] != L'\0') {
    wcsncpy_s(realized_lf.lfFaceName, LF_FACESIZE, realized_face_buf, _TRUNCATE);
  }
  if (got_tm) {
    realized_lf.lfWeight = tm.tmWeight;
    realized_lf.lfItalic = tm.tmItalic;
  }

  std::string dw_family_name;
  std::string dw_face_name;
  std::string dw_ps_name;
  int dw_native_weight = 0;
  bool dw_native_italic = false;
  DWRITE_FONT_SIMULATIONS dw_sims = DWRITE_FONT_SIMULATIONS_NONE;
  bool got_dw_from_gdi = false;

  IDWriteGdiInterop* gdi_interop = nullptr;
  if (SUCCEEDED(factory->GetGdiInterop(&gdi_interop)) && gdi_interop) {
    IDWriteFont* gdi_dw_font = nullptr;
    HRESULT gdi_hr = gdi_interop->CreateFontFromLOGFONT(&realized_lf, &gdi_dw_font);
    if (FAILED(gdi_hr) || !gdi_dw_font) {
      gdi_hr = gdi_interop->CreateFontFromLOGFONT(&lf, &gdi_dw_font);
    }
    if (SUCCEEDED(gdi_hr) && gdi_dw_font) {
      IDWriteFontFamily* gdi_dw_family = nullptr;
      if (SUCCEEDED(gdi_dw_font->GetFontFamily(&gdi_dw_family)) && gdi_dw_family) {
        dw_family_name = ReadFontFamilyName(gdi_dw_family);
        gdi_dw_family->Release();
      }
      dw_face_name = ReadFontFaceName(gdi_dw_font);
      dw_ps_name = ReadFontPostScriptName(gdi_dw_font);
      dw_native_weight = static_cast<int>(gdi_dw_font->GetWeight());
      dw_native_italic = (gdi_dw_font->GetStyle() != DWRITE_FONT_STYLE_NORMAL);
      dw_sims = gdi_dw_font->GetSimulations();
      got_dw_from_gdi = true;
      gdi_dw_font->Release();
    }
    gdi_interop->Release();
  }

  const std::string gdi_face_str = WStringToString(realized_face_buf);
  result.status = FontMatchStatus::Resolved;
  result.is_available = true;
  result.resolved_family =
      !dw_family_name.empty() ? dw_family_name : (!otm_family.empty() ? otm_family : gdi_face_str);
  result.resolved_face =
      !dw_face_name.empty() ? dw_face_name : (!otm_style.empty() ? otm_style : gdi_face_str);
  result.postscript_name = !dw_ps_name.empty() ? dw_ps_name : otm_full;
  result.font_size = effective_size;
  result.resolved_weight =
      got_dw_from_gdi && dw_native_weight > 0 ? dw_native_weight
                                              : (got_tm ? static_cast<int>(tm.tmWeight) : 0);
  // GDI CreateFontIndirectW selects discrete GDI faces, not continuous variable axes.
  result.is_variable_font = false;
  result.is_synthetic_bold =
      ((dw_sims & DWRITE_FONT_SIMULATIONS_BOLD) != 0) ||
      (got_dw_from_gdi && got_tm && static_cast<int>(tm.tmWeight) > dw_native_weight + 50);
  result.is_synthetic_italic =
      ((dw_sims & DWRITE_FONT_SIMULATIONS_OBLIQUE) != 0) ||
      (options.italic && got_dw_from_gdi && !dw_native_italic && got_tm && tm.tmItalic != 0);
  result.resolved_italic =
      dw_native_italic || result.is_synthetic_italic || (got_tm && tm.tmItalic != 0);
  result.is_family_fallback = is_family_fallback;
  result.is_weight_approximated =
      (result.resolved_weight != requested_weight) || result.is_synthetic_bold;

  result.fallback_granularity = InspectWindowsGlyphFallback(
      factory, collection, result.resolved_family, requested_weight, options.italic,
      options.sample_text, result.glyph_fallback_families);
  result.is_glyph_fallback = !result.glyph_fallback_families.empty();
  result.is_fallback = result.is_family_fallback || result.is_weight_approximated ||
                       result.is_glyph_fallback || result.is_synthetic_bold ||
                       result.is_synthetic_italic;

  collection->Release();
  return result;
}

inline bool QueryWindowsFamilyCapabilities(const std::string& family_name,
                                           bool is_winui3,
                                           FontFamilyCapabilities& out_caps,
                                           std::vector<FontFaceInfo>& out_faces) {
  out_caps = FontFamilyCapabilities{};
  out_caps.backend = is_winui3 ? "DirectWrite/WinUI3" : "Win32/GDI";
  out_caps.requested_family = family_name;
  out_caps.fallback_granularity = FontFallbackGranularity::Unavailable;
  out_faces.clear();

  IDWriteFactory* factory = GetDirectWriteFactory();
  if (!factory) return false;
  IDWriteFontCollection* collection = GetSystemFontCollection(factory, false);
  if (!collection) return false;

  const std::wstring target = ResolveTargetFamilyName(collection, family_name, is_winui3);
  UINT32 family_index = 0;
  if (!FindFamilyIndex(collection, target, &family_index)) {
    collection->Release();
    return false;
  }

  IDWriteFontFamily* dw_family = nullptr;
  if (FAILED(collection->GetFontFamily(family_index, &dw_family)) || !dw_family) {
    collection->Release();
    return false;
  }

  const std::string canonical_family = ReadFontFamilyName(dw_family);
  const UINT32 font_count = dw_family->GetFontCount();
  std::vector<FontFaceInfo> faces;
  std::unordered_set<std::string> dedup;
  bool any_variable = false;
  int min_w = 1000;
  int max_w = 0;
  bool supports_italic = false;

  for (UINT32 i = 0; i < font_count; ++i) {
    IDWriteFont* dw_font = nullptr;
    if (FAILED(dw_family->GetFont(i, &dw_font)) || !dw_font) continue;
    // Skip DirectWrite-synthesized bold/oblique duplicates so capabilities
    // reflect true installed faces.
    if (dw_font->GetSimulations() != DWRITE_FONT_SIMULATIONS_NONE) {
      dw_font->Release();
      continue;
    }

    const int weight = static_cast<int>(dw_font->GetWeight());
    const bool is_italic = (dw_font->GetStyle() != DWRITE_FONT_STYLE_NORMAL);
    const std::string face_name = ReadFontFaceName(dw_font);
    const std::string ps_name = ReadFontPostScriptName(dw_font);
    int axis_min = weight;
    int axis_max = weight;
    // Classic Win32/GDI cannot continuously interpolate variable weight axes.
    const bool is_var =
        is_winui3 && ReadFontVariableWeightAxis(dw_font, &axis_min, &axis_max);
    dw_font->Release();

    const std::string key =
        std::to_string(weight) + "|" + (is_italic ? "1" : "0") + "|" + face_name + "|" + ps_name;
    if (!dedup.insert(key).second) continue;

    FontFaceInfo info;
    info.is_available = true;
    info.family_name = canonical_family;
    info.face_name = face_name.empty() ? ps_name : face_name;
    info.postscript_name = ps_name;
    info.weight = weight;
    info.italic = is_italic;
    info.is_variable = is_var;
    info.min_weight = is_var ? axis_min : weight;
    info.max_weight = is_var ? axis_max : weight;

    if (is_var) {
      any_variable = true;
      min_w = (std::min)(min_w, axis_min);
      max_w = (std::max)(max_w, axis_max);
    } else if (weight > 0) {
      min_w = (std::min)(min_w, weight);
      max_w = (std::max)(max_w, weight);
    }
    if (is_italic) {
      supports_italic = true;
    }
    faces.push_back(std::move(info));
  }

  dw_family->Release();

  std::vector<std::string> ignored_fb;
  const FontFallbackGranularity granularity =
      InspectWindowsGlyphFallback(factory, collection, canonical_family, 400, false, "", ignored_fb);
  collection->Release();

  if (faces.empty()) {
    return false;
  }

  std::sort(faces.begin(), faces.end(), [](const FontFaceInfo& a, const FontFaceInfo& b) {
    if (a.weight != b.weight) return a.weight < b.weight;
    if (a.italic != b.italic) return !a.italic && b.italic;
    return a.face_name < b.face_name;
  });

  out_caps.is_available = true;
  out_caps.resolved_family = canonical_family;
  out_caps.is_variable_weight = any_variable;
  out_caps.weight_matching_mode = any_variable ? FontWeightMatchingMode::VariableAxis
                                               : FontWeightMatchingMode::DiscreteFaces;
  out_caps.min_weight = min_w <= max_w ? min_w : 0;
  out_caps.max_weight = min_w <= max_w ? max_w : 0;
  out_caps.supports_italic = supports_italic;
  out_caps.fallback_granularity = granularity;
  out_faces = std::move(faces);
  return true;
}

}  // namespace windows_font
}  // namespace nativeapi
