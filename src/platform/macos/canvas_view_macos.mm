// CanvasView on AppKit / CoreGraphics.

#include "../../canvas_view.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "view_internal_macos.h"

namespace nativeapi {
struct CanvasViewMacBridge {
  static CGPathRef CreatePath(const std::vector<PathCommand>& commands, CGRect bounds) {
    CGMutablePathRef path = CGPathCreateMutable();
    if (commands.empty()) {
      CGPathAddRect(path, nullptr, bounds);
      return path;
    }
    bool has_current = false;
    for (const auto& cmd : commands) {
      switch (cmd.op) {
        case 0:  // Move
          CGPathMoveToPoint(path, nullptr, static_cast<CGFloat>(cmd.x1),
                            static_cast<CGFloat>(cmd.y1));
          has_current = true;
          break;
        case 1:  // Line
          if (!has_current) {
            CGPathMoveToPoint(path, nullptr, static_cast<CGFloat>(cmd.x1),
                              static_cast<CGFloat>(cmd.y1));
            has_current = true;
          } else {
            CGPathAddLineToPoint(path, nullptr, static_cast<CGFloat>(cmd.x1),
                                 static_cast<CGFloat>(cmd.y1));
          }
          break;
        case 2:  // Cubic
          if (!has_current) {
            CGPathMoveToPoint(path, nullptr, 0.0, 0.0);
            has_current = true;
          }
          CGPathAddCurveToPoint(path, nullptr, static_cast<CGFloat>(cmd.x1),
                                static_cast<CGFloat>(cmd.y1), static_cast<CGFloat>(cmd.x2),
                                static_cast<CGFloat>(cmd.y2), static_cast<CGFloat>(cmd.x3),
                                static_cast<CGFloat>(cmd.y3));
          break;
        case 3:  // Close
          if (has_current) {
            CGPathCloseSubpath(path);
          }
          break;
        default:
          break;
      }
    }
    return path;
  }

  static CGGradientRef CreateGradient(const std::vector<GradientStop>& stops,
                                      CGColorSpaceRef space) {
    std::vector<CGFloat> components;
    std::vector<CGFloat> locations;
    components.reserve(stops.size() * 4);
    locations.reserve(stops.size());
    for (const auto& stop : stops) {
      components.push_back(static_cast<CGFloat>(stop.color.r) / 255.0);
      components.push_back(static_cast<CGFloat>(stop.color.g) / 255.0);
      components.push_back(static_cast<CGFloat>(stop.color.b) / 255.0);
      components.push_back(static_cast<CGFloat>(stop.color.a) / 255.0);
      locations.push_back(static_cast<CGFloat>(stop.location));
    }
    return CGGradientCreateWithColorComponents(space, components.data(), locations.data(),
                                               stops.size());
  }

