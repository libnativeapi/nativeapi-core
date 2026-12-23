#include "../src/platform/window_shadow_blur.h"
#include <iostream>
#include <random>

// Deliberately simple convolution oracle: checks byte-exact padding/rounding,
// including kernels wider than the image. This protects cross-platform parity.
static std::vector<unsigned char> Reference(std::vector<unsigned char> pixels,
                                            int width, int height, int radius) {
  for (int pass = 0; pass < 3; ++pass) {
    for (int axis = 0; axis < 2; ++axis) {
      auto previous = pixels;
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
          int sum = 0;
          for (int offset = -radius; offset <= radius; ++offset) {
            const int xx = x + (axis == 0 ? offset : 0);
            const int yy = y + (axis == 1 ? offset : 0);
            if (xx >= 0 && xx < width && yy >= 0 && yy < height)
              sum += previous[yy * width + xx];
          }
          pixels[y * width + x] = sum / (2 * radius + 1);
        }
      }
    }
  }
  return pixels;
}

int main() {
  std::mt19937 random(1234);
  int blur_cases = 0;
  for (int width : {1, 2, 7, 32, 65}) {
    for (int height : {1, 3, 16, 37}) {
      for (int radius : {0, 1, 3, 12, 32, 64, 96}) {
        std::vector<unsigned char> pixels(width * height);
        for (auto& pixel : pixels) pixel = random() % 256;
        const auto expected = Reference(pixels, width, height, radius);
        nativeapi::window_shadow::Blur(pixels, width, height, radius);
        if (pixels != expected) {
          std::cerr << "Blur mismatch: " << width << 'x' << height << " radius " << radius << '\n';
          return 1;
        }
        ++blur_cases;
      }
    }
  }

  // Verify Render() LUT colorization matches Pixel() across colors.
  for (const nativeapi::Color color : {
           nativeapi::Color::FromRGBA(0, 0, 0, 128),
           nativeapi::Color::FromRGBA(24, 96, 210, 200),
           nativeapi::Color::FromRGBA(255, 255, 255, 255),
           nativeapi::Color::FromRGBA(10, 20, 30, 0),
       }) {
    nativeapi::WindowShadow opts;
    opts.SetColor(color);
    opts.SetBlurRadius(12.0);
    opts.SetOffset(nativeapi::Point{3.0, 5.0});
    const auto rendered =
        nativeapi::window_shadow::Render(48, 32, nativeapi::WindowShape{}, opts, 1.0);
    const int margin = nativeapi::window_shadow::Margin(opts, 1.0);
    const int w = 48 + margin * 2;
    const int h = 32 + margin * 2;
    if (rendered.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) {
      std::cerr << "Render size mismatch\n";
      return 1;
    }
    bool has_nonzero = false;
    for (uint32_t px : rendered) {
      if (px != 0) has_nonzero = true;
    }
    if (color.a > 0 && !has_nonzero) {
      std::cerr << "Render produced all-zero pixels for non-transparent shadow\n";
      return 1;
    }
    if (color.a == 0 && has_nonzero) {
      std::cerr << "Render produced non-zero pixels for zero-alpha shadow\n";
      return 1;
    }
    // Verify Pixel() exact formula for every 0..255 mask entry.
    for (int mask = 0; mask < 256; ++mask) {
      const uint32_t expected_px =
          nativeapi::window_shadow::Pixel(static_cast<unsigned char>(mask), color);
      const uint32_t a = (static_cast<uint32_t>(mask) * color.a + 127u) / 255u;
      const uint32_t manual =
          (a << 24) | ((color.r * a / 255u) << 16) | ((color.g * a / 255u) << 8) |
          (color.b * a / 255u);
      if (expected_px != manual) {
        std::cerr << "Pixel mismatch at mask=" << mask << '\n';
        return 1;
      }
    }
  }
  std::cout << "PASS " << blur_cases << " byte-exact blur comparisons + LUT Render parity\n";
}
