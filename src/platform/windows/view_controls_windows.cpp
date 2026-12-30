// Label, Button, TextField and ImageView on Win32 common controls.

#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "view_internal_windows.h"
#include "window_message_dispatcher.h"

namespace nativeapi {

namespace {

/// A control the view will own: created under the hidden host window and
/// reparented by AddNativeSubview. nullptr when the host is unavailable; every
/// seam function tolerates that.
ViewInternal::NativeControl Adopt(HWND hwnd) {
  return ViewInternal::NativeControl{hwnd};
}

/// The control for the backend this thread creates views with now: a XAML
/// element, or the HWND `make_hwnd` builds. The Impl constructor asks
/// XamlView::IsActive() again and gets the same answer.
template <typename MakeHwnd>
ViewInternal::NativeControl AdoptFor(ViewKind kind, const std::string& text, MakeHwnd make_hwnd) {
  if (XamlView::IsActive()) {
    return ViewInternal::NativeControl{XamlView::CreateControl(kind, text)};
  }
  return Adopt(make_hwnd());
}

HWND CreateControl(const wchar_t* class_name, DWORD style, DWORD ex_style) {
  EnsureCommonControls();
  HWND host = WindowMessageDispatcher::GetInstance().GetHostWindow();
  if (!host) {
    return nullptr;  // a WS_CHILD needs a parent
  }
  return CreateWindowExW(ex_style, class_name, L"",
                         WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0,
                         host, nullptr, GetModuleHandleW(nullptr), nullptr);
}

DWORD AlignmentStyle(TextAlignment alignment, DWORD start, DWORD center, DWORD end) {
  return alignment == TextAlignment::Center ? center : (alignment == TextAlignment::End ? end : start);
}

void InvalidateLabelHwnd(ViewInternal::Impl& impl) {
  if (!impl.platform->hwnd) return;
  if (impl.background_color.a == 0) {
    InvalidateOpaqueAncestor(impl.platform->hwnd);
  } else {
    InvalidateRect(impl.platform->hwnd, nullptr, TRUE);
  }
}

void RefreshLabel(ViewInternal::Impl& impl) {
  impl.platform->UpdateLabelPaintSubclass();
  InvalidateLabelHwnd(impl);
  impl.InvalidateIntrinsicSize();
}

HWND CreateLabelHwnd(const std::string& text) {
  // SS_EDITCONTROL wraps like a multi-line edit; SS_NOPREFIX keeps '&' literal.
  // WS_EX_TRANSPARENT lets underlying ZStack/card backgrounds show through
  // until an explicit opaque background is set on the label itself.
  HWND hwnd = CreateControl(L"STATIC", SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL, WS_EX_TRANSPARENT);
  if (hwnd) {
    SetWindowTextUtf8(hwnd, text);
  }
  return hwnd;
}

HWND CreateButtonHwnd(const std::string& text) {
  // BS_NOTIFY: BN_SETFOCUS / BN_KILLFOCUS for the focus events.
  HWND hwnd = CreateControl(L"BUTTON", WS_TABSTOP | BS_PUSHBUTTON | BS_NOTIFY, 0);
  if (hwnd) {
    SetWindowTextUtf8(hwnd, text);
  }
  return hwnd;
}

HWND CreateEditHwnd(TextAlignment alignment,
                    bool multiline,
                    bool secure,
                    bool editable,
                    bool bordered) {
  DWORD style = WS_TABSTOP | AlignmentStyle(alignment, ES_LEFT, ES_CENTER, ES_RIGHT);
  if (bordered) {
    style |= WS_BORDER;
  }
  if (multiline) {
    style |= ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
  } else {
    style |= ES_AUTOHSCROLL;
  }
  if (secure) {
    style |= ES_PASSWORD;
  }
  if (!editable) {
    style |= ES_READONLY;
  }
  HWND hwnd = CreateControl(L"EDIT", style, 0);
  if (hwnd && !bordered) {
    SendMessageW(hwnd, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static HMODULE uxtheme = LoadLibraryW(L"uxtheme.dll");
    static auto set_theme = uxtheme ? reinterpret_cast<SetWindowThemeFn>(
                                          GetProcAddress(uxtheme, "SetWindowTheme"))
                                    : nullptr;
    if (set_theme) {
      set_theme(hwnd, L"", L"");
    }
  }
  return hwnd;
}

HWND CreateImageViewHwnd() {
  return CreateLayeredImageViewHwnd();
}

void SetCueBanner(HWND hwnd, const std::optional<std::string>& placeholder) {
  if (!hwnd) {
    return;
  }
  std::wstring text = placeholder ? StringToWString(*placeholder) : std::wstring();
  // TRUE: shown while focused too, until the first character, as elsewhere.
  SendMessageW(hwnd, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
}

/// EDIT styles other than ES_PASSWORD and ES_READONLY are fixed at creation:
/// build a new control from the recorded state and swap it in.
void RebuildEdit(ViewInternal::Impl& impl) {
  auto& platform = *impl.platform;
  HWND old = platform.hwnd;
  if (!old) return;
  HWND replacement =
      CreateEditHwnd(impl.text_alignment, impl.multiline, impl.secure, impl.editable, impl.bordered);
  if (!replacement) return;
  // Under the host still: its EN_CHANGE reaches no handler.
  SetWindowTextUtf8(replacement, WindowTextUtf8(old));
  if (impl.placeholder && !impl.multiline) {
    SetCueBanner(replacement, impl.placeholder);
  }
  platform.ReplaceHwnd(replacement);
}

}  // namespace

// ---------------------------------------------------------------------------
// Shared control platform seam
// ---------------------------------------------------------------------------

void View::Impl::ApplyNativeTextColor() {
  NATIVEAPI_VIEW_XAML(*this, SetTextColor(text_color))
  if (!platform->hwnd) return;
  if (platform->kind == ViewKind::Label && background_color.a == 0) {
    InvalidateOpaqueAncestor(platform->hwnd);
  } else {
    InvalidateRect(platform->hwnd, nullptr, TRUE);
  }
}

void View::Impl::ApplyNativeFont() {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (platform && platform->xaml) {
    platform->xaml->SetFontSize(font_size);
    platform->xaml->SetFontFamily(font_family);
    platform->xaml->SetFontWeight(font_weight);
    return;
  }
#endif
  platform->ApplyFont();
}

void View::Impl::ApplyNativeTextAlignment() {
  NATIVEAPI_VIEW_XAML(*this, SetTextAlignment(text_alignment))
  if (platform->kind == ViewKind::Label) {
    HWND hwnd = platform->hwnd;
    if (!hwnd) return;
    // SS_LEFT / SS_CENTER / SS_RIGHT live in the type bits; the rest stays.
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(
        hwnd, GWL_STYLE,
        (style & ~static_cast<LONG_PTR>(SS_TYPEMASK)) |
            static_cast<LONG_PTR>(AlignmentStyle(text_alignment, SS_LEFT, SS_CENTER, SS_RIGHT)));
    InvalidateLabelHwnd(*this);
  } else if (platform->kind == ViewKind::TextField) {
    RebuildEdit(*this);
  }
}

void View::Impl::ApplyNativeTextVerticalAlignment() {
  NATIVEAPI_VIEW_XAML(*this, SetTextVerticalAlignment(text_vertical_alignment))
  if (platform->kind == ViewKind::Label) {
    platform->UpdateLabelPaintSubclass();
    InvalidateLabelHwnd(*this);
  }
}

TextLayoutMetrics View::Impl::GetNativeLabelTextLayoutMetrics() const {
  NATIVEAPI_VIEW_XAML(*this, GetLabelTextLayoutMetrics())
  HWND hwnd = platform ? platform->hwnd : nullptr;
  if (!hwnd || !IsWindow(hwnd) || platform->kind != ViewKind::Label) {
    return TextLayoutMetrics{};
  }
  const double scale = ScaleFor(hwnd);
  const Rectangle current_frame = has_frame ? frame : GetNativeFrame();
  const bool has_width = current_frame.width > 0.0;
  const bool has_height = current_frame.height > 0.0;

  TextLayoutOptions opts{};
  opts.font_family = font_family.value_or("");
  opts.font_size = font_size;
  opts.font_weight = font_weight > 0 ? font_weight : 400;
  opts.italic = false;
  opts.max_width = has_width ? current_frame.width : 0.0;
  opts.line_limit = line_limit;
  opts.line_height = line_height;
  opts.line_spacing = line_spacing;
  opts.tracking = tracking;
  opts.scale_factor = scale;
  opts.text_alignment = text_alignment;

  std::vector<TextRun> runs_input;
  if (!text_runs.empty()) {
    runs_input = text_runs;
  } else {
    const std::string plain = WindowTextUtf8(hwnd);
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

  TextLayoutMetrics metrics =
      MeasureWin32GdiTextRunsLayout(nullptr, runs_input, opts, has_width);
  if (!metrics.valid) {
    return metrics;
  }
  metrics.content_insets = EdgeInsets{0.0, 0.0, 0.0, 0.0};

  if (has_height && metrics.line_count > 0) {
    const int avail_h_px = (std::max)(0, ToPixels(current_frame.height, scale));
    const int total_h_px = (std::max)(0, static_cast<int>(std::lround(metrics.size.height * scale)));
    int offset_y_px = 0;
    switch (text_vertical_alignment) {
      case TextVerticalAlignment::Center:
        offset_y_px = (avail_h_px - total_h_px) / 2;
        break;
      case TextVerticalAlignment::Bottom:
        offset_y_px = avail_h_px - total_h_px;
        break;
      case TextVerticalAlignment::Top:
      default:
        offset_y_px = 0;
        break;
    }
    const double offset_y = static_cast<double>(offset_y_px) / scale;
    metrics.logical_bounds.y += offset_y;
    metrics.first_baseline += offset_y;
    metrics.last_baseline += offset_y;
    if (metrics.ink_bounds.width > 0.0 || metrics.ink_bounds.height > 0.0) {
      metrics.ink_bounds.y += offset_y;
    } else {
      metrics.ink_bounds.y = metrics.logical_bounds.y;
    }
  }
  return metrics;
}

void View::Impl::ApplyNativeLabelTypography(double) {
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (platform && platform->xaml) {
    platform->xaml->SetLineLimit(line_limit);
    platform->xaml->SetTruncationMode(truncation_mode);
    platform->xaml->SetLineHeight(line_height);
    platform->xaml->SetLineSpacing(line_spacing);
    platform->xaml->SetTracking(tracking);
    return;
  }
#endif
  platform->UpdateLabelPaintSubclass();
  InvalidateLabelHwnd(*this);
}

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const std::string& text)
    : View(AdoptFor(ViewKind::Label, text, [&] { return CreateLabelHwnd(text); })) {}

void Label::SetText(const std::string& text) {
  const bool had_runs = !pimpl_->text_runs.empty();
  pimpl_->text_runs.clear();
  NATIVEAPI_VIEW_XAML(*pimpl_, SetText(text))
  if (!had_runs && pimpl_->platform->hwnd && WindowTextUtf8(pimpl_->platform->hwnd) == text) return;
  SetWindowTextUtf8(pimpl_->platform->hwnd, text);
  RefreshLabel(*pimpl_);
}

std::string Label::GetText() const {
  NATIVEAPI_VIEW_XAML(*pimpl_, GetText())
  return WindowTextUtf8(pimpl_->platform->hwnd);
}

void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  pimpl_->text_runs = runs;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetTextRuns(runs))
  std::string combined;
  for (const auto& run : runs) combined += run.text;
  SetWindowTextUtf8(pimpl_->platform->hwnd, combined);
  RefreshLabel(*pimpl_);
}

void Label::ClearTextRuns() {
  pimpl_->text_runs.clear();
  NATIVEAPI_VIEW_XAML(*pimpl_, ClearTextRuns())
  RefreshLabel(*pimpl_);
}

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

Button::Button(const std::string& text)
    : View(AdoptFor(ViewKind::Button, text, [&] { return CreateButtonHwnd(text); })) {}

void Button::SetText(const std::string& text) {
  NATIVEAPI_VIEW_XAML(*pimpl_, SetText(text))
  if (pimpl_->platform->hwnd && WindowTextUtf8(pimpl_->platform->hwnd) == text) return;
  SetWindowTextUtf8(pimpl_->platform->hwnd, text);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Button::GetText() const {
  NATIVEAPI_VIEW_XAML(*pimpl_, GetText())
  return WindowTextUtf8(pimpl_->platform->hwnd);
}

// ---------------------------------------------------------------------------
// TextField
// ---------------------------------------------------------------------------

TextView::TextView(const std::string& text)
    : View(AdoptFor(ViewKind::TextField, text, [] {
        return CreateEditHwnd(TextAlignment::Start, true, false, true, true);
      })) {
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
  auto* editor = pimpl_->editor.get();
  auto& platform = *pimpl_->platform;
  pimpl_->multiline = true;
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (platform.xaml) {
    platform.xaml->InstallEditor(*editor);
    return;
  }
#endif
  HWND hwnd = platform.hwnd;
  if (!hwnd) return;
  SendMessageW(hwnd, EM_SETLIMITTEXT, 0, 0);
  editor->read = [hwnd] { return WindowTextUtf8(hwnd); };
  editor->write = [hwnd, &platform](const std::string& value) {
    std::string native;
    for (char ch : value) {
      if (ch == '\n' && (native.empty() || native.back() != '\r')) native += '\r';
      native += ch;
    }
    platform.suppress_change = true;
    SetWindowTextUtf8(hwnd, native);
    platform.suppress_change = false;
  };
  editor->marked = [&platform] { return platform.ime_composing; };
  editor->select_all = [hwnd] { SendMessageW(hwnd, EM_SETSEL, 0, -1); };
  editor->paste = [hwnd] { SendMessageW(hwnd, WM_PASTE, 0, 0); };
  editor->measure = [hwnd] {
    HDC dc = GetDC(hwnd);
    if (!dc) return 0.0;
    HGDIOBJ font = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0)));
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, font);
    ReleaseDC(hwnd, dc);
    const double lines = static_cast<double>(SendMessageW(hwnd, EM_GETLINECOUNT, 0, 0));
    return lines * metrics.tmHeight / ScaleFor(hwnd);
  };
  editor->apply = [editor, hwnd] {
    editor->impl->editable = editor->editable;
    editor->impl->placeholder = editor->placeholder;
    editor->impl->SetControlFontSize(editor->font_size);
    SendMessageW(hwnd, EM_SETREADONLY, !editor->editable, 0);
    InvalidateRect(hwnd, nullptr, TRUE);
  };
  editor->apply();
  editor->write(text);
}

