#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
// clang-format off
#include "../../notification_manager.h"
#include "../notification_utils.h"
#include "../../foundation/dispatcher.h"
#include <windows.h>
#undef GetCurrentTime
#include <shlobj.h>
#include <roapi.h>
#include <initguid.h>
#include <propkey.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.UI.Notifications.h>
// clang-format on
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#ifdef NATIVEAPI_ENABLE_WINUI3
#include <winrt/Microsoft.Windows.AppNotifications.Builder.h>
#include <winrt/Microsoft.Windows.AppNotifications.h>
#include "../../foundation/log.h"
#include "winrt_wait_windows.h"
#include "winui3_runtime_windows.h"
#endif

namespace nativeapi {
namespace {
namespace Toast = winrt::Windows::UI::Notifications;
using winrt::check_hresult;
using winrt::to_hstring;

std::wstring Executable() {
  std::wstring buffer(32768, L'\0');
  DWORD count = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  if (!count || count == buffer.size())
    winrt::throw_last_error();
  buffer.resize(count);
  return buffer;
}

void EnsureShortcut(const std::wstring& name, NotificationShortcutPolicy policy) {
  if (name.empty() || name.size() > 128 || name.find_first_of(L"\\/:*?\"<>|") != name.npos)
    throw winrt::hresult_invalid_argument(L"Invalid notification application name");
  if (policy == NotificationShortcutPolicy::Ignore)
    return;

  PWSTR folder = nullptr;
  check_hresult(SHGetKnownFolderPath(FOLDERID_Programs, KF_FLAG_DEFAULT, nullptr, &folder));
  std::wstring path(folder);
  CoTaskMemFree(folder);
  path += L"\\" + name + L".lnk";
  winrt::com_ptr<IShellLinkW> link;
  check_hresult(
      CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.put())));
  auto file = link.as<IPersistFile>();
  auto properties = link.as<IPropertyStore>();
  if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
    check_hresult(file->Load(path.c_str(), policy == NotificationShortcutPolicy::RequireNoCreate
                                               ? STGM_READ
                                               : STGM_READWRITE));
    PROPVARIANT value{};
    check_hresult(properties->GetValue(PKEY_AppUserModel_ID, &value));
    bool matches = value.vt == VT_LPWSTR && value.pwszVal && name == value.pwszVal;
    PropVariantClear(&value);
    if (matches)
      return;
  } else {
    check_hresult(link->SetPath(Executable().c_str()));
  }
  if (policy == NotificationShortcutPolicy::RequireNoCreate)
    throw winrt::hresult_error(E_FAIL, L"No matching Start menu shortcut");
  PROPVARIANT value{};
  value.vt = VT_LPWSTR;
  value.pwszVal = const_cast<wchar_t*>(name.c_str());
  check_hresult(properties->SetValue(PKEY_AppUserModel_ID, value));
  check_hresult(properties->Commit());
  check_hresult(file->Save(path.c_str(), TRUE));
}

// Windows limits ToastNotification.Tag to 16 characters. Callers keep the full
// identifier (often a UUID) for events and removal.
winrt::hstring ToastTag(const std::string& tag) {
  uint64_t hash = 14695981039346656037ULL;
  for (unsigned char c : tag)
    hash = (hash ^ c) * 1099511628211ULL;
  wchar_t text[17];
  swprintf_s(text, L"%016llx", static_cast<unsigned long long>(hash));
  return text;
}

Toast::ToastNotification MakeToast(const std::string& tag,
                                   const std::string& title,
                                   const std::string& subtitle,
                                   const std::string& body,
                                   bool silent,
                                   const std::vector<std::string>& actions) {
  winrt::Windows::Data::Xml::Dom::XmlDocument xml;
  xml.LoadXml(L"<toast><visual><binding template='ToastGeneric'/></visual></toast>");
  auto binding = xml.SelectSingleNode(L"/toast/visual/binding");
  for (auto* line : {&title, &subtitle, &body}) {
    if (line->empty())
      continue;
    auto text = xml.CreateElement(L"text");
    text.AppendChild(xml.CreateTextNode(to_hstring(*line)));
    binding.AppendChild(text);
  }
  if (!actions.empty()) {
    auto buttons = xml.CreateElement(L"actions");
    for (size_t i = 0; i < actions.size(); ++i) {
      auto button = xml.CreateElement(L"action");
      button.SetAttribute(L"content", to_hstring(actions[i]));
      button.SetAttribute(L"arguments", to_hstring(std::to_string(i)));
      buttons.AppendChild(button);
    }
    xml.DocumentElement().AppendChild(buttons);
  }
  if (silent) {
    auto audio = xml.CreateElement(L"audio");
    audio.SetAttribute(L"silent", L"true");
    xml.DocumentElement().AppendChild(audio);
  }
  Toast::ToastNotification toast(xml);
  toast.Tag(ToastTag(tag));
  toast.Group(L"nativeapi");
  return toast;
}

