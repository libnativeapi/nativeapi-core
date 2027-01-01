#include "view_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nativeapi {

namespace {

constexpr const char* kEllipsisUtf8 = "\xE2\x80\xA6";
constexpr double kFitTolerance = 1e-3;

double NonNegative(double value) {
  return value < 0.0 ? 0.0 : value;
}

double Natural(double preferred, double intrinsic) {
  return preferred > 0.0 ? preferred : intrinsic;
}

enum class GraphemeBreakClass {
  Other,
  CR,
  LF,
  Control,
  Extend,
  ZWJ,
  RegionalIndicator,
  Prepend,
  SpacingMark,
  L,
  V,
  T,
  LV,
  LVT,
  ExtendedPictographic
};

GraphemeBreakClass ClassifyGraphemeCodePoint(uint32_t cp) {
  if (cp == 0x000Du) return GraphemeBreakClass::CR;
  if (cp == 0x000Au) return GraphemeBreakClass::LF;
  if (cp == 0x200Du) return GraphemeBreakClass::ZWJ;
  if (cp >= 0x1F1E6u && cp <= 0x1F1FFu) return GraphemeBreakClass::RegionalIndicator;

  // Prepend characters (UAX #29).
  if ((cp >= 0x0600u && cp <= 0x0605u) || cp == 0x06DDu || cp == 0x070Fu ||
      (cp >= 0x0890u && cp <= 0x0891u) || cp == 0x08E2u || cp == 0x110BDu || cp == 0x110CDu) {
    return GraphemeBreakClass::Prepend;
  }

  // Control characters (excluding CR/LF/ZWJ/ZWNJ).
  if (cp <= 0x001Fu || (cp >= 0x007Fu && cp <= 0x009Fu) || cp == 0x00ADu || cp == 0x061Cu ||
      cp == 0x180Eu || cp == 0x200Bu || cp == 0x200Eu || cp == 0x200Fu ||
      (cp >= 0x2028u && cp <= 0x202Eu) || (cp >= 0x2060u && cp <= 0x206Fu) || cp == 0xFEFFu ||
      (cp >= 0xFFF0u && cp <= 0xFFFBu)) {
    return GraphemeBreakClass::Control;
  }

  // Hangul Jamo and Syllables.
  if ((cp >= 0x1100u && cp <= 0x115Fu) || (cp >= 0xA960u && cp <= 0xA97Cu)) {
    return GraphemeBreakClass::L;
  }
  if ((cp >= 0x1160u && cp <= 0x11A7u) || (cp >= 0xD7B0u && cp <= 0xD7C6u)) {
    return GraphemeBreakClass::V;
  }
  if ((cp >= 0x11A8u && cp <= 0x11FFu) || (cp >= 0xD7CBu && cp <= 0xD7FBu)) {
    return GraphemeBreakClass::T;
  }
  if (cp >= 0xAC00u && cp <= 0xD7A3u) {
    return ((cp - 0xAC00u) % 28u == 0u) ? GraphemeBreakClass::LV : GraphemeBreakClass::LVT;
  }

  // Extend: combining marks, variation selectors, skin-tone modifiers, keycap
  // enclosing mark, emoji tag sequences, and ZWNJ.
  if ((cp >= 0x0300u && cp <= 0x036Fu) || (cp >= 0x0483u && cp <= 0x0489u) ||
      (cp >= 0x0591u && cp <= 0x05BDu) || cp == 0x05BFu || (cp >= 0x05C1u && cp <= 0x05C2u) ||
      (cp >= 0x05C4u && cp <= 0x05C5u) || cp == 0x05C7u || (cp >= 0x0610u && cp <= 0x061Au) ||
      (cp >= 0x064Bu && cp <= 0x065Fu) || cp == 0x0670u || (cp >= 0x06D6u && cp <= 0x06DCu) ||
      (cp >= 0x06DFu && cp <= 0x06E4u) || (cp >= 0x06E7u && cp <= 0x06E8u) ||
      (cp >= 0x06EAu && cp <= 0x06EDu) || (cp >= 0x0730u && cp <= 0x074Au) ||
      (cp >= 0x0900u && cp <= 0x0902u) || cp == 0x093Au || cp == 0x093Cu ||
      (cp >= 0x0941u && cp <= 0x0948u) || cp == 0x094Du || (cp >= 0x0951u && cp <= 0x0957u) ||
      (cp >= 0x0962u && cp <= 0x0963u) || cp == 0x0981u || cp == 0x09BCu || cp == 0x09BEu ||
      (cp >= 0x09C1u && cp <= 0x09C4u) || cp == 0x09CDu || cp == 0x09D7u ||
      (cp >= 0x09E2u && cp <= 0x09E3u) || cp == 0x0E31u || (cp >= 0x0E34u && cp <= 0x0E3Au) ||
      (cp >= 0x0E47u && cp <= 0x0E4Eu) || (cp >= 0x1AB0u && cp <= 0x1AFFu) ||
      (cp >= 0x1DC0u && cp <= 0x1DFFu) || cp == 0x200Cu || (cp >= 0x20D0u && cp <= 0x20FFu) ||
      (cp >= 0x302Au && cp <= 0x302Fu) || (cp >= 0x3099u && cp <= 0x309Au) ||
      (cp >= 0xFE00u && cp <= 0xFE0Fu) || (cp >= 0xFE20u && cp <= 0xFE2Fu) ||
      (cp >= 0x1F3FBu && cp <= 0x1F3FFu) || (cp >= 0xE0020u && cp <= 0xE007Fu) ||
      (cp >= 0xE0100u && cp <= 0xE01EFu)) {
    return GraphemeBreakClass::Extend;
  }

  // SpacingMark (common Indic / Southeast Asian spacing combining marks).
  if (cp == 0x0903u || cp == 0x093Bu || (cp >= 0x093Eu && cp <= 0x0940u) ||
      (cp >= 0x0949u && cp <= 0x094Cu) || (cp >= 0x094Eu && cp <= 0x094Fu) ||
      (cp >= 0x0982u && cp <= 0x0983u) || (cp >= 0x09BFu && cp <= 0x09C0u) ||
      (cp >= 0x09C7u && cp <= 0x09C8u) || (cp >= 0x09CBu && cp <= 0x09CCu) || cp == 0x0E33u ||
      cp == 0x0EB3u) {
    return GraphemeBreakClass::SpacingMark;
  }

  // Extended_Pictographic (Emoji & pictographs participating in ZWJ sequences).
  if (cp == 0x00A9u || cp == 0x00AEu || cp == 0x203Cu || cp == 0x2049u || cp == 0x2122u ||
      cp == 0x2139u || (cp >= 0x2194u && cp <= 0x2199u) || (cp >= 0x21A9u && cp <= 0x21AAu) ||
      (cp >= 0x231Au && cp <= 0x231Bu) || cp == 0x2328u || cp == 0x23CFu ||
      (cp >= 0x23E9u && cp <= 0x23F3u) || (cp >= 0x23F8u && cp <= 0x23FAu) || cp == 0x24C2u ||
      (cp >= 0x25AAu && cp <= 0x25ABu) || cp == 0x25B6u || cp == 0x25C0u ||
      (cp >= 0x25FBu && cp <= 0x25FEu) || (cp >= 0x2600u && cp <= 0x27BFu) ||
      (cp >= 0x2934u && cp <= 0x2935u) || (cp >= 0x2B05u && cp <= 0x2B07u) ||
      (cp >= 0x2B1Bu && cp <= 0x2B1Cu) || cp == 0x2B50u || cp == 0x2B55u || cp == 0x3030u ||
      cp == 0x303Du || cp == 0x3297u || cp == 0x3299u || (cp >= 0x1F000u && cp <= 0x1FAFFu)) {
    return GraphemeBreakClass::ExtendedPictographic;
  }

  return GraphemeBreakClass::Other;
}

struct GraphemeBreakState {
  bool has_prev = false;
  GraphemeBreakClass prev = GraphemeBreakClass::Other;
  int ext_pic_state = 0;  // 0: none, 1: ExtPic Extend*, 2: ExtPic Extend* ZWJ
  bool ri_odd = false;

