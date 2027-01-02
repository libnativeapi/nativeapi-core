// Views on WinUI 3: XAML controls in a XAML Island over the window. Compiled
// only with NATIVEAPI_ENABLE_WINUI3; see view_winui3_windows.h for the shape.

// clang-format off
#include <windows.h>
#include <combaseapi.h>
#include "gdiplus_compat.h"
#include <d3d11.h>
#include <dwrite_1.h>
#include <dxgi.h>
#include <dwmapi.h>
// clang-format on
#undef GetCurrentTime

#pragma comment(lib, "d3d11.lib")

#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <unordered_map>
#include <vector>

#include <winrt/Microsoft.Graphics.DirectX.h>
#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.h>

#include "../../foundation/font_runtime_state.h"
#include "../../foundation/dispatcher.h"
#include "../../foundation/keyboard.h"
#include "../../foundation/log.h"
#if !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) && !defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
#include "../../screen_capturer.h"
#endif
#include "../../screen_capture_backend.h"
#include "application_theme_windows.h"
#include "image_windows.h"
#include "view_internal_windows.h"
#include "view_winui3_windows.h"
#include "window_message_dispatcher.h"
#include "winui3_perf_windows.h"
#include "winui3_runtime_windows.h"
#include "winui3_textfield_theme_helper.h"

namespace nativeapi {

namespace detail {
void RefreshWindowFocusPolicy(HWND hwnd);
void InvalidateViewTextMetricsCache();
void InvalidateViewFeatureSupportCache();
}  // namespace detail

namespace {

namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
namespace D = winrt::Microsoft::UI::Dispatching;
namespace H = X::Hosting;
namespace M = X::Media;
using winrt::Windows::Foundation::IInspectable;

// What an element is, recorded on its Tag so a view can tell from the element
// alone (View(NativeControl) hands over only a pointer).
const wchar_t* const kContainerTag = L"nativeapi.Container";
const wchar_t* const kLabelTag = L"nativeapi.Label";
const wchar_t* const kButtonTag = L"nativeapi.Button";
const wchar_t* const kTextFieldTag = L"nativeapi.TextField";
const wchar_t* const kImageViewTag = L"nativeapi.ImageView";
const wchar_t* const kProgressBarTag = L"nativeapi.ProgressBar";
const wchar_t* const kSeparatorHorizontalTag = L"nativeapi.Separator.H";
const wchar_t* const kSeparatorVerticalTag = L"nativeapi.Separator.V";

// Windows.UI.Composition.Compositor requires a system DispatcherQueue on the
// calling thread (separate from WinUI 3's Microsoft.UI.Dispatching queue).
void EnsureWindowsSystemDispatcherQueue() {
  if (winrt::Windows::System::DispatcherQueue::GetForCurrentThread()) {
    return;
  }
  struct DispatcherQueueOptions {
    DWORD dwSize;
    int threadType;
    int apartmentType;
  };
  using CreateDispatcherQueueControllerFn =
      HRESULT(WINAPI*)(DispatcherQueueOptions, void**);
  HMODULE mod = LoadLibraryW(L"CoreMessaging.dll");
  if (!mod) return;
  auto create_fn = reinterpret_cast<CreateDispatcherQueueControllerFn>(
      GetProcAddress(mod, "CreateDispatcherQueueController"));
  if (!create_fn) return;
  thread_local void* controller = nullptr;
  if (!controller) {
    DispatcherQueueOptions opts{sizeof(DispatcherQueueOptions), /*DQTYPE_THREAD_CURRENT*/ 2,
                                /*DQTAT_COM_NONE*/ 0};
    create_fn(opts, &controller);
  }
}

// Forward declaration (defined after XamlView::State).
void MarkTransparentWinUI3RootsDirty();

// Custom SystemBackdrop that replaces DesktopWindowXamlSource's default opaque
// theme backdrop with a fully transparent CompositionColorBrush so floating
// panels composite per-pixel over the Windows desktop.
struct TransparentSystemBackdrop
    : winrt::Microsoft::UI::Xaml::Media::SystemBackdropT<TransparentSystemBackdrop> {
  winrt::Windows::UI::Composition::Compositor compositor{nullptr};
  winrt::Windows::UI::Composition::CompositionColorBrush brush{nullptr};

  void OnTargetConnected(
      winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop const& target,
      winrt::Microsoft::UI::Xaml::XamlRoot const& xamlRoot) {
    winrt::Microsoft::UI::Xaml::Media::SystemBackdropT<TransparentSystemBackdrop>::
        OnTargetConnected(target, xamlRoot);
    EnsureWindowsSystemDispatcherQueue();
    if (!compositor) {
      compositor = winrt::Windows::UI::Composition::Compositor();
    }
    if (!brush) {
      brush = compositor.CreateColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0});
    }
    target.SystemBackdrop(brush);
    MarkTransparentWinUI3RootsDirty();
    XamlView::FlushRoots();
  }

  void OnTargetDisconnected(
      winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop const& target) {
    winrt::Microsoft::UI::Xaml::Media::SystemBackdropT<TransparentSystemBackdrop>::
        OnTargetDisconnected(target);
    if (target) {
      target.SystemBackdrop(nullptr);
    }
    if (brush) {
      brush.Close();
      brush = nullptr;
    }
    if (compositor) {
      compositor.Close();
      compositor = nullptr;
    }
  }
};

X::FrameworkElement FindDescendantByName(X::DependencyObject const& root,
                                         winrt::hstring const& name,
                                         int depth = 0) {
  if (!root || depth > 8) return nullptr;
  if (auto fe = root.try_as<X::FrameworkElement>(); fe && fe.Name() == name) {
    return fe;
  }
  const int32_t count = M::VisualTreeHelper::GetChildrenCount(root);
  for (int32_t i = 0; i < count; ++i) {
    if (auto found = FindDescendantByName(M::VisualTreeHelper::GetChild(root, i), name, depth + 1)) {
      return found;
    }
  }
  return nullptr;
}

int64_t InvalidateSubtree(X::DependencyObject const& root, int depth = 0) {
  if (!root || depth > 32) return 0;
  int64_t visited = 1;
  if (auto ui = root.try_as<X::UIElement>()) {
    ui.InvalidateMeasure();
    ui.InvalidateArrange();
  }
  const int32_t visual_count = M::VisualTreeHelper::GetChildrenCount(root);
  if (visual_count > 0) {
    for (int32_t i = 0; i < visual_count; ++i) {
      visited += InvalidateSubtree(M::VisualTreeHelper::GetChild(root, i), depth + 1);
    }
    return visited;
  }
  if (auto panel = root.try_as<C::Panel>()) {
    for (auto const& child : panel.Children()) {
      visited += InvalidateSubtree(child, depth + 1);
    }
  } else if (auto border = root.try_as<C::Border>()) {
    visited += InvalidateSubtree(border.Child(), depth + 1);
  } else if (auto sv = root.try_as<C::ScrollViewer>()) {
    if (auto content_obj = sv.Content()) {
      if (auto content = content_obj.try_as<X::DependencyObject>()) {
        visited += InvalidateSubtree(content, depth + 1);
      }
    }
  }
  return visited;
}

X::Shapes::Path FindChildShapePath(X::DependencyObject const& root,
                                   bool require_fill = false,
                                   int depth = 0) {
  if (!root || depth > 6) return nullptr;
  if (auto path = root.try_as<X::Shapes::Path>()) {
    if (!require_fill || path.Fill() != nullptr) {
      return path;
    }
    return nullptr;
  }
  if (auto panel = root.try_as<C::Panel>()) {
    for (auto const& child : panel.Children()) {
      if (auto found = FindChildShapePath(child, require_fill, depth + 1)) {
        return found;
      }
    }
    return nullptr;
  }
  if (auto border = root.try_as<C::Border>()) {
    return FindChildShapePath(border.Child(), require_fill, depth + 1);
  }
  return nullptr;
}

void Log(const char* where, const winrt::hresult_error& error) {
  NATIVEAPI_LOG_WARN("View", "WinUI3 view (" << where << ", hr=0x" << std::hex
                                             << static_cast<uint32_t>(error.code().value) << std::dec
                                             << "): " << winrt::to_string(error.message()));
}

// Runs `body`, turning a WinRT failure into a diagnostic: the public API does
// not throw, and a view keeps working on whatever did succeed.
template <typename Body>
void Guard(const char* where, Body&& body) {
  try {
    body();
  } catch (const winrt::hresult_error& error) {
    Log(where, error);
  } catch (...) {
    NATIVEAPI_LOG_WARN("View", "WinUI3 view (" << where << "): unexpected exception");
  }
}

winrt::hstring ToHString(const std::string& text) {
  return winrt::to_hstring(text);
}

uint32_t PackRgba(Color color) {
  return (static_cast<uint32_t>(color.a) << 24) | (static_cast<uint32_t>(color.r) << 16) |
         (static_cast<uint32_t>(color.g) << 8) | static_cast<uint32_t>(color.b);
}

struct BrushCache;
thread_local BrushCache* g_brush_cache = nullptr;

struct BrushCache {
  std::unordered_map<uint32_t, M::SolidColorBrush> entries;

  BrushCache() { g_brush_cache = this; }
  ~BrushCache() {
    g_brush_cache = nullptr;
    if (entries.empty()) return;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      for (auto& [key, brush] : entries) {
        (void)winrt::detach_abi(brush);
      }
    }
    entries.clear();
  }
};

M::SolidColorBrush Brush(Color color) {
  thread_local BrushCache cache;
  const uint32_t key = PackRgba(color);
  if (auto it = cache.entries.find(key); it != cache.entries.end()) {
    return it->second;
  }
  if (cache.entries.size() >= 512) {
    cache.entries.clear();
  }
  M::SolidColorBrush brush(winrt::Windows::UI::Color{color.a, color.r, color.g, color.b});
  cache.entries.emplace(key, brush);
  return brush;
}

bool IsWinUI3HighContrastActive() {
  HIGHCONTRASTW hc{};
  hc.cbSize = sizeof(hc);
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) != FALSE) {
    return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
  }
  return false;
}

bool ExtractWinUI3ResourceColor(IInspectable const& obj, Color& out_color) {
  if (!obj) {
    return false;
  }
  if (auto brush = obj.try_as<M::SolidColorBrush>()) {
    const auto c = brush.Color();
    const double clamped = (std::clamp)(brush.Opacity(), 0.0, 1.0);
    const long alpha = std::lround(static_cast<double>(c.A) * clamped);
    out_color = Color::FromRGBA(
        c.R, c.G, c.B, static_cast<unsigned char>((std::clamp)(alpha, 0L, 255L)));
    return true;
  }
  if (auto raw = obj.try_as<winrt::Windows::UI::Color>()) {
    out_color = Color::FromRGBA(raw->R, raw->G, raw->B, raw->A);
    return true;
  }
  return false;
}

bool LookupWinUI3ThemeResourceColor(X::ResourceDictionary const& dict,
                                    winrt::hstring const& theme_key,
                                    winrt::hstring const& resource_key,
                                    Color& out_color,
                                    int depth = 0) {
  if (!dict || depth > 8) {
    return false;
  }
  if (auto themes = dict.ThemeDictionaries()) {
    if (auto theme_obj = themes.TryLookup(winrt::box_value(theme_key))) {
      if (auto theme_dict = theme_obj.try_as<X::ResourceDictionary>()) {
        if (auto found = theme_dict.TryLookup(winrt::box_value(resource_key))) {
          if (ExtractWinUI3ResourceColor(found, out_color)) {
            return true;
          }
        }
      }
    }
  }
  if (auto merged = dict.MergedDictionaries()) {
    const uint32_t count = merged.Size();
    for (uint32_t i = count; i > 0; --i) {
      if (LookupWinUI3ThemeResourceColor(merged.GetAt(i - 1), theme_key, resource_key, out_color,
                                         depth + 1)) {
        return true;
      }
    }
  }
  return false;
}

std::optional<Color> LookupAppPlaceholderColor(X::ResourceDictionary const& app_resources,
                                               bool is_dark,
                                               const wchar_t* const* keys,
                                               size_t key_count) {
  if (!app_resources) {
    return std::nullopt;
  }
  const winrt::hstring primary_theme(is_dark ? L"Dark" : L"Light");
  const winrt::hstring secondary_theme(is_dark ? L"Default" : L"");
  for (size_t i = 0; i < key_count; ++i) {
    const winrt::hstring key(keys[i]);
    Color resolved{};
    if (LookupWinUI3ThemeResourceColor(app_resources, primary_theme, key, resolved)) {
      return resolved;
    }
    if (!secondary_theme.empty() &&
        LookupWinUI3ThemeResourceColor(app_resources, secondary_theme, key, resolved)) {
      return resolved;
    }
  }
  return std::nullopt;
}

winui3_textfield_theme::PlaceholderPalette ResolveWinUI3PlaceholderPalette(bool is_dark) {
  X::ResourceDictionary app_resources{nullptr};
  if (auto app = X::Application::Current()) {
    app_resources = app.Resources();
  }
  static const wchar_t* const kNormalKeys[] = {
      L"TextControlPlaceholderForeground",
      L"TextFillColorSecondaryBrush",
      L"TextFillColorSecondary",
  };
  static const wchar_t* const kPointerOverKeys[] = {
      L"TextControlPlaceholderForegroundPointerOver",
      L"TextControlPlaceholderForeground",
      L"TextFillColorSecondaryBrush",
      L"TextFillColorSecondary",
  };
  static const wchar_t* const kFocusedKeys[] = {
      L"TextControlPlaceholderForegroundFocused",
      L"TextFillColorTertiaryBrush",
      L"TextFillColorTertiary",
  };
  static const wchar_t* const kDisabledKeys[] = {
      L"TextControlPlaceholderForegroundDisabled",
      L"TextFillColorDisabledBrush",
      L"TextFillColorDisabled",
  };
  return winui3_textfield_theme::ResolvePlaceholderPalette(
      is_dark,
      LookupAppPlaceholderColor(app_resources, is_dark, kNormalKeys, std::size(kNormalKeys)),
      LookupAppPlaceholderColor(app_resources, is_dark, kPointerOverKeys,
                                std::size(kPointerOverKeys)),
      LookupAppPlaceholderColor(app_resources, is_dark, kFocusedKeys, std::size(kFocusedKeys)),
      LookupAppPlaceholderColor(app_resources, is_dark, kDisabledKeys, std::size(kDisabledKeys)));
}

void InstallControlPlaceholderThemeDictionaries(C::Control const& control) {
  if (!control) {
    return;
  }
  auto res = control.Resources();
  if (!res) {
    return;
  }
  auto themes = res.ThemeDictionaries();
  if (!themes) {
    return;
  }
  const auto dark_palette = ResolveWinUI3PlaceholderPalette(/*is_dark=*/true);
  const auto light_palette = ResolveWinUI3PlaceholderPalette(/*is_dark=*/false);
  auto make_dict = [](const winui3_textfield_theme::PlaceholderPalette& p) {
    X::ResourceDictionary dict;
    dict.Insert(winrt::box_value(winrt::hstring(L"TextControlPlaceholderForeground")),
                Brush(p.normal));
    dict.Insert(winrt::box_value(winrt::hstring(L"TextControlPlaceholderForegroundPointerOver")),
                Brush(p.pointer_over));
    dict.Insert(winrt::box_value(winrt::hstring(L"TextControlPlaceholderForegroundFocused")),
                Brush(p.focused));
    dict.Insert(winrt::box_value(winrt::hstring(L"TextControlPlaceholderForegroundDisabled")),
                Brush(p.disabled));
    return dict;
  };
  // Populate only "Dark" and "Light" (never "Default") so Windows High Contrast
  // mode continues to fall through cleanly to Application.Resources "HighContrast".
  themes.Insert(winrt::box_value(winrt::hstring(L"Dark")), make_dict(dark_palette));
  themes.Insert(winrt::box_value(winrt::hstring(L"Light")), make_dict(light_palette));
}

void RemoveControlPlaceholderThemeDictionaries(C::Control const& control) {
  if (!control) {
    return;
  }
  auto res = control.Resources();
  if (!res) {
    return;
  }
  auto themes = res.ThemeDictionaries();
  if (!themes) {
    return;
  }
  for (const wchar_t* key : {L"Dark", L"Light"}) {
    auto boxed = winrt::box_value(winrt::hstring(key));
    if (themes.HasKey(boxed)) {
      themes.Remove(boxed);
    }
  }
}

struct CachedImageBitmap {
  std::weak_ptr<Image> owner;
  M::Imaging::WriteableBitmap bitmap{nullptr};
};

struct ImageBitmapCache;
thread_local ImageBitmapCache* g_image_bitmap_cache = nullptr;

struct ImageBitmapCache {
  static constexpr size_t kMaxEntries = 64;
  static constexpr UINT kMaxCachedDimension = 256;
  std::unordered_map<const Image*, CachedImageBitmap> entries;

  ImageBitmapCache() { g_image_bitmap_cache = this; }
  ~ImageBitmapCache() {
    g_image_bitmap_cache = nullptr;
    if (entries.empty()) return;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      for (auto& [key, entry] : entries) {
        (void)winrt::detach_abi(entry.bitmap);
      }
    }
    entries.clear();
  }
};

M::Imaging::WriteableBitmap LookupCachedImageBitmap(const std::shared_ptr<Image>& image) {
  if (!image || !g_image_bitmap_cache) {
    return nullptr;
  }
  auto& entries = g_image_bitmap_cache->entries;
  auto it = entries.find(image.get());
  if (it == entries.end()) {
    return nullptr;
  }
  if (it->second.owner.lock() == image) {
    return it->second.bitmap;
  }
  entries.erase(it);
  return nullptr;
}

void StoreCachedImageBitmap(const std::shared_ptr<Image>& image,
                            const M::Imaging::WriteableBitmap& bitmap,
                            UINT width,
                            UINT height) {
  if (!image || !bitmap || width > ImageBitmapCache::kMaxCachedDimension ||
      height > ImageBitmapCache::kMaxCachedDimension) {
    return;
  }
  thread_local ImageBitmapCache cache;
  auto& entries = cache.entries;
  if (entries.size() >= ImageBitmapCache::kMaxEntries) {
    for (auto it = entries.begin(); it != entries.end();) {
      if (it->second.owner.expired()) {
        it = entries.erase(it);
      } else {
        ++it;
      }
    }
    if (entries.size() >= ImageBitmapCache::kMaxEntries) {
      entries.clear();
    }
  }
  entries.insert_or_assign(image.get(), CachedImageBitmap{image, bitmap});
}

bool IsWindowsSystemUIFont(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "-apple-system" ||
         family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
         family == "Segoe UI" || family == "Segoe UI Variable" ||
         family == "Segoe UI Variable Text" || family == "SF Pro" || family == "SF Pro Text" ||
         family == "SF Pro Display" || family == ".AppleSystemUIFont";
}

winrt::hstring ResolveCustomWinUI3FontName(const std::string& family) {
  if (family == "monospace" || family == "ui-monospace" || family == "SF Mono" ||
      family == "Menlo") {
    return L"Consolas";
  }
  if (family == "serif" || family == "ui-serif" || family == "New York") {
    return L"Georgia";
  }
  return ToHString(family);
}

// MaxHeight silently expands explicit line heights that are shorter than
// the font's natural line. Keep the measuring and mounted blocks in sync.
void ApplyLineHeight(const C::TextBlock& block, double height) {
  if (height == 0.0) {
    block.ClearValue(C::TextBlock::LineHeightProperty());
    block.ClearValue(C::TextBlock::LineStackingStrategyProperty());
    return;
  }
  block.LineHeight(height);
  block.LineStackingStrategy(X::LineStackingStrategy::BaselineToBaseline);
}

struct MeasureTextBlockCache;
thread_local MeasureTextBlockCache* g_measure_text_cache = nullptr;

struct MeasureTextBlockCache {
  uint64_t font_epoch = 0;
  C::TextBlock tb{nullptr};
  bool has_custom_family = false;
  std::string last_family;
  double last_font_size = -1.0;
  int last_font_weight = -1;
  bool last_italic = false;
  int32_t last_char_spacing = 0;
  double last_line_height = 0.0;
  bool has_line_height = false;
  int last_line_limit = -1;
  bool last_wrap = false;
  X::TextTrimming last_trimming = X::TextTrimming::None;

  MeasureTextBlockCache() { g_measure_text_cache = this; }
  ~MeasureTextBlockCache() {
    g_measure_text_cache = nullptr;
    if (!tb) return;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      (void)winrt::detach_abi(tb);
    }
    tb = nullptr;
  }

  void Clear() {
    font_epoch = 0;
    tb = nullptr;
    has_custom_family = false;
    last_family.clear();
    last_font_size = -1.0;
    last_font_weight = -1;
    last_italic = false;
    last_char_spacing = 0;
    last_line_height = 0.0;
    has_line_height = false;
    last_line_limit = -1;
    last_wrap = false;
    last_trimming = X::TextTrimming::None;
  }
};

MeasureTextBlockCache& EnsureMeasureTextBlockCache() {
  thread_local MeasureTextBlockCache cache;
  const uint64_t current_epoch = detail::GetFontCacheEpoch();
  if (cache.font_epoch != current_epoch) {
    cache.Clear();
    cache.font_epoch = current_epoch;
  }
  if (!cache.tb) {
    cache.tb = C::TextBlock();
    cache.tb.TextTrimming(X::TextTrimming::None);
    cache.tb.IsTextSelectionEnabled(false);
    cache.last_trimming = X::TextTrimming::None;
  }
  return cache;
}

void ConfigureMeasureTextBlock(MeasureTextBlockCache& cache,
                               const TextMeasureOptions& options,
                               bool wrap,
                               int line_limit,
                               X::TextTrimming trimming,
                               double explicit_line_height = 0.0) {
  auto& tb = cache.tb;
  const bool custom_family = !IsWindowsSystemUIFont(options.font_family);
  if (custom_family != cache.has_custom_family ||
      (custom_family && options.font_family != cache.last_family)) {
    if (custom_family) {
      tb.FontFamily(M::FontFamily(ResolveCustomWinUI3FontName(options.font_family)));
      cache.last_family = options.font_family;
    } else {
      tb.ClearValue(C::TextBlock::FontFamilyProperty());
      cache.last_family.clear();
    }
    cache.has_custom_family = custom_family;
  }

  const double base_size = options.font_size > 0.0 ? options.font_size : 14.0;
  if (base_size != cache.last_font_size) {
    tb.FontSize(base_size);
    cache.last_font_size = base_size;
  }

  const int weight = options.font_weight > 0 ? (std::clamp)(options.font_weight, 100, 900) : 400;
  if (weight != cache.last_font_weight) {
    tb.FontWeight(winrt::Windows::UI::Text::FontWeight{static_cast<uint16_t>(weight)});
    cache.last_font_weight = weight;
  }

  if (options.italic != cache.last_italic) {
    tb.FontStyle(options.italic ? winrt::Windows::UI::Text::FontStyle::Italic
                                : winrt::Windows::UI::Text::FontStyle::Normal);
    cache.last_italic = options.italic;
  }

  // Only expand measurement for positive tracking; WinUI 3 TextBlock line
  // breaking under TextWrapping::Wrap still needs the untracked advance width
  // when CharacterSpacing is negative (e.g. tightened dialog headings).
  const int32_t char_spacing =
      options.tracking > 0.0
          ? static_cast<int32_t>(std::lround(options.tracking * 1000.0 / base_size))
          : 0;
  if (char_spacing != cache.last_char_spacing) {
    tb.CharacterSpacing(char_spacing);
    cache.last_char_spacing = char_spacing;
  }

  const bool want_line_height = explicit_line_height > 0.0 || options.line_spacing != 0.0;
  const double line_height =
      want_line_height
          ? (std::max)(1.0, (explicit_line_height > 0.0 ? explicit_line_height : base_size * 1.25) +
                                options.line_spacing)
          : 0.0;
  if (want_line_height != cache.has_line_height ||
      (want_line_height && line_height != cache.last_line_height)) {
    ApplyLineHeight(tb, line_height);
    cache.last_line_height = line_height;
    cache.has_line_height = want_line_height;
  }

  const int limit = line_limit > 0 ? line_limit : 0;
  if (limit != cache.last_line_limit) {
    tb.MaxLines(limit);
    cache.last_line_limit = limit;
  }

  if (wrap != cache.last_wrap) {
    tb.TextWrapping(wrap ? X::TextWrapping::Wrap : X::TextWrapping::NoWrap);
    cache.last_wrap = wrap;
  }

  if (trimming != cache.last_trimming) {
    tb.TextTrimming(trimming);
    cache.last_trimming = trimming;
  }
}

bool DoesWinUI3TextOverflow(const std::string& text,
                            const TextMeasureOptions& options,
                            double explicit_line_height = 0.0) {
  if (text.empty() || options.line_limit <= 0) return false;
  if (TextContainsNewline(text)) return true;
  if (options.max_width <= 0.0) return false;
  if (!D::DispatcherQueue::GetForCurrentThread()) return false;
  auto& cache = EnsureMeasureTextBlockCache();
  const float inf = std::numeric_limits<float>::infinity();
  const auto htext = ToHString(text);
  if (options.line_limit == 1) {
    ConfigureMeasureTextBlock(cache, options, /*wrap=*/false, /*line_limit=*/0,
                              X::TextTrimming::None, explicit_line_height);
    cache.tb.Text(htext);
    cache.tb.Measure(winrt::Windows::Foundation::Size{inf, inf});
    return static_cast<double>(cache.tb.DesiredSize().Width) > options.max_width + 1e-3;
  }
  const float avail_w = static_cast<float>(options.max_width);
  ConfigureMeasureTextBlock(cache, options, /*wrap=*/true, /*line_limit=*/0, X::TextTrimming::None,
                            explicit_line_height);
  cache.tb.Text(htext);
  cache.tb.Measure(winrt::Windows::Foundation::Size{avail_w, inf});
  const double h_unlim = static_cast<double>(cache.tb.DesiredSize().Height);

  ConfigureMeasureTextBlock(cache, options, /*wrap=*/true, options.line_limit,
                            X::TextTrimming::None, explicit_line_height);
  cache.tb.Measure(winrt::Windows::Foundation::Size{avail_w, inf});
  const double h_lim = static_cast<double>(cache.tb.DesiredSize().Height);
  return h_unlim > h_lim + 0.5;
}

TextTruncationResult TruncateWinUI3Text(const std::string& text,
                                        const TextMeasureOptions& options,
                                        double measure_width,
                                        double explicit_line_height = 0.0) {
  if (text.empty() || options.line_limit <= 0) {
    return {text, false};
  }
  if (!D::DispatcherQueue::GetForCurrentThread()) {
    return {text, false};
  }
  auto& cache = EnsureMeasureTextBlockCache();
  const float inf = std::numeric_limits<float>::infinity();
  auto measure_single = [&](const std::string& candidate) -> double {
    if (candidate.empty()) return 0.0;
    ConfigureMeasureTextBlock(cache, options, /*wrap=*/false, /*line_limit=*/0,
                              X::TextTrimming::None, explicit_line_height);
    cache.tb.Text(ToHString(candidate));
    cache.tb.Measure(winrt::Windows::Foundation::Size{inf, inf});
    return (std::max)(0.0, static_cast<double>(cache.tb.DesiredSize().Width));
  };
  return TruncateMultilineUtf8(text, measure_width, options.line_limit, options.truncation_mode,
                               measure_single);
}

struct __declspec(uuid("FAB19398-6D19-4D8A-B752-8F096C396069"))
    INativeCompositorInterop : IUnknown {
  virtual HRESULT __stdcall CreateGraphicsDevice(IUnknown* renderingDevice, void** result) = 0;
};

struct __declspec(uuid("2D6355C2-AD57-4EAE-92E4-4C3EFF65D578"))
    INativeCompositionDrawingSurfaceInterop : IUnknown {
  virtual HRESULT __stdcall BeginDraw(const RECT* updateRect,
                                      REFIID iid,
                                      void** updateObject,
                                      POINT* updateOffset) = 0;
  virtual HRESULT __stdcall EndDraw() = 0;
  virtual HRESULT __stdcall Resize(SIZE sizePixels) = 0;
  virtual HRESULT __stdcall Scroll(const RECT* scrollRect,
                                   const RECT* clipRect,
                                   int offsetX,
                                   int offsetY) = 0;
  virtual HRESULT __stdcall ResumeDraw() = 0;
  virtual HRESULT __stdcall SuspendDraw() = 0;
};

struct RoundedShadowMaskCache;
thread_local RoundedShadowMaskCache* g_rounded_shadow_mask_cache = nullptr;

// Microsoft.UI.Composition.DropShadow.Mask ignores CompositionVisualSurface;
// it requires a Shape/TextBlock/Image alpha mask or a CompositionDrawingSurface
// (optionally wrapped in CompositionNineGridBrush). We draw one 66x66 white
// rounded-rect alpha mask (corner radius 32, 2px stretchable center) into a
// shared CompositionDrawingSurface per Compositor and 9-grid scale its corners
// to each view's exact corner radius.
struct RoundedShadowMaskCache {
  static constexpr int kMaskSize = 66;
  static constexpr float kMaskRadius = 32.0f;

  winrt::Microsoft::UI::Composition::Compositor compositor{nullptr};
  winrt::com_ptr<ID3D11Device> d3d_device;
  winrt::com_ptr<ID3D11DeviceContext> d3d_context;
  winrt::Microsoft::UI::Composition::CompositionGraphicsDevice graphics_device{nullptr};
  winrt::Microsoft::UI::Composition::CompositionDrawingSurface surface{nullptr};
  winrt::Microsoft::UI::Composition::CompositionSurfaceBrush brush{nullptr};

  RoundedShadowMaskCache() { g_rounded_shadow_mask_cache = this; }
  ~RoundedShadowMaskCache() {
    g_rounded_shadow_mask_cache = nullptr;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      if (brush) (void)winrt::detach_abi(brush);
      if (surface) (void)winrt::detach_abi(surface);
      if (graphics_device) (void)winrt::detach_abi(graphics_device);
      if (compositor) (void)winrt::detach_abi(compositor);
      (void)d3d_context.detach();
      (void)d3d_device.detach();
      return;
    }
    Clear();
  }

  void Clear() {
    if (brush) {
      brush.Surface(nullptr);
      brush.Close();
      brush = nullptr;
    }
    surface = nullptr;
    if (graphics_device) {
      graphics_device.Close();
      graphics_device = nullptr;
    }
    compositor = nullptr;
    d3d_context = nullptr;
    d3d_device = nullptr;
  }

  winrt::Microsoft::UI::Composition::CompositionSurfaceBrush GetBrush(
      const winrt::Microsoft::UI::Composition::Compositor& target) {
    if (!target) return nullptr;
    if (brush && compositor == target) {
      return brush;
    }
    Clear();

    winrt::com_ptr<ID3D11Device> dev;
    winrt::com_ptr<ID3D11DeviceContext> ctx;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                   D3D11_SDK_VERSION, dev.put(), nullptr, ctx.put());
    if (FAILED(hr)) {
      hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0,
                             D3D11_SDK_VERSION, dev.put(), nullptr, ctx.put());
    }
    if (FAILED(hr) || !dev || !ctx) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 rounded shadow mask D3D11CreateDevice failed: hr=0x"
                                     << std::hex << static_cast<uint32_t>(hr) << std::dec);
      return nullptr;
    }

    auto dxgi = dev.try_as<IDXGIDevice>();
    auto comp_interop = target.try_as<INativeCompositorInterop>();
    if (!dxgi || !comp_interop) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 rounded shadow mask missing DXGI/Compositor interop");
      return nullptr;
    }

    void* raw_gfx = nullptr;
    hr = comp_interop->CreateGraphicsDevice(dxgi.get(), &raw_gfx);
    if (FAILED(hr) || !raw_gfx) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 CreateGraphicsDevice failed: hr=0x"
                                     << std::hex << static_cast<uint32_t>(hr) << std::dec);
      return nullptr;
    }
    winrt::Microsoft::UI::Composition::CompositionGraphicsDevice gfx{nullptr};
    winrt::attach_abi(gfx, raw_gfx);

    auto draw_surface = gfx.CreateDrawingSurface(
        winrt::Windows::Foundation::Size{static_cast<float>(kMaskSize),
                                         static_cast<float>(kMaskSize)},
        winrt::Microsoft::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
        winrt::Microsoft::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
    auto surf_interop = draw_surface.try_as<INativeCompositionDrawingSurfaceInterop>();
    if (!surf_interop) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 rounded shadow mask missing DrawingSurface interop");
      return nullptr;
    }

    std::vector<uint8_t> pixels(static_cast<size_t>(kMaskSize) * kMaskSize * 4, 0);
    const float lo = kMaskRadius;
    const float hi = static_cast<float>(kMaskSize) - kMaskRadius;
    for (int y = 0; y < kMaskSize; ++y) {
      const float py = static_cast<float>(y) + 0.5f;
      const float dy = (std::max)(0.0f, (std::max)(lo - py, py - hi));
      for (int x = 0; x < kMaskSize; ++x) {
        const float px = static_cast<float>(x) + 0.5f;
        const float dx = (std::max)(0.0f, (std::max)(lo - px, px - hi));
        const float dist = std::sqrt(dx * dx + dy * dy);
        const float coverage = (std::clamp)(kMaskRadius - dist + 0.5f, 0.0f, 1.0f);
        const uint8_t a = static_cast<uint8_t>(std::lround(coverage * 255.0f));
        const size_t idx = (static_cast<size_t>(y) * kMaskSize + static_cast<size_t>(x)) * 4;
        pixels[idx + 0] = a;
        pixels[idx + 1] = a;
        pixels[idx + 2] = a;
        pixels[idx + 3] = a;
      }
    }

    winrt::com_ptr<IDXGISurface> dxgi_surface;
    POINT offset{};
    hr = surf_interop->BeginDraw(nullptr, __uuidof(IDXGISurface), dxgi_surface.put_void(), &offset);
    if (FAILED(hr) || !dxgi_surface) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 rounded shadow mask BeginDraw failed: hr=0x"
                                     << std::hex << static_cast<uint32_t>(hr) << std::dec);
      return nullptr;
    }
    auto tex = dxgi_surface.try_as<ID3D11Texture2D>();
    if (tex) {
      D3D11_BOX box{static_cast<UINT>(offset.x),
                    static_cast<UINT>(offset.y),
                    0,
                    static_cast<UINT>(offset.x + kMaskSize),
                    static_cast<UINT>(offset.y + kMaskSize),
                    1};
      ctx->UpdateSubresource(tex.get(), 0, &box, pixels.data(), kMaskSize * 4, 0);
      ctx->Flush();
    }
    const HRESULT end_hr = surf_interop->EndDraw();
    if (!tex || FAILED(end_hr)) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 rounded shadow mask EndDraw failed: hr=0x"
                                     << std::hex << static_cast<uint32_t>(end_hr) << std::dec);
      return nullptr;
    }

    auto surface_brush = target.CreateSurfaceBrush(draw_surface);
    surface_brush.Stretch(winrt::Microsoft::UI::Composition::CompositionStretch::Fill);

    compositor = target;
    d3d_device = std::move(dev);
    d3d_context = std::move(ctx);
    graphics_device = std::move(gfx);
    surface = std::move(draw_surface);
    brush = surface_brush;
    return brush;
  }
};

winrt::Microsoft::UI::Composition::CompositionSurfaceBrush GetRoundedShadowMaskBrush(
    const winrt::Microsoft::UI::Composition::Compositor& compositor) {
  thread_local RoundedShadowMaskCache cache;
  return cache.GetBrush(compositor);
}

struct CursorCache;
thread_local CursorCache* g_cursor_cache = nullptr;

struct CursorCache {
  std::unordered_map<int, winrt::Microsoft::UI::Input::InputSystemCursor> entries;

  CursorCache() { g_cursor_cache = this; }
  ~CursorCache() {
    g_cursor_cache = nullptr;
    if (entries.empty()) return;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      for (auto& [key, cursor] : entries) {
        (void)winrt::detach_abi(cursor);
      }
    }
    entries.clear();
  }
};

winrt::Microsoft::UI::Input::InputSystemCursor CachedSystemCursor(
    winrt::Microsoft::UI::Input::InputSystemCursorShape shape) {
  thread_local CursorCache cache;
  const int key = static_cast<int>(shape);
  if (auto it = cache.entries.find(key); it != cache.entries.end()) {
    return it->second;
  }
  auto cursor = winrt::Microsoft::UI::Input::InputSystemCursor::Create(shape);
  cache.entries.emplace(key, cursor);
  return cursor;
}

void ClearWinUI3Caches() {
  if (g_brush_cache) {
    g_brush_cache->entries.clear();
  }
  if (g_cursor_cache) {
    g_cursor_cache->entries.clear();
  }
  if (g_image_bitmap_cache) {
    g_image_bitmap_cache->entries.clear();
  }
  if (g_measure_text_cache) {
    g_measure_text_cache->Clear();
  }
  if (g_rounded_shadow_mask_cache) {
    g_rounded_shadow_mask_cache->Clear();
  }
  XamlView::ReleaseControlMeasureResources();
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
  ClearWinUI3CanvasBrushCache();
#endif
}

X::TextAlignment ToXamlAlignment(TextAlignment alignment) {
  switch (alignment) {
    case TextAlignment::Center:
      return X::TextAlignment::Center;
    case TextAlignment::End:
      return X::TextAlignment::Right;
    case TextAlignment::Start:
    default:
      return X::TextAlignment::Left;
  }
}

ViewKind KindOf(const X::FrameworkElement& element) {
  if (!element) return ViewKind::Container;
  const auto tag = winrt::unbox_value_or<winrt::hstring>(element.Tag(), winrt::hstring());
  if (tag == kContainerTag) return ViewKind::Container;
  if (tag == kLabelTag) return ViewKind::Label;
  if (tag == kButtonTag) return ViewKind::Button;
  if (tag == kTextFieldTag) return ViewKind::TextField;
  if (tag == kImageViewTag) return ViewKind::ImageView;
  if (tag == kProgressBarTag) return ViewKind::ProgressBar;
  if (tag == kSeparatorHorizontalTag || tag == kSeparatorVerticalTag) return ViewKind::Separator;
  if (element.try_as<C::ToggleSwitch>()) return ViewKind::Toggle;
  if (element.try_as<C::CheckBox>()) return ViewKind::Checkbox;
  if (element.try_as<C::Slider>()) return ViewKind::Slider;
  if (element.try_as<C::ComboBox>()) return ViewKind::Picker;
  if (element.try_as<C::ProgressBar>()) return ViewKind::ProgressBar;
  if (element.try_as<C::ScrollViewer>()) return ViewKind::ScrollView;
  if (element.try_as<C::Grid>()) return ViewKind::Canvas;
  return ViewKind::Container;
}

// Canonical identity, for comparing two references to one object.
bool Same(const IInspectable& a, const IInspectable& b) {
  if (!a || !b) return false;
  return a.as<winrt::Windows::Foundation::IUnknown>() ==
         b.as<winrt::Windows::Foundation::IUnknown>();
}

// The process-wide default is read through View::GetDefaultBackend(); whether
// the runtime came up is per thread, like the runtime itself.
thread_local int g_runtime_state = 0;  // 0 unknown, 1 running, -1 failed
thread_local std::vector<XamlView::State*> g_root_views;
thread_local bool g_flush_pending = false;
thread_local winrt::event_token g_render_tick_token{};
thread_local HHOOK g_root_key_hook = nullptr;