TextField::TextField(const std::string& text)
    : View(AdoptFor(ViewKind::TextField, text, [] {
        return CreateEditHwnd(TextAlignment::Start, false, false, true, true);
      })) {
  if (!text.empty() && GetBackend() == ViewBackend::Native) SetText(text);
}

void TextField::SetText(const std::string& text) {
  NATIVEAPI_VIEW_XAML(*pimpl_, SetText(text))
  auto& platform = *pimpl_->platform;
  if (!platform.hwnd || WindowTextUtf8(platform.hwnd) == text) return;
  DWORD sel_start = 0, sel_end = 0;
  SendMessageW(platform.hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&sel_start),
               reinterpret_cast<LPARAM>(&sel_end));
  // WM_SETTEXT raises EN_CHANGE too; it is not user input.
  platform.suppress_change = true;
  SetWindowTextUtf8(platform.hwnd, text);
  platform.suppress_change = false;
  const DWORD length = static_cast<DWORD>(GetWindowTextLengthW(platform.hwnd));
  SendMessageW(platform.hwnd, EM_SETSEL, (std::min)(sel_start, length),
               (std::min)(sel_end, length));
}

std::string TextField::GetText() const {
  NATIVEAPI_VIEW_XAML(*pimpl_, GetText())
  return WindowTextUtf8(pimpl_->platform->hwnd);
}

