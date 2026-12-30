// clang-format off
#include <windows.h>
#include <dwrite_1.h>
// clang-format on

#include "../../font_manager_impl.h"
#include "../../foundation/font_runtime_state.h"
#include "font_resolution_windows.h"
#include "string_utils_windows.h"
#include "window_identity_windows.h"

#include <atomic>
#include <future>
#include <string>
#include <thread>

namespace nativeapi {

namespace {

using DWriteCreateFactoryFn = HRESULT(WINAPI*)(DWRITE_FACTORY_TYPE, REFIID, IUnknown**);

DWriteCreateFactoryFn ResolveDWriteCreateFactory() {
  static DWriteCreateFactoryFn create_fn = []() -> DWriteCreateFactoryFn {
    HMODULE module = LoadLibraryW(L"dwrite.dll");
    if (!module) {
      return nullptr;
    }
    return reinterpret_cast<DWriteCreateFactoryFn>(GetProcAddress(module, "DWriteCreateFactory"));
  }();
  return create_fn;
}

IDWriteFactory* CreateFontManagerDWriteFactory() {
  DWriteCreateFactoryFn create_fn = ResolveDWriteCreateFactory();
  if (!create_fn) {
    return nullptr;
  }
  IUnknown* unknown = nullptr;
  if (FAILED(create_fn(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &unknown)) ||
      !unknown) {
    return nullptr;
  }
  return static_cast<IDWriteFactory*>(unknown);
}

std::string ReadLocalizedName(IDWriteLocalizedStrings* strings, const wchar_t* locale) {
  if (!strings) {
    return {};
  }
  UINT32 index = 0;
  BOOL exists = FALSE;
  if (!locale || FAILED(strings->FindLocaleName(locale, &index, &exists)) || !exists) {
    if (strings->GetCount() == 0) {
      return {};
    }
    index = 0;
  }
  UINT32 length = 0;
  if (FAILED(strings->GetStringLength(index, &length)) || length == 0) {
    return {};
  }
  std::wstring buffer(length + 1, L'\0');
  if (FAILED(strings->GetString(index, buffer.data(), length + 1))) {
    return {};
  }
  buffer.resize(length);
  return WStringToString(buffer);
}

constexpr wchar_t kFontMonitorWindowClass[] = L"NativeApiFontManagerMonitor";

}  // namespace

struct FontManager::Impl::Platform {
  std::atomic<bool> running{false};
  std::thread monitor_thread;
  std::atomic<HWND> hwnd{nullptr};

  static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if (msg == WM_FONTCHANGE) {
      auto* impl = reinterpret_cast<FontManager::Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
      if (impl) {
        impl->NotifyPlatformChanged();
      }
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }

  void Start(FontManager::Impl* impl) {
    if (running.exchange(true)) {
      return;
    }
    std::promise<HWND> ready_promise;
    std::future<HWND> ready_future = ready_promise.get_future();
    monitor_thread = std::thread([this, impl, ready = std::move(ready_promise)]() mutable {
      WNDCLASSEXW wc{};
      wc.cbSize = sizeof(wc);
      wc.lpfnWndProc = WndProc;
      wc.hInstance = GetModuleHandleW(nullptr);
      wc.lpszClassName = kFontMonitorWindowClass;
      RegisterClassExW(&wc);

      // Use a hidden top-level window (nullptr parent, not HWND_MESSAGE) so
      // HWND_BROADCAST messages such as WM_FONTCHANGE are delivered.
      HWND w = CreateWindowExW(0, kFontMonitorWindowClass, L"", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                               nullptr, wc.hInstance, impl);
      detail::MarkInternalWindow(w);
      hwnd.store(w, std::memory_order_release);
      ready.set_value(w);
      if (!w) {
        running.store(false, std::memory_order_release);
        return;
      }

      MSG msg{};
      while (running.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
      }
      if (IsWindow(w)) {
        DestroyWindow(w);
      }
      hwnd.store(nullptr, std::memory_order_release);
    });

    if (!ready_future.get() && monitor_thread.joinable()) {
      monitor_thread.join();
    }
  }