static int CurrentWin32KeyModifiers() {
  uint32_t mods = 0;
  if (GetKeyState(VK_SHIFT) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Shift);
  if (GetKeyState(VK_CONTROL) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
  if (GetKeyState(VK_MENU) & 0x8000) mods |= static_cast<uint32_t>(ModifierKey::Alt);
  if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) {
    mods |= static_cast<uint32_t>(ModifierKey::Meta);
  }
  return static_cast<int>(mods);
}

static void SyncRootKeyHook();

}  // namespace

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

struct XamlView::State {
  ViewInternal::Impl* impl = nullptr;
  ViewKind kind = ViewKind::Container;
  bool owned = true;

  X::FrameworkElement element{nullptr};
  C::Grid container_host{nullptr};      // owned container root: [shadow_host?, container_border, clip_border]
  C::Canvas shadow_host{nullptr};       // lazily created behind container_border; hosts DropShadow
  C::Border container_border{nullptr};  // owned container background/border chrome (no child)
  C::Border clip_border{nullptr};       // XAML Border.CornerRadius child-clipper (Container & CanvasView)
  C::Border canvas_border{nullptr};     // lazily created top border overlay for ViewKind::Canvas
  C::Panel canvas_content{nullptr};     // inner drawing host for ViewKind::Canvas inside clip_border
  C::UserControl accessible_container{nullptr};
  C::Canvas canvas{nullptr};            // container and root

  C::Border label_border{nullptr};
  C::TextBlock label_text{nullptr};
  C::Button button{nullptr};
  C::Grid field_host{nullptr};
  C::TextBox text_box{nullptr};
  C::PasswordBox password_box{nullptr};
  C::Border image_border{nullptr};
  C::Image image{nullptr};
  C::ProgressBar progress_bar{nullptr};
  C::ProgressRing progress_ring{nullptr};
  C::Control generic_control{nullptr};  // ToggleSwitch, CheckBox, Slider, ComboBox

  // Root only.
  HWND window = nullptr;
  C::Grid root_grid{nullptr};
  C::Border shadow_receiver{nullptr};
  H::DesktopWindowXamlSource source{nullptr};
  bool registered_root = false;
  bool layout_dirty = false;
  bool using_transparent_backdrop = false;
  int resize_handler_id = 0;
  double last_raster_scale = 0.0;
  X::XamlRoot::Changed_revoker xaml_root_changed;
  X::FrameworkElement::Loaded_revoker loaded;
  X::FrameworkElement::Loaded_revoker shadow_when_loaded;
  X::FrameworkElement::Loaded_revoker text_box_loaded;
  X::FrameworkElement::Loaded_revoker password_box_loaded;
  X::FrameworkElement::ActualThemeChanged_revoker text_box_theme_changed;
  X::FrameworkElement::ActualThemeChanged_revoker password_box_theme_changed;
  bool placeholder_theme_dicts_installed = false;

  // Independent WinUI 3 frame notification fence state (never driven by Win32 WM_PAINT).
  uint64_t frame_fence_token = 0;
  ViewFrameStage frame_fence_requested = ViewFrameStage::None;
  int frame_window_handler_id = 0;
  int frame_render_ticks = 0;
  X::FrameworkElement::Loaded_revoker frame_loaded_revoker;
  winrt::event_token frame_rendering_token{};
  std::shared_ptr<std::atomic<bool>> frame_dwm_cancel;

  // Composition DropShadow state (no Translation.Z perspective shift).
  bool has_shadow = false;
  Color shadow_color{0, 0, 0, 0};
  double shadow_radius = 0.0;
  double shadow_offset_x = 0.0;
  double shadow_offset_y = 0.0;
  double corner_radius = 0.0;
  uint8_t container_bg_alpha = 0;
  winrt::Microsoft::UI::Composition::DropShadow drop_shadow{nullptr};
  winrt::Microsoft::UI::Composition::SpriteVisual shadow_visual{nullptr};
  winrt::Microsoft::UI::Composition::CompositionNineGridBrush shadow_mask_nine_grid{nullptr};
  winrt::Microsoft::UI::Composition::CompositionSurfaceBrush shadow_mask_source{nullptr};
  double shadow_mask_r = -1.0;
  bool shadow_mask_is_rounded = false;
  bool perf_has_drop_shadow = false;
  bool perf_has_image_bitmap = false;
  std::weak_ptr<Image> current_image;
  bool has_image_source = false;

  Rectangle frame{0, 0, 0, 0};
  bool has_frame = false;
  bool enabled = true;
  bool visible = true;
  bool hit_test_visible = true;
  double opacity = 1.0;
  bool has_bg_cache = false;
  uint32_t cached_bg_rgba = 0;
  bool has_border_cache = false;
  uint32_t cached_border_rgba = 0;
  double cached_border_width = 0.0;
  bool has_fg_cache = false;
  uint32_t cached_fg_rgba = 0;
  double applied_corner_radius = 0.0;
  double applied_image_border_radius = 0.0;
  double scale_x = 1.0;
  double scale_y = 1.0;
  double rotation_degrees = 0.0;
  M::RectangleGeometry clip_geometry{nullptr};
  X::UIElement clip_target_element{nullptr};
  M::CompositeTransform render_transform{nullptr};
  ViewCursor cached_cursor = ViewCursor::Inherit;
  bool has_cached_text = false;
  bool has_text_runs = false;
  std::string cached_text;
  std::string full_label_text;
  std::vector<TextRun> cached_text_runs;
  bool label_display_truncated = false;
  std::optional<std::string> explicit_accessibility_label;
  bool has_font_size_cache = false;
  bool has_font_family_cache = false;
  std::optional<std::string> cached_font_family;
  bool has_font_weight_cache = false;
  int cached_font_weight = 0;
  bool has_text_alignment_cache = false;
  TextAlignment cached_text_alignment = TextAlignment::Start;
  TextVerticalAlignment text_vertical_alignment = TextVerticalAlignment::Top;
  bool bordered = true;
  bool secure = false;
  bool multiline = false;
  bool listening = false;
  bool clip_to_bounds = false;
  bool state_pointer_over = false;
  bool state_is_pressed = false;
  bool state_press_captured = false;
  bool suppress_stale_transient = false;
  int64_t pointer_over_prop_token = 0;
  int64_t pressed_prop_token = 0;
  C::Primitives::ButtonBase observed_button_base{nullptr};
  X::VisualStateGroup common_states_group{nullptr};
  X::VisualStateGroup::CurrentStateChanged_revoker common_states_changed;
  X::FrameworkElement::Loaded_revoker state_loaded;
  X::FrameworkElement::Unloaded_revoker state_unloaded;
  C::Control::IsEnabledChanged_revoker is_enabled_changed;
  X::Input::PointerEventHandler state_pointer_entered{nullptr};
  X::Input::PointerEventHandler state_pointer_exited{nullptr};
  X::Input::PointerEventHandler state_pointer_pressed{nullptr};
  X::Input::PointerEventHandler state_pointer_moved{nullptr};
  X::Input::PointerEventHandler state_pointer_released{nullptr};
  X::Input::PointerEventHandler state_pointer_canceled{nullptr};
  X::Input::PointerEventHandler state_pointer_capture_lost{nullptr};
  HWND observed_host_window = nullptr;
  int host_activate_handler_id = 0;
  double font_size = 0.0;
  double line_height = 0.0;
  double EffectiveLineHeight() const {
    if (line_height == 0.0 && line_spacing == 0.0) return 0.0;
    double base_size = font_size > 0.0 ? font_size : 14.0;
    if (line_height == 0.0 && has_text_runs && impl) {
      for (const auto& run : impl->text_runs) {
        if (run.font_size > base_size) {
          base_size = run.font_size;
        }
      }
    }
    const double natural = base_size * 1.25;
    return (std::max)(1.0, (line_height > 0.0 ? line_height : natural) + line_spacing);
  }
  double line_spacing = 0.0;
  double tracking = 0.0;
  int line_limit = 0;
  TextTruncationMode truncation_mode = TextTruncationMode::Tail;
  /// Set around a programmatic text change, so it is not reported as input.
  int suppress_change = 0;

  C::Button::Click_revoker click;
  C::TextBox::TextChanged_revoker text_changed;
  C::TextBox::TextCompositionStarted_revoker composition_start;
  C::TextBox::TextCompositionEnded_revoker composition_end;
  C::TextBox::Paste_revoker editor_paste;
  X::UIElement::PreviewKeyDown_revoker editor_key;
  X::FrameworkElement::Loaded_revoker editor_loaded;
  C::PasswordBox::PasswordChanged_revoker password_changed;
  X::UIElement::ContextRequested_revoker text_context_requested;
  X::UIElement::ContextRequested_revoker password_context_requested;
  X::UIElement::PreviewKeyDown_revoker text_key;
  X::UIElement::PreviewKeyDown_revoker password_key;
  X::UIElement::GotFocus_revoker got_focus;
  X::UIElement::LostFocus_revoker lost_focus;
  X::UIElement::PointerPressed_revoker pointer_pressed;
  X::UIElement::PointerMoved_revoker pointer_moved;
  X::UIElement::PointerReleased_revoker pointer_released;
  X::UIElement::PointerCanceled_revoker pointer_canceled;
  X::UIElement::PointerEntered_revoker pointer_entered;
  X::UIElement::PointerExited_revoker pointer_exited;
  X::UIElement::PointerWheelChanged_revoker pointer_wheel;
  X::Input::PointerEventHandler root_pointer_pressed{nullptr};
  X::Input::PointerEventHandler root_pointer_moved{nullptr};
  X::Input::PointerEventHandler root_pointer_released{nullptr};
  X::Input::PointerEventHandler root_pointer_canceled{nullptr};
  X::Input::PointerEventHandler root_pointer_entered{nullptr};
  X::Input::PointerEventHandler root_pointer_exited{nullptr};
  X::Input::PointerEventHandler root_pointer_wheel{nullptr};
  X::UIElement::KeyDown_revoker raw_key_down;
  X::UIElement::KeyUp_revoker raw_key_up;
  X::UIElement::PreviewKeyDown_revoker root_key_down;
  X::UIElement::PreviewKeyUp_revoker root_key_up;
  int pending_hook_key_vk = 0;
  bool pending_hook_key_down = false;
  LONG pending_hook_key_time = 0;
  bool pending_hook_key_consumed = false;
  bool has_pending_hook_key = false;
  X::FrameworkElement::SizeChanged_revoker size_changed;

  bool EmitRootKeyFromHook(int vk, bool down, LONG msg_time) {
    if (!listening || !impl) return false;
    auto lifetime = impl->owner ? impl->owner->weak_from_this().lock() : nullptr;
    has_pending_hook_key = true;
    pending_hook_key_vk = vk;
    pending_hook_key_down = down;
    pending_hook_key_time = msg_time;
    pending_hook_key_consumed = false;
    const bool consumed =
        impl->EmitKeyEvent(vk, down, CurrentWin32KeyModifiers(), "", true);
    if (lifetime) {
      if (consumed) {
        has_pending_hook_key = false;
      } else {
        pending_hook_key_consumed = false;
      }
    }
    return consumed;
  }

  bool EmitRootKeyFromXaml(int vk, bool down, LONG msg_time) {
    if (!listening || !impl) return false;
    if (has_pending_hook_key && pending_hook_key_vk == vk &&
        pending_hook_key_down == down && pending_hook_key_time == msg_time) {
      const bool consumed = pending_hook_key_consumed;
      has_pending_hook_key = false;
      return consumed;
    }
    has_pending_hook_key = false;
    return impl->EmitKeyEvent(vk, down, CurrentWin32KeyModifiers(), "", true);
  }
  /// A Focus() that came before the target was loaded, which XAML ignores:
  /// applied when it loads.
  X::FrameworkElement::Loaded_revoker focus_when_loaded;

  /// The element that takes keyboard focus: the button, ext control, or the
  /// text field's visible box. Null for the kinds that take none.
  C::Control FocusTarget() const {
    if (button) return button;
    if (generic_control) return generic_control;
    if (kind == ViewKind::TextField) {
      return secure ? C::Control(password_box) : C::Control(text_box);
    }
    return nullptr;
  }

  // Grid's NamedContainerAutomationPeer always reports enabled. Only a named
  // container that needs a disabled state requires a Control. Keep the same
  // outer grid, layout canvas, border and shadow, and leave focus routing to
  // the actual controls in the content.
  void SyncContainerAccessibility(const std::optional<std::string>& label) {
    if (!container_host) return;
    if (!accessible_container && !enabled && label && !label->empty()) {
      C::UserControl wrapper;
      wrapper.IsTabStop(false);
      wrapper.HorizontalContentAlignment(X::HorizontalAlignment::Stretch);
      wrapper.VerticalContentAlignment(X::VerticalAlignment::Stretch);
      wrapper.IsEnabled(false);
      auto children = container_host.Children();
      uint32_t border_index = 0;
      if (!children.IndexOf(container_border, border_index)) return;
      uint32_t clip_index = 0;
      const bool has_clip_child = clip_border && children.IndexOf(clip_border, clip_index);
      if (has_clip_child) {
        children.RemoveAt(clip_index);
        if (clip_index < border_index) --border_index;
      }
      C::Grid inner;
      children.SetAt(border_index, wrapper);
      try {
        inner.Children().Append(container_border);
        if (has_clip_child) {
          inner.Children().Append(clip_border);
        }
        wrapper.Content(inner);
      } catch (...) {
        inner.Children().Clear();
        children.SetAt(border_index, container_border);
        if (has_clip_child) {
          children.InsertAt(border_index + 1, clip_border);
        }
        throw;
      }
      accessible_container = wrapper;
      container_host.ClearValue(X::Automation::AutomationProperties::NameProperty());
    }
    if (!accessible_container) return;
    accessible_container.IsEnabled(enabled);
    if (label) {
      X::Automation::AutomationProperties::SetName(accessible_container, ToHString(*label));
    } else {
      accessible_container.ClearValue(X::Automation::AutomationProperties::NameProperty());
    }
  }

  /// Every Control the view is made of (for IsEnabled / Foreground / FontSize).
  std::vector<C::Control> Controls() const {
    std::vector<C::Control> controls;
    if (button) controls.push_back(button);
    if (generic_control) controls.push_back(generic_control);
    if (progress_bar) controls.push_back(progress_bar);
    if (progress_ring) controls.push_back(progress_ring);
    if (text_box) controls.push_back(text_box);
    if (password_box) controls.push_back(password_box);
    return controls;
  }

  void ShowActiveBox() {
    if (!text_box || !password_box) return;
    text_box.Visibility(secure ? X::Visibility::Collapsed : X::Visibility::Visible);
    password_box.Visibility(secure ? X::Visibility::Visible : X::Visibility::Collapsed);
    ApplyTextFieldTemplateParts();
  }

  /// Root only: the island over the whole client area, on top of any other
  /// child window (a host framework's view).
  void FitIsland(bool defer_layout = false) {
    if (!source || !window) return;
    RECT rect{};
    GetClientRect(window, &rect);
    source.SiteBridge().MoveAndResize({0, 0, rect.right - rect.left, rect.bottom - rect.top});
    source.SiteBridge().MoveInZOrderAtTop();
    if (root_grid) {
      root_grid.InvalidateMeasure();
      root_grid.InvalidateArrange();
      if (canvas) {
        canvas.InvalidateMeasure();
        canvas.InvalidateArrange();
      }
      if (clip_to_bounds) {
        UpdateClip();
      }
      if (canvas && canvas.IsLoaded()) {
        layout_dirty = true;
        if (!defer_layout) {
          XamlView::FlushRoots();
        }
      }
    }
  }

  void ApplyRootThemeFromBrightness() {
    Brightness effective =
        window ? GetWindowBrightnessOverride(window) : Brightness::System;
    if (effective == Brightness::System) {
      effective = application_brightness.load();
    }
    X::ElementTheme theme = X::ElementTheme::Default;
    switch (effective) {
      case Brightness::Light:
        theme = X::ElementTheme::Light;
        break;
      case Brightness::Dark:
        theme = X::ElementTheme::Dark;
        break;
      case Brightness::System:
        theme = X::ElementTheme::Default;
        break;
    }
    if (root_grid) root_grid.RequestedTheme(theme);
    if (canvas) canvas.RequestedTheme(theme);
    SyncTextFieldPlaceholdersInSubtree();
  }

  void ApplyRootTransparency(bool transparent) {
    if (!source) return;
    if (transparent && !using_transparent_backdrop) {
      source.SystemBackdrop(winrt::make<TransparentSystemBackdrop>());
      if (root_grid) root_grid.Background(nullptr);
      using_transparent_backdrop = true;
      layout_dirty = true;
    } else if (!transparent && using_transparent_backdrop) {
      source.SystemBackdrop(nullptr);
      using_transparent_backdrop = false;
      layout_dirty = true;
    }
  }

  void InstallTextFieldContextMenus() {
    auto add_standard_item = [](const C::MenuFlyout& flyout,
                                X::Input::StandardUICommandKind kind,
                                const wchar_t* fallback_label,
                                const wchar_t* shortcut_text,
                                bool enabled,
                                std::function<void()> action) {
      C::MenuFlyoutItem item;
      winrt::hstring label{fallback_label};
      C::IconElement icon{nullptr};
      try {
        X::Input::StandardUICommand cmd(kind);
        if (!cmd.Label().empty()) label = cmd.Label();
        if (auto src = cmd.IconSource()) icon = src.CreateIconElement();
      } catch (...) {
      }
      item.Text(label);
      if (icon) item.Icon(icon);
      if (shortcut_text && *shortcut_text) item.KeyboardAcceleratorTextOverride(shortcut_text);
      item.IsEnabled(enabled);
      item.Click([action = std::move(action)](auto&&, auto&&) {
        Guard("TextField.ContextMenu.Click", action);
      });
      flyout.Items().Append(item);
    };

    auto has_clipboard_text = []() -> bool {
      return IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE ||
             IsClipboardFormatAvailable(CF_TEXT) != FALSE;
    };

    auto show_flyout = [](const C::Control& box, const X::Input::ContextRequestedEventArgs& args,
                          auto&& populate) {
      if (box.FocusState() == X::FocusState::Unfocused) box.Focus(X::FocusState::Pointer);
      C::MenuFlyout flyout;
      flyout.ShouldConstrainToRootBounds(false);
      flyout.XamlRoot(box.XamlRoot());
      populate(flyout);
      C::Primitives::FlyoutShowOptions options;
      winrt::Windows::Foundation::Point pt{};
      if (args.TryGetPosition(box, pt)) options.Position(pt);
      options.ShowMode(C::Primitives::FlyoutShowMode::Standard);
      flyout.ShowAt(box, options);
    };

    if (text_box) {
      // WinUI 3's default TextCommandBarFlyout fails inside unpackaged islands;
      // show an unconstrained MenuFlyout with OS-localized StandardUICommand items.
      text_context_requested = text_box.ContextRequested(
          winrt::auto_revoke,
          [add_standard_item, has_clipboard_text, show_flyout](
              const X::UIElement& sender, const X::Input::ContextRequestedEventArgs& args) {
            auto box = sender.try_as<C::TextBox>();
            if (!box || !box.XamlRoot()) return;
            args.Handled(true);
            Guard("TextBox.ContextRequested", [&] {
              const bool read_only = box.IsReadOnly();
              const bool has_selection = box.SelectionLength() > 0;
              show_flyout(box, args, [&](const C::MenuFlyout& flyout) {
                add_standard_item(flyout, X::Input::StandardUICommandKind::Undo, L"Undo", L"Ctrl+Z",
                                  !read_only && box.CanUndo(), [box]() { box.Undo(); });
                flyout.Items().Append(C::MenuFlyoutSeparator());
                add_standard_item(flyout, X::Input::StandardUICommandKind::Cut, L"Cut", L"Ctrl+X",
                                  !read_only && has_selection,
                                  [box]() { box.CutSelectionToClipboard(); });
                add_standard_item(flyout, X::Input::StandardUICommandKind::Copy, L"Copy", L"Ctrl+C",
                                  has_selection, [box]() { box.CopySelectionToClipboard(); });
                add_standard_item(flyout, X::Input::StandardUICommandKind::Paste, L"Paste",
                                  L"Ctrl+V", !read_only && has_clipboard_text(),
                                  [box]() { box.PasteFromClipboard(); });
                flyout.Items().Append(C::MenuFlyoutSeparator());
                add_standard_item(flyout, X::Input::StandardUICommandKind::SelectAll, L"Select All",
                                  L"Ctrl+A", !box.Text().empty(), [box]() { box.SelectAll(); });
              });
            });
          });
    }

    if (password_box) {
      password_context_requested = password_box.ContextRequested(
          winrt::auto_revoke,
          [add_standard_item, has_clipboard_text, show_flyout](
              const X::UIElement& sender, const X::Input::ContextRequestedEventArgs& args) {
            auto box = sender.try_as<C::PasswordBox>();
            if (!box || !box.XamlRoot()) return;
            args.Handled(true);
            Guard("PasswordBox.ContextRequested", [&] {
              show_flyout(box, args, [&](const C::MenuFlyout& flyout) {
                add_standard_item(flyout, X::Input::StandardUICommandKind::Paste, L"Paste",
                                  L"Ctrl+V", box.IsEnabled() && has_clipboard_text(),
                                  [box]() { box.PasteFromClipboard(); });
                add_standard_item(flyout, X::Input::StandardUICommandKind::SelectAll, L"Select All",
                                  L"Ctrl+A", !box.Password().empty(), [box]() { box.SelectAll(); });
              });
            });
          });
    }
  }

  bool ResolveTextFieldIsDark(C::Control const& control) const {
    using winui3_textfield_theme::ThemeHint;
    auto to_hint = [](X::ElementTheme t) {
      if (t == X::ElementTheme::Dark) return ThemeHint::Dark;
      if (t == X::ElementTheme::Light) return ThemeHint::Light;
      return ThemeHint::Default;
    };
    ThemeHint root_hint = ThemeHint::Default;
    HWND ref_hwnd = nullptr;
    // During construction the logical View is not attached to its Impl yet.
    // Match only mounted XAML roots, never walk a partially constructed View.
    State* root = nullptr;
    if (auto xr = control.XamlRoot()) {
      for (auto* candidate : g_root_views) {
        if (candidate && candidate->root_grid && candidate->root_grid.XamlRoot() == xr) {
          root = candidate;
          break;
        }
      }
    }
    if (root) {
      ref_hwnd = root->window;
      if (root->root_grid) {
        root_hint = to_hint(root->root_grid.RequestedTheme());
      } else if (root->canvas) {
        root_hint = to_hint(root->canvas.RequestedTheme());
      }
    }
    std::optional<ThemeHint> actual_hint;
    if (control && control.IsLoaded()) {
      actual_hint = to_hint(control.ActualTheme());
    }
    Brightness eff = ref_hwnd ? GetWindowBrightnessOverride(ref_hwnd) : Brightness::System;
    if (eff == Brightness::System) {
      eff = application_brightness.load();
    }
    const bool fallback_dark =
        (eff == Brightness::Dark) ||
        (eff == Brightness::System && SystemPrefersDarkWindows());
    return winui3_textfield_theme::ResolveTextFieldIsDark(root_hint, actual_hint, fallback_dark);
  }

  void EnsureTextFieldPlaceholderThemeDictionaries() {
    if (kind != ViewKind::TextField) {
      return;
    }
    if (IsWinUI3HighContrastActive()) {
      if (placeholder_theme_dicts_installed) {
        RemoveControlPlaceholderThemeDictionaries(text_box);
        RemoveControlPlaceholderThemeDictionaries(password_box);
        placeholder_theme_dicts_installed = false;
      }
      return;
    }
    if (placeholder_theme_dicts_installed) {
      return;
    }
    InstallControlPlaceholderThemeDictionaries(text_box);
    InstallControlPlaceholderThemeDictionaries(password_box);
    placeholder_theme_dicts_installed = true;
  }

  void ApplyControlPlaceholderAppearance(C::Control const& control, bool is_text_box) {
    if (!control) {
      return;
    }
    // TextView (InstallEditor) manages its own explicit placeholder_color.
    if (is_text_box && impl && impl->editor) {
      return;
    }
    EnsureTextFieldPlaceholderThemeDictionaries();
    if (IsWinUI3HighContrastActive()) {
      if (is_text_box) {
        if (auto tb = control.try_as<C::TextBox>()) {
          tb.ClearValue(C::TextBox::PlaceholderForegroundProperty());
        }
      } else if (auto placeholder =
                     FindDescendantByName(control, L"PlaceholderTextContentPresenter")) {
        if (auto ptb = placeholder.try_as<C::TextBlock>()) {
          ptb.ClearValue(C::TextBlock::ForegroundProperty());
        } else if (auto pcp = placeholder.try_as<C::ContentPresenter>()) {
          pcp.ClearValue(C::ContentPresenter::ForegroundProperty());
        }
      }
      return;
    }

    const bool is_dark = ResolveTextFieldIsDark(control);
    const auto palette = ResolveWinUI3PlaceholderPalette(is_dark);
    const bool ctrl_enabled = control.IsEnabled();
    const auto active_brush = Brush(ctrl_enabled ? palette.normal : palette.disabled);

    if (is_text_box) {
      // WinUI 3's default TextBox template binds PlaceholderTextContentPresenter
      // to PlaceholderForeground with TargetNullValue={ThemeResource
      // TextControlPlaceholderForeground}, which does not re-evaluate on
      // RequestedTheme changes (keeping Light #9E000000 over Dark surfaces).
      // Setting PlaceholderForeground explicitly bypasses TargetNullValue while
      // leaving TextControlForeground (non-empty text) untouched.
      if (auto tb = control.try_as<C::TextBox>()) {
        tb.PlaceholderForeground(active_brush);
      }
    } else {
      // PasswordBox has no PlaceholderForeground property; update its template
      // PlaceholderTextContentPresenter directly alongside ThemeDictionaries.
      if (auto placeholder = FindDescendantByName(control, L"PlaceholderTextContentPresenter")) {
        if (auto ptb = placeholder.try_as<C::TextBlock>()) {
          ptb.Foreground(active_brush);
        } else if (auto pcp = placeholder.try_as<C::ContentPresenter>()) {
          pcp.Foreground(active_brush);
        }
      }
    }

    // Re-trigger Disabled VisualState when already disabled (e.g., disabled while
    // detached before entering a Dark root, or after a live Light <-> Dark switch)
    // so its Storyboard resolves TextControlPlaceholderForegroundDisabled against
    // the active ThemeDictionary.
    if (!ctrl_enabled && control.IsLoaded()) {
      X::VisualStateManager::GoToState(control, L"Normal", false);
      X::VisualStateManager::GoToState(control, L"Disabled", false);
    }
  }

  void SyncTextFieldPlaceholderAppearance() {
    if (kind != ViewKind::TextField) {
      return;
    }
    ApplyControlPlaceholderAppearance(text_box, /*is_text_box=*/true);
    ApplyControlPlaceholderAppearance(password_box, /*is_text_box=*/false);
  }

  void SyncTextFieldPlaceholdersInSubtree() {
    if (kind == ViewKind::TextField) {
      SyncTextFieldPlaceholderAppearance();
      MarkVisualDirty();
    }
    if (!impl) {
      return;
    }
    for (const auto& sub : impl->subviews) {
      if (!sub) continue;
      auto& sub_impl = ViewInternal::Of(*sub);
      if (sub_impl.platform && sub_impl.platform->xaml) {
        sub_impl.platform->xaml->state_->SyncTextFieldPlaceholdersInSubtree();
      }
    }
  }

  void HookTextFieldThemeChanged() {
    text_box_theme_changed.revoke();
    password_box_theme_changed.revoke();
    State* state = this;
    if (text_box) {
      text_box_theme_changed = text_box.ActualThemeChanged(
          winrt::auto_revoke, [state](auto&&, auto&&) {
            if (!state || !state->impl || state->impl->destroying) return;
            Guard("TextBox.ActualThemeChanged", [state] {
              state->ApplyControlPlaceholderAppearance(state->text_box, /*is_text_box=*/true);
              state->MarkVisualDirty();
            });
          });
    }
    if (password_box) {
      password_box_theme_changed = password_box.ActualThemeChanged(
          winrt::auto_revoke, [state](auto&&, auto&&) {
            if (!state || !state->impl || state->impl->destroying) return;
            Guard("PasswordBox.ActualThemeChanged", [state] {
              state->ApplyControlPlaceholderAppearance(state->password_box, /*is_text_box=*/false);
              state->MarkVisualDirty();
            });
          });
    }
  }

  void ApplyControlTemplateParts(C::Control const& control,
                                 const wchar_t* action_button_name,
                                 bool is_single_line,
                                 bool is_text_box) {
    if (!control) return;
    EnsureTextFieldPlaceholderThemeDictionaries();
    control.ApplyTemplate();
    if (action_button_name) {
      if (auto action = FindDescendantByName(control, action_button_name)) {
        if (bordered) {
          action.ClearValue(X::FrameworkElement::MaxWidthProperty());
          action.ClearValue(X::FrameworkElement::MinWidthProperty());
          action.ClearValue(X::FrameworkElement::WidthProperty());
          action.ClearValue(X::UIElement::OpacityProperty());
          action.ClearValue(X::UIElement::VisibilityProperty());
          action.IsHitTestVisible(true);
        } else {
          action.MaxWidth(0.0);
          action.MinWidth(0.0);
          action.Width(0.0);
          action.Opacity(0.0);
          action.IsHitTestVisible(false);
          action.Visibility(X::Visibility::Collapsed);
        }
      }
    }
    if (auto border = FindDescendantByName(control, L"BorderElement").try_as<C::Border>()) {
      if (bordered) {
        border.ClearValue(C::Border::BorderThicknessProperty());
        border.ClearValue(C::Border::BorderBrushProperty());
        border.ClearValue(C::Border::BackgroundProperty());
        border.ClearValue(X::FrameworkElement::MinHeightProperty());
        border.ClearValue(X::FrameworkElement::MinWidthProperty());
      } else {
        border.BorderThickness(X::Thickness{0, 0, 0, 0});
        border.BorderBrush(Brush(Color{0, 0, 0, 0}));
        border.Background(Brush(Color{0, 0, 0, 0}));
        border.MinHeight(0.0);
        border.MinWidth(0.0);
      }
    }
    // WinUI 3's default TextBox/PasswordBox templates stretch ContentElement
    // and PlaceholderTextContentPresenter inside Grid.Row="1" without binding
    // VerticalContentAlignment, so single-line text pins to the top edge once
    // theme padding is removed. Center both template parts for single-line
    // fields and keep top/stretch alignment for multiline editors.
    if (auto content = FindDescendantByName(control, L"ContentElement")) {
      content.VerticalAlignment(is_single_line ? X::VerticalAlignment::Center
                                               : X::VerticalAlignment::Stretch);
      if (auto content_ctrl = content.try_as<C::Control>()) {
        content_ctrl.VerticalContentAlignment(is_single_line ? X::VerticalAlignment::Center
                                                             : X::VerticalAlignment::Top);
      }
    }
    if (auto placeholder = FindDescendantByName(control, L"PlaceholderTextContentPresenter")) {
      placeholder.VerticalAlignment(is_single_line ? X::VerticalAlignment::Center
                                                   : X::VerticalAlignment::Top);
    }
    ApplyControlPlaceholderAppearance(control, is_text_box);
  }

  void ApplyTextFieldTemplateParts() {
    ApplyControlTemplateParts(text_box, L"DeleteButton", !multiline, /*is_text_box=*/true);
    ApplyControlTemplateParts(password_box, L"RevealButton", /*is_single_line=*/true,
                              /*is_text_box=*/false);
  }

  void EnsureTextFieldTemplatePartsOnLoad() {
    ApplyTextFieldTemplateParts();
    text_box_loaded.revoke();
    password_box_loaded.revoke();
    State* state = this;
    if (text_box && !text_box.IsLoaded()) {
      text_box_loaded = text_box.Loaded(winrt::auto_revoke, [state](auto&&, auto&&) {
        state->text_box_loaded.revoke();
        Guard("TextBox.Loaded", [state] { state->ApplyTextFieldTemplateParts(); });
      });
    }
    if (password_box && !password_box.IsLoaded()) {
      password_box_loaded = password_box.Loaded(winrt::auto_revoke, [state](auto&&, auto&&) {
        state->password_box_loaded.revoke();
        Guard("PasswordBox.Loaded", [state] { state->ApplyTextFieldTemplateParts(); });
      });
    }
  }

  void HookXamlRootScaleChanged() {
    xaml_root_changed.revoke();
    if (!canvas) return;
    if (auto xr = canvas.XamlRoot(); xr) {
      last_raster_scale = xr.RasterizationScale();
      State* state = this;
      xaml_root_changed = xr.Changed(
          winrt::auto_revoke, [state](X::XamlRoot const& sender, auto&&) {
            const double next_scale = sender.RasterizationScale();
            if (state->last_raster_scale > 0.0 &&
                std::fabs(next_scale - state->last_raster_scale) <= 1e-4) {
              return;
            }
            state->last_raster_scale = next_scale;
            state->HandleScaleChange();
          });
    }
  }

  void HandleScaleChange() {
    InvalidateScreenLayoutCache();
    detail::InvalidateViewTextMetricsCache();
    if (g_measure_text_cache) {
      g_measure_text_cache->Clear();
    }
    View::BeginUpdates();
    Guard("HandleScaleChange", [this] {
      FitIsland(/*defer_layout=*/true);
      if (root_grid) {
        InvalidateSubtree(root_grid);
      }
    });
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
    RefreshWinUI3CanvasesForScale();
#endif
    if (impl) {
      impl->OnNativeScaleChanged();
    }
    layout_dirty = true;
    View::EndUpdates();
    // Commit layout synchronously when loaded so frame 1 after moving to a new
    // DPI immediately exposes updated ActualWidth/ActualHeight/TransformToVisual.
    if (root_grid && canvas && canvas.IsLoaded()) {
      layout_dirty = false;
      Guard("HandleScaleChange.UpdateLayout", [this] { root_grid.UpdateLayout(); });
    }
  }

  void CloseIsland() {
    if (frame_fence_token != 0 && impl) {
      impl->AbortNativeFrameFence(ViewFrameNotificationStatus::WindowClosed);
    }
    bool removed_root = false;
    if (registered_root) {
      registered_root = false;
      const auto prev_size = g_root_views.size();
      g_root_views.erase(std::remove(g_root_views.begin(), g_root_views.end(), this),
                         g_root_views.end());
      if (g_root_views.size() < prev_size) {
        winui3_perf::AddRootIsland(-1);
        removed_root = true;
      }
      SyncRootKeyHook();
    }
    loaded.revoke();
    xaml_root_changed.revoke();
    if (source) {
      auto closing = std::move(source);
      source = nullptr;
      const bool had_transparent = using_transparent_backdrop;
      using_transparent_backdrop = false;
      Guard("CloseIsland", [&] {
        if (had_transparent) {
          closing.SystemBackdrop(nullptr);
        }
        closing.Content(nullptr);
        closing.Close();
      });
    }
    if (removed_root && g_root_views.empty()) {
      if (g_render_tick_token.value != 0) {
        Guard("FlushRoots.RevokeOnDestroy", [] {
          const auto token = g_render_tick_token;
          g_render_tick_token = {};
          M::CompositionTarget::Rendering(token);
        });
      }
      ClearWinUI3Caches();
      winui3_perf::Flush();
    }
  }

  void ClearShadowMask() {
    if (drop_shadow) {
      drop_shadow.Mask(nullptr);
    }
    if (shadow_mask_nine_grid) {
      shadow_mask_nine_grid.Source(nullptr);
      shadow_mask_nine_grid.Close();
      shadow_mask_nine_grid = nullptr;
    }
    shadow_mask_source = nullptr;
    shadow_mask_r = -1.0;
    shadow_mask_is_rounded = false;
  }

  void ClearCompositionShadow() {
    if (shadow_host) {
      H::ElementCompositionPreview::SetElementChildVisual(shadow_host, nullptr);
    }
    if (perf_has_drop_shadow) {
      perf_has_drop_shadow = false;
      winui3_perf::AddDropShadow(-1);
    }
    if (shadow_visual) {
      shadow_visual.Shadow(nullptr);
    }
    ClearShadowMask();
    if (drop_shadow) {
      drop_shadow.Close();
      drop_shadow = nullptr;
    }
    if (shadow_visual) {
      shadow_visual.Close();
      shadow_visual = nullptr;
    }
  }

  Size CurrentLogicalSize() const {
    if (window) {
      RECT rect{};
      GetClientRect(window, &rect);
      const double scale = ScaleFor(window);
      return Size{(std::max)(0.0, (rect.right - rect.left) / scale),
                  (std::max)(0.0, (rect.bottom - rect.top) / scale)};
    }
    if (has_frame) {
      return Size{(std::max)(0.0, frame.width), (std::max)(0.0, frame.height)};
    }
    if (element) {
      return Size{(std::max)(0.0, element.ActualWidth()),
                  (std::max)(0.0, element.ActualHeight())};
    }
    return Size{0.0, 0.0};
  }

  double EffectiveCornerRadius(double w, double h) const {
    if (corner_radius <= 0.0) {
      return 0.0;
    }
    if (w > 0.0 && h > 0.0) {
      // WinUI 3 Border scales radii > min(w, h)/2 proportionally into a football
      // ellipse rather than clamping to a stadium capsule; clamp explicitly.
      return (std::min)(corner_radius, (std::min)(w, h) * 0.5);
    }
    return has_frame ? 0.0 : corner_radius;
  }

  void SyncImageBorderCornerRadius() {
    if (!image_border) return;
    const Size sz = CurrentLogicalSize();
    const double effective = EffectiveCornerRadius(sz.width, sz.height);
    const bool apply_radius =
        clip_to_bounds || (has_bg_cache && cached_bg_rgba != 0) ||
        (has_border_cache && cached_border_width > 0.0);
    const double image_r = apply_radius ? effective : 0.0;
    if (image_r != applied_image_border_radius) {
      applied_image_border_radius = image_r;
      image_border.CornerRadius(X::CornerRadius{image_r, image_r, image_r, image_r});
    }
  }

  void ClearClip() {
    if (clip_target_element) {
      clip_target_element.Clip(nullptr);
      clip_target_element = nullptr;
    }
    if (clip_border) {
      clip_border.CornerRadius(X::CornerRadius{0.0, 0.0, 0.0, 0.0});
    }
    SyncImageBorderCornerRadius();
    clip_geometry = nullptr;
  }

