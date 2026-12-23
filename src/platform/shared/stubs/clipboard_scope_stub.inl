// Shared unsupported ClipboardScope::Impl stub. Include inside
// `namespace nativeapi { ... }` after `../../clipboard_impl.h`.

struct ClipboardScope::Impl::Platform {};
ClipboardScope::Impl::Impl() : platform(std::make_unique<Platform>()) {}
ClipboardScope::Impl::~Impl() = default;
bool ClipboardScope::IsSupported() { return false; }
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::CreateUnique() { return nullptr; }
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::FromName(const std::string&) {
  return nullptr;
}
std::string ClipboardScope::Impl::GetName() const { return {}; }
bool ClipboardScope::Impl::IsUnique() const { return false; }
bool ClipboardScope::Impl::IsReleased() const { return true; }
void ClipboardScope::Impl::Release() { monitoring = false; }
void ClipboardScope::Impl::Read(unsigned, std::function<void(bool, ClipboardData)> callback) {
  if (callback)
    callback(false, {});
}
void ClipboardScope::Impl::ReadCustomFormatBase64(
    const std::string&,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    callback(false, std::nullopt);
}
bool ClipboardScope::Impl::Write(const ClipboardData&) { return false; }
bool ClipboardScope::Impl::WriteCustomFormatBase64(const std::string&, const std::string&) {
  return false;
}
int64_t ClipboardScope::Impl::GetChangeCount() const { return 0; }
bool ClipboardScope::Impl::IsConcealed() const { return false; }
bool ClipboardScope::Impl::HasFormat(ClipboardReadFormat) const { return false; }
bool ClipboardScope::Impl::HasCustomFormat(const std::string&) const { return false; }
bool ClipboardScope::Impl::Start() { return false; }
void ClipboardScope::Impl::Stop() { monitoring = false; }
