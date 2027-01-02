// Regression test for GTK 4 GPU outset-shadow premultiplication bug:
// GTK 4.14's GskNglRenderer and GskVulkanRenderer composite blurred
// GskOutsetShadowNode colors without premultiplying RGB by alpha, turning
// subtle non-black semi-transparent shadows (e.g. #111c2e14) into a bright
// color-cast band. Verify that View::SetShadow produces neutrally darkened
// blurred shadows on the window's live GskRenderer (both when styled before
// and after window realization) without double-premultiplying non-blurred
// (blur == 0) shadows.

#include <gtk/gtk.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <vector>

#include "../src/foundation/color.h"
#include "../src/foundation/dispatcher.h"
#include "../src/view.h"
#include "../src/window.h"
#include "../src/window_shadow.h"

using namespace nativeapi;

namespace {

constexpr int kStageWidth = 560;
constexpr int kStageHeight = 320;

struct PixelRgb {
  int r = 0;
  int g = 0;
  int b = 0;
  bool valid = false;
};

struct RenderedSurface {
  int width = 0;
  int height = 0;
  std::vector<guchar> argb32;

  PixelRgb Sample(int x, int y) const {
    PixelRgb out{};
    if (x < 0 || y < 0 || x >= width || y >= height) return out;
    const size_t offset = (static_cast<size_t>(y) * static_cast<size_t>(width) +
                           static_cast<size_t>(x)) *
                          4;
    if (offset + 4 > argb32.size()) return out;
    uint32_t px = 0;
    std::memcpy(&px, argb32.data() + offset, sizeof(px));
    out.r = static_cast<int>((px >> 16) & 0xFFu);
    out.g = static_cast<int>((px >> 8) & 0xFFu);
    out.b = static_cast<int>(px & 0xFFu);
    out.valid = true;
    return out;
  }
};

void PumpFor(int ms) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
  }
}

// Render the widget's live GSK render node tree through the window's active
// GskRenderer (GskNglRenderer / GskVulkanRenderer / GskGLRenderer / GskCairoRenderer),
// matching what GTK actually composites to the screen.
RenderedSurface RenderWidgetWithWindowRenderer(GtkWidget* widget, GtkWidget* gtk_win) {
  RenderedSurface out;
  if (!widget || !gtk_win) return out;
  GskRenderer* renderer = gtk_native_get_renderer(GTK_NATIVE(gtk_win));
  if (!renderer || !gsk_renderer_is_realized(renderer)) return out;

  const int w = gtk_widget_get_width(widget);
  const int h = gtk_widget_get_height(widget);
  if (w <= 0 || h <= 0) return out;

  GdkPaintable* paintable = gtk_widget_paintable_new(widget);
  GtkSnapshot* snapshot = gtk_snapshot_new();
  gdk_paintable_snapshot(paintable, snapshot, static_cast<double>(w), static_cast<double>(h));
  GskRenderNode* node = gtk_snapshot_free_to_node(snapshot);
  g_object_unref(paintable);
  if (!node) return out;

  const graphene_rect_t bounds =
      GRAPHENE_RECT_INIT(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
  if (GdkTexture* texture = gsk_renderer_render_texture(renderer, node, &bounds)) {
    out.width = gdk_texture_get_width(texture);
    out.height = gdk_texture_get_height(texture);
    out.argb32.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4, 0);
    gdk_texture_download(texture, out.argb32.data(), static_cast<gsize>(out.width * 4));
    g_object_unref(texture);
  }
  gsk_render_node_unref(node);
  return out;
}

bool Require(bool cond, const char* expr, int line) {
  if (!cond) {
    std::cerr << "FAILED at line " << line << ": " << expr << std::endl;
    return false;
  }
  return true;
}

