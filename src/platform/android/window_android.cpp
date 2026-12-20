#include <android/native_window.h>
#include <iostream>
#include "../../foundation/log.h"
#include "../../window.h"
#include "../../window_manager.h"


namespace nativeapi {

// Private implementation class
class Window::Impl {
 public:
  Impl(ANativeWindow* window) : native_window_(window) {}
  ANativeWindow* native_window_;
};

Window::Window() : pimpl_(std::make_unique<Impl>(nullptr)) {}

Window::Window(void* window)
    : pimpl_(std::make_unique<Impl>(static_cast<ANativeWindow*>(window))) {}

Window::~Window() {
  ShutdownEmitter();
}

WindowNumber Window::GetNativeNumber() const {
  return 0;
}

WindowId Window::GetId() const {
  if (!pimpl_->native_window_) {
    return IdAllocator::kInvalidId;
  }

  // Store the allocated ID in a static map to ensure consistency
  static std::unordered_map<ANativeWindow*, WindowId> window_id_map;
  static std::mutex map_mutex;

  std::lock_guard<std::mutex> lock(map_mutex);
  auto it = window_id_map.find(pimpl_->native_window_);
  if (it != window_id_map.end()) {
    return it->second;
  }

  // Allocate new ID using the IdAllocator
  WindowId new_id = IdAllocator::Allocate<Window>();
  if (new_id != IdAllocator::kInvalidId) {
    window_id_map[pimpl_->native_window_] = new_id;
  }
  return new_id;
}

void Window::Focus() {
  if (pimpl_->native_window_) {
    // On Android, focus is managed by the Activity lifecycle
    // This is a no-op as the Activity manager handles focus
  }
}

void Window::Blur() {
  if (pimpl_->native_window_) {
    // On Android, blur is managed by the Activity lifecycle
  }
}

bool Window::IsFocused() const {
  // Android manages focus through the Activity lifecycle
  // We cannot reliably query focus state from NDK
  return pimpl_->native_window_ != nullptr;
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
  if (pimpl_->native_window_) {
    // On Android, visibility is managed by the Activity lifecycle
    // This would typically trigger onWindowShown callback in Java
  }
}

void Window::ShowInactive() {
  if (pimpl_->native_window_) {
    // Same as Show on Android
    Show();
  }
}

void Window::Hide() {
  if (pimpl_->native_window_) {
    // On Android, visibility is managed by the Activity lifecycle
  }
}

bool Window::IsVisible() const {
  return pimpl_->native_window_ != nullptr;
}

WindowOcclusionState Window::GetOcclusionState() const {
  return WindowOcclusionState::Unknown;
}

bool Window::IsOcclusionStateSupported() {
  return false;
}

void Window::Maximize() {
  // Maximize is not applicable to Android Activities
}

void Window::Unmaximize() {
  // Unmaximize is not applicable to Android Activities
}

bool Window::IsMaximized() const {
  // Android Activities are typically fullscreen or windowed
  return false;
}

void Window::Minimize() {
  // On Android, this would move the Activity to background
  if (pimpl_->native_window_) {
  }
}

void Window::Restore() {
  // On Android, restore would bring Activity to foreground
  if (pimpl_->native_window_) {
  }
}

bool Window::IsMinimized() const {
  // Cannot reliably determine minimized state from NDK
  return false;
}

void Window::SetFullScreen(bool is_full_screen) {
  // On Android, fullscreen is managed through Activity flags
  if (pimpl_->native_window_) {
  }
}

bool Window::IsFullScreen() const {
  // Cannot reliably determine fullscreen state from NDK
  return false;
}

void Window::SetBounds(Rectangle bounds) {
  if (pimpl_->native_window_) {
    // Android windows resize is handled by the system
  }
}

Rectangle Window::GetBounds() const {
  if (!pimpl_->native_window_) {
    return Rectangle{0.0, 0.0, 0.0, 0.0};
  }

  // Get window dimensions from ANativeWindow
  int32_t width = ANativeWindow_getWidth(pimpl_->native_window_);
  int32_t height = ANativeWindow_getHeight(pimpl_->native_window_);
  if (width < 0 || height < 0) {
    NATIVEAPI_LOG_WARN("Window", "ANativeWindow_getWidth/Height failed: width="
                                     << width << " height=" << height);
  }

  return Rectangle{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)};
}