  static void Draw(CGContextRef ctx,
                   CGRect bounds,
                   CGFloat scale,
                   const std::vector<PathCommand>& commands,
                   bool even_odd,
                   int fill_kind,
                   Color fill_color,
                   Point gradient_start,
                   Point gradient_end,
                   Point gradient_center,
                   double gradient_start_radius,
                   double gradient_end_radius,
                   double gradient_start_angle,
                   double gradient_end_angle,
                   const std::vector<GradientStop>& gradient_stops,
                   bool has_stroke,
                   Color stroke_color,
                   double stroke_width,
                   Color (*sample_fn)(const std::vector<GradientStop>&, double),
                   double (*angular_fn)(double, double, double, double)) {
    if (!ctx || bounds.size.width <= 0.0 || bounds.size.height <= 0.0) {
      return;
    }

    CGPathRef path = CreatePath(commands, bounds);
    if (!path) {
      return;
    }

    if (fill_kind == 1 && fill_color.a > 0) {
      CGContextSaveGState(ctx);
      CGContextAddPath(ctx, path);
      CGContextSetRGBFillColor(ctx, fill_color.r / 255.0, fill_color.g / 255.0,
                               fill_color.b / 255.0, fill_color.a / 255.0);
      if (even_odd) {
        CGContextEOFillPath(ctx);
      } else {
        CGContextFillPath(ctx);
      }
      CGContextRestoreGState(ctx);
    } else if ((fill_kind == 2 || fill_kind == 3) && !gradient_stops.empty()) {
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      CGGradientRef gradient = CreateGradient(gradient_stops, space);
      if (gradient) {
        CGContextSaveGState(ctx);
        CGContextAddPath(ctx, path);
        if (even_odd) {
          CGContextEOClip(ctx);
        } else {
          CGContextClip(ctx);
        }
        const CGGradientDrawingOptions options =
            kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation;
        if (fill_kind == 2) {
          CGContextDrawLinearGradient(
              ctx, gradient,
              CGPointMake(static_cast<CGFloat>(gradient_start.x),
                          static_cast<CGFloat>(gradient_start.y)),
              CGPointMake(static_cast<CGFloat>(gradient_end.x),
                          static_cast<CGFloat>(gradient_end.y)),
              options);
        } else {
          const CGPoint center = CGPointMake(static_cast<CGFloat>(gradient_center.x),
                                             static_cast<CGFloat>(gradient_center.y));
          CGContextDrawRadialGradient(ctx, gradient, center,
                                      static_cast<CGFloat>(gradient_start_radius), center,
                                      static_cast<CGFloat>(gradient_end_radius), options);
        }
        CGContextRestoreGState(ctx);
        CGGradientRelease(gradient);
      }
      if (space) {
        CGColorSpaceRelease(space);
      }
    } else if (fill_kind == 4 && !gradient_stops.empty()) {
      const double safe_scale = std::clamp(static_cast<double>(scale), 1.0, 4.0);
      const int px_w =
          std::clamp(static_cast<int>(std::ceil(bounds.size.width * safe_scale)), 1, 2048);
      const int px_h =
          std::clamp(static_cast<int>(std::ceil(bounds.size.height * safe_scale)), 1, 2048);
      std::vector<uint8_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h) * 4u, 0u);
      for (int py = 0; py < px_h; ++py) {
        const double ly = bounds.origin.y + (static_cast<double>(py) + 0.5) / safe_scale;
        const double dy = ly - gradient_center.y;
        for (int px = 0; px < px_w; ++px) {
          const double lx = bounds.origin.x + (static_cast<double>(px) + 0.5) / safe_scale;
          const double dx = lx - gradient_center.x;
          const double frac = angular_fn(dx, dy, gradient_start_angle, gradient_end_angle);
          const Color c = sample_fn(gradient_stops, frac);
          const double alpha = static_cast<double>(c.a) / 255.0;
          const size_t offset =
              (static_cast<size_t>(py) * static_cast<size_t>(px_w) + static_cast<size_t>(px)) * 4u;
          pixels[offset + 0] = static_cast<uint8_t>(std::round(c.r * alpha));
          pixels[offset + 1] = static_cast<uint8_t>(std::round(c.g * alpha));
          pixels[offset + 2] = static_cast<uint8_t>(std::round(c.b * alpha));
          pixels[offset + 3] = c.a;
        }
      }
      CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      CGContextRef bitmap_ctx = CGBitmapContextCreate(
          pixels.data(), static_cast<size_t>(px_w), static_cast<size_t>(px_h), 8,
          static_cast<size_t>(px_w) * 4u, space,
          static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
      if (bitmap_ctx) {
        CGImageRef image = CGBitmapContextCreateImage(bitmap_ctx);
        if (image) {
          CGContextSaveGState(ctx);
          CGContextAddPath(ctx, path);
          if (even_odd) {
            CGContextEOClip(ctx);
          } else {
            CGContextClip(ctx);
          }
          // Unflip locally so row 0 of `pixels` maps to the top edge (`bounds.origin.y`).
          CGContextTranslateCTM(ctx, bounds.origin.x, bounds.origin.y + bounds.size.height);
          CGContextScaleCTM(ctx, 1.0, -1.0);
          CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, bounds.size.width, bounds.size.height),
                             image);
          CGContextRestoreGState(ctx);
          CGImageRelease(image);
        }
        CGContextRelease(bitmap_ctx);
      }
      if (space) {
        CGColorSpaceRelease(space);
      }
    }

    if (has_stroke && stroke_width > 0.0 && stroke_color.a > 0) {
      CGContextSaveGState(ctx);
      CGContextAddPath(ctx, path);
      CGContextSetRGBStrokeColor(ctx, stroke_color.r / 255.0, stroke_color.g / 255.0,
                                 stroke_color.b / 255.0, stroke_color.a / 255.0);
      CGContextSetLineWidth(ctx, static_cast<CGFloat>(stroke_width));
      CGContextStrokePath(ctx);
      CGContextRestoreGState(ctx);
    }

    CGPathRelease(path);
  }
};
}  // namespace nativeapi

