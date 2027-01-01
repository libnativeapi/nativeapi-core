// Owned-popup preset (Window::SetPopupWindow) and the parent-close cascade.
// Pure shared code: the preset forwards to the existing Window setters and the
// cascade listens for the parent's WindowClosedEvent, so no platform file is
// involved (platform-seam.md, form 1).
#include <memory>
#include <unordered_set>
#include <utility>

#include "window.h"

namespace nativeapi {

// Replaced on every SetPopupWindow() and destroyed with the Window, which is
// what unsubscribes the cascade from the parent.
struct Window::PopupBinding {
  PopupWindowOptions options;
  std::weak_ptr<Window> parent;
  size_t closed_listener = 0;

  ~PopupBinding() {
    // The parent may already be shut down (registry teardown): RemoveListener()
    // then simply finds nothing. Never runs from inside the cascade itself,
    // which only calls Close() on the popup.
    if (auto owner = parent.lock())
      owner->RemoveListener(closed_listener);
  }
};

bool Window::SetPopupWindow(std::shared_ptr<Window> parent, const PopupWindowOptions& options) {
  // Some platforms delay attaching the child until the windows are shown.
  // Check logical parents as well as the platform's current native owner.
  std::unordered_set<WindowId> visited{GetId()};
  for (auto ancestor = parent; ancestor; ancestor = ancestor->GetParentWindow()) {
    if (!visited.insert(ancestor->GetId()).second) return false;
  }
  // Drop the previous cascade first so a re-configured popup never keeps two.
  popup_binding_.reset();

  SetFrameless(options.frameless);
  SetNonActivating(options.non_activating);
  SetVisibleInTaskbar(options.visible_in_taskbar);
  SetHasShadow(options.has_shadow);
  SetLevel(options.level);
  SetLightDismiss(options.light_dismiss);

  // nullptr detaches: the platform owner is cleared as well, otherwise an
  // owned window would still be destroyed with its former parent on Windows.
  const bool parent_established = SetParentWindow(parent);

  auto binding = std::make_shared<PopupBinding>();
  binding->options = options;
  if (parent && parent_established) {
    // Observe the original instance, including windows created outside the registry.
    const auto weak_popup = weak_from_this();
    const WindowId parent_id = parent->GetId();
    const std::weak_ptr<PopupBinding> weak_binding = binding;
    binding->parent = parent;
    auto cascade = [parent_id, weak_binding](Window& target) {
      auto current_binding = weak_binding.lock();
      if (!current_binding || target.popup_binding_ != current_binding)
        return;
      // Detached in the meantime (SetParentWindow(nullptr) or a new owner):
      // the former parent's close must not close it any more.
      // Some platforms clear the native owner before delivering
      // WindowClosedEvent, so allow a cleared native owner when the logical
      // binding still matches, while guarding against a different native owner.
      if (std::shared_ptr<Window> owner = target.GetParentWindow();
          owner && owner->GetId() != parent_id) {
        return;
      }
      target.Close();
    };
    if (!weak_popup.expired()) {
      binding->closed_listener = parent->AddListener<WindowClosedEvent>(
          [weak_popup, parent_id, cascade](const WindowClosedEvent& event) {
            if (event.GetWindowId() != parent_id)
              return;
            if (auto popup = weak_popup.lock())
              cascade(*popup);
          });
    } else {
      auto guarded = CreateGuardedCallback<>(std::function<void()>([this, cascade] {
        cascade(*this);
      }));
      binding->closed_listener = parent->AddListener<WindowClosedEvent>(
          [parent_id, guarded = std::move(guarded)](const WindowClosedEvent& event) {
            if (event.GetWindowId() != parent_id)
              return;
            guarded();
          });
    }
  }
  popup_binding_ = std::move(binding);
  return parent_established;
}

bool Window::IsPopupWindow() const {
  return popup_binding_ != nullptr && !popup_binding_->parent.expired();
}

PopupWindowOptions Window::GetPopupWindowOptions() const {
  return popup_binding_ ? popup_binding_->options : PopupWindowOptions();
}

void Window::InvalidatePopupBindingIfParentChanged(const std::shared_ptr<Window>& parent) {
  if (!popup_binding_)
    return;
  auto current_parent = popup_binding_->parent.lock();
  if (!parent || !current_parent || current_parent->GetId() != parent->GetId()) {
    popup_binding_.reset();
  }
}

}  // namespace nativeapi
