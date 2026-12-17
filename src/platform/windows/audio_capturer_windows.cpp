#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#if __has_include(<audioclientactivationparams.h>)
#include <audioclientactivationparams.h>
#define NATIVEAPI_PROCESS_LOOPBACK 1
#endif
#include <wrl.h>
// clang-format on

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_set>

#include "../../audio_capturer_impl.h"
#include "string_utils_windows.h"

namespace nativeapi::detail {
namespace {
using namespace Microsoft::WRL;

#ifdef NATIVEAPI_PROCESS_LOOPBACK
auto ActivateProcessAudio() {
  using VersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
  static auto activate = []() -> decltype(&ActivateAudioInterfaceAsync) {
    auto version = reinterpret_cast<VersionFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW os{sizeof(os)};
    if (!version || version(&os) || os.dwBuildNumber < 20348)
      return nullptr;
    static HMODULE module = LoadLibraryExW(L"mmdevapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? reinterpret_cast<decltype(&ActivateAudioInterfaceAsync)>(
                        GetProcAddress(module, "ActivateAudioInterfaceAsync"))
                  : nullptr;
  }();
  return activate;
}

class Activation final : public RuntimeClass<RuntimeClassFlags<ClassicCom>,
                                             IActivateAudioInterfaceCompletionHandler,
                                             FtmBase> {
 public:
  IFACEMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation* operation) override {
    ComPtr<IUnknown> result;
    HRESULT status = E_FAIL;
    std::lock_guard<std::mutex> lock(mutex);
    if (SUCCEEDED(operation->GetActivateResult(&status, &result)) && SUCCEEDED(status) && result)
      result.As(&client);
    done = true;
    ready.notify_one();
    return S_OK;
  }

  std::mutex mutex;
  std::condition_variable ready;
  bool done = false;
  ComPtr<IAudioClient> client;
};

ComPtr<IAudioClient> ProcessClient(uint32_t pid, const std::shared_ptr<AudioSession>& session) {
  auto activate = ActivateProcessAudio();
  if (!activate)
    return {};
  AUDIOCLIENT_ACTIVATION_PARAMS params{};
  params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  params.ProcessLoopbackParams.TargetProcessId = pid ? pid : GetCurrentProcessId();
  params.ProcessLoopbackParams.ProcessLoopbackMode =
      pid ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
          : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
  PROPVARIANT variant{};
  variant.vt = VT_BLOB;
  variant.blob = {sizeof(params), reinterpret_cast<BYTE*>(&params)};
  auto completion = Make<Activation>();
  ComPtr<IActivateAudioInterfaceAsyncOperation> operation;
  if (!completion || FAILED(activate(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
                                     &variant, completion.Get(), &operation)))
    return {};
  std::unique_lock<std::mutex> lock(completion->mutex);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (!completion->done && !session->Finished() && std::chrono::steady_clock::now() < deadline)
    completion->ready.wait_for(lock, std::chrono::milliseconds(50));
  return completion->client;
}
#endif

struct Applications {
  DWORD foreground = 0;
  std::unordered_set<DWORD> seen;
  std::vector<AudioApplication> apps;
};
BOOL CALLBACK Collect(HWND window, LPARAM value) {
  auto& result = *reinterpret_cast<Applications*>(value);
  if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) ||
      (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW))
    return TRUE;
  DWORD pid = 0;
  GetWindowThreadProcessId(window, &pid);
  wchar_t title[512]{};
  if (!pid || !GetWindowTextW(window, title, 512) || !result.seen.insert(pid).second)
    return TRUE;
  std::string identifier;
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (process) {
    wchar_t path[32768];
    DWORD size = 32768;
    if (QueryFullProcessImageNameW(process, 0, path, &size))
      identifier = WStringToString(std::wstring(path, size));
    CloseHandle(process);
  }
  result.apps.push_back(
      {pid, identifier, WStringToString(title), nullptr, pid == result.foreground});
  return TRUE;
}
}  // namespace

std::vector<AudioApplication> AudioApplications() {
  Applications result;
  GetWindowThreadProcessId(GetForegroundWindow(), &result.foreground);
  EnumWindows(Collect, reinterpret_cast<LPARAM>(&result));
  return std::move(result.apps);
}

AudioCapabilities AudioBackend() {
  bool process = false;
#ifdef NATIVEAPI_PROCESS_LOOPBACK
  process = ActivateProcessAudio() != nullptr;
#endif
  return {true, process, process, GetCurrentProcessId()};
}

std::string StreamAudio(const std::shared_ptr<AudioSession>& session, uint32_t pid, bool exclude) {
  if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    return "COM initialization failed";
  struct Cleanup {
    HANDLE target = nullptr;
    ~Cleanup() {
      if (target)
        CloseHandle(target);
      CoUninitialize();
    }
  } cleanup;
  if (pid) {
    cleanup.target = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!cleanup.target)
      return "Application is unavailable";
  }
  ComPtr<IAudioClient> client;
  if (pid || exclude) {
#ifdef NATIVEAPI_PROCESS_LOOPBACK
    client = ProcessClient(pid, session);
#endif
    if (!client)
      return "Process loopback activation failed";
  } else {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(client.GetAddressOf()))))
      return "No default audio output";
  }
  WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
  DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  ComPtr<IAudioCaptureClient> capture;
  if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &format, nullptr)) ||
      FAILED(client->GetService(IID_PPV_ARGS(&capture))) || session->Finished() ||
      FAILED(client->Start()))
    return "WASAPI loopback start failed";
  std::vector<BYTE> silence;
  while (!session->Finished()) {
    if (pid && WaitForSingleObject(cleanup.target, 0) != WAIT_TIMEOUT)
      return "Application exited";
    UINT32 frames = 0;
    if (FAILED(capture->GetNextPacketSize(&frames)))
      return "Audio output disconnected";
    if (!frames) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      continue;
    }
    BYTE* data = nullptr;
    DWORD packet_flags = 0;
    if (FAILED(capture->GetBuffer(&data, &frames, &packet_flags, nullptr, nullptr)))
      return "WASAPI read failed";
    size_t size = static_cast<size_t>(frames) * format.nBlockAlign;
    if (packet_flags & AUDCLNT_BUFFERFLAGS_SILENT) {
      silence.resize(size);
      data = silence.data();
    }
    session->Samples(data, size);
    if (FAILED(capture->ReleaseBuffer(frames)))
      return "WASAPI buffer release failed";
  }
  client->Stop();
  return {};
}
}  // namespace nativeapi::detail
