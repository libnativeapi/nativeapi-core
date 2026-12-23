#include "clipboard_impl.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <type_traits>

namespace nativeapi {
namespace {

// Post a completion to the main thread; if main-thread dispatch is unavailable
// or rejects the task, run inline so async callers never hang forever.
template <typename Fn>
void DispatchOrRunInline(Fn&& fn) {
  auto task = std::make_shared<std::decay_t<Fn>>(std::forward<Fn>(fn));
  if (!RunOnMainThread([task] { (*task)(); })) {
    (*task)();
  }
}

}  // namespace

Clipboard& Clipboard::GetInstance() {
  static Clipboard instance;
  return instance;
}
Clipboard::Clipboard() : pimpl_(std::make_unique<Impl>(this)) {}
Clipboard::~Clipboard() {
  ShutdownEmitter();
  pimpl_->Stop();
}

void Clipboard::Read(std::function<void(bool, ClipboardData)> callback) {
  if (callback)
    pimpl_->Read(Impl::All, CreateGuardedCallback(std::move(callback)));
}
void Clipboard::ReadText(std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Text),
                 CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                     [callback = std::move(callback)](bool ok, ClipboardData data) {
                       callback(ok, std::move(data.text));
                     })));
}
void Clipboard::ReadHtml(std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Html),
                 CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                     [callback = std::move(callback)](bool ok, ClipboardData data) {
                       callback(ok, std::move(data.html));
                     })));
}
void Clipboard::ReadRtf(std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Rtf),
                 CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                     [callback = std::move(callback)](bool ok, ClipboardData data) {
                       callback(ok, std::move(data.rtf));
                     })));
}
void Clipboard::ReadImage(std::function<void(bool, std::shared_ptr<Image>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Image),
                 CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                     [callback = std::move(callback)](bool ok, ClipboardData data) {
                       callback(ok, std::move(data.image));
                     })));
}
void Clipboard::ReadFilePaths(std::function<void(bool, std::vector<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::FilePaths),
                 CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                     [callback = std::move(callback)](bool ok, ClipboardData data) {
                       callback(ok, std::move(data.file_paths));
                     })));
}
void Clipboard::ReadFormatBase64(const std::string& format,
                                 std::function<void(bool, std::optional<std::string>)> callback) {
  if (!callback)
    return;
  if (format.empty() || !clipboard_internal::ValidString(format)) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, std::nullopt); });
    return;
  }
  pimpl_->ReadCustomFormatBase64(format, CreateGuardedCallback(std::move(callback)));
}