  void UpdateClip() {
    if (!element || !clip_to_bounds) {
      ClearClip();
      return;
    }
    const Size sz = CurrentLogicalSize();
    const double eff_r = EffectiveCornerRadius(sz.width, sz.height);

    // Clip using supported XAML mechanisms only. Attaching a Composition
    // GeometricClip to ElementCompositionPreview::GetElementVisual(target)
    // alongside target.Clip(RectangleGeometry) causes failfast 0xc000027b on
    // Windows App SDK 1.6.
    // - Container: clip_border (Border.CornerRadius, inset by BorderThickness)
    //   clips inner canvas to the rounded inner rect while container_border
    //   keeps the outer stroke visible and unclipped containers stay unclipped.
    // - CanvasView: clip_border wraps canvas_content inside xaml_root so
    //   shadow_host (before) and canvas_border (after) stay unclipped.
    // - Label / ImageView: outer Border.CornerRadius clips its child element.
    // - All clipped views keep a XAML RectangleGeometry on the clipped child
    //   (or element) for rectangular bounds clipping, hit testing, and
    //   GetDiagnostics()/ResolveCaptureInfo() ancestor clip bounds.
    X::UIElement target{nullptr};
    double clip_w = sz.width;
    double clip_h = sz.height;
    double clip_r = eff_r;
    if (container_border && clip_border && canvas) {
      target = canvas;
      const double bw = cached_border_width;
      clip_w = (std::max)(0.0, sz.width - 2.0 * bw);
      clip_h = (std::max)(0.0, sz.height - 2.0 * bw);
      clip_r = (std::min)((std::max)(0.0, eff_r - bw), (std::min)(clip_w, clip_h) * 0.5);
      clip_border.CornerRadius(X::CornerRadius{clip_r, clip_r, clip_r, clip_r});
    } else if (kind == ViewKind::Canvas && clip_border && canvas_content) {
      target = canvas_content;
      clip_r = (std::min)(eff_r, (std::min)(clip_w, clip_h) * 0.5);
      clip_border.CornerRadius(X::CornerRadius{clip_r, clip_r, clip_r, clip_r});
    } else if (label_border && label_border.Child()) {
      target = label_border.Child();
      const double bw = cached_border_width;
      clip_w = (std::max)(0.0, sz.width - 2.0 * bw);
      clip_h = (std::max)(0.0, sz.height - 2.0 * bw);
      label_border.CornerRadius(X::CornerRadius{eff_r, eff_r, eff_r, eff_r});
    } else if (image_border && image) {
      target = image;
      const double bw = cached_border_width;
      clip_w = (std::max)(0.0, sz.width - 2.0 * bw);
      clip_h = (std::max)(0.0, sz.height - 2.0 * bw);
      SyncImageBorderCornerRadius();
    } else {
      target = element;
    }
    if (!target) {
      ClearClip();
      return;
    }
    if (clip_target_element && !Same(clip_target_element, target)) {
      clip_target_element.Clip(nullptr);
    }
    if (!clip_geometry) {
      clip_geometry = M::RectangleGeometry();
    }
    clip_geometry.Rect(winrt::Windows::Foundation::Rect{
        0.0f, 0.0f, static_cast<float>(clip_w), static_cast<float>(clip_h)});
    target.Clip(clip_geometry);
    clip_target_element = target;
  }

  void ApplyCornerRadius() {
    const Size sz = CurrentLogicalSize();
    const double effective = EffectiveCornerRadius(sz.width, sz.height);
    if (effective == applied_corner_radius) {
      SyncImageBorderCornerRadius();
      return;
    }
    applied_corner_radius = effective;
    const X::CornerRadius cr{effective, effective, effective, effective};
    if (container_border) {
      container_border.CornerRadius(cr);
    }
    if (label_border) {
      label_border.CornerRadius(cr);
    }
    SyncImageBorderCornerRadius();
    if (kind == ViewKind::Canvas) {
      if (auto grid = element.try_as<C::Grid>()) {
        grid.CornerRadius(cr);
      }
      if (canvas_border) {
        canvas_border.CornerRadius(cr);
      }
    }
    for (auto& control : Controls()) {
      control.CornerRadius(cr);
    }
  }

  void RefreshShadow() {
    if (!element) return;
    if (!has_shadow || shadow_color.a == 0 || shadow_radius <= 0.0) {
      shadow_when_loaded.revoke();
      ClearCompositionShadow();
      return;
    }
    const double w = has_frame ? frame.width : element.ActualWidth();
    const double h = has_frame ? frame.height : element.ActualHeight();
    if (w <= 0.0 || h <= 0.0) return;
    if (!shadow_host) {
      if (container_host) {
        shadow_host = C::Canvas();
        shadow_host.IsHitTestVisible(false);
        container_host.Children().InsertAt(0, shadow_host);
      } else if (kind == ViewKind::Canvas) {
        if (auto grid = element.try_as<C::Grid>()) {
          shadow_host = C::Canvas();
          shadow_host.IsHitTestVisible(false);
          grid.Children().InsertAt(0, shadow_host);
        }
      }
    }
    if (!shadow_host) return;

    const bool perf_on = winui3_perf::Enabled();
    const int64_t perf_t0 = perf_on ? winui3_perf::NowTicks() : 0;

    auto host_visual = H::ElementCompositionPreview::GetElementVisual(shadow_host);
    auto compositor = host_visual.Compositor();
    if ((shadow_visual && shadow_visual.Compositor() != compositor) ||
        (drop_shadow && drop_shadow.Compositor() != compositor)) {
      ClearCompositionShadow();
    }
    if (!drop_shadow) {
      drop_shadow = compositor.CreateDropShadow();
      if (!perf_has_drop_shadow) {
        perf_has_drop_shadow = true;
        winui3_perf::AddDropShadow(1);
      }
    }
    if (!shadow_visual) shadow_visual = compositor.CreateSpriteVisual();

    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    drop_shadow.Color(winrt::Windows::UI::Color{
        shadow_color.a, shadow_color.r, shadow_color.g, shadow_color.b});
    drop_shadow.BlurRadius(
        (std::clamp)(static_cast<float>(shadow_radius * 1.5), 0.0f, 100.0f));
    drop_shadow.Offset({static_cast<float>(shadow_offset_x),
                        static_cast<float>(shadow_offset_y), 0.0f});

    winrt::Microsoft::UI::Composition::CompositionBrush mask{nullptr};
    if (kind == ViewKind::Canvas) {
      if (auto path = FindChildShapePath(element)) {
        mask = path.GetAlphaMask();
      }
    } else if (container_bg_alpha == 0 && corner_radius <= 0.0 && canvas) {
      // Only borrow a child shape's alpha mask when this container has no
      // rounded silhouette of its own and the path is filled; a hollow
      // strokeBorder overlay path must never replace a rounded box shadow.
      if (auto path = FindChildShapePath(canvas, /*require_fill=*/true)) {
        mask = path.GetAlphaMask();
      }
    }
    bool created_mask_surface = false;
    if (!mask && corner_radius > 0.0) {
      const float r = static_cast<float>(
          (std::min)(corner_radius, (std::min)(w, h) * 0.5));
      auto shared_brush = GetRoundedShadowMaskBrush(compositor);
      if (shared_brush) {
        if (!shadow_mask_nine_grid || shadow_mask_source != shared_brush) {
          created_mask_surface = true;
          ClearShadowMask();
          shadow_mask_nine_grid = compositor.CreateNineGridBrush();
          shadow_mask_nine_grid.Source(shared_brush);
          shadow_mask_nine_grid.SetInsets(RoundedShadowMaskCache::kMaskRadius);
          shadow_mask_nine_grid.IsCenterHollow(false);
          shadow_mask_source = shared_brush;
          shadow_mask_is_rounded = true;
        }
        if (shadow_mask_r != r) {
          const float inset_scale =
              (std::max)(0.001f, r / RoundedShadowMaskCache::kMaskRadius);
          shadow_mask_nine_grid.SetInsetScales(inset_scale);
          shadow_mask_r = r;
        }
        mask = shadow_mask_nine_grid;
      } else if (shadow_mask_is_rounded) {
        ClearShadowMask();
      }
    } else if (shadow_mask_is_rounded) {
      ClearShadowMask();
    }
    drop_shadow.Mask(mask);
    shadow_visual.Size({fw, fh});
    shadow_visual.Shadow(drop_shadow);
    H::ElementCompositionPreview::SetElementChildVisual(shadow_host, shadow_visual);
    if (perf_on) {
      winui3_perf::RecordSince(perf_t0, "setShadow", created_mask_surface ? 1 : 0);
    }

    if (!element.IsLoaded() && !shadow_when_loaded) {
      State* self = this;
      shadow_when_loaded = element.Loaded(winrt::auto_revoke, [self](auto&&, auto&&) {
        self->shadow_when_loaded.revoke();
        Guard("RefreshShadow.Loaded", [self] {
          // Rebuild any CompositionVisualSurface mask created while detached so
          // the live DesktopWindowXamlSource compositor renders it reliably.
          self->ClearShadowMask();
          self->RefreshShadow();
        });
      });
    }
  }

  void SyncLabelTextLayout() {
    if (!label_text || !has_frame) return;
    const double inner_w = (std::max)(0.0, frame.width - 2.0 * cached_border_width);
    const double inner_h = (std::max)(0.0, frame.height - 2.0 * cached_border_width);
    label_text.Width(inner_w);
    double top_y = 0.0;
    if (text_vertical_alignment != TextVerticalAlignment::Top && inner_h > 0.0) {
      const float inf = std::numeric_limits<float>::infinity();
      label_text.Measure(
          winrt::Windows::Foundation::Size{static_cast<float>(inner_w), inf});
      const double text_h = static_cast<double>(label_text.DesiredSize().Height);
      if (text_vertical_alignment == TextVerticalAlignment::Center) {
        top_y = (inner_h - text_h) * 0.5;
      } else if (text_vertical_alignment == TextVerticalAlignment::Bottom) {
        top_y = inner_h - text_h;
      }
    }
    C::Canvas::SetTop(label_text, top_y);
  }

  void SyncLabelAccessibility() {
    if (!label_text && !label_border) return;
    if (explicit_accessibility_label) {
      const auto name = ToHString(*explicit_accessibility_label);
      if (label_text) X::Automation::AutomationProperties::SetName(label_text, name);
      if (label_border) X::Automation::AutomationProperties::SetName(label_border, name);
    } else {
      if (label_border) {
        label_border.ClearValue(X::Automation::AutomationProperties::NameProperty());
      }
      if (label_text) {
        if (label_display_truncated) {
          X::Automation::AutomationProperties::SetName(label_text, ToHString(full_label_text));
        } else {
          label_text.ClearValue(X::Automation::AutomationProperties::NameProperty());
        }
      }
    }
  }

  void ApplyLabelTextRunsInlines(const C::TextBlock& block) const {
    auto inlines = block.Inlines();
    inlines.Clear();
    for (const auto& run : cached_text_runs) {
      X::Documents::Run r;
      r.Text(ToHString(run.text));
      if (!IsWindowsSystemUIFont(run.font_family)) {
        r.FontFamily(M::FontFamily(ResolveCustomWinUI3FontName(run.font_family)));
      }
      if (run.font_size > 0.0) {
        r.FontSize(run.font_size);
      }
      if (run.font_weight > 0) {
        r.FontWeight(winrt::Windows::UI::Text::FontWeight{
            static_cast<uint16_t>((std::clamp)(run.font_weight, 100, 900))});
      }
      if (run.italic) {
        r.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
      }
      winrt::Windows::UI::Text::TextDecorations dec =
          winrt::Windows::UI::Text::TextDecorations::None;
      if (run.underline) dec |= winrt::Windows::UI::Text::TextDecorations::Underline;
      if (run.strikethrough) dec |= winrt::Windows::UI::Text::TextDecorations::Strikethrough;
      if (dec != winrt::Windows::UI::Text::TextDecorations::None) {
        r.TextDecorations(dec);
      }
      if (run.has_foreground) {
        r.Foreground(Brush(run.foreground));
      }
      if (run.tracking != 0.0) {
        const double base_size = run.font_size > 0.0 ? run.font_size
                                                     : (font_size > 0.0 ? font_size : 14.0);
        r.CharacterSpacing(static_cast<int32_t>(std::lround(run.tracking * 1000.0 / base_size)));
      }
      inlines.Append(r);
    }
  }

  // ClearValue(Width) + Measure(infinity) on a mounted TextBlock destroys
  // its line breaks until the next arrange pass. Restoring Width alone does
  // not restore the character rectangles or IsTextTrimmed. Measure the same
  // content on a detached block, including the individual rich-text runs.
  C::TextBlock LabelMeasurementBlock() const {
    C::TextBlock block;
    block.FontFamily(label_text.FontFamily());
    block.FontSize(label_text.FontSize());
    block.FontWeight(label_text.FontWeight());
    block.FontStyle(label_text.FontStyle());
    block.CharacterSpacing(label_text.CharacterSpacing());
    block.FlowDirection(label_text.FlowDirection());
    block.Language(label_text.Language());
    block.TextAlignment(label_text.TextAlignment());
    block.TextWrapping(label_text.TextWrapping());
    block.TextTrimming(label_text.TextTrimming());
    block.MaxLines(label_text.MaxLines());
    ApplyLineHeight(block, label_text.LineHeight());
    if (has_text_runs && !label_display_truncated) {
      ApplyLabelTextRunsInlines(block);
    } else {
      block.Text(label_text.Text());
    }
    return block;
  }

  void SyncLabelDisplay() {
    if (!label_text) return;
    const double inner_w =
        has_frame ? (std::max)(0.0, frame.width - 2.0 * cached_border_width) : 0.0;
    const TextTruncationMode mode = NormalizeTextTruncationMode(truncation_mode);
    const bool has_nl = TextContainsNewline(full_label_text);
    const bool need_computed =
        line_limit > 0 &&
        (mode == TextTruncationMode::Head || mode == TextTruncationMode::Middle || has_nl);

    if (line_limit <= 0) {
      label_display_truncated = false;
      label_text.MaxLines(0);
      label_text.TextWrapping(X::TextWrapping::Wrap);
      label_text.TextTrimming(X::TextTrimming::None);
      if (has_text_runs) {
        ApplyLabelTextRunsInlines(label_text);
      } else {
        const auto full_h = ToHString(full_label_text);
        if (label_text.Text() != full_h) label_text.Text(full_h);
      }
      SyncLabelAccessibility();
      return;
    }

    if (!need_computed) {
      // Native WinUI 3 TextBlock trimming for single-paragraph Tail and None.
      label_display_truncated = false;
      label_text.MaxLines(line_limit);
      label_text.TextWrapping(line_limit == 1 ? X::TextWrapping::NoWrap
                                              : X::TextWrapping::Wrap);
      label_text.TextTrimming(mode == TextTruncationMode::Tail
                                  ? X::TextTrimming::CharacterEllipsis
                                  : X::TextTrimming::Clip);
      if (has_text_runs) {
        ApplyLabelTextRunsInlines(label_text);
      } else {
        const auto full_h = ToHString(full_label_text);
        if (label_text.Text() != full_h) label_text.Text(full_h);
      }
      SyncLabelAccessibility();
      return;
    }

    // Head, Middle, or explicit-newline overflow under line_limit > 0: compute
    // exact display text via WinUI 3's own TextBlock measurement engine while
    // keeping full_label_text intact for GetText() and AutomationProperties.Name.
    TextMeasureOptions opts;
    opts.font_family = cached_font_family.value_or("");
    opts.font_size = font_size;
    opts.font_weight = cached_font_weight > 0 ? cached_font_weight : 400;
    opts.tracking = tracking;
    opts.line_spacing = line_spacing;
    opts.max_width = inner_w;
    opts.line_limit = line_limit;
    opts.truncation_mode = mode;

    bool overflows = true;
    if (!has_nl) {
      if (!has_frame || frame.width <= 0.0) {
        overflows = false;
      } else {
        opts.max_width = (std::max)(0.5, inner_w);
        overflows = DoesWinUI3TextOverflow(full_label_text, opts, line_height);
      }
    }

    TextTruncationResult res{full_label_text, false};
    if (overflows) {
      const double measure_w =
          (has_frame && frame.width > 0.0)
              ? (inner_w > 1.0 ? inner_w - 0.5 : (std::max)(0.5, inner_w))
              : 0.0;
      res = TruncateWinUI3Text(full_label_text, opts, measure_w, line_height);
    }

    label_display_truncated = res.truncated;
    label_text.MaxLines(line_limit);
    label_text.TextWrapping(line_limit == 1 ? X::TextWrapping::NoWrap
                                            : X::TextWrapping::Wrap);
    label_text.TextTrimming(X::TextTrimming::Clip);
    if (!res.truncated && has_text_runs) {
      ApplyLabelTextRunsInlines(label_text);
    } else {
      if (has_text_runs) {
        label_text.Inlines().Clear();
      }
      const auto disp_h = ToHString(res.text);
      if (label_text.Text() != disp_h) label_text.Text(disp_h);
    }
    SyncLabelAccessibility();
  }

  State* FindRootState() const {
    if (registered_root) {
      return const_cast<State*>(this);
    }
    if (impl) {
      if (View* root_view = impl->Root()) {
        auto& root_impl = ViewInternal::Of(*root_view);
        if (root_impl.platform && root_impl.platform->xaml) {
          return root_impl.platform->xaml->state_.get();
        }
      }
    }
    return nullptr;
  }

  void MarkOwnRootDirty() {
    if (State* root = FindRootState()) {
      root->layout_dirty = true;
    } else {
      for (State* s : g_root_views) {
        if (s) s->layout_dirty = true;
      }
    }
  }

  void MarkVisualDirty(bool affects_measure = false) {
    if (!element || !element.IsLoaded()) {
      return;
    }
    winui3_perf::AddMarkDirty(1);
    if (affects_measure) {
      element.InvalidateMeasure();
    }
    element.InvalidateArrange();
    if (container_border) {
      container_border.InvalidateArrange();
    }
    if (clip_border) {
      clip_border.InvalidateArrange();
    }
    if (image_border) {
      image_border.InvalidateArrange();
    }
    if (label_text) {
      if (affects_measure) {
        label_text.InvalidateMeasure();
      }
      label_text.InvalidateArrange();
    }
    MarkOwnRootDirty();
    if (!View::IsUpdating()) {
      XamlView::FlushRoots();
    }
  }

  ULONGLONG last_click_time = 0;
  double last_click_x = 0.0;
  double last_click_y = 0.0;
  bool last_click_secondary = false;
  int last_click_count = 0;

  int NextClickCount(double rx, double ry, bool secondary) {
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG max_interval = static_cast<ULONGLONG>(GetDoubleClickTime());
    const bool within_time = last_click_time != 0 && (now - last_click_time) <= max_interval;
    const bool within_dist =
        std::fabs(rx - last_click_x) <= 4.0 && std::fabs(ry - last_click_y) <= 4.0;
    if (within_time && within_dist && last_click_secondary == secondary) {
      last_click_count = (std::max)(1, last_click_count) + 1;
    } else {
      last_click_count = 1;
    }
    last_click_time = now;
    last_click_x = rx;
    last_click_y = ry;
    last_click_secondary = secondary;
    return last_click_count;
  }

  void RemoveHostActivateHook() {
    if (host_activate_handler_id != 0) {
      WindowMessageDispatcher::GetInstance().UnregisterHandler(host_activate_handler_id);
      host_activate_handler_id = 0;
    }
    observed_host_window = nullptr;
  }

  void UpdateHostActivateHook() {
    State* root = FindRootState();
    HWND host = (listening && root && root->window && IsWindow(root->window)) ? root->window : nullptr;
    if (host == observed_host_window) {
      return;
    }
    RemoveHostActivateHook();
    if (!host) {
      return;
    }
    observed_host_window = host;
    State* self = this;
    host_activate_handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
        host, {WM_ACTIVATE, WM_DESTROY},
        [self](HWND, UINT msg, WPARAM wp, LPARAM) -> std::optional<LRESULT> {
          if (!self || !self->impl || self->impl->destroying) {
            return std::nullopt;
          }
          if (msg == WM_DESTROY) {
            self->suppress_stale_transient = true;
            self->state_pointer_over = false;
            self->state_is_pressed = false;
            self->state_press_captured = false;
            self->impl->NotifyInteractionStateChanged();
            self->RemoveHostActivateHook();
          } else if (msg == WM_ACTIVATE) {
            if (LOWORD(wp) == WA_INACTIVE) {
              self->suppress_stale_transient = true;
              self->state_pointer_over = false;
              self->state_is_pressed = false;
              self->state_press_captured = false;
            } else {
              self->suppress_stale_transient = false;
            }
            self->impl->NotifyInteractionStateChanged();
          }
          return std::nullopt;
        });
  }

  static X::VisualStateGroup FindCommonStatesGroup(X::FrameworkElement const& ctrl) {
    if (!ctrl || M::VisualTreeHelper::GetChildrenCount(ctrl) <= 0) {
      return nullptr;
    }
    auto root = M::VisualTreeHelper::GetChild(ctrl, 0).try_as<X::FrameworkElement>();
    if (!root) {
      return nullptr;
    }
    auto groups = X::VisualStateManager::GetVisualStateGroups(root);
    if (!groups) {
      return nullptr;
    }
    for (auto const& group : groups) {
      if (group && group.Name() == L"CommonStates") {
        return group;
      }
    }
    return nullptr;
  }

  void HookCommonStates() {
    common_states_changed.revoke();
    common_states_group = nullptr;
    if (!element || (kind != ViewKind::Toggle && kind != ViewKind::Picker)) {
      return;
    }
    auto group = FindCommonStatesGroup(element);
    if (!group) {
      return;
    }
    common_states_group = group;
    State* self = this;
    common_states_changed = group.CurrentStateChanged(
        winrt::auto_revoke, [self](auto&&, auto&&) {
          if (self && self->impl && !self->impl->destroying) {
            self->impl->NotifyInteractionStateChanged();
          }
        });
  }

  void InstallStateTrackers() {
    if (!element || window) {
      return;
    }
    State* self = this;
    Guard("InstallStateTrackers", [&] {
      if (auto btn_base = element.try_as<C::Primitives::ButtonBase>()) {
        observed_button_base = btn_base;
        pointer_over_prop_token = btn_base.RegisterPropertyChangedCallback(
            C::Primitives::ButtonBase::IsPointerOverProperty(),
            [self](X::DependencyObject const&, X::DependencyProperty const&) {
              if (self && self->impl && !self->impl->destroying) {
                self->suppress_stale_transient = false;
                self->impl->NotifyInteractionStateChanged();
              }
            });
        pressed_prop_token = btn_base.RegisterPropertyChangedCallback(
            C::Primitives::ButtonBase::IsPressedProperty(),
            [self](X::DependencyObject const&, X::DependencyProperty const&) {
              if (self && self->impl && !self->impl->destroying) {
                self->suppress_stale_transient = false;
                self->impl->NotifyInteractionStateChanged();
              }
            });
      }
      if (auto ctrl = FocusTarget()) {
        is_enabled_changed = ctrl.IsEnabledChanged(winrt::auto_revoke, [self](auto&&, auto&&) {
          if (!self || !self->impl || self->impl->destroying) return;
          if (auto c = self->FocusTarget(); c && !c.IsEnabled()) {
            self->state_pointer_over = false;
            self->state_is_pressed = false;
            self->state_press_captured = false;
          }
          self->impl->NotifyInteractionStateChanged();
        });
      }
      if (kind == ViewKind::Toggle || kind == ViewKind::Picker || kind == ViewKind::Container ||
          kind == ViewKind::TextField || kind == ViewKind::Slider) {
        auto add_state_handler = [&](X::Input::PointerEventHandler& slot, X::RoutedEvent const& ev,
                                     auto&& fn) {
          slot = X::Input::PointerEventHandler(fn);
          element.AddHandler(ev, winrt::box_value(slot), true);
        };
        add_state_handler(
            state_pointer_entered, X::UIElement::PointerEnteredEvent(),
            [self](IInspectable const&, X::Input::PointerRoutedEventArgs const&) {
              if (!self || !self->impl || self->impl->destroying) return;
              if (!self->enabled || !self->visible || !self->hit_test_visible) return;
              self->suppress_stale_transient = false;
              if (!self->state_pointer_over) {
                self->state_pointer_over = true;
                self->impl->NotifyInteractionStateChanged();
              }
            });
        add_state_handler(
            state_pointer_exited, X::UIElement::PointerExitedEvent(),
            [self](IInspectable const&, X::Input::PointerRoutedEventArgs const&) {
              if (!self || !self->impl || self->impl->destroying) return;
              const bool changed = self->state_pointer_over ||
                                   (self->state_press_captured && self->state_is_pressed);
              self->state_pointer_over = false;
              if (self->state_press_captured) {
                self->state_is_pressed = false;
              }
              if (changed) {
                self->impl->NotifyInteractionStateChanged();
              }
            });
        if (kind == ViewKind::Toggle || kind == ViewKind::Picker) {
          add_state_handler(
              state_pointer_pressed, X::UIElement::PointerPressedEvent(),
              [self](IInspectable const&, X::Input::PointerRoutedEventArgs const& args) {
                if (!self || !self->impl || self->impl->destroying) return;
                if (!self->enabled || !self->visible || !self->hit_test_visible) return;
                auto props = args.GetCurrentPoint(self->element).Properties();
                if (!props.IsLeftButtonPressed()) return;
                self->suppress_stale_transient = false;
                self->state_press_captured = true;
                self->state_is_pressed = true;
                self->state_pointer_over = true;
                self->impl->NotifyInteractionStateChanged();
              });
          add_state_handler(
              state_pointer_moved, X::UIElement::PointerMovedEvent(),
              [self](IInspectable const&, X::Input::PointerRoutedEventArgs const& args) {
                if (!self || !self->impl || self->impl->destroying ||
                    !self->state_press_captured) {
                  return;
                }
                const auto pt = args.GetCurrentPoint(self->element).Position();
                const double w = self->element.ActualWidth();
                const double h = self->element.ActualHeight();
                const bool inside = w > 0.0 && h > 0.0 && pt.X >= 0.0f && pt.Y >= 0.0f &&
                                    pt.X <= static_cast<float>(w) &&
                                    pt.Y <= static_cast<float>(h);
                if (self->state_is_pressed != inside || self->state_pointer_over != inside) {
                  self->state_is_pressed = inside;
                  self->state_pointer_over = inside;
                  self->impl->NotifyInteractionStateChanged();
                }
              });
          add_state_handler(
              state_pointer_released, X::UIElement::PointerReleasedEvent(),
              [self](IInspectable const&, X::Input::PointerRoutedEventArgs const&) {
                if (!self || !self->impl || self->impl->destroying) return;
                const bool changed = self->state_is_pressed;
                self->state_press_captured = false;
                self->state_is_pressed = false;
                if (changed) {
                  self->impl->NotifyInteractionStateChanged();
                }
              });
          add_state_handler(
              state_pointer_canceled, X::UIElement::PointerCanceledEvent(),
              [self](IInspectable const&, X::Input::PointerRoutedEventArgs const&) {
                if (!self || !self->impl || self->impl->destroying) return;
                const bool changed = self->state_is_pressed || self->state_pointer_over;
                self->state_press_captured = false;
                self->state_is_pressed = false;
                self->state_pointer_over = false;
                if (changed) {
                  self->impl->NotifyInteractionStateChanged();
                }
              });
          add_state_handler(
              state_pointer_capture_lost, X::UIElement::PointerCaptureLostEvent(),
              [self](IInspectable const&, X::Input::PointerRoutedEventArgs const&) {
                if (!self || !self->impl || self->impl->destroying) return;
                const bool changed = self->state_is_pressed;
                self->state_press_captured = false;
                self->state_is_pressed = false;
                if (changed) {
                  self->impl->NotifyInteractionStateChanged();
                }
              });
        }
      }
      state_loaded = element.Loaded(winrt::auto_revoke, [self](auto&&, auto&&) {
        if (!self || !self->impl || self->impl->destroying) return;
        Guard("StateLoaded", [self] {
          self->HookCommonStates();
          self->UpdateHostActivateHook();
        });
        self->impl->NotifyInteractionStateChanged();
      });
      state_unloaded = element.Unloaded(winrt::auto_revoke, [self](auto&&, auto&&) {
        if (!self || !self->impl || self->impl->destroying) return;
        self->common_states_changed.revoke();
        self->common_states_group = nullptr;
        self->state_pointer_over = false;
        self->state_is_pressed = false;
        self->state_press_captured = false;
        self->RemoveHostActivateHook();
        self->impl->NotifyInteractionStateChanged();
      });
      if (element.IsLoaded()) {
        HookCommonStates();
      }
    });
  }

  void RemoveStateTrackers() {
    RemoveHostActivateHook();
    state_loaded.revoke();
    state_unloaded.revoke();
    is_enabled_changed.revoke();
    common_states_changed.revoke();
    common_states_group = nullptr;
    Guard("RemoveStateTrackers", [&] {
      if (observed_button_base) {
        if (pointer_over_prop_token != 0) {
          observed_button_base.UnregisterPropertyChangedCallback(
              C::Primitives::ButtonBase::IsPointerOverProperty(), pointer_over_prop_token);
          pointer_over_prop_token = 0;
        }
        if (pressed_prop_token != 0) {
          observed_button_base.UnregisterPropertyChangedCallback(
              C::Primitives::ButtonBase::IsPressedProperty(), pressed_prop_token);
          pressed_prop_token = 0;
        }
        observed_button_base = nullptr;
      }
      auto remove_handler = [&](X::Input::PointerEventHandler& slot, X::RoutedEvent const& ev) {
        if (element && slot) {
          element.RemoveHandler(ev, winrt::box_value(slot));
        }
        slot = nullptr;
      };
      remove_handler(state_pointer_entered, X::UIElement::PointerEnteredEvent());
      remove_handler(state_pointer_exited, X::UIElement::PointerExitedEvent());
      remove_handler(state_pointer_pressed, X::UIElement::PointerPressedEvent());
      remove_handler(state_pointer_moved, X::UIElement::PointerMovedEvent());
      remove_handler(state_pointer_released, X::UIElement::PointerReleasedEvent());
      remove_handler(state_pointer_canceled, X::UIElement::PointerCanceledEvent());
      remove_handler(state_pointer_capture_lost, X::UIElement::PointerCaptureLostEvent());
    });
    state_pointer_over = false;
    state_is_pressed = false;
    state_press_captured = false;
    suppress_stale_transient = false;
  }

  template <typename E>
  void Emit(const E& event) {
    // The listener may destroy the view: nothing may touch `this` afterwards.
    impl->Emit(event);
  }
};

namespace {

static LRESULT CALLBACK RootKeyGetMsgProc(int code, WPARAM wparam, LPARAM lparam) {
  HHOOK hook = g_root_key_hook;
  if (code >= 0 && wparam == PM_REMOVE && lparam && !g_root_views.empty()) {
    MSG* msg = reinterpret_cast<MSG*>(lparam);
    const UINT message = msg->message;
    if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN || message == WM_KEYUP ||
        message == WM_SYSKEYUP) {
      const int vk = static_cast<int>(msg->wParam);
      if (vk != VK_PROCESSKEY) {
        const HWND target_root = msg->hwnd ? GetAncestor(msg->hwnd, GA_ROOT) : nullptr;
        const bool down = (message == WM_KEYDOWN || message == WM_SYSKEYDOWN);
        auto roots = g_root_views;
        for (XamlView::State* s : roots) {
          if (std::find(g_root_views.begin(), g_root_views.end(), s) == g_root_views.end()) {
            continue;
          }
          if (s && s->listening && s->window &&
              (s->window == msg->hwnd || s->window == target_root)) {
            if (s->EmitRootKeyFromHook(vk, down, static_cast<LONG>(msg->time))) {
              // Suppress the queued key message so neither TranslateMessage (WM_CHAR)
              // nor focused child controls / XAML elements process a consumed key.
              msg->message = WM_NULL;
              msg->wParam = 0;
              msg->lParam = 0;
            }
            break;
          }
        }
      }
    }
  }
  return CallNextHookEx(hook, code, wparam, lparam);
}

