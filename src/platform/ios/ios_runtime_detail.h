#pragma once

// Portable C++17 selection and routing primitives backing the iOS runtime seam.
// Kept free of UIKit/Foundation headers so host unit tests can exercise
// multi-Scene window priority, modal/container VC stack resolution, Universal
// Links validation, and handler chain reentrancy directly under CTest.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nativeapi::ios::detail {

enum class SceneActivationState {
  Unattached = 0,
  Background = 1,
  ForegroundInactive = 2,
  ForegroundActive = 3,
};

struct WindowCandidate {
  void* handle = nullptr;
  SceneActivationState scene_state = SceneActivationState::Unattached;
  bool is_key = false;
  bool is_visible = false;        // !hidden && alpha > 0
  bool has_root_vc = false;       // rootViewController != nil
  bool is_normal_level = true;    // windowLevel == UIWindowLevelNormal
};

inline bool IsEligiblePresentationWindow(const WindowCandidate& candidate) {
  return candidate.handle != nullptr && candidate.is_visible && candidate.has_root_vc &&
         candidate.scene_state != SceneActivationState::Unattached;
}

inline int ScoreWindowCandidate(const WindowCandidate& candidate) {
  // Higher score wins:
  //   Scene tier: ForegroundActive (300) > ForegroundInactive (200) > Background (100)
  //   Normal level bonus: +20 (avoids UITextEffectsWindow / keyboard overlays)
  //   Key window bonus: +10
  int score = 0;
  switch (candidate.scene_state) {
    case SceneActivationState::ForegroundActive:
      score = 300;
      break;
    case SceneActivationState::ForegroundInactive:
      score = 200;
      break;
    case SceneActivationState::Background:
      score = 100;
      break;
    case SceneActivationState::Unattached:
    default:
      return -1;
  }
  if (candidate.is_normal_level)
    score += 20;
  if (candidate.is_key)
    score += 10;
  return score;
}

// Selects the best UIWindow handle for modal presentation.
// A valid, visible preferred window with a root VC wins immediately; otherwise
// candidates are ranked by scene activation tier, normal window level, and key
// window status.
inline void* SelectActiveKeyWindow(const WindowCandidate* preferred,
                                   const std::vector<WindowCandidate>& candidates) {
  if (preferred && IsEligiblePresentationWindow(*preferred))
    return preferred->handle;

  void* best = nullptr;
  int best_score = -1;
  for (const auto& candidate : candidates) {
    if (!IsEligiblePresentationWindow(candidate))
      continue;
    const int score = ScoreWindowCandidate(candidate);
    if (score > best_score) {
      best_score = score;
      best = candidate.handle;
    }
  }
  return best;
}

// Abstracted view-controller query interface for top-most modal resolution.
// The real UIKit implementation supplies lambdas backed by UIViewController
// properties; unit tests supply in-memory graphs.
struct ViewControllerResolverOps {
  // Presented modal child, or nullptr.
  std::function<void*(void*)> presented;
  // Immediate container child (UITabBarController.selectedViewController,
  // UINavigationController.topViewController, or active UISplitViewController
  // detail/child), or nullptr.
  std::function<void*(void*)> container_child;
  // Presenting VC (for modal fallback) or parent VC (for container fallback).
  std::function<void*(void*)> fallback_ancestor;
  // True if the VC is mid-dismissal (isBeingDismissed).
  std::function<bool(void*)> is_being_dismissed;
  // True if the VC's loaded view is attached to a live window hierarchy
  // (viewIfLoaded.window != nil).
  std::function<bool(void*)> is_in_window_hierarchy;
};