@interface NativeApiCanvasView : NSView
@property(nonatomic, assign) BOOL hitTestVisible;
@property(nonatomic, assign) void* canvasOwner;
@property(nonatomic, assign) void (*drawCallback)(void*, CGContextRef, CGRect, CGFloat);
@end

@implementation NativeApiCanvasView
- (instancetype)initWithFrame:(NSRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    _hitTestVisible = YES;
    _canvasOwner = nullptr;
    _drawCallback = nullptr;
  }
  return self;
}

- (BOOL)isFlipped {
  return YES;
}

- (NSView*)hitTest:(NSPoint)point {
  if (!_hitTestVisible) {
    return nil;
  }
  return [super hitTest:point];
}

- (void)drawRect:(NSRect)dirtyRect {
  (void)dirtyRect;
  if (_canvasOwner && _drawCallback) {
    CGContextRef ctx = NSGraphicsContext.currentContext.CGContext;
    CGFloat scale = self.window ? self.window.backingScaleFactor : 2.0;
    _drawCallback(_canvasOwner, ctx, self.bounds, scale);
  }
}
@end

namespace nativeapi {

View::NativeControl CanvasView::CreateNativeCanvas() {
  NativeApiCanvasView* view = [[NativeApiCanvasView alloc] initWithFrame:NSZeroRect];
  view.autoresizingMask = NSViewNotSizable;
#if !__has_feature(objc_arc)
  [view autorelease];
#endif
  return ViewInternal::NativeControl{(__bridge void*)view};
}

void CanvasView::AttachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (!impl.platform || ![impl.platform->view isKindOfClass:[NativeApiCanvasView class]]) {
    return;
  }
  NativeApiCanvasView* canvas = (NativeApiCanvasView*)impl.platform->view;
  canvas.canvasOwner = state_.get();
  canvas.drawCallback = [](void* state_ptr, CGContextRef ctx, CGRect bounds, CGFloat scale) {
    const auto* s = static_cast<const CanvasView::State*>(state_ptr);
    if (!s) {
      return;
    }
    CanvasViewMacBridge::Draw(ctx, bounds, scale, s->commands, s->even_odd, s->fill_kind,
                              s->fill_color, s->gradient_start, s->gradient_end,
                              s->gradient_center, s->gradient_start_radius, s->gradient_end_radius,
                              s->gradient_start_angle, s->gradient_end_angle, s->gradient_stops,
                              s->has_stroke, s->stroke_color, s->stroke_width,
                              &CanvasView::SampleGradientColor, &CanvasView::AngularFraction);
  };
}

void CanvasView::DetachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (!impl.platform || ![impl.platform->view isKindOfClass:[NativeApiCanvasView class]]) {
    return;
  }
  NativeApiCanvasView* canvas = (NativeApiCanvasView*)impl.platform->view;
  canvas.canvasOwner = nullptr;
  canvas.drawCallback = nullptr;
}

void CanvasView::InvalidateNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (impl.platform && impl.platform->view) {
    [impl.platform->view setNeedsDisplay:YES];
  }
}

}  // namespace nativeapi
