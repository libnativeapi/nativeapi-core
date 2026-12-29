#include "../src/platform/ios/ios_runtime_detail.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

int g_checks = 0;

void Check(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << std::endl;
    std::exit(1);
  }
  ++g_checks;
}

void TestMultiSceneWindowSelection() {
  using namespace nativeapi::ios::detail;

  int w_bg_key = 1;
  int w_inactive_key = 2;
  int w_active_overlay = 3;
  int w_active_normal = 4;
  int w_active_key = 5;
  int w_hidden_key = 6;
  int w_preferred = 7;

  // 1. Multi-Scene priority: ForegroundActive normal key window wins over
  //    Background, ForegroundInactive, non-normal overlay (e.g. keyboard
  //    window), and hidden windows.
  std::vector<WindowCandidate> candidates = {
      {&w_bg_key, SceneActivationState::Background, true, true, true, true},
      {&w_inactive_key, SceneActivationState::ForegroundInactive, true, true, true, true},
      {&w_active_overlay, SceneActivationState::ForegroundActive, true, true, true, false},
      {&w_active_normal, SceneActivationState::ForegroundActive, false, true, true, true},
      {&w_hidden_key, SceneActivationState::ForegroundActive, true, false, true, true},
      {&w_active_key, SceneActivationState::ForegroundActive, true, true, true, true},
  };
  Check(SelectActiveKeyWindow(nullptr, candidates) == &w_active_key,
        "ForegroundActive normal key window wins");

  // 2. When no active key window exists, normal-level visible active window
  //    beats a key non-normal-level overlay (e.g. UITextEffectsWindow).
  candidates.pop_back();
  Check(SelectActiveKeyWindow(nullptr, candidates) == &w_active_normal,
        "normal-level active window beats non-normal overlay window");

  // 3. ForegroundInactive fallback when no ForegroundActive scene has a window.
  std::vector<WindowCandidate> inactive_only = {
      {&w_bg_key, SceneActivationState::Background, true, true, true, true},
      {&w_inactive_key, SceneActivationState::ForegroundInactive, true, true, true, true},
  };
  Check(SelectActiveKeyWindow(nullptr, inactive_only) == &w_inactive_key,
        "ForegroundInactive beats Background");

  // 4. Valid preferred window wins immediately even if another scene is active.
  WindowCandidate preferred{&w_preferred, SceneActivationState::ForegroundInactive, false, true,
                            true, true};
  Check(SelectActiveKeyWindow(&preferred, candidates) == &w_preferred,
        "valid preferred window takes precedence");

  // 5. Hidden / unattached / rootless preferred window falls back to active scene.
  WindowCandidate hidden_preferred{&w_preferred, SceneActivationState::ForegroundActive, true,
                                   false, true, true};
  Check(SelectActiveKeyWindow(&hidden_preferred, candidates) == &w_active_normal,
        "hidden preferred window falls back to active scene");

  WindowCandidate rootless_preferred{&w_preferred, SceneActivationState::ForegroundActive, true,
                                     true, false, true};
  Check(SelectActiveKeyWindow(&rootless_preferred, candidates) == &w_active_normal,
        "preferred window without rootViewController falls back");

  WindowCandidate unattached_preferred{&w_preferred, SceneActivationState::Unattached, true, true,
                                       true, true};
  Check(SelectActiveKeyWindow(&unattached_preferred, candidates) == &w_active_normal,
        "unattached preferred window falls back");

  // 6. Empty / all-ineligible candidates returns nullptr.
  std::vector<WindowCandidate> ineligible = {
      {&w_hidden_key, SceneActivationState::ForegroundActive, true, false, true, true},
      {&w_bg_key, SceneActivationState::Unattached, true, true, true, true},
      {&w_active_normal, SceneActivationState::ForegroundActive, true, true, false, true},
  };
  Check(SelectActiveKeyWindow(nullptr, ineligible) == nullptr,
        "ineligible windows yield nullptr");
}

struct FakeVC {
  const char* name = "";
  FakeVC* presented = nullptr;
  FakeVC* container_child = nullptr;
  FakeVC* fallback_ancestor = nullptr;
  bool is_being_dismissed = false;
  bool in_window_hierarchy = true;
};

nativeapi::ios::detail::ViewControllerResolverOps MakeFakeOps() {
  using nativeapi::ios::detail::ViewControllerResolverOps;
  ViewControllerResolverOps ops;
  ops.presented = [](void* p) -> void* { return static_cast<FakeVC*>(p)->presented; };
  ops.container_child = [](void* p) -> void* { return static_cast<FakeVC*>(p)->container_child; };
  ops.fallback_ancestor = [](void* p) -> void* {
    return static_cast<FakeVC*>(p)->fallback_ancestor;
  };
  ops.is_being_dismissed = [](void* p) -> bool {
    return static_cast<FakeVC*>(p)->is_being_dismissed;
  };
  ops.is_in_window_hierarchy = [](void* p) -> bool {
    return static_cast<FakeVC*>(p)->in_window_hierarchy;
  };
  return ops;
}