void Window::SetSize(Size size, bool animate) {
  if (pimpl_->native_window_) {
    // Size is managed by the Activity/View system
  }
}

Size Window::GetSize() const {
  if (!pimpl_->native_window_) {
    return Size{0.0, 0.0};
  }

  int32_t width = ANativeWindow_getWidth(pimpl_->native_window_);
  int32_t height = ANativeWindow_getHeight(pimpl_->native_window_);
  if (width < 0 || height < 0) {
    NATIVEAPI_LOG_WARN("Window", "ANativeWindow_getWidth/Height failed: width="
                                     << width << " height=" << height);
  }

  return Size{static_cast<double>(width), static_cast<double>(height)};
}

void Window::SetContentSize(Size size) {
  // On Android, content size is the same as window size
  SetSize(size, false);
}

Size Window::GetContentSize() const {
  return GetSize();
}

void Window::SetContentBounds(Rectangle bounds) {
  // On Android, content bounds is the same as window bounds
  SetBounds(bounds);
}

Rectangle Window::GetContentBounds() const {
  // On Android, content bounds is the same as window bounds
  return GetBounds();
}

Point Window::ClientToScreen(Point client_point) const {
  if (!pimpl_->native_window_) {
    return {0.0, 0.0};
  }
  return client_point;
}

Point Window::ScreenToClient(Point screen_point) const {
  if (!pimpl_->native_window_) {
    return {0.0, 0.0};
  }
  return screen_point;
}

EdgeInsets Window::GetFrameInsets() const {
  return {0.0, 0.0, 0.0, 0.0};
}

void Window::SetMinimumSize(Size size) {
}

Size Window::GetMinimumSize() const {
  return Size{0, 0};
}

void Window::SetMaximumSize(Size size) {
}

Size Window::GetMaximumSize() const {
  return Size{0, 0};
}

void Window::SetResizable(bool is_resizable) {
}

bool Window::IsResizable() const {
  return false;
}

void Window::SetMovable(bool is_movable) {
}

bool Window::IsMovable() const {
  return false;
}

void Window::SetMinimizable(bool is_minimizable) {
}

bool Window::IsMinimizable() const {
  return true;
}

void Window::SetMaximizable(bool is_maximizable) {
}

bool Window::IsMaximizable() const {
  return false;
}

void Window::SetFullScreenable(bool is_full_screenable) {
}

bool Window::IsFullScreenable() const {
  return true;
}

void Window::SetClosable(bool is_closable) {
}

bool Window::IsClosable() const {
  return true;
}

void Window::SetWindowControlButtonsVisible(bool is_visible) {
  // Not applicable to Android - mobile apps don't have window control buttons
}

bool Window::IsWindowControlButtonsVisible() const {
  // Not applicable to Android - mobile apps don't have window control buttons
  return false;
}

void Window::SetAlwaysOnTop(bool is_always_on_top) {
}

bool Window::IsAlwaysOnTop() const {
  return false;
}

bool Window::SetLevel(WindowLevel /*level*/) {
  return false;
}

WindowLevel Window::GetLevel() const {
  return WindowLevel::Normal;
}

void Window::SetAlwaysOnBottom(bool is_always_on_bottom) {
}

bool Window::IsAlwaysOnBottom() const {
  return false;
}

bool Window::SetParentWindow(std::shared_ptr<Window> parent) {
  (void)parent;
  return false;  // no child windows on this platform
}

std::shared_ptr<Window> Window::GetParentWindow() const {
  return nullptr;
}

void Window::SetAspectRatio(double aspect_ratio) {
}

double Window::GetAspectRatio() const {
  return 0.0;
}

void Window::SetNonActivating(bool is_non_activating) {
}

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
}

Point Window::GetPosition() const {
  return Point{0, 0};
}

void Window::Center() {
  // On Android, window positioning is not supported
  // Activities are automatically managed by the system
}

