// Shared unsupported-platform TrayIcon stub implementation.
#include "../../../tray_icon.h"

namespace nativeapi {

class TrayIcon::Impl {
 public:
  Impl() {}
};

TrayIcon::TrayIcon() : TrayIcon(static_cast<void*>(nullptr)) {}
TrayIcon::TrayIcon(const std::string&) : TrayIcon() {}
TrayIcon::TrayIcon(void*) : pimpl_(std::make_unique<Impl>()) {}
TrayIcon::~TrayIcon() { ShutdownEmitter(); }

void* TrayIcon::GetNativeObjectInternal() const { return nullptr; }
TrayIconId TrayIcon::GetId() { return IdAllocator::kInvalidId; }
std::string TrayIcon::GetIdentifier() const { return ""; }
void TrayIcon::SetIcon(std::shared_ptr<Image>) {}
std::shared_ptr<Image> TrayIcon::GetIcon() const { return nullptr; }
void TrayIcon::SetIconTemplate(bool) {}
bool TrayIcon::IsIconTemplate() const { return false; }
void TrayIcon::SetIconSize(Size) {}
Size TrayIcon::GetIconSize() const {
#if defined(__wasi__)
  return Size{0, 0};
#else
  return Size{18, 18};
#endif
}
void TrayIcon::SetIconPosition(TrayIconPosition) {}
TrayIconPosition TrayIcon::GetIconPosition() const { return TrayIconPosition::Left; }
void TrayIcon::SetContentView(std::shared_ptr<View>) {}
std::shared_ptr<View> TrayIcon::GetContentView() const { return nullptr; }
void TrayIcon::SetTitle(std::optional<std::string>) {}
std::optional<std::string> TrayIcon::GetTitle() { return std::nullopt; }
void TrayIcon::SetTooltip(std::optional<std::string>) {}
std::optional<std::string> TrayIcon::GetTooltip() { return std::nullopt; }
void TrayIcon::SetContextMenu(std::shared_ptr<Menu>) {}
std::shared_ptr<Menu> TrayIcon::GetContextMenu() { return nullptr; }
void TrayIcon::SetContextMenuTrigger(ContextMenuTrigger) {}
ContextMenuTrigger TrayIcon::GetContextMenuTrigger() { return ContextMenuTrigger::None; }
void TrayIcon::ConfigurePlatformDefaults() {}
Rectangle TrayIcon::GetBounds() { return Rectangle{0.0, 0.0, 0.0, 0.0}; }
bool TrayIcon::SetVisible(bool) {
#if defined(__ANDROID__)
  return true;
#else
  return false;
#endif
}
bool TrayIcon::IsVisible() { return false; }
bool TrayIcon::OpenContextMenu() { return false; }
bool TrayIcon::CloseContextMenu() { return false; }
void TrayIcon::StartEventListening() {}
void TrayIcon::StopEventListening() {}

}  // namespace nativeapi