bool Clipboard::Write(const ClipboardData& data) {
  try {
    return IsSupported() && clipboard_internal::ValidData(data) && pimpl_->Write(data);
  } catch (...) {
    return false;
  }
}
bool Clipboard::WriteText(const std::string& text) {
  ClipboardData data;
  data.text = text;
  return Write(data);
}
void Clipboard::WriteAsync(const ClipboardData& data, std::function<void(bool)> callback) {
  std::function<void(bool)> guarded;
  if (callback)
    guarded = CreateGuardedCallback(std::move(callback));
#if defined(__wasi__)
  try {
    if (!IsSupported() || !clipboard_internal::ValidData(data)) {
      if (guarded)
        guarded(false);
      return;
    }
    pimpl_->WriteAsync(data, std::move(guarded));
  } catch (...) {
    if (guarded)
      guarded(false);
  }
#else
  const bool ok = Write(data);
  if (guarded)
    guarded(ok);
#endif
}
void Clipboard::WriteTextAsync(const std::string& text, std::function<void(bool)> callback) {
  ClipboardData data;
  data.text = text;
  WriteAsync(data, std::move(callback));
}
bool Clipboard::WriteHtml(const std::string& html) {
  ClipboardData data;
  data.html = html;
  return Write(data);
}
bool Clipboard::WriteRtf(const std::string& rtf) {
  ClipboardData data;
  data.rtf = rtf;
  return Write(data);
}
bool Clipboard::WriteImage(std::shared_ptr<Image> image) {
  ClipboardData data;
  data.image = std::move(image);
  return Write(data);
}
bool Clipboard::WriteFilePaths(const std::vector<std::string>& paths) {
  ClipboardData data;
  data.file_paths = paths;
  return Write(data);
}
bool Clipboard::WriteFormatBase64(const std::string& format, const std::string& base64_data) {
  try {
    if (!IsSupported() || format.empty() || !clipboard_internal::ValidString(format) ||
        !clipboard_internal::ValidString(base64_data))
      return false;
    return pimpl_->WriteCustomFormatBase64(format, base64_data);
  } catch (...) {
    return false;
  }
}
bool Clipboard::Clear() {
  return Write({});
}
int64_t Clipboard::GetChangeCount() const {
  return IsSupported() ? pimpl_->GetChangeCount() : 0;
}
bool Clipboard::IsConcealed() const {
  return IsSupported() && pimpl_->IsConcealed();
}
bool Clipboard::HasText() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::Text);
}
bool Clipboard::HasHtml() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::Html);
}
bool Clipboard::HasRtf() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::Rtf);
}
bool Clipboard::HasImage() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::Image);
}
bool Clipboard::HasFilePaths() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::FilePaths);
}
bool Clipboard::HasFormat(const std::string& format) const {
  return IsSupported() && !format.empty() && clipboard_internal::ValidString(format) &&
         pimpl_->HasCustomFormat(format);
}
bool Clipboard::IsMonitoring() const {
  return pimpl_->monitoring;
}
void Clipboard::StartEventListening() {
  if (!pimpl_->monitoring)
    pimpl_->monitoring = pimpl_->Start();
}
void Clipboard::StopEventListening() {
  pimpl_->Stop();
  pimpl_->monitoring = false;
}

// ---------------------------------------------------------------------------
// ClipboardScope
// ---------------------------------------------------------------------------

std::shared_ptr<ClipboardScope> ClipboardScope::CreateUnique() {
  try {
    if (!IsSupported())
      return nullptr;
    auto impl = Impl::CreateUnique();
    if (!impl)
      return nullptr;
    return std::shared_ptr<ClipboardScope>(new ClipboardScope(std::move(impl)));
  } catch (...) {
    return nullptr;
  }
}

std::shared_ptr<ClipboardScope> ClipboardScope::FromName(const std::string& name) {
  try {
    if (!IsSupported() || name.empty() || !clipboard_internal::ValidString(name))
      return nullptr;
    auto impl = Impl::FromName(name);
    if (!impl)
      return nullptr;
    return std::shared_ptr<ClipboardScope>(new ClipboardScope(std::move(impl)));
  } catch (...) {
    return nullptr;
  }
}

ClipboardScope::ClipboardScope(std::unique_ptr<Impl> impl) : pimpl_(std::move(impl)) {
  if (pimpl_)
    pimpl_->AttachOwner(this);
}

ClipboardScope::~ClipboardScope() {
  ShutdownEmitter();
  if (pimpl_)
    pimpl_->Release();
}

std::string ClipboardScope::GetName() const {
  return pimpl_ ? pimpl_->GetName() : std::string{};
}

bool ClipboardScope::IsUnique() const {
  return pimpl_ && pimpl_->IsUnique();
}

bool ClipboardScope::IsReleased() const {
  return !pimpl_ || pimpl_->IsReleased();
}

void ClipboardScope::Release() {
  if (pimpl_)
    pimpl_->Release();
}

void ClipboardScope::Read(std::function<void(bool, ClipboardData)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, ClipboardData{}); });
    return;
  }
  pimpl_->Read(clipboard_internal::kAllFormats, CreateGuardedCallback(std::move(callback)));
}

void ClipboardScope::ReadText(std::function<void(bool, std::optional<std::string>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, std::nullopt); });
    return;
  }
  pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::Text),
               CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                   [callback = std::move(callback)](bool ok, ClipboardData data) {
                     callback(ok, std::move(data.text));
                   })));
}