  bool ShouldBreakBefore(uint32_t cp) {
    const GraphemeBreakClass curr = ClassifyGraphemeCodePoint(cp);
    if (!has_prev) {
      has_prev = true;
      prev = curr;
      ext_pic_state = (curr == GraphemeBreakClass::ExtendedPictographic) ? 1 : 0;
      ri_odd = (curr == GraphemeBreakClass::RegionalIndicator);
      return false;
    }

    bool do_break = true;
    // GB3: CR x LF
    if (prev == GraphemeBreakClass::CR && curr == GraphemeBreakClass::LF) {
      do_break = false;
    } else if (prev == GraphemeBreakClass::Control || prev == GraphemeBreakClass::CR ||
               prev == GraphemeBreakClass::LF || curr == GraphemeBreakClass::Control ||
               curr == GraphemeBreakClass::CR || curr == GraphemeBreakClass::LF) {
      // GB4 & GB5
      do_break = true;
    } else if (prev == GraphemeBreakClass::L &&
               (curr == GraphemeBreakClass::L || curr == GraphemeBreakClass::V ||
                curr == GraphemeBreakClass::LV || curr == GraphemeBreakClass::LVT)) {
      // GB6
      do_break = false;
    } else if ((prev == GraphemeBreakClass::LV || prev == GraphemeBreakClass::V) &&
               (curr == GraphemeBreakClass::V || curr == GraphemeBreakClass::T)) {
      // GB7
      do_break = false;
    } else if ((prev == GraphemeBreakClass::LVT || prev == GraphemeBreakClass::T) &&
               curr == GraphemeBreakClass::T) {
      // GB8
      do_break = false;
    } else if (curr == GraphemeBreakClass::Extend || curr == GraphemeBreakClass::ZWJ) {
      // GB9
      do_break = false;
    } else if (curr == GraphemeBreakClass::SpacingMark) {
      // GB9a
      do_break = false;
    } else if (prev == GraphemeBreakClass::Prepend) {
      // GB9b
      do_break = false;
    } else if (ext_pic_state == 2 && curr == GraphemeBreakClass::ExtendedPictographic) {
      // GB11: ExtPic Extend* ZWJ x ExtPic
      do_break = false;
    } else if (prev == GraphemeBreakClass::RegionalIndicator &&
               curr == GraphemeBreakClass::RegionalIndicator && ri_odd) {
      // GB12 & GB13: pair Regional Indicators
      do_break = false;
    }

    // Advance state machines.
    if (curr == GraphemeBreakClass::ExtendedPictographic) {
      ext_pic_state = 1;
    } else if (ext_pic_state == 1 && curr == GraphemeBreakClass::Extend) {
      ext_pic_state = 1;
    } else if (ext_pic_state == 1 && curr == GraphemeBreakClass::ZWJ) {
      ext_pic_state = 2;
    } else {
      ext_pic_state = 0;
    }

    if (curr == GraphemeBreakClass::RegionalIndicator) {
      ri_odd = do_break ? true : !ri_odd;
    } else {
      ri_odd = false;
    }

    prev = curr;
    return do_break;
  }
};

uint32_t DecodeUtf8At(const std::string& text, size_t& index) {
  const auto b0 = static_cast<unsigned char>(text[index]);
  if (b0 < 0x80u) {
    ++index;
    return b0;
  }
  auto byte_at = [&](size_t off) -> unsigned char {
    return (index + off < text.size()) ? static_cast<unsigned char>(text[index + off]) : 0u;
  };
  if ((b0 & 0xE0u) == 0xC0u && index + 1 < text.size()) {
    const unsigned char b1 = byte_at(1);
    if ((b1 & 0xC0u) == 0x80u) {
      index += 2;
      return ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
    }
  } else if ((b0 & 0xF0u) == 0xE0u && index + 2 < text.size()) {
    const unsigned char b1 = byte_at(1);
    const unsigned char b2 = byte_at(2);
    if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
      index += 3;
      return ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
    }
  } else if ((b0 & 0xF8u) == 0xF0u && index + 3 < text.size()) {
    const unsigned char b1 = byte_at(1);
    const unsigned char b2 = byte_at(2);
    const unsigned char b3 = byte_at(3);
    if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
      index += 4;
      return ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
    }
  }
  ++index;
  return 0xFFFDu;
}

