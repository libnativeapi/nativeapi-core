#include "../message_dialog_state.h"
// clang-format off
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
// clang-format on

// Undefine Windows API macros that conflict with our method names
#ifdef GetMessage
#undef GetMessage
#endif

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../../dialog.h"
#include "../../foundation/log.h"
#include "../../message_dialog.h"
#include "../shared/file_io_common.h"
#include "string_utils_windows.h"

namespace nativeapi {

namespace {

constexpr int kButtonPrimary = 1001;
constexpr int kButtonSecondary = 1002;
constexpr int kButtonClose = 1003;

using TaskDialogIndirectFn =
    HRESULT(WINAPI*)(const TASKDIALOGCONFIG*, int*, int*, BOOL*);

// Activates a ComCtl32 v6 context via shell32's built-in manifest (resource 124)
// so TaskDialogIndirect works even in manifest-less host executables.
class ComCtlV6Scope {
 public:
  ComCtlV6Scope() {
    HMODULE shell32 = LoadLibraryW(L"shell32.dll");
    if (!shell32) {
      return;
    }
    ACTCTXW actctx = {};
    actctx.cbSize = sizeof(actctx);
    actctx.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    actctx.hModule = shell32;
    actctx.lpResourceName = MAKEINTRESOURCEW(124);
    ctx_ = CreateActCtxW(&actctx);
    FreeLibrary(shell32);
    if (ctx_ != INVALID_HANDLE_VALUE) {
      active_ = ActivateActCtx(ctx_, &cookie_) != FALSE;
    }
  }

  ~ComCtlV6Scope() {
    if (active_) {
      DeactivateActCtx(0, cookie_);
    }
    if (ctx_ != INVALID_HANDLE_VALUE) {
      ReleaseActCtx(ctx_);
    }
  }

  ComCtlV6Scope(const ComCtlV6Scope&) = delete;
  ComCtlV6Scope& operator=(const ComCtlV6Scope&) = delete;

 private:
  HANDLE ctx_ = INVALID_HANDLE_VALUE;
  ULONG_PTR cookie_ = 0;
  bool active_ = false;
};

}  // namespace

// Private implementation class for MessageDialog using Win32 TaskDialogIndirect
// (with MessageBoxW fallback if ComCtl32 v6 cannot be loaded).
class MessageDialog::Impl {
 public:
  MessageDialogState state_;

  Impl(const std::string& title, const std::string& message)
      : title_(title), message_(message), alive_(std::make_shared<std::atomic<bool>>(true)) {}

  ~Impl() {
    alive_->store(false, std::memory_order_release);
    if (state_.open) {
      Close();
    }
  }

  void SetTitle(const std::string& title) { title_ = title; }

  std::string GetTitle() const { return title_; }

  void SetMessage(const std::string& message) { message_ = message; }

  std::string GetMessage() const { return message_; }

  static void ApplyProgress(HWND hwnd, double progress, bool async) {
    auto emit = [hwnd, async](UINT msg, WPARAM wp, LPARAM lp) {
      if (async) {
        PostMessageW(hwnd, msg, wp, lp);
      } else {
        SendMessageW(hwnd, msg, wp, lp);
      }
    };
    if (progress == -1) {
      emit(TDM_SET_MARQUEE_PROGRESS_BAR, TRUE, 0);
      emit(TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 0);
    } else if (progress >= 0) {
      if (async) emit(TDM_SET_MARQUEE_PROGRESS_BAR, FALSE, 0);
      emit(TDM_SET_PROGRESS_BAR_RANGE, 0, MAKELPARAM(0, 1000));
      emit(TDM_SET_PROGRESS_BAR_POS,
           static_cast<WPARAM>(std::clamp(progress, 0.0, 1.0) * 1000.0), 0);
    }
  }

  void RefreshExtended() {
    if (HWND hwnd = dialog_hwnd_.load()) {
      ApplyProgress(hwnd, state_.progress, /*async=*/true);
    }
  }

