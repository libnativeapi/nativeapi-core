#pragma once

// Shared classic Win32/GDI text layout and pixel-rounding helpers.
// Used by both View::MeasureText (MeasureTextWithGdi) and custom-painted Win32
// Labels (LabelPaintSubclassProc / GetNativeIntrinsicSize) so line breaking,
// tracking, line spacing, line limits, and DIP<->pixel rounding match exactly.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "../../foundation/geometry.h"

namespace nativeapi {

/// Rounds a logical-point length or coordinate to physical pixels using the
/// same tie-breaking rule as View::Impl::SetNativeFrame (ToPixels).
inline int GdiLengthToPixels(double points, double scale) {
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  return static_cast<int>(std::floor(points * safe_scale + 0.5 + 1e-8));
}

/// Rounds a signed typography delta (character tracking or extra line spacing)
/// symmetrically around zero so +0.5 pt -> +1 px and -0.5 pt -> -1 px across
/// 100%, 150%, and 200% scaling.
inline int GdiSignedDeltaToPixels(double points, double scale) {
  if (!std::isfinite(points) || points == 0.0) {
    return 0;
  }
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  return static_cast<int>(std::lround(points * safe_scale));
}

/// Converts a required physical-pixel extent into an integer logical-point
/// extent such that GdiLengthToPixels(result, scale) >= pixels.
inline double GdiPixelsToLogicalCeil(int pixels, double scale) {
  if (pixels <= 0) {
    return 0.0;
  }
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  double dips = std::ceil(static_cast<double>(pixels) / safe_scale - 1e-9);
  if (dips < 0.0) {
    dips = 0.0;
  }
  while (GdiLengthToPixels(dips, safe_scale) < pixels) {
    dips += 1.0;
  }
  return dips;
}

/// Converts measured GDI pixel dimensions into logical-point View::MeasureText
/// output with Win32 GDI overhang cushion (+2 pt horizontal, +1 pt vertical),
/// clamping width to max_width_dips when constrained while preserving the
/// pixel budget used during wrapping.
inline Size GdiPixelsToLogicalSize(int width_px,
                                   int height_px,
                                   double max_width_dips,
                                   double scale) {
  const double safe_scale = scale > 0.0 ? scale : 1.0;
  double final_w = width_px > 0 ? GdiPixelsToLogicalCeil(width_px, safe_scale) + 2.0 : 0.0;
  if (max_width_dips > 0.0 && final_w > max_width_dips) {
    final_w = max_width_dips;
  }
  const double final_h = height_px > 0 ? GdiPixelsToLogicalCeil(height_px, safe_scale) + 1.0 : 0.0;
  return Size{(std::max)(0.0, final_w), (std::max)(0.0, final_h)};
}

inline bool IsUtf16HighSurrogate(wchar_t ch) {
  return ch >= 0xD800 && ch <= 0xDBFF;
}

inline bool IsUtf16LowSurrogate(wchar_t ch) {
  return ch >= 0xDC00 && ch <= 0xDFFF;
}

inline bool IsGdiBreakableWideChar(wchar_t ch) {
  return (ch >= 0x2E80 && ch <= 0x9FFF) || (ch >= 0xAC00 && ch <= 0xD7AF) ||
         (ch >= 0xF900 && ch <= 0xFAFF) || (ch >= 0xFE30 && ch <= 0xFE6F) ||
         (ch >= 0xFF00 && ch <= 0xFF60) || (ch >= 0xFFE0 && ch <= 0xFFE6);
}

struct GdiTextRunSpec {
  std::wstring text;
  int ascent_px = 0;
  int descent_px = 0;
  int line_height_px = 1;  // Native GDI line height: max(1, tmHeight + tmExternalLeading)
  int extra_px = 0;        // GdiSignedDeltaToPixels(effective_tracking, scale)
};

struct GdiTextLayoutOptions {
  int max_width_px = 0;     // <= 0 means unconstrained (explicit breaks only)
  int line_limit = 0;       // <= 0 means unlimited lines
  int line_spacing_px = 0;  // GdiSignedDeltaToPixels(line_spacing, scale)
  bool append_ellipsis = false;
};

struct GdiLineSpan {
  size_t run_idx = 0;
  std::wstring text;
  int width_px = 0;
};

struct GdiWrappedLine {
  std::vector<GdiLineSpan> spans;
  int total_width_px = 0;   // Advance width from GetTextExtentPoint32W
  int visual_width_px = 0;  // Advance width plus negative-tracking final-glyph overhang
  int max_ascent_px = 0;
  int max_descent_px = 0;
  int max_height_px = 0;
  int y_px = 0;
};

struct GdiTextLayoutResult {
  std::vector<GdiWrappedLine> lines;
  int width_px = 0;
  int height_px = 0;
  bool truncated = false;
};

/// Lays out one or more GDI text runs using a caller-supplied piece measurer
/// `(size_t run_idx, const std::wstring& piece) -> int` (pixel advance width
/// from GetTextExtentPoint32W with that run's HFONT and SetTextCharacterExtra).
template <typename MeasurePieceFn>
GdiTextLayoutResult LayoutGdiText(const std::vector<GdiTextRunSpec>& runs,
                                  const GdiTextLayoutOptions& options,
                                  MeasurePieceFn&& measure_piece) {
  GdiTextLayoutResult result;
  if (runs.empty()) {
    return result;
  }
  bool any_text = false;
  for (const auto& run : runs) {
    if (!run.text.empty()) {
      any_text = true;
      break;
    }
  }
  if (!any_text) {
    return result;
  }

  const bool constrain_width = options.max_width_px > 0;
  const int max_w = options.max_width_px;

  struct Token {
    size_t run_idx = 0;
    std::wstring text;
    bool is_newline = false;
    bool is_space = false;
  };
  std::vector<Token> tokens;
  for (size_t ri = 0; ri < runs.size(); ++ri) {
    const std::wstring& txt = runs[ri].text;
    size_t i = 0;
    while (i < txt.size()) {
      if (txt[i] == L'\r') {
        if (i + 1 < txt.size() && txt[i + 1] == L'\n') {
          ++i;  // CRLF collapses to a single break handled at '\n'.
        } else {
          tokens.push_back({ri, L"", true, false});
          ++i;
        }
        continue;
      }
      if (txt[i] == L'\n') {
        tokens.push_back({ri, L"", true, false});
        ++i;
        continue;
      }
      if (txt[i] == L' ' || txt[i] == L'\t') {
        size_t j = i + 1;
        while (j < txt.size() && (txt[j] == L' ' || txt[j] == L'\t')) {
          ++j;
        }
        tokens.push_back({ri, txt.substr(i, j - i), false, true});
        i = j;
        continue;
      }
      if (IsGdiBreakableWideChar(txt[i])) {
        tokens.push_back({ri, txt.substr(i, 1), false, false});
        ++i;
        continue;
      }
      size_t j = i + 1;
      while (j < txt.size() && txt[j] != L'\r' && txt[j] != L'\n' && txt[j] != L' ' &&
             txt[j] != L'\t' && !IsGdiBreakableWideChar(txt[j])) {
        ++j;
      }
      tokens.push_back({ri, txt.substr(i, j - i), false, false});
      i = j;
    }
  }

  struct BuildingLine {
    GdiWrappedLine line;
    int max_ext_leading_px = 0;
    bool from_auto_wrap = false;
  };
  std::vector<BuildingLine> building;
  building.emplace_back();

  auto apply_run_metrics = [&](BuildingLine& bl, size_t run_idx) {
    const auto& r = runs[run_idx];
    bl.line.max_ascent_px = (std::max)(bl.line.max_ascent_px, r.ascent_px);
    bl.line.max_descent_px = (std::max)(bl.line.max_descent_px, r.descent_px);
    const int ext_lead = (std::max)(0, r.line_height_px - (r.ascent_px + r.descent_px));
    bl.max_ext_leading_px = (std::max)(bl.max_ext_leading_px, ext_lead);
    const int combined = bl.line.max_ascent_px + bl.line.max_descent_px + bl.max_ext_leading_px;
    bl.line.max_height_px =
        (std::max)(bl.line.max_height_px, (std::max)(r.line_height_px, combined));
  };

  auto is_space_span = [](const std::wstring& s) {
    for (wchar_t ch : s) {
      if (ch != L' ' && ch != L'\t') {
        return false;
      }
    }
    return !s.empty();
  };

  auto has_non_space = [&](const BuildingLine& bl) {
    for (const auto& sp : bl.line.spans) {
      if (!is_space_span(sp.text)) {
        return true;
      }
    }
    return false;
  };

  auto trim_trailing_spaces = [&](BuildingLine& bl) {
    while (!bl.line.spans.empty() && is_space_span(bl.line.spans.back().text)) {
      bl.line.total_width_px -= bl.line.spans.back().width_px;
      bl.line.spans.pop_back();
    }
  };

  auto trailing_overhang_for = [&](size_t run_idx) -> int {
    return runs[run_idx].extra_px < 0 ? -runs[run_idx].extra_px : 0;
  };

  auto fit_prefix = [&](size_t run_idx, const std::wstring& s, int budget_px,
                        bool min_one_cp) -> size_t {
    const int overhang = trailing_overhang_for(run_idx);
    size_t lo = 0;
    size_t hi = s.size();
    while (lo < hi) {
      const size_t mid = lo + (hi - lo + 1) / 2;
      const int w = measure_piece(run_idx, s.substr(0, mid));
      if (w + overhang <= budget_px) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    if (lo > 0 && lo < s.size() && IsUtf16HighSurrogate(s[lo - 1]) &&
        IsUtf16LowSurrogate(s[lo])) {
      --lo;
    }
    if (min_one_cp && lo == 0 && !s.empty()) {
      lo = (s.size() >= 2 && IsUtf16HighSurrogate(s[0]) && IsUtf16LowSurrogate(s[1])) ? 2 : 1;
    }
    return lo;
  };

  for (const auto& tok : tokens) {
    if (tok.is_newline) {
      apply_run_metrics(building.back(), tok.run_idx);
      building.emplace_back();
      building.back().from_auto_wrap = false;
      apply_run_metrics(building.back(), tok.run_idx);
      continue;
    }

    if (tok.is_space) {
      BuildingLine& cur = building.back();
      if (cur.line.spans.empty() && cur.from_auto_wrap) {
        continue;  // Drop whitespace immediately following an automatic wrap.
      }
      const int tok_w = measure_piece(tok.run_idx, tok.text);
      cur.line.spans.push_back({tok.run_idx, tok.text, tok_w});
      cur.line.total_width_px += tok_w;
      apply_run_metrics(cur, tok.run_idx);
      continue;
    }

    std::wstring remaining = tok.text;
    while (!remaining.empty()) {
      const int rem_w = measure_piece(tok.run_idx, remaining);
      const int overhang = trailing_overhang_for(tok.run_idx);
      BuildingLine& cur = building.back();

      if (constrain_width && !cur.line.spans.empty() &&
          cur.line.total_width_px + rem_w + overhang > max_w) {
        if (has_non_space(cur)) {
          trim_trailing_spaces(cur);
          apply_run_metrics(cur, tok.run_idx);
          building.emplace_back();
          building.back().from_auto_wrap = true;
        } else if (rem_w + overhang <= max_w) {
          apply_run_metrics(cur, tok.run_idx);
          building.emplace_back();
          building.back().from_auto_wrap = true;
        }
      }

      BuildingLine& dst = building.back();
      const int avail_for_dst = max_w - dst.line.total_width_px;
      if (constrain_width && rem_w + overhang > avail_for_dst) {
        const bool must_advance = dst.line.spans.empty() || !has_non_space(dst);
        const size_t take = fit_prefix(tok.run_idx, remaining, avail_for_dst, must_advance);
        if (take == 0) {
          apply_run_metrics(dst, tok.run_idx);
          building.emplace_back();
          building.back().from_auto_wrap = true;
          continue;
        }
        std::wstring piece = remaining.substr(0, take);
        const int piece_w = measure_piece(tok.run_idx, piece);
        dst.line.spans.push_back({tok.run_idx, std::move(piece), piece_w});
        dst.line.total_width_px += piece_w;
        apply_run_metrics(dst, tok.run_idx);
        remaining.erase(0, take);
        if (!remaining.empty()) {
          building.emplace_back();
          building.back().from_auto_wrap = true;
        }
      } else {
        dst.line.spans.push_back({tok.run_idx, std::move(remaining), rem_w});
        dst.line.total_width_px += rem_w;
        apply_run_metrics(dst, tok.run_idx);
        remaining.clear();
      }
    }
  }

  if (constrain_width) {
    for (auto& bl : building) {
      if (has_non_space(bl) && bl.line.total_width_px > max_w) {
        trim_trailing_spaces(bl);
      }
    }
  }

  if (options.line_limit > 0 && building.size() > static_cast<size_t>(options.line_limit)) {
    building.resize(static_cast<size_t>(options.line_limit));
    result.truncated = true;
  }

  auto remeasure_merged_line = [&](GdiWrappedLine& line) {
    std::vector<GdiLineSpan> merged;
    merged.reserve(line.spans.size());
    for (auto& sp : line.spans) {
      if (sp.text.empty()) {
        continue;
      }
      if (!merged.empty() && merged.back().run_idx == sp.run_idx) {
        merged.back().text += sp.text;
      } else {
        merged.push_back(std::move(sp));
      }
    }
    int total = 0;
    for (auto& sp : merged) {
      sp.width_px = measure_piece(sp.run_idx, sp.text);
      total += sp.width_px;
    }
    line.spans = std::move(merged);
    line.total_width_px = total;
  };

  for (auto& bl : building) {
    remeasure_merged_line(bl.line);
  }

  if (options.append_ellipsis && !building.empty() && constrain_width) {
    auto& last_bl = building.back();
    auto& last = last_bl.line;
    const int last_overhang =
        last.spans.empty() ? 0 : trailing_overhang_for(last.spans.back().run_idx);
    const bool needs_ellipsis =
        result.truncated ||
        (options.line_limit > 0 && last.total_width_px + last_overhang > max_w);
    if (needs_ellipsis) {
      const size_t ell_run = last.spans.empty() ? 0 : last.spans.back().run_idx;
      const std::wstring ell = L"\u2026";
      const int ell_w = measure_piece(ell_run, ell);
      const int ell_overhang = trailing_overhang_for(ell_run);
      const int budget = (std::max)(0, max_w - (ell_w + ell_overhang));
      while (!last.spans.empty() && last.total_width_px > budget) {
        auto& sp = last.spans.back();
        const int prefix_w = last.total_width_px - sp.width_px;
        if (sp.text.empty() || prefix_w >= budget) {
          last.total_width_px = prefix_w;
          last.spans.pop_back();
          continue;
        }
        const int span_budget = budget - prefix_w;
        size_t lo = 0;
        size_t hi = sp.text.size();
        int best_w = 0;
        while (lo < hi) {
          const size_t mid = lo + (hi - lo + 1) / 2;
          const int w = measure_piece(sp.run_idx, sp.text.substr(0, mid));
          if (w <= span_budget) {
            lo = mid;
            best_w = w;
          } else {
            hi = mid - 1;
          }
        }
        if (lo > 0 && lo < sp.text.size() && IsUtf16HighSurrogate(sp.text[lo - 1]) &&
            IsUtf16LowSurrogate(sp.text[lo])) {
          --lo;
          best_w = lo > 0 ? measure_piece(sp.run_idx, sp.text.substr(0, lo)) : 0;
        }
        if (lo == 0) {
          last.total_width_px = prefix_w;
          last.spans.pop_back();
        } else {
          sp.text.resize(lo);
          sp.width_px = best_w;
          last.total_width_px = prefix_w + best_w;
        }
        break;
      }
      while (!last.spans.empty() && !last.spans.back().text.empty() &&
             (last.spans.back().text.back() == L' ' || last.spans.back().text.back() == L'\t')) {
        auto& sp = last.spans.back();
        last.total_width_px -= sp.width_px;
        while (!sp.text.empty() && (sp.text.back() == L' ' || sp.text.back() == L'\t')) {
          sp.text.pop_back();
        }
        if (sp.text.empty()) {
          last.spans.pop_back();
        } else {
          sp.width_px = measure_piece(sp.run_idx, sp.text);
          last.total_width_px += sp.width_px;
        }
      }
      last.spans.push_back({ell_run, ell, ell_w});
      last.total_width_px += ell_w;
      apply_run_metrics(last_bl, ell_run);
    }
  }

  const int default_ascent = runs.front().ascent_px;
  const int default_descent = runs.front().descent_px;
  const int default_height = (std::max)(1, runs.front().line_height_px);
  int y = 0;
  int max_bottom = 0;
  int max_visual_w = 0;
  result.lines.reserve(building.size());
  for (auto& bl : building) {
    auto& line = bl.line;
    if (line.max_height_px <= 0) {
      line.max_ascent_px = default_ascent;
      line.max_descent_px = default_descent;
      line.max_height_px = default_height;
    }
    const int overhang =
        line.spans.empty() ? 0 : trailing_overhang_for(line.spans.back().run_idx);
    line.visual_width_px = (std::max)(0, line.total_width_px + overhang);
    line.y_px = y;
    const int bottom = y + line.max_height_px;
    if (bottom > max_bottom) {
      max_bottom = bottom;
    }
    if (line.visual_width_px > max_visual_w) {
      max_visual_w = line.visual_width_px;
    }
    const int step = (std::max)(1, line.max_height_px + options.line_spacing_px);
    y += step;
    result.lines.push_back(std::move(line));
  }
  result.width_px = max_visual_w;
  result.height_px = max_bottom;
  return result;
}

}  // namespace nativeapi