bool IsAsciiWhitespaceCluster(const std::string& text, size_t start, size_t end) {
  return end == start + 1 && (text[start] == ' ' || text[start] == '\t');
}

bool IsCjkOrBreakableCluster(const std::string& text, size_t start, size_t end) {
  if (start >= end) return false;
  size_t idx = start;
  const uint32_t cp = DecodeUtf8At(text, idx);
  return (cp >= 0x2E80u && cp <= 0xA4CFu) || (cp >= 0xAC00u && cp <= 0xD7A3u) ||
         (cp >= 0xF900u && cp <= 0xFAFFu) || (cp >= 0xFE30u && cp <= 0xFE4Fu) ||
         (cp >= 0xFF00u && cp <= 0xFF60u) || (cp >= 0x20000u && cp <= 0x2FFFDu);
}

std::string TrimTrailingAsciiSpaces(const std::string& s) {
  size_t end = s.size();
  while (end > 0 && (s[end - 1] == ' ' || s[end - 1] == '\t')) {
    --end;
  }
  return s.substr(0, end);
}

std::string TrimLeadingAsciiSpaces(const std::string& s) {
  size_t start = 0;
  while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) {
    ++start;
  }
  return s.substr(start);
}

std::vector<std::string> SplitParagraphs(const std::string& text) {
  std::vector<std::string> paragraphs;
  size_t start = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\r' || text[i] == '\n') {
      paragraphs.push_back(text.substr(start, i - start));
      if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
        ++i;
      }
      start = i + 1;
    }
  }
  paragraphs.push_back(text.substr(start));
  return paragraphs;
}

