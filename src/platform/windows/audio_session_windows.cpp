#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <mmdeviceapi.h>
#include <propsys.h>
// clang-format on

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

#include "../../audio_session_impl.h"
#include "string_utils_windows.h"

namespace nativeapi {
namespace {

// Local PROPERTYKEY definitions avoid pulling in initguid.h side effects.
const PROPERTYKEY kPkeyAudioEndpointFormFactor = {
    {0x1da5d803, 0xd492, 0x4edd, {0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e}},
    0};
const PROPERTYKEY kPkeyDeviceFriendlyName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    14};
const PROPERTYKEY kPkeyDeviceEnumeratorName = {
    {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}},
    24};

class ScopedComInit {
 public:
  ScopedComInit() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) {
      should_uninit_ = true;
      ok_ = true;
    } else if (hr == RPC_E_CHANGED_MODE) {
      ok_ = true;
    }
  }
  ~ScopedComInit() {
    if (should_uninit_) {
      CoUninitialize();
    }
  }
  bool ok() const { return ok_; }

 private:
  bool ok_ = false;
  bool should_uninit_ = false;
};

std::string ReadStringProp(IPropertyStore* store, const PROPERTYKEY& key) {
  if (!store)
    return {};
  PROPVARIANT var;
  PropVariantInit(&var);
  std::string result;
  if (SUCCEEDED(store->GetValue(key, &var))) {
    if (var.vt == VT_LPWSTR && var.pwszVal) {
      result = WStringToString(var.pwszVal);
    }
    PropVariantClear(&var);
  }
  return result;
}

AudioRoute ClassifyDevice(IMMDevice* device) {
  if (!device)
    return AudioRoute::Unknown;

  IPropertyStore* store = nullptr;
  if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) {
    return AudioRoute::Unknown;
  }

  const std::string enumerator_name = ReadStringProp(store, kPkeyDeviceEnumeratorName);
  const std::string friendly_name = ReadStringProp(store, kPkeyDeviceFriendlyName);

  UINT form_factor = static_cast<UINT>(UnknownFormFactor);
  PROPVARIANT ff_var;
  PropVariantInit(&ff_var);
  if (SUCCEEDED(store->GetValue(kPkeyAudioEndpointFormFactor, &ff_var))) {
    if (ff_var.vt == VT_UI4) {
      form_factor = ff_var.ulVal;
    }
    PropVariantClear(&ff_var);
  }
  store->Release();

  const AudioRoute by_desc =
      audio_session_internal::ClassifyDeviceDescription(enumerator_name, friendly_name);
  if (by_desc == AudioRoute::Bluetooth || by_desc == AudioRoute::Usb) {
    return by_desc;
  }

  switch (static_cast<EndpointFormFactor>(form_factor)) {
    case Headphones:
    case Headset:
    case LineLevel:
      return AudioRoute::WiredHeadset;
    case SPDIF:
    case DigitalAudioDisplayDevice:
      return AudioRoute::External;
    case Speakers:
      return by_desc != AudioRoute::Unknown ? by_desc : AudioRoute::BuiltInSpeaker;
    case Handset:
      return AudioRoute::BuiltInEarpiece;
    default:
      return by_desc;
  }
}

AudioRoute QueryDefaultRoute(IMMDeviceEnumerator* existing_enumerator) {
  ScopedComInit com;
  if (!com.ok())
    return AudioRoute::Unknown;

  IMMDeviceEnumerator* enumerator = existing_enumerator;
  bool owned_enumerator = false;
  if (!enumerator) {
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator),
                                reinterpret_cast<void**>(&enumerator))) ||
        !enumerator) {
      return AudioRoute::Unknown;
    }
    owned_enumerator = true;
  }

  IMMDevice* device = nullptr;
  AudioRoute route = AudioRoute::Unknown;
  if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) && device) {
    route = ClassifyDevice(device);
    device->Release();
  }

  if (owned_enumerator) {
    enumerator->Release();
  }
  return route;
}

std::wstring QueryDefaultDeviceId(IMMDeviceEnumerator* enumerator) {
  if (!enumerator)
    return {};
  IMMDevice* device = nullptr;
  if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || !device) {
    return {};
  }
  LPWSTR id = nullptr;
  std::wstring result;
  if (SUCCEEDED(device->GetId(&id)) && id) {
    result = id;
    CoTaskMemFree(id);
  }
  device->Release();
  return result;
}

}  // namespace

struct AudioSession::Impl::Platform {
  struct Watch {
    AudioSession::Impl* impl = nullptr;
    std::atomic<bool> active{true};
    std::mutex state_mutex;
    std::wstring last_default_id;
    AudioRoute last_route = AudioRoute::Unknown;
    std::wstring unplugged_id;
  };

  class NotificationClient final : public IMMNotificationClient {
   public:
    explicit NotificationClient(std::shared_ptr<Watch> watch) : watch_(std::move(watch)) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
      return static_cast<ULONG>(ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
    }