static void SyncRootKeyHook() {
  bool any_listening = false;
  for (XamlView::State* s : g_root_views) {
    if (s && s->listening && s->window) {
      any_listening = true;
      break;
    }
  }
  if (any_listening && !g_root_key_hook) {
    g_root_key_hook =
        SetWindowsHookExW(WH_GETMESSAGE, RootKeyGetMsgProc, nullptr, GetCurrentThreadId());
  } else if (!any_listening && g_root_key_hook) {
    UnhookWindowsHookEx(g_root_key_hook);
    g_root_key_hook = nullptr;
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// Creation
// ---------------------------------------------------------------------------

bool XamlView::IsActive() {
  if (View::GetDefaultBackend() != ViewBackend::WinUI3) {
    return false;
  }
  if (g_runtime_state == 0) {
    try {
      InitializeWinUI3();
      g_runtime_state = 1;
    } catch (const winrt::hresult_error& error) {
      Log("starting the Windows App Runtime; views on this thread use Win32 controls", error);
      g_runtime_state = -1;
      detail::SetWinUI3FontBackendActive(false);
    } catch (...) {
      NATIVEAPI_LOG_WARN("View", "WinUI3 view: the Windows App Runtime did not start; views on this "
                                 "thread use Win32 controls");
      g_runtime_state = -1;
      detail::SetWinUI3FontBackendActive(false);
    }
    detail::InvalidateViewFeatureSupportCache();
  }
  return g_runtime_state == 1;
}

bool XamlView::HasStartupFailed() {
  return g_runtime_state < 0;
}

int XamlView::GetRuntimeState() {
  return g_runtime_state;
}

namespace {

ViewFeatureSupport QueryWinUI3PartialCaptureSupport() {
#if defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER) || defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE)
  return ViewFeatureSupport::Unavailable;
#else
  // Backend support is intentionally independent of ScreenCapturer::HasPermission().
  return ScreenCapturer::IsSupported() ? ViewFeatureSupport::Native
                                       : ViewFeatureSupport::Unavailable;
#endif
}

}  // namespace

ViewFeatureSupport XamlView::QueryBackendFeatureSupport(ViewFeature feature) {
  if (g_runtime_state == 0) {
    // WinUI 3 runtime startup has not been attempted on this thread yet;
    // do not force startup or assume availability.
    return ViewFeatureSupport::Unknown;
  }
  if (g_runtime_state < 0) {
    // Startup failed on this thread and views fall back to classic Win32.
    return ViewFeatureSupport::Unavailable;
  }
  switch (feature) {
    case ViewFeature::FixedLineHeight:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::TextTruncation:
      return ViewFeatureSupport::Native;
    case ViewFeature::FontWeightResolution:
      return ViewFeatureSupport::Native;
    case ViewFeature::RoundedCornerClipping:
      return ViewFeatureSupport::Approximate;
    case ViewFeature::Antialiasing:
      return ViewFeatureSupport::Native;
    case ViewFeature::PartialCapture:
      return QueryWinUI3PartialCaptureSupport();
    case ViewFeature::FrameNotification:
      return ViewFeatureSupport::Approximate;
  }
  return ViewFeatureSupport::Unknown;
}

ViewFeatureSupport XamlView::QueryFeatureSupport(ViewFeature feature) const {
  if (feature == ViewFeature::PartialCapture) {
    return QueryWinUI3PartialCaptureSupport();
  }
  if (!state_) {
    return feature == ViewFeature::FrameNotification ? ViewFeatureSupport::Unavailable
                                                     : ViewFeatureSupport::Unknown;
  }
  const auto& s = *state_;
  if (!s.owned) {
    if (!s.window || !IsWindow(s.window) || !s.source) {
      return feature == ViewFeature::FrameNotification ? ViewFeatureSupport::Unavailable
                                                       : ViewFeatureSupport::Unknown;
    }
  } else if (!s.element) {
    return feature == ViewFeature::FrameNotification ? ViewFeatureSupport::Unavailable
                                                     : ViewFeatureSupport::Unknown;
  }
  if (feature == ViewFeature::FixedLineHeight && s.impl && s.impl->editor != nullptr) {
    // WinUI 3 TextBox editor stores line_height without applying it to layout.
    return ViewFeatureSupport::StoredOnly;
  }
  if (feature == ViewFeature::RoundedCornerClipping) {
    // True native XAML Border.CornerRadius child clipping is provided on
    // Border-backed views (Container, CanvasView, Label, ImageView).
    // Root views, ScrollView, and standard controls only apply rectangular
    // UIElement.Clip (plus Control.CornerRadius chrome where applicable).
    if (s.owned && ((s.container_border && s.clip_border && s.canvas) ||
                    (s.kind == ViewKind::Canvas && s.clip_border && s.canvas_content) ||
                    (s.label_border && s.label_border.Child()) ||
                    (s.image_border && s.image))) {
      return ViewFeatureSupport::Native;
    }
    return ViewFeatureSupport::Approximate;
  }
  if (feature == ViewFeature::FrameNotification) {
    // RequestNativeUpdate() only schedules root views on WinUI 3 (via HWND).
    if (!s.window || !IsWindow(s.window) ||
        GetWindowThreadProcessId(s.window, nullptr) != GetCurrentThreadId()) {
      return ViewFeatureSupport::Unavailable;
    }
    return ViewFeatureSupport::Approximate;
  }
  return QueryBackendFeatureSupport(feature);
}

bool XamlView::MeasureTextLayout(const std::string& text,
                                 const TextMeasureOptions& options,
                                 Size* out_layout_size,
                                 Size* out_measured_size,
                                 double* out_first_baseline,
                                 bool* out_is_truncated) {
  if (!out_layout_size || !out_measured_size) return false;
  if (text.empty()) {
    *out_layout_size = Size{0.0, 0.0};
    *out_measured_size = Size{0.0, 0.0};
    if (out_first_baseline) *out_first_baseline = 0.0;
    if (out_is_truncated) *out_is_truncated = false;
    return true;
  }
  if (View::GetDefaultBackend() != ViewBackend::WinUI3 || g_runtime_state != 1) {
    return false;
  }
  bool ok = false;
  Guard("MeasureTextLayout", [&] {
    if (!D::DispatcherQueue::GetForCurrentThread()) {
      return;
    }
    auto& cache = EnsureMeasureTextBlockCache();
    auto& tb = cache.tb;
    const float inf = std::numeric_limits<float>::infinity();
    const int limit = options.line_limit > 0 ? options.line_limit : 0;
    const TextTruncationMode mode = NormalizeTextTruncationMode(options.truncation_mode);
    const bool has_nl = TextContainsNewline(text);

    std::string measured_text = text;
    bool wrap = options.max_width > 0.0 && limit != 1;
    X::TextTrimming trimming = X::TextTrimming::None;
    float avail_w = wrap ? static_cast<float>(options.max_width) : inf;
    bool computed_truncated = false;

    if (limit > 0) {
      const bool need_computed =
          has_nl || mode == TextTruncationMode::Head || mode == TextTruncationMode::Middle;
      if (!need_computed && options.max_width > 0.0) {
        trimming = mode == TextTruncationMode::Tail ? X::TextTrimming::CharacterEllipsis
                                                    : X::TextTrimming::Clip;
        avail_w = static_cast<float>(options.max_width);
      } else if (need_computed) {
        const bool overflows = has_nl || DoesWinUI3TextOverflow(text, options);
        if (overflows) {
          const auto truncated = TruncateWinUI3Text(text, options, options.max_width);
          measured_text = truncated.text;
          computed_truncated = truncated.truncated;
        }
        trimming = X::TextTrimming::Clip;
        avail_w = options.max_width > 0.0 ? static_cast<float>(options.max_width) : inf;
      }
    }

    if (measured_text.empty()) {
      ConfigureMeasureTextBlock(cache, options, /*wrap=*/false, 1, X::TextTrimming::None);
      tb.Text(L" ");
      tb.Measure(winrt::Windows::Foundation::Size{inf, inf});
      const double raw_h = (std::max)(0.0, static_cast<double>(tb.DesiredSize().Height));
      const double final_h = std::ceil(raw_h);
      *out_layout_size = Size{0.0, raw_h};
      *out_measured_size = Size{0.0, (std::max)(0.0, final_h)};
      if (out_first_baseline) {
        const double bl = tb.BaselineOffset();
        *out_first_baseline = (std::isfinite(bl) && bl > 0.0) ? bl : 0.0;
      }
      if (out_is_truncated) {
        *out_is_truncated = computed_truncated;
      }
      ok = true;
      return;
    }

    ConfigureMeasureTextBlock(cache, options, wrap, limit, trimming);
    tb.Text(ToHString(measured_text));
    tb.Measure(winrt::Windows::Foundation::Size{avail_w, inf});
    const auto desired = tb.DesiredSize();
    if (desired.Width <= 0.0f && desired.Height <= 0.0f) {
      return;
    }
    const double raw_w = (std::max)(0.0, static_cast<double>(desired.Width));
    const double raw_h = (std::max)(0.0, static_cast<double>(desired.Height));
    const bool width_clamped = options.max_width > 0.0 && raw_w > options.max_width;
    const double layout_w = width_clamped ? options.max_width : raw_w;

    // Reserve >= 0.5 DIP of horizontal cushion so fractional-DPI layout
    // rounding (e.g. 125%/150% UseLayoutRounding) never wraps a single-line
    // TextBlock whose detached 1x measure landed on an exact integer DIP.
    double final_w = std::ceil(raw_w + 0.5);
    if (options.max_width > 0.0 && final_w > options.max_width) {
      final_w = options.max_width;
    }
    const double final_h = std::ceil(raw_h);

    *out_layout_size = Size{layout_w, raw_h};
    *out_measured_size = Size{(std::max)(0.0, final_w), (std::max)(0.0, final_h)};
    if (out_first_baseline) {
      const double bl = tb.BaselineOffset();
      *out_first_baseline = (std::isfinite(bl) && bl > 0.0) ? bl : 0.0;
    }
    if (out_is_truncated) {
      *out_is_truncated = computed_truncated || tb.IsTextTrimmed() || width_clamped;
    }
    ok = true;
  });
  return ok;
}

bool XamlView::MeasureTextLayout(const std::string& text,
                                 const TextLayoutOptions& options,
                                 TextLayoutMetrics* out_metrics) {
  if (!out_metrics) return false;
  if (View::GetDefaultBackend() != ViewBackend::WinUI3 || g_runtime_state != 1) {
    return false;
  }
  std::vector<TextRun> runs;
  if (!text.empty()) {
    TextRun single;
    single.text = text;
    single.font_family = options.font_family;
    single.font_size = options.font_size;
    single.font_weight = options.font_weight;
    single.italic = options.italic;
    single.tracking = options.tracking;
    runs.push_back(std::move(single));
  }
  return MeasureTextRunsLayout(runs, options, out_metrics);
}

bool XamlView::MeasureTextRunsLayout(const std::vector<TextRun>& runs,
                                     const TextLayoutOptions& options,
                                     TextLayoutMetrics* out_metrics) {
  if (!out_metrics) return false;
  if (View::GetDefaultBackend() != ViewBackend::WinUI3 || g_runtime_state != 1) {
    return false;
  }
  bool ok = false;
  Guard("MeasureTextRunsLayout", [&] {
    if (!D::DispatcherQueue::GetForCurrentThread()) {
      return;
    }
    const bool preserve_x = options.max_width > 0.0;
    TextLayoutMetrics metrics = MeasureWindowsDirectWriteTextRunsLayout(
        runs, options, ViewBackend::WinUI3, preserve_x);
    if (!metrics.valid) {
      return;
    }
    if (metrics.line_count == 0) {
      *out_metrics = metrics;
      ok = true;
      return;
    }

    C::TextBlock tb;
    tb.TextTrimming(X::TextTrimming::None);
    tb.IsTextSelectionEnabled(false);
    const double base_size = options.font_size > 0.0 ? options.font_size : 14.0;
    if (!IsWindowsSystemUIFont(options.font_family)) {
      tb.FontFamily(M::FontFamily(ResolveCustomWinUI3FontName(options.font_family)));
    }
    tb.FontSize(base_size);
    const int base_weight =
        options.font_weight > 0 ? (std::clamp)(options.font_weight, 100, 900) : 400;
    tb.FontWeight(winrt::Windows::UI::Text::FontWeight{static_cast<uint16_t>(base_weight)});
    if (options.italic) {
      tb.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
    }
    if (options.tracking != 0.0) {
      tb.CharacterSpacing(static_cast<int32_t>(std::lround(options.tracking * 1000.0 / base_size)));
    }
    if (options.line_height > 0.0 || options.line_spacing != 0.0) {
      double max_sz = base_size;
      for (const auto& run : runs) {
        if (run.font_size > max_sz) max_sz = run.font_size;
      }
      const double lh = (std::max)(
          1.0, (options.line_height > 0.0 ? options.line_height : max_sz * 1.25) +
                   options.line_spacing);
      ApplyLineHeight(tb, lh);
    }
    const int limit = options.line_limit > 0 ? options.line_limit : 0;
    tb.MaxLines(limit);
    const bool wrap = options.max_width > 0.0 && limit != 1;
    tb.TextWrapping(wrap ? X::TextWrapping::Wrap : X::TextWrapping::NoWrap);
    if (wrap) {
      tb.TextAlignment(ToXamlAlignment(options.text_alignment));
    }

    auto inlines = tb.Inlines();
    for (const auto& run : runs) {
      if (run.text.empty()) continue;
      X::Documents::Run r;
      r.Text(ToHString(run.text));
      if (!run.font_family.empty() && !IsWindowsSystemUIFont(run.font_family)) {
        r.FontFamily(M::FontFamily(ResolveCustomWinUI3FontName(run.font_family)));
      }
      if (run.font_size > 0.0) {
        r.FontSize(run.font_size);
      }
      if (run.font_weight > 0) {
        r.FontWeight(winrt::Windows::UI::Text::FontWeight{
            static_cast<uint16_t>((std::clamp)(run.font_weight, 100, 900))});
      }
      if (run.italic || options.italic) {
        r.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
      }
      winrt::Windows::UI::Text::TextDecorations dec =
          winrt::Windows::UI::Text::TextDecorations::None;
      if (run.underline) dec |= winrt::Windows::UI::Text::TextDecorations::Underline;
      if (run.strikethrough) dec |= winrt::Windows::UI::Text::TextDecorations::Strikethrough;
      if (dec != winrt::Windows::UI::Text::TextDecorations::None) {
        r.TextDecorations(dec);
      }
      const double eff_tracking = run.tracking != 0.0 ? run.tracking : options.tracking;
      if (eff_tracking != 0.0) {
        const double run_sz = run.font_size > 0.0 ? run.font_size : base_size;
        r.CharacterSpacing(static_cast<int32_t>(std::lround(eff_tracking * 1000.0 / run_sz)));
      }
      inlines.Append(r);
    }

    const float inf = std::numeric_limits<float>::infinity();
    const float avail_w = wrap ? static_cast<float>(options.max_width) : inf;
    tb.Measure(winrt::Windows::Foundation::Size{avail_w, inf});
    const auto desired = tb.DesiredSize();
    if (desired.Width > 0.0f && desired.Height > 0.0f) {
      const double xaml_w = static_cast<double>(desired.Width);
      const double xaml_h = static_cast<double>(desired.Height);
      const double prev_log_x = metrics.logical_bounds.x;
      const double prev_log_w = metrics.logical_bounds.width;
      const double baseline_span = metrics.last_baseline - metrics.first_baseline;
      const double xaml_baseline = static_cast<double>(tb.BaselineOffset());
      if (xaml_baseline > 0.0 && std::isfinite(xaml_baseline)) {
        metrics.first_baseline = xaml_baseline;
        metrics.last_baseline = xaml_baseline + baseline_span;
      }
      metrics.size = Size{xaml_w, xaml_h};
      metrics.logical_bounds.width = xaml_w;
      metrics.logical_bounds.height = xaml_h;
      if (preserve_x && options.max_width > 0.0) {
        if (options.text_alignment == TextAlignment::Center) {
          metrics.logical_bounds.x = (options.max_width - xaml_w) * 0.5;
        } else if (options.text_alignment == TextAlignment::End) {
          metrics.logical_bounds.x = options.max_width - xaml_w;
        } else {
          metrics.logical_bounds.x = 0.0;
        }
      }
      const double dx = metrics.logical_bounds.x - prev_log_x;
      metrics.ink_bounds.x += dx;
      if (xaml_w > prev_log_w && metrics.ink_bounds.width > 0.0) {
        metrics.ink_bounds.width += (xaml_w - prev_log_w);
      }
      metrics.clip_margins = EdgeInsets{
          (std::max)(0.0, metrics.logical_bounds.y - metrics.ink_bounds.y),
          (std::max)(0.0, (metrics.ink_bounds.x + metrics.ink_bounds.width) -
                              (metrics.logical_bounds.x + metrics.logical_bounds.width)),
          (std::max)(0.0, (metrics.ink_bounds.y + metrics.ink_bounds.height) -
                              (metrics.logical_bounds.y + metrics.logical_bounds.height)),
          (std::max)(0.0, metrics.logical_bounds.x - metrics.ink_bounds.x),
      };
    }
    *out_metrics = metrics;
    ok = true;
  });
  return ok;
}

bool XamlView::MeasureText(const std::string& text,
                           const TextMeasureOptions& options,
                           Size* out_size) {
  if (!out_size) return false;
  Size layout_size{0.0, 0.0};
  return MeasureTextLayout(text, options, &layout_size, out_size, nullptr, nullptr);
}

namespace {

const wchar_t* const kWinUI3MeasureProbeClass = L"NativeApiWinUI3MeasureProbe";

void EnsureWinUI3MeasureProbeClass() {
  static bool registered = false;
  if (registered) {
    return;
  }
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = kWinUI3MeasureProbeClass;
  if (RegisterClassExW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
    registered = true;
  }
}

X::FrameworkElement FindDescendantContentPresenter(X::DependencyObject const& root, int depth = 0) {
  if (!root || depth > 10) {
    return nullptr;
  }
  if (auto cp = root.try_as<C::ContentPresenter>()) {
    if (cp.Visibility() == X::Visibility::Visible) {
      return cp;
    }
  }
  const int32_t count = M::VisualTreeHelper::GetChildrenCount(root);
  for (int32_t i = 0; i < count; ++i) {
    if (auto found =
            FindDescendantContentPresenter(M::VisualTreeHelper::GetChild(root, i), depth + 1)) {
      return found;
    }
  }
  return nullptr;
}

C::TextBlock FindDescendantTextBlock(X::DependencyObject const& root,
                                     bool require_non_empty,
                                     int depth = 0) {
  if (!root || depth > 10) {
    return nullptr;
  }
  if (auto tb = root.try_as<C::TextBlock>()) {
    if (tb.Visibility() == X::Visibility::Visible &&
        (!require_non_empty || !tb.Text().empty())) {
      return tb;
    }
  }
  const int32_t count = M::VisualTreeHelper::GetChildrenCount(root);
  for (int32_t i = 0; i < count; ++i) {
    if (auto found = FindDescendantTextBlock(M::VisualTreeHelper::GetChild(root, i),
                                             require_non_empty, depth + 1)) {
      return found;
    }
  }
  return nullptr;
}

struct WinUI3ControlMeasureCache;
thread_local WinUI3ControlMeasureCache* g_winui3_control_measure_cache = nullptr;

struct WinUI3ControlMeasureCache {
  HWND probe_hwnd = nullptr;
  H::DesktopWindowXamlSource source{nullptr};
  C::Canvas probe_canvas{nullptr};
  C::Button probe_button{nullptr};
  C::CheckBox probe_checkbox{nullptr};
  C::ComboBox probe_picker{nullptr};

  WinUI3ControlMeasureCache() { g_winui3_control_measure_cache = this; }

  ~WinUI3ControlMeasureCache() {
    g_winui3_control_measure_cache = nullptr;
    APTTYPE apt{};
    APTTYPEQUALIFIER qual{};
    if (FAILED(CoGetApartmentType(&apt, &qual))) {
      if (probe_button) (void)winrt::detach_abi(probe_button);
      if (probe_checkbox) (void)winrt::detach_abi(probe_checkbox);
      if (probe_picker) (void)winrt::detach_abi(probe_picker);
      if (probe_canvas) (void)winrt::detach_abi(probe_canvas);
      if (source) (void)winrt::detach_abi(source);
      probe_hwnd = nullptr;
      return;
    }
    Clear();
  }

  void Clear() {
    Guard("WinUI3ControlMeasureCache.Clear", [&] {
      probe_button = nullptr;
      probe_checkbox = nullptr;
      probe_picker = nullptr;
      if (probe_canvas) {
        probe_canvas.Children().Clear();
        probe_canvas = nullptr;
      }
      if (source) {
        auto closing = std::move(source);
        source = nullptr;
        closing.Content(nullptr);
        closing.Close();
      }
    });
    if (probe_hwnd) {
      if (IsWindow(probe_hwnd)) {
        DestroyWindow(probe_hwnd);
      }
      probe_hwnd = nullptr;
    }
  }

  bool EnsureHost(HWND ref_hwnd) {
    EnsureWinUI3MeasureProbeClass();
    int x = -32000;
    int y = -32000;
    if (ref_hwnd && IsWindow(ref_hwnd)) {
      RECT rc{};
      if (GetWindowRect(ref_hwnd, &rc)) {
        x = rc.left;
        y = rc.top;
      }
    }
    if (!probe_hwnd || !IsWindow(probe_hwnd)) {
      Clear();
      probe_hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kWinUI3MeasureProbeClass,
                                   L"", WS_POPUP, x, y, 800, 600, nullptr, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
      if (!probe_hwnd) {
        return false;
      }
      const HWND prev_fg = GetForegroundWindow();
      probe_canvas = C::Canvas();
      source = H::DesktopWindowXamlSource();
      source.Initialize(winrt::Microsoft::UI::GetWindowIdFromWindow(probe_hwnd));
      source.SiteBridge().ResizePolicy(
          winrt::Microsoft::UI::Content::ContentSizePolicy::ResizeContentToParentWindow);
      source.Content(probe_canvas);
      source.SiteBridge().MoveAndResize({0, 0, 800, 600});
      source.SiteBridge().Show();
      if (prev_fg && prev_fg != probe_hwnd && IsWindow(prev_fg) &&
          GetForegroundWindow() == probe_hwnd) {
        SetForegroundWindow(prev_fg);
      }
    } else if (ref_hwnd && IsWindow(ref_hwnd)) {
      HMONITOR ref_mon = MonitorFromWindow(ref_hwnd, MONITOR_DEFAULTTONEAREST);
      HMONITOR probe_mon = MonitorFromWindow(probe_hwnd, MONITOR_DEFAULTTONEAREST);
      if (ref_mon && ref_mon != probe_mon) {
        SetWindowPos(probe_hwnd, nullptr, x, y, 800, 600,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSIZE | SWP_HIDEWINDOW);
        if (source) {
          source.SiteBridge().MoveAndResize({0, 0, 800, 600});
        }
      }
    }
    return probe_hwnd != nullptr && source != nullptr && probe_canvas != nullptr;
  }

  X::ElementTheme ResolveTargetTheme(HWND ref_hwnd) const {
    if (ref_hwnd) {
      for (XamlView::State* s : g_root_views) {
        if (s && s->window == ref_hwnd && s->root_grid) {
          return s->root_grid.RequestedTheme();
        }
      }
    }
    Brightness b = ref_hwnd ? GetWindowBrightnessOverride(ref_hwnd) : Brightness::System;
    if (b == Brightness::System) {
      b = application_brightness.load();
    }
    switch (b) {
      case Brightness::Light:
        return X::ElementTheme::Light;
      case Brightness::Dark:
        return X::ElementTheme::Dark;
      case Brightness::System:
      default:
        return X::ElementTheme::Default;
    }
  }
};

}  // namespace

bool XamlView::MeasureControl(void* window,
                              const ControlMeasureOptions& options,
                              const std::vector<std::string>& items,
                              ControlMeasureResult* out_result) {
  if (!out_result) {
    return false;
  }
  *out_result = ControlMeasureResult{};
  out_result->backend = ViewBackend::WinUI3;
  HWND ref_hwnd = static_cast<HWND>(window);
  if (ref_hwnd && !IsWindow(ref_hwnd)) {
    ref_hwnd = nullptr;
  }
  out_result->scale_factor = ScaleFor(ref_hwnd);

  if (g_runtime_state != 1) {
    return false;
  }

  bool ok = false;
  Guard("XamlView::MeasureControl", [&] {
    if (!D::DispatcherQueue::GetForCurrentThread()) {
      return;
    }
    thread_local WinUI3ControlMeasureCache cache;
    if (!cache.EnsureHost(ref_hwnd)) {
      return;
    }

    cache.probe_canvas.RequestedTheme(cache.ResolveTargetTheme(ref_hwnd));
    if (auto xr = cache.probe_canvas.XamlRoot(); xr && xr.RasterizationScale() > 0.0) {
      out_result->scale_factor = xr.RasterizationScale();
    }

    C::Control control{nullptr};
    if (options.kind == ControlKind::Button) {
      if (!cache.probe_button) {
        cache.probe_button = C::Button();
        cache.probe_button.Tag(winrt::box_value(kButtonTag));
        cache.probe_button.Visibility(X::Visibility::Collapsed);
        cache.probe_canvas.Children().Append(cache.probe_button);
      }
      cache.probe_button.Content(winrt::box_value(ToHString(options.text)));
      control = cache.probe_button;
    } else if (options.kind == ControlKind::Checkbox) {
      if (!cache.probe_checkbox) {
        cache.probe_checkbox = C::CheckBox();
        cache.probe_checkbox.MinWidth(0.0);
        cache.probe_checkbox.MinHeight(0.0);
        cache.probe_checkbox.Visibility(X::Visibility::Collapsed);
        cache.probe_canvas.Children().Append(cache.probe_checkbox);
      }
      cache.probe_checkbox.MinWidth(0.0);
      cache.probe_checkbox.MinHeight(0.0);
      cache.probe_checkbox.Content(winrt::box_value(ToHString(options.text)));
      cache.probe_checkbox.IsChecked(options.checked);
      control = cache.probe_checkbox;
    } else if (options.kind == ControlKind::Picker) {
      if (!cache.probe_picker) {
        cache.probe_picker = C::ComboBox();
        cache.probe_picker.MinWidth(0.0);
        cache.probe_picker.Visibility(X::Visibility::Collapsed);
        cache.probe_canvas.Children().Append(cache.probe_picker);
      }
      cache.probe_picker.MinWidth(0.0);
      cache.probe_picker.Items().Clear();
      for (const auto& item : items) {
        cache.probe_picker.Items().Append(winrt::box_value(ToHString(item)));
      }
      cache.probe_picker.SelectedIndex(options.selected_index);
      control = cache.probe_picker;
    }

    if (!control) {
      return;
    }

    // Apply requested font properties (or restore Fluent defaults).
    const bool custom_family = !IsWindowsSystemUIFont(options.font_family);
    if (custom_family) {
      control.FontFamily(M::FontFamily(ResolveCustomWinUI3FontName(options.font_family)));
    } else {
      control.ClearValue(C::Control::FontFamilyProperty());
    }
    if (options.font_size > 0.0) {
      control.FontSize(options.font_size);
    } else {
      control.ClearValue(C::Control::FontSizeProperty());
    }
    if (options.font_weight > 0) {
      control.FontWeight(
          winrt::Windows::UI::Text::FontWeight{static_cast<uint16_t>(options.font_weight)});
    } else {
      control.ClearValue(C::Control::FontWeightProperty());
    }
    control.FontStyle(options.italic ? winrt::Windows::UI::Text::FontStyle::Italic
                                     : winrt::Windows::UI::Text::FontStyle::Normal);

    control.ClearValue(X::FrameworkElement::WidthProperty());
    control.ClearValue(X::FrameworkElement::HeightProperty());
    control.Visibility(X::Visibility::Visible);
    C::Canvas::SetLeft(control, 0.0);
    C::Canvas::SetTop(control, 0.0);

    control.ApplyTemplate();
    control.InvalidateMeasure();
    const float inf = std::numeric_limits<float>::infinity();
    control.Measure(winrt::Windows::Foundation::Size{inf, inf});
    cache.probe_canvas.UpdateLayout();
    control.Measure(winrt::Windows::Foundation::Size{inf, inf});
    const auto desired = control.DesiredSize();
    Size nat{static_cast<double>(desired.Width), static_cast<double>(desired.Height)};

    // Align natural_size with XamlView::GetIntrinsicSize() for newly created
    // WinUI 3 controls in the same window environment.
    if (options.kind == ControlKind::Button) {
      double text_w = 0.0;
      double text_h = 0.0;
      if (!options.text.empty()) {
        TextMeasureOptions text_opts{};
        text_opts.font_family = options.font_family;
        text_opts.font_size = control.FontSize() > 0.0 ? control.FontSize() : 14.0;
        text_opts.font_weight = static_cast<int>(control.FontWeight().Weight);
        text_opts.italic = options.italic;
        text_opts.line_limit = 1;
        const Size m = View::MeasureText(options.text, text_opts);
        text_w = m.width;
        text_h = m.height;
      }
      const double min_w = text_w > 0.0 ? (std::max)(44.0, std::ceil(text_w) + 24.0) : 80.0;
      const double min_h = text_h > 0.0 ? (std::max)(30.0, std::ceil(text_h) + 12.0) : 32.0;
      nat.width = (std::max)(nat.width, min_w);
      nat.height = (std::max)(nat.height, min_h);
    } else if (options.kind == ControlKind::Checkbox) {
      if (nat.width <= 0.0) nat.width = 20.0;
      if (nat.height <= 0.0) nat.height = 24.0;
    } else if (options.kind == ControlKind::Picker) {
      double max_item_width = 0.0;
      TextMeasureOptions text_opts{};
      text_opts.font_family = options.font_family;
      text_opts.font_size = control.FontSize() > 0.0 ? control.FontSize() : 14.0;
      text_opts.font_weight = options.font_weight > 0 ? options.font_weight : 400;
      text_opts.italic = options.italic;
      text_opts.line_limit = 1;
      for (const auto& item : items) {
        if (!item.empty()) {
          const Size m = View::MeasureText(item, text_opts);
          max_item_width = (std::max)(max_item_width, m.width);
        }
      }
      const double content_floor =
          max_item_width > 0.0 ? (std::ceil(max_item_width) + 54.0) : 100.0;
      nat.width = (std::max)(nat.width, content_floor);
      if (nat.height <= 0.0) nat.height = 32.0;
    }

    if (nat.width <= 0.0 && nat.height <= 0.0) {
      control.Visibility(X::Visibility::Collapsed);
      return;
    }

    out_result->valid = true;
    out_result->natural_size = nat;

    // Report native minimum_size only when the WinUI 3 template defines positive
    // MinWidth and MinHeight constraints.
    const double tmpl_min_w = control.MinWidth();
    const double tmpl_min_h = control.MinHeight();
    if (std::isfinite(tmpl_min_w) && std::isfinite(tmpl_min_h) && tmpl_min_w > 0.0 &&
        tmpl_min_h > 0.0) {
      out_result->has_minimum_size = true;
      out_result->minimum_size =
          Size{(std::min)(nat.width, tmpl_min_w), (std::min)(nat.height, tmpl_min_h)};
    }

    // Arrange the probe control at natural_size to inspect real visual-tree
    // ContentPresenter bounds and TextBlock::BaselineOffset().
    control.Width(nat.width);
    control.Height(nat.height);
    cache.probe_canvas.UpdateLayout();

    auto cp = FindDescendantContentPresenter(control);
    if (cp && cp.ActualWidth() > 0.0 && cp.ActualHeight() > 0.0) {
      try {
        auto origin = cp.TransformToVisual(control).TransformPoint(
            winrt::Windows::Foundation::Point{0.0f, 0.0f});
        const double left = static_cast<double>(origin.X);
        const double top = static_cast<double>(origin.Y);
        const double right = nat.width - (left + cp.ActualWidth());
        const double bottom = nat.height - (top + cp.ActualHeight());
        auto clamp_tiny = [](double v) { return (v < 0.0 && v > -1e-2) ? 0.0 : v; };
        const double ct = clamp_tiny(top);
        const double cr = clamp_tiny(right);
        const double cb = clamp_tiny(bottom);
        const double cl = clamp_tiny(left);
        if (ct >= 0.0 && cr >= 0.0 && cb >= 0.0 && cl >= 0.0 && cl + cr <= nat.width + 1e-2 &&
            ct + cb <= nat.height + 1e-2) {
          out_result->has_content_insets = true;
          out_result->content_insets = EdgeInsets{ct, cr, cb, cl};
        }
      } catch (...) {
      }
    }
    if (!out_result->has_content_insets) {
      const auto pad = control.Padding();
      const auto border = control.BorderThickness();
      const double ct = (std::max)(0.0, pad.Top + border.Top);
      const double cr = (std::max)(0.0, pad.Right + border.Right);
      const double cb = (std::max)(0.0, pad.Bottom + border.Bottom);
      const double cl = (std::max)(0.0, pad.Left + border.Left);
      if (std::isfinite(ct) && std::isfinite(cr) && std::isfinite(cb) && std::isfinite(cl) &&
          cl + cr <= nat.width + 1e-2 && ct + cb <= nat.height + 1e-2) {
        out_result->has_content_insets = true;
        out_result->content_insets = EdgeInsets{ct, cr, cb, cl};
      }
    }

    C::TextBlock tb = cp ? FindDescendantTextBlock(cp, /*require_non_empty=*/true) : nullptr;
    if (!tb && cp) {
      tb = FindDescendantTextBlock(cp, /*require_non_empty=*/false);
    }
    if (!tb) {
      tb = FindDescendantTextBlock(control, /*require_non_empty=*/true);
    }
    if (!tb) {
      tb = FindDescendantTextBlock(control, /*require_non_empty=*/false);
    }
    if (tb) {
      try {
        const double bo = tb.BaselineOffset();
        if (std::isfinite(bo) && bo > 0.0) {
          auto origin = tb.TransformToVisual(control).TransformPoint(
              winrt::Windows::Foundation::Point{0.0f, 0.0f});
          const double baseline = static_cast<double>(origin.Y) + bo;
          if (std::isfinite(baseline) && baseline > 0.0 && baseline <= nat.height + 0.5) {
            out_result->has_baseline = true;
            out_result->baseline_from_top = (std::min)(baseline, nat.height);
          }
        }
      } catch (...) {
      }
    }

    control.ClearValue(X::FrameworkElement::WidthProperty());
    control.ClearValue(X::FrameworkElement::HeightProperty());
    control.Visibility(X::Visibility::Collapsed);
    ok = true;
  });
  return ok;
}

void XamlView::ReleaseControlMeasureResources() {
  if (g_winui3_control_measure_cache) {
    g_winui3_control_measure_cache->Clear();
  }
}

void XamlView::SyncWindowBackground(void* window, Color color) {
  HWND hwnd = static_cast<HWND>(window);
  if (!hwnd || g_root_views.empty()) {
    return;
  }
  Guard("SyncWindowBackground", [hwnd, color] {
    for (XamlView::State* s : g_root_views) {
      if (!s || s->window != hwnd) {
        continue;
      }
      const bool transparent = color.a < 255;
      const bool no_redirection =
          (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0;
      const Color bg =
          (transparent && (color.a == 0 || !no_redirection)) ? Color{0, 0, 0, 0} : color;
      if (s->shadow_receiver) {
        s->shadow_receiver.Background(Brush(bg));
      } else if (s->canvas) {
        s->canvas.Background(Brush(bg));
      }
      s->ApplyRootTransparency(transparent);
      if (transparent) {
        s->ApplyRootThemeFromBrightness();
      }
      s->layout_dirty = true;
      XamlView::FlushRoots();
      break;
    }
  });
}

void XamlView::SyncWindowBrightness(void* window) {
  HWND hwnd = static_cast<HWND>(window);
  if (!hwnd || g_root_views.empty()) {
    return;
  }
  Guard("SyncWindowBrightness", [hwnd] {
    for (XamlView::State* s : g_root_views) {
      if (!s || s->window != hwnd) {
        continue;
      }
      s->ApplyRootThemeFromBrightness();
      s->layout_dirty = true;
      XamlView::FlushRoots();
      break;
    }
  });
}

void XamlView::SyncAllWindowBrightnesses() {
  if (g_root_views.empty()) {
    return;
  }
  Guard("SyncAllWindowBrightnesses", [] {
    bool any_dirty = false;
    for (XamlView::State* s : g_root_views) {
      if (!s) {
        continue;
      }
      s->ApplyRootThemeFromBrightness();
      s->layout_dirty = true;
      any_dirty = true;
    }
    if (any_dirty) {
      XamlView::FlushRoots();
    }
  });
}

bool XamlView::HasRootForWindow(void* window) {
  HWND hwnd = static_cast<HWND>(window);
  if (!hwnd || !IsWindow(hwnd) || g_root_views.empty()) {
    return false;
  }
  for (XamlView::State* s : g_root_views) {
    if (s && s->window == hwnd) {
      return true;
    }
  }
  return false;
}

void XamlView::FlushRoots() {
  if (g_flush_pending || g_root_views.empty()) {
    return;
  }
  bool any_dirty = false;
  for (XamlView::State* s : g_root_views) {
    if (s && s->layout_dirty) {
      any_dirty = true;
      break;
    }
  }
  if (!any_dirty) {
    return;
  }
  Guard("FlushRoots", [] {
    auto queue = D::DispatcherQueue::GetForCurrentThread();
    if (!queue) {
      return;
    }
    g_flush_pending = true;
    const bool queued = queue.TryEnqueue(D::DispatcherQueueHandler([] {
      const bool perf_on = winui3_perf::Enabled();
      const int64_t flush_t0 = perf_on ? winui3_perf::NowTicks() : 0;
      const int64_t dirty_marks = perf_on ? winui3_perf::ConsumeMarkDirty() : 0;
      g_flush_pending = false;
      auto roots = g_root_views;
      bool any_loaded = false;
      for (XamlView::State* s : roots) {
        if (std::find(g_root_views.begin(), g_root_views.end(), s) == g_root_views.end()) {
          continue;
        }
        if (s && s->layout_dirty && s->root_grid && s->canvas && s->canvas.IsLoaded()) {
          s->layout_dirty = false;
          any_loaded = true;
          Guard("FlushRoots.UpdateLayout", [s, perf_on] {
            const int64_t layout_t0 = perf_on ? winui3_perf::NowTicks() : 0;
            s->root_grid.UpdateLayout();
            if (perf_on) {
              winui3_perf::RecordSince(layout_t0, "updateLayout", 1);
            }
          });
        }
      }
      if (any_loaded && g_render_tick_token.value == 0) {
        Guard("FlushRoots.RenderTick", [] {
          g_render_tick_token = M::CompositionTarget::Rendering([](auto&&, auto&&) {
            if (g_render_tick_token.value != 0) {
              const auto token = g_render_tick_token;
              g_render_tick_token = {};
              M::CompositionTarget::Rendering(token);
            }
          });
        });
      }
      if (perf_on) {
        winui3_perf::RecordSince(flush_t0, "flushRoots", dirty_marks);
      }
    }));
    if (!queued) {
      g_flush_pending = false;
    }
  });
}

void* XamlView::CreateControl(ViewKind kind, const std::string& text) {
  try {
    X::FrameworkElement element{nullptr};
    switch (kind) {
      case ViewKind::Label: {
        C::TextBlock block;
        block.Text(ToHString(text));
        block.TextWrapping(X::TextWrapping::Wrap);
        // Host TextBlock inside a Canvas so Border's finite Height never
        // constrains TextBlock's vertical measure pass: WinUI 3 otherwise drops
        // the last wrapped line with CharacterEllipsis whenever frame.height is
        // shorter than MaxLines * LineHeight (e.g. BaselineToBaseline spacing).
        C::Canvas host;
        host.Children().Append(block);
        C::Border border;
        border.Padding(X::Thickness{0, 0, 0, 0});
        border.Background(Brush(Color{0, 0, 0, 0}));
        border.Child(host);
        border.Tag(winrt::box_value(kLabelTag));
        element = border;
        break;
      }
      case ViewKind::Button: {
        C::Button button;
        button.Content(winrt::box_value(ToHString(text)));
        button.Tag(winrt::box_value(kButtonTag));
        element = button;
        break;
      }
      case ViewKind::TextField: {
        C::TextBox box;
        const auto htext = ToHString(text);
        box.Text(htext);
        if (!htext.empty()) {
          box.SelectionStart(static_cast<int32_t>(htext.size()));
        }
        C::PasswordBox password;
        password.Visibility(X::Visibility::Collapsed);
        C::Grid grid;
        grid.Children().Append(box);
        grid.Children().Append(password);
        grid.Tag(winrt::box_value(kTextFieldTag));
        element = grid;
        break;
      }
      case ViewKind::ImageView: {
        C::Image image;
        image.Stretch(M::Stretch::Uniform);
        C::Border border;
        border.Padding(X::Thickness{0, 0, 0, 0});
        border.Background(nullptr);
        border.Child(image);
        border.Tag(winrt::box_value(kImageViewTag));
        element = border;
        break;
      }
      case ViewKind::Container:
      default:
        return nullptr;
    }
    return winrt::detach_abi(element.as<IInspectable>());
  } catch (const winrt::hresult_error& error) {
    Log("creating a control", error);
    return nullptr;
  }
}

XamlView::XamlView(ViewInternal::Impl& impl, void* native, bool owned)
    : state_(std::make_unique<State>()) {
  auto& s = *state_;
  s.impl = &impl;
  s.owned = owned;
  winui3_perf::AddXamlView(1);
  Guard("creating a view", [&] {
    if (!owned) {
      // A window's root: an island over its client area. Wrap the content
      // Canvas beside a background Border inside a root Grid so descendant
      // ThemeShadows can attach the sibling Border as their shadow receiver.
      s.window = static_cast<HWND>(native);
      s.root_grid = C::Grid();
      s.shadow_receiver = C::Border();
      s.shadow_receiver.Background(Brush(Color{0, 0, 0, 0}));
      s.shadow_receiver.IsHitTestVisible(false);
      s.canvas = C::Canvas();
      s.canvas.Background(Brush(Color{0, 0, 0, 0}));  // hit-testable, invisible
      s.ApplyRootThemeFromBrightness();
      s.root_grid.Children().Append(s.shadow_receiver);
      s.root_grid.Children().Append(s.canvas);
      s.element = s.canvas;
      const bool no_activate = (GetWindowLongPtrW(s.window, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0;
      const HWND prev_fg = no_activate ? GetForegroundWindow() : nullptr;
      s.source = H::DesktopWindowXamlSource();
      s.source.Initialize(winrt::Microsoft::UI::GetWindowIdFromWindow(s.window));
      s.source.SiteBridge().ResizePolicy(
          winrt::Microsoft::UI::Content::ContentSizePolicy::ResizeContentToParentWindow);
      s.source.Content(s.root_grid);
      if (HANDLE translucent = GetPropW(s.window, L"NativeAPITranslucentBackground")) {
        const bool no_redirection =
            (GetWindowLongPtrW(s.window, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) != 0;
        if (no_redirection) {
          const auto stored = reinterpret_cast<uintptr_t>(translucent);
          const Color bg{
              static_cast<unsigned char>((stored >> 16) & 0xFF),
              static_cast<unsigned char>((stored >> 8) & 0xFF),
              static_cast<unsigned char>(stored & 0xFF),
              static_cast<unsigned char>((stored >> 24) & 0xFF),
          };
          if (bg.a > 0 && s.shadow_receiver) {
            s.shadow_receiver.Background(Brush(bg));
          }
        }
        s.ApplyRootTransparency(true);
      }
      s.FitIsland();
      s.source.SiteBridge().Show();
      // Re-apply non-activating focus subclasses to newly created WinUI 3
      // DesktopChildSiteBridge / InputSite child HWNDs so clicking inside a
      // non-activating popup/menu never steals focus from the owner window.
      detail::RefreshWindowFocusPolicy(s.window);
      if (no_activate && prev_fg && prev_fg != s.window && IsWindow(prev_fg) &&
          GetForegroundWindow() == s.window) {
        SetForegroundWindow(prev_fg);
      }
      g_root_views.push_back(state_.get());
      s.registered_root = true;
      winui3_perf::AddRootIsland(1);
      // Measuring needs a live tree; lay out again once there is one and force
      // an immediate visual commit so popup windows resized before Loaded paint
      // on frame 1 rather than staying blank until a hover/input mutation.
      State* state = state_.get();
      ViewInternal::Impl* root = &impl;
      s.loaded = s.canvas.Loaded(winrt::auto_revoke, [state, root](auto&&, auto&&) {
        Guard("Loaded.FitIsland", [state] {
          const bool perf_on = winui3_perf::Enabled();
          const int64_t t0 = perf_on ? winui3_perf::NowTicks() : 0;
          const int64_t visited = InvalidateSubtree(state->root_grid);
          if (perf_on) {
            winui3_perf::RecordSince(t0, "invalidateSubtree", visited);
          }
          state->FitIsland(/*defer_layout=*/true);
          state->HookXamlRootScaleChanged();
        });
        root->OnNativeResized();
        state->layout_dirty = true;
        XamlView::FlushRoots();
      });
      return;  // impl.native stays the HWND: Window's cache compares against it
    }
    if (native) {
      IInspectable inspectable{nullptr};
      winrt::attach_abi(inspectable, native);  // takes CreateControl's reference
      s.element = inspectable.as<X::FrameworkElement>();
    } else {
      s.canvas = C::Canvas();
      s.container_border = C::Border();
      s.container_border.Background(Brush(Color{0, 0, 0, 0}));  // hit-testable, invisible
      s.clip_border = C::Border();
      s.clip_border.Padding(X::Thickness{0, 0, 0, 0});
      s.clip_border.Background(nullptr);
      s.clip_border.HorizontalAlignment(X::HorizontalAlignment::Stretch);
      s.clip_border.VerticalAlignment(X::VerticalAlignment::Stretch);
      s.clip_border.Child(s.canvas);
      s.container_host = C::Grid();
      s.container_host.Tag(winrt::box_value(kContainerTag));
      s.container_host.Children().Append(s.container_border);
      s.container_host.Children().Append(s.clip_border);
      s.element = s.container_host;
    }
    s.kind = KindOf(s.element);
    switch (s.kind) {
      case ViewKind::Label:
        s.label_border = s.element.as<C::Border>();
        if (auto host = s.label_border.Child().try_as<C::Canvas>()) {
          if (host.Children().Size() > 0) {
            s.label_text = host.Children().GetAt(0).try_as<C::TextBlock>();
          }
        } else {
          s.label_text = s.label_border.Child().try_as<C::TextBlock>();
        }
        if (s.label_text) {
          s.cached_text = winrt::to_string(s.label_text.Text());
          s.full_label_text = s.cached_text;
          s.has_cached_text = true;
        }
        break;
      case ViewKind::Button:
        s.button = s.element.as<C::Button>();
        s.cached_text =
            winrt::to_string(winrt::unbox_value_or<winrt::hstring>(s.button.Content(), winrt::hstring()));
        s.has_cached_text = true;
        break;
      case ViewKind::TextField:
        s.field_host = s.element.as<C::Grid>();
        s.text_box = s.field_host.Children().GetAt(0).as<C::TextBox>();
        s.password_box = s.field_host.Children().GetAt(1).as<C::PasswordBox>();
        s.text_box.VerticalContentAlignment(X::VerticalAlignment::Center);
        s.password_box.VerticalContentAlignment(X::VerticalAlignment::Center);
        s.InstallTextFieldContextMenus();
        s.EnsureTextFieldPlaceholderThemeDictionaries();
        s.HookTextFieldThemeChanged();
        s.EnsureTextFieldTemplatePartsOnLoad();
        break;
      case ViewKind::ImageView:
        if (auto border = s.element.try_as<C::Border>()) {
          s.image_border = border;
          s.image = border.Child().try_as<C::Image>();
        } else {
          s.image = s.element.try_as<C::Image>();
        }
        break;
      case ViewKind::Canvas:
        if (auto grid = s.element.try_as<C::Grid>()) {
          for (auto const& child : grid.Children()) {
            if (auto border = child.try_as<C::Border>()) {
              if (auto content = border.Child().try_as<C::Panel>()) {
                s.clip_border = border;
                s.canvas_content = content;
                break;
              }
            }
          }
        }
        break;
      case ViewKind::Toggle:
      case ViewKind::Checkbox:
      case ViewKind::Slider:
      case ViewKind::Picker:
      case ViewKind::ScrollView:
        s.generic_control = s.element.try_as<C::Control>();
        break;
      case ViewKind::ProgressBar:
        if (auto grid = s.element.try_as<C::Grid>(); grid && grid.Children().Size() >= 2) {
          s.progress_bar = grid.Children().GetAt(0).try_as<C::ProgressBar>();
          s.progress_ring = grid.Children().GetAt(1).try_as<C::ProgressRing>();
        } else {
          s.progress_bar = s.element.try_as<C::ProgressBar>();
        }
        break;
      case ViewKind::Separator:
        break;
      case ViewKind::Container:
      default:
        if (!s.canvas) s.canvas = s.element.try_as<C::Canvas>();
        break;
    }
    impl.native = winrt::get_abi(s.element.as<IInspectable>());
    s.InstallStateTrackers();
  });
}

XamlView::~XamlView() {
  auto& s = *state_;
  winui3_perf::AddXamlView(-1);
  if (s.perf_has_image_bitmap) {
    s.perf_has_image_bitmap = false;
    winui3_perf::AddWriteableBitmap(-1);
  }
  s.current_image.reset();
  s.has_image_source = false;
  s.RemoveStateTrackers();
  StopListening();
  ObserveResize(false);
  CancelFrameFence();
  s.CloseIsland();
  Guard("destroying a view", [&] {
    s.text_context_requested.revoke();
    s.password_context_requested.revoke();
    s.focus_when_loaded.revoke();
    s.text_box_theme_changed.revoke();
    s.password_box_theme_changed.revoke();
    s.shadow_when_loaded.revoke();
    s.text_box_loaded.revoke();
    s.password_box_loaded.revoke();
    s.ClearClip();
    s.ClearCompositionShadow();
    s.clip_border = nullptr;
    s.canvas_content = nullptr;
    s.canvas_border = nullptr;
    s.image_border = nullptr;
    // Leave the parent's children, so nothing refers to a dead element.
    if (s.owned && s.element) {
      if (auto parent = M::VisualTreeHelper::GetParent(s.element).try_as<C::Panel>()) {
        uint32_t index = 0;
        if (parent.Children().IndexOf(s.element, index)) parent.Children().RemoveAt(index);
      }
    }
  });
}

// ---------------------------------------------------------------------------
// The seam
// ---------------------------------------------------------------------------

void XamlView::SetFrame(Rectangle frame) {
  auto& s = *state_;
  if (s.window) return;  // a root follows the window
  const bool first = !s.has_frame;
  if (!first && s.frame.x == frame.x && s.frame.y == frame.y &&
      s.frame.width == frame.width && s.frame.height == frame.height) {
    return;
  }
  const Rectangle prev = s.frame;
  const bool x_changed = first || prev.x != frame.x;
  const bool y_changed = first || prev.y != frame.y;
  const bool w_changed = first || prev.width != frame.width;
  const bool h_changed = first || prev.height != frame.height;
  const bool size_changed = w_changed || h_changed;
  s.frame = frame;
  s.has_frame = true;
  Guard("SetFrame", [&] {
    if (s.kind == ViewKind::Toggle) {
      // WinUI 3 ToggleSwitch draws its 20-DIP pill centered vertically inside
      // a 40-DIP template (10 top + 20 pill + 10 bottom). Give the element its
      // full 40-DIP template height and shift Canvas.Top so the pill centers
      // inside `frame` without clipping.
      constexpr double kToggleTemplateHeight = 40.0;
      const double actual_w = (std::max)(40.0, frame.width);
      const double actual_h = (std::max)(kToggleTemplateHeight, frame.height);
      const double top_offset = (actual_h - frame.height) * 0.5;
      if (x_changed) C::Canvas::SetLeft(s.element, frame.x);
      if (y_changed || h_changed) C::Canvas::SetTop(s.element, frame.y - top_offset);
      if (w_changed) s.element.Width(actual_w);
      if (h_changed) s.element.Height(actual_h);
    } else if (s.kind == ViewKind::Slider) {
      // WinUI 3 Slider centers its 20-DIP circular thumb inside a 32-DIP
      // template; keep at least 32 DIPs centered on `frame` so compact rows
      // never clip the bottom of the thumb.
      constexpr double kSliderTemplateHeight = 32.0;
      const double actual_h = (std::max)(kSliderTemplateHeight, frame.height);
      const double top_offset = (actual_h - frame.height) * 0.5;
      if (x_changed) C::Canvas::SetLeft(s.element, frame.x);
      if (y_changed || h_changed) C::Canvas::SetTop(s.element, frame.y - top_offset);
      if (w_changed) s.element.Width((std::max)(0.0, frame.width));
      if (h_changed) s.element.Height(actual_h);
    } else {
      if (x_changed) C::Canvas::SetLeft(s.element, frame.x);
      if (y_changed) C::Canvas::SetTop(s.element, frame.y);
      if (w_changed) s.element.Width((std::max)(0.0, frame.width));
      if (h_changed) s.element.Height((std::max)(0.0, frame.height));
      if ((w_changed || h_changed) && s.label_text) {
        if (w_changed && s.line_limit > 0) {
          s.SyncLabelDisplay();
        }
        s.SyncLabelTextLayout();
      }
      if (size_changed && s.progress_ring) {
        const double ring_d = (std::max)(12.0, (std::min)(frame.width, frame.height));
        s.progress_ring.Width(ring_d);
        s.progress_ring.Height(ring_d);
      }
      if (h_changed && s.button) {
        if (first) {
          s.button.MinWidth(0.0);
          s.button.MinHeight(0.0);
        }
        if (frame.height > 0.0 && frame.height < 30.0) {
          s.button.Padding(X::Thickness{8.0, 0.0, 8.0, 0.0});
          s.button.VerticalContentAlignment(X::VerticalAlignment::Center);
        } else {
          s.button.ClearValue(C::Control::PaddingProperty());
        }
      }
    }
    if (size_changed) {
      if (s.corner_radius > 0.0 || s.applied_corner_radius > 0.0) {
        s.ApplyCornerRadius();
      }
      if (s.clip_to_bounds) {
        s.UpdateClip();
      }
      if ((s.kind == ViewKind::ScrollView || s.clip_to_bounds) && s.element.IsLoaded()) {
        s.element.InvalidateMeasure();
        s.element.InvalidateArrange();
      }
      if (s.has_shadow) {
        s.RefreshShadow();
      }
    }
    s.MarkOwnRootDirty();
    if (!View::IsUpdating()) {
      XamlView::FlushRoots();
    }
  });
}

Rectangle XamlView::GetFrame() const {
  auto& s = *state_;
  if (s.window) {
    RECT rect{};
    GetClientRect(s.window, &rect);
    const double scale = ScaleFor(s.window);
    return Rectangle{0, 0, (rect.right - rect.left) / scale, (rect.bottom - rect.top) / scale};
  }
  if (s.has_frame) return s.frame;
  Rectangle frame{0, 0, 0, 0};
  Guard("GetFrame", [&] {
    frame.width = s.element.ActualWidth();
    frame.height = s.element.ActualHeight();
  });
  return frame;
}

Rectangle XamlView::GetBoundsInRoot(const XamlView* root) const {
  auto& s = *state_;
  if (s.window) {
    const Rectangle own = GetFrame();
    return Rectangle{0.0, 0.0, own.width, own.height};
  }
  if (s.element) {
    bool resolved = false;
    Rectangle bounds{0.0, 0.0, 0.0, 0.0};
    Guard("GetBoundsInRoot", [&] {
      // Prefer XamlRoot().Content() over View::Impl::Root() so views inside
      // ScrollViewer/VirtualList (whose content_view has no View parent pointer)
      // still report exact window-root coordinates including scroll offsets.
      X::UIElement target_root = root ? root->state_->element : X::UIElement{nullptr};
      if (auto xr = s.element.XamlRoot(); xr) {
        if (auto content = xr.Content()) {
          target_root = content;
        }
      }
      if (s.element.IsLoaded() && target_root) {
        if (Same(s.element, target_root)) {
          const Rectangle own = GetFrame();
          bounds = Rectangle{0.0, 0.0, own.width, own.height};
        } else {
          auto transform = s.element.TransformToVisual(target_root);
          auto origin = transform.TransformPoint(winrt::Windows::Foundation::Point{0.0f, 0.0f});
          double width = s.element.ActualWidth();
          double height = s.element.ActualHeight();
          if (width == 0.0 && height == 0.0 && s.has_frame) {
            width = s.frame.width;
            height = s.frame.height;
          }
          if ((s.kind == ViewKind::Toggle || s.kind == ViewKind::Slider) && s.has_frame &&
              height > s.frame.height) {
            origin.Y += static_cast<float>((height - s.frame.height) * 0.5);
            height = s.frame.height;
          }
          bounds = Rectangle{origin.X, origin.Y, width, height};
        }
        resolved = true;
      }
    });
    if (resolved) {
      return bounds;
    }
  }
  if (!root || this == root) {
    const Rectangle own = GetFrame();
    return Rectangle{0.0, 0.0, own.width, own.height};
  }
  return s.impl->AccumulateBoundsInRoot(*root->state_->impl);
}

namespace {

IDWriteFactory* GetWinUI3DirectWriteFactory() {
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

bool IsWinUI3GenericFamily(const std::string& family) {
  return family.empty() || family == "system-ui" || family == "-apple-system" ||
         family == "BlinkMacSystemFont" || family == "sans-serif" || family == "ui-sans-serif" ||
         family == "monospace" || family == "ui-monospace" || family == "serif" ||
         family == "ui-serif";
}

std::wstring ResolveWinUI3DWriteFamily(IDWriteFactory* factory,
                                       const std::optional<std::string>& requested,
                                       bool* out_is_fallback,
                                       std::string* out_resolved_utf8) {
  if (out_is_fallback) *out_is_fallback = false;
  if (out_resolved_utf8) out_resolved_utf8->clear();

  const std::string req_str = requested.value_or("");
  std::wstring target;
  if (IsWindowsSystemUIFont(req_str)) {
    target = L"Segoe UI Variable Text";
  } else {
    const winrt::hstring mapped = ResolveCustomWinUI3FontName(req_str);
    target.assign(mapped.c_str(), mapped.size());
  }

  IDWriteFontCollection* collection = nullptr;
  if (!factory || FAILED(factory->GetSystemFontCollection(&collection, FALSE)) || !collection) {
    if (out_resolved_utf8) *out_resolved_utf8 = WStringToString(target);
    return target;
  }

  UINT32 idx = 0;
  BOOL exists = FALSE;
  if (FAILED(collection->FindFamilyName(target.c_str(), &idx, &exists)) || !exists) {
    if (!IsWinUI3GenericFamily(req_str) && out_is_fallback) {
      *out_is_fallback = true;
    }
    if (FAILED(collection->FindFamilyName(L"Segoe UI Variable Text", &idx, &exists)) || !exists) {
      if (FAILED(collection->FindFamilyName(L"Segoe UI", &idx, &exists)) || !exists) {
        idx = 0;
        exists = collection->GetFontFamilyCount() > 0 ? TRUE : FALSE;
      }
    }
  }

  std::wstring resolved = target;
  if (exists) {
    IDWriteFontFamily* fam = nullptr;
    if (SUCCEEDED(collection->GetFontFamily(idx, &fam)) && fam) {
      IDWriteLocalizedStrings* names = nullptr;
      if (SUCCEEDED(fam->GetFamilyNames(&names)) && names) {
        UINT32 name_idx = 0;
        BOOL has_en = FALSE;
        if (FAILED(names->FindLocaleName(L"en-US", &name_idx, &has_en)) || !has_en) {
          name_idx = 0;
        }
        UINT32 len = 0;
        if (SUCCEEDED(names->GetStringLength(name_idx, &len)) && len > 0) {
          std::wstring buf(len + 1, L'\0');
          if (SUCCEEDED(names->GetString(name_idx, buf.data(), len + 1))) {
            buf.resize(len);
            resolved = buf;
          }
        }
        names->Release();
      }
      fam->Release();
    }
  }
  collection->Release();
  if (out_resolved_utf8) {
    *out_resolved_utf8 = WStringToString(resolved);
  }
  return resolved;
}

void InspectWinUI3TextWithDirectWrite(const std::wstring& wide_text,
                                      const std::wstring& resolved_family,
                                      double font_size,
                                      int font_weight,
                                      bool italic,
                                      double tracking,
                                      double line_height,
                                      int max_lines,
                                      bool wrap,
                                      double offset_x,
                                      double offset_y,
                                      double layout_width,
                                      double view_width,
                                      double view_height,
                                      bool has_live_baseline,
                                      double live_baseline,
                                      bool live_is_trimmed,
                                      ViewTextDiagnostics& td,
                                      ViewDiagnostics& diag) {
  if (wide_text.empty()) {
    td.has_line_count = true;
    td.line_count = 0;
    td.has_baselines = false;
    td.has_ink_bounds = true;
    td.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_layout_bounds = true;
    td.layout_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};
    td.has_truncation = true;
    td.is_truncated = false;
    diag.has_content_overflow = true;
    diag.overflows_horizontally = false;
    diag.overflows_vertically = false;
    diag.clipped_by_self_overflow = false;
    return;
  }

  IDWriteFactory* factory = GetWinUI3DirectWriteFactory();
  if (!factory) {
    if (has_live_baseline && live_baseline > 0.0) {
      td.has_baselines = true;
      td.first_baseline = offset_y + live_baseline;
      td.last_baseline = offset_y + live_baseline;
    }
    td.has_truncation = true;
    td.is_truncated = live_is_trimmed;
    return;
  }

  const FLOAT sz = static_cast<FLOAT>(font_size > 0.0 ? font_size : 14.0);
  const auto wt = static_cast<DWRITE_FONT_WEIGHT>(
      font_weight > 0 ? (std::clamp)(font_weight, 100, 900) : 400);
  const DWRITE_FONT_STYLE style =
      italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
  IDWriteTextFormat* format = nullptr;
  if (FAILED(factory->CreateTextFormat(resolved_family.c_str(), nullptr, wt, style,
                                       DWRITE_FONT_STRETCH_NORMAL, sz, L"", &format)) ||
      !format) {
    return;
  }
  format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
  if (line_height > 0.0) {
    format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, static_cast<FLOAT>(line_height),
                           static_cast<FLOAT>(line_height * 0.8));
  }

  const FLOAT max_w = (wrap && layout_width > 0.0)
                          ? static_cast<FLOAT>(layout_width)
                          : 1.0e5f;
  const FLOAT max_h = 1.0e5f;
  IDWriteTextLayout* layout = nullptr;
  const HRESULT layout_hr = factory->CreateTextLayout(
      wide_text.c_str(), static_cast<UINT32>(wide_text.size()), format, max_w, max_h, &layout);
  format->Release();
  if (FAILED(layout_hr) || !layout) {
    return;
  }

  if (tracking != 0.0) {
    IDWriteTextLayout1* layout1 = nullptr;
    if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1),
                                         reinterpret_cast<void**>(&layout1))) &&
        layout1) {
      const DWRITE_TEXT_RANGE range{0, static_cast<UINT32>(wide_text.size())};
      layout1->SetCharacterSpacing(0.0f, static_cast<FLOAT>(tracking), 0.0f, range);
      layout1->Release();
    }
  }

  DWRITE_TEXT_METRICS tm{};
  bool has_metrics = SUCCEEDED(layout->GetMetrics(&tm));
  if (has_metrics) {
    // Tighten layoutHeight (and unwrapped layoutWidth) to finite content bounds
    // so GetOverhangMetrics returns exact tight ink edges without large-float loss.
    const FLOAT tight_h = (std::max)(1.0f, tm.height);
    layout->SetMaxHeight(tight_h);
    if (!wrap) {
      const FLOAT tight_w =
          (std::max)(1.0f, (std::max)(tm.width, tm.widthIncludingTrailingWhitespace));
      layout->SetMaxWidth(tight_w);
    }
    has_metrics = SUCCEEDED(layout->GetMetrics(&tm));
  }
  bool truncated_by_limit = live_is_trimmed;

  if (has_metrics) {
    UINT32 total_lines = tm.lineCount;
    UINT32 effective_lines = total_lines;
    std::vector<DWRITE_LINE_METRICS> line_metrics(total_lines);
    UINT32 actual_count = 0;
    const bool has_lines =
        total_lines > 0 &&
        SUCCEEDED(layout->GetLineMetrics(line_metrics.data(), total_lines, &actual_count)) &&
        actual_count > 0;

    if (has_lines) {
      if (max_lines > 0 && actual_count > static_cast<UINT32>(max_lines)) {
        effective_lines = static_cast<UINT32>(max_lines);
        truncated_by_limit = true;
      } else {
        effective_lines = actual_count;
      }
      td.has_line_count = true;
      td.line_count = static_cast<int>(effective_lines);

      double first_bl = static_cast<double>(line_metrics[0].baseline);
      double y_acc = 0.0;
      for (UINT32 i = 0; i + 1 < effective_lines; ++i) {
        y_acc += static_cast<double>(line_metrics[i].height);
      }
      double last_bl = y_acc + static_cast<double>(line_metrics[effective_lines - 1].baseline);
      double single_line_baseline_shift = 0.0;
      if (has_live_baseline && live_baseline > 0.0) {
        const double baseline_shift = live_baseline - first_bl;
        first_bl = live_baseline;
        last_bl += baseline_shift;
        if (effective_lines == 1) {
          single_line_baseline_shift = baseline_shift;
        }
      }
      td.has_baselines = true;
      td.first_baseline = offset_y + first_bl;
      td.last_baseline = offset_y + last_bl;

      double total_h = 0.0;
      for (UINT32 i = 0; i < effective_lines; ++i) {
        total_h += static_cast<double>(line_metrics[i].height);
      }
      const double box_w = tm.width > 0.0f ? static_cast<double>(tm.width)
                                           : static_cast<double>(tm.widthIncludingTrailingWhitespace);
      td.has_layout_bounds = true;
      td.layout_bounds = Rectangle{
          offset_x + static_cast<double>(tm.left),
          offset_y + static_cast<double>(tm.top),
          (std::max)(0.0, box_w),
          (std::max)(0.0, total_h),
      };

      DWRITE_OVERHANG_METRICS oh{};
      if (SUCCEEDED(layout->GetOverhangMetrics(&oh))) {
        const double l_ref_w = static_cast<double>(tm.layoutWidth);
        const double l_ref_h = static_cast<double>(tm.layoutHeight);
        // Overhangs are relative to layout box edges when layout box is finite.
        const double ink_l = offset_x - static_cast<double>(oh.left);
        const double ink_t = offset_y - static_cast<double>(oh.top) + single_line_baseline_shift;
        const double ink_r = (l_ref_w < 1.0e6)
                                 ? (offset_x + l_ref_w + static_cast<double>(oh.right))
                                 : (td.layout_bounds.x + td.layout_bounds.width);
        const double ink_b =
            ((effective_lines == actual_count && l_ref_h < 1.0e6)
                 ? (offset_y + l_ref_h + static_cast<double>(oh.bottom))
                 : (td.layout_bounds.y + td.layout_bounds.height)) +
            single_line_baseline_shift;
        if (std::isfinite(ink_l) && std::isfinite(ink_t) && std::isfinite(ink_r) &&
            std::isfinite(ink_b) && ink_r >= ink_l && ink_b >= ink_t) {
          td.has_ink_bounds = true;
          td.ink_bounds = Rectangle{ink_l, ink_t, ink_r - ink_l, ink_b - ink_t};
        }
      }
    }
  }

  layout->Release();

  if (max_lines == 1 && layout_width > 0.0 && td.has_layout_bounds &&
      td.layout_bounds.width > layout_width + 0.5) {
    truncated_by_limit = true;
  }

  const bool overflows_h =
      (view_width > 0.0) &&
      ((td.has_layout_bounds &&
        (td.layout_bounds.x + td.layout_bounds.width > view_width + 0.5 ||
         td.layout_bounds.x < -0.5)) ||
       (td.has_ink_bounds &&
        (td.ink_bounds.x + td.ink_bounds.width > view_width + 0.5 || td.ink_bounds.x < -0.5)));
  const bool overflows_v =
      (view_height > 0.0) &&
      ((td.has_layout_bounds &&
        (td.layout_bounds.y + td.layout_bounds.height > view_height + 0.5 ||
         td.layout_bounds.y < -0.5)) ||
       (td.has_ink_bounds &&
        (td.ink_bounds.y + td.ink_bounds.height > view_height + 0.5 || td.ink_bounds.y < -0.5)));

  diag.has_content_overflow = true;
  diag.overflows_horizontally = overflows_h;
  diag.overflows_vertically = overflows_v;
  diag.clipped_by_self_overflow = overflows_h || overflows_v;

  td.has_truncation = true;
  td.is_truncated = truncated_by_limit || overflows_h || overflows_v;
}

void MergeCompatibleDirectWriteInkBounds(const ViewTextDiagnostics& dw_td,
                                         bool has_live_baseline,
                                         ViewTextDiagnostics& td) {
  if (!dw_td.has_ink_bounds || !dw_td.has_line_count || !dw_td.has_layout_bounds ||
      !td.has_layout_bounds || dw_td.line_count != td.line_count) {
    return;
  }
  const double dx = td.layout_bounds.x - dw_td.layout_bounds.x;
  const double dy = td.layout_bounds.y - dw_td.layout_bounds.y;
  const double w_tol = (std::max)(2.0, td.layout_bounds.width * 0.05);
  const double h_tol = (std::max)(2.0, td.layout_bounds.height * 0.15);
  const bool size_agrees =
      std::fabs(td.layout_bounds.width - dw_td.layout_bounds.width) <= w_tol &&
      std::fabs(td.layout_bounds.height - dw_td.layout_bounds.height) <= h_tol;
  bool ink_compatible = false;
  Rectangle adjusted_ink = dw_td.ink_bounds;
  if (td.line_count == 1) {
    if (size_agrees && std::isfinite(dx) && std::isfinite(dy)) {
      adjusted_ink.x += dx;
      if (!has_live_baseline) {
        adjusted_ink.y += dy;
      }
      ink_compatible = true;
    }
  } else {
    const bool origin_agrees = std::fabs(dx) <= 2.0 && std::fabs(dy) <= 2.0;
    if (origin_agrees && size_agrees) {
      ink_compatible = true;
    }
  }
  if (ink_compatible) {
    td.has_ink_bounds = true;
    td.ink_bounds = adjusted_ink;
  }
}

bool TryInspectLiveWinUI3TextBlock(const C::TextBlock& tb,
                                   int max_lines,
                                   double offset_x,
                                   double offset_y,
                                   double view_width,
                                   double view_height,
                                   bool live_is_trimmed,
                                   ViewTextDiagnostics& td,
                                   ViewDiagnostics& diag) try {
  if (!tb || !tb.IsLoaded()) {
    return false;
  }
  const double actual_w = tb.ActualWidth();
  const double actual_h = tb.ActualHeight();
  if (!(actual_w > 0.0 || actual_h > 0.0)) {
    return false;
  }

  auto start = tb.ContentStart();
  auto end = tb.ContentEnd();
  if (!start || !end) {
    return false;
  }

  const int32_t start_offset = start.Offset();
  const int32_t end_offset = end.Offset();
  if (end_offset <= start_offset) {
    return false;
  }

  struct LiveLineBand {
    double top = 0.0;
    double bottom = 0.0;
    double left = 0.0;
    double right = 0.0;
  };
  std::vector<LiveLineBand> bands;
  auto add_rect = [&](const winrt::Windows::Foundation::Rect& r) {
    if (!std::isfinite(r.X) || !std::isfinite(r.Y) || !std::isfinite(r.Width) ||
        !std::isfinite(r.Height) || r.Height <= 0.0f) {
      return;
    }
    const double r_top = static_cast<double>(r.Y);
    const double r_bottom = r_top + static_cast<double>(r.Height);
    const double r_left = static_cast<double>(r.X);
    const double r_right = r_left + (std::max)(0.0, static_cast<double>(r.Width));
    for (auto& band : bands) {
      const double overlap = (std::min)(band.bottom, r_bottom) - (std::max)(band.top, r_top);
      const double min_h = (std::min)(band.bottom - band.top, r_bottom - r_top);
      if (overlap > min_h * 0.5 || std::fabs(band.top - r_top) <= 1.0) {
        band.top = (std::min)(band.top, r_top);
        band.bottom = (std::max)(band.bottom, r_bottom);
        band.left = (std::min)(band.left, r_left);
        band.right = (std::max)(band.right, r_right);
        return;
      }
    }
    bands.push_back(LiveLineBand{r_top, r_bottom, r_left, r_right});
  };

  constexpr int kMaxWalkSteps = 4096;
  int steps = 0;
  auto cur = start;
  while (cur && cur.Offset() < end_offset && steps < kMaxWalkSteps) {
    add_rect(cur.GetCharacterRect(X::Documents::LogicalDirection::Forward));
    add_rect(cur.GetCharacterRect(X::Documents::LogicalDirection::Backward));
    const int32_t prev_offset = cur.Offset();
    auto next = cur.GetPositionAtOffset(1, X::Documents::LogicalDirection::Forward);
    if (!next || next.Offset() <= prev_offset) {
      return false;
    }
    cur = next;
    ++steps;
  }
  if (!cur || cur.Offset() < end_offset || steps >= kMaxWalkSteps) {
    return false;
  }
  add_rect(end.GetCharacterRect(X::Documents::LogicalDirection::Backward));
  add_rect(end.GetCharacterRect(X::Documents::LogicalDirection::Forward));

  if (bands.empty()) {
    return false;
  }

  std::sort(bands.begin(), bands.end(),
            [](const LiveLineBand& a, const LiveLineBand& b) { return a.top < b.top; });

  bool truncated_by_limit = live_is_trimmed;
  const int tb_max_lines = tb.MaxLines();
  const int effective_limit = max_lines > 0 ? max_lines : (tb_max_lines > 0 ? tb_max_lines : 0);
  if (effective_limit > 0 && bands.size() > static_cast<size_t>(effective_limit)) {
    bands.resize(static_cast<size_t>(effective_limit));
    truncated_by_limit = true;
  }

  td.has_line_count = true;
  td.line_count = static_cast<int>(bands.size());

  const double live_bl = tb.BaselineOffset();
  const double first_band_h = (std::max)(0.0, bands.front().bottom - bands.front().top);
  const double first_bl =
      (live_bl > 0.0 && std::isfinite(live_bl)) ? live_bl : (bands.front().top + first_band_h * 0.8);
  const double bl_in_band = first_bl - bands.front().top;
  const double last_bl =
      bands.size() == 1 ? first_bl : (bands.back().top + bl_in_band);
  td.has_baselines = true;
  td.first_baseline = offset_y + first_bl;
  td.last_baseline = offset_y + last_bl;

  double min_x = bands.front().left;
  double max_x = bands.front().right;
  for (const auto& band : bands) {
    min_x = (std::min)(min_x, band.left);
    max_x = (std::max)(max_x, band.right);
  }
  const double min_y = bands.front().top;
  const double max_y = bands.back().bottom;
  const double layout_w = (std::max)(0.0, max_x - min_x);
  const double layout_h = (std::max)(0.0, max_y - min_y);
  td.has_layout_bounds = true;
  td.layout_bounds = Rectangle{
      offset_x + min_x,
      offset_y + min_y,
      layout_w,
      layout_h > 0.0 ? layout_h : (std::max)(0.0, actual_h),
  };
  td.has_ink_bounds = false;
  td.ink_bounds = Rectangle{0.0, 0.0, 0.0, 0.0};

  // A caret after a wrap space (or before a hard break) can sit outside
  // the label even when the text fits. XAML excludes these hanging spaces
  // from ActualWidth. Keep the full caret bounds for layout diagnostics.
  const bool wraps = tb.TextWrapping() != X::TextWrapping::NoWrap;
  const double right = wraps && actual_w > 0.0 ? (std::min)(actual_w, max_x) : max_x;
  const bool overflows_h = view_width > 0.0 &&
      (offset_x + right > view_width + 0.5 || offset_x + min_x < -0.5);

  // BaselineToBaseline can place the font's ascent box above the first
  // line. Exclude this leading, not a negative Canvas offset or an actual
  // bottom edge beyond the frame. Additional line spacing may be present
  // after the last glyph, so use the last live band rather than ActualHeight.
  const bool fixed = tb.LineStackingStrategy() == X::LineStackingStrategy::BaselineToBaseline;
  const double top = fixed ? (std::max)(0.0, min_y) : min_y;
  const bool overflows_v = view_height > 0.0 &&
      (offset_y + max_y > view_height + 0.5 || offset_y + top < -0.5);

  diag.has_content_overflow = true;
  diag.overflows_horizontally = overflows_h;
  diag.overflows_vertically = overflows_v;

  td.has_truncation = true;
  // Keep trimming independent until the caller has merged the available
  // glyph bounds and finalized the clipping decision.
  td.is_truncated = truncated_by_limit;
  return true;
} catch (const winrt::hresult_error&) {
  return false;
}

}  // namespace

ViewDiagnostics XamlView::GetDiagnostics() const {
  auto& s = *state_;
  ViewDiagnostics diag{};
  if (s.impl) {
    s.impl->FillSharedDiagnosticsBase(diag);
  }
  diag.backend_name = "WinUI3";

  if (!s.element && !s.window) {
    diag.valid = false;
    if (s.impl) s.impl->FinalizeDiagnostics(diag);
    return diag;
  }

  Guard("GetDiagnostics", [&] {
    diag.valid = true;

    HWND owner_hwnd = s.window;
    if (!owner_hwnd && s.impl) {
      if (auto w = s.impl->OwningWindow()) {
        owner_hwnd = static_cast<HWND>(w->GetNativeObject());
      }
    }
    const bool hwnd_alive = (owner_hwnd != nullptr && IsWindow(owner_hwnd) != FALSE);
    const bool is_loaded = s.element && s.element.IsLoaded();
    if (s.window) {
      diag.mounted = hwnd_alive && (s.source != nullptr);
    } else {
      diag.mounted = is_loaded || (hwnd_alive && s.impl && s.impl->OwningWindow() != nullptr);
    }

    if (diag.mounted) {
      double scale = 0.0;
      if (s.element) {
        if (auto xr = s.element.XamlRoot(); xr) {
          scale = xr.RasterizationScale();
        }
      }
      if (scale <= 0.0 && hwnd_alive) {
        scale = ScaleFor(owner_hwnd);
      }
      if (scale > 0.0 && std::isfinite(scale)) {
        diag.has_window_scale_factor = true;
        diag.window_scale_factor = scale;
      }
    }

    // Effective visibility along the logical chain / XAML element.
    bool eff_visible = s.visible && (!s.element || s.element.Visibility() == X::Visibility::Visible);
    if (eff_visible && s.impl) {
      for (View* anc = s.impl->LogicalParent(); anc != nullptr;
           anc = ViewInternal::Of(*anc).LogicalParent()) {
        if (!ViewInternal::Of(*anc).visible) {
          eff_visible = false;
          break;
        }
      }
    }
    diag.is_visible = eff_visible;

    // Actual frame (read-only: never invokes Measure/Arrange/UpdateLayout).
    if (s.window) {
      diag.actual_frame = GetFrame();
    } else if (is_loaded && s.element &&
               (s.element.ActualWidth() > 0.0 || s.element.ActualHeight() > 0.0)) {
      double x = C::Canvas::GetLeft(s.element);
      double y = C::Canvas::GetTop(s.element);
      if (!std::isfinite(x)) x = s.has_frame ? s.frame.x : 0.0;
      if (!std::isfinite(y)) y = s.has_frame ? s.frame.y : 0.0;
      double w = s.element.ActualWidth();
      double h = s.element.ActualHeight();
      if ((s.kind == ViewKind::Toggle || s.kind == ViewKind::Slider) && s.has_frame &&
          h > s.frame.height) {
        y += (h - s.frame.height) * 0.5;
        h = s.frame.height;
      }
      diag.actual_frame = Rectangle{x, y, w, h};
    } else {
      diag.actual_frame = GetFrame();
    }
    diag.has_actual_frame = true;

    X::UIElement target_root{nullptr};
    if (s.element) {
      if (auto xr = s.element.XamlRoot(); xr) {
        target_root = xr.Content();
      }
    }
    const XamlView* root_xaml = nullptr;
    if (s.impl) {
      View* lr = s.impl->LogicalRoot();
      if (lr && ViewInternal::Of(*lr).platform && ViewInternal::Of(*lr).platform->xaml) {
        root_xaml = ViewInternal::Of(*lr).platform->xaml.get();
        if (!target_root) {
          target_root = root_xaml->state_->element;
        }
      }
    }

    auto compute_logical_bounds = [](const ViewInternal::Impl& node) -> Rectangle {
      const Rectangle own = node.GetNativeFrame();
      if (node.is_root || !node.LogicalParent()) {
        return Rectangle{0.0, 0.0, own.width, own.height};
      }
      double x = own.x;
      double y = own.y;
      const ViewInternal::Impl* prev = &node;
      for (View* cur = node.LogicalParent(); cur != nullptr;) {
        const auto& ci = ViewInternal::Of(*cur);
        if (ci.is_scroll_viewport && ci.platform && ci.platform->xaml &&
            ci.platform->xaml->state_->element && prev->scroll_host == cur) {
          if (auto sv = ci.platform->xaml->state_->element.try_as<C::ScrollViewer>()) {
            x -= (std::max)(0.0, sv.HorizontalOffset());
            y -= (std::max)(0.0, sv.VerticalOffset());
          }
        }
        if (ci.is_root || !ci.LogicalParent()) {
          break;
        }
        const Rectangle cf = ci.GetNativeFrame();
        x += cf.x;
        y += cf.y;
        prev = &ci;
        cur = ci.LogicalParent();
      }
      return Rectangle{x, y, own.width, own.height};
    };

    if (is_loaded && target_root) {
      diag.bounds_in_root = GetBoundsInRoot(root_xaml);
    } else if (s.impl) {
      diag.bounds_in_root = compute_logical_bounds(*s.impl);
    } else {
      diag.bounds_in_root = Rectangle{0.0, 0.0, diag.actual_frame.width, diag.actual_frame.height};
    }
    diag.has_bounds_in_root = true;

    // Ancestor clipping & nested scroll viewport inspection.
    if (is_loaded && s.element && target_root && !Same(s.element, target_root)) {
      for (X::DependencyObject cur = M::VisualTreeHelper::GetParent(s.element); cur != nullptr;
           cur = M::VisualTreeHelper::GetParent(cur)) {
        if (auto sv = cur.try_as<C::ScrollViewer>(); sv && sv.Name() != L"ContentElement") {
          auto transform = sv.TransformToVisual(target_root);
          auto origin = transform.TransformPoint(winrt::Windows::Foundation::Point{0.0f, 0.0f});
          const double vw = sv.ViewportWidth() > 0.0 ? sv.ViewportWidth() : sv.ActualWidth();
          const double vh = sv.ViewportHeight() > 0.0 ? sv.ViewportHeight() : sv.ActualHeight();
          const Rectangle vp{origin.X, origin.Y, (std::max)(0.0, vw), (std::max)(0.0, vh)};
          diag.inside_scroll_viewport = true;
          ++diag.scroll_viewport_depth;
          if (!diag.has_scroll_viewport_bounds) {
            diag.scroll_viewport_bounds_in_root = vp;
            diag.has_scroll_viewport_bounds = true;
          } else {
            diag.scroll_viewport_bounds_in_root =
                ViewInternal::Impl::IntersectRectangles(diag.scroll_viewport_bounds_in_root, vp);
          }
        } else if (auto ui = cur.try_as<X::UIElement>()) {
          if (Same(ui, target_root)) {
            double rw = 0.0;
            double rh = 0.0;
            if (auto fe = ui.try_as<X::FrameworkElement>()) {
              rw = fe.ActualWidth();
              rh = fe.ActualHeight();
            }
            if ((rw <= 0.0 || rh <= 0.0) && root_xaml) {
              const Rectangle rf = root_xaml->GetFrame();
              rw = rf.width;
              rh = rf.height;
            }
            const Rectangle root_rect{0.0, 0.0, (std::max)(0.0, rw), (std::max)(0.0, rh)};
            if (!diag.has_parent_clip_bounds) {
              diag.parent_clip_bounds_in_root = root_rect;
              diag.has_parent_clip_bounds = true;
            } else {
              diag.parent_clip_bounds_in_root = ViewInternal::Impl::IntersectRectangles(
                  diag.parent_clip_bounds_in_root, root_rect);
            }
            break;
          }
          if (auto clip = ui.Clip()) {
            const auto cb = clip.Bounds();
            auto transform = ui.TransformToVisual(target_root);
            auto origin = transform.TransformPoint(winrt::Windows::Foundation::Point{cb.X, cb.Y});
            const Rectangle clip_r{origin.X, origin.Y, (std::max)(0.0, static_cast<double>(cb.Width)),
                                   (std::max)(0.0, static_cast<double>(cb.Height))};
            if (!diag.has_parent_clip_bounds) {
              diag.parent_clip_bounds_in_root = clip_r;
              diag.has_parent_clip_bounds = true;
            } else {
              diag.parent_clip_bounds_in_root = ViewInternal::Impl::IntersectRectangles(
                  diag.parent_clip_bounds_in_root, clip_r);
            }
          }
        }
      }
    } else if (s.impl) {
      for (View* anc = s.impl->LogicalParent(); anc != nullptr;
           anc = ViewInternal::Of(*anc).LogicalParent()) {
        const auto& ai = ViewInternal::Of(*anc);
        const Rectangle anc_rect = compute_logical_bounds(ai);
        if (ai.is_scroll_viewport) {
          diag.inside_scroll_viewport = true;
          ++diag.scroll_viewport_depth;
          if (!diag.has_scroll_viewport_bounds) {
            diag.scroll_viewport_bounds_in_root = anc_rect;
            diag.has_scroll_viewport_bounds = true;
          } else {
            diag.scroll_viewport_bounds_in_root =
                ViewInternal::Impl::IntersectRectangles(diag.scroll_viewport_bounds_in_root, anc_rect);
          }
        } else if (ai.clip_to_bounds || ai.is_root) {
          Rectangle clip_r = anc_rect;
          if (ai.is_root) {
            clip_r.x = 0.0;
            clip_r.y = 0.0;
          }
          if (!diag.has_parent_clip_bounds) {
            diag.parent_clip_bounds_in_root = clip_r;
            diag.has_parent_clip_bounds = true;
          } else {
            diag.parent_clip_bounds_in_root =
                ViewInternal::Impl::IntersectRectangles(diag.parent_clip_bounds_in_root, clip_r);
          }
        }
      }
    }

    if (diag.has_bounds_in_root) {
      if (diag.has_parent_clip_bounds) {
        diag.clipped_by_parent = ViewInternal::Impl::IsRectClippedBy(
            diag.bounds_in_root, diag.parent_clip_bounds_in_root);
      }
      if (diag.has_scroll_viewport_bounds) {
        diag.clipped_by_scroll_viewport = ViewInternal::Impl::IsRectClippedBy(
            diag.bounds_in_root, diag.scroll_viewport_bounds_in_root);
      }
      Rectangle vis = diag.bounds_in_root;
      if (!diag.is_visible) {
        vis.width = 0.0;
        vis.height = 0.0;
      } else {
        if (diag.has_parent_clip_bounds) {
          vis = ViewInternal::Impl::IntersectRectangles(vis, diag.parent_clip_bounds_in_root);
        }
        if (diag.has_scroll_viewport_bounds) {
          vis = ViewInternal::Impl::IntersectRectangles(vis, diag.scroll_viewport_bounds_in_root);
        }
      }
      diag.visible_bounds_in_root = vis;
      diag.has_visible_bounds = true;
    }

    // Text control diagnostics (WinUI 3 + DirectWrite, strictly read-only).
    IDWriteFactory* dw_factory = GetWinUI3DirectWriteFactory();
    const std::optional<std::string> req_family = s.impl ? s.impl->font_family : std::nullopt;
    if (s.kind == ViewKind::Label && s.label_text) {
      diag.text.is_text_control = true;
      diag.text.available = true;
      diag.text.is_secure = false;
      diag.text.requested_font_family = req_family.value_or("");

      bool fell_back = false;
      std::string resolved_utf8;
      const std::wstring resolved_w =
          ResolveWinUI3DWriteFamily(dw_factory, req_family, &fell_back, &resolved_utf8);
      if (!resolved_utf8.empty()) {
        diag.text.actual_font_family = resolved_utf8;
        diag.text.has_actual_font_family = true;
      }
      diag.text.has_font_fallback = true;
      diag.text.is_font_fallback = fell_back;

      const double fs = s.label_text.FontSize();
      if (fs > 0.0) {
        diag.text.actual_font_size = fs;
        diag.text.has_actual_font_size = true;
      }
      const int fw = static_cast<int>(s.label_text.FontWeight().Weight);
      if (fw > 0) {
        diag.text.actual_font_weight = fw;
        diag.text.has_actual_font_weight = true;
      }

      const auto htext = s.label_text.Text();
      const std::wstring wide(htext.c_str(), htext.size());
      const double canvas_left = C::Canvas::GetLeft(s.label_text);
      const double canvas_top = C::Canvas::GetTop(s.label_text);
      const double offset_x =
          s.cached_border_width + (std::isfinite(canvas_left) ? canvas_left : 0.0);
      const double offset_y =
          s.cached_border_width + (std::isfinite(canvas_top) ? canvas_top : 0.0);
      const double live_bl = s.label_text.IsLoaded() ? s.label_text.BaselineOffset() : 0.0;
      const bool live_trimmed =
          (s.label_text.IsLoaded() && s.label_text.IsTextTrimmed()) || s.label_display_truncated;
      const double layout_w =
          s.label_text.ActualWidth() > 0.0 ? s.label_text.ActualWidth() : diag.actual_frame.width;
      const bool wrap = s.label_text.TextWrapping() != X::TextWrapping::NoWrap;
      const bool is_italic =
          s.label_text.FontStyle() == winrt::Windows::UI::Text::FontStyle::Italic;
      if (wide.empty()) {
        InspectWinUI3TextWithDirectWrite(
            wide, resolved_w, fs, fw, is_italic, s.tracking, s.EffectiveLineHeight(),
            s.line_limit, wrap, offset_x, offset_y, layout_w, diag.actual_frame.width,
            diag.actual_frame.height, live_bl > 0.0, live_bl, live_trimmed, diag.text, diag);
      } else if (TryInspectLiveWinUI3TextBlock(s.label_text, s.line_limit, offset_x, offset_y,
                                               diag.actual_frame.width, diag.actual_frame.height,
                                               live_trimmed, diag.text, diag)) {
        // Retain accurate DirectWrite tight glyph ink bounds only when geometrically
        // compatible with the live layout; otherwise leave has_ink_bounds == false.
        ViewTextDiagnostics dw_td{};
        ViewDiagnostics dw_diag{};
        InspectWinUI3TextWithDirectWrite(
            wide, resolved_w, fs, fw, is_italic, s.tracking, s.EffectiveLineHeight(),
            s.line_limit, wrap, offset_x, offset_y, layout_w, diag.actual_frame.width,
            diag.actual_frame.height, live_bl > 0.0, live_bl, live_trimmed, dw_td, dw_diag);
        // DirectWrite's synthetic line boxes cannot establish XAML clipping.
        // A single plain line with the same geometry and live baseline does
        // have reliable ink edges. Use them to distinguish clipped glyphs
        // from negative leading when vertically centering a tight line.
        MergeCompatibleDirectWriteInkBounds(dw_td, live_bl > 0.0, diag.text);
        if (live_bl > 0.0 && !s.has_text_runs && diag.text.line_count == 1 &&
            diag.text.has_ink_bounds && diag.actual_frame.height > 0.0) {
          const auto& ink = diag.text.ink_bounds;
          diag.overflows_vertically =
              ink.y < -0.5 || ink.y + ink.height > diag.actual_frame.height + 0.5;
        }
        diag.clipped_by_self_overflow = diag.overflows_horizontally || diag.overflows_vertically;
        diag.text.is_truncated = diag.text.is_truncated || diag.clipped_by_self_overflow;
      } else {
        InspectWinUI3TextWithDirectWrite(
            wide, resolved_w, fs, fw, is_italic, s.tracking, s.EffectiveLineHeight(),
            s.line_limit, wrap, offset_x, offset_y, layout_w, diag.actual_frame.width,
            diag.actual_frame.height, live_bl > 0.0, live_bl, live_trimmed, diag.text, diag);
      }
    } else if (s.kind == ViewKind::Button && s.button) {
      diag.text.is_text_control = true;
      diag.text.available = true;
      diag.text.is_secure = false;
      diag.text.requested_font_family = req_family.value_or("");

      bool fell_back = false;
      std::string resolved_utf8;
      const std::wstring resolved_w =
          ResolveWinUI3DWriteFamily(dw_factory, req_family, &fell_back, &resolved_utf8);
      if (!resolved_utf8.empty()) {
        diag.text.actual_font_family = resolved_utf8;
        diag.text.has_actual_font_family = true;
      }
      diag.text.has_font_fallback = true;
      diag.text.is_font_fallback = fell_back;

      const double fs = s.button.FontSize();
      if (fs > 0.0) {
        diag.text.actual_font_size = fs;
        diag.text.has_actual_font_size = true;
      }
      const int fw = static_cast<int>(s.button.FontWeight().Weight);
      if (fw > 0) {
        diag.text.actual_font_weight = fw;
        diag.text.has_actual_font_weight = true;
      }
      const auto htext =
          winrt::unbox_value_or<winrt::hstring>(s.button.Content(), winrt::hstring{});
      const std::wstring wide(htext.c_str(), htext.size());
      const auto pad = s.button.Padding();
      InspectWinUI3TextWithDirectWrite(
          wide, resolved_w, fs, fw, false, 0.0, 0.0, 1, false, pad.Left, pad.Top,
          (std::max)(0.0, diag.actual_frame.width - pad.Left - pad.Right), diag.actual_frame.width,
          diag.actual_frame.height, false, 0.0, false, diag.text, diag);
    } else if (s.kind == ViewKind::TextField && s.text_box) {
      diag.text.is_text_control = true;
      diag.text.available = true;
      diag.text.is_secure = s.secure;
      diag.text.requested_font_family = req_family.value_or("");

      bool fell_back = false;
      std::string resolved_utf8;
      const std::wstring resolved_w =
          ResolveWinUI3DWriteFamily(dw_factory, req_family, &fell_back, &resolved_utf8);
      if (!resolved_utf8.empty()) {
        diag.text.actual_font_family = resolved_utf8;
        diag.text.has_actual_font_family = true;
      }
      diag.text.has_font_fallback = true;
      diag.text.is_font_fallback = fell_back;

      C::Control active = s.secure ? C::Control(s.password_box) : C::Control(s.text_box);
      const double fs = active.FontSize();
      if (fs > 0.0) {
        diag.text.actual_font_size = fs;
        diag.text.has_actual_font_size = true;
      }
      const int fw = static_cast<int>(active.FontWeight().Weight);
      if (fw > 0) {
        diag.text.actual_font_weight = fw;
        diag.text.has_actual_font_weight = true;
      }
      if (!s.secure) {
        const auto htext = s.text_box.Text();
        const std::wstring wide(htext.c_str(), htext.size());
        const auto pad = s.text_box.Padding();
        const bool wrap = s.multiline && s.text_box.TextWrapping() != X::TextWrapping::NoWrap;
        const double inner_w = (std::max)(0.0, diag.actual_frame.width - pad.Left - pad.Right);
        InspectWinUI3TextWithDirectWrite(
            wide, resolved_w, fs, fw, false, 0.0,
            (s.impl && s.impl->editor) ? s.impl->editor->line_height : 0.0,
            s.multiline ? 0 : 1, wrap, pad.Left, pad.Top, inner_w, diag.actual_frame.width,
            diag.actual_frame.height, false, 0.0, false, diag.text, diag);
        if (s.text_box.IsLoaded()) {
          if (auto inner_sv =
                  FindDescendantByName(s.text_box, L"ContentElement").try_as<C::ScrollViewer>()) {
            if (inner_sv.ExtentWidth() > inner_sv.ViewportWidth() + 0.5) {
              diag.overflows_horizontally = true;
              diag.clipped_by_self_overflow = true;
            }
            if (inner_sv.ExtentHeight() > inner_sv.ViewportHeight() + 0.5) {
              diag.overflows_vertically = true;
              diag.clipped_by_self_overflow = true;
            }
          }
        }
      }
    }
  });

  if (s.impl) {
    s.impl->FinalizeDiagnostics(diag);
  }
  return diag;
}

Size XamlView::GetIntrinsicSize() const {
  auto& s = *state_;
  if (s.kind == ViewKind::Container || s.kind == ViewKind::Canvas ||
      s.kind == ViewKind::ScrollView || s.kind == ViewKind::VirtualList || s.window) {
    return Size{0, 0};
  }
  if (s.kind == ViewKind::Label && s.label_display_truncated) {
    TextMeasureOptions opts;
    opts.font_family = s.cached_font_family.value_or("");
    opts.font_size = s.font_size;
    opts.font_weight = s.cached_font_weight > 0 ? s.cached_font_weight : 400;
    opts.line_limit = s.line_limit;
    opts.truncation_mode = s.truncation_mode;
    opts.line_spacing = s.line_spacing;
    opts.tracking = s.tracking;
    Size full_size{0.0, 0.0};
    if (XamlView::MeasureText(s.full_label_text, opts, &full_size)) {
      return full_size;
    }
  }
  Size size{0, 0};
  Guard("GetIntrinsicSize", [&] {
    // Measure what the element wants, not the size the layout gave it.
    X::FrameworkElement target = s.element;
    if (s.kind == ViewKind::TextField) target = s.FocusTarget();
    else if (s.kind == ViewKind::Label && s.label_text) target = s.LabelMeasurementBlock();
    const double width = target.Width();
    const double height = target.Height();
    target.ClearValue(X::FrameworkElement::WidthProperty());
    target.ClearValue(X::FrameworkElement::HeightProperty());
    if (auto control = target.try_as<C::Control>()) control.ApplyTemplate();
    const float infinite = std::numeric_limits<float>::infinity();
    target.Measure(winrt::Windows::Foundation::Size{infinite, infinite});
    const auto desired = target.DesiredSize();
    if (!std::isnan(width)) target.Width(width);
    if (!std::isnan(height)) target.Height(height);
    size = Size{desired.Width, desired.Height};
    if (s.kind == ViewKind::TextField) size.width = 0;  // like an editable field elsewhere
  });
  // Detached WinUI 3 controls before entering a live XamlRoot may return 0x0;
  // fall back to WinUI 3 Fluent control defaults so LayoutEngine allocates
  // accurate native chrome sizes.
  switch (s.kind) {
    case ViewKind::Toggle:
      // WinUI 3's ToggleSwitch pill is 40x20 DIPs inside a 40-DIP template;
      // report 40x22 (matching macOS 38x22) and center the template in SetFrame.
      size = Size{40.0, 22.0};
      break;
    case ViewKind::Checkbox:
      if (size.width <= 0.0) size.width = 20.0;
      if (size.height <= 0.0) size.height = 24.0;
      break;
    case ViewKind::Slider:
      if (size.width <= 0.0) size.width = 120.0;
      if (size.height <= 0.0) size.height = 32.0;
      break;
    case ViewKind::Picker: {
      double max_item_width = 0.0;
      Guard("MeasurePickerItems", [&] {
        if (auto combo = s.element.try_as<C::ComboBox>()) {
          TextMeasureOptions opts{};
          opts.font_size = combo.FontSize() > 0.0 ? combo.FontSize() : 14.0;
          opts.font_weight = 400;
          opts.line_limit = 1;
          auto items = combo.Items();
          const uint32_t count = items.Size();
          for (uint32_t i = 0; i < count; ++i) {
            const auto text = winrt::unbox_value_or<winrt::hstring>(items.GetAt(i), winrt::hstring{});
            if (!text.empty()) {
              const Size m = View::MeasureText(winrt::to_string(text), opts);
              max_item_width = (std::max)(max_item_width, m.width);
            }
          }
        }
      });
      // Detached WinUI 3 ComboBox.Measure() only measures its ~38 DIP chevron
      // before entering a live XamlRoot. Add left/right padding + chevron chrome
      // so the selected item text is never squeezed out.
      const double content_floor =
          max_item_width > 0.0 ? (std::ceil(max_item_width) + 54.0) : 100.0;
      size.width = (std::max)(size.width, content_floor);
      if (size.height <= 0.0) size.height = 32.0;
      break;
    }
    case ViewKind::ProgressBar:
      if (s.progress_ring && s.progress_ring.IsActive()) {
        size = Size{20.0, 20.0};
      } else {
        if (size.width <= 0.0) size.width = 120.0;
        if (size.height <= 0.0) size.height = 6.0;
      }
      break;
    case ViewKind::Separator: {
      const auto tag =
          winrt::unbox_value_or<winrt::hstring>(s.element.Tag(), winrt::hstring());
      size = (tag == kSeparatorVerticalTag) ? Size{1.0, 0.0} : Size{0.0, 1.0};
      break;
    }
    case ViewKind::Button: {
      double text_w = 0.0;
      double text_h = 0.0;
      Guard("MeasureButtonContent", [&] {
        if (s.button) {
          const auto text =
              winrt::unbox_value_or<winrt::hstring>(s.button.Content(), winrt::hstring{});
          if (!text.empty()) {
            TextMeasureOptions opts{};
            opts.font_size = s.button.FontSize() > 0.0 ? s.button.FontSize() : 14.0;
            opts.font_weight = static_cast<int>(s.button.FontWeight().Weight);
            opts.line_limit = 1;
            const Size m = View::MeasureText(winrt::to_string(text), opts);
            text_w = m.width;
            text_h = m.height;
          }
        }
      });
      // Detached WinUI 3 Button.Measure() before entering a live XamlRoot can
      // return 0x19.3 (text height without button template padding). Enforce
      // Fluent chrome padding so toolbar & standard buttons never clip text.
      const double min_w = text_w > 0.0 ? (std::max)(44.0, std::ceil(text_w) + 24.0) : 80.0;
      const double min_h = text_h > 0.0 ? (std::max)(30.0, std::ceil(text_h) + 12.0) : 32.0;
      size.width = (std::max)(size.width, min_w);
      size.height = (std::max)(size.height, min_h);
      break;
    }
    case ViewKind::TextField:
      if (size.height <= 0.0) size.height = 32.0;
      break;
    default:
      break;
  }
  return size;
}

void XamlView::AddSubview(XamlView* child, size_t index) {
  auto& s = *state_;
  if (!child || !s.canvas) return;
  Guard("AddSubview", [&] {
    auto children = s.canvas.Children();
    const auto count = children.Size();
    children.InsertAt(static_cast<uint32_t>((std::min)(index, static_cast<size_t>(count))),
                      child->state_->element);
    child->state_->SyncTextFieldPlaceholdersInSubtree();
    const bool loaded = s.canvas.IsLoaded();
    if (loaded && child->state_->element) {
      child->state_->element.InvalidateMeasure();
      child->state_->element.InvalidateArrange();
    }
    if (s.has_shadow) {
      s.RefreshShadow();
    }
    if (loaded) {
      s.MarkOwnRootDirty();
      if (!View::IsUpdating()) {
        XamlView::FlushRoots();
      }
    }
  });
}

void XamlView::RemoveSubview(XamlView* child) {
  auto& s = *state_;
  if (!child || !s.canvas) return;
  Guard("RemoveSubview", [&] {
    uint32_t index = 0;
    if (s.canvas.Children().IndexOf(child->state_->element, index)) {
      s.canvas.Children().RemoveAt(index);
    }
    s.MarkOwnRootDirty();
    if (!View::IsUpdating()) {
      XamlView::FlushRoots();
    }
  });
}

void XamlView::SetVisible(bool is_visible) {
  auto& s = *state_;
  if (s.window || s.visible == is_visible) return;
  s.visible = is_visible;
  Guard("SetVisible", [&] {
    s.element.Visibility(is_visible ? X::Visibility::Visible : X::Visibility::Collapsed);
    s.MarkVisualDirty();
  });
}

void XamlView::SetEnabled(bool is_enabled) {
  auto& s = *state_;
  if (s.window || s.enabled == is_enabled) return;
  s.enabled = is_enabled;
  if (!is_enabled) {
    s.state_pointer_over = false;
    s.state_is_pressed = false;
    s.state_press_captured = false;
  }
  Guard("SetEnabled", [&] {
    for (auto& control : s.Controls()) control.IsEnabled(is_enabled);
    if (s.kind == ViewKind::TextField) s.SyncTextFieldPlaceholderAppearance();
    if (s.container_host) s.SyncContainerAccessibility(s.impl->accessibility_label);
    if (s.label_text) s.label_text.Opacity(is_enabled ? 1.0 : 0.5);
    s.MarkVisualDirty();
  });
}

bool XamlView::IsEnabled() const {
  return state_->enabled;
}

void XamlView::SetBackgroundColor(Color color) {
  auto& s = *state_;
  const uint32_t rgba = color.a == 0 ? 0u : PackRgba(color);
  if (!s.window && s.has_bg_cache && s.cached_bg_rgba == rgba) {
    return;
  }
  s.has_bg_cache = true;
  s.cached_bg_rgba = rgba;
  Guard("SetBackgroundColor", [&] {
    const bool none = color.a == 0;
    if (s.window && s.canvas) {
      if (s.shadow_receiver) {
        s.shadow_receiver.Background(Brush(none ? Color{0, 0, 0, 0} : color));
      } else {
        s.canvas.Background(Brush(none ? Color{0, 0, 0, 0} : color));
      }
      s.ApplyRootTransparency(color.a < 255);
      if (!none) {
        const int luma = (color.r * 299 + color.g * 587 + color.b * 114) / 1000;
        const bool is_dark = luma < 128;
        const auto theme = is_dark ? X::ElementTheme::Dark : X::ElementTheme::Light;
        if (s.root_grid) s.root_grid.RequestedTheme(theme);
        s.canvas.RequestedTheme(theme);
        s.SyncTextFieldPlaceholdersInSubtree();
        const BOOL dark_mode = is_dark ? TRUE : FALSE;
        constexpr DWORD kDwmUseImmersiveDarkMode = 20;
        constexpr DWORD kDwmUseImmersiveDarkModeLegacy = 19;
        if (FAILED(DwmSetWindowAttribute(s.window, kDwmUseImmersiveDarkMode, &dark_mode,
                                         sizeof(dark_mode)))) {
          DwmSetWindowAttribute(s.window, kDwmUseImmersiveDarkModeLegacy, &dark_mode,
                                sizeof(dark_mode));
        }
      } else {
        s.ApplyRootThemeFromBrightness();
      }
      return;
    }
    if (s.container_border) {
      // Kept hit-testable when transparent, as a Win32 container is.
      s.container_bg_alpha = none ? 0 : color.a;
      s.container_border.Background(Brush(none ? Color{0, 0, 0, 0} : color));
      if (s.has_shadow) {
        s.RefreshShadow();
      }
    } else if (s.canvas) {
      s.canvas.Background(Brush(none ? Color{0, 0, 0, 0} : color));
    } else if (s.label_border) {
      // Keep Label Border hit-testable when transparent (matching container_border)
      // so .onTapGesture on labels / checkbox text rows reliably reaches hostView.
      s.label_border.Background(Brush(none ? Color{0, 0, 0, 0} : color));
    } else if (s.image_border) {
      if (none) {
        s.image_border.Background(nullptr);
      } else {
        s.image_border.Background(Brush(color));
      }
      s.SyncImageBorderCornerRadius();
    } else if (s.kind == ViewKind::Canvas) {
      if (auto grid = s.element.try_as<C::Grid>()) {
        if (none) {
          grid.Background(nullptr);
        } else {
          grid.Background(Brush(color));
        }
      }
    } else if (s.kind == ViewKind::Toggle && s.generic_control) {
      // Apply Toggle tint to the native ToggleSwitch ON-track resource brushes
      // rather than painting a rectangular background behind the pill.
      auto res = s.generic_control.Resources();
      static const wchar_t* const kKeys[] = {L"ToggleSwitchFillOn",
                                             L"ToggleSwitchFillOnPointerOver",
                                             L"ToggleSwitchFillOnPressed"};
      for (const wchar_t* key : kKeys) {
        auto boxed_key = winrt::box_value(winrt::hstring(key));
        if (none) {
          res.Remove(boxed_key);
        } else {
          res.Insert(boxed_key, Brush(color));
        }
      }
    } else if (s.kind == ViewKind::ProgressBar && (s.progress_bar || s.progress_ring)) {
      if (none) {
        if (s.progress_bar) s.progress_bar.ClearValue(C::Control::ForegroundProperty());
        if (s.progress_ring) s.progress_ring.ClearValue(C::Control::ForegroundProperty());
      } else {
        auto brush = Brush(color);
        if (s.progress_bar) s.progress_bar.Foreground(brush);
        if (s.progress_ring) s.progress_ring.Foreground(brush);
      }
    } else {
      for (auto& control : s.Controls()) {
        if (none) {
          if (s.kind == ViewKind::TextField && !s.bordered) {
            control.Background(Brush(Color{0, 0, 0, 0}));
          } else {
            control.ClearValue(C::Control::BackgroundProperty());
          }
        } else {
          control.Background(Brush(color));
        }
      }
    }
    s.MarkVisualDirty();
  });
}

void XamlView::SetBorder(Color color, double width) {
  auto& s = *state_;
  const bool visible_border = width > 0.0 && color.a != 0;
  const uint32_t rgba = visible_border ? PackRgba(color) : 0u;
  const double norm_w = visible_border ? width : 0.0;
  if (s.has_border_cache && s.cached_border_rgba == rgba && s.cached_border_width == norm_w) {
    return;
  }
  s.has_border_cache = true;
  s.cached_border_rgba = rgba;
  s.cached_border_width = norm_w;
  Guard("SetBorder", [&] {
    const X::Thickness thickness{width, width, width, width};
    auto apply_border = [&](const C::Border& border) {
      if (!border) return;
      if (!visible_border) {
        border.BorderThickness(X::Thickness{0, 0, 0, 0});
        border.ClearValue(C::Border::BorderBrushProperty());
      } else {
        border.BorderBrush(Brush(color));
        border.BorderThickness(thickness);
      }
    };
    apply_border(s.container_border);
    if (s.container_border && s.clip_border) {
      s.clip_border.Margin(X::Thickness{norm_w, norm_w, norm_w, norm_w});
    }
    apply_border(s.label_border);
    apply_border(s.image_border);
    if (s.image_border) {
      s.SyncImageBorderCornerRadius();
    }
    if (s.label_text) {
      if (s.line_limit > 0) s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
    }
    if (s.kind == ViewKind::Canvas) {
      if (auto grid = s.element.try_as<C::Grid>()) {
        if (!visible_border) {
          if (s.canvas_border) {
            uint32_t idx = 0;
            if (grid.Children().IndexOf(s.canvas_border, idx)) {
              grid.Children().RemoveAt(idx);
            }
            s.canvas_border = nullptr;
          }
        } else {
          if (!s.canvas_border) {
            s.canvas_border = C::Border();
            s.canvas_border.IsHitTestVisible(false);
            s.canvas_border.Background(nullptr);
            s.canvas_border.HorizontalAlignment(X::HorizontalAlignment::Stretch);
            s.canvas_border.VerticalAlignment(X::VerticalAlignment::Stretch);
            grid.Children().Append(s.canvas_border);
          }
          const Size sz = s.CurrentLogicalSize();
          const double eff_r = s.EffectiveCornerRadius(sz.width, sz.height);
          s.canvas_border.CornerRadius(X::CornerRadius{eff_r, eff_r, eff_r, eff_r});
          s.canvas_border.BorderBrush(Brush(color));
          s.canvas_border.BorderThickness(thickness);
        }
      }
    }
    for (auto& control : s.Controls()) {
      if (!visible_border) {
        if (s.kind == ViewKind::TextField && !s.bordered) {
          control.BorderThickness(X::Thickness{0, 0, 0, 0});
          control.BorderBrush(Brush(Color{0, 0, 0, 0}));
        } else {
          control.ClearValue(C::Control::BorderThicknessProperty());
          control.ClearValue(C::Control::BorderBrushProperty());
        }
      } else {
        control.BorderBrush(Brush(color));
        control.BorderThickness(thickness);
      }
    }
    if (s.clip_to_bounds) {
      s.UpdateClip();
    }
    s.MarkVisualDirty();
  });
}

void XamlView::SetCornerRadius(double radius) {
  auto& s = *state_;
  const double clamped = radius > 0.0 ? radius : 0.0;
  if (s.corner_radius == clamped && s.applied_corner_radius >= 0.0) {
    return;
  }
  s.corner_radius = clamped;
  Guard("SetCornerRadius", [&] {
    s.ApplyCornerRadius();
    if (s.clip_to_bounds) {
      s.UpdateClip();
    }
    if (s.has_shadow) {
      s.RefreshShadow();
    }
    s.MarkVisualDirty();
  });
}

void XamlView::SetOpacity(double opacity) {
  auto& s = *state_;
  if (s.opacity == opacity) return;
  s.opacity = opacity;
  Guard("SetOpacity", [&] {
    if (s.element) {
      s.element.Opacity(opacity);
      s.MarkVisualDirty();
    }
  });
}

void XamlView::SetClipToBounds(bool is_clip_to_bounds) {
  auto& s = *state_;
  if (s.clip_to_bounds == is_clip_to_bounds) return;
  s.clip_to_bounds = is_clip_to_bounds;
  Guard("SetClipToBounds", [&] {
    s.UpdateClip();
    s.MarkVisualDirty();
  });
}

void XamlView::SetHitTestVisible(bool is_hit_test_visible) {
  auto& s = *state_;
  if (s.hit_test_visible == is_hit_test_visible) return;
  s.hit_test_visible = is_hit_test_visible;
  Guard("SetHitTestVisible", [&] {
    if (s.element) {
      s.element.IsHitTestVisible(is_hit_test_visible);
    }
  });
}

void XamlView::SetCursor(ViewCursor cursor) {
  auto& s = *state_;
  if (s.cached_cursor == cursor) return;
  s.cached_cursor = cursor;
  Guard("SetCursor", [&] {
    if (!s.element) return;
    auto protected_el = s.element.try_as<X::IUIElementProtected>();
    if (!protected_el) return;
    if (cursor == ViewCursor::Inherit) {
      protected_el.ProtectedCursor(nullptr);
      return;
    }
    using Shape = winrt::Microsoft::UI::Input::InputSystemCursorShape;
    Shape shape = Shape::Arrow;
    switch (cursor) {
      case ViewCursor::Pointer:
      case ViewCursor::Grab:
      case ViewCursor::Grabbing: shape = Shape::Hand; break;
      case ViewCursor::Text: shape = Shape::IBeam; break;
      case ViewCursor::Crosshair: shape = Shape::Cross; break;
      case ViewCursor::ResizeHorizontal: shape = Shape::SizeWestEast; break;
      case ViewCursor::ResizeVertical: shape = Shape::SizeNorthSouth; break;
      case ViewCursor::NotAllowed: shape = Shape::UniversalNo; break;
      default: break;
    }
    protected_el.ProtectedCursor(CachedSystemCursor(shape));
  });
}

void XamlView::SetShadow(bool has_shadow, Color color, double radius, double offset_x,
                         double offset_y) {
  auto& s = *state_;
  const bool next_has = has_shadow && color.a != 0 && radius > 0.0;
  if (!next_has && !s.has_shadow) return;
  if (next_has && s.has_shadow && PackRgba(s.shadow_color) == PackRgba(color) &&
      s.shadow_radius == radius && s.shadow_offset_x == offset_x && s.shadow_offset_y == offset_y) {
    return;
  }
  s.has_shadow = next_has;
  s.shadow_color = color;
  s.shadow_radius = radius;
  s.shadow_offset_x = offset_x;
  s.shadow_offset_y = offset_y;
  Guard("SetShadow", [&] {
    if (!s.element) return;
    s.element.Shadow(nullptr);
    s.element.Translation({0.0f, 0.0f, 0.0f});
    s.RefreshShadow();
    s.MarkVisualDirty();
  });
}

void XamlView::SetTransform(double scale_x, double scale_y, double rotation_degrees) {
  auto& s = *state_;
  if (s.scale_x == scale_x && s.scale_y == scale_y && s.rotation_degrees == rotation_degrees) {
    return;
  }
  s.scale_x = scale_x;
  s.scale_y = scale_y;
  s.rotation_degrees = rotation_degrees;
  Guard("SetTransform", [&] {
    if (!s.element) return;
    if (scale_x == 1.0 && scale_y == 1.0 && rotation_degrees == 0.0) {
      s.element.RenderTransform(nullptr);
      s.render_transform = nullptr;
      s.MarkVisualDirty();
      return;
    }
    if (!s.render_transform) {
      s.render_transform = M::CompositeTransform();
      s.element.RenderTransformOrigin(winrt::Windows::Foundation::Point{0.5f, 0.5f});
      s.element.RenderTransform(s.render_transform);
    }
    s.render_transform.ScaleX(scale_x);
    s.render_transform.ScaleY(scale_y);
    s.render_transform.Rotation(rotation_degrees);
    s.MarkVisualDirty();
  });
}

void XamlView::SetTooltip(const std::optional<std::string>& tooltip) {
  auto& s = *state_;
  Guard("SetTooltip", [&] {
    C::ToolTipService::SetToolTip(
        s.element, tooltip ? winrt::box_value(ToHString(*tooltip)) : IInspectable{nullptr});
  });
}

void XamlView::SetAccessibilityLabel(const std::optional<std::string>& label) {
  auto& s = *state_;
  s.explicit_accessibility_label = label;
  Guard("SetAccessibilityLabel", [&] {
    if (s.kind == ViewKind::Label) {
      s.SyncLabelAccessibility();
      return;
    }
    if (s.container_host) {
      s.SyncContainerAccessibility(label);
      if (s.accessible_container) return;
    }
    X::DependencyObject target = s.FocusTarget() ? X::DependencyObject(s.FocusTarget())
                                                 : X::DependencyObject(s.element);
    if (!target) return;
    if (label) {
      X::Automation::AutomationProperties::SetName(target, ToHString(*label));
    } else {
      target.ClearValue(X::Automation::AutomationProperties::NameProperty());
    }
  });
}

void XamlView::Focus() {
  auto& s = *state_;
  Guard("Focus", [&] {
    auto target = s.FocusTarget();
    if (!target) return;
    s.focus_when_loaded.revoke();
    auto focus_now = [&]() {
      const bool already = IsFocused();
      target.Focus(X::FocusState::Programmatic);
      if (!already && s.text_box && !s.secure &&
          s.text_box.SelectionStart() == 0 && s.text_box.SelectionLength() == 0) {
        const auto len = static_cast<int32_t>(s.text_box.Text().size());
        if (len > 0) {
          s.text_box.SelectionStart(len);
        }
      }
    };
    if (target.IsLoaded()) {
      focus_now();
      return;
    }
    // Views are usually built and focused before the window is shown, when
    // the island has not loaded its content yet.
    State* state = state_.get();
    s.focus_when_loaded = target.Loaded(winrt::auto_revoke, [state](auto&&, auto&&) {
      state->focus_when_loaded.revoke();
      Guard("Focus", [state] {
        if (auto loaded = state->FocusTarget()) {
          loaded.Focus(X::FocusState::Programmatic);
          if (state->text_box && !state->secure &&
              state->text_box.SelectionStart() == 0 && state->text_box.SelectionLength() == 0) {
            const auto len = static_cast<int32_t>(state->text_box.Text().size());
            if (len > 0) {
              state->text_box.SelectionStart(len);
            }
          }
        }
      });
    });
  });
}

void XamlView::Blur() {
  auto& s = *state_;
  // Blurring a container/root view clears focus from any descendant XAML control
  // (e.g., when presenting a modal overlay over the window).
  if (s.FocusTarget() && !IsFocused()) return;
  // XAML cannot focus "nothing": hand the keyboard focus from the island (the
  // Win32 focus is on it while a XAML control has the XAML focus) back to the
  // window that hosts it.
  if (HWND focused = ::GetFocus()) {
    if (HWND window = GetAncestor(focused, GA_ROOT)) ::SetFocus(window);
  }
}

bool XamlView::IsFocused() const {
  auto& s = *state_;
  if (!s.enabled) return false;
  bool focused = false;
  Guard("IsFocused", [&] {
    auto target = s.FocusTarget();
    if (!target || !target.XamlRoot()) return;
    if (target.FocusState() == X::FocusState::Unfocused) return;
    const auto current = X::Input::FocusManager::GetFocusedElement(target.XamlRoot());
    focused = Same(current, target);
  });
  return focused;
}

ViewInteractionState XamlView::GetInteractionState() const {
  auto& s = *state_;
  ViewInteractionState state{};
  if (!s.element) {
    return state;
  }

  State* root = s.FindRootState();
  HWND host = (root && root->window && IsWindow(root->window)) ? root->window : nullptr;
  const bool win_focused = host != nullptr && GetForegroundWindow() == host;
  state.window_focused = win_focused ? ViewStateValue::Active : ViewStateValue::Inactive;

  const bool is_control_kind =
      s.kind == ViewKind::Button || s.kind == ViewKind::Checkbox || s.kind == ViewKind::Toggle ||
      s.kind == ViewKind::Picker || s.kind == ViewKind::TextField || s.kind == ViewKind::Slider;

  bool effective_enabled = s.enabled;
  Guard("GetInteractionState.Enabled", [&] {
    if (auto ctrl = s.FocusTarget()) {
      effective_enabled = ctrl.IsEnabled();
    }
  });
  if (is_control_kind || s.kind == ViewKind::ProgressBar) {
    state.disabled = effective_enabled ? ViewStateValue::Inactive : ViewStateValue::Active;
  } else {
    state.disabled = s.enabled ? ViewStateValue::Inactive : ViewStateValue::Active;
  }

  bool is_loaded = false;
  Guard("GetInteractionState.Loaded", [&] { is_loaded = s.element.IsLoaded(); });
  const bool can_interact = is_loaded && s.visible && s.hit_test_visible && effective_enabled;

  if (is_control_kind) {
    state.focused =
        (can_interact && IsFocused()) ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.focused = ViewStateValue::NotApplicable;
  }

  const bool hover_applicable = is_control_kind || s.kind == ViewKind::Container;
  if (hover_applicable) {
    bool is_hovered = false;
    if (can_interact && !s.suppress_stale_transient) {
      Guard("GetInteractionState.Hover", [&] {
        if (auto btn_base = s.element.try_as<C::Primitives::ButtonBase>()) {
          is_hovered = btn_base.IsPointerOver();
        } else {
          is_hovered = s.state_pointer_over;
          if (!is_hovered && s.common_states_group) {
            if (auto cur = s.common_states_group.CurrentState()) {
              const auto name = cur.Name();
              if (name == L"PointerOver" || name == L"PointerOverUnfocused" ||
                  name == L"PointerOverPressed") {
                is_hovered = true;
              }
            }
          }
        }
      });
    }
    state.hovered = is_hovered ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.hovered = ViewStateValue::NotApplicable;
  }

  if (s.kind == ViewKind::Button || s.kind == ViewKind::Checkbox || s.kind == ViewKind::Toggle ||
      s.kind == ViewKind::Picker) {
    bool is_pressed = false;
    if (can_interact && !s.suppress_stale_transient) {
      Guard("GetInteractionState.Pressed", [&] {
        if (auto btn_base = s.element.try_as<C::Primitives::ButtonBase>()) {
          is_pressed = btn_base.IsPressed();
        } else {
          bool group_has_state = false;
          if (s.common_states_group) {
            if (auto cur = s.common_states_group.CurrentState()) {
              group_has_state = true;
              const auto name = cur.Name();
              is_pressed = (name == L"Pressed" || name == L"PointerOverPressed");
            }
          }
          if (!group_has_state || s.state_is_pressed) {
            is_pressed = is_pressed || s.state_is_pressed;
          }
        }
      });
    }
    state.pressed = is_pressed ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.pressed = ViewStateValue::NotApplicable;
  }

  if (s.kind == ViewKind::Checkbox) {
    bool checked = false;
    Guard("GetInteractionState.Checkbox", [&] {
      if (auto cb = s.element.try_as<C::CheckBox>()) {
        auto val = cb.IsChecked();
        checked = (val != nullptr && val.Value());
      }
    });
    state.checked = checked ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else if (s.kind == ViewKind::Toggle) {
    bool checked = false;
    Guard("GetInteractionState.Toggle", [&] {
      if (auto sw = s.element.try_as<C::ToggleSwitch>()) {
        checked = sw.IsOn();
      }
    });
    state.checked = checked ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.checked = ViewStateValue::NotApplicable;
  }

  if (s.kind == ViewKind::Picker) {
    bool selected = false;
    Guard("GetInteractionState.Picker", [&] {
      if (auto combo = s.element.try_as<C::ComboBox>()) {
        selected = combo.SelectedIndex() >= 0;
      }
    });
    state.selected = selected ? ViewStateValue::Active : ViewStateValue::Inactive;
  } else {
    state.selected = ViewStateValue::NotApplicable;
  }

  return state;
}

void XamlView::ResetTransientInteractionState() {
  auto& s = *state_;
  s.state_pointer_over = false;
  s.state_is_pressed = false;
  s.state_press_captured = false;
}

void XamlView::SyncWindowObservation() {
  state_->UpdateHostActivateHook();
}

void XamlView::StartListening() {
  auto& s = *state_;
  if (s.listening) return;
  s.listening = true;
  s.UpdateHostActivateHook();
  State* state = state_.get();
  Guard("StartListening", [&] {
    if (s.button) {
      s.click = s.button.Click(winrt::auto_revoke, [state](auto&&, auto&&) {
        state->Emit(ButtonClickedEvent(state->impl->id));
      });
    }
    if (s.text_box) {
      s.text_changed = s.text_box.TextChanged(winrt::auto_revoke, [state](auto&&, auto&&) {
        if (state->suppress_change || state->secure) return;
        if (state->impl->editor) {
          state->impl->editor->Changed();
          return;
        }
        state->Emit(TextFieldChangedEvent(state->impl->id,
                                          winrt::to_string(state->text_box.Text())));
      });
      s.password_changed =
          s.password_box.PasswordChanged(winrt::auto_revoke, [state](auto&&, auto&&) {
            if (state->suppress_change || !state->secure) return;
            state->Emit(TextFieldChangedEvent(state->impl->id,
                                              winrt::to_string(state->password_box.Password())));
          });
      auto on_key = [state](auto&&, const X::Input::KeyRoutedEventArgs& args) {
        if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
        if (state->multiline && !state->secure) return;  // a newline, not a submit
        args.Handled(true);
        state->Emit(TextFieldSubmittedEvent(state->impl->id));
      };
      s.text_key = s.text_box.PreviewKeyDown(winrt::auto_revoke, on_key);
      s.password_key = s.password_box.PreviewKeyDown(winrt::auto_revoke, on_key);
    }
    if (s.button || s.field_host || s.generic_control) {
      // GotFocus / LostFocus bubble: the text field's Grid hears both boxes.
      X::UIElement source = s.button
                                ? X::UIElement(s.button)
                                : (s.field_host ? X::UIElement(s.field_host)
                                                : X::UIElement(s.generic_control));
      s.got_focus = source.GotFocus(winrt::auto_revoke, [state](auto&&, auto&&) {
        auto keep = (state->impl && state->impl->owner)
                        ? state->impl->owner->weak_from_this().lock()
                        : nullptr;
        state->Emit(ViewFocusedEvent(state->impl->id));
        state->impl->NotifyInteractionStateChanged();
      });
      s.lost_focus = source.LostFocus(winrt::auto_revoke, [state](auto&&, auto&&) {
        auto keep = (state->impl && state->impl->owner)
                        ? state->impl->owner->weak_from_this().lock()
                        : nullptr;
        state->Emit(ViewBlurredEvent(state->impl->id));
        state->impl->NotifyInteractionStateChanged();
      });
    }
    if (s.element) {
      auto root_point = [state](const X::Input::PointerRoutedEventArgs& args) {
        if (state->window && state->root_grid) {
          return args.GetCurrentPoint(state->root_grid);
        }
        X::UIElement rel = state->element;
        if (auto xr = state->element.XamlRoot(); xr) {
          if (auto content = xr.Content()) {
            rel = content;
          }
        } else if (View* root_view = state->impl->Root()) {
          if (auto& root_impl = ViewInternal::Of(*root_view);
              root_impl.platform && root_impl.platform->xaml &&
              root_impl.platform->xaml->state_->element) {
            rel = root_impl.platform->xaml->state_->element;
          }
        }
        return args.GetCurrentPoint(rel);
      };
      auto xaml_modifiers = [](winrt::Windows::System::VirtualKeyModifiers m) -> int {
        using VM = winrt::Windows::System::VirtualKeyModifiers;
        uint32_t mods = 0;
        if ((m & VM::Shift) != VM::None) mods |= static_cast<uint32_t>(ModifierKey::Shift);
        if ((m & VM::Control) != VM::None) mods |= static_cast<uint32_t>(ModifierKey::Ctrl);
        if ((m & VM::Menu) != VM::None) mods |= static_cast<uint32_t>(ModifierKey::Alt);
        if ((m & VM::Windows) != VM::None) mods |= static_cast<uint32_t>(ModifierKey::Meta);
        return static_cast<int>(mods);
      };
      auto make_simple_pointer = [state, root_point, xaml_modifiers](ViewPointerEventKind kind) {
        return [state, root_point, xaml_modifiers, kind](
                   IInspectable const&, const X::Input::PointerRoutedEventArgs& args) {
          const auto pos = root_point(args).Position();
          state->Emit(ViewPointerEvent(state->impl->id, kind, pos.X, pos.Y,
                                       xaml_modifiers(args.KeyModifiers())));
          if (kind == ViewPointerEventKind::Enter) {
            state->Emit(ViewMouseEnteredEvent(state->impl->id));
          } else if (kind == ViewPointerEventKind::Leave) {
            state->Emit(ViewMouseExitedEvent(state->impl->id));
          }
        };
      };
      auto on_pressed = [state, root_point, xaml_modifiers](
                            IInspectable const&, const X::Input::PointerRoutedEventArgs& args) {
        auto pt = root_point(args);
        const auto pos = pt.Position();
        const bool secondary = pt.Properties().IsRightButtonPressed();
        const int clicks = state->NextClickCount(pos.X, pos.Y, secondary);
        state->Emit(ViewPointerEvent(
            state->impl->id,
            secondary ? ViewPointerEventKind::SecondaryDown : ViewPointerEventKind::Down, pos.X,
            pos.Y, xaml_modifiers(args.KeyModifiers()), clicks));
      };
      auto on_moved = [state, root_point, xaml_modifiers](
                          IInspectable const&, const X::Input::PointerRoutedEventArgs& args) {
        const bool perf_on = winui3_perf::Enabled();
        const int64_t t0 = perf_on ? winui3_perf::NowTicks() : 0;
        const auto pos = root_point(args).Position();
        state->Emit(ViewPointerEvent(state->impl->id, ViewPointerEventKind::Move, pos.X, pos.Y,
                                     xaml_modifiers(args.KeyModifiers())));
        if (perf_on) winui3_perf::RecordSince(t0, "pointerMove", 1);
      };
      auto on_released = [state, root_point, xaml_modifiers](
                             IInspectable const&, const X::Input::PointerRoutedEventArgs& args) {
        const auto pos = root_point(args).Position();
        state->Emit(ViewPointerEvent(state->impl->id, ViewPointerEventKind::Up, pos.X, pos.Y,
                                     xaml_modifiers(args.KeyModifiers()),
                                     (std::max)(1, state->last_click_count)));
      };
      auto on_canceled = make_simple_pointer(ViewPointerEventKind::Cancel);
      auto on_entered = make_simple_pointer(ViewPointerEventKind::Enter);
      auto on_exited = make_simple_pointer(ViewPointerEventKind::Leave);
      auto on_wheel = [state, root_point, xaml_modifiers](
                          IInspectable const&, const X::Input::PointerRoutedEventArgs& args) {
        const bool perf_on = winui3_perf::Enabled();
        const int64_t t0 = perf_on ? winui3_perf::NowTicks() : 0;
        auto pt = root_point(args);
        const auto pos = pt.Position();
        const double delta = static_cast<double>(pt.Properties().MouseWheelDelta()) / 120.0;
        const bool horiz = pt.Properties().IsHorizontalMouseWheel();
        state->Emit(ViewScrollEvent(state->impl->id, pos.X, pos.Y, horiz ? delta : 0.0,
                                    horiz ? 0.0 : delta, xaml_modifiers(args.KeyModifiers())));
        if (perf_on) winui3_perf::RecordSince(t0, "wheel", 1);
      };
      if (s.window) {
        // Use AddHandler(..., handledEventsToo=true) on root islands so native
        // controls that mark pointer events Handled never starve hover/click routing.
        auto add_root = [&](X::Input::PointerEventHandler& slot, X::RoutedEvent const& ev,
                            auto&& fn) {
          slot = X::Input::PointerEventHandler(fn);
          s.element.AddHandler(ev, winrt::box_value(slot), true);
        };
        add_root(s.root_pointer_pressed, X::UIElement::PointerPressedEvent(), on_pressed);
        add_root(s.root_pointer_moved, X::UIElement::PointerMovedEvent(), on_moved);
        add_root(s.root_pointer_released, X::UIElement::PointerReleasedEvent(), on_released);
        add_root(s.root_pointer_canceled, X::UIElement::PointerCanceledEvent(), on_canceled);
        add_root(s.root_pointer_entered, X::UIElement::PointerEnteredEvent(), on_entered);
        add_root(s.root_pointer_exited, X::UIElement::PointerExitedEvent(), on_exited);
        add_root(s.root_pointer_wheel, X::UIElement::PointerWheelChangedEvent(), on_wheel);
      } else {
        s.pointer_pressed = s.element.PointerPressed(winrt::auto_revoke, on_pressed);
        s.pointer_moved = s.element.PointerMoved(winrt::auto_revoke, on_moved);
        s.pointer_released = s.element.PointerReleased(winrt::auto_revoke, on_released);
        s.pointer_canceled = s.element.PointerCanceled(winrt::auto_revoke, on_canceled);
        s.pointer_entered = s.element.PointerEntered(winrt::auto_revoke, on_entered);
        s.pointer_exited = s.element.PointerExited(winrt::auto_revoke, on_exited);
        s.pointer_wheel = s.element.PointerWheelChanged(winrt::auto_revoke, on_wheel);
      }
      auto make_key_handler = [state](bool is_down) {
        return [state, is_down](auto&&, const X::Input::KeyRoutedEventArgs& args) {
          if (state->impl->EmitKeyEvent(static_cast<int>(args.Key()), is_down,
                                        CurrentWin32KeyModifiers(), "", true)) {
            args.Handled(true);
          }
        };
      };
      if (s.window) {
        s.root_key_down = s.element.PreviewKeyDown(
            winrt::auto_revoke,
            [state](auto&&, const X::Input::KeyRoutedEventArgs& args) {
              if (state->EmitRootKeyFromXaml(static_cast<int>(args.Key()), true,
                                             GetMessageTime())) {
                args.Handled(true);
              }
            });
        s.root_key_up = s.element.PreviewKeyUp(
            winrt::auto_revoke,
            [state](auto&&, const X::Input::KeyRoutedEventArgs& args) {
              if (state->EmitRootKeyFromXaml(static_cast<int>(args.Key()), false,
                                             GetMessageTime())) {
                args.Handled(true);
              }
            });
        SyncRootKeyHook();
      } else {
        s.raw_key_down = s.element.KeyDown(winrt::auto_revoke, make_key_handler(true));
        s.raw_key_up = s.element.KeyUp(winrt::auto_revoke, make_key_handler(false));
      }
    }
  });
}

void XamlView::StopListening() {
  auto& s = *state_;
  s.listening = false;
  s.RemoveHostActivateHook();
  s.click.revoke();
  s.text_changed.revoke();
  s.password_changed.revoke();
  s.text_key.revoke();
  s.password_key.revoke();
  s.got_focus.revoke();
  s.lost_focus.revoke();
  s.pointer_pressed.revoke();
  s.pointer_moved.revoke();
  s.pointer_released.revoke();
  s.pointer_canceled.revoke();
  s.pointer_entered.revoke();
  s.pointer_exited.revoke();
  s.pointer_wheel.revoke();
  auto remove_root = [&](X::Input::PointerEventHandler& slot, X::RoutedEvent const& ev) {
    if (s.element && slot) {
      s.element.RemoveHandler(ev, winrt::box_value(slot));
    }
    slot = nullptr;
  };
  Guard("StopListening.RemoveHandler", [&] {
    remove_root(s.root_pointer_pressed, X::UIElement::PointerPressedEvent());
    remove_root(s.root_pointer_moved, X::UIElement::PointerMovedEvent());
    remove_root(s.root_pointer_released, X::UIElement::PointerReleasedEvent());
    remove_root(s.root_pointer_canceled, X::UIElement::PointerCanceledEvent());
    remove_root(s.root_pointer_entered, X::UIElement::PointerEnteredEvent());
    remove_root(s.root_pointer_exited, X::UIElement::PointerExitedEvent());
    remove_root(s.root_pointer_wheel, X::UIElement::PointerWheelChangedEvent());
  });
  s.raw_key_down.revoke();
  s.raw_key_up.revoke();
  s.root_key_down.revoke();
  s.root_key_up.revoke();
  s.has_pending_hook_key = false;
  if (s.window) {
    SyncRootKeyHook();
  }
}

void XamlView::ObserveResize(bool observe) {
  auto& s = *state_;
  if (!s.window) {
    if (observe && s.element && !s.size_changed) {
      State* state = state_.get();
      Guard("ObserveResize", [&] {
        s.size_changed = s.element.SizeChanged(
            winrt::auto_revoke, [state](auto&&, auto&&) { state->impl->OnNativeResized(); });
      });
    } else if (!observe) {
      s.size_changed.revoke();
    }
    return;
  }
  auto& dispatcher = WindowMessageDispatcher::GetInstance();
  if (observe && !s.resize_handler_id) {
    State* state = state_.get();
    s.resize_handler_id = dispatcher.RegisterHandler(
        s.window, {WM_SIZE, WM_DPICHANGED, WM_DESTROY},
        [state](HWND, UINT msg, WPARAM, LPARAM) -> std::optional<LRESULT> {
          if (msg == WM_DESTROY) {
            state->CloseIsland();
            return std::nullopt;
          }
          if (msg == WM_DPICHANGED) {
            state->HandleScaleChange();
          } else if (msg == WM_SIZE) {
            View::BeginUpdates();
            Guard("resizing the island", [state] { state->FitIsland(/*defer_layout=*/true); });
            state->impl->OnNativeResized();
            state->layout_dirty = true;
            View::EndUpdates();
          }
          return std::nullopt;
        });
  } else if (!observe && s.resize_handler_id) {
    dispatcher.UnregisterHandler(s.resize_handler_id);
    s.resize_handler_id = 0;
  }
}

namespace {

struct WinUI3DwmFlushTask {
  std::weak_ptr<View> root_view;
  uint64_t fence_token = 0;
  D::DispatcherQueue dispatcher{nullptr};
  std::shared_ptr<std::atomic<bool>> cancelled;
};

VOID CALLBACK WinUI3DwmFlushCallback(PTP_CALLBACK_INSTANCE, PVOID context) {
  std::unique_ptr<WinUI3DwmFlushTask> task(static_cast<WinUI3DwmFlushTask*>(context));
  if (!task || !task->cancelled || task->cancelled->load(std::memory_order_acquire)) {
    return;
  }
  BOOL dwm_enabled = FALSE;
  const bool presented =
      SUCCEEDED(DwmIsCompositionEnabled(&dwm_enabled)) && dwm_enabled && SUCCEEDED(DwmFlush());
  if (task->cancelled->load(std::memory_order_acquire)) {
    return;
  }
  auto weak_root = std::move(task->root_view);
  const uint64_t token = task->fence_token;
  auto cancel = std::move(task->cancelled);
  auto finish = [weak_root, token, cancel, presented]() {
    if (cancel->load(std::memory_order_acquire)) {
      return;
    }
    if (auto root = weak_root.lock()) {
      ViewInternal::Of(*root).CompleteNativeFrameFence(
          token, presented ? ViewFrameStage::Capturable : ViewFrameStage::Painted,
          presented ? ViewFrameNotificationStatus::Completed
                    : ViewFrameNotificationStatus::Unavailable);
    }
  };
  bool enqueued = false;
  if (task->dispatcher) {
    try {
      enqueued = task->dispatcher.TryEnqueue(D::DispatcherQueueHandler(finish));
    } catch (...) {
      enqueued = false;
    }
  }
  if (!enqueued) {
    RunOnMainThread(std::move(finish));
  }
}

}  // namespace

ViewFrameStage XamlView::GetGuaranteedFrameStage() const {
  const auto& s = *state_;
  if (s.window && !s.source) {
    return ViewFrameStage::None;
  }
  BOOL dwm_enabled = FALSE;
  const bool dwm_ok = SUCCEEDED(DwmIsCompositionEnabled(&dwm_enabled)) && dwm_enabled;
  return dwm_ok ? ViewFrameStage::Capturable : ViewFrameStage::Painted;
}

ViewFrameNotificationStatus XamlView::QueryFrameWindowState() const {
  const auto& s = *state_;
  if (!s.source || !s.window || !IsWindow(s.window)) {
    return ViewFrameNotificationStatus::WindowClosed;
  }
  if (IsIconic(s.window)) {
    return ViewFrameNotificationStatus::WindowMinimized;
  }
  if (!IsWindowVisible(s.window)) {
    return ViewFrameNotificationStatus::WindowHidden;
  }
  return ViewFrameNotificationStatus::Completed;
}

void XamlView::CancelFrameFence() {
  auto& s = *state_;
  s.frame_fence_token = 0;
  s.frame_fence_requested = ViewFrameStage::None;
  s.frame_render_ticks = 0;
  s.frame_loaded_revoker.revoke();
  if (s.frame_rendering_token.value != 0) {
    const auto token = s.frame_rendering_token;
    s.frame_rendering_token = {};
    Guard("FrameFence.RevokeRendering", [token] { M::CompositionTarget::Rendering(token); });
  }
  if (s.frame_window_handler_id) {
    WindowMessageDispatcher::GetInstance().UnregisterHandler(s.frame_window_handler_id);
    s.frame_window_handler_id = 0;
  }
  if (s.frame_dwm_cancel) {
    s.frame_dwm_cancel->store(true, std::memory_order_release);
    s.frame_dwm_cancel.reset();
  }
}

void XamlView::BeginFrameFence(uint64_t fence_token, ViewFrameStage requested_stage) {
  auto& s = *state_;
  CancelFrameFence();
  const ViewFrameNotificationStatus initial = QueryFrameWindowState();
  if (initial != ViewFrameNotificationStatus::Completed) {
    s.impl->CompleteNativeFrameFence(fence_token, ViewFrameStage::None, initial);
    return;
  }

  auto weak_root = s.impl->owner->weak_from_this();
  s.frame_fence_token = fence_token;
  s.frame_fence_requested = requested_stage;

  // Monitor native window visibility/minimize/destroy transitions independently
  // of XAML rendering so hidden/minimized/closed windows terminate waits immediately.
  s.frame_window_handler_id = WindowMessageDispatcher::GetInstance().RegisterHandler(
      s.window, {WM_SHOWWINDOW, WM_SIZE, WM_DESTROY, WM_NCDESTROY},
      [weak_root](HWND target, UINT msg, WPARAM wp, LPARAM) -> std::optional<LRESULT> {
        auto root = weak_root.lock();
        if (!root) {
          return std::nullopt;
        }
        if (msg == WM_SHOWWINDOW && wp == FALSE) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              IsIconic(target) ? ViewFrameNotificationStatus::WindowMinimized
                               : ViewFrameNotificationStatus::WindowHidden);
        } else if (msg == WM_SIZE && (wp == SIZE_MINIMIZED || IsIconic(target))) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              ViewFrameNotificationStatus::WindowMinimized);
        } else if (msg == WM_DESTROY || msg == WM_NCDESTROY) {
          ViewInternal::Of(*root).AbortNativeFrameFence(
              ViewFrameNotificationStatus::WindowClosed);
        }
        return std::nullopt;
      });

  auto start_xaml_commit = [weak_root, fence_token, requested_stage]() {
    auto root = weak_root.lock();
    if (!root) {
      return;
    }
    auto& root_impl = ViewInternal::Of(*root);
    if (!root_impl.platform || !root_impl.platform->xaml) {
      return;
    }
    auto& st = *root_impl.platform->xaml->state_;
    if (st.frame_fence_token != fence_token) {
      return;
    }
    st.frame_loaded_revoker.revoke();
    const ViewFrameNotificationStatus cur_state = root_impl.platform->xaml->QueryFrameWindowState();
    if (cur_state != ViewFrameNotificationStatus::Completed) {
      root_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::None, cur_state);
      return;
    }

    // Step 1: Flush pending WinUI 3 canvases and commit XAML Measure/Arrange.