TextTruncationResult TruncateMiddlePartsUtf8(
    const std::string& head_text,
    const std::string& tail_text,
    bool same_string,
    double max_width,
    const std::function<double(const std::string&)>& measure_width) {
  const auto head_bounds = SegmentGraphemeClustersUtf8(head_text);
  const auto tail_bounds = same_string ? head_bounds : SegmentGraphemeClustersUtf8(tail_text);
  const size_t n_head = head_bounds.size() > 0 ? head_bounds.size() - 1 : 0;
  const size_t n_tail = tail_bounds.size() > 0 ? tail_bounds.size() - 1 : 0;

  auto head_part = [&](size_t l) -> std::string {
    if (l == 0) return "";
    size_t trimmed_l = l;
    while (trimmed_l > 1 &&
           IsAsciiWhitespaceCluster(head_text, head_bounds[trimmed_l - 1], head_bounds[trimmed_l])) {
      --trimmed_l;
    }
    return head_text.substr(0, head_bounds[trimmed_l]);
  };
  auto tail_part = [&](size_t r) -> std::string {
    if (r == 0) return "";
    size_t start = n_tail - r;
    while (start + 1 < n_tail &&
           IsAsciiWhitespaceCluster(tail_text, tail_bounds[start], tail_bounds[start + 1])) {
      ++start;
    }
    return tail_text.substr(tail_bounds[start]);
  };
  auto make_cand = [&](size_t l, size_t r) -> std::string {
    return head_part(l) + kEllipsisUtf8 + tail_part(r);
  };

  if (max_width <= 0.0) {
    if (!same_string) {
      return {make_cand(n_head, n_tail), true};
    }
    if (n_head <= 1) {
      return {kEllipsisUtf8, true};
    }
    if (n_head == 2) {
      return {make_cand(1, 0), true};
    }
    const size_t l = n_head / 2;
    const size_t r = (n_head - 1) - l;
    return {make_cand(l, r), true};
  }

  const double ell_w = measure_width(kEllipsisUtf8);
  if (ell_w > max_width + kFitTolerance) {
    return {kEllipsisUtf8, true};
  }

  if (!same_string) {
    const std::string full_pair = make_cand(n_head, n_tail);
    if (measure_width(full_pair) <= max_width + kFitTolerance) {
      return {full_pair, true};
    }
  }

  const bool can_have_both = same_string ? (n_head >= 3) : (n_head >= 1 && n_tail >= 1);
  if (can_have_both && measure_width(make_cand(1, 1)) <= max_width + kFitTolerance) {
    const size_t max_l = same_string ? (n_head - 2) : n_head;
    const double half_budget = std::max(0.0, (max_width - ell_w) * 0.5);

    // Pick initial balanced left count near half the remaining width.
    size_t lo = 1;
    size_t hi = max_l;
    while (lo < hi) {
      const size_t mid = lo + (hi - lo + 1) / 2;
      if (measure_width(head_part(mid)) <= half_budget + kFitTolerance) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    size_t left = lo;

    // Ensure at least 1 trailing cluster fits alongside `left`.
    while (left > 1 && measure_width(make_cand(left, 1)) > max_width + kFitTolerance) {
      --left;
    }

    auto max_r_for = [&](size_t l) -> size_t {
      return same_string ? (n_head > l + 1 ? n_head - l - 1 : 0) : n_tail;
    };

    size_t r_lo = 1;
    size_t r_hi = max_r_for(left);
    while (r_lo < r_hi) {
      const size_t mid = r_lo + (r_hi - r_lo + 1) / 2;
      if (measure_width(make_cand(left, mid)) <= max_width + kFitTolerance) {
        r_lo = mid;
      } else {
        r_hi = mid - 1;
      }
    }
    size_t right = r_lo;

    // Greedily fill remaining space, preferring the visually narrower side so
    // mixed CJK/Latin strings remain balanced around the ellipsis.
    for (;;) {
      const bool can_l =
          same_string ? (left + right + 1 < n_head) : (left < n_head);
      const bool can_r =
          same_string ? (left + right + 1 < n_tail) : (right < n_tail);
      if (!can_l && !can_r) break;

      const double lw = measure_width(head_part(left));
      const double rw = measure_width(tail_part(right));
      const bool prefer_left = (can_l && (!can_r || lw <= rw));

      bool grew = false;
      if (prefer_left) {
        if (measure_width(make_cand(left + 1, right)) <= max_width + kFitTolerance) {
          ++left;
          grew = true;
        } else if (can_r &&
                   measure_width(make_cand(left, right + 1)) <= max_width + kFitTolerance) {
          ++right;
          grew = true;
        }
      } else {
        if (measure_width(make_cand(left, right + 1)) <= max_width + kFitTolerance) {
          ++right;
          grew = true;
        } else if (can_l &&
                   measure_width(make_cand(left + 1, right)) <= max_width + kFitTolerance) {
          ++left;
          grew = true;
        }
      }
      if (!grew) break;
    }

    return {make_cand(left, right), true};
  }

  // Not enough width for both sides plus ellipsis: degrade cleanly to head+ellipsis
  // (or bare ellipsis if even 1 cluster + ellipsis exceeds max_width).
  return TruncateSingleLineUtf8(head_text, max_width, TextTruncationMode::Tail, true,
                                measure_width);
}

struct WrappedLineStep {
  std::string line;
  size_t next_byte = 0;
  bool finished = false;
};

WrappedLineStep TakeWrappedLine(
    const std::string& para,
    size_t start_byte,
    double max_width,
    const std::function<double(const std::string&)>& measure_width) {
  if (start_byte >= para.size()) {
    return {"", para.size(), true};
  }
  const std::string rest = para.substr(start_byte);
  if (max_width <= 0.0 || measure_width(rest) <= max_width + kFitTolerance) {
    return {rest, para.size(), true};
  }

  const auto bounds = SegmentGraphemeClustersUtf8(rest);
  const size_t n = bounds.size() > 0 ? bounds.size() - 1 : 0;
  if (n == 0) {
    return {"", para.size(), true};
  }

  size_t lo = 0;
  size_t hi = n;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo + 1) / 2;
    if (measure_width(rest.substr(0, bounds[mid])) <= max_width + kFitTolerance) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  size_t cut = std::max<size_t>(1, lo);

  // Word-wrap refinement (matches WORD_CHAR): when cutting inside a non-CJK
  // word, backtrack to the nearest whitespace boundary if one exists on this line.
  size_t next_cluster = cut;
  if (cut < n && !IsAsciiWhitespaceCluster(rest, bounds[cut], bounds[cut + 1]) &&
      !IsCjkOrBreakableCluster(rest, bounds[cut], bounds[cut + 1]) &&
      !IsCjkOrBreakableCluster(rest, bounds[cut - 1], bounds[cut])) {
    size_t ws = cut;
    while (ws > 0 && !IsAsciiWhitespaceCluster(rest, bounds[ws - 1], bounds[ws])) {
      --ws;
    }
    if (ws > 0) {
      cut = ws;
      next_cluster = ws;
    }
  }

  // Trim trailing spaces on the wrapped line and skip spaces starting the next line.
  size_t line_end = cut;
  while (line_end > 0 &&
         IsAsciiWhitespaceCluster(rest, bounds[line_end - 1], bounds[line_end])) {
    --line_end;
  }
  while (next_cluster < n &&
         IsAsciiWhitespaceCluster(rest, bounds[next_cluster], bounds[next_cluster + 1])) {
    ++next_cluster;
  }

  const size_t next_byte = start_byte + bounds[next_cluster];
  return {rest.substr(0, bounds[line_end]), next_byte, next_byte >= para.size()};
}

}  // namespace