void DispatchPermissionResult(std::function<void(const NotificationPermissionResult&)> callback,
                              NotificationPermissionStatus status) {
  if (!callback)
    return;
  NotificationPermissionResult result{status};
  if (!RunOnMainThread([callback, result] { callback(result); }))
    callback(result);
}

void DispatchBoolResult(std::function<void(bool)> callback, bool ok) {
  if (!callback)
    return;
  if (!RunOnMainThread([callback, ok] { callback(ok); }))
    callback(ok);
}

struct ScheduledContext {
  std::shared_ptr<std::atomic<bool>> cancelled;
  NotificationManager* owner = nullptr;
  uint64_t generation = 0;
  NotificationRequest request;
};
}  // namespace

class NotificationManager::Impl {
 public:
  struct Entry {
    uint64_t generation;
    Toast::ToastNotification toast;
    std::string payload;
  };
  struct PendingTimer {
    uint64_t generation = 0;
    HANDLE handle = nullptr;
    std::shared_ptr<std::atomic<bool>> cancelled;
  };
  DWORD apartment = 0;
  uint64_t generation = 0;
  std::unordered_map<std::string, Entry> active;
  std::unordered_map<std::string, PendingTimer> timers;
  std::unordered_map<std::string, NotificationChannel> channels;
  Toast::ToastNotifier notifier{nullptr};
  std::string app;
  std::string error;
#ifdef NATIVEAPI_ENABLE_WINUI3
  struct CallbackState {
    std::mutex mutex;
    NotificationManager* owner = nullptr;
    std::unordered_map<std::string, std::string> payloads;
  };
  std::shared_ptr<CallbackState> state = std::make_shared<CallbackState>();
  winrt::Microsoft::Windows::AppNotifications::AppNotificationManager manager{nullptr};
  winrt::event_token token{};
  bool registered = false;
  DWORD thread = 0;
#endif

  void CancelTimer(const std::string& tag) {
    auto it = timers.find(tag);
    if (it == timers.end())
      return;
    if (it->second.cancelled)
      it->second.cancelled->store(true, std::memory_order_release);
    if (it->second.handle)
      DeleteTimerQueueTimer(nullptr, it->second.handle, nullptr);
    timers.erase(it);
  }

  void CancelAllTimers() {
    for (auto& entry : timers) {
      if (entry.second.cancelled)
        entry.second.cancelled->store(true, std::memory_order_release);
      if (entry.second.handle)
        DeleteTimerQueueTimer(nullptr, entry.second.handle, nullptr);
    }
    timers.clear();
  }

