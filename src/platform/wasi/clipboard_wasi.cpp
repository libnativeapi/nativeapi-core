#include "../../clipboard_impl.h"
#include "clipboard_wasi.h"

#include <map>
#include <utility>

namespace nativeapi {
namespace {

struct WasiClipboardState {
  wasi::ClipboardHost host;
  uint64_t next_request_id = 0;
  std::map<uint64_t, std::function<void(bool)>> pending_writes;
};

WasiClipboardState& State() {
  static WasiClipboardState state;
  return state;
}

void FailAllPendingWrites() {
  auto pending = std::move(State().pending_writes);
  State().pending_writes.clear();
  for (auto& entry : pending) {
    if (entry.second)
      entry.second(false);
  }
}

}  // namespace

namespace wasi {

ClipboardHost& GetClipboardHost() {
  return State().host;
}

bool AttachClipboardHost(bool (*write_text)(uint64_t request_id, const char* text, size_t length)) {
  if (!write_text)
    return false;
  auto& state = State();
  if (state.host.write_text)
    return false;
  state.host.write_text = write_text;
  return true;
}

void DetachClipboardHost() {
  auto& state = State();
  state.host.write_text = nullptr;
  FailAllPendingWrites();
}

void CompleteClipboardWrite(uint64_t request_id, bool success) {
  auto& pending = State().pending_writes;
  auto it = pending.find(request_id);
  if (it == pending.end())
    return;
  auto callback = std::move(it->second);
  pending.erase(it);
  if (callback)
    callback(success);
}

}  // namespace wasi

struct Clipboard::Impl::Platform {};

Clipboard::Impl::Impl(Clipboard* owner) : owner(owner), platform(std::make_unique<Platform>()) {}

Clipboard::Impl::~Impl() {
  FailAllPendingWrites();
}

bool Clipboard::IsSupported() {
  return State().host.write_text != nullptr;
}

bool Clipboard::IsChangeMonitoringSupported() {
  return false;
}

void Clipboard::Impl::Read(unsigned, std::function<void(bool, ClipboardData)> callback) {
  if (callback)
    callback(false, {});
}

bool Clipboard::Impl::Write(const ClipboardData&) {
  // Browser clipboard writes are asynchronous and require user-gesture authorization;
  // callers must use WriteAsync()/WriteTextAsync() to observe the real outcome.
  return false;
}

void Clipboard::Impl::WriteAsync(const ClipboardData& data, std::function<void(bool)> callback) {
  auto& state = State();
  if (!state.host.write_text) {
    if (callback)
      callback(false);
    return;
  }
  // Browser clipboard bridge currently supports plain UTF-8 text only.
  // Reject packages carrying unsupported formats or missing text rather than
  // silently dropping data or reporting a false positive.
  if (!data.text || data.html || data.rtf || data.image || !data.file_paths.empty()) {
    if (callback)
      callback(false);
    return;
  }
  const uint64_t request_id = ++state.next_request_id;
  state.pending_writes.emplace(request_id, std::move(callback));
  const bool started =
      state.host.write_text(request_id, data.text->data(), data.text->size());
  if (!started) {
    // If the host failed to start without synchronously completing the request,
    // fail it exactly once here.
    wasi::CompleteClipboardWrite(request_id, false);
  }
}

void Clipboard::Impl::ReadCustomFormatBase64(
    const std::string&,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    callback(false, std::nullopt);
}

bool Clipboard::Impl::WriteCustomFormatBase64(const std::string&, const std::string&) {
  return false;
}

int64_t Clipboard::Impl::GetChangeCount() const {
  return 0;
}

bool Clipboard::Impl::IsConcealed() const {
  return false;
}

bool Clipboard::Impl::HasFormat(ClipboardReadFormat) const {
  return false;
}

bool Clipboard::Impl::HasCustomFormat(const std::string&) const {
  return false;
}

bool Clipboard::Impl::Start() {
  return false;
}

void Clipboard::Impl::Stop() {}

struct ClipboardScope::Impl::Platform {};
ClipboardScope::Impl::Impl() : platform(std::make_unique<Platform>()) {}
ClipboardScope::Impl::~Impl() = default;
bool ClipboardScope::IsSupported() {
  return false;
}
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::CreateUnique() {
  return nullptr;
}
std::unique_ptr<ClipboardScope::Impl> ClipboardScope::Impl::FromName(const std::string&) {
  return nullptr;
}
std::string ClipboardScope::Impl::GetName() const {
  return {};
}
bool ClipboardScope::Impl::IsUnique() const {
  return false;
}
bool ClipboardScope::Impl::IsReleased() const {
  return true;
}
void ClipboardScope::Impl::Release() {
  monitoring = false;
}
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
bool ClipboardScope::Impl::Write(const ClipboardData&) {
  return false;
}
bool ClipboardScope::Impl::WriteCustomFormatBase64(const std::string&, const std::string&) {
  return false;
}
int64_t ClipboardScope::Impl::GetChangeCount() const {
  return 0;
}
bool ClipboardScope::Impl::IsConcealed() const {
  return false;
}
bool ClipboardScope::Impl::HasFormat(ClipboardReadFormat) const {
  return false;
}
bool ClipboardScope::Impl::HasCustomFormat(const std::string&) const {
  return false;
}
bool ClipboardScope::Impl::Start() {
  return false;
}
void ClipboardScope::Impl::Stop() {
  monitoring = false;
}
}  // namespace nativeapi