  bool Open(DialogModality modality) {
    if (state_.open) {
      return false;
    }

    HWND parent = nullptr;
    if (state_.parent) {
      parent = static_cast<HWND>(state_.parent->GetNativeObject());
      if (!parent || !IsWindow(parent)) {
        return false;
      }
    }

    state_.result = MessageDialogResult::None;
    state_.open = true;

    const std::wstring wtitle = StringToWString(title_);
    const std::wstring wmessage = StringToWString(message_);

    // Try already-loaded comctl32 first; if v5 is loaded, activate v6 context.
    HMODULE comctl = GetModuleHandleW(L"comctl32.dll");
    TaskDialogIndirectFn task_dialog_indirect =
        comctl ? reinterpret_cast<TaskDialogIndirectFn>(
                     GetProcAddress(comctl, "TaskDialogIndirect"))
               : nullptr;

    std::unique_ptr<ComCtlV6Scope> v6_scope;
    HMODULE loaded_comctl = nullptr;
    if (!task_dialog_indirect) {
      v6_scope = std::make_unique<ComCtlV6Scope>();
      loaded_comctl = LoadLibraryW(L"comctl32.dll");
      if (loaded_comctl) {
        task_dialog_indirect = reinterpret_cast<TaskDialogIndirectFn>(
            GetProcAddress(loaded_comctl, "TaskDialogIndirect"));
      }
    }

    bool opened = false;
    if (task_dialog_indirect) {
      opened = OpenWithTaskDialog(task_dialog_indirect, parent, wtitle, wmessage);
    } else {
      opened = OpenWithMessageBox(parent, modality, wtitle, wmessage);
    }

    if (loaded_comctl) {
      FreeLibrary(loaded_comctl);
    }
    dialog_hwnd_.store(nullptr);
    state_.open = false;
    return opened;
  }