void TestTopPresentingViewControllerResolution() {
  using nativeapi::ios::detail::ResolveTopPresentingViewController;
  const auto ops = MakeFakeOps();

  Check(ResolveTopPresentingViewController(nullptr, ops) == nullptr, "null root returns nullptr");

  // 1. Deep container + stacked modal hierarchy:
  //    TabBar -> Nav -> Leaf -> Modal1 -> ModalNav -> Modal2
  FakeVC tab{"TabBar"};
  FakeVC nav{"Nav"};
  FakeVC leaf{"Leaf"};
  FakeVC modal1{"Modal1"};
  FakeVC modal_nav{"ModalNav"};
  FakeVC modal2{"Modal2"};
  tab.container_child = &nav;
  nav.fallback_ancestor = &tab;
  nav.container_child = &leaf;
  leaf.fallback_ancestor = &nav;
  leaf.presented = &modal1;
  modal1.fallback_ancestor = &leaf;
  modal1.presented = &modal_nav;
  modal_nav.fallback_ancestor = &modal1;
  modal_nav.container_child = &modal2;
  modal2.fallback_ancestor = &modal_nav;

  Check(ResolveTopPresentingViewController(&tab, ops) == &modal2,
        "resolves deepest VC inside stacked modal navigation controller");

  // 2. Modal presented on top of modal2 that is currently being dismissed:
  //    must NOT descend into dismissing_modal (prevents UIKit warning/failure).
  FakeVC dismissing_modal{"DismissingModal"};
  dismissing_modal.fallback_ancestor = &modal2;
  dismissing_modal.is_being_dismissed = true;
  modal2.presented = &dismissing_modal;

  Check(ResolveTopPresentingViewController(&tab, ops) == &modal2,
        "skips presented VC that is being dismissed");

  // 3. Top VC whose view is detached from window hierarchy (viewIfLoaded.window == nil):
  //    unwinds to nearest ancestor that IS in the window hierarchy.
  modal2.in_window_hierarchy = false;
  Check(ResolveTopPresentingViewController(&tab, ops) == &modal_nav,
        "unwinds detached VC to nearest ancestor in window hierarchy");
  modal2.in_window_hierarchy = true;

  // 4. Modal presented directly on TabBar takes precedence over selected tab child.
  FakeVC root_modal{"RootModal"};
  root_modal.fallback_ancestor = &tab;
  tab.presented = &root_modal;
  Check(ResolveTopPresentingViewController(&tab, ops) == &root_modal,
        "presentedViewController on container takes priority over container child");
  tab.presented = nullptr;

  // 5. Root itself detached / dismissing returns nullptr rather than invalid VC.
  FakeVC detached_root{"DetachedRoot"};
  detached_root.in_window_hierarchy = false;
  Check(ResolveTopPresentingViewController(&detached_root, ops) == nullptr,
        "detached root returns nullptr instead of triggering UIKit hierarchy error");

  FakeVC dismissing_root{"DismissingRoot"};
  dismissing_root.is_being_dismissed = true;
  Check(ResolveTopPresentingViewController(&dismissing_root, ops) == nullptr,
        "dismissing root returns nullptr");

  // 6. Cycle protection: malformed cycle must terminate cleanly.
  FakeVC a{"A"};
  FakeVC b{"B"};
  a.presented = &b;
  b.presented = &a;
  void* cycle_result = ResolveTopPresentingViewController(&a, ops);
  Check(cycle_result == &b, "cycle guard terminates without infinite loop");
}

void TestUniversalLinkValidationAndHandlerChains() {
  using namespace nativeapi::ios::detail;

  Check(IsUniversalLinkUrl("https", "https://example.com/invite?id=1"), "https universal link");
  Check(IsUniversalLinkUrl("HTTPS", "HTTPS://example.com/path"), "case-insensitive HTTPS");
  Check(IsUniversalLinkUrl("http", "http://example.com/path"), "http universal link");
  Check(!IsUniversalLinkUrl("myapp", "myapp://open"), "custom scheme is not universal link");
  Check(!IsUniversalLinkUrl("javascript", "javascript:alert(1)"), "javascript scheme rejected");
  Check(!IsUniversalLinkUrl("", "https://example.com"), "empty scheme rejected");
  Check(!IsUniversalLinkUrl("https", ""), "empty absolute URL rejected");

  HandlerChain<std::string, bool> url_chain;
  Check(url_chain.Add(nullptr) == 0, "null URL handler rejected");

  std::vector<std::string> log;
  const auto h1 = url_chain.Add([&](std::string url, bool is_launch) {
    log.push_back("h1:" + url);
    return url.rfind("auth://", 0) == 0 && !is_launch;
  });
  const auto h2 = url_chain.Add([&](std::string, bool) -> bool {
    log.push_back("h2:throw");
    throw std::runtime_error("isolated");
  });
  const auto h3 = url_chain.Add([&](std::string url, bool) {
    log.push_back("h3:" + url);
    return url == "https://example.com/claimed";
  });

  Check(url_chain.Dispatch("auth://callback", false), "auth handler claims callback URL");
  Check(log == std::vector<std::string>({"h1:auth://callback"}), "short-circuit on claim");

  log.clear();
  Check(url_chain.Dispatch("https://example.com/claimed", true),
        "universal link reaches h3 despite throwing h2");
  Check(log.size() == 3, "all three handlers visited before h3 claimed");

  log.clear();
  Check(!url_chain.Dispatch("https://example.com/fallback", true),
        "unclaimed URL returns false for ProtocolHandlerDispatch fallback");

  Check(url_chain.Remove(h1) && url_chain.Remove(h2) && url_chain.Remove(h3),
        "all handlers removed");
  Check(url_chain.Size() == 0, "handler chain empty");
}

}  // namespace

int main() {
  TestMultiSceneWindowSelection();
  TestTopPresentingViewControllerResolution();
  TestUniversalLinkValidationAndHandlerChains();
  std::cout << "ios_runtime_test: PASS (" << g_checks << " checks)" << std::endl;
  return 0;
}