    ULONG STDMETHODCALLTYPE Release() override {
      const ULONG next =
          static_cast<ULONG>(ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1);
      if (next == 0) {
        delete this;
      }
      return next;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
      if (!ppv)
        return E_POINTER;
      if (riid == IID_IUnknown || riid == __uuidof(IMMNotificationClient)) {
        *ppv = static_cast<IMMNotificationClient*>(this);
        AddRef();
        return S_OK;
      }
      *ppv = nullptr;
      return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId,
                                                   DWORD dwNewState) override {
      if (!watch_ || !watch_->active.load(std::memory_order_acquire))
        return S_OK;
      if (pwstrDeviceId && (dwNewState == DEVICE_STATE_UNPLUGGED ||
                            dwNewState == DEVICE_STATE_NOTPRESENT ||
                            dwNewState == DEVICE_STATE_DISABLED)) {
        std::lock_guard<std::mutex> lock(watch_->state_mutex);
        watch_->unplugged_id = pwstrDeviceId;
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
      if (!watch_ || !watch_->active.load(std::memory_order_acquire))
        return S_OK;
      if (pwstrDeviceId) {
        std::lock_guard<std::mutex> lock(watch_->state_mutex);
        watch_->unplugged_id = pwstrDeviceId;
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow,
                                                     ERole role,
                                                     LPCWSTR pwstrDefaultDeviceId) override {
      if (flow != eRender || role != eConsole)
        return S_OK;
      if (!watch_ || !watch_->active.load(std::memory_order_acquire))
        return S_OK;

      const std::wstring new_id = pwstrDefaultDeviceId ? pwstrDefaultDeviceId : L"";
      const AudioRoute new_route = QueryDefaultRoute(nullptr);

      AudioRouteChangeReason reason = AudioRouteChangeReason::NewDeviceAvailable;
      {
        std::lock_guard<std::mutex> lock(watch_->state_mutex);
        if (new_id.empty() ||
            (!watch_->last_default_id.empty() && watch_->unplugged_id == watch_->last_default_id)) {
          reason = AudioRouteChangeReason::OldDeviceUnavailable;
        } else if (new_id == watch_->last_default_id && new_route == watch_->last_route) {
          return S_OK;
        }
        watch_->last_default_id = new_id;
        watch_->last_route = new_route;
        watch_->unplugged_id.clear();
      }

      if (watch_->active.load(std::memory_order_acquire) && watch_->impl) {
        watch_->impl->EmitRouteChanged(reason, new_route);
      }
      return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
      return S_OK;
    }

   private:
    std::atomic<LONG> ref_count_{1};
    std::shared_ptr<Watch> watch_;
  };

  mutable std::mutex mutex;
  AudioSessionCategory category = AudioSessionCategory::Ambient;
  bool duck_others = false;
  bool active = false;

  std::shared_ptr<Watch> watch;
  IMMDeviceEnumerator* enumerator = nullptr;
  NotificationClient* client = nullptr;
  bool com_initialized = false;
};

bool AudioSession::IsSupported() {
  return true;
}

AudioSession::Impl::Impl(AudioSession* owner)
    : owner(owner), platform(std::make_unique<Platform>()) {}

AudioSession::Impl::~Impl() {
  StopListening();
}

bool AudioSession::Impl::Configure(AudioSessionCategory category, bool duck_others) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->category = category;
  platform->duck_others = duck_others;
  return true;
}

AudioSessionCategory AudioSession::Impl::GetCategory() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->category;
}

bool AudioSession::Impl::SetActive(bool is_active) {
  std::lock_guard<std::mutex> lock(platform->mutex);
  platform->active = is_active;
  return true;
}

bool AudioSession::Impl::IsActive() const {
  std::lock_guard<std::mutex> lock(platform->mutex);
  return platform->active;
}

bool AudioSession::Impl::SetSpeakerphoneOn(bool) {
  return false;
}

bool AudioSession::Impl::IsSpeakerphoneOn() const {
  return false;
}

AudioRoute AudioSession::Impl::GetCurrentRoute() const {
  return QueryDefaultRoute(nullptr);
}

void AudioSession::Impl::StartListening() {
  std::lock_guard<std::mutex> lock(platform->mutex);
  if (platform->watch)
    return;

  HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (SUCCEEDED(hr)) {
    platform->com_initialized = true;
  } else if (hr != RPC_E_CHANGED_MODE) {
    return;
  }

  IMMDeviceEnumerator* enumerator = nullptr;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void**>(&enumerator))) ||
      !enumerator) {
    if (platform->com_initialized) {
      CoUninitialize();
      platform->com_initialized = false;
    }
    return;
  }

  auto watch = std::make_shared<Platform::Watch>();
  watch->impl = this;
  watch->last_default_id = QueryDefaultDeviceId(enumerator);
  watch->last_route = QueryDefaultRoute(enumerator);

  auto* client = new Platform::NotificationClient(watch);
  if (FAILED(enumerator->RegisterEndpointNotificationCallback(client))) {
    client->Release();
    enumerator->Release();
    if (platform->com_initialized) {
      CoUninitialize();
      platform->com_initialized = false;
    }
    return;
  }

  platform->watch = std::move(watch);
  platform->enumerator = enumerator;
  platform->client = client;
}

void AudioSession::Impl::StopListening() {
  IMMDeviceEnumerator* enumerator = nullptr;
  Platform::NotificationClient* client = nullptr;
  std::shared_ptr<Platform::Watch> watch;
  bool uninit = false;
  {
    std::lock_guard<std::mutex> lock(platform->mutex);
    watch = std::move(platform->watch);
    if (watch) {
      watch->active.store(false, std::memory_order_release);
    }
    enumerator = platform->enumerator;
    client = platform->client;
    platform->enumerator = nullptr;
    platform->client = nullptr;
    uninit = platform->com_initialized;
    platform->com_initialized = false;
  }

  if (enumerator && client) {
    enumerator->UnregisterEndpointNotificationCallback(client);
  }
  if (client) {
    client->Release();
  }
  if (enumerator) {
    enumerator->Release();
  }
  if (uninit) {
    CoUninitialize();
  }
}

}  // namespace nativeapi
