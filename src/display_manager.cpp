#include "display_manager.h"

#include <utility>

namespace nativeapi {

DisplayManager& DisplayManager::GetInstance() {
  static DisplayManager instance;
  return instance;
}

std::vector<std::shared_ptr<Display>> DisplayManager::GetAll() {
  std::vector<NativeDisplayInfo> natives;
  if (!EnumerateNativeDisplays(natives))
    return {};
  return Reconcile(natives, nullptr, nullptr);
}

std::shared_ptr<Display> DisplayManager::GetPrimary() {
  std::vector<NativeDisplayInfo> natives;
  if (!EnumerateNativeDisplays(natives))
    return nullptr;
  auto displays = Reconcile(natives, nullptr, nullptr);
  for (size_t i = 0; i < natives.size(); ++i) {
    if (natives[i].is_primary) {
      return displays[i];
    }
  }
  return displays.empty() ? nullptr : displays.front();
}

std::shared_ptr<Display> DisplayManager::GetDisplayContaining(Point point) {
  auto displays = GetAll();
  if (displays.empty()) {
    return nullptr;
  }
  std::shared_ptr<Display> boundary_match;
  for (const auto& display : displays) {
    if (!display) {
      continue;
    }
    const Point pos = display->GetPosition();
    const Size size = display->GetSize();
    if (size.width <= 0 || size.height <= 0) {
      continue;
    }
    const double right = pos.x + size.width;
    const double bottom = pos.y + size.height;
    if (point.x >= pos.x && point.x < right && point.y >= pos.y && point.y < bottom) {
      return display;
    }
    if (!boundary_match && point.x >= pos.x && point.x <= right && point.y >= pos.y &&
        point.y <= bottom) {
      boundary_match = display;
    }
  }
  return boundary_match;
}

std::shared_ptr<Display> DisplayManager::GetDisplayAtCursor() {
  if (auto display = GetDisplayContaining(GetCursorPosition())) {
    return display;
  }
  return GetPrimary();
}

std::vector<std::shared_ptr<Display>> DisplayManager::Reconcile(
    const std::vector<NativeDisplayInfo>& natives,
    std::vector<std::shared_ptr<Display>>* added,
    std::vector<std::shared_ptr<Display>>* removed) {
  std::vector<std::shared_ptr<Display>> current;
  current.reserve(natives.size());

  // Defer releasing dropped Display instances outside displays_mutex_.
  std::unordered_map<std::string, std::shared_ptr<Display>> previous;
  {
    std::lock_guard<std::mutex> lock(displays_mutex_);

    std::unordered_map<std::string, std::shared_ptr<Display>> next;
    next.reserve(natives.size());

    for (const auto& native : natives) {
      auto it = displays_.find(native.key);
      std::shared_ptr<Display> display;
      if (it != displays_.end()) {
        display = it->second;
      } else {
        display = std::make_shared<Display>(native.native);
        if (added) {
          added->push_back(display);
        }
      }
      next.emplace(native.key, display);
      current.push_back(std::move(display));
    }

    if (removed) {
      for (const auto& entry : displays_) {
        if (next.find(entry.first) == next.end()) {
          removed->push_back(entry.second);
        }
      }
    }

    previous = std::move(displays_);
    displays_ = std::move(next);
  }

  return current;
}

void DisplayManager::HandleDisplaysChanged() {
  std::vector<std::shared_ptr<Display>> added;
  std::vector<std::shared_ptr<Display>> removed;
  std::vector<NativeDisplayInfo> natives;
  if (!EnumerateNativeDisplays(natives))
    return;
  Reconcile(natives, &added, &removed);
  for (const auto& display : added) {
    Emit<DisplayAddedEvent>(display);
  }
  for (const auto& display : removed) {
    Emit<DisplayRemovedEvent>(display);
  }
}

}  // namespace nativeapi