  void Stop() {
    if (!running.exchange(false)) {
      return;
    }
    HWND w = hwnd.load(std::memory_order_acquire);
    if (w && IsWindow(w)) {
      PostMessageW(w, WM_QUIT, 0, 0);
    }
    if (monitor_thread.joinable()) {
      monitor_thread.join();
    }
  }

  ~Platform() { Stop(); }
};

FontManager::Impl::Impl(FontManager* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

FontManager::Impl::~Impl() {
  StopNativeListening();
}

bool FontManager::Impl::IsNativeSupported() {
  return true;
}

bool FontManager::Impl::IsNativeFontMatchingSupported() {
  return windows_font::GetDirectWriteFactory() != nullptr;
}

FontMatchResult FontManager::Impl::ResolveNativeFont(const FontMatchOptions& options) {
  return windows_font::ResolveWindowsFontMatch(options, detail::IsWinUI3FontBackendActive());
}

bool FontManager::Impl::QueryNativeFamilyCapabilities(const std::string& family_name,
                                                      FontFamilyCapabilities& out_caps,
                                                      std::vector<FontFaceInfo>& out_faces) {
  return windows_font::QueryWindowsFamilyCapabilities(
      family_name, detail::IsWinUI3FontBackendActive(), out_caps, out_faces);
}

bool FontManager::Impl::EnumerateNativeFontFamilies(std::vector<FontFamilyInfo>& out_families) {
  IDWriteFactory* factory = CreateFontManagerDWriteFactory();
  if (!factory) {
    return false;
  }

  IDWriteFontCollection* collection = nullptr;
  const HRESULT hr = factory->GetSystemFontCollection(&collection, TRUE);
  if (FAILED(hr) || !collection) {
    factory->Release();
    return false;
  }

  wchar_t user_locale[LOCALE_NAME_MAX_LENGTH] = {};
  const bool has_user_locale = GetUserDefaultLocaleName(user_locale, LOCALE_NAME_MAX_LENGTH) > 0;

  const UINT32 count = collection->GetFontFamilyCount();
  out_families.reserve(count);

  for (UINT32 i = 0; i < count; ++i) {
    IDWriteFontFamily* family = nullptr;
    if (FAILED(collection->GetFontFamily(i, &family)) || !family) {
      continue;
    }

    IDWriteLocalizedStrings* names = nullptr;
    std::string canonical;
    std::string display;
    if (SUCCEEDED(family->GetFamilyNames(&names)) && names) {
      canonical = ReadLocalizedName(names, L"en-US");
      display = has_user_locale ? ReadLocalizedName(names, user_locale) : canonical;
      if (display.empty()) {
        display = canonical;
      }
      names->Release();
    }

    bool is_monospace = false;
    if (family->GetFontCount() > 0) {
      IDWriteFont* font = nullptr;
      if (SUCCEEDED(family->GetFont(0, &font)) && font) {
        IDWriteFont1* font1 = nullptr;
        if (SUCCEEDED(font->QueryInterface(__uuidof(IDWriteFont1),
                                           reinterpret_cast<void**>(&font1))) &&
            font1) {
          is_monospace = font1->IsMonospacedFont() != FALSE;
          font1->Release();
        }
        font->Release();
      }
    }

    family->Release();
    if (!canonical.empty()) {
      FontFamilyInfo info;
      info.name = std::move(canonical);
      info.display_name = std::move(display);
      info.is_monospace = is_monospace;
      info.is_available = true;
      out_families.push_back(std::move(info));
    }
  }

  collection->Release();
  factory->Release();
  return true;
}

void FontManager::Impl::StartNativeListening() {
  if (platform) {
    platform->Start(this);
  }
}

void FontManager::Impl::StopNativeListening() {
  if (platform) {
    platform->Stop();
  }
}

}  // namespace nativeapi