  void OpenAsync(DialogModality modality, std::function<void(bool)> callback) {
    auto alive = alive_;
    auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));
    if (!state_.parent) {
      // Parentless TaskDialogIndirect can run on its own worker thread with its
      // own modal pump without blocking the UI thread.
      std::thread([this, alive, modality, cb_shared]() {
        bool ok = false;
        if (alive->load(std::memory_order_acquire)) {
          ok = Open(modality);
        }
        file_io::DeliverOnMainOrInline([cb_shared, ok]() {
          if (*cb_shared) (*cb_shared)(ok);
        });
      }).detach();
      return;
    }
    file_io::DeliverOnMainOrInline([this, alive, modality, cb_shared]() {
      const bool ok = alive->load(std::memory_order_acquire) ? Open(modality) : false;
      if (*cb_shared) (*cb_shared)(ok);
    });
  }

  bool Close() {
    HWND hwnd = dialog_hwnd_.load();
    if (!state_.open || !hwnd) {
      return false;
    }
    return PostMessageW(hwnd, TDM_CLICK_BUTTON, IDCANCEL, 0) != FALSE;
  }

 private:
  static HRESULT CALLBACK TaskDialogCallback(HWND hwnd, UINT msg, WPARAM /*wp*/,
                                             LPARAM /*lp*/, LONG_PTR ref_data) {
    auto* self = reinterpret_cast<Impl*>(ref_data);
    if (!self) {
      return S_OK;
    }
    if (msg == TDN_CREATED) {
      self->dialog_hwnd_.store(hwnd);
      ApplyProgress(hwnd, self->state_.progress, /*async=*/false);
    } else if (msg == TDN_DESTROYED) {
      self->dialog_hwnd_.store(nullptr);
    }
    return S_OK;
  }

  bool OpenWithTaskDialog(TaskDialogIndirectFn fn, HWND parent,
                          const std::wstring& wtitle,
                          const std::wstring& wmessage) {
    std::vector<std::wstring> labels;
    labels.reserve(3);
    std::vector<int> ids;
    ids.reserve(3);

    auto add_button = [&](const std::string& text, int id) {
      if (text.empty()) {
        return;
      }
      labels.push_back(StringToWString(text));
      ids.push_back(id);
    };
    add_button(state_.primary, kButtonPrimary);
    add_button(state_.secondary, kButtonSecondary);
    add_button(state_.close, kButtonClose);
    if (labels.empty()) {
      labels.push_back(L"OK");
      ids.push_back(kButtonClose);
    }

    std::vector<TASKDIALOG_BUTTON> buttons;
    buttons.reserve(labels.size());
    for (size_t i = 0; i < labels.size(); ++i) {
      TASKDIALOG_BUTTON btn = {};
      btn.nButtonID = ids[i];
      btn.pszButtonText = labels[i].c_str();
      buttons.push_back(btn);
    }

    TASKDIALOGCONFIG config = {};
    config.cbSize = sizeof(config);
    config.hwndParent = parent;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
    if (parent) {
      config.dwFlags |= TDF_POSITION_RELATIVE_TO_WINDOW;
    }
    config.pszWindowTitle = wtitle.c_str();
    config.pszContent = wmessage.c_str();
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pButtons = buttons.data();
    config.cButtons = static_cast<UINT>(buttons.size());

    int default_id = 0;
    if (state_.default_button == MessageDialogResult::Primary && !state_.primary.empty()) {
      default_id = kButtonPrimary;
    } else if (state_.default_button == MessageDialogResult::Secondary &&
               !state_.secondary.empty()) {
      default_id = kButtonSecondary;
    } else if (state_.default_button == MessageDialogResult::Close && !state_.close.empty()) {
      default_id = kButtonClose;
    }
    config.nDefaultButton = default_id;

    std::wstring wcheckbox;
    if (!state_.checkbox.empty()) {
      wcheckbox = StringToWString(state_.checkbox);
      config.pszVerificationText = wcheckbox.c_str();
      if (state_.checked) {
        config.dwFlags |= TDF_VERIFICATION_FLAG_CHECKED;
      }
    }

    if (state_.progress == -1) {
      config.dwFlags |= TDF_SHOW_MARQUEE_PROGRESS_BAR;
    } else if (state_.progress >= 0) {
      config.dwFlags |= TDF_SHOW_PROGRESS_BAR;
    }

    config.pfCallback = TaskDialogCallback;
    config.lpCallbackData = reinterpret_cast<LONG_PTR>(this);

    int pressed_button = 0;
    BOOL verification_checked = FALSE;
    HRESULT hr = fn(&config, &pressed_button, nullptr,
                    state_.checkbox.empty() ? nullptr : &verification_checked);
    if (FAILED(hr)) {
      NATIVEAPI_LOG_ERROR("MessageDialog",
                          "TaskDialogIndirect failed, hr=0x"
                              << std::hex << static_cast<unsigned long>(hr) << std::dec);
      return false;
    }

    if (!state_.checkbox.empty()) {
      state_.checked = (verification_checked != FALSE);
    }
    switch (pressed_button) {
      case kButtonPrimary:
        state_.result = MessageDialogResult::Primary;
        break;
      case kButtonSecondary:
        state_.result = MessageDialogResult::Secondary;
        break;
      default:
        state_.result = MessageDialogResult::Close;
        break;
    }
    return true;
  }

  bool OpenWithMessageBox(HWND parent, DialogModality modality,
                          const std::wstring& wtitle,
                          const std::wstring& wmessage) {
    UINT uType = MB_OK | MB_ICONINFORMATION;
    if (modality == DialogModality::Application) {
      uType |= MB_APPLMODAL;
    } else if (modality == DialogModality::Window) {
      uType |= MB_SYSTEMMODAL;
    }
    int result = MessageBoxW(parent, wmessage.c_str(), wtitle.c_str(), uType);
    if (result != 0) {
      state_.result = MessageDialogResult::Close;
      return true;
    }
    NATIVEAPI_LOG_ERROR("MessageDialog", "MessageBoxW failed, error=" << GetLastError());
    return false;
  }

  std::string title_;
  std::string message_;
  std::atomic<HWND> dialog_hwnd_{nullptr};
  std::shared_ptr<std::atomic<bool>> alive_;
};

// MessageDialog implementation
MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>(title, message)) {
  // Set default modality to None (non-modal)
  SetModality(DialogModality::None);
}

MessageDialog::~MessageDialog() = default;

void MessageDialog::SetTitle(const std::string& title) {
  pimpl_->SetTitle(title);
}

std::string MessageDialog::GetTitle() const {
  return pimpl_->GetTitle();
}

void MessageDialog::SetMessage(const std::string& message) {
  pimpl_->SetMessage(message);
}

std::string MessageDialog::GetMessage() const {
  return pimpl_->GetMessage();
}

DialogModality MessageDialog::GetModality() const {
  return modality_;
}

void MessageDialog::SetModality(DialogModality modality) {
  modality_ = modality;
}

bool MessageDialog::Open() {
  DialogModality modality = GetModality();
  return pimpl_->Open(modality);
}

void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  pimpl_->OpenAsync(GetModality(), std::move(callback));
}

bool MessageDialog::Close() {
  return pimpl_->Close();
}

bool MessageDialog::IsExtendedSupported() { return true; }
#include "../message_dialog_extensions.inc"

}  // namespace nativeapi