void ClipboardScope::ReadHtml(std::function<void(bool, std::optional<std::string>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, std::nullopt); });
    return;
  }
  pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::Html),
               CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                   [callback = std::move(callback)](bool ok, ClipboardData data) {
                     callback(ok, std::move(data.html));
                   })));
}

void ClipboardScope::ReadRtf(std::function<void(bool, std::optional<std::string>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, std::nullopt); });
    return;
  }
  pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::Rtf),
               CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                   [callback = std::move(callback)](bool ok, ClipboardData data) {
                     callback(ok, std::move(data.rtf));
                   })));
}

void ClipboardScope::ReadImage(std::function<void(bool, std::shared_ptr<Image>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, nullptr); });
    return;
  }
  pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::Image),
               CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                   [callback = std::move(callback)](bool ok, ClipboardData data) {
                     callback(ok, std::move(data.image));
                   })));
}

void ClipboardScope::ReadFilePaths(std::function<void(bool, std::vector<std::string>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased()) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, {}); });
    return;
  }
  pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::FilePaths),
               CreateGuardedCallback(std::function<void(bool, ClipboardData)>(
                   [callback = std::move(callback)](bool ok, ClipboardData data) {
                     callback(ok, std::move(data.file_paths));
                   })));
}

void ClipboardScope::ReadFormatBase64(
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (!callback)
    return;
  if (!IsSupported() || IsReleased() || format.empty() || !clipboard_internal::ValidString(format)) {
    auto guarded = CreateGuardedCallback(std::move(callback));
    DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, std::nullopt); });
    return;
  }
  pimpl_->ReadCustomFormatBase64(format, CreateGuardedCallback(std::move(callback)));
}

bool ClipboardScope::Write(const ClipboardData& data) {
  try {
    return IsSupported() && !IsReleased() && clipboard_internal::ValidData(data) &&
           pimpl_->Write(data);
  } catch (...) {
    return false;
  }
}

bool ClipboardScope::WriteText(const std::string& text) {
  ClipboardData data;
  data.text = text;
  return Write(data);
}

bool ClipboardScope::WriteHtml(const std::string& html) {
  ClipboardData data;
  data.html = html;
  return Write(data);
}

bool ClipboardScope::WriteRtf(const std::string& rtf) {
  ClipboardData data;
  data.rtf = rtf;
  return Write(data);
}

bool ClipboardScope::WriteImage(std::shared_ptr<Image> image) {
  ClipboardData data;
  data.image = std::move(image);
  return Write(data);
}

bool ClipboardScope::WriteFilePaths(const std::vector<std::string>& paths) {
  ClipboardData data;
  data.file_paths = paths;
  return Write(data);
}

bool ClipboardScope::WriteFormatBase64(const std::string& format, const std::string& base64_data) {
  try {
    if (!IsSupported() || IsReleased() || format.empty() ||
        !clipboard_internal::ValidString(format) || !clipboard_internal::ValidString(base64_data))
      return false;
    return pimpl_->WriteCustomFormatBase64(format, base64_data);
  } catch (...) {
    return false;
  }
}

bool ClipboardScope::Clear() {
  return Write({});
}

int64_t ClipboardScope::GetChangeCount() const {
  return (IsSupported() && !IsReleased()) ? pimpl_->GetChangeCount() : 0;
}

bool ClipboardScope::IsConcealed() const {
  return IsSupported() && !IsReleased() && pimpl_->IsConcealed();
}

bool ClipboardScope::HasText() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::Text);
}

bool ClipboardScope::HasHtml() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::Html);
}

bool ClipboardScope::HasRtf() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::Rtf);
}

bool ClipboardScope::HasImage() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::Image);
}

bool ClipboardScope::HasFilePaths() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::FilePaths);
}

bool ClipboardScope::HasFormat(const std::string& format) const {
  return IsSupported() && !IsReleased() && !format.empty() &&
         clipboard_internal::ValidString(format) && pimpl_->HasCustomFormat(format);
}

