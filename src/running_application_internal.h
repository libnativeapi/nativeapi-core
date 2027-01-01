#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace nativeapi {
class Image;

namespace detail {
struct RunningApplicationData {
  uint32_t pid = 0;
  std::string identifier;
  std::string name;
  std::shared_ptr<Image> icon;
  bool frontmost = false;
};
}  // namespace detail
}  // namespace nativeapi
