#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/view_layout.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using nativeapi::NormalizeTextTruncationMode;
using nativeapi::SegmentGraphemeClustersUtf16;
using nativeapi::SegmentGraphemeClustersUtf8;
using nativeapi::SegmentGraphemeClustersWide;
using nativeapi::Size;
using nativeapi::TextContainsNewline;
using nativeapi::TextMeasureOptions;
using nativeapi::TextTruncationMode;
using nativeapi::TextTruncationResult;
using nativeapi::TruncateMultilineUtf8;
using nativeapi::TruncateSingleLineUtf8;
using nativeapi::View;

namespace {

constexpr const char* kEllipsis = "\xE2\x80\xA6";

bool StartsWith(const std::string& s, const std::string& prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Validates that `s` is strictly well-formed UTF-8 (no split multibyte sequences).
bool IsValidUtf8(const std::string& s) {
  size_t i = 0;
  while (i < s.size()) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80u) {
      ++i;
    } else if ((b0 & 0xE0u) == 0xC0u) {
      if (i + 1 >= s.size()) return false;
      const auto b1 = static_cast<unsigned char>(s[i + 1]);
      if ((b1 & 0xC0u) != 0x80u) return false;
      const uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
      if (cp < 0x80u) return false;
      i += 2;
    } else if ((b0 & 0xF0u) == 0xE0u) {
      if (i + 2 >= s.size()) return false;
      const auto b1 = static_cast<unsigned char>(s[i + 1]);
      const auto b2 = static_cast<unsigned char>(s[i + 2]);
      if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return false;
      const uint32_t cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
      if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
      i += 3;
    } else if ((b0 & 0xF8u) == 0xF0u) {
      if (i + 3 >= s.size()) return false;
      const auto b1 = static_cast<unsigned char>(s[i + 1]);
      const auto b2 = static_cast<unsigned char>(s[i + 2]);
      const auto b3 = static_cast<unsigned char>(s[i + 3]);
      if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) return false;
      const uint32_t cp =
          ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
      if (cp < 0x10000u || cp > 0x10FFFFu) return false;
      i += 4;
    } else {
      return false;
    }
  }
  return true;
}

// Deterministic width model in logical points (proportional ASCII, wide CJK/Emoji).
double DeterministicWidth(const std::string& text) {
  const auto bounds = SegmentGraphemeClustersUtf8(text);
  double total = 0.0;
  for (size_t i = 0; i + 1 < bounds.size(); ++i) {
    const std::string cluster = text.substr(bounds[i], bounds[i + 1] - bounds[i]);
    if (cluster == kEllipsis) {
      total += 10.0;
    } else if (cluster == " ") {
      total += 4.0;
    } else if (cluster.size() == 1) {
      const char c = cluster[0];
      if (c == 'i' || c == 'l' || c == 'I' || c == '.' || c == ',') {
        total += 4.0;
      } else if (c == 'm' || c == 'w' || c == 'M' || c == 'W') {
        total += 10.0;
      } else {
        total += 7.0;
      }
    } else {
      // Combining ASCII base (e.g. e + U+0301) stays narrow; CJK & Emoji are wide.
      const auto first = static_cast<unsigned char>(cluster[0]);
      total += first < 0x80u ? 7.0 : 13.0;
    }
  }
  return total;
}

