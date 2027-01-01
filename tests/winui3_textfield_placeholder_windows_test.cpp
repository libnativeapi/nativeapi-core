// WinUI 3 backend regression test for TextField (TextBox and PasswordBox)
// placeholder foreground contrast across dark/light themes, plain/bordered
// styles, enabled/disabled/read-only states, dynamic theme switches, and
// non-regression of filled fields and TextView custom placeholder color.

#include <windows.h>
#undef GetCurrentTime

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>

#include "../src/application.h"
#include "../src/platform/windows/winui3_runtime_windows.h"
#include "../src/platform/windows/winui3_textfield_theme_helper.h"
#include "../src/view.h"
#include "../src/window.h"

using nativeapi::Application;
using nativeapi::Brightness;
using nativeapi::Color;
using nativeapi::TextField;
using nativeapi::TextView;
using nativeapi::View;
using nativeapi::ViewBackend;
using nativeapi::Window;
namespace theme = nativeapi::winui3_textfield_theme;

namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
namespace M = X::Media;

namespace {

void Pump(unsigned milliseconds) {
  const auto end = GetTickCount64() + milliseconds;
  do {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    Sleep(5);
  } while (GetTickCount64() < end);
}

bool IsHighContrastActive() {
  HIGHCONTRASTW hc{};
  hc.cbSize = sizeof(hc);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) != FALSE &&
         (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

winrt::Windows::Foundation::IInspectable BorrowElement(const View& view) {
  winrt::Windows::Foundation::IInspectable out{nullptr};
  if (void* raw = view.GetNativeObject()) {
    winrt::copy_from_abi(out, raw);
  }
  return out;
}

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

std::optional<Color> ExtractSolidBrushColor(M::Brush const& brush) {
  auto solid = brush ? brush.try_as<M::SolidColorBrush>() : M::SolidColorBrush{nullptr};
  if (!solid) return std::nullopt;
  const auto c = solid.Color();
  const double clamped = (std::clamp)(solid.Opacity(), 0.0, 1.0);
  const long alpha = std::lround(static_cast<double>(c.A) * clamped);
  return Color::FromRGBA(c.R, c.G, c.B,
                         static_cast<unsigned char>((std::clamp)(alpha, 0L, 255L)));
}

std::optional<Color> ReadThemeDictBrush(C::Control const& control,
                                        const wchar_t* theme_key,
                                        const wchar_t* resource_key) {
  if (!control) return std::nullopt;
  auto res = control.Resources();
  if (!res) return std::nullopt;
  auto themes = res.ThemeDictionaries();
  if (!themes) return std::nullopt;
  auto theme_obj = themes.TryLookup(winrt::box_value(winrt::hstring(theme_key)));
  auto theme_dict = theme_obj ? theme_obj.try_as<X::ResourceDictionary>()
                              : X::ResourceDictionary{nullptr};
  if (!theme_dict) return std::nullopt;
  auto entry = theme_dict.TryLookup(winrt::box_value(winrt::hstring(resource_key)));
  auto brush = entry ? entry.try_as<M::Brush>() : M::Brush{nullptr};
  return ExtractSolidBrushColor(brush);
}

std::optional<Color> ReadPresenterForeground(C::Control const& control) {
  if (!control) return std::nullopt;
  control.ApplyTemplate();
  auto presenter = FindDescendantByName(control, L"PlaceholderTextContentPresenter");
  if (!presenter) return std::nullopt;
  if (auto tb = presenter.try_as<C::TextBlock>()) {
    return ExtractSolidBrushColor(tb.Foreground());
  }
  if (auto cp = presenter.try_as<C::ContentPresenter>()) {
    return ExtractSolidBrushColor(cp.Foreground());
  }
  return std::nullopt;
}

bool ExtractTextFieldControls(const TextField& field,
                              C::TextBox& out_text_box,
                              C::PasswordBox& out_password_box) {
  auto grid = BorrowElement(field).try_as<C::Grid>();
  if (!grid || grid.Children().Size() < 2) return false;
  out_text_box = grid.Children().GetAt(0).try_as<C::TextBox>();
  out_password_box = grid.Children().GetAt(1).try_as<C::PasswordBox>();
  return out_text_box != nullptr && out_password_box != nullptr;
}

bool HasThemeDictKey(C::Control const& control, const wchar_t* theme_key) {
  if (!control) return false;
  auto res = control.Resources();
  if (!res) return false;
  auto themes = res.ThemeDictionaries();
  if (!themes) return false;
  return themes.HasKey(winrt::box_value(winrt::hstring(theme_key)));
}

bool IsDarkVisiblePlaceholder(const std::optional<Color>& color, bool disabled) {
  if (!color.has_value()) return false;
  const Color dark_plain = Color::FromRGBA(0, 0, 0, 255);
  const Color dark_fill = Color::FromRGBA(0x1F, 0x1F, 0x1F, 255);
  const double min_contrast = disabled ? 2.5 : 4.5;
  const int max_plain_luma = disabled ? 130 : 165;
  return theme::ColorLuma(*color) >= 160 &&
         theme::ColorLuma(theme::CompositeOver(*color, dark_plain)) <= max_plain_luma &&
         theme::ContrastRatioOver(*color, dark_plain) >= min_contrast &&
         theme::ContrastRatioOver(*color, dark_fill) >= min_contrast;
}

bool MatchesDarkStockPlaceholderPeaks(const std::optional<Color>& color) {
  if (!color.has_value()) return false;
  const Color dark_plain = Color::FromRGBA(0, 0, 0, 255);
  const Color dark_fill = Color::FromRGBA(0x1F, 0x1F, 0x1F, 255);
  return theme::ColorLuma(theme::CompositeOver(*color, dark_plain)) == 140 &&
         theme::ColorLuma(theme::CompositeOver(*color, dark_fill)) == 149;
}

bool IsLightVisiblePlaceholder(const std::optional<Color>& color, bool disabled) {
  if (!color.has_value()) return false;
  const Color light_bg = Color::FromRGBA(255, 255, 255, 255);
  const double min_contrast = disabled ? 2.2 : 4.5;
  return theme::ColorLuma(*color) <= 128 &&
         theme::ContrastRatioOver(*color, light_bg) >= min_contrast;
}

int RunWinUI3Checks() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    std::cout << (ok ? "PASS " : "FAIL ") << what << std::endl;
    if (!ok) ++failures;
  };