std::vector<Rectangle> ComputeStackLayout(ViewLayout layout, Size container, EdgeInsets padding,
                                          double spacing, const std::vector<LayoutChild>& children) {
  std::vector<Rectangle> frames(children.size(), Rectangle{0.0, 0.0, 0.0, 0.0});
  if (layout == ViewLayout::Absolute) {
    return frames;
  }
  const bool row = layout == ViewLayout::Row;

  // Work in main / cross terms and convert back at the end.
  const double main_extent = NonNegative(
      (row ? container.width - padding.left - padding.right
           : container.height - padding.top - padding.bottom));
  const double cross_extent = NonNegative(
      (row ? container.height - padding.top - padding.bottom
           : container.width - padding.left - padding.right));
  const double main_start = row ? padding.left : padding.top;
  const double cross_start = row ? padding.top : padding.left;

  auto main_of = [&](Size size) { return row ? size.width : size.height; };
  auto cross_of = [&](Size size) { return row ? size.height : size.width; };
  auto natural_main = [&](const LayoutChild& child) {
    return Natural(main_of(child.preferred), main_of(child.intrinsic));
  };
  auto natural_cross = [&](const LayoutChild& child) {
    return Natural(cross_of(child.preferred), cross_of(child.intrinsic));
  };

  size_t visible_count = 0;
  double fixed_total = 0.0;
  double flex_total = 0.0;
  for (const auto& child : children) {
    if (!child.visible) {
      continue;
    }
    ++visible_count;
    if (child.flex > 0.0) {
      flex_total += child.flex;
    } else {
      fixed_total += natural_main(child);
    }
  }
  const double gaps = visible_count > 1 ? spacing * static_cast<double>(visible_count - 1) : 0.0;
  const double leftover = NonNegative(main_extent - fixed_total - gaps);

  double cursor = main_start;
  bool first = true;
  for (size_t i = 0; i < children.size(); ++i) {
    const auto& child = children[i];
    if (!child.visible) {
      continue;
    }
    if (!first) {
      cursor += spacing;
    }
    first = false;

    const double main_size = child.flex > 0.0 ? leftover * (child.flex / flex_total)
                                              : natural_main(child);
    double cross_size = cross_extent;
    double cross_pos = cross_start;
    if (child.alignment != ViewAlignment::Stretch) {
      cross_size = std::min(natural_cross(child), cross_extent);
      switch (child.alignment) {
        case ViewAlignment::Center:
          cross_pos = cross_start + (cross_extent - cross_size) / 2.0;
          break;
        case ViewAlignment::End:
          cross_pos = cross_start + cross_extent - cross_size;
          break;
        case ViewAlignment::Start:
        case ViewAlignment::Stretch:
          break;
      }
    }

    frames[i] = row ? Rectangle{cursor, cross_pos, main_size, cross_size}
                    : Rectangle{cross_pos, cursor, cross_size, main_size};
    cursor += main_size;
  }
  return frames;
}