#ifndef NATIVEAPI_EXCLUDE_CANVAS_VIEW
    FlushPendingWinUI3Canvases();
#endif
    st.layout_dirty = false;
    bool layout_ok = false;
    Guard("FrameFence.UpdateLayout", [&] {
      if (st.root_grid) {
        st.root_grid.UpdateLayout();
        layout_ok = true;
      }
    });
    if (!layout_ok) {
      root_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::None,
                                         ViewFrameNotificationStatus::Unavailable);
      return;
    }
    if (requested_stage == ViewFrameStage::LayoutCommitted) {
      root_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                                         ViewFrameNotificationStatus::Completed);
      return;
    }

    // Step 2: Wait for two WinUI 3 CompositionTarget::Rendering frames.
    // Tick 1 executes XAML's render pass for the updated layout and submits it
    // to Microsoft.UI.Composition; Tick 2 confirms that submission finished.
    // Classic Win32 WM_PAINT never triggers or advances this WinUI 3 path.
    st.frame_render_ticks = 0;
    bool subscribed = false;
    Guard("FrameFence.SubscribeRendering", [&st, &subscribed, weak_root, fence_token, requested_stage] {
      st.frame_rendering_token = M::CompositionTarget::Rendering(
          [weak_root, fence_token, requested_stage](auto&&, auto&&) {
            auto live_root = weak_root.lock();
            if (!live_root) {
              return;
            }
            auto& live_impl = ViewInternal::Of(*live_root);
            if (!live_impl.platform || !live_impl.platform->xaml) {
              return;
            }
            auto& cur = *live_impl.platform->xaml->state_;
            if (cur.frame_fence_token != fence_token) {
              return;
            }
            if (++cur.frame_render_ticks < 2) {
              return;
            }
            if (cur.frame_rendering_token.value != 0) {
              const auto tok = cur.frame_rendering_token;
              cur.frame_rendering_token = {};
              Guard("FrameFence.UnsubscribeRendering",
                    [tok] { M::CompositionTarget::Rendering(tok); });
            }
            const ViewFrameNotificationStatus win_state =
                live_impl.platform->xaml->QueryFrameWindowState();
            if (win_state != ViewFrameNotificationStatus::Completed) {
              live_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::None, win_state);
              return;
            }
            if (requested_stage == ViewFrameStage::Painted) {
              live_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                                                 ViewFrameNotificationStatus::Completed);
              return;
            }

            // Step 3: Confirm DWM composed the DirectComposition frame off-thread.
            BOOL dwm_enabled = FALSE;
            if (FAILED(DwmIsCompositionEnabled(&dwm_enabled)) || !dwm_enabled) {
              live_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                                                 ViewFrameNotificationStatus::Unavailable);
              return;
            }
            auto dispatcher = D::DispatcherQueue::GetForCurrentThread();
            auto cancel_flag = std::make_shared<std::atomic<bool>>(false);
            cur.frame_dwm_cancel = cancel_flag;
            auto* task =
                new WinUI3DwmFlushTask{weak_root, fence_token, std::move(dispatcher), cancel_flag};
            if (!TrySubmitThreadpoolCallback(&WinUI3DwmFlushCallback, task, nullptr)) {
              delete task;
              live_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::Painted,
                                                 ViewFrameNotificationStatus::Unavailable);
            }
          });
      subscribed = (st.frame_rendering_token.value != 0);
    });
    if (!subscribed) {
      root_impl.CompleteNativeFrameFence(fence_token, ViewFrameStage::LayoutCommitted,
                                         ViewFrameNotificationStatus::Unavailable);
    }
  };

  bool is_loaded = false;
  Guard("FrameFence.CheckLoaded", [&] { is_loaded = s.canvas && s.canvas.IsLoaded(); });
  if (!is_loaded) {
    if (!s.canvas) {
      s.impl->CompleteNativeFrameFence(fence_token, ViewFrameStage::None,
                                       ViewFrameNotificationStatus::Unavailable);
      return;
    }
    Guard("FrameFence.WaitLoaded", [&] {
      s.frame_loaded_revoker =
          s.canvas.Loaded(winrt::auto_revoke, [start_xaml_commit](auto&&, auto&&) {
            start_xaml_commit();
          });
    });
    return;
  }
  start_xaml_commit();
}