  Application::GetInstance();
  if (IsHighContrastActive()) {
    std::cout << "SKIP High Contrast mode is active" << std::endl;
    return 77;
  }
  if (!View::IsBackendSupported(ViewBackend::WinUI3)) {
    std::cout << "SKIP WinUI3 backend not compiled in" << std::endl;
    return 77;
  }
  View::SetDefaultBackend(ViewBackend::WinUI3);

  auto probe = std::make_shared<View>();
  if (probe->GetBackend() != ViewBackend::WinUI3) {
    std::cout << "SKIP WinUI3 runtime unavailable in this session" << std::endl;
    return 77;
  }
  probe.reset();

  // 1. Dark window: bordered empty, plain empty, disabled empty, secure empty,
  //    disabled secure empty, filled non-regression, custom foreground non-regression.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("WinUI3 dark placeholder regression");
    window->SetBounds(nativeapi::Rectangle{80, 80, 420, 480});
    window->SetBrightness(Brightness::Dark);
    auto root = window->GetContentView();
    check(root != nullptr && root->GetBackend() == ViewBackend::WinUI3,
          "dark window creates WinUI3 root view");
    if (!root) {
      window->Close();
      return 1;
    }
    root->SetBackgroundColor(Color::FromRGBA(0, 0, 0, 255));

    // Create fields while detached (matching CrossSwiftUI construction order).
    auto bordered_empty = std::make_shared<TextField>("");
    bordered_empty->SetPlaceholder("Enter title");
    bordered_empty->SetFrame(nativeapi::Rectangle{16, 16, 180, 32});

    auto plain_empty = std::make_shared<TextField>("");
    plain_empty->SetBordered(false);
    plain_empty->SetPlaceholder("Filter...");
    plain_empty->SetFrame(nativeapi::Rectangle{16, 60, 180, 32});

    auto plain_disabled_empty = std::make_shared<TextField>("");
    plain_disabled_empty->SetBordered(false);
    plain_disabled_empty->SetPlaceholder("Disabled plain");
    plain_disabled_empty->SetEnabled(false);
    plain_disabled_empty->SetFrame(nativeapi::Rectangle{16, 104, 180, 32});

