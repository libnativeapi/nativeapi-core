#include "winui3_runtime_windows.h"
#include <windows.h>
#include <memory>
#undef GetCurrentTime
#include <MddBootstrap.h>
#include <WindowsAppSDK-VersionInfo.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>


namespace nativeapi {
namespace {
namespace X = winrt::Microsoft::UI::Xaml;
namespace C = X::Controls;
namespace D = winrt::Microsoft::UI::Dispatching;
namespace H = X::Hosting;
struct BackendApplication : X::ApplicationT<BackendApplication, X::Markup::IXamlMetadataProvider> {
  X::XamlTypeInfo::XamlControlsXamlMetaDataProvider provider;
  X::Markup::IXamlType GetXamlType(const winrt::Windows::UI::Xaml::Interop::TypeName& type) {
    return provider.GetXamlType(type);
  }
  X::Markup::IXamlType GetXamlType(const winrt::hstring& name) {
    return provider.GetXamlType(name);
  }
  winrt::com_array<X::Markup::XmlnsDefinition> GetXmlnsDefinitions() {
    return provider.GetXmlnsDefinitions();
  }
};

// One XAML environment per calling STA, reused between popup sessions. Never
// shut down a DispatcherQueue owned by an embedding application.
struct XamlThread {
  HMODULE bootstrap = nullptr;
  bool bootstrapped = false;
  bool initialized = false;
  D::DispatcherQueueController controller{nullptr};
  H::WindowsXamlManager manager{nullptr};
  X::Application application{nullptr};

  void Initialize() {
    if (initialized) return;
    APTTYPE apartment;
    APTTYPEQUALIFIER qualifier;
    winrt::check_hresult(CoGetApartmentType(&apartment, &qualifier));
    if (apartment != APTTYPE_STA && apartment != APTTYPE_MAINSTA)
      winrt::throw_hresult(RPC_E_WRONG_THREAD);

    // A WinUI host may already have configured its package graph and queue.
    if (!winrt::try_get_activation_factory<X::Application>()) {
      if (!bootstrap)
        bootstrap = LoadLibraryExW(L"Microsoft.WindowsAppRuntime.Bootstrap.dll", nullptr,
                                  LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
      if (!bootstrap) winrt::throw_last_error();
      auto initialize = reinterpret_cast<decltype(&MddBootstrapInitialize2)>(
          GetProcAddress(bootstrap, "MddBootstrapInitialize2"));
      if (!initialize) winrt::throw_hresult(E_NOINTERFACE);
      PACKAGE_VERSION version{};
      version.Version = WINDOWSAPPSDK_RUNTIME_VERSION_UINT64;
      HRESULT hr = initialize(WINDOWSAPPSDK_RELEASE_MAJORMINOR,
                              WINDOWSAPPSDK_RELEASE_VERSION_TAG_W, version,
                              MddBootstrapInitializeOptions_None);
      if (FAILED(hr)) {
        // Accept any installed runtime matching the SDK's Major.Minor release
        // when the host has an older patch DDLM than the NuGet headers.
        PACKAGE_VERSION any_version{};
        hr = initialize(WINDOWSAPPSDK_RELEASE_MAJORMINOR,
                        WINDOWSAPPSDK_RELEASE_VERSION_TAG_W, any_version,
                        MddBootstrapInitializeOptions_None);
      }
      winrt::check_hresult(hr);
      bootstrapped = true;
    }
    if (!D::DispatcherQueue::GetForCurrentThread())
      controller = D::DispatcherQueueController::CreateOnCurrentThread();
    if (!X::Application::Current()) application = winrt::make<BackendApplication>();
    manager = H::WindowsXamlManager::InitializeForCurrentThread();
    if (application)
      X::Application::Current().Resources().MergedDictionaries().Append(C::XamlControlsResources());
    // Windows App SDK 1.6 OverlappedPresenter::SetBorderAndTitleBar(false, false)
    // transiently loads and FreeLibrary's Microsoft.UI.Input.dll; if no XAML
    // island has pinned it yet (e.g. a frameless window created first), unloading
    // mid-SetFeatureStyles fails fast in UnregisterWindowFeature (0xe0464645).
    for (const wchar_t* mod_name :
         {L"Microsoft.UI.Input.dll", L"Microsoft.UI.Windowing.Core.dll"}) {
      if (HMODULE mod = LoadLibraryW(mod_name)) {
        HMODULE pinned = nullptr;
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(mod), &pinned);
      }
    }
    initialized = true;
  }

  ~XamlThread() {
    APTTYPE apartment{};
    APTTYPEQUALIFIER qualifier{};
    if (FAILED(CoGetApartmentType(&apartment, &qualifier))) {
      // COM is already uninitialized (e.g. process exit TLS teardown after
      // Application::~Application() called CoUninitialize()). Detach WinRT
      // refs rather than touching the XAML runtime or calling FreeLibrary
      // under the loader lock.
      (void)winrt::detach_abi(manager);
      (void)winrt::detach_abi(controller);
      (void)winrt::detach_abi(application);
      return;
    }
    try {
      if (manager) manager.Close();
      manager = nullptr;
      if (controller) {
        auto shutdown = controller.ShutdownQueueAsync();
        bool quit = false;
        int exit_code = 0;
        while (shutdown.Status() == winrt::Windows::Foundation::AsyncStatus::Started) {
          MSG msg{};
          const int result = GetMessageW(&msg, nullptr, 0, 0);
          if (result < 0) break;
          if (!result) { quit = true; exit_code = static_cast<int>(msg.wParam); continue; }
          TranslateMessage(&msg);
          DispatchMessageW(&msg);
        }
        if (quit) PostQuitMessage(exit_code);
      }
    } catch (...) { /* No exceptions from thread teardown. */ }
    application = nullptr;
    controller = nullptr;
    if (bootstrapped) {
      auto shutdown = reinterpret_cast<decltype(&MddBootstrapShutdown)>(
          GetProcAddress(bootstrap, "MddBootstrapShutdown"));
      if (shutdown) shutdown();
    }
    if (bootstrap) FreeLibrary(bootstrap);
  }
};

// A standalone owner can release XAML while its STA is still able to pump
// messages, before process teardown. Other callers retain the TLS fallback.
thread_local std::unique_ptr<XamlThread> runtime;
}
void InitializeWinUI3() {
  if (!runtime) runtime = std::make_unique<XamlThread>();
  runtime->Initialize();
}

void ShutdownWinUI3() {
  runtime.reset();
}
}
