#include "window_wasi.h"

#include <algorithm>
#include <cmath>
#include "../../window_property_dispatch.h"
#include "../../window_registry.h"

namespace nativeapi {
namespace wasi {
WindowHost& Host() {
  static WindowHost host;
  return host;
}

std::shared_ptr<WindowState> Find(WindowId id) {
  for (auto& state : Host().stack)
    if (state->id == id)
      return state;
  return nullptr;
}

void Notify(const WindowEvent& event) {
  // A listener can remove the last subscription during dispatch.
  if (auto sink = Host().sink)
    sink(event);
}

void Present(const WindowState& state) {
  auto& host = Host();
  for (size_t i = 0; i < host.stack.size(); ++i) {
    if (host.stack[i].get() == &state) {
      host.present(state, i, state.id == host.focused);
      return;
    }
  }
}

void Restack() {
  auto& host = Host();
  auto& stack = host.stack;
  auto normal =
      std::stable_partition(stack.begin(), stack.end(), [](const auto& s) { return s->bottom; });
  std::stable_partition(normal, stack.end(), [](const auto& s) { return !s->top; });
  for (size_t i = 0; i < stack.size(); ++i)
    host.present(*stack[i], i, stack[i]->id == host.focused);
}

void Activate(WindowId id) {
  auto& host = Host();
  auto previous = host.focused;
  auto& stack = host.stack;
  if (id) {
    auto it = std::find_if(stack.begin(), stack.end(), [id](const auto& s) { return s->id == id; });
    if (it == stack.end() || !(*it)->visible || !(*it)->focusable)
      return;
    if (id == previous && (it + 1 == stack.end() || (*it)->bottom))
      return;
    std::rotate(it, it + 1, stack.end());
  }
  host.focused = id;
  Restack();
  if (previous == id)
    return;
  if (previous)
    Notify(WindowBlurredEvent(previous));
  if (id && host.focused == id)
    Notify(WindowFocusedEvent(id));
}

void FocusNext(WindowId id) {
  auto& host = Host();
  if (host.focused != id)
    return;
  for (auto it = host.stack.rbegin(); it != host.stack.rend(); ++it) {
    if ((*it)->visible && (*it)->focusable) {
      Activate((*it)->id);
      return;
    }
  }
  Activate(0);
}

void Destroy(WindowId id) {
  auto state = Find(id);
  if (!state)
    return;
  auto& host = Host();
  state->close->Invalidate();
  host.stack.erase(std::find(host.stack.begin(), host.stack.end(), state));
  WindowRegistry::GetInstance().Remove(id);
  if (host.primary == id)
    host.primary = 0;
  host.remove(id);
  if (!host.detaching) {
    if (host.focused == id)
      FocusNext(id);
    else
      Restack();
  }
  if (state->shown)
    Notify(WindowClosedEvent(id));
}

// Fit the minimum to the available desktop. The host can scale content when
// the entire viewport is smaller than a window's minimum.
static Rectangle Constrain(Rectangle frame, Size minimum, Size viewport) {
  frame.width = std::min(std::max(frame.width, minimum.width), viewport.width);
  frame.height = std::min(std::max(frame.height, minimum.height), viewport.height);
  return frame;
}

static Rectangle FitToHost(Rectangle frame, Size minimum) {
  const auto size = Host().size;
  frame = Constrain(frame, minimum, size);
  frame.x = std::clamp(frame.x, 0.0, size.width - frame.width);
  frame.y = std::clamp(frame.y, 0.0, size.height - frame.height);
  return frame;
}

void SetFrame(const std::shared_ptr<WindowState>& state, Rectangle next) {
  auto old = state->bounds;
  state->bounds = next;
  Present(*state);
  if (old.x != next.x || old.y != next.y)
    Notify(WindowMovedEvent(state->id, {next.x, next.y}));
  if (state->close->IsAlive() && (old.width != next.width || old.height != next.height) &&
      state->bounds.width == next.width && state->bounds.height == next.height)
    Notify(WindowResizedEvent(state->id, {next.width, next.height}));
}

void ResizeHost(Size size) {
  if (!std::isfinite(size.width) || !std::isfinite(size.height) || size.width <= 0 ||
      size.height <= 0)
    return;
  Host().size = size;
  auto snapshot = Host().stack;
  for (auto& state : snapshot) {
    if (!state->close->IsAlive())
      continue;
    if (state->maximized) {
      state->restored = FitToHost(state->restored, state->minimum);
      SetFrame(state, {0, 0, size.width, size.height});
    } else {
      SetFrame(state, FitToHost(state->bounds, state->minimum));
    }
  }
}

void* Create() {
  auto& host = Host();
  if (!host.present || !host.remove || host.detaching)
    return nullptr;
  auto id = IdAllocator::Allocate<Window>();
  if (!id)
    return nullptr;
  auto state = std::make_shared<WindowState>();
  state->id = id;
  state->close = detail::WindowCloseState::Create(
      id,
      [](std::function<void()> task) {
        task();
        return true;
      },
      [id] { return Find(id) != nullptr; });
  auto size = host.size;
  double w = std::min(size.width, 640.0), h = std::min(size.height, 480.0);
  state->bounds = {(size.width - w) / 2, (size.height - h) / 2, w, h};
  if (host.stack.empty())
    host.primary = id;
  host.stack.push_back(state);
  // Opaque ID token, never dereferenced. A stale token cannot alias a new allocation.
  void* token = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
  auto window = std::make_shared<Window>(token);
  WindowRegistry::GetInstance().Add(id, window);
  detail::WindowPropertyDispatch::Refresh(*window);
  Present(*state);
  return token;
}
}  // namespace wasi

class Window::Impl {
 public:
  explicit Impl(void* token) : state_(wasi::Find(reinterpret_cast<uintptr_t>(token))) {}
  std::shared_ptr<wasi::WindowState> State() const {
    return state_ && state_->close->IsAlive() ? state_ : nullptr;
  }
  void Update(const Window& window, bool wasi::WindowState::* property, bool value) {
    auto s = State();
    if (!s || s.get()->*property == value)
      return;
    s.get()->*property = value;
    wasi::Present(*s);
    detail::WindowPropertyDispatch::Refresh(window);
  }