// Resolves the top-most visible UIViewController suitable as a presentation
// anchor, never returning a VC that is currently being dismissed or detached
// from the window hierarchy (preventing UIKit's
// "Attempt to present ... whose view is not in the window hierarchy").
inline void* ResolveTopPresentingViewController(void* root,
                                                const ViewControllerResolverOps& ops,
                                                size_t max_depth = 128) {
  if (!root)
    return nullptr;

  void* current = root;
  std::unordered_set<void*> visited;
  visited.insert(current);

  for (size_t step = 0; step < max_depth; ++step) {
    // 1. Always follow presentedViewController first so modals presented on a
    //    container (e.g. tab/nav controller) are reached before its children.
    void* presented = ops.presented ? ops.presented(current) : nullptr;
    if (presented && (!ops.is_being_dismissed || !ops.is_being_dismissed(presented))) {
      if (!visited.insert(presented).second)
        break;
      current = presented;
      continue;
    }

    // 2. Otherwise descend into container controllers (TabBar, Navigation, SplitView).
    void* child = ops.container_child ? ops.container_child(current) : nullptr;
    if (child && (!ops.is_being_dismissed || !ops.is_being_dismissed(child))) {
      if (!visited.insert(child).second)
        break;
      current = child;
      continue;
    }

    break;
  }

  // 3. Verify the resolved VC is neither being dismissed nor detached from the
  //    window hierarchy. Walk back to presenting/parent ancestors if needed.
  std::unordered_set<void*> unwind_visited;
  for (size_t step = 0; current && step < max_depth; ++step) {
    const bool dismissing = ops.is_being_dismissed && ops.is_being_dismissed(current);
    const bool in_hierarchy = !ops.is_in_window_hierarchy || ops.is_in_window_hierarchy(current);
    if (!dismissing && in_hierarchy)
      return current;

    if (!unwind_visited.insert(current).second)
      break;
    current = ops.fallback_ancestor ? ops.fallback_ancestor(current) : nullptr;
  }

  // Final check on root if ancestor chain did not lead back to it.
  if (root && (!ops.is_being_dismissed || !ops.is_being_dismissed(root)) &&
      (!ops.is_in_window_hierarchy || ops.is_in_window_hierarchy(root))) {
    return root;
  }
  return nullptr;
}

// Validates that a Universal Link webpage URL has a non-empty http/https scheme
// and absolute URL string.
inline bool IsUniversalLinkUrl(const std::string& scheme, const std::string& absolute_url) {
  if (scheme.empty() || absolute_url.empty())
    return false;
  std::string lower;
  lower.reserve(scheme.size());
  for (unsigned char c : scheme)
    lower.push_back(static_cast<char>(std::tolower(c)));
  return lower == "https" || lower == "http";
}

// Ordered short-circuiting responsibility chain (thread-safe & reentrancy-safe).
template <typename... Args>
class HandlerChain {
 public:
  using Handler = std::function<bool(Args...)>;

  uint64_t Add(Handler handler) {
    if (!handler)
      return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    const uint64_t token = ++next_token_;
    entries_.push_back(Entry{token, std::make_shared<Handler>(std::move(handler))});
    return token;
  }

  bool Remove(uint64_t token) {
    if (token == 0)
      return false;
    std::shared_ptr<Handler> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->token == token) {
          removed = std::move(it->handler);
          entries_.erase(it);
          break;
        }
      }
    }
    return static_cast<bool>(removed);
  }

  bool Dispatch(Args... args) {
    std::vector<std::shared_ptr<Handler>> snapshot;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      snapshot.reserve(entries_.size());
      for (const auto& entry : entries_)
        snapshot.push_back(entry.handler);
    }
    for (const auto& handler : snapshot) {
      if (!handler || !(*handler))
        continue;
      try {
        if ((*handler)(args...))
          return true;
      } catch (...) {
        // Isolate throwing handlers from Objective-C/UIKit callers.
      }
    }
    return false;
  }

  void Clear() {
    std::vector<Entry> removed;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      removed.swap(entries_);
    }
  }

  size_t Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
  }

 private:
  struct Entry {
    uint64_t token;
    std::shared_ptr<Handler> handler;
  };

  mutable std::mutex mutex_;
  uint64_t next_token_ = 0;
  std::vector<Entry> entries_;
};

}  // namespace nativeapi::ios::detail
