// Shared no-op desktop Window methods for platforms where those capabilities
// are unsupported. Include inside `namespace nativeapi { ... }` after
// `../../window.h`, defining any `NATIVEAPI_WINDOW_CUSTOM_*` macros for
// groups implemented natively by the including platform file.

WindowNumber Window::GetNativeNumber() const { return 0; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_CAPTURE_CONTENT_IMAGE
std::shared_ptr<Image> Window::CaptureContentImage() const { return nullptr; }
#endif

uint32_t Window::GetCurrentModifiers() const { return 0; }
bool Window::IsCapsLockOn() const { return false; }
void Window::StartModifierObservation() {}
void Window::StopModifierObservation() {}
WindowFocusId Window::SaveFocus() { return IdAllocator::kInvalidId; }
void Window::ClearFocus() {}
bool Window::RestoreFocus(WindowFocusId) { return false; }
bool Window::DiscardSavedFocus(WindowFocusId) { return false; }
bool Window::IsTextComposing() const { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_KEY_MAIN_WINDOW
bool Window::IsKeyWindow() const { return false; }
bool Window::IsKeyWindowSupported() { return false; }
bool Window::IsMainWindow() const { return false; }
bool Window::IsMainWindowSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_OCCLUSION
WindowOcclusionState Window::GetOcclusionState() const { return WindowOcclusionState::Unknown; }
bool Window::IsOcclusionStateSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_POSITIONING
bool Window::IsPositioningSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_MAXIMIZE
void Window::Maximize() {}
void Window::Unmaximize() {}
bool Window::IsMaximized() const { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_CONTENT_BOUNDS
void Window::SetContentSize(Size size) { SetSize(size, false); }
Size Window::GetContentSize() const { return GetSize(); }
void Window::SetContentBounds(Rectangle bounds) { SetBounds(bounds); }
Rectangle Window::GetContentBounds() const { return GetBounds(); }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_FRAME_INSETS
EdgeInsets Window::GetFrameInsets() const { return {0.0, 0.0, 0.0, 0.0}; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_MIN_SIZE
void Window::SetMinimumSize(Size) {}
Size Window::GetMinimumSize() const { return Size{0, 0}; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_MAX_SIZE
void Window::SetMaximumSize(Size) {}
Size Window::GetMaximumSize() const { return Size{0, 0}; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_WINDOW_FLAGS
void Window::SetResizable(bool) {}
bool Window::IsResizable() const { return false; }
void Window::SetMovable(bool) {}
bool Window::IsMovable() const { return false; }
void Window::SetMinimizable(bool) {}
bool Window::IsMinimizable() const { return true; }
void Window::SetMaximizable(bool) {}
bool Window::IsMaximizable() const { return false; }
void Window::SetClosable(bool) {}
bool Window::IsClosable() const { return true; }
void Window::SetWindowControlButtonsVisible(bool) {}
bool Window::IsWindowControlButtonsVisible() const { return false; }
void Window::SetAlwaysOnTop(bool) {}
bool Window::IsAlwaysOnTop() const { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_FULLSCREENABLE
void Window::SetFullScreenable(bool) {}
bool Window::IsFullScreenable() const {
#if defined(__wasi__)
  return false;
#else
  return true;
#endif
}
#endif

bool Window::SetLevel(WindowLevel) { return false; }
WindowLevel Window::GetLevel() const { return WindowLevel::Normal; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_ALWAYS_ON_BOTTOM
void Window::SetAlwaysOnBottom(bool) {}
bool Window::IsAlwaysOnBottom() const { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_PARENT
bool Window::SetParentWindow(std::shared_ptr<Window>) { return false; }
std::shared_ptr<Window> Window::GetParentWindow() const { return nullptr; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_ASPECT_RATIO
void Window::SetAspectRatio(double) {}
double Window::GetAspectRatio() const { return 0.0; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_NON_ACTIVATING
void Window::SetNonActivating(bool) {}
bool Window::IsNonActivating() const { return false; }
#endif

bool Window::SetLightDismiss(bool) { return false; }
bool Window::IsLightDismiss() const { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_FRAMELESS
bool Window::SetFrameless(bool) { return false; }
bool Window::IsFrameless() const { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_TITLE_BAR_STYLE
void Window::SetTitleBarStyle(TitleBarStyle) {}
TitleBarStyle Window::GetTitleBarStyle() const { return TitleBarStyle::Normal; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_CONTENT_UNDER_TITLE_BAR
bool Window::SetContentUnderTitleBar(bool) { return false; }
bool Window::IsContentUnderTitleBar() const { return false; }
bool Window::IsContentUnderTitleBarSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_CONTENT_PROTECTION
bool Window::SetContentProtection(bool) { return false; }
bool Window::IsContentProtected() const { return false; }
bool Window::IsContentProtectionSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_CORNER_PREFERENCE
bool Window::SetCornerPreference(WindowCornerPreference) { return false; }
WindowCornerPreference Window::GetCornerPreference() const {
  return WindowCornerPreference::Default;
}
bool Window::IsCornerPreferenceSupported() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_CORNER_RADIUS
bool Window::SetCornerRadius(double) { return false; }
double Window::GetCornerRadius() const { return 0.0; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_ATTACHED_SHEET
bool Window::HasAttachedSheet() const { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_ACCESSIBILITY
void Window::SetAccessibilityTitle(const std::string&) {}
std::string Window::GetAccessibilityTitle() const { return {}; }
void Window::SetCloseButtonAccessibilityIdentifier(const std::string&) {}
std::string Window::GetCloseButtonAccessibilityIdentifier() const { return {}; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_SHADOW
void Window::SetHasShadow(bool) {}
bool Window::HasShadow() const {
#ifdef NATIVEAPI_WINDOW_HAS_SHADOW_DEFAULT
  return NATIVEAPI_WINDOW_HAS_SHADOW_DEFAULT;
#else
  return false;
#endif
}
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_OPACITY
void Window::SetOpacity(float) {}
float Window::GetOpacity() const {
#if defined(__wasi__)
  return 0.0f;
#else
  return 1.0f;
#endif
}
#endif

bool Window::SetVisualEffect(VisualEffect effect) {
#if defined(__wasi__)
  (void)effect;
  return false;
#else
  return effect == VisualEffect::None;
#endif
}
VisualEffect Window::GetVisualEffect() const { return VisualEffect::None; }
bool Window::IsVisualEffectSupported(VisualEffect effect) {
#if defined(__wasi__)
  (void)effect;
  return false;
#else
  return effect == VisualEffect::None;
#endif
}

bool Window::SetBrightness(Brightness) { return false; }
Brightness Window::GetBrightness() const { return Brightness::System; }
bool Window::IsBrightnessSupported() { return false; }
bool Window::IsStatusBarWindow() const { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_BACKGROUND_COLOR
void Window::SetBackgroundColor(const Color&) {}
Color Window::GetBackgroundColor() const {
#if defined(__wasi__)
  return {};
#else
  return Color::White;
#endif
}
#endif

void Window::SetVisibleOnAllWorkspaces(bool) {}
bool Window::IsVisibleOnAllWorkspaces() const { return false; }
void Window::SetVisibleInTaskbar(bool) {}
bool Window::IsVisibleInTaskbar() const { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_IGNORE_MOUSE_EVENTS
bool Window::SetIgnoreMouseEvents(bool, bool) { return false; }
bool Window::IsIgnoreMouseEvents() const { return false; }
#endif
bool Window::IsMouseMoveForwardingEnabled() const { return false; }
bool Window::IsMouseMoveForwardingSupported() { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_FOCUSABLE
void Window::SetFocusable(bool) {}
bool Window::IsFocusable() const { return true; }
#endif

bool Window::ShowSystemMenu(Point) { return false; }
bool Window::IsSystemMenuSupported() { return false; }
bool Window::SetMaximizeButtonBounds(Rectangle) { return false; }
Rectangle Window::GetMaximizeButtonBounds() const { return {0, 0, 0, 0}; }
bool Window::IsMaximizeButtonBoundsSupported() { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_TITLE_BAR_DOUBLE_CLICK
bool Window::PerformTitleBarDoubleClick() { return false; }
#endif

#ifndef NATIVEAPI_WINDOW_CUSTOM_START_DRAGGING
void Window::StartDragging() {}
#endif
void Window::StartResizing(ResizeEdge) {}

#ifndef NATIVEAPI_WINDOW_CUSTOM_SHAPE
bool Window::SetShape(std::shared_ptr<WindowShape>) { return false; }
bool Window::IsShaped() const { return false; }
bool Window::IsShapeSupported() { return false; }
#endif

bool Window::SetInputShape(std::shared_ptr<WindowShape>) { return false; }
bool Window::IsInputShaped() const { return false; }
bool Window::IsInputShapeSupported() { return false; }

bool Window::SetTitleBarColors(const Color&, const Color&) { return false; }
bool Window::ResetTitleBarColors() { return false; }

#ifndef NATIVEAPI_WINDOW_CUSTOM_CUSTOM_SHADOW
bool Window::SetCustomShadow(std::shared_ptr<WindowShadow>) { return false; }
std::shared_ptr<WindowShadow> Window::GetCustomShadow() const { return nullptr; }
#endif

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

#ifndef NATIVEAPI_WINDOW_CUSTOM_MOBILE_POLICIES
EdgeInsets Window::GetSafeAreaInsets() const { return {0.0, 0.0, 0.0, 0.0}; }
EdgeInsets Window::GetKeyboardInsets() const { return {0.0, 0.0, 0.0, 0.0}; }
bool Window::SetEdgeToEdge(bool) { return false; }
bool Window::IsEdgeToEdge() const { return false; }
bool Window::SetSystemBarContentBrightness(Brightness) { return false; }
Brightness Window::GetSystemBarContentBrightness() const { return Brightness::System; }
bool Window::SetKeepScreenOn(bool) { return false; }
bool Window::IsKeepScreenOn() const { return false; }
bool Window::SetPreferredOrientation(WindowOrientation) { return false; }
WindowOrientation Window::GetPreferredOrientation() const {
  return WindowOrientation::Unspecified;
}
bool Window::SetScreenLuminance(double) { return false; }
double Window::GetScreenLuminance() const { return -1.0; }
#endif
