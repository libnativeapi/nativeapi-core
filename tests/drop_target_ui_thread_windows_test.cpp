// Regression test for libnativeapi/nativeapi#57:
// When DropTarget::AddListener() is called from a non-UI thread that does NOT
// pump Win32 messages (e.g. Flutter's Dart UI isolate thread under
// UIThreadPolicy::RunOnSeparateThread), RegisterDragDrop must still run on the
// window's owning Win32 thread so OLE marshals DragEnter/DragOver/DragLeave to
// the pumping platform thread instead of deadlocking the drag source forever.

// clang-format off
#include <windows.h>
#include <ole2.h>
// clang-format on

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>

#include "../src/drop_target.h"
#include "../src/platform/windows/ui_thread_windows.h"
#include "../src/window.h"

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
  }
}

// Minimal IDataObject offering CF_UNICODETEXT so DropTarget accepts the drag.
class DummyTextDataObject : public IDataObject {
 public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** obj) override {
    if (!obj) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDataObject) {
      *obj = static_cast<IDataObject*>(this);
      AddRef();
      return S_OK;
    }
    *obj = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs_); }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG r = InterlockedDecrement(&refs_);
    if (r == 0) delete this;
    return r;
  }
  HRESULT STDMETHODCALLTYPE GetData(FORMATETC* fmt, STGMEDIUM* med) override {
    if (!fmt || !med || fmt->cfFormat != CF_UNICODETEXT) return DV_E_FORMATETC;
    const wchar_t text[] = L"hello";
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(text));
    if (!mem) return E_OUTOFMEMORY;
    void* dst = GlobalLock(mem);
    memcpy(dst, text, sizeof(text));
    GlobalUnlock(mem);
    med->tymed = TYMED_HGLOBAL;
    med->hGlobal = mem;
    med->pUnkForRelease = nullptr;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* fmt) override {
    return (fmt && fmt->cfFormat == CF_UNICODETEXT && (fmt->tymed & TYMED_HGLOBAL)) ? S_OK
                                                                                    : DV_E_FORMATETC;
  }
  HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC*) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC**) override { return E_NOTIMPL; }
  HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }
  HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
  HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override {
    return OLE_E_ADVISENOTSUPPORTED;
  }

 private:
  LONG refs_ = 1;
};