bool ClipboardScope::IsMonitoring() const {
  return pimpl_ && pimpl_->monitoring;
}

void ClipboardScope::StartEventListening() {
  if (pimpl_ && !pimpl_->monitoring && !pimpl_->IsReleased())
    pimpl_->monitoring = pimpl_->Start();
}

void ClipboardScope::StopEventListening() {
  if (pimpl_) {
    pimpl_->Stop();
    pimpl_->monitoring = false;
  }
}

// ---------------------------------------------------------------------------
// In-process isolated clipboard store (Windows / Linux)
// ---------------------------------------------------------------------------

namespace clipboard_internal {
namespace {

std::mutex& NamedStoresMutex() {
  static std::mutex mutex;
  return mutex;
}

std::unordered_map<std::string, std::weak_ptr<MemoryScopeStore>>& NamedStores() {
  static std::unordered_map<std::string, std::weak_ptr<MemoryScopeStore>> stores;
  return stores;
}

void NotifyStoreListeners(const std::shared_ptr<MemoryScopeStore>& store) {
  std::vector<std::function<void()>> targets;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    targets.reserve(store->listeners.size());
    for (const auto& entry : store->listeners) {
      if (entry.second)
        targets.push_back(entry.second);
    }
  }
  for (const auto& fn : targets) {
    fn();
  }
}

}  // namespace

std::unique_ptr<MemoryScopeState> CreateUniqueMemoryScope() {
  static std::atomic<uint64_t> counter{0};
  auto state = std::make_unique<MemoryScopeState>();
  state->name = "nativeapi.clipboard.unique." +
                std::to_string(counter.fetch_add(1, std::memory_order_relaxed) + 1);
  state->is_unique = true;
  state->store = std::make_shared<MemoryScopeStore>();
  return state;
}

std::unique_ptr<MemoryScopeState> OpenNamedMemoryScope(const std::string& name) {
  auto state = std::make_unique<MemoryScopeState>();
  state->name = name;
  state->is_unique = false;
  std::lock_guard<std::mutex> lock(NamedStoresMutex());
  auto& map = NamedStores();
  auto it = map.find(name);
  if (it != map.end()) {
    state->store = it->second.lock();
  }
  if (!state->store) {
    state->store = std::make_shared<MemoryScopeStore>();
    map[name] = state->store;
  }
  return state;
}

void ReleaseMemoryScope(MemoryScopeState* state, void* listener_token) {
  if (!state || state->released)
    return;
  StopMemoryScopeMonitoring(state, listener_token);
  std::string name_to_prune = state->is_unique ? std::string{} : state->name;
  state->released = true;
  state->name.clear();
  state->store.reset();
  if (!name_to_prune.empty()) {
    std::lock_guard<std::mutex> lock(NamedStoresMutex());
    auto& map = NamedStores();
    auto it = map.find(name_to_prune);
    if (it != map.end() && it->second.expired())
      map.erase(it);
  }
}

void ReadMemoryScope(MemoryScopeState* state,
                     unsigned mask,
                     std::function<void(bool, ClipboardData)> callback) {
  if (!state || state->released || !state->store) {
    DispatchOrRunInline([callback = std::move(callback)] { callback(false, ClipboardData{}); });
    return;
  }
  auto store = state->store;
  int64_t revision = 0;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    revision = store->change_count;
  }
  DispatchOrRunInline([store = std::move(store), mask, revision, callback = std::move(callback)] {
    ClipboardData result;
    bool ok = false;
    {
      std::lock_guard<std::mutex> lock(store->mutex);
      if (store->change_count == revision) {
        if (mask & FormatBit(ClipboardReadFormat::Text))
          result.text = store->data.text;
        if (mask & FormatBit(ClipboardReadFormat::Html))
          result.html = store->data.html;
        if (mask & FormatBit(ClipboardReadFormat::Rtf))
          result.rtf = store->data.rtf;
        if (mask & FormatBit(ClipboardReadFormat::Image))
          result.image = store->data.image;
        if (mask & FormatBit(ClipboardReadFormat::FilePaths))
          result.file_paths = store->data.file_paths;
        ok = true;
      }
    }
    callback(ok, ok ? std::move(result) : ClipboardData{});
  });
}

