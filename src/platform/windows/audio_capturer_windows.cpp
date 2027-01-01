#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <tlhelp32.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#if __has_include(<audioclientactivationparams.h>)
#include <audioclientactivationparams.h>
#define NATIVEAPI_PROCESS_LOOPBACK 1
#endif
#include <wrl.h>
// clang-format on

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "../../audio_capturer_impl.h"
#include "string_utils_windows.h"

namespace nativeapi::detail {
namespace {
using namespace Microsoft::WRL;

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

std::string ExtractExeNameLower(const std::string& path_or_name) {
  const size_t sep = path_or_name.find_last_of("\\/");
  return ToLowerAscii(sep == std::string::npos ? path_or_name : path_or_name.substr(sep + 1));
}

// Resolves an application identifier (executable name such as "chrome.exe" or
// "chrome", or full executable path) to the root process ID of that process
// group so WASAPI PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE captures
// the entire multi-process tree (e.g. Chromium/Electron browser + helpers).
uint32_t ResolveApplicationProcessRoot(const std::string& identifier) {
  const std::string target_lower = ToLowerAscii(identifier);
  const bool match_full_path = target_lower.find('\\') != std::string::npos ||
                               target_lower.find('/') != std::string::npos;
  const std::string target_exe = ExtractExeNameLower(identifier);
  const std::string target_exe_with_ext =
      (target_exe.size() > 4 && target_exe.compare(target_exe.size() - 4, 4, ".exe") == 0)
          ? target_exe
          : (target_exe + ".exe");

  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE)
    return 0;

  std::unordered_map<DWORD, DWORD> matched_parents;
  std::vector<DWORD> matched_order;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  if (Process32FirstW(snapshot, &entry)) {
    do {
      if (entry.th32ProcessID == 0)
        continue;
      const std::string exe_lower = ToLowerAscii(WStringToString(entry.szExeFile));
      bool matched = false;
      if (match_full_path) {
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (proc) {
          wchar_t path[32768];
          DWORD size = 32768;
          if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
            std::string full_lower = ToLowerAscii(WStringToString(std::wstring(path, size)));
            std::replace(full_lower.begin(), full_lower.end(), '/', '\\');
            std::string norm_target = target_lower;
            std::replace(norm_target.begin(), norm_target.end(), '/', '\\');
            matched = (full_lower == norm_target);
          }
          CloseHandle(proc);
        }
      } else {
        matched = (exe_lower == target_exe || exe_lower == target_exe_with_ext);
      }
      if (matched) {
        matched_parents.emplace(entry.th32ProcessID, entry.th32ParentProcessID);
        matched_order.push_back(entry.th32ProcessID);
      }
    } while (Process32NextW(snapshot, &entry));
  }
  CloseHandle(snapshot);

  if (matched_order.empty())
    return 0;
  // Pick the group root whose parent is not itself part of the same executable group.
  for (DWORD pid : matched_order) {
    const DWORD parent = matched_parents[pid];
    if (matched_parents.find(parent) == matched_parents.end())
      return static_cast<uint32_t>(pid);
  }
  return static_cast<uint32_t>(matched_order.front());
}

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

std::string StreamAudio(const std::shared_ptr<AudioSession>& session,
                        const AudioStreamConfig& config) {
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

  uint32_t pid = config.pid;
  if (!config.application_identifier.empty()) {
    pid = ResolveApplicationProcessRoot(config.application_identifier);
    if (!pid)
      return "Application is unavailable";
  }
  if (pid) {
    cleanup.target = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!cleanup.target)
      return "Application is unavailable";
  }
  ComPtr<IAudioClient> client;
  if (pid || config.exclude_own_audio) {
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
  const WORD channels = static_cast<WORD>(config.channel_count);
  const DWORD sample_rate = static_cast<DWORD>(config.sample_rate);
  const WORD block_align = static_cast<WORD>(channels * sizeof(int16_t));
  const DWORD avg_bytes_per_sec = sample_rate * block_align;
  WAVEFORMATEX format{WAVE_FORMAT_PCM, channels, sample_rate, avg_bytes_per_sec, block_align, 16, 0};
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
