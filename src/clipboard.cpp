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

template <typename Target, typename Field>
bool WriteClipboardField(Target* target, Field ClipboardData::* member, Field value) {
  ClipboardData data;
  data.*member = std::move(value);
  return target->Write(data);
}

template <typename Field>
std::function<void(bool, ClipboardData)> ProjectClipboardField(
    Field ClipboardData::* member,
    std::function<void(bool, Field)> callback) {
  return [member, callback = std::move(callback)](bool ok, ClipboardData data) {
    callback(ok, std::move(data.*member));
  };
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
                 CreateGuardedCallback(ProjectClipboardField(&ClipboardData::text, std::move(callback))));
}
void Clipboard::ReadHtml(std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Html),
                 CreateGuardedCallback(ProjectClipboardField(&ClipboardData::html, std::move(callback))));
}
void Clipboard::ReadRtf(std::function<void(bool, std::optional<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Rtf),
                 CreateGuardedCallback(ProjectClipboardField(&ClipboardData::rtf, std::move(callback))));
}
void Clipboard::ReadImage(std::function<void(bool, std::shared_ptr<Image>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::Image),
                 CreateGuardedCallback(ProjectClipboardField(&ClipboardData::image, std::move(callback))));
}
void Clipboard::ReadFilePaths(std::function<void(bool, std::vector<std::string>)> callback) {
  if (callback)
    pimpl_->Read(Impl::Bit(ClipboardReadFormat::FilePaths),
                 CreateGuardedCallback(ProjectClipboardField(&ClipboardData::file_paths, std::move(callback))));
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
  return WriteClipboardField(this, &ClipboardData::text, std::optional<std::string>(text));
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
  return WriteClipboardField(this, &ClipboardData::html, std::optional<std::string>(html));
}
bool Clipboard::WriteRtf(const std::string& rtf) {
  return WriteClipboardField(this, &ClipboardData::rtf, std::optional<std::string>(rtf));
}
bool Clipboard::WriteImage(std::shared_ptr<Image> image) {
  return WriteClipboardField(this, &ClipboardData::image, std::move(image));
}
bool Clipboard::WriteFilePaths(const std::vector<std::string>& paths) {
  return WriteClipboardField(this, &ClipboardData::file_paths, paths);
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
bool Clipboard::HasImageFile() const {
  return IsSupported() && pimpl_->HasFormat(ClipboardReadFormat::ImageFile);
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

#define NATIVEAPI_CLIPBOARD_SCOPE_READ(Method, Format, FieldType, Member)                 \
  void ClipboardScope::Method(std::function<void(bool, FieldType)> callback) {            \
    if (!callback)                                                                        \
      return;                                                                             \
    if (!IsSupported() || IsReleased()) {                                                 \
      auto guarded = CreateGuardedCallback(std::move(callback));                          \
      DispatchOrRunInline([guarded = std::move(guarded)] { guarded(false, FieldType{}); }); \
      return;                                                                             \
    }                                                                                     \
    pimpl_->Read(clipboard_internal::FormatBit(ClipboardReadFormat::Format),              \
                 CreateGuardedCallback(                                                   \
                     ProjectClipboardField(&ClipboardData::Member, std::move(callback)))); \
  }

NATIVEAPI_CLIPBOARD_SCOPE_READ(ReadText, Text, std::optional<std::string>, text)
NATIVEAPI_CLIPBOARD_SCOPE_READ(ReadHtml, Html, std::optional<std::string>, html)
NATIVEAPI_CLIPBOARD_SCOPE_READ(ReadRtf, Rtf, std::optional<std::string>, rtf)
NATIVEAPI_CLIPBOARD_SCOPE_READ(ReadImage, Image, std::shared_ptr<Image>, image)
NATIVEAPI_CLIPBOARD_SCOPE_READ(ReadFilePaths, FilePaths, std::vector<std::string>, file_paths)
#undef NATIVEAPI_CLIPBOARD_SCOPE_READ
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
  return WriteClipboardField(this, &ClipboardData::text, std::optional<std::string>(text));
}
bool ClipboardScope::WriteHtml(const std::string& html) {
  return WriteClipboardField(this, &ClipboardData::html, std::optional<std::string>(html));
}
bool ClipboardScope::WriteRtf(const std::string& rtf) {
  return WriteClipboardField(this, &ClipboardData::rtf, std::optional<std::string>(rtf));
}
bool ClipboardScope::WriteImage(std::shared_ptr<Image> image) {
  return WriteClipboardField(this, &ClipboardData::image, std::move(image));
}
bool ClipboardScope::WriteFilePaths(const std::vector<std::string>& paths) {
  return WriteClipboardField(this, &ClipboardData::file_paths, paths);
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

bool ClipboardScope::HasImageFile() const {
  return IsSupported() && !IsReleased() && pimpl_->HasFormat(ClipboardReadFormat::ImageFile);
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

namespace {
template <typename Result, typename ReadFn>
void ReadMemoryScopeSnapshot(MemoryScopeState* state,
                             std::function<void(bool, Result)> callback,
                             ReadFn&& read_fn) {
  if (!state || state->released || !state->store) {
    DispatchOrRunInline([callback = std::move(callback)] { callback(false, Result{}); });
    return;
  }
  auto store = state->store;
  int64_t revision = 0;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    revision = store->change_count;
  }
  DispatchOrRunInline([store = std::move(store), revision, callback = std::move(callback),
                       read_fn = std::forward<ReadFn>(read_fn)] {
    Result result{};
    bool ok = false;
    {
      std::lock_guard<std::mutex> lock(store->mutex);
      if (store->change_count == revision) {
        read_fn(*store, result);
        ok = true;
      }
    }
    callback(ok, ok ? std::move(result) : Result{});
  });
}
}  // namespace

void ReadMemoryScope(MemoryScopeState* state,
                     unsigned mask,
                     std::function<void(bool, ClipboardData)> callback) {
  ReadMemoryScopeSnapshot<ClipboardData>(
      state, std::move(callback), [mask](const MemoryScopeStore& store, ClipboardData& result) {
        if (mask & FormatBit(ClipboardReadFormat::Text))
          result.text = store.data.text;
        if (mask & FormatBit(ClipboardReadFormat::Html))
          result.html = store.data.html;
        if (mask & FormatBit(ClipboardReadFormat::Rtf))
          result.rtf = store.data.rtf;
        if (mask & FormatBit(ClipboardReadFormat::Image))
          result.image = store.data.image;
        if (mask & FormatBit(ClipboardReadFormat::FilePaths))
          result.file_paths = store.data.file_paths;
        result.is_concealed = store.data.is_concealed;
        result.is_local_only = store.data.is_local_only;
      });
}

void ReadMemoryScopeCustomFormatBase64(
    MemoryScopeState* state,
    const std::string& format,
    std::function<void(bool, std::optional<std::string>)> callback) {
  ReadMemoryScopeSnapshot<std::optional<std::string>>(
      state, std::move(callback),
      [format](const MemoryScopeStore& store, std::optional<std::string>& result) {
        auto it = store.custom_formats.find(format);
        if (it != store.custom_formats.end())
          result = it->second;
      });
}

bool WriteMemoryScope(MemoryScopeState* state, const ClipboardData& data) {
  if (!state || state->released || !state->store)
    return false;
  const bool is_empty = !data.text && !data.html && !data.rtf && !data.image &&
                        data.file_paths.empty();
  auto store = state->store;
  {
    std::lock_guard<std::mutex> lock(store->mutex);
    store->data = is_empty ? ClipboardData{} : data;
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

bool IsMemoryScopeConcealed(const MemoryScopeState* state) {
  if (!state || state->released || !state->store)
    return false;
  std::lock_guard<std::mutex> lock(state->store->mutex);
  return state->store->data.is_concealed;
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
    case ClipboardReadFormat::ImageFile:
      for (const auto& path : state->store->data.file_paths) {
        if (IsImageFilePath(path))
          return true;
      }
      return false;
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
