#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "foundation/geometry.h"
#include "view.h"

namespace nativeapi {

/// What the layout needs to know about one subview.
struct LayoutChild {
  bool visible = true;
  /// Explicit size on each axis; 0 means "use intrinsic".
  Size preferred{0.0, 0.0};
  Size intrinsic{0.0, 0.0};
  double flex = 0.0;
  ViewAlignment alignment = ViewAlignment::Stretch;
};

/**
 * Computes one frame per child for a Row or Column of the given size.
 *
 * Hidden children get an empty frame and take no space. On the main axis a
 * child with flex > 0 receives its share of whatever is left after the fixed
 * children, spacing and padding; a fixed child gets its preferred size, or its
 * intrinsic size where the preferred one is 0. On the cross axis Stretch fills
 * the padded extent; the other alignments use the preferred / intrinsic size.
 * Nothing is ever clamped below 0.
 *
 * Absolute is not handled here: those children keep the frame they were given.
 */
std::vector<Rectangle> ComputeStackLayout(ViewLayout layout, Size container, EdgeInsets padding,
                                          double spacing, const std::vector<LayoutChild>& children);

/**
 * The size a Row or Column needs to give every visible child its preferred or
 * intrinsic size (flex children included) without stretching: the children end
 * to end plus spacing on the main axis, the largest child on the cross axis,
 * padding around both. Zero for Absolute, whose children place themselves.
 */
Size ComputeStackContentSize(ViewLayout layout, EdgeInsets padding, double spacing,
                             const std::vector<LayoutChild>& children);

/// Result of truncating a single line or multiline text block.
struct TextTruncationResult {
  /// Visible UTF-8 text to render.
  std::string text;
  /// True when any content was omitted due to width or line-limit overflow.
  bool truncated = false;
};

/// Normalizes an enum value (possibly coming from an untyped C ABI int) to a
/// valid TextTruncationMode, defaulting out-of-range values to Tail.
TextTruncationMode NormalizeTextTruncationMode(TextTruncationMode mode);

/// Returns true when `text` contains an explicit line break (`\n` or `\r`).
bool TextContainsNewline(const std::string& text);

/// Returns UTF-8 byte offsets of Extended Grapheme Cluster boundaries (UAX #29).
/// Always begins with 0 and ends with `utf8.size()`. For empty input, returns `{0}`.
std::vector<size_t> SegmentGraphemeClustersUtf8(const std::string& utf8);

/// Returns UTF-16 code-unit offsets of Extended Grapheme Cluster boundaries
/// (UAX #29), never splitting surrogate pairs, combining sequences, or emoji
/// ZWJ / skin-tone / flag / tag clusters. Always begins with 0 and ends with
/// `utf16.size()`.
std::vector<size_t> SegmentGraphemeClustersUtf16(const std::u16string& utf16);

/// Returns `wchar_t` offsets of Extended Grapheme Cluster boundaries (UAX #29),
/// supporting UTF-16 `wchar_t` on Windows and UTF-32 `wchar_t` elsewhere.
std::vector<size_t> SegmentGraphemeClustersWide(const std::wstring& wide);

/// Truncates a single-line UTF-8 string (no line breaks) to fit within
/// `max_width` (in the same unit as `measure_width`; `<= 0` means unconstrained
/// width) according to `mode`. Never splits Extended Grapheme Clusters. When
/// `force_ellipsis` is false and `text` already fits within `max_width`,
/// returns `{text, false}` without inserting an ellipsis.
TextTruncationResult TruncateSingleLineUtf8(
    const std::string& text,
    double max_width,
    TextTruncationMode mode,
    bool force_ellipsis,
    const std::function<double(const std::string&)>& measure_width);

/// Wraps and truncates UTF-8 text (including explicit `\n`, `\r\n`, and `\r`
/// line breaks) to at most `line_limit` lines within `max_width` (`<= 0` means
/// unconstrained width) using `measure_width` to measure single-line candidates.
/// Lines `0 .. line_limit - 2` wrap normally; when overflowing, the final line
/// is ellipsized according to `mode` (`Tail`, `Head`, `Middle`, or `None`).
/// When `line_limit <= 0` or the text fits within `line_limit` lines, returns
/// `{text, false}` with no spurious ellipsis.
TextTruncationResult TruncateMultilineUtf8(
    const std::string& text,
    double max_width,
    int line_limit,
    TextTruncationMode mode,
    const std::function<double(const std::string&)>& measure_width);

}  // namespace nativeapi
