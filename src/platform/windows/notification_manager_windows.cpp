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
}  // namespace
class NotificationManager::Impl {
 public:
  struct Entry {
    uint64_t generation;
    Toast::ToastNotification toast;
  };
  DWORD apartment = 0;
  uint64_t generation = 0;
  std::unordered_map<std::string, Entry> active;
  Toast::ToastNotifier notifier{nullptr};
  std::string app;
  std::string error;
#ifdef NATIVEAPI_ENABLE_WINUI3
  struct CallbackState {
    std::mutex mutex;
    NotificationManager* owner = nullptr;
  };
  std::shared_ptr<CallbackState> state = std::make_shared<CallbackState>();
  winrt::Microsoft::Windows::AppNotifications::AppNotificationManager manager{nullptr};
  winrt::event_token token{};
  bool registered = false;
  DWORD thread = 0;
#endif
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
  try {
    auto toast = MakeToast(tag, title, subtitle, message, is_silent, actions);
    // Windows calls handlers on arbitrary threads. Check the generation back
    // on the UI thread so a late dismissal cannot close a replacement toast.
    auto generation = ++pimpl_->generation;
    auto finish = CreateGuardedCallback(std::function<void(std::unique_ptr<NotificationEvent>)>(
        [this, tag, generation](auto event) {
          auto it = pimpl_->active.find(tag);
          if (it == pimpl_->active.end() || it->second.generation != generation)
            return;
          auto* closed = dynamic_cast<NotificationClosedEvent*>(event.get());
          // A timed-out banner can still be activated from the action center.
          if (!closed || closed->GetReason() != NotificationCloseReason::TimedOut)
            pimpl_->active.erase(it);
          EmitAsync(std::move(event));
        }));
    toast.Activated([finish, tag](auto&&, const winrt::Windows::Foundation::IInspectable& args) {
      auto activation = args.try_as<Toast::ToastActivatedEventArgs>();
      auto value = activation ? activation.Arguments() : winrt::hstring{};
      int index = value.empty() ? -1 : _wtoi(value.c_str());
      RunOnMainThread([finish, tag, index] {
        finish(
            std::make_unique<NotificationActivatedEvent>(detail::NotificationArgument(tag, index)));
      });
    });
    toast.Dismissed([finish, tag](auto&&, const Toast::ToastDismissedEventArgs& args) {
      auto reason = args.Reason();
      RunOnMainThread([finish, tag, reason] {
        finish(std::make_unique<NotificationClosedEvent>(
            tag, reason == Toast::ToastDismissalReason::TimedOut ? NotificationCloseReason::TimedOut
                 : reason == Toast::ToastDismissalReason::UserCanceled
                     ? NotificationCloseReason::UserCanceled
                     : NotificationCloseReason::Unknown));
      });
    });
    toast.Failed([finish, tag](auto&&, const Toast::ToastFailedEventArgs& args) {
      auto error = winrt::to_string(winrt::hresult_error(args.ErrorCode()).message());
      RunOnMainThread(
          [finish, tag, error] { finish(std::make_unique<NotificationFailedEvent>(tag, error)); });
    });
    pimpl_->notifier.Show(toast);
    pimpl_->active.insert_or_assign(tag, Impl::Entry{generation, toast});
    pimpl_->error.clear();
    EmitAsync<NotificationShownEvent>(tag);
    return true;
  } catch (const winrt::hresult_error& e) {
    pimpl_->error = winrt::to_string(e.message());
    return false;
  }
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
          if (state->owner)
            state->owner->EmitAsync<NotificationActivatedEvent>(winrt::to_string(args.Argument()));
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
std::string NotificationManager::GetLastError() const {
  return pimpl_->error;
}
}  // namespace nativeapi