// ---------------------------------------------------------------------------
// The controls
// ---------------------------------------------------------------------------

void XamlView::SetText(const std::string& text) {
  auto& s = *state_;
  if (s.label_text && s.has_cached_text && !s.has_text_runs && s.full_label_text == text) {
    return;
  }
  if (s.button && s.has_cached_text && !s.has_text_runs && s.cached_text == text) {
    return;
  }
  bool changed = false;
  Guard("SetText", [&] {
    if (s.label_text) {
      if (s.has_text_runs) {
        s.label_text.Inlines().Clear();
        s.has_text_runs = false;
        s.cached_text_runs.clear();
      }
      s.full_label_text = text;
      s.cached_text = text;
      s.has_cached_text = true;
      s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
      changed = true;
      s.MarkVisualDirty(/*affects_measure=*/true);
    } else if (s.button) {
      const auto value = ToHString(text);
      s.button.Content(winrt::box_value(value));
      s.cached_text = text;
      s.has_cached_text = true;
      changed = true;
      s.MarkVisualDirty(/*affects_measure=*/true);
    } else if (s.text_box) {
      const auto value = ToHString(text);
      const auto current = s.secure ? s.password_box.Password() : s.text_box.Text();
      if (current == value) {
        return;
      }
      const int32_t old_start = s.text_box.SelectionStart();
      const int32_t old_sel_len = s.text_box.SelectionLength();
      const int32_t old_len = static_cast<int32_t>(s.text_box.Text().size());
      ++s.suppress_change;
      if (s.text_box.Text() != value) {
        s.text_box.Text(value);
      }
      if (s.password_box.Password() != value) {
        s.password_box.Password(value);
      }
      --s.suppress_change;
      if (!s.secure) {
        const int32_t new_len = static_cast<int32_t>(value.size());
        const int32_t next_start =
            (old_len == 0 || (old_sel_len == 0 && old_start >= old_len))
                ? new_len
                : (std::clamp)(old_start, int32_t{0}, new_len);
        s.text_box.SelectionStart(next_start);
        s.text_box.SelectionLength(0);
      }
      return;  // a text field's height does not follow its text
    }
  });
  if (changed) {
    s.impl->InvalidateIntrinsicSize();
  }
}