#define CHECK(expr)                                    \
  do {                                                 \
    if (!Require((expr), #expr, __LINE__)) return 1;   \
  } while (0)

}  // namespace

int main() {
  if (!gtk_init_check() || !gdk_display_get_default()) {
    std::cout << "No GTK 4 display available; skipping." << std::endl;
    return 77;
  }

  auto window = std::make_shared<Window>();
  window->SetTitle("GTK4 Shadow Premultiply Regression");
  window->SetSize({640.0, 440.0}, false);

  // Exercise custom WindowShadow before realization to cover window_shadow_linux.h.
  auto custom_win_shadow = std::make_shared<WindowShadow>();
  custom_win_shadow->SetColor(Color::FromRGBA(17, 28, 46, 20));
  custom_win_shadow->SetBlurRadius(16.0);
  custom_win_shadow->SetOffset({0.0, 8.0});
  window->SetCustomShadow(custom_win_shadow);

  auto root = window->GetContentView();
  CHECK(root != nullptr);

  auto stage = std::make_shared<View>();
  stage->SetFrame({0.0, 0.0, static_cast<double>(kStageWidth), static_cast<double>(kStageHeight)});
  stage->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  root->AddSubview(stage);

  // Left half: simulated DialogScrim over white -> ~RGB(195, 198, 202).
  auto scrim = std::make_shared<View>();
  scrim->SetFrame({0.0, 0.0, 320.0, static_cast<double>(kStageHeight)});
  scrim->SetBackgroundColor(Color::FromRGBA(17, 28, 46, 64));
  stage->AddSubview(scrim);

  // Card 1: styled BEFORE window realization with Lime Light dialog shadow (#111c2e14).
  auto dialog_before = std::make_shared<View>();
  dialog_before->SetFrame({40.0, 40.0, 240.0, 90.0});
  dialog_before->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  dialog_before->SetCornerRadius(12.0);
  dialog_before->SetShadow(Color::FromRGBA(17, 28, 46, 20), 16.0, 0.0, 8.0);
  stage->AddSubview(dialog_before);

  // Right half: opaque black background for crisp vs blurred red-shadow checks.
  auto dark_panel = std::make_shared<View>();
  dark_panel->SetFrame({320.0, 0.0, 240.0, static_cast<double>(kStageHeight)});
  dark_panel->SetBackgroundColor(Color::FromRGBA(0, 0, 0, 255));
  stage->AddSubview(dark_panel);

  // Non-blurred red shadow (blur = 0): must NOT be premultiplied (R should stay ~25).
  auto crisp_red = std::make_shared<View>();
  crisp_red->SetFrame({360.0, 40.0, 160.0, 60.0});
  crisp_red->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  crisp_red->SetShadow(Color::FromRGBA(255, 0, 0, 26), 0.0, 0.0, 16.0);
  stage->AddSubview(crisp_red);

  // Blurred red shadow (blur = 4): must stay ~25 (NOT blow out to R ~= 255).
  auto blurred_red = std::make_shared<View>();
  blurred_red->SetFrame({360.0, 180.0, 160.0, 60.0});
  blurred_red->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  blurred_red->SetShadow(Color::FromRGBA(255, 0, 0, 26), 4.0, 0.0, 16.0);
  stage->AddSubview(blurred_red);

  window->Show();
  PumpFor(250);

  // Card 2: styled AFTER window realization with the exact same Lime Light shadow.
  auto dialog_after = std::make_shared<View>();
  dialog_after->SetFrame({40.0, 180.0, 240.0, 90.0});
  dialog_after->SetBackgroundColor(Color::FromRGBA(255, 255, 255, 255));
  dialog_after->SetCornerRadius(12.0);
  dialog_after->SetShadow(Color::FromRGBA(17, 28, 46, 20), 16.0, 0.0, 8.0);
  stage->AddSubview(dialog_after);
  PumpFor(200);

  auto* gtk_win = static_cast<GtkWidget*>(window->GetNativeObject());
  auto* stage_widget = static_cast<GtkWidget*>(stage->GetNativeObject());
  GskRenderer* renderer = gtk_win ? gtk_native_get_renderer(GTK_NATIVE(gtk_win)) : nullptr;
  std::cout << "Renderer: " << (renderer ? G_OBJECT_TYPE_NAME(renderer) : "<none>") << std::endl;

  const RenderedSurface surface = RenderWidgetWithWindowRenderer(stage_widget, gtk_win);
  std::cout << "rendered=" << surface.width << "x" << surface.height << std::endl;
  CHECK(surface.width >= kStageWidth && surface.height >= kStageHeight);

  const PixelRgb bg = surface.Sample(12, 12);
  const PixelRgb before_px = surface.Sample(160, 132);
  const PixelRgb after_px = surface.Sample(160, 272);
  const PixelRgb crisp_px = surface.Sample(440, 108);
  const PixelRgb blurred_px = surface.Sample(440, 248);

  std::cout << "scrim_bg=(" << bg.r << "," << bg.g << "," << bg.b << ")"
            << " dialog_before=(" << before_px.r << "," << before_px.g << "," << before_px.b << ")"
            << " dialog_after=(" << after_px.r << "," << after_px.g << "," << after_px.b << ")"
            << " crisp_red=(" << crisp_px.r << "," << crisp_px.g << "," << crisp_px.b << ")"
            << " blurred_red=(" << blurred_px.r << "," << blurred_px.g << "," << blurred_px.b
            << ")" << std::endl;

  CHECK(bg.valid && before_px.valid && after_px.valid && crisp_px.valid && blurred_px.valid);

  // Dialog shadow (both before and after realize) must darken the scrim on all
  // RGB channels without introducing blue cast.
  const int bg_br = bg.b - bg.r;
  for (const PixelRgb& px : {before_px, after_px}) {
    CHECK(px.r < bg.r);
    CHECK(px.g < bg.g);
    CHECK(px.b < bg.b);
    CHECK((px.b - px.r) - bg_br <= 4);
  }
  CHECK(std::abs(before_px.r - after_px.r) <= 2);
  CHECK(std::abs(before_px.g - after_px.g) <= 2);
  CHECK(std::abs(before_px.b - after_px.b) <= 2);

  // Non-blurred red shadow (alpha=26/255 ~= 10.2%) over black must stay ~25
  // (not double-premultiplied down to ~2).
  CHECK(crisp_px.r >= 18 && crisp_px.r <= 34);
  CHECK(crisp_px.g <= 4 && crisp_px.b <= 4);

  // Blurred red shadow (alpha=26/255 ~= 10.2%) over black must stay ~25
  // (not blown out to ~200-255 by unpremultiplied RGB compositing).
  CHECK(blurred_px.r >= 18 && blurred_px.r <= 34);
  CHECK(blurred_px.g <= 4 && blurred_px.b <= 4);

  window->Close();
  PumpFor(100);
  std::cout << "PASS view_shadow_gtk4_linux_test" << std::endl;
  return 0;
}