void Window::SetTitle(std::string title) {
}

std::string Window::GetTitle() const {
  return "";
}

bool Window::SetFrameless(bool /*is_frameless*/) { return false; }

bool Window::IsFrameless() const {
  return false;
}

void Window::SetTitleBarStyle(TitleBarStyle style) {
}

TitleBarStyle Window::GetTitleBarStyle() const {
  return TitleBarStyle::Normal;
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

void Window::SetHasShadow(bool has_shadow) {
}

bool Window::HasShadow() const {
  return false;
}

void Window::SetOpacity(float opacity) {
}

float Window::GetOpacity() const {
  return 1.0f;
}

bool Window::SetVisualEffect(VisualEffect effect) {
  return effect == VisualEffect::None;
}

VisualEffect Window::GetVisualEffect() const {
  return VisualEffect::None;
}

bool Window::IsVisualEffectSupported(VisualEffect effect) {
  return effect == VisualEffect::None;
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

void Window::SetBackgroundColor(const Color& color) {
}

Color Window::GetBackgroundColor() const {
  return Color::White;
}

void Window::SetVisibleOnAllWorkspaces(bool is_visible_on_all_workspaces) {
}

bool Window::IsVisibleOnAllWorkspaces() const {
  return false;
}

void Window::SetVisibleInTaskbar(bool is_visible_in_taskbar) {
}

bool Window::IsVisibleInTaskbar() const {
  return false;
}

bool Window::SetIgnoreMouseEvents(bool is_ignore_mouse_events, bool forward) {
  return false;
}

bool Window::IsIgnoreMouseEvents() const { return false; }
bool Window::IsMouseMoveForwardingEnabled() const { return false; }
bool Window::IsMouseMoveForwardingSupported() { return false; }

void Window::SetFocusable(bool is_focusable) {
}

bool Window::IsFocusable() const {
  return true;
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
  return {0, 0, 0, 0};
}

bool Window::IsMaximizeButtonBoundsSupported() {
  return false;
}

bool Window::PerformTitleBarDoubleClick() {
  return false;
}

void Window::StartDragging() {
}

void Window::StartResizing(ResizeEdge edge) {
}

void* Window::GetNativeObjectInternal() const {
  return static_cast<void*>(pimpl_->native_window_);
}

bool Window::SetShape(std::shared_ptr<WindowShape> shape) { return false; }
bool Window::IsShaped() const { return false; }
bool Window::IsShapeSupported() { return false; }

bool Window::SetInputShape(std::shared_ptr<WindowShape> shape) { return false; }
bool Window::IsInputShaped() const { return false; }
bool Window::IsInputShapeSupported() { return false; }

}  // namespace nativeapi

namespace nativeapi {
bool Window::SetTitleBarColors(const Color&, const Color&) { return false; }
bool Window::ResetTitleBarColors() { return false; }
}

namespace nativeapi {
bool Window::SetCustomShadow(std::shared_ptr<WindowShadow> shadow) { return false; }
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const { return nullptr; }

// Optional desktop window capabilities.
bool Window::SetMaximizedVertically(bool) { return false; }
bool Window::IsMaximizedVertically() const { return false; }
bool Window::IsVerticalMaximizeSupported() { return false; }
bool Window::Dock(WindowDockSide, double) { return false; }
bool Window::Undock() { return false; }
WindowDockSide Window::GetDockSide() const { return WindowDockSide::None; }
bool Window::IsDockingSupported() { return false; }
bool Window::AnimateBounds(Rectangle) { return false; }
bool Window::IsBoundsAnimationSupported() { return false; }
bool Window::SetVisibleOnFullScreen(bool) { return false; }
bool Window::IsVisibleOnFullScreen() const { return false; }
bool Window::IsVisibleOnFullScreenSupported() { return false; }
bool Window::GrabKeyboard() { return false; }
bool Window::UngrabKeyboard() { return false; }
bool Window::IsKeyboardGrabbed() const { return false; }
bool Window::IsKeyboardGrabSupported() { return false; }

}  // namespace nativeapi