std::vector<std::string> ExtractClusters(const std::string& text) {
  const auto bounds = SegmentGraphemeClustersUtf8(text);
  std::vector<std::string> out;
  for (size_t i = 0; i + 1 < bounds.size(); ++i) {
    out.push_back(text.substr(bounds[i], bounds[i + 1] - bounds[i]));
  }
  return out;
}

}  // namespace

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::cerr << "FAIL: " << what << std::endl;
      ++failures;
    }
  };

  // 1. Enum normalization and defaults.
  check(static_cast<int>(TextTruncationMode::Tail) == 0, "Tail is default enum value 0");
  check(NormalizeTextTruncationMode(TextTruncationMode::Tail) == TextTruncationMode::Tail,
        "normalize Tail");
  check(NormalizeTextTruncationMode(TextTruncationMode::Head) == TextTruncationMode::Head,
        "normalize Head");
  check(NormalizeTextTruncationMode(TextTruncationMode::Middle) == TextTruncationMode::Middle,
        "normalize Middle");
  check(NormalizeTextTruncationMode(TextTruncationMode::None) == TextTruncationMode::None,
        "normalize None");
  check(NormalizeTextTruncationMode(static_cast<TextTruncationMode>(99)) ==
            TextTruncationMode::Tail,
        "out-of-range truncation mode normalizes to Tail");
  check(TextContainsNewline("a\nb") && TextContainsNewline("a\rb") && !TextContainsNewline("ab"),
        "TextContainsNewline");

  // 2. UAX #29 Extended Grapheme Cluster segmentation.
  check(SegmentGraphemeClustersUtf8("").size() == 1, "empty UTF-8 cluster boundaries");
  check(ExtractClusters("abc").size() == 3, "ASCII clusters");
  check(ExtractClusters("a\r\nb").size() == 3, "CRLF stays one cluster");

  // Combining marks (NFD accented characters).
  {
    const std::string nfd = "Cafe\xCC\x81 a\xCC\x88\xCC\x81";
    const auto clusters = ExtractClusters(nfd);
    check(clusters.size() == 6 && clusters[3] == "e\xCC\x81" && clusters[5] == "a\xCC\x88\xCC\x81",
          "combining marks stay attached to base characters");
  }

  // Emoji ZWJ sequences, skin-tone modifiers, keycaps, flags, and tag sequences.
  {
    const std::string family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D"
                               "\xF0\x9F\x91\xA7\xE2\x80\x8D\xF0\x9F\x91\xA6";
    const std::string wave_tone = "\xF0\x9F\x91\x8B\xF0\x9F\x8F\xBD";
    const std::string keycap = "1\xEF\xB8\x8F\xE2\x83\xA3";
    const std::string flag_us = "\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8";
    const std::string flag_jp = "\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5";
    const std::string rainbow_flag = "\xF0\x9F\x8F\xB3\xEF\xB8\x8F\xE2\x80\x8D\xF0\x9F\x8C\x88";
    const std::string england_flag =
        "\xF0\x9F\x8F\xB4\xF3\xA0\x81\xA7\xF3\xA0\x81\xA2\xF3\xA0\x81\xA5"
        "\xF3\xA0\x81\xAE\xF3\xA0\x81\xA7\xF3\xA0\x81\xBF";
    const std::string combined =
        family + wave_tone + keycap + flag_us + flag_jp + rainbow_flag + england_flag;
    const auto clusters = ExtractClusters(combined);
    check(clusters.size() == 7 && clusters[0] == family && clusters[1] == wave_tone &&
              clusters[2] == keycap && clusters[3] == flag_us && clusters[4] == flag_jp &&
              clusters[5] == rainbow_flag && clusters[6] == england_flag,
          "Emoji ZWJ, skin tone, keycap, paired flags, rainbow flag, and tag sequence stay intact");
  }

  // UTF-16 surrogate pairs and wide cluster boundaries.
  {
    const std::u16string utf16 = u"\U0001F600e\u0301\U0001D11E";
    const auto b16 = SegmentGraphemeClustersUtf16(utf16);
    check(b16.size() == 4 && b16[0] == 0 && b16[1] == 2 && b16[2] == 4 && b16[3] == 6,
          "UTF-16 surrogate pairs and combining marks are never split");
    const std::wstring wide = L"A\u0301B";
    const auto bw = SegmentGraphemeClustersWide(wide);
    check(bw.size() == 3 && bw[0] == 0 && bw[1] == 2 && bw[2] == 3,
          "Wide string combining mark stays attached");
  }

  // 3. Single-line truncation modes on the canonical #233 sample.
  {
    const std::string sample = "Alpha beta gamma delta 18";
    const double full_w = DeterministicWidth(sample);

    // Exact fit: NO ellipsis in any mode.
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      const auto exact = TruncateSingleLineUtf8(sample, full_w, mode, false, DeterministicWidth);
      check(!exact.truncated && exact.text == sample, "exact fit produces no spurious ellipsis");
    }

    // Overflow at 124pt.
    const double narrow_w = 124.0;
    const auto tail = TruncateSingleLineUtf8(sample, narrow_w, TextTruncationMode::Tail, false,
                                             DeterministicWidth);
    check(tail.truncated && StartsWith(tail.text, "Alpha") && EndsWith(tail.text, kEllipsis) &&
              DeterministicWidth(tail.text) <= narrow_w + 1e-3,
          "single-line Tail keeps head and ends with ellipsis within width");

    const auto head = TruncateSingleLineUtf8(sample, narrow_w, TextTruncationMode::Head, false,
                                             DeterministicWidth);
    check(head.truncated && StartsWith(head.text, kEllipsis) && EndsWith(head.text, "18") &&
              DeterministicWidth(head.text) <= narrow_w + 1e-3,
          "single-line Head starts with ellipsis and keeps tail within width");

    const auto middle = TruncateSingleLineUtf8(sample, narrow_w, TextTruncationMode::Middle, false,
                                               DeterministicWidth);
    const size_t ell_pos = middle.text.find(kEllipsis);
    check(middle.truncated && ell_pos != std::string::npos && ell_pos > 0 &&
              ell_pos + std::string(kEllipsis).size() < middle.text.size() &&
              StartsWith(middle.text, "Alpha") && EndsWith(middle.text, "18") &&
              DeterministicWidth(middle.text) <= narrow_w + 1e-3,
          "single-line Middle preserves both head and tail around ellipsis");

    const auto none = TruncateSingleLineUtf8(sample, narrow_w, TextTruncationMode::None, false,
                                             DeterministicWidth);
    check(none.truncated && none.text.find(kEllipsis) == std::string::npos &&
              StartsWith(none.text, "Alpha") && DeterministicWidth(none.text) <= narrow_w + 1e-3,
          "single-line None clips without ellipsis");
  }

  // 4. Multi-line truncation on `Pack one two three four five six seven eight` (line_limit = 2).
  {
    const std::string pack = "Pack one two three four five six seven eight";
    const double narrow_w = 124.0;

    auto second_line = [](const std::string& s) -> std::string {
      const size_t nl = s.find('\n');
      return nl == std::string::npos ? "" : s.substr(nl + 1);
    };

    const auto tail2 =
        TruncateMultilineUtf8(pack, narrow_w, 2, TextTruncationMode::Tail, DeterministicWidth);
    check(tail2.truncated && StartsWith(tail2.text, "Pack ") &&
              EndsWith(second_line(tail2.text), kEllipsis) &&
              DeterministicWidth(second_line(tail2.text)) <= narrow_w + 1e-3,
          "2-line Tail ellipsizes last line");

    const auto head2 =
        TruncateMultilineUtf8(pack, narrow_w, 2, TextTruncationMode::Head, DeterministicWidth);
    check(head2.truncated && StartsWith(head2.text, "Pack ") &&
              StartsWith(second_line(head2.text), kEllipsis) &&
              EndsWith(second_line(head2.text), "eight") &&
              DeterministicWidth(second_line(head2.text)) <= narrow_w + 1e-3,
          "2-line Head ellipsizes start of last line and keeps trailing word");

    const auto mid2 =
        TruncateMultilineUtf8(pack, narrow_w, 2, TextTruncationMode::Middle, DeterministicWidth);
    const std::string mid2_last = second_line(mid2.text);
    const size_t mid2_ell = mid2_last.find(kEllipsis);
    check(mid2.truncated && StartsWith(mid2.text, "Pack ") && mid2_ell != std::string::npos &&
              mid2_ell > 0 && mid2_ell + std::string(kEllipsis).size() < mid2_last.size() &&
              EndsWith(mid2_last, "eight") && DeterministicWidth(mid2_last) <= narrow_w + 1e-3,
          "2-line Middle preserves start and end of overflowing last line");

    const auto none2 =
        TruncateMultilineUtf8(pack, narrow_w, 2, TextTruncationMode::None, DeterministicWidth);
    check(none2.truncated && none2.text.find(kEllipsis) == std::string::npos &&
              !second_line(none2.text).empty(),
          "2-line None stops at line 2 without ellipsis");

    // Wide enough to fit in 2 lines -> NO ellipsis in any mode.
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      const auto fits2 = TruncateMultilineUtf8(pack, 220.0, 2, mode, DeterministicWidth);
      check(!fits2.truncated && fits2.text == pack, "2-line fit has no ellipsis");
    }
  }

  // 5. Explicit newlines: exact fit vs overflow across all 4 modes.
  {
    const std::string two_lines = "Line one\nLine two";
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      const auto exact = TruncateMultilineUtf8(two_lines, 240.0, 2, mode, DeterministicWidth);
      check(!exact.truncated && exact.text == two_lines, "explicit 2-line exact fit has no ellipsis");
    }

    const std::string three_lines = "Line one\nLine two\nLine three";
    const auto nl_tail =
        TruncateMultilineUtf8(three_lines, 240.0, 2, TextTruncationMode::Tail, DeterministicWidth);
    check(nl_tail.truncated && nl_tail.text == std::string("Line one\nLine two") + kEllipsis,
          "explicit 3-line -> 2-line Tail");

    const auto nl_head =
        TruncateMultilineUtf8(three_lines, 240.0, 2, TextTruncationMode::Head, DeterministicWidth);
    check(nl_head.truncated && nl_head.text == std::string("Line one\n") + kEllipsis + "Line three",
          "explicit 3-line -> 2-line Head");

    const auto nl_mid = TruncateMultilineUtf8(three_lines, 240.0, 2, TextTruncationMode::Middle,
                                              DeterministicWidth);
    check(nl_mid.truncated &&
              nl_mid.text == std::string("Line one\nLine two") + kEllipsis + "Line three",
          "explicit 3-line -> 2-line Middle");

    const auto nl_none =
        TruncateMultilineUtf8(three_lines, 240.0, 2, TextTruncationMode::None, DeterministicWidth);
    check(nl_none.truncated && nl_none.text == "Line one\nLine two",
          "explicit 3-line -> 2-line None");
  }

  // 6. Sweep ultra-narrow -> wide widths on complex Unicode, CJK, Emoji, and empty strings.
  {
    const std::vector<std::string> fixtures = {
        "Cafe\xCC\x81 re\xCC\x81sume\xCC\x81 nai\xCC\x88ve",
        "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7\xE2\x80\x8D"
        "\xF0\x9F\x91\xA6 \xF0\x9F\x91\x8B\xF0\x9F\x8F\xBD \xF0\x9F\x87\xBA\xF0\x9F\x87\xB8 "
        "\xF0\x9F\x87\xAF\xF0\x9F\x87\xB5",
        "\xE4\xB8\xAD\xE6\x96\x87\xE6\xA0\x87\xE9\xA2\x98 Alpha beta 18 \xE7\xBB\x93\xE5\xB0\xBE",
    };
    const std::vector<double> widths = {0.5, 4.0, 10.0, 15.0, 25.0, 40.0, 65.0, 100.0, 300.0};

    for (const auto& fixture : fixtures) {
      const auto orig_clusters = ExtractClusters(fixture);
      for (double w : widths) {
        for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                        TextTruncationMode::Middle, TextTruncationMode::None}) {
          const auto r = TruncateSingleLineUtf8(fixture, w, mode, false, DeterministicWidth);
          check(IsValidUtf8(r.text), "truncated output is valid UTF-8");
          // Every non-ellipsis cluster in the result must appear as an intact cluster of fixture.
          for (const auto& c : ExtractClusters(r.text)) {
            if (c == kEllipsis) continue;
            bool found = false;
            for (const auto& oc : orig_clusters) {
              if (oc == c) {
                found = true;
                break;
              }
            }
            check(found, "no grapheme cluster, combining mark, or emoji ZWJ was split");
          }
        }
      }
    }

    // Empty string across all modes & narrow widths.
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      const auto empty_r = TruncateMultilineUtf8("", 4.0, 1, mode, DeterministicWidth);
      check(!empty_r.truncated && empty_r.text.empty(), "empty string stays empty");
    }
  }

  // 7. MeasureTextFallback honours truncation_mode and line_limit consistently.
  {
    TextMeasureOptions opts;
    opts.font_size = 13.0;
    opts.max_width = 124.0;
    opts.line_limit = 1;
    for (TextTruncationMode mode : {TextTruncationMode::Tail, TextTruncationMode::Head,
                                    TextTruncationMode::Middle, TextTruncationMode::None}) {
      opts.truncation_mode = mode;
      const Size s =
          nativeapi::ViewInternal::Impl::MeasureTextFallback("Alpha beta gamma delta 18", opts);
      check(s.width > 0.0 && s.width <= 124.001 && s.height > 0.0,
            "MeasureTextFallback bounded by max_width for all modes");
    }
    opts.truncation_mode = TextTruncationMode::Tail;
    const Size empty_fb = nativeapi::ViewInternal::Impl::MeasureTextFallback("", opts);
    check(empty_fb.width == 0.0 && empty_fb.height == 0.0, "MeasureTextFallback empty is zero");
  }

  if (failures == 0) {
    std::cout << "text_truncation_test: all passed" << std::endl;
  }
  return failures == 0 ? 0 : 1;
}