std::string XamlView::GetText() const {
  auto& s = *state_;
  std::string text;
  Guard("GetText", [&] {
    if (s.label_text) {
      text = s.full_label_text;
    } else if (s.button) {
      text = winrt::to_string(winrt::unbox_value_or<winrt::hstring>(s.button.Content(), winrt::hstring()));
    } else if (s.text_box) {
      text = winrt::to_string(s.secure ? s.password_box.Password() : s.text_box.Text());
    }
  });
  return text;
}

void XamlView::SetTextColor(Color color) {
  auto& s = *state_;
  const uint32_t rgba = color.a == 0 ? 0u : PackRgba(color);
  if (s.has_fg_cache && s.cached_fg_rgba == rgba) return;
  s.has_fg_cache = true;
  s.cached_fg_rgba = rgba;
  Guard("SetTextColor", [&] {
    const bool has_color = color.a != 0;
    auto apply = [&](auto& target, const auto& prop) {
      if (has_color) target.Foreground(Brush(color));
      else target.ClearValue(prop);
    };
    if (s.label_text) apply(s.label_text, C::TextBlock::ForegroundProperty());
    for (auto& control : s.Controls()) apply(control, C::Control::ForegroundProperty());
    s.MarkVisualDirty();
  });
}

void XamlView::SetFontSize(double size) {
  auto& s = *state_;
  const double next = size > 0 ? size : 0.0;
  if (s.has_font_size_cache && s.font_size == next) return;
  s.has_font_size_cache = true;
  s.font_size = next;
  Guard("SetFontSize", [&] {
    auto apply = [&](auto& target, const auto& prop) {
      if (next > 0) target.FontSize(next);
      else target.ClearValue(prop);
    };
    if (s.label_text) {
      apply(s.label_text, C::TextBlock::FontSizeProperty());
      if (s.line_spacing != 0.0 || s.line_height != 0.0) {
        ApplyLineHeight(s.label_text, s.EffectiveLineHeight());
      }
      if (s.tracking != 0.0) {
        const double base_size = s.font_size > 0.0 ? s.font_size : 14.0;
        s.label_text.CharacterSpacing(
            static_cast<int32_t>(std::lround(s.tracking * 1000.0 / base_size)));
      }
      if (s.line_limit > 0) {
        s.SyncLabelDisplay();
      }
      s.SyncLabelTextLayout();
    }
    for (auto& control : s.Controls()) apply(control, C::Control::FontSizeProperty());
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetFontFamily(const std::optional<std::string>& family) {
  auto& s = *state_;
  if (s.has_font_family_cache && s.cached_font_family == family) return;
  s.has_font_family_cache = true;
  s.cached_font_family = family;
  Guard("SetFontFamily", [&] {
    // Keep WinUI 3's default composite XamlAutoFontFamily (Segoe UI Variable +
    // Microsoft YaHei UI / CJK fallbacks) for system UI font requests; forcing
    // bare "Segoe UI" breaks CJK fallback to SimSun at intermediate weights.
    const bool custom = family && !IsWindowsSystemUIFont(*family);
    const winrt::hstring name = custom ? ResolveCustomWinUI3FontName(*family) : winrt::hstring{};
    auto apply = [&](auto& target, const auto& prop) {
      if (custom) target.FontFamily(M::FontFamily(name));
      else target.ClearValue(prop);
    };
    if (s.label_text) {
      apply(s.label_text, C::TextBlock::FontFamilyProperty());
      if (s.line_limit > 0) s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
    }
    for (auto& control : s.Controls()) apply(control, C::Control::FontFamilyProperty());
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetFontWeight(int weight) {
  auto& s = *state_;
  const int next = weight > 0 ? (std::clamp)(weight, 100, 900) : 0;
  if (s.has_font_weight_cache && s.cached_font_weight == next) return;
  s.has_font_weight_cache = true;
  s.cached_font_weight = next;
  Guard("SetFontWeight", [&] {
    const winrt::Windows::UI::Text::FontWeight fw{
        static_cast<uint16_t>(next > 0 ? next : 400)};
    auto apply = [&](auto& target, const auto& prop) {
      if (next > 0) target.FontWeight(fw);
      else target.ClearValue(prop);
    };
    if (s.label_text) {
      apply(s.label_text, C::TextBlock::FontWeightProperty());
      if (s.line_limit > 0) s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
    }
    for (auto& control : s.Controls()) apply(control, C::Control::FontWeightProperty());
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetTextAlignment(TextAlignment alignment) {
  auto& s = *state_;
  if (s.has_text_alignment_cache && s.cached_text_alignment == alignment) {
    return;
  }
  s.has_text_alignment_cache = true;
  s.cached_text_alignment = alignment;
  Guard("SetTextAlignment", [&] {
    if (s.label_text) {
      s.label_text.TextAlignment(ToXamlAlignment(alignment));
      s.SyncLabelTextLayout();
    }
    if (s.text_box) s.text_box.TextAlignment(ToXamlAlignment(alignment));
    // PasswordBox has no alignment of its own.
    s.MarkVisualDirty();
  });
}

void XamlView::SetTextVerticalAlignment(TextVerticalAlignment alignment) {
  auto& s = *state_;
  if (s.text_vertical_alignment == alignment) {
    return;
  }
  s.text_vertical_alignment = alignment;
  Guard("SetTextVerticalAlignment", [&] {
    if (s.label_text) {
      s.SyncLabelTextLayout();
      s.MarkVisualDirty();
    }
  });
}

TextLayoutMetrics XamlView::GetLabelTextLayoutMetrics() const {
  auto& s = *state_;
  if (!s.label_text || !s.impl) {
    return TextLayoutMetrics{};
  }
  TextLayoutMetrics result{};
  Guard("GetLabelTextLayoutMetrics", [&] {
    double scale = 0.0;
    if (auto xr = s.label_text.XamlRoot()) {
      scale = xr.RasterizationScale();
    }
    if (scale <= 0.0) {
      if (auto* root = s.FindRootState(); root && root->window) {
        scale = ScaleFor(root->window);
      } else {
        const HMONITOR primary = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        scale = primary ? GetScaleFactorForMonitor(primary) : ScaleFor(nullptr);
      }
    }
    if (scale <= 0.0) scale = 1.0;

    const EdgeInsets insets = EdgeInsets::All(s.cached_border_width);
    const Rectangle cur = GetFrame();
    const bool has_width = s.has_frame && cur.width > 0.0;
    const bool has_height = s.has_frame && cur.height > 0.0;
    const double inner_w = (std::max)(0.0, cur.width - insets.left - insets.right);
    const double inner_h = (std::max)(0.0, cur.height - insets.top - insets.bottom);

    TextLayoutOptions opts{};
    opts.font_family = s.impl->font_family.value_or("");
    opts.font_size = s.impl->font_size;
    opts.font_weight = s.impl->font_weight > 0 ? s.impl->font_weight : 400;
    opts.italic = false;
    opts.max_width = has_width ? inner_w : 0.0;
    opts.line_limit = s.impl->line_limit;
    opts.line_height = s.impl->line_height;
    opts.line_spacing = s.impl->line_spacing;
    opts.tracking = s.impl->tracking;
    opts.scale_factor = scale;
    opts.text_alignment = s.impl->text_alignment;

    std::vector<TextRun> runs_input;
    if (!s.impl->text_runs.empty()) {
      runs_input = s.impl->text_runs;
    } else {
      const std::string plain = GetText();
      if (!plain.empty()) {
        TextRun single;
        single.text = plain;
        single.font_family = opts.font_family;
        single.font_size = opts.font_size;
        single.font_weight = opts.font_weight;
        single.tracking = opts.tracking;
        runs_input.push_back(std::move(single));
      }
    }

    TextLayoutMetrics metrics = MeasureWindowsDirectWriteTextRunsLayout(
        runs_input, opts, ViewBackend::WinUI3, has_width);
    if (!metrics.valid) {
      return;
    }
    metrics.content_insets = insets;

    if (metrics.line_count > 0) {
      const float inf = std::numeric_limits<float>::infinity();
      const bool wrap = has_width && opts.line_limit != 1;
      const auto block = s.LabelMeasurementBlock();
      block.Measure(winrt::Windows::Foundation::Size{
          wrap ? static_cast<float>(inner_w) : inf, inf});
      const auto desired = block.DesiredSize();
      const double live_baseline = static_cast<double>(block.BaselineOffset());

      if (desired.Width > 0.0f && desired.Height > 0.0f) {
        const double xaml_w = static_cast<double>(desired.Width);
        const double xaml_h = static_cast<double>(desired.Height);
        const double prev_log_x = metrics.logical_bounds.x;
        const double prev_log_w = metrics.logical_bounds.width;
        const double span = metrics.last_baseline - metrics.first_baseline;
        if (live_baseline > 0.0 && std::isfinite(live_baseline)) {
          metrics.first_baseline = live_baseline;
          metrics.last_baseline = live_baseline + span;
        }
        metrics.size = Size{xaml_w, xaml_h};
        metrics.logical_bounds.width = xaml_w;
        metrics.logical_bounds.height = xaml_h;
        if (has_width) {
          if (s.impl->text_alignment == TextAlignment::Center) {
            metrics.logical_bounds.x = (inner_w - xaml_w) * 0.5;
          } else if (s.impl->text_alignment == TextAlignment::End) {
            metrics.logical_bounds.x = inner_w - xaml_w;
          } else {
            metrics.logical_bounds.x = 0.0;
          }
        }
        const double dx = metrics.logical_bounds.x - prev_log_x;
        metrics.ink_bounds.x += dx;
        if (xaml_w > prev_log_w && metrics.ink_bounds.width > 0.0) {
          metrics.ink_bounds.width += (xaml_w - prev_log_w);
        }
        metrics.clip_margins = EdgeInsets{
            (std::max)(0.0, metrics.logical_bounds.y - metrics.ink_bounds.y),
            (std::max)(0.0, (metrics.ink_bounds.x + metrics.ink_bounds.width) -
                                (metrics.logical_bounds.x + metrics.logical_bounds.width)),
            (std::max)(0.0, (metrics.ink_bounds.y + metrics.ink_bounds.height) -
                                (metrics.logical_bounds.y + metrics.logical_bounds.height)),
            (std::max)(0.0, metrics.logical_bounds.x - metrics.ink_bounds.x),
        };
      }
    }

    double top_y = 0.0;
    if (has_height && metrics.line_count > 0) {
      if (s.text_vertical_alignment == TextVerticalAlignment::Center) {
        top_y = (inner_h - metrics.size.height) * 0.5;
      } else if (s.text_vertical_alignment == TextVerticalAlignment::Bottom) {
        top_y = inner_h - metrics.size.height;
      }
    }
    const double offset_x = insets.left;
    const double offset_y = insets.top + top_y;
    metrics.logical_bounds.x += offset_x;
    metrics.logical_bounds.y += offset_y;
    if (metrics.line_count > 0) {
      metrics.first_baseline += offset_y;
      metrics.last_baseline += offset_y;
    }
    if (metrics.ink_bounds.width > 0.0 || metrics.ink_bounds.height > 0.0) {
      metrics.ink_bounds.x += offset_x;
      metrics.ink_bounds.y += offset_y;
    } else {
      metrics.ink_bounds.x = metrics.logical_bounds.x;
      metrics.ink_bounds.y = metrics.logical_bounds.y;
    }
    result = metrics;
  });
  return result;
}

void XamlView::SetLineLimit(int limit) {
  auto& s = *state_;
  const int next = limit > 0 ? limit : 0;
  if (s.line_limit == next) return;
  s.line_limit = next;
  Guard("SetLineLimit", [&] {
    if (s.label_text) {
      s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
      s.MarkVisualDirty(/*affects_measure=*/true);
    }
  });
}

void XamlView::SetTruncationMode(TextTruncationMode mode) {
  auto& s = *state_;
  const TextTruncationMode next = NormalizeTextTruncationMode(mode);
  if (s.truncation_mode == next) return;
  s.truncation_mode = next;
  Guard("SetTruncationMode", [&] {
    if (s.label_text) {
      s.SyncLabelDisplay();
      s.SyncLabelTextLayout();
      s.MarkVisualDirty(/*affects_measure=*/true);
    }
  });
}

std::string XamlView::GetDisplayedLabelText() const {
  auto& s = *state_;
  std::string out;
  Guard("GetDisplayedLabelText", [&] {
    if (s.label_text) {
      out = winrt::to_string(s.label_text.Text());
    }
  });
  return out;
}

std::string XamlView::GetLabelAccessibleName() const {
  auto& s = *state_;
  std::string out;
  Guard("GetLabelAccessibleName", [&] {
    if (s.label_text) {
      out = winrt::to_string(X::Automation::AutomationProperties::GetName(s.label_text));
    }
  });
  return out;
}

int XamlView::GetLabelNativeTextTrimming() const {
  auto& s = *state_;
  int out = 0;
  Guard("GetLabelNativeTextTrimming", [&] {
    if (s.label_text) {
      out = static_cast<int>(s.label_text.TextTrimming());
    }
  });
  return out;
}

void XamlView::SetLineHeight(double height) {
  auto& s = *state_;
  if (s.line_height == height) return;
  s.line_height = height;
  Guard("SetLineHeight", [&] {
    if (!s.label_text) return;
    ApplyLineHeight(s.label_text, s.EffectiveLineHeight());
    if (s.line_limit > 0) s.SyncLabelDisplay();
    s.SyncLabelTextLayout();
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetLineSpacing(double spacing) {
  auto& s = *state_;
  if (s.line_spacing == spacing) return;
  s.line_spacing = spacing;
  Guard("SetLineSpacing", [&] {
    if (!s.label_text) return;
    ApplyLineHeight(s.label_text, s.EffectiveLineHeight());
    if (s.line_limit > 0) s.SyncLabelDisplay();
    s.SyncLabelTextLayout();
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetTracking(double tracking) {
  auto& s = *state_;
  if (s.tracking == tracking) return;
  s.tracking = tracking;
  Guard("SetTracking", [&] {
    if (!s.label_text) return;
    const double base_size = s.font_size > 0.0 ? s.font_size : 14.0;
    s.label_text.CharacterSpacing(static_cast<int32_t>(std::lround(tracking * 1000.0 / base_size)));
    if (s.line_limit > 0) s.SyncLabelDisplay();
    s.SyncLabelTextLayout();
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
}

void XamlView::SetTextRuns(const std::vector<TextRun>& runs) {
  auto& s = *state_;
  Guard("SetTextRuns", [&] {
    if (!s.label_text) return;
    s.cached_text_runs = runs;
    s.full_label_text.clear();
    for (const auto& run : runs) s.full_label_text += run.text;
    s.cached_text = s.full_label_text;
    s.has_text_runs = !runs.empty();
    s.has_cached_text = true;
    if (runs.empty()) {
      s.label_text.Inlines().Clear();
    }
    if (s.line_spacing != 0.0 || s.line_height != 0.0) {
      ApplyLineHeight(s.label_text, s.EffectiveLineHeight());
    }
    s.SyncLabelDisplay();
    s.SyncLabelTextLayout();
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
  s.impl->InvalidateIntrinsicSize();
}

void XamlView::ClearTextRuns() {
  auto& s = *state_;
  if (!s.has_text_runs) return;
  Guard("ClearTextRuns", [&] {
    if (!s.label_text) return;
    s.label_text.Inlines().Clear();
    s.cached_text_runs.clear();
    s.has_text_runs = false;
    s.cached_text = s.full_label_text;
    s.has_cached_text = true;
    if (s.line_spacing != 0.0 || s.line_height != 0.0) {
      ApplyLineHeight(s.label_text, s.EffectiveLineHeight());
    }
    s.SyncLabelDisplay();
    s.SyncLabelTextLayout();
    s.MarkVisualDirty(/*affects_measure=*/true);
  });
  s.impl->InvalidateIntrinsicSize();
}

void XamlView::SetPlaceholder(const std::optional<std::string>& placeholder) {
  auto& s = *state_;
  if (!s.text_box) return;
  Guard("SetPlaceholder", [&] {
    const auto value = placeholder ? ToHString(*placeholder) : winrt::hstring();
    s.text_box.PlaceholderText(value);
    s.password_box.PlaceholderText(value);
    s.SyncTextFieldPlaceholderAppearance();
    s.MarkVisualDirty();
  });
}

void XamlView::SetEditable(bool is_editable) {
  auto& s = *state_;
  if (!s.text_box) return;
  Guard("SetEditable", [&] {
    s.text_box.IsReadOnly(!is_editable);
    // PasswordBox has no read-only mode: a read-only secure field refuses input
    // by being disabled.
    s.password_box.IsEnabled(is_editable && s.enabled);
    s.SyncTextFieldPlaceholderAppearance();
    s.MarkVisualDirty();
  });
}

void XamlView::SetSecure(bool is_secure) {
  auto& s = *state_;
  if (!s.text_box || s.secure == is_secure) return;
  Guard("SetSecure", [&] {
    const bool had_focus = IsFocused();
    ++s.suppress_change;
    if (is_secure) {
      s.password_box.Password(s.text_box.Text());
    } else {
      s.text_box.Text(s.password_box.Password());
    }
    --s.suppress_change;
    s.secure = is_secure;
    s.ShowActiveBox();
    if (had_focus) Focus();
  });
  s.impl->InvalidateIntrinsicSize();
}

void XamlView::SetMultiline(bool is_multiline) {
  auto& s = *state_;
  if (!s.text_box) return;
  s.multiline = is_multiline;
  Guard("SetMultiline", [&] {
    s.text_box.AcceptsReturn(is_multiline);
    s.text_box.TextWrapping(is_multiline ? X::TextWrapping::Wrap : X::TextWrapping::NoWrap);
    s.text_box.VerticalContentAlignment(
        is_multiline ? X::VerticalAlignment::Top : X::VerticalAlignment::Center);
    C::ScrollViewer::SetVerticalScrollBarVisibility(
        s.text_box, is_multiline ? C::ScrollBarVisibility::Auto : C::ScrollBarVisibility::Disabled);
    s.EnsureTextFieldTemplatePartsOnLoad();
  });
  s.impl->InvalidateIntrinsicSize();
}

void XamlView::SetBordered(bool is_bordered) {
  auto& s = *state_;
  if (!s.text_box) return;
  s.bordered = is_bordered;
  Guard("SetBordered", [&] {
    static const wchar_t* const kBrushKeys[] = {
        L"TextControlBackground",
        L"TextControlBackgroundPointerOver",
        L"TextControlBackgroundFocused",
        L"TextControlBackgroundDisabled",
        L"TextControlBorderBrush",
        L"TextControlBorderBrushPointerOver",
        L"TextControlBorderBrushFocused",
        L"TextControlBorderBrushDisabled",
        L"TextControlElevationBorderBrush",
        L"TextControlElevationBorderFocusedBrush",
        L"TextControlButtonForeground",
        L"TextControlButtonForegroundPointerOver",
        L"TextControlButtonForegroundPressed",
        L"TextControlButtonBackground",
        L"TextControlButtonBackgroundPointerOver",
        L"TextControlButtonBackgroundPressed",
        L"TextControlButtonBorderBrush",
        L"TextControlButtonBorderBrushPointerOver",
        L"TextControlButtonBorderBrushPressed",
    };
    static const wchar_t* const kThicknessKeys[] = {
        L"TextControlBorderThemeThickness",
        L"TextControlBorderThemeThicknessFocused",
    };
    static const wchar_t* const kDimensionKeys[] = {
        L"TextControlThemeMinHeight",
        L"TextControlThemeMinWidth",
    };
    const auto transparent = Brush(Color{0, 0, 0, 0});
    const X::Thickness zero{0, 0, 0, 0};
    auto set_keys = [&](auto& res, auto const& keys, IInspectable const& val) {
      for (const wchar_t* key : keys) {
        auto boxed = winrt::box_value(winrt::hstring(key));
        if (is_bordered) res.Remove(boxed);
        else res.Insert(boxed, val);
      }
    };
    for (auto& control : s.Controls()) {
      auto res = control.Resources();
      set_keys(res, kBrushKeys, transparent);
      set_keys(res, kThicknessKeys, winrt::box_value(zero));
      set_keys(res, kDimensionKeys, winrt::box_value(0.0));
      if (is_bordered) {
        control.ClearValue(C::Control::BorderThicknessProperty());
        control.ClearValue(C::Control::BorderBrushProperty());
        control.ClearValue(C::Control::PaddingProperty());
        control.ClearValue(C::Control::BackgroundProperty());
        control.ClearValue(X::FrameworkElement::MinHeightProperty());
        control.ClearValue(X::FrameworkElement::MinWidthProperty());
        control.ClearValue(X::FrameworkElement::FocusVisualPrimaryThicknessProperty());
        control.ClearValue(X::FrameworkElement::FocusVisualSecondaryThicknessProperty());
        control.ClearValue(X::UIElement::UseSystemFocusVisualsProperty());
      } else {
        control.BorderThickness(zero);
        control.BorderBrush(transparent);
        control.Padding(zero);
        control.Background(transparent);
        control.MinHeight(0.0);
        control.MinWidth(0.0);
        control.FocusVisualPrimaryThickness(zero);
        control.FocusVisualSecondaryThickness(zero);
        control.UseSystemFocusVisuals(false);
        control.VerticalContentAlignment(
            s.multiline ? X::VerticalAlignment::Top : X::VerticalAlignment::Center);
      }
    }
    s.EnsureTextFieldTemplatePartsOnLoad();
  });
  s.impl->InvalidateIntrinsicSize();
}

void XamlView::SetSelection(TextRange range) {
  auto& s = *state_;
  if (!s.text_box) return;
  Guard("SetSelection", [&] {
    const auto text = s.text_box.Text();
    const size_t total = static_cast<size_t>(text.size());
    const size_t start = (std::min)(range.start, total);
    const size_t length = (std::min)(range.length, total - start);
    s.text_box.Select(static_cast<int32_t>(start), static_cast<int32_t>(length));
  });
}

TextRange XamlView::GetSelection() const {
  auto& s = *state_;
  TextRange result{0, 0};
  if (!s.text_box) return result;
  Guard("GetSelection", [&] {
    const int32_t start = s.text_box.SelectionStart();
    const int32_t length = s.text_box.SelectionLength();
    result.start = start > 0 ? static_cast<size_t>(start) : 0;
    result.length = length > 0 ? static_cast<size_t>(length) : 0;
  });
  return result;
}

void XamlView::InstallEditor(TextEditor& editor) {
  auto& s = *state_;
  if (!s.text_box) return;
  SetMultiline(true);
  auto box = s.text_box;
  editor.read = [this] { return GetText(); };
  editor.write = [this](const std::string& value) { SetText(value); };
  editor.select_all = [box] { Guard("SelectAll", [&] { box.SelectAll(); }); };
  editor.paste = [box] { Guard("Paste", [&] { box.PasteFromClipboard(); }); };
  editor.measure = [box, &editor] {
    double height = 0;
    Guard("DocumentHeight", [&] {
      auto padding = box.Padding();
      auto scroll = FindDescendantByName(box, L"ContentElement").try_as<C::ScrollViewer>();
      if (scroll && scroll.ExtentHeight() > scroll.ViewportHeight()) {
        height = scroll.ExtentHeight() + padding.Top + padding.Bottom;
        return;
      }
      TextMeasureOptions options;
      options.font_size = editor.font_size;
      options.max_width = (std::max)(0.0, box.ActualWidth() - padding.Left - padding.Right);
      auto text = winrt::to_string(box.Text());
      if (text.empty() || text.back() == '\r' || text.back() == '\n') text += " ";
      Size measured{};
      if (XamlView::MeasureText(text, options, &measured))
        height = measured.height + padding.Top + padding.Bottom;
    });
    return height;
  };
  editor.apply = [box, &editor] {
    Guard("EditorStyle", [&] {
      box.FontSize(editor.font_size);
      box.IsReadOnly(!editor.editable);
      box.IsTabStop(editor.editable || editor.selectable);
      box.IsHitTestVisible(editor.editable || editor.selectable);
      box.PlaceholderText(ToHString(editor.composing ? "" : editor.placeholder.value_or("")));
      box.PlaceholderForeground(Brush(editor.placeholder_color));
      box.SelectionHighlightColor(Brush(editor.selection_color));
      X::Automation::AutomationProperties::SetAutomationId(
          box, ToHString(editor.accessibility_identifier.value_or("")));
      if (auto hint = FindDescendantByName(box, L"PlaceholderTextContentPresenter").try_as<C::TextBlock>()) {
        hint.TextWrapping(editor.placeholder_wrapped ? X::TextWrapping::Wrap : X::TextWrapping::NoWrap);
        hint.TextTrimming(X::TextTrimming::CharacterEllipsis);
      }
    });
  };
  Guard("EditorEvents", [&] {
    s.editor_loaded = box.Loaded(winrt::auto_revoke, [&editor](auto&&, auto&&) { editor.Refresh(); });
    s.composition_start = box.TextCompositionStarted(winrt::auto_revoke, [&editor](auto&& sender, auto&&) {
      editor.composing = true;
      sender.PlaceholderText(L"");
    });
    s.composition_end = box.TextCompositionEnded(winrt::auto_revoke, [&editor](auto&& sender, auto&&) {
      editor.composing = false;
      sender.PlaceholderText(ToHString(editor.placeholder.value_or("")));
    });
    s.editor_paste = box.Paste(winrt::auto_revoke, [&editor](auto&&, auto&& args) {
      if (editor.InterceptPaste()) args.Handled(true);
    });
    s.editor_key = box.PreviewKeyDown(winrt::auto_revoke, [&editor](auto&&, auto&& args) {
      if (args.Key() == winrt::Windows::System::VirtualKey::Enter &&
          !(GetKeyState(VK_MENU) & 0x8000) &&
          editor.Submit(GetKeyState(VK_CONTROL) & 0x8000, GetKeyState(VK_SHIFT) & 0x8000))
        args.Handled(true);
    });
  });
  editor.detach = [&s] {
    s.editor_loaded.revoke();
    s.composition_start.revoke();
    s.composition_end.revoke();
    s.editor_paste.revoke();
    s.editor_key.revoke();
  };
  editor.apply();
}

bool XamlView::IsComposing() const {
  return false;
}

void XamlView::SetImage(const std::shared_ptr<Image>& image) {
  auto& s = *state_;
  if (!s.image) return;
  if (!image && !s.has_image_source) return;
  if (image && s.has_image_source && s.current_image.lock() == image) return;
  Guard("SetImage", [&] {
    auto clear_source = [&](bool mark_dirty) {
      s.image.Source(nullptr);
      s.current_image.reset();
      s.has_image_source = false;
      if (s.perf_has_image_bitmap) {
        s.perf_has_image_bitmap = false;
        winui3_perf::AddWriteableBitmap(-1);
      }
      if (mark_dirty) s.MarkVisualDirty(/*affects_measure=*/true);
    };
    const bool perf_on = winui3_perf::Enabled();
    const int64_t t0 = perf_on ? winui3_perf::NowTicks() : 0;
    auto commit_source = [&](M::Imaging::WriteableBitmap const& bmp, int64_t pixels) {
      s.image.Source(bmp);
      s.current_image = image;
      s.has_image_source = true;
      if (!s.perf_has_image_bitmap) {
        s.perf_has_image_bitmap = true;
        winui3_perf::AddWriteableBitmap(1);
      }
      if (perf_on) winui3_perf::RecordSince(t0, "setImage", pixels);
      s.MarkVisualDirty(/*affects_measure=*/true);
    };

    if (!image) {
      clear_source(/*mark_dirty=*/true);
      return;
    }
    if (auto cached = LookupCachedImageBitmap(image)) {
      commit_source(cached, 0);
      return;
    }
    auto* bitmap = static_cast<Gdiplus::Bitmap*>(image->GetNativeObject());
    if (!bitmap || bitmap->GetWidth() == 0 || bitmap->GetHeight() == 0) {
      clear_source(/*mark_dirty=*/false);
      return;
    }
    const UINT width = bitmap->GetWidth();
    const UINT height = bitmap->GetHeight();
    Gdiplus::Rect rect(0, 0, static_cast<INT>(width), static_cast<INT>(height));
    Gdiplus::BitmapData data{};
    if (bitmap->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) !=
        Gdiplus::Ok) {
      clear_source(/*mark_dirty=*/false);
      return;
    }
    // WriteableBitmap is premultiplied BGRA, which is what PARGB is in memory.
    M::Imaging::WriteableBitmap target(static_cast<int32_t>(width), static_cast<int32_t>(height));
    auto buffer = target.PixelBuffer();
    uint8_t* destination = buffer.data();
    const auto* source = static_cast<const uint8_t*>(data.Scan0);
    for (UINT row = 0; row < height; ++row) {
      std::memcpy(destination + static_cast<size_t>(row) * width * 4,
                  source + static_cast<ptrdiff_t>(row) * data.Stride,
                  static_cast<size_t>(width) * 4);
    }
    bitmap->UnlockBits(&data);
    target.Invalidate();
    StoreCachedImageBitmap(image, target, width, height);
    commit_source(target, static_cast<int64_t>(width) * height);
  });
  s.impl->InvalidateIntrinsicSize();
}

namespace {

HWND FindOwningWinUI3Hwnd(const XamlView::State& s,
                          X::UIElement& out_target_root,
                          double& out_scale) {
  out_target_root = nullptr;
  out_scale = 1.0;
  if (s.window) {
    if (!IsWindow(s.window)) {
      return nullptr;
    }
    if (s.root_grid) {
      out_target_root = s.root_grid;
    } else if (s.canvas) {
      out_target_root = s.canvas;
    }
    if (s.canvas) {
      if (auto xr = s.canvas.XamlRoot()) {
        const double rs = xr.RasterizationScale();
        out_scale = rs > 0.0 ? rs : ScaleFor(s.window);
        if (auto content = xr.Content()) {
          out_target_root = content;
        }
        return s.window;
      }
    }
    out_scale = ScaleFor(s.window);
    return s.window;
  }
  if (!s.element || !s.element.IsLoaded()) {
    return nullptr;
  }
  auto xr = s.element.XamlRoot();
  if (!xr) {
    return nullptr;
  }
  out_target_root = xr.Content();
  const double rs = xr.RasterizationScale();
  out_scale = rs > 0.0 ? rs : 1.0;

  for (XamlView::State* root : g_root_views) {
    if (!root || !root->window || !IsWindow(root->window)) {
      continue;
    }
    if ((root->canvas && root->canvas.XamlRoot() == xr) ||
        (root->root_grid && root->root_grid.XamlRoot() == xr)) {
      if (!out_target_root) {
        out_target_root = root->root_grid ? X::UIElement(root->root_grid)
                                          : X::UIElement(root->canvas);
      }
      if (out_scale <= 0.0) {
        out_scale = ScaleFor(root->window);
      }
      return root->window;
    }
  }
  if (s.impl && s.impl->owner) {
    if (auto win = s.impl->owner->GetWindow()) {
      HWND hwnd = static_cast<HWND>(win->GetNativeObject());
      if (hwnd && IsWindow(hwnd)) {
        if (out_scale <= 0.0) {
          out_scale = ScaleFor(hwnd);
        }
        return hwnd;
      }
    }
  }
  return nullptr;
}

}  // namespace

bool XamlView::IsMountedForCapture() const {
  if (!state_) {
    return false;
  }
  bool mounted = false;
  Guard("IsMountedForCapture", [&] {
    X::UIElement target_root{nullptr};
    double scale = 1.0;
    HWND hwnd = FindOwningWinUI3Hwnd(*state_, target_root, scale);
    mounted = (hwnd != nullptr && IsWindow(hwnd) && target_root != nullptr);
  });
  return mounted;
}

ViewCaptureStatus XamlView::ResolveCaptureInfo(const ViewCaptureOptions& options,
                                               bool was_mounted,
                                               WinUI3ViewCaptureInfo& out_info,
                                               std::string& out_error) const {
#if defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE_COMMON) || defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER)
  (void)options;
  (void)was_mounted;
  (void)out_info;
  out_error = "Screen capture module is excluded";
  return ViewCaptureStatus::Unsupported;
#else
  if (!state_) {
    out_error = was_mounted ? "Owning WinUI 3 window was destroyed"
                            : "WinUI 3 view is not mounted";
    return was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted;
  }
  auto& s = *state_;
  ViewCaptureStatus result_status = ViewCaptureStatus::Failed;
  Guard("ResolveCaptureInfo", [&] {
    X::UIElement target_root{nullptr};
    double scale = 1.0;
    HWND hwnd = FindOwningWinUI3Hwnd(s, target_root, scale);
    if (!hwnd || !IsWindow(hwnd) || !target_root) {
      out_error = was_mounted ? "Owning WinUI 3 window was destroyed before capture completed"
                              : "Target WinUI 3 view is not mounted in a window";
      result_status =
          was_mounted ? ViewCaptureStatus::WindowDestroyed : ViewCaptureStatus::NotMounted;
      return;
    }
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) {
      out_error = "Owning WinUI 3 window is hidden or minimized";
      result_status = ViewCaptureStatus::Hidden;
      return;
    }
    if (!s.visible || (s.impl && !s.impl->visible)) {
      out_error = "Target WinUI 3 view is hidden";
      result_status = ViewCaptureStatus::Hidden;
      return;
    }
    if (!s.window && s.element) {
      X::DependencyObject cur = s.element;
      while (cur) {
        if (auto ui = cur.try_as<X::UIElement>()) {
          if (ui.Visibility() != X::Visibility::Visible) {
            out_error = "Target WinUI 3 view or an ancestor element is hidden";
            result_status = ViewCaptureStatus::Hidden;
            return;
          }
          if (Same(ui, target_root)) {
            break;
          }
        }
        cur = M::VisualTreeHelper::GetParent(cur);
      }
    }
    if (s.impl && s.impl->owner) {
      for (auto cur = s.impl->owner->GetParent(); cur; cur = cur->GetParent()) {
        if (!cur->IsVisible()) {
          out_error = "An ancestor view is hidden";
          result_status = ViewCaptureStatus::Hidden;
          return;
        }
      }
    }

    XamlView::FlushRoots();
    if (auto root_fe = target_root.try_as<X::FrameworkElement>()) {
      root_fe.UpdateLayout();
    }

    RECT client_rc{};
    GetClientRect(hwnd, &client_rc);
    const double client_w = static_cast<double>(client_rc.right - client_rc.left) / scale;
    const double client_h = static_cast<double>(client_rc.bottom - client_rc.top) / scale;

    double elem_w = 0.0;
    double elem_h = 0.0;
    if (s.window) {
      elem_w = client_w;
      elem_h = client_h;
    } else if (s.element) {
      elem_w = s.element.ActualWidth();
      elem_h = s.element.ActualHeight();
      if (elem_w <= 0.0 && elem_h <= 0.0 && s.has_frame) {
        elem_w = s.frame.width;
        elem_h = s.frame.height;
      }
    }

    Rectangle local_region{0.0, 0.0, 0.0, 0.0};
    const ViewCaptureStatus region_status = detail::ResolveViewLocalRegion(
        Size{elem_w, elem_h}, options, local_region, out_error);
    if (region_status != ViewCaptureStatus::Succeeded) {
      result_status = region_status;
      return;
    }

    Rectangle effective = local_region;
    Point origin_in_root{0.0, 0.0};
    Point center_in_root{elem_w * 0.5, elem_h * 0.5};
    if (!s.window && s.element && !Same(s.element, target_root)) {
      auto transform = s.element.TransformToVisual(target_root);
      const winrt::Windows::Foundation::Rect lr{
          static_cast<float>(local_region.x), static_cast<float>(local_region.y),
          static_cast<float>(local_region.width), static_cast<float>(local_region.height)};
      const auto tb = transform.TransformBounds(lr);
      effective = Rectangle{tb.X, tb.Y, tb.Width, tb.Height};
      const auto orig = transform.TransformPoint(winrt::Windows::Foundation::Point{0.0f, 0.0f});
      origin_in_root = Point{orig.X, orig.Y};
      const auto ctr = transform.TransformPoint(winrt::Windows::Foundation::Point{
          static_cast<float>(elem_w * 0.5), static_cast<float>(elem_h * 0.5)});
      center_in_root = Point{ctr.X, ctr.Y};
    }

    if (options.clip_to_ancestors) {
      if (!s.window && s.element) {
        X::DependencyObject anc = M::VisualTreeHelper::GetParent(s.element);
        while (anc) {
          if (auto anc_ui = anc.try_as<X::UIElement>()) {
            const bool is_root_el = Same(anc_ui, target_root);
            const bool has_clip = anc_ui.Clip() != nullptr;
            const bool is_scroll = (anc_ui.try_as<C::ScrollViewer>() != nullptr) ||
                                   (anc_ui.try_as<C::ScrollContentPresenter>() != nullptr);
            if (is_root_el || has_clip || is_scroll) {
              Rectangle anc_rect{0.0, 0.0, 0.0, 0.0};
              bool valid_anc = false;
              if (auto clip_geo = anc_ui.Clip().try_as<M::RectangleGeometry>()) {
                const auto cr = clip_geo.Rect();
                if (is_root_el) {
                  anc_rect = Rectangle{cr.X, cr.Y, cr.Width, cr.Height};
                } else {
                  const auto tb = anc_ui.TransformToVisual(target_root).TransformBounds(cr);
                  anc_rect = Rectangle{tb.X, tb.Y, tb.Width, tb.Height};
                }
                valid_anc = true;
              } else if (auto anc_fe = anc_ui.try_as<X::FrameworkElement>()) {
                const winrt::Windows::Foundation::Rect ar{
                    0.0f, 0.0f, static_cast<float>(anc_fe.ActualWidth()),
                    static_cast<float>(anc_fe.ActualHeight())};
                if (is_root_el) {
                  anc_rect = Rectangle{0.0, 0.0, ar.Width, ar.Height};
                } else {
                  const auto tb = anc_ui.TransformToVisual(target_root).TransformBounds(ar);
                  anc_rect = Rectangle{tb.X, tb.Y, tb.Width, tb.Height};
                }
                valid_anc = true;
              }
              if (valid_anc && !detail::IntersectLogicalRect(effective, anc_rect, effective)) {
                out_error = "Target WinUI 3 view is completely clipped by an ancestor or ScrollViewer";
                result_status = ViewCaptureStatus::EmptyRegion;
                return;
              }
            }
            if (is_root_el) {
              break;
            }
          }
          anc = M::VisualTreeHelper::GetParent(anc);
        }
      }
      const Rectangle client_rect{0.0, 0.0, client_w, client_h};
      if (!detail::IntersectLogicalRect(effective, client_rect, effective)) {
        out_error = "Target WinUI 3 view lies outside the owning window client area";
        result_status = ViewCaptureStatus::EmptyRegion;
        return;
      }
    }

    out_info.owning_hwnd = hwnd;
    out_info.local_region = local_region;
    out_info.effective_content_rect = effective;
    out_info.element_origin_in_root = origin_in_root;
    out_info.element_center_in_root = center_in_root;
    out_info.scale_factor = scale;
    out_info.element_width = elem_w;
    out_info.element_height = elem_h;
    out_info.opacity = s.opacity;
    out_info.scale_x = s.scale_x;
    out_info.scale_y = s.scale_y;
    out_info.rotation_degrees = s.rotation_degrees;
    out_info.has_transform =
        (s.scale_x != 1.0 || s.scale_y != 1.0 || s.rotation_degrees != 0.0);
    result_status = ViewCaptureStatus::Succeeded;
  });
  return result_status;
#endif
}

void XamlView::CaptureDirectSnapshot(
    const ViewCaptureOptions& options,
    bool was_mounted,
    std::shared_ptr<std::atomic<bool>> cancel,
    std::function<void(std::function<void()>)> set_cancel_hook,
    std::function<void(ViewCaptureResult)> finish) {
  auto fail = [&](ViewCaptureStatus status, const std::string& message) {
    ViewCaptureResult r;
    r.status = status;
    r.method = ViewCaptureMethod::DirectSnapshot;
    r.view_backend = ViewBackend::WinUI3;
    r.error_message = message;
    finish(std::move(r));
  };

#if defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURE_COMMON) || defined(NATIVEAPI_EXCLUDE_SCREEN_CAPTURER)
  (void)options;
  (void)was_mounted;
  (void)cancel;
  (void)set_cancel_hook;
  fail(ViewCaptureStatus::Unsupported, "Screen capture module is excluded");
  return;
#else
  if (cancel->load()) {
    fail(ViewCaptureStatus::Cancelled, "View capture was cancelled");
    return;
  }

  WinUI3ViewCaptureInfo info;
  std::string error;
  const ViewCaptureStatus status = ResolveCaptureInfo(options, was_mounted, info, error);
  if (status != ViewCaptureStatus::Succeeded) {
    fail(status, error);
    return;
  }

  auto& s = *state_;
  X::UIElement render_target = s.window ? X::UIElement(s.canvas) : X::UIElement(s.element);
  if (!render_target) {
    fail(ViewCaptureStatus::NotMounted, "WinUI 3 render element is unavailable");
    return;
  }

  HWND hwnd = static_cast<HWND>(info.owning_hwnd);
  RECT client_rc{};
  GetClientRect(hwnd, &client_rc);
  const int client_px_w = options.clip_to_ancestors ? (client_rc.right - client_rc.left) : 0;
  const int client_px_h = options.clip_to_ancestors ? (client_rc.bottom - client_rc.top) : 0;
  Rectangle out_pixel_rect{0.0, 0.0, 0.0, 0.0};
  if (!detail::LogicalRectToPixelRect(info.effective_content_rect, info.scale_factor,
                                      client_px_w, client_px_h, out_pixel_rect)) {
    fail(ViewCaptureStatus::EmptyRegion, "Target WinUI 3 view rounded to an empty pixel region");
    return;
  }

  struct AsyncHolder {
    std::mutex mutex;
    winrt::Windows::Foundation::IAsyncInfo active{nullptr};
  };
  auto holder = std::make_shared<AsyncHolder>();
  set_cancel_hook([holder, cancel]() {
    cancel->store(true);
    std::lock_guard<std::mutex> lock(holder->mutex);
    if (holder->active) {
      try {
        holder->active.Cancel();
      } catch (...) {
      }
    }
  });

  try {
    M::Imaging::RenderTargetBitmap rtb;
    // XAML already applies XamlRoot.RasterizationScale to the render target.
    // Passing physical pixels as a logical size scales twice on high-DPI displays.
    auto render_op = rtb.RenderAsync(render_target);
    {
      std::lock_guard<std::mutex> lock(holder->mutex);
      holder->active = render_op;
    }

    render_op.Completed([rtb, info, options, out_pixel_rect, hwnd, cancel, holder,
                         finish = std::move(finish)](
                            auto const& op,
                            winrt::Windows::Foundation::AsyncStatus async_status) mutable {
      auto fail_async = [&](ViewCaptureStatus st, const std::string& msg) {
        ViewCaptureResult r;
        r.status = st;
        r.method = ViewCaptureMethod::DirectSnapshot;
        r.view_backend = ViewBackend::WinUI3;
        r.error_message = msg;
        finish(std::move(r));
      };
      if (cancel->load() || async_status == winrt::Windows::Foundation::AsyncStatus::Canceled) {
        fail_async(ViewCaptureStatus::Cancelled, "WinUI 3 RenderTargetBitmap was cancelled");
        return;
      }
      if (!IsWindow(hwnd)) {
        fail_async(ViewCaptureStatus::WindowDestroyed,
                   "Owning WinUI 3 window was destroyed during RenderTargetBitmap");
        return;
      }
      if (async_status != winrt::Windows::Foundation::AsyncStatus::Completed) {
        try {
          op.GetResults();
        } catch (const winrt::hresult_error& e) {
          fail_async(ViewCaptureStatus::Failed, winrt::to_string(e.message()));
          return;
        } catch (...) {
        }
        fail_async(ViewCaptureStatus::Failed, "WinUI 3 RenderTargetBitmap::RenderAsync failed");
        return;
      }
      const int32_t rtb_w = rtb.PixelWidth();
      const int32_t rtb_h = rtb.PixelHeight();
      if (rtb_w <= 0 || rtb_h <= 0) {
        fail_async(ViewCaptureStatus::EmptyRegion, "RenderTargetBitmap produced empty dimensions");
        return;
      }
      try {
        auto pixels_op = rtb.GetPixelsAsync();
        {
          std::lock_guard<std::mutex> lock(holder->mutex);
          holder->active = pixels_op;
        }
        pixels_op.Completed([rtb, rtb_w, rtb_h, info, options, out_pixel_rect, hwnd, cancel, holder,
                             finish = std::move(finish)](
                                auto const& px_op,
                                winrt::Windows::Foundation::AsyncStatus px_status) mutable {
          {
            std::lock_guard<std::mutex> lock(holder->mutex);
            holder->active = nullptr;
          }
          auto fail_px = [&](ViewCaptureStatus st, const std::string& msg) {
            ViewCaptureResult r;
            r.status = st;
            r.method = ViewCaptureMethod::DirectSnapshot;
            r.view_backend = ViewBackend::WinUI3;
            r.error_message = msg;
            finish(std::move(r));
          };
          if (cancel->load() ||
              px_status == winrt::Windows::Foundation::AsyncStatus::Canceled) {
            fail_px(ViewCaptureStatus::Cancelled, "WinUI 3 pixel readback was cancelled");
            return;
          }
          if (!IsWindow(hwnd)) {
            fail_px(ViewCaptureStatus::WindowDestroyed,
                    "Owning WinUI 3 window was destroyed during pixel readback");
            return;
          }
          if (px_status != winrt::Windows::Foundation::AsyncStatus::Completed) {
            fail_px(ViewCaptureStatus::Failed, "RenderTargetBitmap::GetPixelsAsync failed");
            return;
          }
          try {
            auto buffer = px_op.GetResults();
            // The bitmap must stay alive through GetPixelsAsync, even on cancellation.
            (void)rtb;
            const uint8_t* raw = buffer ? buffer.data() : nullptr;
            size_t expected_bytes = 0;
            std::string error;
            if (!detail::ValidateSnapshotPixelBuffer(rtb_w, rtb_h, raw,
                                                     buffer ? buffer.Length() : 0,
                                                     expected_bytes, error)) {
              fail_px(ViewCaptureStatus::Failed, error);
              return;
            }
            const double actual_scale = detail::ResolveEffectiveSnapshotScale(
                rtb_w, rtb_h, info.element_width, info.element_height, info.scale_factor);

            int final_w = 0;
            int final_h = 0;
            std::vector<uint8_t> final_bgra;
            Rectangle reported_pixel_rect = out_pixel_rect;

            if (!info.has_transform) {
              // Crop RenderTargetBitmap directly to the effective visible local sub-region.
              Rectangle local_crop{
                  info.effective_content_rect.x - info.element_origin_in_root.x,
                  info.effective_content_rect.y - info.element_origin_in_root.y,
                  info.effective_content_rect.width,
                  info.effective_content_rect.height,
              };
              Rectangle local_px{0.0, 0.0, 0.0, 0.0};
              if (!detail::LogicalRectToPixelRect(local_crop, actual_scale, rtb_w, rtb_h,
                                                  local_px)) {
                fail_px(ViewCaptureStatus::EmptyRegion,
                        "Cropped WinUI 3 view bounds resolved to an empty pixel region");
                return;
              }
              const int cx = static_cast<int>(local_px.x);
              const int cy = static_cast<int>(local_px.y);
              final_w = static_cast<int>(local_px.width);
              final_h = static_cast<int>(local_px.height);
              final_bgra.resize(static_cast<size_t>(final_w) * static_cast<size_t>(final_h) * 4);
              const size_t row_bytes = static_cast<size_t>(final_w) * 4;
              for (int y = 0; y < final_h; ++y) {
                std::memcpy(
                    final_bgra.data() + static_cast<size_t>(y) * row_bytes,
                    raw + (static_cast<size_t>(y + cy) * static_cast<size_t>(rtb_w) +
                           static_cast<size_t>(cx)) *
                              4,
                    row_bytes);
              }
              reported_pixel_rect = Rectangle{
                  out_pixel_rect.x, out_pixel_rect.y,
                  static_cast<double>(final_w), static_cast<double>(final_h)};
            } else {
              // Apply the element's own CompositeTransform (scale + rotation around center)
              // onto a transparent PARGB surface sized to the clipped pixel bounds.
              if (!EnsureGdiPlusStarted()) {
                fail_px(ViewCaptureStatus::Failed, "GDI+ unavailable for transformed WinUI 3 snapshot");
                return;
              }
              std::vector<uint8_t> src_copy(raw, raw + expected_bytes);
              final_w = static_cast<int>(out_pixel_rect.width);
              final_h = static_cast<int>(out_pixel_rect.height);
              Gdiplus::Bitmap src_bmp(rtb_w, rtb_h, rtb_w * 4, PixelFormat32bppPARGB,
                                      src_copy.data());
              Gdiplus::Bitmap dst_bmp(final_w, final_h, PixelFormat32bppPARGB);
              {
                Gdiplus::Graphics g(&dst_bmp);
                g.Clear(Gdiplus::Color(0, 0, 0, 0));
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                // Element center in content pixel coordinates (exact even when clipped):
                const float orig_cx = static_cast<float>(
                    info.element_center_in_root.x * actual_scale - out_pixel_rect.x);
                const float orig_cy = static_cast<float>(
                    info.element_center_in_root.y * actual_scale - out_pixel_rect.y);
                g.TranslateTransform(orig_cx, orig_cy);
                g.RotateTransform(static_cast<Gdiplus::REAL>(info.rotation_degrees));
                g.ScaleTransform(static_cast<Gdiplus::REAL>(info.scale_x),
                                 static_cast<Gdiplus::REAL>(info.scale_y));
                g.TranslateTransform(-static_cast<float>(rtb_w) * 0.5f,
                                     -static_cast<float>(rtb_h) * 0.5f);
                g.DrawImage(&src_bmp, 0, 0, rtb_w, rtb_h);
              }
              Gdiplus::Rect lock_rc(0, 0, final_w, final_h);
              Gdiplus::BitmapData bd{};
              if (dst_bmp.LockBits(&lock_rc, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB,
                                   &bd) != Gdiplus::Ok) {
                fail_px(ViewCaptureStatus::Failed, "Failed to read transformed WinUI 3 bitmap");
                return;
              }
              final_bgra.resize(static_cast<size_t>(final_w) * static_cast<size_t>(final_h) * 4);
              const size_t row_bytes = static_cast<size_t>(final_w) * 4;
              const auto* scan = static_cast<const uint8_t*>(bd.Scan0);
              for (int y = 0; y < final_h; ++y) {
                std::memcpy(final_bgra.data() + static_cast<size_t>(y) * row_bytes,
                            scan + static_cast<ptrdiff_t>(y) * bd.Stride, row_bytes);
              }
              dst_bmp.UnlockBits(&bd);
            }

            const size_t pixel_count =
                static_cast<size_t>(final_w) * static_cast<size_t>(final_h);
            if (info.opacity < 1.0) {
              detail::ScalePremultipliedBgraAlpha(final_bgra.data(), pixel_count, info.opacity);
            }
            detail::UnpremultiplyBgraToStraight(final_bgra.data(), pixel_count);

            auto image = detail::CreateImageFromBgraPixels(final_bgra.data(), final_w, final_h,
                                                           final_w * 4, "PNG");
            if (!image) {
              fail_px(ViewCaptureStatus::Failed, "Failed to create Image from WinUI 3 pixels");
              return;
            }
            ViewCaptureResult result;
            result.status = ViewCaptureStatus::Succeeded;
            result.method = ViewCaptureMethod::DirectSnapshot;
            result.view_backend = ViewBackend::WinUI3;
            result.image = std::move(image);
            result.pixel_size =
                Size{static_cast<double>(final_w), static_cast<double>(final_h)};
            result.scale_factor = actual_scale;
            result.pixel_format = ViewCapturePixelFormat::Bgra8Straight;
            result.color_space = ViewCaptureColorSpace::Srgb;
            result.occlusion_behavior = ViewCaptureOcclusionBehavior::Excluded;
            result.logical_bounds = info.effective_content_rect;
            result.pixel_bounds = reported_pixel_rect;
            result.preserves_transparency = true;
            finish(std::move(result));
          } catch (const winrt::hresult_error& e) {
            fail_px(ViewCaptureStatus::Failed, winrt::to_string(e.message()));
          } catch (...) {
            fail_px(ViewCaptureStatus::Failed, "Unexpected error reading WinUI 3 pixels");
          }
        });
      } catch (const winrt::hresult_error& e) {
        fail_async(ViewCaptureStatus::Failed, winrt::to_string(e.message()));
      } catch (...) {
        fail_async(ViewCaptureStatus::Failed, "Unexpected error initiating WinUI 3 pixel readback");
      }
    });
  } catch (const winrt::hresult_error& e) {
    fail(ViewCaptureStatus::Failed, winrt::to_string(e.message()));
  } catch (...) {
    fail(ViewCaptureStatus::Failed, "Unexpected error starting WinUI 3 RenderTargetBitmap");
  }
#endif
}

namespace {

void MarkTransparentWinUI3RootsDirty() {
  for (XamlView::State* s : g_root_views) {
    if (s && s->using_transparent_backdrop) {
      s->layout_dirty = true;
    }
  }
}

}  // namespace

namespace detail {

void MarkWinUI3RootDirty(ViewInternal::Impl* impl) {
  ViewInternal::Impl* root_impl = nullptr;
  if (impl) {
    View* root_view = impl->Root();
    root_impl = root_view ? &ViewInternal::Of(*root_view) : impl;
  }
  bool matched = false;
  for (XamlView::State* s : g_root_views) {
    if (s && root_impl && s->impl == root_impl) {
      s->layout_dirty = true;
      matched = true;
    }
  }
  if (!matched) {
    for (XamlView::State* s : g_root_views) {
      if (s) {
        s->layout_dirty = true;
      }
    }
  }
}

bool TryGetWinUI3RootCanvas(HWND window,
                            winrt::Microsoft::UI::Xaml::Controls::Canvas& out_canvas,
                            double& out_scale) {
  if (!window || !IsWindow(window) || !IsWindowVisible(window)) return false;
  for (XamlView::State* s : g_root_views) {
    if (s && s->window == window && s->canvas && s->canvas.IsLoaded()) {
      auto xr = s->canvas.XamlRoot();
      if (!xr) continue;
      const double scale = xr.RasterizationScale();
      out_canvas = s->canvas;
      out_scale = scale > 0.0 ? scale : 1.0;
      return true;
    }
  }
  return false;
}

}  // namespace detail

}  // namespace nativeapi
