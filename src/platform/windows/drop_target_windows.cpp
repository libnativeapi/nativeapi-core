// clang-format off
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
// clang-format on

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "../../drop_target_impl.h"
#include "../../foundation/log.h"
#include "dpi_utils_windows.h"
#include "drag_drop_utils_windows.h"
#include "string_utils_windows.h"
#include "ui_thread_windows.h"

namespace nativeapi {
namespace {

FORMATETC HGlobalFormat(CLIPFORMAT format) {
  return {format, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
}

bool HasFormat(IDataObject* data, CLIPFORMAT format) {
  FORMATETC etc = HGlobalFormat(format);
  return data && data->QueryGetData(&etc) == S_OK;
}

std::vector<std::string> ReadFilePaths(IDataObject* data) {
  std::vector<std::string> paths;
  FORMATETC etc = HGlobalFormat(CF_HDROP);
  STGMEDIUM medium = {};
  if (!data || FAILED(data->GetData(&etc, &medium))) {
    return paths;
  }
  if (HDROP drop = static_cast<HDROP>(GlobalLock(medium.hGlobal))) {
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
      const UINT length = DragQueryFileW(drop, i, nullptr, 0);
      std::wstring path(length + 1, L'\0');
      DragQueryFileW(drop, i, &path[0], length + 1);
      path.resize(length);
      paths.push_back(WStringToString(path));
    }
    GlobalUnlock(medium.hGlobal);
  }
  ReleaseStgMedium(&medium);
  return paths;
}

std::string ReadText(IDataObject* data) {
  std::string text;
  FORMATETC etc = HGlobalFormat(CF_UNICODETEXT);
  STGMEDIUM medium = {};
  if (!data || FAILED(data->GetData(&etc, &medium))) {
    return text;
  }
  if (auto* chars = static_cast<const wchar_t*>(GlobalLock(medium.hGlobal))) {
    // The buffer is not guaranteed to be terminated within its size.
    const size_t capacity = GlobalSize(medium.hGlobal) / sizeof(wchar_t);
    size_t length = 0;
    while (length < capacity && chars[length] != L'\0') ++length;
    text = WStringToString(std::wstring(chars, length));
    GlobalUnlock(medium.hGlobal);
  }
  ReleaseStgMedium(&medium);
  return text;
}

// What the COM object reports to; implemented by DropTarget::Impl::Platform.
class DropTargetComHandler {
 public:
  virtual ~DropTargetComHandler() = default;
  virtual DWORD Entered(IDataObject* data, POINTL point, DWORD allowed) = 0;
  virtual DWORD Moved(POINTL point, DWORD allowed) = 0;
  virtual void Exited() = 0;
  virtual DWORD Dropped(IDataObject* data, POINTL point, DWORD allowed) = 0;
};

class DropTargetCom : public IDropTarget {
 public:
  explicit DropTargetCom(HWND hwnd, DropTargetComHandler* handler)
      : hwnd_(hwnd), handler_(handler) {
    // Draws the shell's drag image (Explorer's file thumbnails) over the window.
    CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER,
                     IID_PPV_ARGS(&helper_));
  }

  void Detach() {
    detached_.store(true, std::memory_order_release);
    handler_ = nullptr;
  }