    auto secure_empty = std::make_shared<TextField>("");
    secure_empty->SetSecure(true);
    secure_empty->SetPlaceholder("Passcode");
    secure_empty->SetFrame(nativeapi::Rectangle{16, 148, 180, 32});

    auto secure_disabled_empty = std::make_shared<TextField>("");
    secure_disabled_empty->SetSecure(true);
    secure_disabled_empty->SetBordered(false);
    secure_disabled_empty->SetPlaceholder("Locked passcode");
    secure_disabled_empty->SetEnabled(false);
    secure_disabled_empty->SetFrame(nativeapi::Rectangle{16, 192, 180, 32});

    auto filled = std::make_shared<TextField>("Studio Alpha");
    filled->SetPlaceholder("Workspace");
    filled->SetTextColor(Color::FromRGBA(220, 230, 240, 255));
    filled->SetFrame(nativeapi::Rectangle{16, 236, 180, 32});

    auto editor = std::make_shared<TextView>("");
    editor->SetPlaceholder("Custom editor hint");
    editor->SetPlaceholderColor(Color::FromRGBA(100, 180, 250, 255));
    editor->SetFrame(nativeapi::Rectangle{16, 280, 180, 64});

    root->AddSubview(bordered_empty);
    root->AddSubview(plain_empty);
    root->AddSubview(plain_disabled_empty);
    root->AddSubview(secure_empty);
    root->AddSubview(secure_disabled_empty);
    root->AddSubview(filled);
    root->AddSubview(editor);

    window->Show();
    Pump(250);

    C::TextBox tb{nullptr};
    C::PasswordBox pb{nullptr};

    check(ExtractTextFieldControls(*bordered_empty, tb, pb),
          "bordered empty TextField exposes TextBox + PasswordBox");
    if (tb) {
      const auto bordered_ph = ExtractSolidBrushColor(tb.PlaceholderForeground());
      const auto bordered_presenter = ReadPresenterForeground(tb);
      const auto bordered_dict =
          ReadThemeDictBrush(tb, L"Dark", L"TextControlPlaceholderForeground");
      const auto bordered_hover_dict =
          ReadThemeDictBrush(tb, L"Dark", L"TextControlPlaceholderForegroundPointerOver");
      check(IsDarkVisiblePlaceholder(bordered_ph, false),
            "dark bordered empty TextField has high-contrast light PlaceholderForeground");
      check(MatchesDarkStockPlaceholderPeaks(bordered_ph),
            "dark bordered empty TextField PlaceholderForeground composites to 140 plain / 149 on #1F1F1F");
      check(IsDarkVisiblePlaceholder(bordered_presenter, false) &&
                MatchesDarkStockPlaceholderPeaks(bordered_presenter),
            "dark bordered empty TextBox PlaceholderTextContentPresenter matches 140/149 peaks");
      check(IsDarkVisiblePlaceholder(bordered_dict, false) &&
                MatchesDarkStockPlaceholderPeaks(bordered_dict),
            "TextBox Dark ThemeDictionary defines 140/149 TextControlPlaceholderForeground");
      check(IsDarkVisiblePlaceholder(bordered_hover_dict, false) &&
                MatchesDarkStockPlaceholderPeaks(bordered_hover_dict),
            "TextBox Dark ThemeDictionary defines 140/149 TextControlPlaceholderForegroundPointerOver");
      check(IsDarkVisiblePlaceholder(
                ReadThemeDictBrush(tb, L"Dark", L"TextControlPlaceholderForegroundDisabled"), true),
            "TextBox Dark ThemeDictionary defines visible TextControlPlaceholderForegroundDisabled");
      check(!HasThemeDictKey(tb, L"Default") && !HasThemeDictKey(tb, L"HighContrast"),
            "TextBox ThemeDictionaries leaves Default and HighContrast untouched");
    }

