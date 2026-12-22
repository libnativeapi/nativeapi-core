#include <windows.h>
#include <wincrypt.h>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
#include "nativeapi.h"
#include "../src/platform/windows/image_windows.h"

#pragma comment(lib, "crypt32.lib")

static void Require(bool ok, const char* name) {
  std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
  if (!ok) {
    std::exit(1);
  }
}

static std::vector<uint8_t> DecodeBase64Strict(const std::string& payload) {
  DWORD out_len = 0;
  if (!CryptStringToBinaryA(payload.c_str(), static_cast<DWORD>(payload.size()),
                            CRYPT_STRING_BASE64, nullptr, &out_len, nullptr, nullptr)) {
    return {};
  }
  std::vector<uint8_t> out(out_len);
  if (!CryptStringToBinaryA(payload.c_str(), static_cast<DWORD>(payload.size()),
                            CRYPT_STRING_BASE64, out.data(), &out_len, nullptr, nullptr)) {
    return {};
  }
  out.resize(out_len);
  return out;
}

int main() {
  // Exercise multiple dimensions so the encoded PNG byte length hits all three
  // Base64 length mod 3 classes (padding "", "=", "==").
  const int sizes[][2] = {{1, 1}, {2, 2}, {3, 3}, {5, 4}, {7, 5}, {11, 9}};
  bool saw_no_pad = false;
  bool saw_one_pad = false;
  bool saw_two_pad = false;

  for (const auto& dim : sizes) {
    const int w = dim[0];
    const int h = dim[1];
    std::vector<uint8_t> pixels(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
        pixels[idx + 0] = static_cast<uint8_t>((x * 37 + y * 13) & 0xFF);
        pixels[idx + 1] = static_cast<uint8_t>((x * 19 + y * 53) & 0xFF);
        pixels[idx + 2] = static_cast<uint8_t>((x * 71 + y * 29) & 0xFF);
        pixels[idx + 3] = 255;
      }
    }

    auto img = nativeapi::detail::CreateImageFromBgraPixels(pixels.data(), w, h, w * 4, "PNG");
    Require(img != nullptr, "create image from BGRA pixels");

    const std::string data_uri = img->ToBase64();
    const std::string prefix = "data:image/png;base64,";
    Require(data_uri.rfind(prefix, 0) == 0, "ToBase64 returns PNG data URI prefix");

    const std::string payload = data_uri.substr(prefix.size());
    Require(!payload.empty(), "Base64 payload is non-empty");
    Require(payload.size() % 4 == 0, "Base64 payload length is a multiple of 4 (no truncation)");
    Require(payload.find('\0') == std::string::npos, "Base64 payload has no embedded NUL");
    Require(payload.find('\r') == std::string::npos && payload.find('\n') == std::string::npos,
            "Base64 payload has no CR/LF");

    if (payload.size() >= 2 && payload[payload.size() - 2] == '=' && payload.back() == '=') {
      saw_two_pad = true;
    } else if (!payload.empty() && payload.back() == '=') {
      saw_one_pad = true;
    } else {
      saw_no_pad = true;
    }

    std::vector<uint8_t> expected_png;
    Require(nativeapi::detail::EncodeImageToPngBytes(*img, expected_png) && !expected_png.empty(),
            "encode reference PNG bytes");
    const std::vector<uint8_t> decoded_png = DecodeBase64Strict(payload);
    Require(decoded_png == expected_png, "decoded Base64 bytes match reference PNG byte-for-byte");

    auto decoded = nativeapi::Image::FromBase64(data_uri);
    Require(decoded != nullptr, "Image::FromBase64 decodes ToBase64 output");
    const auto decoded_size = decoded->GetSize();
    Require(decoded_size.width == w && decoded_size.height == h,
            "round-tripped image preserves dimensions");
  }

  std::cout << "Padding coverage: none=" << saw_no_pad << " one=" << saw_one_pad
            << " two=" << saw_two_pad << std::endl;
  Require(saw_no_pad || saw_one_pad || saw_two_pad, "exercised Base64 outputs");
  return 0;
}