  bool ShowRequestNow(NotificationManager* owner, const NotificationRequest& request) {
    if (notifier) {
      if (!detail::ValidateNotificationRequest(request, 5, error))
        return false;
      try {
        bool silent = request.is_silent;
        if (!request.channel_id.empty()) {
          auto ch = channels.find(request.channel_id);
          if (ch != channels.end() && !ch->second.enable_sound)
            silent = true;
        }
        auto toast = MakeToast(request.tag, request.title, request.subtitle, request.body, silent,
                               request.actions);
        auto current_generation = ++generation;
        const std::string tag = request.tag;
        const std::string payload = request.payload;
        auto finish =
            owner->CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
                [owner, tag, current_generation](auto event) {
                  auto it = owner->pimpl_->active.find(tag);
                  if (it == owner->pimpl_->active.end() ||
                      it->second.generation != current_generation)
                    return;
                  auto* closed = dynamic_cast<NotificationClosedEvent*>(event.get());
                  if (!closed || closed->GetReason() != NotificationCloseReason::TimedOut)
                    owner->pimpl_->active.erase(it);
                  owner->EmitAsync(std::move(event));
                }));
        toast.Activated(
            [finish, tag, payload](auto&&, const winrt::Windows::Foundation::IInspectable& args) {
              auto activation = args.try_as<Toast::ToastActivatedEventArgs>();
              auto value = activation ? activation.Arguments() : winrt::hstring{};
              int index = value.empty() ? -1 : _wtoi(value.c_str());
              RunOnMainThread([finish, tag, index, payload] {
                finish(detail::MakeActivatedEvent(tag, index, payload));
              });
            });
        toast.Dismissed([finish, tag](auto&&, const Toast::ToastDismissedEventArgs& args) {
          auto reason = args.Reason();
          RunOnMainThread([finish, tag, reason] {
            finish(std::make_unique<NotificationClosedEvent>(
                tag, reason == Toast::ToastDismissalReason::TimedOut
                         ? NotificationCloseReason::TimedOut
                     : reason == Toast::ToastDismissalReason::UserCanceled
                         ? NotificationCloseReason::UserCanceled
                         : NotificationCloseReason::Unknown));
          });
        });
        toast.Failed([finish, tag](auto&&, const Toast::ToastFailedEventArgs& args) {
          auto failure = winrt::to_string(winrt::hresult_error(args.ErrorCode()).message());
          RunOnMainThread([finish, tag, failure] {
            finish(std::make_unique<NotificationFailedEvent>(tag, failure));
          });
        });
        notifier.Show(toast);
        active.insert_or_assign(tag, Entry{current_generation, toast, payload});
        error.clear();
        owner->EmitAsync<NotificationShownEvent>(tag);
        return true;
      } catch (const winrt::hresult_error& e) {
        error = winrt::to_string(e.message());
        return false;
      }
    }
#ifdef NATIVEAPI_ENABLE_WINUI3
    if (registered && thread == GetCurrentThreadId()) {
      if (!detail::ValidateNotificationRequest(request, 5, error))
        return false;
      try {
        namespace B = winrt::Microsoft::Windows::AppNotifications::Builder;
        B::AppNotificationBuilder builder;
        if (!request.title.empty())
          builder.AddText(winrt::to_hstring(request.title));
        if (!request.subtitle.empty())
          builder.AddText(winrt::to_hstring(request.subtitle));
        if (!request.body.empty())
          builder.AddText(winrt::to_hstring(request.body));
        builder.AddArgument(L"tag", winrt::to_hstring(request.tag));
        builder.AddArgument(L"action", L"open");
        for (size_t i = 0; i < request.actions.size(); ++i) {
          B::AppNotificationButton button(winrt::to_hstring(request.actions[i]));
          button.AddArgument(L"tag", winrt::to_hstring(request.tag));
          button.AddArgument(L"action", L"button");
          if (i > 0)
            button.AddArgument(L"index", winrt::to_hstring(std::to_string(i)));
          builder.AddButton(button);
        }
        auto notification = builder.BuildNotification();
        notification.Tag(ToastTag(request.tag));
        notification.Group(L"nativeapi");
        {
          std::lock_guard<std::mutex> lock(state->mutex);
          state->payloads[request.tag] = request.payload;
        }
        manager.Show(notification);
        if (!notification.Id()) {
          error = "Windows did not assign a notification ID";
          NATIVEAPI_LOG_WARN("NotificationManager", "PostAsync failed: " << error);
          return false;
        }
        error.clear();
        owner->EmitAsync<NotificationShownEvent>(request.tag);
        return true;
      } catch (const winrt::hresult_error& e) {
        error = winrt::to_string(e.message());
        NATIVEAPI_LOG_ERROR("NotificationManager", "PostAsync failed: " << error);
        return false;
      }
    }