Size ComputeStackContentSize(ViewLayout layout, EdgeInsets padding, double spacing,
                             const std::vector<LayoutChild>& children) {
  if (layout == ViewLayout::Absolute) {
    return Size{0.0, 0.0};
  }
  const bool row = layout == ViewLayout::Row;
  double main_total = 0.0;
  double cross_max = 0.0;
  size_t visible_count = 0;
  for (const auto& child : children) {
    if (!child.visible) {
      continue;
    }
    ++visible_count;
    const double width = Natural(child.preferred.width, child.intrinsic.width);
    const double height = Natural(child.preferred.height, child.intrinsic.height);
    main_total += row ? width : height;
    cross_max = std::max(cross_max, row ? height : width);
  }
  if (visible_count > 1) {
    main_total += spacing * static_cast<double>(visible_count - 1);
  }
  const double horizontal = padding.left + padding.right;
  const double vertical = padding.top + padding.bottom;
  return row ? Size{main_total + horizontal, cross_max + vertical}
             : Size{cross_max + horizontal, main_total + vertical};
}

TextTruncationMode NormalizeTextTruncationMode(TextTruncationMode mode) {
  switch (mode) {
    case TextTruncationMode::Tail:
    case TextTruncationMode::Head:
    case TextTruncationMode::Middle:
    case TextTruncationMode::None:
      return mode;
    default:
      return TextTruncationMode::Tail;
  }
}

bool TextContainsNewline(const std::string& text) {
  return text.find('\n') != std::string::npos || text.find('\r') != std::string::npos;
}

std::vector<size_t> SegmentGraphemeClustersUtf8(const std::string& utf8) {
  std::vector<size_t> boundaries;
  boundaries.push_back(0);
  if (utf8.empty()) {
    return boundaries;
  }
  GraphemeBreakState state;
  size_t index = 0;
  while (index < utf8.size()) {
    const size_t cp_start = index;
    const uint32_t cp = DecodeUtf8At(utf8, index);
    if (state.ShouldBreakBefore(cp)) {
      boundaries.push_back(cp_start);
    }
  }
  boundaries.push_back(utf8.size());
  return boundaries;
}

std::vector<size_t> SegmentGraphemeClustersUtf16(const std::u16string& utf16) {
  std::vector<size_t> boundaries;
  boundaries.push_back(0);
  if (utf16.empty()) {
    return boundaries;
  }
  GraphemeBreakState state;
  size_t index = 0;
  while (index < utf16.size()) {
    const size_t cp_start = index;
    uint32_t cp = static_cast<uint32_t>(utf16[index++]);
    if (cp >= 0xD800u && cp <= 0xDBFFu && index < utf16.size()) {
      const uint32_t low = static_cast<uint32_t>(utf16[index]);
      if (low >= 0xDC00u && low <= 0xDFFFu) {
        ++index;
        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
      }
    }
    if (state.ShouldBreakBefore(cp)) {
      boundaries.push_back(cp_start);
    }
  }
  boundaries.push_back(utf16.size());
  return boundaries;
}

