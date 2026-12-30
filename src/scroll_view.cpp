#include "scroll_view.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "view_impl.h"

namespace nativeapi {

namespace detail {

// Platform seam implemented in platform/<os>/scroll_view_<os>.{cpp,mm}.
ViewInternal::NativeControl CreateNativeScrollView();
void AttachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl);
void DetachNativeScrollContent(ViewInternal::Impl& scroll_impl, ViewInternal::Impl& content_impl);
void ApplyNativeScrollContentSize(ViewInternal::Impl& scroll_impl,
                                  ViewInternal::Impl& content_impl,
                                  Size size);
void ApplyNativeScrollPolicy(ViewInternal::Impl& scroll_impl,
                             bool horizontal,
                             bool vertical,
                             bool show_indicators);
void ApplyNativeScrollOffset(ViewInternal::Impl& scroll_impl, Point offset, bool animated);
Point ReadNativeScrollOffset(const ViewInternal::Impl& scroll_impl, Point fallback);
void HookNativeScrollView(ViewInternal::Impl& scroll_impl,
                          std::function<void(double, double)> on_scroll);

}  // namespace detail

namespace {

double SanitizeNonNegative(double value) {
  return (std::isfinite(value) && value > 0.0) ? value : 0.0;
}

}  // namespace

struct ScrollView::ScrollState {
  std::shared_ptr<View> content_view;
  Size content_size{0.0, 0.0};
  bool horizontal = false;
  bool vertical = true;
  bool shows_indicators = true;
  Point offset{0.0, 0.0};
  bool listening = false;
  bool hooked = false;
  bool suppress_events = false;
  std::function<void(double, double)> handler;

  void UpdateHook(ScrollView& owner) {
    const bool want = listening || static_cast<bool>(handler);
    if (want == hooked) {
      return;
    }
    hooked = want;
    if (want) {
      detail::HookNativeScrollView(ViewInternal::Of(owner), [this, &owner](double x, double y) {
        if (suppress_events) {
          return;
        }
        offset = {SanitizeNonNegative(x), SanitizeNonNegative(y)};
        auto keep_alive = owner.weak_from_this().lock();
        auto cb = handler;
        if (listening) {
          ViewInternal::Of(owner).Emit(
              ScrollViewScrolledEvent(owner.GetId(), offset.x, offset.y));
        }
        if (cb) {
          cb(offset.x, offset.y);
        }
      });
    } else {
      detail::HookNativeScrollView(ViewInternal::Of(owner), {});
    }
  }
};

ScrollView::ScrollView()
    : View(detail::CreateNativeScrollView()), scroll_state_(std::make_unique<ScrollState>()) {
  pimpl_->is_scroll_viewport = true;
  scroll_state_->content_view = std::make_shared<View>();
  ViewInternal::Of(*scroll_state_->content_view).scroll_host = this;
  detail::AttachNativeScrollContent(ViewInternal::Of(*this),
                                    ViewInternal::Of(*scroll_state_->content_view));
  detail::ApplyNativeScrollPolicy(ViewInternal::Of(*this), scroll_state_->horizontal,
                                  scroll_state_->vertical, scroll_state_->shows_indicators);
}

ScrollView::~ScrollView() {
  if (scroll_state_) {
    if (scroll_state_->hooked) {
      scroll_state_->hooked = false;
      detail::HookNativeScrollView(ViewInternal::Of(*this), {});
    }
    if (scroll_state_->content_view) {
      ViewInternal::Of(*scroll_state_->content_view).scroll_host = nullptr;
      detail::DetachNativeScrollContent(ViewInternal::Of(*this),
                                        ViewInternal::Of(*scroll_state_->content_view));
    }
  }
}

std::shared_ptr<View> ScrollView::GetContentView() const {
  return scroll_state_->content_view;
}

void ScrollView::SetContentSize(Size size) {
  const Size clamped{SanitizeNonNegative(size.width), SanitizeNonNegative(size.height)};
  scroll_state_->content_size = clamped;
  pimpl_->scroll_content_size = clamped;
  auto& content_impl = ViewInternal::Of(*scroll_state_->content_view);
  content_impl.requested_frame = Rectangle{0.0, 0.0, clamped.width, clamped.height};
  content_impl.has_requested_frame = true;
  detail::ApplyNativeScrollContentSize(ViewInternal::Of(*this), content_impl, clamped);
}

Size ScrollView::GetContentSize() const {
  return scroll_state_->content_size;
}

void ScrollView::SetScrollAxes(bool horizontal, bool vertical) {
  scroll_state_->horizontal = horizontal;
  scroll_state_->vertical = vertical;
  detail::ApplyNativeScrollPolicy(ViewInternal::Of(*this), horizontal, vertical,
                                  scroll_state_->shows_indicators);
}

bool ScrollView::IsHorizontalScrollEnabled() const {
  return scroll_state_->horizontal;
}

bool ScrollView::IsVerticalScrollEnabled() const {
  return scroll_state_->vertical;
}

void ScrollView::SetShowsScrollIndicators(bool show) {
  scroll_state_->shows_indicators = show;
  detail::ApplyNativeScrollPolicy(ViewInternal::Of(*this), scroll_state_->horizontal,
                                  scroll_state_->vertical, show);
}

bool ScrollView::GetShowsScrollIndicators() const {
  return scroll_state_->shows_indicators;
}

void ScrollView::SetScrollOffset(Point offset, bool animated) {
  const Point clamped{SanitizeNonNegative(offset.x), SanitizeNonNegative(offset.y)};
  scroll_state_->offset = clamped;
  scroll_state_->suppress_events = true;
  detail::ApplyNativeScrollOffset(ViewInternal::Of(*this), clamped, animated);
  scroll_state_->offset =
      detail::ReadNativeScrollOffset(ViewInternal::Of(*this), scroll_state_->offset);
  scroll_state_->suppress_events = false;
}

Point ScrollView::GetScrollOffset() const {
  return detail::ReadNativeScrollOffset(*pimpl_, scroll_state_->offset);
}

void ScrollView::SetScrolledHandler(std::optional<std::function<void(double, double)>> handler) {
  scroll_state_->handler = handler ? std::move(*handler) : std::function<void(double, double)>{};
  scroll_state_->UpdateHook(*this);
}

void ScrollView::StartEventListening() {
  View::StartEventListening();
  scroll_state_->listening = true;
  scroll_state_->UpdateHook(*this);
}

void ScrollView::StopEventListening() {
  scroll_state_->listening = false;
  scroll_state_->UpdateHook(*this);
  View::StopEventListening();
}

}  // namespace nativeapi