    check(ExtractTextFieldControls(*plain_empty, tb, pb),
          "plain empty TextField exposes TextBox + PasswordBox");
    if (tb) {
      const auto plain_ph = ExtractSolidBrushColor(tb.PlaceholderForeground());
      const auto plain_presenter = ReadPresenterForeground(tb);
      check(IsDarkVisiblePlaceholder(plain_ph, false),
            "dark plain empty TextField has muted high-contrast PlaceholderForeground (not 197)");
      check(MatchesDarkStockPlaceholderPeaks(plain_ph),
            "dark plain empty TextField placeholder composites to exact 140 over #000000 and 149 over #1F1F1F");
      check(IsDarkVisiblePlaceholder(plain_presenter, false) &&
                MatchesDarkStockPlaceholderPeaks(plain_presenter),
            "dark plain empty TextBox PlaceholderTextContentPresenter matches 140/149 peaks");
    }

    check(ExtractTextFieldControls(*plain_disabled_empty, tb, pb),
          "disabled plain empty TextField exposes TextBox + PasswordBox");
    if (tb) {
      check(IsDarkVisiblePlaceholder(ExtractSolidBrushColor(tb.PlaceholderForeground()), true),
            "dark disabled plain empty TextField has visible disabled PlaceholderForeground");
      check(IsDarkVisiblePlaceholder(ReadPresenterForeground(tb), true),
            "dark disabled plain empty TextBox PlaceholderTextContentPresenter is visible");
    }

    check(ExtractTextFieldControls(*secure_empty, tb, pb),
          "secure empty TextField exposes TextBox + PasswordBox");
    if (pb) {
      const auto secure_presenter = ReadPresenterForeground(pb);
      const auto secure_dict =
          ReadThemeDictBrush(pb, L"Dark", L"TextControlPlaceholderForeground");
      const auto secure_hover_dict =
          ReadThemeDictBrush(pb, L"Dark", L"TextControlPlaceholderForegroundPointerOver");
      check(IsDarkVisiblePlaceholder(secure_presenter, false) &&
                MatchesDarkStockPlaceholderPeaks(secure_presenter),
            "dark secure empty PasswordBox PlaceholderTextContentPresenter matches 140/149 peaks");
      check(IsDarkVisiblePlaceholder(secure_dict, false) &&
                MatchesDarkStockPlaceholderPeaks(secure_dict),
            "PasswordBox Dark ThemeDictionary defines 140/149 TextControlPlaceholderForeground");
      check(IsDarkVisiblePlaceholder(secure_hover_dict, false) &&
                MatchesDarkStockPlaceholderPeaks(secure_hover_dict),
            "PasswordBox Dark ThemeDictionary defines 140/149 TextControlPlaceholderForegroundPointerOver");
      check(IsDarkVisiblePlaceholder(
                ReadThemeDictBrush(pb, L"Dark", L"TextControlPlaceholderForegroundDisabled"), true),
            "PasswordBox Dark ThemeDictionary defines visible TextControlPlaceholderForegroundDisabled");
      check(!HasThemeDictKey(pb, L"Default") && !HasThemeDictKey(pb, L"HighContrast"),
            "PasswordBox ThemeDictionaries leaves Default and HighContrast untouched");
    }

    // Dynamic SetSecure(true) toggle on a loaded dark TextField updates PasswordBox placeholder.
    bordered_empty->SetSecure(true);
    Pump(100);
    if (ExtractTextFieldControls(*bordered_empty, tb, pb) && pb) {
      const auto dynamic_secure_presenter = ReadPresenterForeground(pb);
      check(IsDarkVisiblePlaceholder(dynamic_secure_presenter, false) &&
                MatchesDarkStockPlaceholderPeaks(dynamic_secure_presenter),
            "dynamic SetSecure(true) in dark mode applies 140/149 dark PasswordBox placeholder");
    }
    bordered_empty->SetSecure(false);
    Pump(80);

    check(ExtractTextFieldControls(*secure_disabled_empty, tb, pb),
          "disabled secure empty TextField exposes TextBox + PasswordBox");
    if (pb) {
      check(IsDarkVisiblePlaceholder(ReadPresenterForeground(pb), true),
            "dark disabled secure empty PasswordBox PlaceholderTextContentPresenter is visible");
    }

    // Non-regression: filled text and custom foreground remain untouched.
    check(filled->GetText() == "Studio Alpha", "filled dark TextField preserves text");
    if (ExtractTextFieldControls(*filled, tb, pb) && tb) {
      auto fg = ExtractSolidBrushColor(tb.Foreground());
      check(fg.has_value() && fg->r == 220 && fg->g == 230 && fg->b == 240 && fg->a == 255,
            "filled dark TextField preserves explicit SetTextColor foreground");
    }