std::vector<size_t> SegmentGraphemeClustersWide(const std::wstring& wide) {
  std::vector<size_t> boundaries;
  boundaries.push_back(0);
  if (wide.empty()) {
    return boundaries;
  }
  GraphemeBreakState state;
  size_t index = 0;
  while (index < wide.size()) {
    const size_t cp_start = index;
    uint32_t cp = static_cast<uint32_t>(wide[index++]);
    if (sizeof(wchar_t) == 2 && cp >= 0xD800u && cp <= 0xDBFFu && index < wide.size()) {
      const uint32_t low = static_cast<uint32_t>(wide[index]);
      if (low >= 0xDC00u && low <= 0xDFFFu) {
        ++index;
        cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
      }
    }
    if (state.ShouldBreakBefore(cp)) {
      boundaries.push_back(cp_start);
    }
  }
  boundaries.push_back(wide.size());
  return boundaries;
}

TextTruncationResult TruncateSingleLineUtf8(
    const std::string& text,
    double max_width,
    TextTruncationMode mode,
    bool force_ellipsis,
    const std::function<double(const std::string&)>& measure_width) {
  mode = NormalizeTextTruncationMode(mode);
  if (text.empty()) {
    return {"", false};
  }
  if (!std::isfinite(max_width) || max_width < 0.0) {
    max_width = 0.0;
  }

  if (!force_ellipsis && (max_width <= 0.0 || measure_width(text) <= max_width + kFitTolerance)) {
    return {text, false};
  }

  const auto bounds = SegmentGraphemeClustersUtf8(text);
  const size_t n = bounds.size() > 0 ? bounds.size() - 1 : 0;

  if (mode == TextTruncationMode::None) {
    if (max_width <= 0.0) {
      return {text, force_ellipsis};
    }
    size_t lo = 0;
    size_t hi = n;
    while (lo < hi) {
      const size_t mid = lo + (hi - lo + 1) / 2;
      if (measure_width(text.substr(0, bounds[mid])) <= max_width + kFitTolerance) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    return {text.substr(0, bounds[lo]), true};
  }

  if (mode == TextTruncationMode::Middle) {
    return TruncateMiddlePartsUtf8(text, text, /*same_string=*/true, max_width, measure_width);
  }

  if (max_width <= 0.0) {
    if (mode == TextTruncationMode::Head) {
      return {std::string(kEllipsisUtf8) + TrimLeadingAsciiSpaces(text), true};
    }
    return {TrimTrailingAsciiSpaces(text) + kEllipsisUtf8, true};
  }

  const double ell_w = measure_width(kEllipsisUtf8);
  if (ell_w > max_width + kFitTolerance) {
    return {kEllipsisUtf8, true};
  }

  if (mode == TextTruncationMode::Tail) {
    auto candidate = [&](size_t k) -> std::string {
      size_t trimmed = k;
      while (trimmed > 0 &&
             IsAsciiWhitespaceCluster(text, bounds[trimmed - 1], bounds[trimmed])) {
        --trimmed;
      }
      return text.substr(0, bounds[trimmed]) + kEllipsisUtf8;
    };
    const size_t max_k = force_ellipsis ? n : (n > 0 ? n - 1 : 0);
    size_t lo = 0;
    size_t hi = max_k;
    while (lo < hi) {
      const size_t mid = lo + (hi - lo + 1) / 2;
      if (measure_width(candidate(mid)) <= max_width + kFitTolerance) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    while (lo > 0 && measure_width(candidate(lo)) > max_width + kFitTolerance) {
      --lo;
    }
    return {candidate(lo), true};
  }

  // Head truncation: `…suffix`.
  auto candidate = [&](size_t suffix_count) -> std::string {
    size_t start = n - suffix_count;
    while (start < n && IsAsciiWhitespaceCluster(text, bounds[start], bounds[start + 1])) {
      ++start;
    }
    return std::string(kEllipsisUtf8) + text.substr(bounds[start]);
  };
  const size_t max_s = force_ellipsis ? n : (n > 0 ? n - 1 : 0);
  size_t lo = 0;
  size_t hi = max_s;
  while (lo < hi) {
    const size_t mid = lo + (hi - lo + 1) / 2;
    if (measure_width(candidate(mid)) <= max_width + kFitTolerance) {
      lo = mid;
    } else {
      hi = mid - 1;
    }
  }
  while (lo > 0 && measure_width(candidate(lo)) > max_width + kFitTolerance) {
    --lo;
  }
  return {candidate(lo), true};
}

TextTruncationResult TruncateMultilineUtf8(
    const std::string& text,
    double max_width,
    int line_limit,
    TextTruncationMode mode,
    const std::function<double(const std::string&)>& measure_width) {
  mode = NormalizeTextTruncationMode(mode);
  if (text.empty() || line_limit <= 0) {
    return {text, false};
  }
  if (!std::isfinite(max_width) || max_width < 0.0) {
    max_width = 0.0;
  }

  const auto paragraphs = SplitParagraphs(text);
  auto truncate_multiparagraph_tail_line = [&](const std::string& first_part,
                                               size_t first_para_idx) -> TextTruncationResult {
    // Find the last non-empty paragraph after `first_para_idx`.
    std::string last_part;
    for (size_t i = paragraphs.size(); i-- > first_para_idx + 1;) {
      if (!paragraphs[i].empty()) {
        last_part = paragraphs[i];
        break;
      }
    }
    switch (mode) {
      case TextTruncationMode::None: {
        if (max_width > 0.0) {
          auto clipped = TruncateSingleLineUtf8(first_part, max_width, TextTruncationMode::None,
                                                false, measure_width);
          return {clipped.text, true};
        }
        return {first_part, true};
      }
      case TextTruncationMode::Tail:
        return TruncateSingleLineUtf8(first_part, max_width, TextTruncationMode::Tail,
                                      /*force_ellipsis=*/true, measure_width);
      case TextTruncationMode::Head: {
        const std::string& target = !last_part.empty() ? last_part : first_part;
        return TruncateSingleLineUtf8(target, max_width, TextTruncationMode::Head,
                                      /*force_ellipsis=*/true, measure_width);
      }
      case TextTruncationMode::Middle: {
        if (last_part.empty()) {
          return TruncateSingleLineUtf8(first_part, max_width, TextTruncationMode::Middle,
                                        /*force_ellipsis=*/true, measure_width);
        }
        return TruncateMiddlePartsUtf8(first_part, last_part, /*same_string=*/false, max_width,
                                       measure_width);
      }
    }
    return {first_part, true};
  };

  if (line_limit == 1) {
    if (paragraphs.size() == 1) {
      auto res = TruncateSingleLineUtf8(paragraphs[0], max_width, mode, /*force_ellipsis=*/false,
                                        measure_width);
      if (!res.truncated) {
        return {text, false};
      }
      return res;
    }
    return truncate_multiparagraph_tail_line(paragraphs[0], 0);
  }

  std::vector<std::string> prefix_lines;
  prefix_lines.reserve(static_cast<size_t>(line_limit));
  size_t para_idx = 0;
  size_t pos = 0;

  while (prefix_lines.size() < static_cast<size_t>(line_limit - 1) &&
         para_idx < paragraphs.size()) {
    const std::string& para = paragraphs[para_idx];
    if (max_width <= 0.0 || para.empty()) {
      prefix_lines.push_back(para);
      ++para_idx;
      pos = 0;
    } else {
      const auto step = TakeWrappedLine(para, pos, max_width, measure_width);
      prefix_lines.push_back(step.line);
      if (step.finished) {
        ++para_idx;
        pos = 0;
      } else {
        pos = step.next_byte;
      }
    }
  }

  // Everything fit in strictly fewer than `line_limit` lines.
  if (para_idx >= paragraphs.size()) {
    return {text, false};
  }

  const std::string rem_first = paragraphs[para_idx].substr(pos);
  // Check whether the remaining content fits completely on the final line.
  if (para_idx + 1 == paragraphs.size() &&
      (max_width <= 0.0 || measure_width(rem_first) <= max_width + kFitTolerance)) {
    return {text, false};
  }

  TextTruncationResult final_line;
  if (para_idx + 1 < paragraphs.size()) {
    final_line = truncate_multiparagraph_tail_line(rem_first, para_idx);
  } else {
    final_line = TruncateSingleLineUtf8(rem_first, max_width, mode, /*force_ellipsis=*/false,
                                        measure_width);
  }

  std::string out;
  for (const auto& line : prefix_lines) {
    out += line;
    out.push_back('\n');
  }
  out += final_line.text;
  return {out, true};
}

}  // namespace nativeapi