  // IUnknown
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
    if (!object) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDropTarget) {
      *object = static_cast<IDropTarget*>(this);
      AddRef();
      return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&references_); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG references = InterlockedDecrement(&references_);
    if (references == 0) delete this;
    return references;
  }

  // IDropTarget
  HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data,
                                      DWORD /*key_state*/,
                                      POINTL point,
                                      DWORD* effect) override {
    if (!effect) return E_INVALIDARG;
    const DWORD allowed = *effect;
    DropTargetComHandler* handler = ActiveHandler();
    *effect = handler ? handler->Entered(data, point, allowed) : DROPEFFECT_NONE;
    helper_active_ = false;
    if (helper_) {
      POINT pt = {point.x, point.y};
      helper_active_ = SUCCEEDED(helper_->DragEnter(hwnd_, data, &pt, *effect));
      last_helper_pt_ = pt;
      last_helper_effect_ = *effect;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DragOver(DWORD /*key_state*/, POINTL point, DWORD* effect) override {
    if (!effect) return E_INVALIDARG;
    const DWORD allowed = *effect;
    DropTargetComHandler* handler = ActiveHandler();
    *effect = handler ? handler->Moved(point, allowed) : DROPEFFECT_NONE;
    if (helper_ && helper_active_ &&
        (point.x != last_helper_pt_.x || point.y != last_helper_pt_.y ||
         *effect != last_helper_effect_)) {
      POINT pt = {point.x, point.y};
      helper_->DragOver(&pt, *effect);
      last_helper_pt_ = pt;
      last_helper_effect_ = *effect;
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE DragLeave() override {
    if (helper_ && helper_active_) {
      helper_->DragLeave();
    }
    helper_active_ = false;
    if (DropTargetComHandler* handler = ActiveHandler()) {
      handler->Exited();
    }
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Drop(IDataObject* data,
                                 DWORD /*key_state*/,
                                 POINTL point,
                                 DWORD* effect) override {
    if (!effect) return E_INVALIDARG;
    const DWORD allowed = *effect;
    const bool was_active = helper_active_;
    helper_active_ = false;
    DropTargetComHandler* handler = ActiveHandler();
    *effect = handler ? handler->Dropped(data, point, allowed) : DROPEFFECT_NONE;
    if (helper_ && was_active) {
      POINT pt = {point.x, point.y};
      helper_->Drop(data, &pt, *effect);
    }
    return S_OK;
  }

 private:
  DropTargetComHandler* ActiveHandler() const {
    return detached_.load(std::memory_order_acquire) ? nullptr : handler_;
  }

  ~DropTargetCom() {
    if (helper_) helper_->Release();
  }

  LONG references_ = 1;
  HWND hwnd_;
  std::atomic<bool> detached_{false};
  DropTargetComHandler* handler_;
  IDropTargetHelper* helper_ = nullptr;
  bool helper_active_ = false;
  POINT last_helper_pt_ = {0, 0};
  DWORD last_helper_effect_ = DROPEFFECT_NONE;
};

// Runs a small synchronous task on `thread_id` (inline if already on it).
// OLE drag-drop registration and revocation must run on the window's owning
// Win32 thread: if RegisterDragDrop runs on a Dart UI isolate thread that has
// no Win32 message loop, COM marshals Explorer's DragEnter RPC into that
// unpumped STA apartment and freezes the drag source (explorer.exe) forever.
template <typename Work>
bool RunOnOwningThread(DWORD thread_id, Work work) {
  if (thread_id == 0) {
    return false;
  }
  if (thread_id == GetCurrentThreadId()) {
    return work();
  }
  struct SyncState {
    std::mutex mutex;
    std::condition_variable ready;
    bool done = false;
    bool result = false;
  };
  auto sync = std::make_shared<SyncState>();
  if (!detail::PostToThread(thread_id, [sync, work = std::move(work)]() mutable {
        const bool ok = work();
        {
          std::lock_guard<std::mutex> lock(sync->mutex);
          sync->result = ok;
          sync->done = true;
        }
        sync->ready.notify_one();
      })) {
    return false;
  }
  std::unique_lock<std::mutex> lock(sync->mutex);
  sync->ready.wait_for(lock, std::chrono::seconds(5), [&] { return sync->done; });
  return sync->done && sync->result;
}

}  // namespace

struct DropTarget::Impl::Platform : DropTargetComHandler {
  explicit Platform(Impl* impl) : impl(impl) {}

  static unsigned SourceOperations(DWORD allowed) {
    unsigned result = 0;
    for (DragOperation operation :
         {DragOperation::Copy, DragOperation::Move, DragOperation::Link}) {
      if (allowed & ToDropEffect(operation)) {
        result |= OperationBit(operation);
      }
    }
    return result;
  }

  // Screen pixels -> logical pixels relative to the client area, which is the
  // content area of a top-level window.
  Point ToContent(POINTL point) const {
    POINT client = {point.x, point.y};
    ScreenToClient(hwnd, &client);
    const double scale = cached_scale > 0.0 ? cached_scale : 1.0;
    return {client.x / scale, client.y / scale};
  }

  DWORD Entered(IDataObject* data, POINTL point, DWORD allowed) override {
    cached_scale = GetScaleFactorForWindow(hwnd);
    if (cached_scale <= 0.0) cached_scale = 1.0;
    last_move_emit_tick = 0;
    const bool has_data = HasFormat(data, CF_HDROP) || HasFormat(data, CF_UNICODETEXT);
    last_position = ToContent(point);
    return ToDropEffect(impl->Entered(last_position, SourceOperations(allowed), has_data));
  }

  DWORD Moved(POINTL point, DWORD allowed) override {
    const unsigned ops = SourceOperations(allowed);
    if (!impl->accepted || (ops & OperationBit(impl->operation)) == 0) {
      return DROPEFFECT_NONE;
    }
    last_position = ToContent(point);
    // Throttle DropTargetMovedEvent to ~60 Hz so high-rate mouse polling
    // (250-1000 Hz) does not flood the Dart/UI event queue during hover.
    constexpr ULONGLONG kMoveThrottleMs = 16;
    const ULONGLONG now = GetTickCount64();
    if (last_move_emit_tick == 0 || now - last_move_emit_tick >= kMoveThrottleMs) {
      last_move_emit_tick = now;
      return ToDropEffect(impl->Moved(last_position, ops));
    }
    return ToDropEffect(impl->operation);
  }

  void Exited() override {
    last_move_emit_tick = 0;
    // DragLeave carries no position; report where the drag was last seen.
    impl->Exited(last_position);
  }

  DWORD Dropped(IDataObject* data, POINTL point, DWORD allowed) override {
    last_move_emit_tick = 0;
    last_position = ToContent(point);
    // A source that changed its offer since the last DragOver refuses here too.
    if (impl->Moved(last_position, SourceOperations(allowed)) == DragOperation::None) {
      impl->Exited(last_position);
      return DROPEFFECT_NONE;
    }
    const DWORD effect = ToDropEffect(impl->operation);
    impl->Dropped(last_position, ReadFilePaths(data), ReadText(data));
    return effect;
  }

  ~Platform() override { alive->store(false, std::memory_order_release); }

  Impl* impl;
  std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
  HWND hwnd = nullptr;
  DWORD owner_thread_id = 0;
  DropTargetCom* com = nullptr;
  std::optional<ScopedOleInitialize> ole;
  double cached_scale = 1.0;
  ULONGLONG last_move_emit_tick = 0;
  Point last_position{0, 0};
};

bool DropTarget::IsSupported() {
  return true;
}

DropTarget::Impl::Impl(DropTarget* owner, std::shared_ptr<Window> window)
    : owner(owner),
      window(std::move(window)),
      window_id(this->window ? this->window->GetId() : 0),
      platform(std::make_unique<Platform>(this)) {}

DropTarget::Impl::~Impl() = default;

bool DropTarget::Impl::Register() {
  HWND hwnd = static_cast<HWND>(window->GetNativeObject());
  if (!hwnd || !IsWindow(hwnd)) {
    return false;
  }
  const DWORD owner_thread = GetWindowThreadProcessId(hwnd, nullptr);
  if (owner_thread == 0) {
    return false;
  }
  Platform* plat = platform.get();
  auto alive = plat->alive;
  return RunOnOwningThread(owner_thread, [plat, alive, hwnd, owner_thread]() -> bool {
    if (!alive->load(std::memory_order_acquire) || !IsWindow(hwnd)) {
      return false;
    }
    plat->ole.emplace();
    if (!plat->ole->Succeeded()) {
      NATIVEAPI_LOG_ERROR("DropTarget", "OleInitialize failed");
      plat->ole.reset();
      return false;
    }
    auto* com = new DropTargetCom(hwnd, plat);
    // OLE finds the target by walking up from the window under the cursor, so
    // registering the top-level window also covers child windows (a Flutter view).
    HRESULT hr = RegisterDragDrop(hwnd, com);
    if (hr == DRAGDROP_E_ALREADYREGISTERED) {
      RevokeDragDrop(hwnd);
      hr = RegisterDragDrop(hwnd, com);
    }
    if (FAILED(hr)) {
      NATIVEAPI_LOG_ERROR("DropTarget", "RegisterDragDrop failed, hr=0x"
                                            << std::hex << static_cast<unsigned long>(hr)
                                            << std::dec);
      com->Detach();
      com->Release();
      plat->ole.reset();
      return false;
    }
    plat->hwnd = hwnd;
    plat->owner_thread_id = owner_thread;
    plat->com = com;
    return true;
  });
}

void DropTarget::Impl::Unregister() {
  Platform* plat = platform.get();
  if (plat->com) {
    plat->com->Detach();
  }
  const DWORD owner_thread = plat->owner_thread_id;
  auto alive = plat->alive;
  auto cleanup = [plat, alive]() -> bool {
    if (!alive->load(std::memory_order_acquire)) {
      return false;
    }
    if (plat->hwnd && IsWindow(plat->hwnd)) {
      RevokeDragDrop(plat->hwnd);
    }
    if (plat->com) {
      plat->com->Detach();
      plat->com->Release();
      plat->com = nullptr;
    }
    plat->hwnd = nullptr;
    plat->owner_thread_id = 0;
    plat->ole.reset();
    return true;
  };
  if (owner_thread != 0) {
    RunOnOwningThread(owner_thread, cleanup);
  } else {
    cleanup();
  }
}

void DropTarget::Impl::ReleaseTemporaryFiles() {}

}  // namespace nativeapi