void TextField::SetPlaceholder(const std::optional<std::string>& placeholder) {
  if (pimpl_->placeholder == placeholder) return;
  pimpl_->placeholder = placeholder;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetPlaceholder(placeholder))
  if (pimpl_->multiline) {
    if (pimpl_->platform->hwnd) InvalidateRect(pimpl_->platform->hwnd, nullptr, TRUE);
  } else {
    SetCueBanner(pimpl_->platform->hwnd, placeholder);
  }
}

void TextField::SetEditable(bool is_editable) {
  if (pimpl_->editable == is_editable) return;
  pimpl_->editable = is_editable;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetEditable(is_editable))
  if (!pimpl_->platform->hwnd) return;
  SendMessageW(pimpl_->platform->hwnd, EM_SETREADONLY, is_editable ? FALSE : TRUE, 0);
  InvalidateRect(pimpl_->platform->hwnd, nullptr, TRUE);  // the background follows
}

void TextField::SetSecure(bool is_secure) {
  if (pimpl_->secure == is_secure) return;
  pimpl_->secure = is_secure;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetSecure(is_secure))
  if (!pimpl_->platform->hwnd) return;
  // Toggles ES_PASSWORD in place; U+25CF is the system's password glyph.
  SendMessageW(pimpl_->platform->hwnd, EM_SETPASSWORDCHAR, is_secure ? 0x25CF : 0, 0);
  InvalidateRect(pimpl_->platform->hwnd, nullptr, TRUE);
}