 private:
  std::shared_ptr<wasi::WindowState> state_;
};

Window::Window() : Window(wasi::Create()) {}
Window::Window(void* token) : pimpl_(std::make_unique<Impl>(token)) {}
Window::~Window() {
  ShutdownEmitter();
}
WindowNumber Window::GetNativeNumber() const {
  return 0;
}
WindowId Window::GetId() const {
  auto s = pimpl_->State();
  return s ? s->id : IdAllocator::kInvalidId;
}
void Window::Focus() {
  if (auto s = pimpl_->State())
    wasi::Activate(s->id);
}
void Window::Blur() {
  if (IsFocused())
    wasi::Activate(0);
}
bool Window::IsFocused() const {
  auto id = GetId();
  return id && id == wasi::Host().focused;
}
uint32_t Window::GetCurrentModifiers() const {
  return 0;
}
bool Window::IsCapsLockOn() const {
  return false;
}
void Window::StartModifierObservation() {}
void Window::StopModifierObservation() {}
WindowFocusId Window::SaveFocus() {
  return IdAllocator::kInvalidId;
}
void Window::ClearFocus() {}
bool Window::RestoreFocus(WindowFocusId /*focus_id*/) {
  return false;
}
bool Window::DiscardSavedFocus(WindowFocusId /*focus_id*/) {
  return false;
}
bool Window::IsTextComposing() const {
  return false;
}
void Window::Show() {
  auto id = GetId();
  ShowInactive();
  if (id)
    wasi::Activate(id);
}
void Window::ShowInactive() {
  auto s = pimpl_->State();
  if (!s || s->visible)
    return;
  bool first = !s->shown, restored = s->minimized;
  s->visible = s->shown = true;
  s->minimized = false;
  wasi::Present(*s);
  if (first)
    wasi::Notify(WindowCreatedEvent(s->id));
  if (restored)
    wasi::Notify(WindowRestoredEvent(s->id));
}
void Window::Hide() {
  auto s = pimpl_->State();
  if (!s)
    return;
  s->visible = s->minimized = false;
  wasi::Present(*s);
  wasi::FocusNext(s->id);
}
bool Window::IsVisible() const {
  auto s = pimpl_->State();
  return s && s->visible;
}
WindowOcclusionState Window::GetOcclusionState() const {
  return WindowOcclusionState::Unknown;
}
bool Window::IsOcclusionStateSupported() {
  return false;
}
void Window::Maximize() {
  auto s = pimpl_->State();
  if (!s || s->maximized || !s->maximizable)
    return;
  s->restored = s->bounds;
  s->maximized = true;
  auto size = wasi::Host().size;
  wasi::SetFrame(s, {0, 0, size.width, size.height});
  if (s->close->IsAlive() && s->maximized)
    wasi::Notify(WindowMaximizedEvent(s->id));
}
void Window::Unmaximize() {
  auto s = pimpl_->State();
  if (!s || !s->maximized)
    return;
  s->maximized = false;
  wasi::SetFrame(s, s->restored);
  if (s->close->IsAlive() && !s->maximized)
    wasi::Notify(WindowRestoredEvent(s->id));
}
bool Window::IsMaximized() const {
  auto s = pimpl_->State();
  return s && s->maximized;
}
void Window::Minimize() {
  auto s = pimpl_->State();
  if (!s || !s->visible || !s->minimizable)
    return;
  s->minimized = true;
  s->visible = false;
  wasi::Present(*s);
  wasi::FocusNext(s->id);
  if (s->close->IsAlive() && s->minimized)
    wasi::Notify(WindowMinimizedEvent(s->id));
}
void Window::Restore() {
  if (IsMinimized())
    Show();
}
bool Window::IsMinimized() const {
  auto s = pimpl_->State();
  return s && s->minimized;
}
void Window::SetFullScreen(bool is_full_screen) {}
bool Window::IsFullScreen() const {
  return false;
}
void Window::SetBounds(Rectangle bounds) {
  auto s = pimpl_->State();
  if (!s || !std::isfinite(bounds.x) || !std::isfinite(bounds.y) || !std::isfinite(bounds.width) ||
      !std::isfinite(bounds.height) || bounds.width <= 0 || bounds.height <= 0)
    return;
  bounds = wasi::Constrain(bounds, s->minimum, wasi::Host().size);
  if (s->maximized)
    s->restored = bounds;
  else
    wasi::SetFrame(s, bounds);
}
Rectangle Window::GetBounds() const {
  auto s = pimpl_->State();
  return s ? s->bounds : Rectangle{};
}
void Window::SetSize(Size size, bool) {
  auto s = pimpl_->State();
  if (!s)
    return;
  auto b = s->maximized ? s->restored : s->bounds;
  // A content-driven resize keeps its anchor until it reaches a desktop edge.
  if (size.width > 0 && size.height > 0 && std::isfinite(size.width) && std::isfinite(size.height))
    SetBounds(wasi::FitToHost({b.x, b.y, size.width, size.height}, s->minimum));
}
Size Window::GetSize() const {
  auto b = GetBounds();
  return {b.width, b.height};
}
void Window::SetContentSize(Size size) {
  if (size.height > 0)
    SetSize({size.width, size.height + GetFrameInsets().top}, false);
}
Size Window::GetContentSize() const {
  auto b = GetContentBounds();
  return {b.width, b.height};
}
void Window::SetContentBounds(Rectangle b) {
  if (b.height <= 0)
    return;
  auto top = GetFrameInsets().top;
  SetBounds({b.x, b.y - top, b.width, b.height + top});
}
Rectangle Window::GetContentBounds() const {
  auto b = GetBounds();
  auto top = GetFrameInsets().top;
  return {b.x, b.y + top, b.width, std::max(0.0, b.height - top)};
}
Point Window::ClientToScreen(Point p) const {
  if (!GetId())
    return {};
  auto b = GetContentBounds();
  return {b.x + p.x, b.y + p.y};
}
Point Window::ScreenToClient(Point p) const {
  if (!GetId())
    return {};
  auto b = GetContentBounds();
  return {p.x - b.x, p.y - b.y};
}
EdgeInsets Window::GetFrameInsets() const {
  auto s = pimpl_->State();
  return {s ? s->TitleInset() : 0, 0, 0, 0};
}
void Window::SetMinimumSize(Size size) {
  auto s = pimpl_->State();
  if (!s || !std::isfinite(size.width) || !std::isfinite(size.height) || size.width < 0 ||
      size.height < 0)
    return;
  s->minimum = size;
  SetBounds(s->maximized ? s->restored : s->bounds);
  if (s->maximized)
    wasi::Present(*s);
  detail::WindowPropertyDispatch::Refresh(*this);
}
Size Window::GetMinimumSize() const {
  auto s = pimpl_->State();
  return s ? s->minimum : Size{};
}
void Window::SetMaximumSize(Size size) {}
Size Window::GetMaximumSize() const {
  return {};
}
void Window::SetResizable(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::resizable, value);
}
bool Window::IsResizable() const {
  auto s = pimpl_->State();
  return s && s->resizable;
}
void Window::SetMovable(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::movable, value);
}
bool Window::IsMovable() const {
  auto s = pimpl_->State();
  return s && s->movable;
}
void Window::SetMinimizable(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::minimizable, value);
}
bool Window::IsMinimizable() const {
  auto s = pimpl_->State();
  return s && s->minimizable;
}
void Window::SetMaximizable(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::maximizable, value);
}
bool Window::IsMaximizable() const {
  auto s = pimpl_->State();
  return s && s->maximizable;
}
void Window::SetFullScreenable(bool is_full_screenable) {}
bool Window::IsFullScreenable() const {
  return false;
}
void Window::SetClosable(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::closable, value);
}
bool Window::IsClosable() const {
  auto s = pimpl_->State();
  return s && s->closable;
}
void Window::SetWindowControlButtonsVisible(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::controls, value);
}
bool Window::IsWindowControlButtonsVisible() const {
  auto s = pimpl_->State();
  return s && s->controls && !s->frameless;
}
void Window::SetAlwaysOnTop(bool value) {
  auto s = pimpl_->State();
  if (!s || s->top == value)
    return;
  s->top = value;
  if (value)
    s->bottom = false;
  wasi::Restack();
  detail::WindowPropertyDispatch::Refresh(*this);
}
bool Window::IsAlwaysOnTop() const {
  auto s = pimpl_->State();
  return s && s->top;
}
bool Window::SetLevel(WindowLevel /*level*/) {
  return false;
}
WindowLevel Window::GetLevel() const {
  return WindowLevel::Normal;
}
void Window::SetAlwaysOnBottom(bool value) {
  auto s = pimpl_->State();
  if (!s || s->bottom == value)
    return;
  s->bottom = value;
  if (value)
    s->top = false;
  wasi::Restack();
  detail::WindowPropertyDispatch::Refresh(*this);
}
bool Window::IsAlwaysOnBottom() const {
  auto s = pimpl_->State();
  return s && s->bottom;
}
bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  return false;
}
std::shared_ptr<Window> Window::GetParentWindow() const {
  return nullptr;
}
void Window::SetAspectRatio(double aspect_ratio) {}
double Window::GetAspectRatio() const {
  return 0;
}
void Window::SetNonActivating(bool is_non_activating) {}
bool Window::IsNonActivating() const {
  return false;
}
bool Window::SetLightDismiss(bool /*is_light_dismiss*/) {
  return false;
}
bool Window::IsLightDismiss() const {
  return false;
}
void Window::SetPosition(Point point) {
  auto s = pimpl_->State();
  if (!s)
    return;
  auto b = s->maximized ? s->restored : s->bounds;
  SetBounds({point.x, point.y, b.width, b.height});
}
Point Window::GetPosition() const {
  auto b = GetBounds();
  return {b.x, b.y};
}
void Window::Center() {
  auto s = pimpl_->State();
  if (!s)
    return;
  auto b = s->maximized ? s->restored : s->bounds;
  auto size = wasi::Host().size;
  SetPosition({(size.width - b.width) / 2, (size.height - b.height) / 2});
}
void Window::SetTitle(std::string title) {
  auto s = pimpl_->State();
  if (!s || title == s->title)
    return;
  s->title = std::move(title);
  wasi::Present(*s);
  detail::WindowPropertyDispatch::Refresh(*this);
}
std::string Window::GetTitle() const {
  auto s = pimpl_->State();
  return s ? s->title : "";
}
bool Window::SetFrameless(bool value) {
  pimpl_->Update(*this, &wasi::WindowState::frameless, value);
  return GetId() != 0;
}
bool Window::IsFrameless() const {
  auto s = pimpl_->State();
  return s && s->frameless;
}
void Window::SetTitleBarStyle(TitleBarStyle style) {
  auto s = pimpl_->State();
  if (!s || s->title_bar_style == style)
    return;
  s->title_bar_style = style;
  s->controls = style == TitleBarStyle::Normal;
  wasi::Present(*s);
  detail::WindowPropertyDispatch::Refresh(*this);
}
TitleBarStyle Window::GetTitleBarStyle() const {
  auto s = pimpl_->State();
  return s ? s->title_bar_style : TitleBarStyle::Normal;
}
bool Window::SetContentUnderTitleBar(bool is_content_under_title_bar) {
  return false;
}
bool Window::IsContentUnderTitleBar() const {
  return false;
}
bool Window::SetContentProtection(bool /*is_content_protected*/) {
  return false;
}
bool Window::IsContentProtected() const {
  return false;
}
bool Window::IsContentProtectionSupported() {
  return false;
}
bool Window::SetCornerPreference(WindowCornerPreference /*preference*/) {
  return false;
}
WindowCornerPreference Window::GetCornerPreference() const {
  return WindowCornerPreference::Default;
}
bool Window::IsCornerPreferenceSupported() {
  return false;
}
bool Window::IsContentUnderTitleBarSupported() {
  return false;
}
void Window::SetHasShadow(bool has_shadow) {}
bool Window::HasShadow() const {
  return false;
}
void Window::SetOpacity(float opacity) {}
float Window::GetOpacity() const {
  return 0;
}
bool Window::SetVisualEffect(VisualEffect effect) {
  return false;
}
VisualEffect Window::GetVisualEffect() const {
  return VisualEffect::None;
}
bool Window::IsVisualEffectSupported(VisualEffect effect) {
  return false;
}
bool Window::SetBrightness(Brightness /*brightness*/) {
  return false;
}
Brightness Window::GetBrightness() const {
  return Brightness::System;
}
bool Window::IsBrightnessSupported() {
  return false;
}
bool Window::IsStatusBarWindow() const {
  return false;
}
void Window::SetBackgroundColor(const Color& color) {}
Color Window::GetBackgroundColor() const {
  return {};
}
void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {}
bool Window::IsVisibleOnAllWorkspaces() const {
  return false;
}
void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {}
bool Window::IsVisibleInTaskbar() const {
  return false;
}
bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  return false;
}
bool Window::IsIgnoreMouseEvents() const {
  return false;
}
bool Window::IsMouseMoveForwardingEnabled() const {
  return false;
}
bool Window::IsMouseMoveForwardingSupported() {
  return false;
}
void Window::SetFocusable(bool value) {
  auto s = pimpl_->State();
  if (!s || value == s->focusable)
    return;
  s->focusable = value;
  wasi::Present(*s);
  if (!value)
    wasi::FocusNext(s->id);
}
bool Window::IsFocusable() const {
  auto s = pimpl_->State();
  return s && s->focusable;
}
bool Window::ShowSystemMenu(Point /*position*/) {
  return false;
}
bool Window::IsSystemMenuSupported() {
  return false;
}
bool Window::SetMaximizeButtonBounds(Rectangle) {
  return false;
}
Rectangle Window::GetMaximizeButtonBounds() const {
  return {};
}
bool Window::IsMaximizeButtonBoundsSupported() {
  return false;
}
bool Window::PerformTitleBarDoubleClick() {
  return false;
}
void Window::StartDragging() {}
void Window::StartResizing(ResizeEdge edge) {}
void* Window::GetNativeObjectInternal() const {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(GetId()));
}
bool Window::SetShape(std::shared_ptr<WindowShape> shape) {
  return false;
}
bool Window::IsShaped() const {
  return false;
}
bool Window::IsShapeSupported() {
  return false;
}
bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) {
  return false;
}
bool Window::IsInputShaped() const {
  return false;
}
bool Window::IsInputShapeSupported() {
  return false;
}
bool Window::SetTitleBarColors(const Color&, const Color&) {
  return false;
}
bool Window::ResetTitleBarColors() {
  return false;
}
bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) {
  return false;
}
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const {
  return nullptr;
}
bool Window::SetMaximizedVertically(bool) {
  return false;
}
bool Window::IsMaximizedVertically() const {
  return false;
}
bool Window::IsVerticalMaximizeSupported() {
  return false;
}
bool Window::Dock(WindowDockSide, double) {
  return false;
}
bool Window::Undock() {
  return false;
}
WindowDockSide Window::GetDockSide() const {
  return WindowDockSide::None;
}
bool Window::IsDockingSupported() {
  return false;
}
bool Window::AnimateBounds(Rectangle) {
  return false;
}
bool Window::IsBoundsAnimationSupported() {
  return false;
}
bool Window::SetVisibleOnFullScreen(bool) {
  return false;
}
bool Window::IsVisibleOnFullScreen() const {
  return false;
}
bool Window::IsVisibleOnFullScreenSupported() {
  return false;
}
bool Window::GrabKeyboard() {
  return false;
}
bool Window::UngrabKeyboard() {
  return false;
}
bool Window::IsKeyboardGrabbed() const {
  return false;
}
bool Window::IsKeyboardGrabSupported() {
  return false;
}
}  // namespace nativeapi
