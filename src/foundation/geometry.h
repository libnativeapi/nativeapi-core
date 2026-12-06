#pragma once

namespace nativeapi {

/**
 * Point is a 2D point in the coordinate system.
 */
struct Point {
  /** Horizontal coordinate, in logical pixels. */
  double x;
  /** Vertical coordinate, in logical pixels. */
  double y;
};

/**
 * Size is a 2D size in the coordinate system.
 */
struct Size {
  /** Horizontal extent, in logical pixels. */
  double width;
  /** Vertical extent, in logical pixels. */
  double height;
};

/**
 * Rectangle is a 2D rectangle in the coordinate system.
 */
struct Rectangle {
  /** Horizontal coordinate of the top-left corner, in logical pixels. */
  double x;
  /** Vertical coordinate of the top-left corner, in logical pixels. */
  double y;
  /** Width of the rectangle, in logical pixels. */
  double width;
  /** Height of the rectangle, in logical pixels. */
  double height;
};

/**
 * EdgeInsets are distances from the four edges of a rectangle, in logical
 * points: the space a View keeps between its edges and its content.
 */
struct EdgeInsets {
  /** Distance from the top edge, in logical points. */
  double top;
  /** Distance from the right edge, in logical points. */
  double right;
  /** Distance from the bottom edge, in logical points. */
  double bottom;
  /** Distance from the left edge, in logical points. */
  double left;

  /** The same inset on every edge. */
  static EdgeInsets All(double value) { return EdgeInsets{value, value, value, value}; }

  /** One inset for top and bottom, another for left and right. */
  static EdgeInsets Symmetric(double vertical, double horizontal) {
    return EdgeInsets{vertical, horizontal, vertical, horizontal};
  }
};

}  // namespace nativeapi