void TextField::SetMultiline(bool is_multiline) {
  if (pimpl_->multiline == is_multiline) return;
  pimpl_->multiline = is_multiline;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetMultiline(is_multiline))
  RebuildEdit(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

void TextField::SetBordered(bool is_bordered) {
  if (pimpl_->bordered == is_bordered) return;
  pimpl_->bordered = is_bordered;
  NATIVEAPI_VIEW_XAML(*pimpl_, SetBordered(is_bordered))
  // Win32 EDIT latches WS_BORDER into its internal border flag during
  // WM_NCCREATE and clears WS_BORDER from GWL_STYLE, painting a 1px
  // COLOR_WINDOWFRAME outline in WM_PAINT until the control is recreated.
  RebuildEdit(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

void TextField::SetSelection(TextRange range) {
  NATIVEAPI_VIEW_XAML(*pimpl_, SetSelection(range))
  HWND hwnd = pimpl_->platform->hwnd;
  if (!hwnd) {
    return;
  }
  const DWORD total = static_cast<DWORD>(GetWindowTextLengthW(hwnd));
  const DWORD start = range.start > total ? total : static_cast<DWORD>(range.start);
  const DWORD max_len = total - start;
  const DWORD len = range.length > max_len ? max_len : static_cast<DWORD>(range.length);
  SendMessageW(hwnd, EM_SETSEL, static_cast<WPARAM>(start), static_cast<LPARAM>(start + len));
}

TextRange TextField::GetSelection() const {
  NATIVEAPI_VIEW_XAML(*pimpl_, GetSelection())
  HWND hwnd = pimpl_->platform->hwnd;
  if (!hwnd) {
    return TextRange{0, 0};
  }
  DWORD start = 0;
  DWORD end = 0;
  SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
  if (end < start) {
    return TextRange{static_cast<size_t>(end), static_cast<size_t>(start - end)};
  }
  return TextRange{static_cast<size_t>(start), static_cast<size_t>(end - start)};
}

bool TextField::IsComposing() const {
  NATIVEAPI_VIEW_XAML(*pimpl_, IsComposing())
  HWND hwnd = pimpl_->platform->hwnd;
  if (!hwnd) {
    return false;
  }
  using ImmGetContextFn = HANDLE(WINAPI*)(HWND);
  using ImmGetCompositionStringWFn = LONG(WINAPI*)(HANDLE, DWORD, LPVOID, DWORD);
  using ImmReleaseContextFn = BOOL(WINAPI*)(HWND, HANDLE);
  static HMODULE imm32 = LoadLibraryW(L"imm32.dll");
  static auto get_ctx =
      imm32 ? reinterpret_cast<ImmGetContextFn>(GetProcAddress(imm32, "ImmGetContext")) : nullptr;
  static auto get_comp = imm32 ? reinterpret_cast<ImmGetCompositionStringWFn>(
                                     GetProcAddress(imm32, "ImmGetCompositionStringW"))
                               : nullptr;
  static auto rel_ctx = imm32 ? reinterpret_cast<ImmReleaseContextFn>(
                                    GetProcAddress(imm32, "ImmReleaseContext"))
                              : nullptr;
  if (!get_ctx || !get_comp || !rel_ctx) {
    return false;
  }
  HANDLE himc = get_ctx(hwnd);
  if (!himc) {
    return false;
  }
  constexpr DWORD kGcsCompStr = 0x0008;
  const LONG bytes = get_comp(himc, kGcsCompStr, nullptr, 0);
  rel_ctx(hwnd, himc);
  return bytes > 0;
}

// ---------------------------------------------------------------------------
// ImageView
// ---------------------------------------------------------------------------

ImageView::ImageView()
    : View(AdoptFor(ViewKind::ImageView, "", [] { return CreateImageViewHwnd(); })) {}

void ImageView::SetImage(std::shared_ptr<Image> image) {
  pimpl_->image = std::move(image);
  NATIVEAPI_VIEW_XAML(*pimpl_, SetImage(pimpl_->image))
  pimpl_->platform->RenderImage();
  pimpl_->InvalidateIntrinsicSize();
}

}  // namespace nativeapi
