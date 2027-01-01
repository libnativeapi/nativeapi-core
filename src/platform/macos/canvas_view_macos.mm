// CanvasView on AppKit / CoreGraphics.

#include "../../canvas_view.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "view_internal_macos.h"

namespace nativeapi {

struct CanvasMacGradientCache {
  CGImageRef image = nullptr;
  int px_w = 0;
  int px_h = 0;
  double origin_x = 0.0;
  double origin_y = 0.0;
  double scale = 0.0;
  Point center{0.0, 0.0};
  double start_angle = 0.0;
  double end_angle = 0.0;
  std::vector<GradientStop> stops;

  ~CanvasMacGradientCache() { Reset(); }

  void Reset() {
    if (image) {
      CGImageRelease(image);
      image = nullptr;
    }
    px_w = 0;
    px_h = 0;
  }

  bool Matches(int w,
               int h,
               double ox,
               double oy,
               double sc,
               Point c,
               double a0,
               double a1,
               const std::vector<GradientStop>& st) const {
    if (!image || px_w != w || px_h != h || origin_x != ox || origin_y != oy || scale != sc ||
        center.x != c.x || center.y != c.y || start_angle != a0 || end_angle != a1 ||
        stops.size() != st.size()) {
      return false;
    }
    for (size_t i = 0; i < stops.size(); ++i) {
      if (stops[i].location != st[i].location ||
          stops[i].color.ToRGBA() != st[i].color.ToRGBA()) {
        return false;
      }
    }
    return true;
  }
};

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

  static CGLineCap ToCGLineCap(StrokeLineCap cap) {
    switch (cap) {
      case StrokeLineCap::Round:
        return kCGLineCapRound;
      case StrokeLineCap::Square:
        return kCGLineCapSquare;
      case StrokeLineCap::Butt:
      default:
        return kCGLineCapButt;
    }
  }

  static CGLineJoin ToCGLineJoin(StrokeLineJoin join) {
    switch (join) {
      case StrokeLineJoin::Round:
        return kCGLineJoinRound;
      case StrokeLineJoin::Bevel:
        return kCGLineJoinBevel;
      case StrokeLineJoin::Miter:
      default:
        return kCGLineJoinMiter;
    }
  }