    // Non-regression: TextView custom placeholder color is preserved.
    if (auto ed_grid = BorrowElement(*editor).try_as<C::Grid>();
        ed_grid && ed_grid.Children().Size() >= 1) {
      if (auto ed_tb = ed_grid.Children().GetAt(0).try_as<C::TextBox>()) {
        auto ph = ExtractSolidBrushColor(ed_tb.PlaceholderForeground());
        check(ph.has_value() && ph->r == 100 && ph->g == 180 && ph->b == 250 && ph->a == 255,
              "TextView preserves explicit custom placeholder color in dark mode");
      }
    }

    // Dynamic Dark -> Light -> Dark switching via Window::SetBrightness + root background.
    window->SetBrightness(Brightness::Light);
    root->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
    Pump(180);

    if (ExtractTextFieldControls(*plain_empty, tb, pb) && tb) {
      check(IsLightVisiblePlaceholder(ExtractSolidBrushColor(tb.PlaceholderForeground()), false),
            "dynamic Dark->Light updates plain empty TextBox PlaceholderForeground to dark-on-light");
      check(IsLightVisiblePlaceholder(ReadPresenterForeground(tb), false),
            "dynamic Dark->Light updates plain empty TextBox PlaceholderTextContentPresenter");
    }
    if (ExtractTextFieldControls(*plain_disabled_empty, tb, pb) && tb) {
      check(IsLightVisiblePlaceholder(ExtractSolidBrushColor(tb.PlaceholderForeground()), true),
            "dynamic Dark->Light updates disabled empty TextBox PlaceholderForeground");
      check(IsLightVisiblePlaceholder(ReadPresenterForeground(tb), true),
            "dynamic Dark->Light updates disabled empty TextBox PlaceholderTextContentPresenter");
    }
    if (ExtractTextFieldControls(*secure_empty, tb, pb) && pb) {
      check(IsLightVisiblePlaceholder(ReadPresenterForeground(pb), false),
            "dynamic Dark->Light updates secure PasswordBox PlaceholderTextContentPresenter");
    }

    window->SetBrightness(Brightness::Dark);
    root->SetBackgroundColor(Color::FromRGBA(0, 0, 0, 255));
    Pump(180);

    if (ExtractTextFieldControls(*plain_empty, tb, pb) && tb) {
      const auto restored_plain = ExtractSolidBrushColor(tb.PlaceholderForeground());
      check(IsDarkVisiblePlaceholder(restored_plain, false) &&
                MatchesDarkStockPlaceholderPeaks(restored_plain),
            "dynamic Light->Dark restores plain empty TextBox PlaceholderForeground to 140/149");
    }
    if (ExtractTextFieldControls(*bordered_empty, tb, pb) && tb) {
      const auto restored_bordered = ExtractSolidBrushColor(tb.PlaceholderForeground());
      check(IsDarkVisiblePlaceholder(restored_bordered, false) &&
                MatchesDarkStockPlaceholderPeaks(restored_bordered),
            "dynamic Light->Dark restores bordered empty TextBox PlaceholderForeground to 140/149");
    }
    if (ExtractTextFieldControls(*secure_empty, tb, pb) && pb) {
      const auto restored_secure = ReadPresenterForeground(pb);
      check(IsDarkVisiblePlaceholder(restored_secure, false) &&
                MatchesDarkStockPlaceholderPeaks(restored_secure),
            "dynamic Light->Dark restores secure PasswordBox PlaceholderTextContentPresenter to 140/149");
    }
    if (ExtractTextFieldControls(*filled, tb, pb) && tb) {
      auto fg = ExtractSolidBrushColor(tb.Foreground());
      check(fg.has_value() && fg->r == 220 && fg->g == 230 && fg->b == 240 && fg->a == 255,
            "dynamic Dark->Light->Dark preserves explicit SetTextColor foreground");
    }

    window->Close();
    Pump(100);
  }

  return failures == 0 ? 0 : 1;
}

}  // namespace

int main() {
  int rc = RunWinUI3Checks();
  nativeapi::ShutdownWinUI3();
  return rc;
}