#endif
    error = "Call Initialize or InitializeForApp first";
    return false;
  }

  static VOID CALLBACK OnScheduledTimer(PVOID parameter, BOOLEAN) {
    std::unique_ptr<ScheduledContext> ctx(static_cast<ScheduledContext*>(parameter));
    if (!ctx || !ctx->cancelled || ctx->cancelled->load(std::memory_order_acquire))
      return;
    auto shared_ctx = std::shared_ptr<ScheduledContext>(std::move(ctx));
    RunOnMainThread([shared_ctx] {
      if (shared_ctx->cancelled->load(std::memory_order_acquire))
        return;
      auto* owner = shared_ctx->owner;
      auto& timers = owner->pimpl_->timers;
      auto it = timers.find(shared_ctx->request.tag);
      if (it == timers.end() || it->second.generation != shared_ctx->generation)
        return;
      if (it->second.handle)
        DeleteTimerQueueTimer(nullptr, it->second.handle, nullptr);
      timers.erase(it);
      if (!owner->pimpl_->ShowRequestNow(owner, shared_ctx->request)) {
        owner->EmitAsync<NotificationFailedEvent>(shared_ctx->request.tag,
                                                  owner->pimpl_->error);
      }
    });
  }
};

NotificationManager::NotificationManager() : pimpl_(std::make_unique<Impl>()) {}
NotificationManager& NotificationManager::GetInstance() {
  static NotificationManager instance;
  return instance;
}
NotificationManager::~NotificationManager() {
  ShutdownEmitter();
  Shutdown();
}
bool NotificationManager::IsSupported() {
  return true;
}
bool NotificationManager::InitializeForApp(const std::string& app_name,
                                           NotificationShortcutPolicy policy) {
  try {
    if (!pimpl_->apartment) {
      HRESULT hr = RoInitialize(RO_INIT_SINGLETHREADED);
      if (hr != RPC_E_CHANGED_MODE) {
        check_hresult(hr);
        pimpl_->apartment = GetCurrentThreadId();
      }
    }
    auto id = to_hstring(app_name);
    EnsureShortcut(id.c_str(), policy);
    auto notifier = Toast::ToastNotificationManager::CreateToastNotifier(id);
    if (pimpl_->app != app_name)
      pimpl_->active.clear();
    pimpl_->app = app_name;
    pimpl_->notifier = notifier;
    pimpl_->error.clear();
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    return false;
  }
}

bool NotificationManager::ShowLocal(const std::string& tag,
                                    const std::string& title,
                                    const std::string& subtitle,
                                    const std::string& message,
                                    bool is_silent,
                                    const std::vector<std::string>& actions) {
  if (!pimpl_->notifier || tag.empty() || actions.size() > 5) {
    pimpl_->error = "Call InitializeForApp and provide a tag and up to five actions";
    return false;
  }
  pimpl_->CancelTimer(tag);
  NotificationRequest request;
  request.tag = tag;
  request.title = title;
  request.subtitle = subtitle;
  request.body = message;
  request.is_silent = is_silent;
  request.actions = actions;
  return pimpl_->ShowRequestNow(this, request);
}
bool NotificationManager::Initialize() {
  if (pimpl_->notifier)
    return true;
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (pimpl_->registered)
    return pimpl_->thread == GetCurrentThreadId();
  pimpl_->error.clear();
  try {
    InitializeWinUI3();
    pimpl_->thread = GetCurrentThreadId();
    pimpl_->manager =
        winrt::Microsoft::Windows::AppNotifications::AppNotificationManager::Default();
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      pimpl_->state->owner = this;
    }
    pimpl_->token =
        pimpl_->manager.NotificationInvoked([state = pimpl_->state](auto&&, auto&& args) {
          std::lock_guard<std::mutex> lock(state->mutex);
          if (!state->owner)
            return;
          const std::string argument = winrt::to_string(args.Argument());
          NotificationActivatedEvent parsed(argument);
          std::string payload;
          auto it = state->payloads.find(parsed.GetTag());
          if (it != state->payloads.end())
            payload = it->second;
          state->owner->EmitAsync<NotificationActivatedEvent>(
              argument, parsed.GetTag(), parsed.GetActionIndex(), payload);
        });
    pimpl_->manager.Register();
    pimpl_->registered = true;
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    NATIVEAPI_LOG_ERROR("NotificationManager", "Initialize failed: " << pimpl_->error);
    Shutdown();
    return false;
  }
#else
  try {
    auto path = Executable();
    auto name = path.substr(path.find_last_of(L"\\") + 1);
    return InitializeForApp(winrt::to_string(name.substr(0, name.find_last_of(L'.'))),
                            NotificationShortcutPolicy::RequireCreate);
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    return false;
  }