void ReadMemoryScopeCustomFormatBase64(
    MemoryScopeState* state,
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  if (!state || state->released || !state->store) {
    DispatchOrRunInline([callback = std::move(callback)] { callback(false, std::nullopt); });
    return;
  }
  auto store = state->store;
  int64_t revision = 0;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    revision = store->change_count;
  }
  DispatchOrRunInline([store = std::move(store), format, revision, callback = std::move(callback)] {
    std::optional<std::string> result;
    bool ok = false;
    {
      std::lock_guard<std::mutex> lock(store->mutex);
      if (store->change_count == revision) {
        auto it = store->custom_formats.find(format);
        if (it != store->custom_formats.end())
          result = it->second;
        ok = true;
      }
    }
    callback(ok, ok ? std::move(result) : std::nullopt);
  });
}

bool WriteMemoryScope(MemoryScopeState* state, const ClipboardData& data) {
  if (!state || state->released || !state->store)
    return false;
  auto store = state->store;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    store->data = data;
    store->custom_formats.clear();
    store->change_count++;
  }
  NotifyStoreListeners(store);
  return true;
}

bool WriteMemoryScopeCustomFormatBase64(MemoryScopeState* state,
                                        const std::string& format,
                                        const std::string& base64_data) {
  if (!state || state->released || !state->store)
    return false;
  auto bytes = DecodeBase64(base64_data);
  if (bytes.empty() && !base64_data.empty())
    return false;
  std::string canonical = Base64(bytes.data(), bytes.size());
  auto store = state->store;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    store->data = ClipboardData{};
    store->custom_formats.clear();
    store->custom_formats[format] = std::move(canonical);
    store->change_count++;
  }
  NotifyStoreListeners(store);
  return true;
}

int64_t GetMemoryScopeChangeCount(const MemoryScopeState* state) {
  if (!state || state->released || !state->store)
    return 0;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  return state->store->change_count;
}

bool HasMemoryScopeFormat(const MemoryScopeState* state, ClipboardReadFormat format) {
  if (!state || state->released || !state->store)
    return false;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  switch (format) {
    case ClipboardReadFormat::Text:
      return state->store->data.text.has_value();
    case ClipboardReadFormat::Html:
      return state->store->data.html.has_value();
    case ClipboardReadFormat::Rtf:
      return state->store->data.rtf.has_value();
    case ClipboardReadFormat::Image:
      return state->store->data.image != nullptr;
    case ClipboardReadFormat::FilePaths:
      return !state->store->data.file_paths.empty();
    default:
      return false;
  }
}

bool HasMemoryScopeCustomFormat(const MemoryScopeState* state, const std::string& format) {
  if (!state || state->released || !state->store)
    return false;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  return state->store->custom_formats.find(format) != state->store->custom_formats.end();
}

bool StartMemoryScopeMonitoring(MemoryScopeState* state,
                                void* listener_token,
                                std::function<void()> on_changed) {
  if (!state || state->released || !state->store || !listener_token || !on_changed)
    return false;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  auto& listeners = state->store->listeners;
  for (auto& entry : listeners) {
    if (entry.first == listener_token) {
      entry.second = std::move(on_changed);
      return true;
    }
  }
  listeners.emplace_back(listener_token, std::move(on_changed));
  return true;
}

void StopMemoryScopeMonitoring(MemoryScopeState* state, void* listener_token) {
  if (!state || !state->store || !listener_token)
    return;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  auto& listeners = state->store->listeners;
  listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                 [listener_token](const auto& entry) {
                                   return entry.first == listener_token;
                                 }),
                  listeners.end());
}

}  // namespace clipboard_internal

}  // namespace nativeapi
