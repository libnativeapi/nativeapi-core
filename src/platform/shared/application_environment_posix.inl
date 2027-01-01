#pragma once

#include <cstdlib>
#include "../../application.h"

namespace nativeapi {

std::optional<std::string> Application::GetEnvironmentValue(const std::string& name) const {
  if (name.empty() || name.find_first_of("=\0", 0, 2) != std::string::npos) return std::nullopt;
  const char* value = std::getenv(name.c_str());
  return value ? std::optional<std::string>(value) : std::nullopt;
}

}  // namespace nativeapi