  static void Draw(CGContextRef ctx,
                   CGRect bounds,
                   CGFloat scale,
                   const std::vector<PathCommand>& commands,
                   bool even_odd,
                   bool antialiased,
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
                   StrokeLineCap stroke_line_cap,
                   StrokeLineJoin stroke_line_join,
                   double stroke_miter_limit,
                   double stroke_dash_phase,
                   const std::vector<double>& stroke_dashes,
                   void (*lut_fn)(const std::vector<GradientStop>&, double, bool, uint32_t*),
                   size_t lut_size,
                   double (*angular_fn)(double, double, double, double),
                   CanvasMacGradientCache* grad_cache) {
    if (!ctx || bounds.size.width <= 0.0 || bounds.size.height <= 0.0) {
      return;
    }

    CGPathRef path = CreatePath(commands, bounds);
    if (!path) {
      return;
    }

    if (fill_kind == 1 && fill_color.a > 0) {
      CGContextSaveGState(ctx);
      CGContextSetShouldAntialias(ctx, antialiased);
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
        CGContextSetShouldAntialias(ctx, antialiased);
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
      CGImageRef image = nullptr;
      bool owns_image = false;
      if (grad_cache && grad_cache->Matches(px_w, px_h, bounds.origin.x, bounds.origin.y,
                                            safe_scale, gradient_center, gradient_start_angle,
                                            gradient_end_angle, gradient_stops)) {
        image = grad_cache->image;
      } else {
        std::vector<uint32_t> lut(lut_size);
        lut_fn(gradient_stops, 1.0, /*bgra_order=*/false, lut.data());
        std::vector<uint32_t> pixels(static_cast<size_t>(px_w) * static_cast<size_t>(px_h), 0u);
        const double inv_scale = 1.0 / safe_scale;
        const double lut_scale = static_cast<double>(lut_size - 1);
        for (int py = 0; py < px_h; ++py) {
          uint32_t* row = pixels.data() + static_cast<size_t>(py) * static_cast<size_t>(px_w);
          const double ly = bounds.origin.y + (static_cast<double>(py) + 0.5) * inv_scale;
          const double dy = ly - gradient_center.y;
          for (int px = 0; px < px_w; ++px) {
            const double lx = bounds.origin.x + (static_cast<double>(px) + 0.5) * inv_scale;
            const double dx = lx - gradient_center.x;
            const double frac = angular_fn(dx, dy, gradient_start_angle, gradient_end_angle);
            const size_t idx =
                std::min(lut_size - 1, static_cast<size_t>(frac * lut_scale + 0.5));
            row[px] = lut[idx];
          }
        }
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef bitmap_ctx = CGBitmapContextCreate(
            pixels.data(), static_cast<size_t>(px_w), static_cast<size_t>(px_h), 8,
            static_cast<size_t>(px_w) * 4u, space,
            static_cast<uint32_t>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
        if (bitmap_ctx) {
          image = CGBitmapContextCreateImage(bitmap_ctx);
          CGContextRelease(bitmap_ctx);
        }
        if (space) {
          CGColorSpaceRelease(space);
        }
        if (image) {
          if (grad_cache) {
            grad_cache->Reset();
            grad_cache->image = image;
            grad_cache->px_w = px_w;
            grad_cache->px_h = px_h;
            grad_cache->origin_x = bounds.origin.x;
            grad_cache->origin_y = bounds.origin.y;
            grad_cache->scale = safe_scale;
            grad_cache->center = gradient_center;
            grad_cache->start_angle = gradient_start_angle;
            grad_cache->end_angle = gradient_end_angle;
            grad_cache->stops = gradient_stops;
          } else {
            owns_image = true;
          }
        }
      }
      if (image) {
        CGContextSaveGState(ctx);
        CGContextSetShouldAntialias(ctx, antialiased);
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
        if (owns_image) {
          CGImageRelease(image);
        }
      }
    }

    if (has_stroke && stroke_width > 0.0 && stroke_color.a > 0) {
      CGContextSaveGState(ctx);
      CGContextSetShouldAntialias(ctx, antialiased);
      CGContextAddPath(ctx, path);
      CGContextSetRGBStrokeColor(ctx, stroke_color.r / 255.0, stroke_color.g / 255.0,
                                 stroke_color.b / 255.0, stroke_color.a / 255.0);
      CGContextSetLineWidth(ctx, static_cast<CGFloat>(stroke_width));
      CGContextSetLineCap(ctx, ToCGLineCap(stroke_line_cap));
      CGContextSetLineJoin(ctx, ToCGLineJoin(stroke_line_join));
      CGContextSetMiterLimit(ctx, static_cast<CGFloat>(stroke_miter_limit));
      if (!stroke_dashes.empty()) {
        std::vector<CGFloat> cg_dashes;
        cg_dashes.reserve(stroke_dashes.size());
        for (double len : stroke_dashes) {
          cg_dashes.push_back(static_cast<CGFloat>(len));
        }
        CGContextSetLineDash(ctx, static_cast<CGFloat>(stroke_dash_phase), cg_dashes.data(),
                             cg_dashes.size());
      } else {
        CGContextSetLineDash(ctx, 0.0, nullptr, 0);
      }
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
    CGFloat scale = 2.0;
    if (self.window) {
      scale = self.window.backingScaleFactor;
    } else if (ctx) {
      CGSize dev = CGContextConvertSizeToDeviceSpace(ctx, CGSizeMake(1.0, 1.0));
      CGFloat detected = std::max(std::fabs(dev.width), std::fabs(dev.height));
      if (detected >= 1.0) {
        scale = detected;
      }
    }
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
  auto* grad_cache = new CanvasMacGradientCache();
  state_->platform_data = grad_cache;
  NativeApiCanvasView* canvas = (NativeApiCanvasView*)impl.platform->view;
  canvas.canvasOwner = state_.get();
  canvas.drawCallback = [](void* state_ptr, CGContextRef ctx, CGRect bounds, CGFloat scale) {
    const auto* s = static_cast<const CanvasView::State*>(state_ptr);
    if (!s) {
      return;
    }
    auto* cache = static_cast<CanvasMacGradientCache*>(s->platform_data);
    CanvasViewMacBridge::Draw(ctx, bounds, scale, s->commands, s->even_odd, s->antialiased,
                              s->fill_kind, s->fill_color, s->gradient_start, s->gradient_end,
                              s->gradient_center, s->gradient_start_radius, s->gradient_end_radius,
                              s->gradient_start_angle, s->gradient_end_angle, s->gradient_stops,
                              s->has_stroke, s->stroke_color, s->stroke_width, s->stroke_line_cap,
                              s->stroke_line_join, s->stroke_miter_limit, s->stroke_dash_phase,
                              s->stroke_dashes, &CanvasView::BuildPremultipliedGradientLut,
                              CanvasView::kGradientLutSize, &CanvasView::AngularFraction, cache);
  };
}

void CanvasView::DetachNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (impl.platform && [impl.platform->view isKindOfClass:[NativeApiCanvasView class]]) {
    NativeApiCanvasView* canvas = (NativeApiCanvasView*)impl.platform->view;
    canvas.canvasOwner = nullptr;
    canvas.drawCallback = nullptr;
  }
  if (state_ && state_->platform_data) {
    delete static_cast<CanvasMacGradientCache*>(state_->platform_data);
    state_->platform_data = nullptr;
  }
}

void CanvasView::InvalidateNativeCanvas() {
  auto& impl = ViewInternal::Of(*this);
  if (impl.platform && impl.platform->view) {
    [impl.platform->view setNeedsDisplay:YES];
  }
}

bool CanvasView::IsAntialiasingControlSupported() {
  return true;
}

bool CanvasView::IsNativeAntialiasingControlSupported() const {
  const auto& impl = ViewInternal::Of(*this);
  return impl.platform && [impl.platform->view isKindOfClass:[NativeApiCanvasView class]];
}

}  // namespace nativeapi