LRESULT CALLBACK TestWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int main() {
  std::mutex ready_mutex;
  std::condition_variable ready_cv;
  HWND hwnd = nullptr;
  DWORD platform_tid = 0;
  std::atomic<bool> stop_platform{false};

  // Thread 1: Platform/UI thread owning the HWND and pumping Win32 messages.
  std::thread platform_thread([&] {
    OleInitialize(nullptr);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"NativeAPIIssue57DropTargetTest";
    RegisterClassW(&wc);

    HWND created = CreateWindowExW(0, wc.lpszClassName, L"DropTarget Test", WS_OVERLAPPEDWINDOW,
                                   100, 100, 400, 300, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(created, SW_SHOWNOACTIVATE);
    UpdateWindow(created);

    {
      std::lock_guard<std::mutex> lock(ready_mutex);
      hwnd = created;
      platform_tid = GetCurrentThreadId();
    }
    ready_cv.notify_all();

    MSG msg = {};
    while (!stop_platform.load(std::memory_order_acquire)) {
      while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      Sleep(5);
    }

    DestroyWindow(created);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    OleUninitialize();
  });

  {
    std::unique_lock<std::mutex> lock(ready_mutex);
    ready_cv.wait(lock, [&] { return hwnd != nullptr; });
  }

  std::atomic<int> entered_count{0};
  std::atomic<int> moved_count{0};
  std::atomic<int> exited_count{0};
  std::atomic<DWORD> callback_tid{0};
  std::atomic<bool> registered{false};
  std::atomic<bool> release_isolate{false};

  // Thread 2: Simulated Dart UI isolate thread (NO Win32 message loop).
  std::thread isolate_thread([&] {
    auto window = std::make_shared<nativeapi::Window>(hwnd);
    nativeapi::DropTarget target(window);
    target.AddListener<nativeapi::DropTargetEnteredEvent>([&](const auto&) {
      callback_tid.store(GetCurrentThreadId(), std::memory_order_release);
      ++entered_count;
    });
    target.AddListener<nativeapi::DropTargetMovedEvent>([&](const auto&) { ++moved_count; });
    target.AddListener<nativeapi::DropTargetExitedEvent>([&](const auto&) { ++exited_count; });
    registered.store(target.IsActive(), std::memory_order_release);

    // Deliberately do NOT pump Win32 messages while the drag source calls in.
    while (!release_isolate.load(std::memory_order_acquire)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  });

  // Wait for Thread 2 to finish registering DropTarget.
  for (int i = 0; i < 200 && !registered.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  Check(registered.load(), "DropTarget registered successfully from non-UI thread");

  // Thread 3: Simulated drag source (explorer.exe) in a separate STA apartment.
  // Marshal the registered IDropTarget from the platform thread to Thread 3
  // and invoke DragEnter / DragOver / DragLeave while Thread 2 is not pumping.
  IStream* marshaled_stream = nullptr;
  {
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    nativeapi::detail::PostToThread(platform_tid, [&] {
      auto* raw_target =
          reinterpret_cast<IDropTarget*>(GetPropW(hwnd, L"OleDropTargetInterface"));
      if (raw_target) {
        CoMarshalInterThreadInterfaceInStream(IID_IDropTarget, raw_target, &marshaled_stream);
      }
      {
        std::lock_guard<std::mutex> lk(m);
        done = true;
      }
      cv.notify_one();
    });
    std::unique_lock<std::mutex> lk(m);
    cv.wait_for(lk, std::chrono::seconds(5), [&] { return done; });
  }
  Check(marshaled_stream != nullptr, "OleDropTargetInterface registered on HWND");

  std::atomic<bool> source_done{false};
  HRESULT enter_hr = E_FAIL;
  HRESULT over_hr = E_FAIL;
  HRESULT leave_hr = E_FAIL;
  DWORD enter_effect = 0;
  DWORD over_effect = 0;

  std::thread source_thread([&] {
    OleInitialize(nullptr);
    IDropTarget* proxy = nullptr;
    if (marshaled_stream &&
        SUCCEEDED(CoGetInterfaceAndReleaseStream(marshaled_stream, IID_IDropTarget,
                                                 reinterpret_cast<void**>(&proxy))) &&
        proxy) {
      auto* data = new DummyTextDataObject();
      enter_effect = DROPEFFECT_COPY;
      enter_hr = proxy->DragEnter(data, MK_LBUTTON, POINTL{150, 150}, &enter_effect);
      over_effect = DROPEFFECT_COPY;
      over_hr = proxy->DragOver(MK_LBUTTON, POINTL{180, 180}, &over_effect);
      leave_hr = proxy->DragLeave();
      data->Release();
      proxy->Release();
    }
    OleUninitialize();
    source_done.store(true, std::memory_order_release);
  });

  // If DropTarget had been registered in Thread 2's unpumped STA, source_thread
  // would deadlock forever here. With the fix, it completes in milliseconds.
  for (int i = 0; i < 300 && !source_done.load(std::memory_order_acquire); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  Check(source_done.load(), "cross-apartment DragEnter/DragOver/DragLeave completed without freezing");
  Check(SUCCEEDED(enter_hr) && enter_effect == DROPEFFECT_COPY, "DragEnter accepted copy");
  Check(SUCCEEDED(over_hr) && over_effect == DROPEFFECT_COPY, "DragOver accepted copy");
  Check(SUCCEEDED(leave_hr), "DragLeave succeeded");
  Check(entered_count.load() == 1, "DropTargetEnteredEvent delivered");
  Check(moved_count.load() == 1, "DropTargetMovedEvent delivered");
  Check(exited_count.load() == 1, "DropTargetExitedEvent delivered");
  Check(callback_tid.load() == platform_tid, "IDropTarget callbacks ran on platform thread");

  release_isolate.store(true, std::memory_order_release);
  if (source_thread.joinable()) source_thread.join();
  if (isolate_thread.joinable()) isolate_thread.join();

  // Verify DropTarget revoked its registration on teardown.
  {
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    HANDLE remaining = nullptr;
    nativeapi::detail::PostToThread(platform_tid, [&] {
      remaining = GetPropW(hwnd, L"OleDropTargetInterface");
      {
        std::lock_guard<std::mutex> lk(m);
        done = true;
      }
      cv.notify_one();
    });
    std::unique_lock<std::mutex> lk(m);
    cv.wait_for(lk, std::chrono::seconds(5), [&] { return done; });
    Check(remaining == nullptr, "RevokeDragDrop cleaned up on platform thread");
  }

  stop_platform.store(true, std::memory_order_release);
  if (platform_thread.joinable()) platform_thread.join();

  if (g_failures == 0) {
    std::printf("PASS: drop_target_ui_thread_windows_test\n");
  }
  return g_failures == 0 ? 0 : 1;
}