#endif
}
void NotificationManager::Shutdown() {
  pimpl_->CancelAllTimers();
  pimpl_->active.clear();
  pimpl_->notifier = nullptr;
  if (pimpl_->apartment == GetCurrentThreadId()) {
    RoUninitialize();
    pimpl_->apartment = 0;
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  {
    std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
    pimpl_->state->owner = nullptr;
    pimpl_->state->payloads.clear();
  }
  try {
    if (pimpl_->manager) {
      if (pimpl_->token.value)
        pimpl_->manager.NotificationInvoked(pimpl_->token);
      if (pimpl_->registered)
        pimpl_->manager.Unregister();
    }
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    NATIVEAPI_LOG_WARN("NotificationManager", "Shutdown failed: " << pimpl_->error);
  }
  pimpl_->manager = nullptr;
  pimpl_->token = {};
  pimpl_->registered = false;
#endif
}
void NotificationManager::GetPermissionStatusAsync(
    std::function<void(const NotificationPermissionResult&)> callback) const {
  if (!callback)
    return;
  NotificationPermissionStatus status = NotificationPermissionStatus::Granted;
  try {
    if (pimpl_->notifier) {
      status = pimpl_->notifier.Setting() == Toast::NotificationSetting::Enabled
                   ? NotificationPermissionStatus::Granted
                   : NotificationPermissionStatus::Denied;
    }
#ifdef NATIVEAPI_ENABLE_WINUI3
    else if (pimpl_->manager) {
      status = pimpl_->manager.Setting() ==
                       winrt::Microsoft::Windows::AppNotifications::AppNotificationSetting::Enabled
                   ? NotificationPermissionStatus::Granted
                   : NotificationPermissionStatus::Denied;
    }
#endif
  } catch (const winrt::hresult_error&) {
    status = NotificationPermissionStatus::Granted;
  }
  DispatchPermissionResult(std::move(callback), status);
}
void NotificationManager::RequestPermissionAsync(
    const NotificationPermissionOptions&,
    std::function<void(const NotificationPermissionResult&)> callback) {
  GetPermissionStatusAsync(std::move(callback));
}
bool NotificationManager::RegisterChannel(const NotificationChannel& channel) {
  if (!detail::ValidateNotificationChannel(channel, pimpl_->error))
    return false;
  pimpl_->channels[channel.id] = channel;
  pimpl_->error.clear();
  return true;
}
void NotificationManager::PostAsync(const NotificationRequest& request,
                                    std::function<void(bool)> callback) {
  if (!detail::ValidateNotificationRequest(request, 5, pimpl_->error)) {
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  pimpl_->CancelTimer(request.tag);
  if (request.delay_ms == 0) {
    const bool ok = pimpl_->ShowRequestNow(this, request);
    DispatchBoolResult(std::move(callback), ok);
    return;
  }
  bool ready = static_cast<bool>(pimpl_->notifier);
#ifdef NATIVEAPI_ENABLE_WINUI3
  ready = ready || (pimpl_->registered && pimpl_->thread == GetCurrentThreadId());
#endif
  if (!ready) {
    pimpl_->error = "Call Initialize or InitializeForApp first";
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  auto cancelled = std::make_shared<std::atomic<bool>>(false);
  const uint64_t timer_generation = ++pimpl_->generation;
  auto* ctx = new ScheduledContext{cancelled, this, timer_generation, request};
  HANDLE timer = nullptr;
  const DWORD due = request.delay_ms > 0x7FFFFFFFLL
                        ? static_cast<DWORD>(0x7FFFFFFFU)
                        : static_cast<DWORD>(request.delay_ms);
  if (!CreateTimerQueueTimer(&timer, nullptr, Impl::OnScheduledTimer, ctx, due, 0,
                             WT_EXECUTEDEFAULT | WT_EXECUTEONLYONCE)) {
    delete ctx;
    pimpl_->error = "Failed to schedule delayed notification timer";
    DispatchBoolResult(std::move(callback), false);
    return;
  }
  pimpl_->timers.insert_or_assign(request.tag, Impl::PendingTimer{timer_generation, timer, cancelled});
  pimpl_->error.clear();
  DispatchBoolResult(std::move(callback), true);
}
bool NotificationManager::Show(const std::string& title,
                               const std::string& message,
                               const std::string& tag,
                               const std::string& button_label) {
  if (pimpl_->notifier)
    return ShowLocal(tag, title, "", message, false, detail::NotificationButtons(button_label));
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (!pimpl_->registered || pimpl_->thread != GetCurrentThreadId()) {
    pimpl_->error = "Initialize notifications on the calling UI thread first";
    return false;
  }
  if (tag.empty() || tag.size() > 16 ||
      tag.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
          std::string::npos) {
    pimpl_->error =
        "Notification tag must contain 1-16 ASCII letters, digits, underscores or hyphens";
    return false;
  }
  pimpl_->error.clear();
  try {
    namespace B = winrt::Microsoft::Windows::AppNotifications::Builder;
    B::AppNotificationBuilder builder;
    builder.AddText(winrt::to_hstring(title));
    builder.AddText(winrt::to_hstring(message));
    builder.AddArgument(L"tag", winrt::to_hstring(tag));
    builder.AddArgument(L"action", L"open");
    if (!button_label.empty()) {
      B::AppNotificationButton button(winrt::to_hstring(button_label));
      button.AddArgument(L"tag", winrt::to_hstring(tag));
      button.AddArgument(L"action", L"button");
      builder.AddButton(button);
    }
    auto notification = builder.BuildNotification();
    notification.Tag(winrt::to_hstring(tag));
    notification.Group(L"nativeapi");
    pimpl_->manager.Show(notification);
    if (!notification.Id()) {
      pimpl_->error = "Windows did not assign a notification ID";
      NATIVEAPI_LOG_WARN("NotificationManager", "Show failed: " << pimpl_->error);
      return false;
    }
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    NATIVEAPI_LOG_ERROR("NotificationManager", "Show failed: " << pimpl_->error);
  }
#else
  pimpl_->error = "Initialize notifications first";
#endif
  return false;
}
bool NotificationManager::Remove(const std::string& tag) {
  pimpl_->CancelTimer(tag);
  if (pimpl_->notifier) {
    try {
      auto it = pimpl_->active.find(tag);
      if (it != pimpl_->active.end()) {
        pimpl_->notifier.Hide(it->second.toast);
        pimpl_->active.erase(it);
        EmitAsync<NotificationClosedEvent>(tag, NotificationCloseReason::Unknown);
      }
      pimpl_->error.clear();
      return true;
    } catch (const winrt::hresult_error& e) {
      pimpl_->error = winrt::to_string(e.message());
      return false;
    }
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (!pimpl_->registered || pimpl_->thread != GetCurrentThreadId()) {
    pimpl_->error = "Initialize notifications on the calling UI thread first";
    return false;
  }
  try {
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      pimpl_->state->payloads.erase(tag);
    }
    auto operation = pimpl_->manager.RemoveByTagAndGroupAsync(winrt::to_hstring(tag), L"nativeapi");
    WaitForWinRT(operation);
    operation.GetResults();
    pimpl_->error.clear();
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    NATIVEAPI_LOG_WARN("NotificationManager", "Remove failed: " << pimpl_->error);
  }
#else
  pimpl_->error = "Initialize notifications first";
#endif
  return false;
}
bool NotificationManager::RemoveAll() {
  pimpl_->CancelAllTimers();
  if (pimpl_->notifier) {
    try {
      for (const auto& entry : pimpl_->active) {
        pimpl_->notifier.Hide(entry.second.toast);
        EmitAsync<NotificationClosedEvent>(entry.first, NotificationCloseReason::Unknown);
      }
      pimpl_->active.clear();
      pimpl_->error.clear();
      return true;
    } catch (const winrt::hresult_error& e) {
      pimpl_->error = winrt::to_string(e.message());
      return false;
    }
  }
#ifdef NATIVEAPI_ENABLE_WINUI3
  if (!pimpl_->registered || pimpl_->thread != GetCurrentThreadId()) {
    pimpl_->error = "Initialize notifications on the calling UI thread first";
    return false;
  }
  try {
    {
      std::lock_guard<std::mutex> lock(pimpl_->state->mutex);
      pimpl_->state->payloads.clear();
    }
    auto operation = pimpl_->manager.RemoveAllAsync();
    WaitForWinRT(operation);
    operation.GetResults();
    pimpl_->error.clear();
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    NATIVEAPI_LOG_WARN("NotificationManager", "RemoveAll failed: " << pimpl_->error);
    return false;
  }
#else
  pimpl_->error = "Initialize notifications first";
  return false;
#endif
}
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
