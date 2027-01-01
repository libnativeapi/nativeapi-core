// Single-threaded WASI backend: plain WASI reports unsupported; browser reactors
// can attach a message-dialog host supporting HTML <dialog> or confirm/alert.
#include "message_dialog_wasi.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "../../message_dialog.h"
#include "../message_dialog_state.h"

namespace nativeapi {
namespace {

struct WasiMessageDialogState {
  wasi::MessageDialogHost host;
  uint64_t next_request_id = 0;
  std::map<uint64_t, std::function<void(MessageDialogResult)>> pending;
};

WasiMessageDialogState& State() {
  static WasiMessageDialogState state;
  return state;
}

void CompleteRequest(uint64_t request_id, MessageDialogResult result) {
  auto& pending = State().pending;
  auto it = pending.find(request_id);
  if (it == pending.end())
    return;
  auto finish = std::move(it->second);
  pending.erase(it);
  if (finish)
    finish(result);
}

void CloseAllPending() {
  std::vector<uint64_t> ids;
  ids.reserve(State().pending.size());
  for (const auto& entry : State().pending) {
    ids.push_back(entry.first);
  }
  for (uint64_t request_id : ids) {
    CompleteRequest(request_id, MessageDialogResult::Close);
  }
}

}  // namespace

namespace wasi {

MessageDialogHost& GetMessageDialogHost() {
  return State().host;
}

bool AttachMessageDialogHost(
    bool (*open)(uint64_t request_id,
                 const char* title,
                 size_t title_length,
                 const char* message,
                 size_t message_length,
                 const char* primary_label,
                 size_t primary_length,
                 const char* secondary_label,
                 size_t secondary_length,
                 const char* close_label,
                 size_t close_length,
                 int32_t default_button),
    void (*close)(uint64_t request_id)) {
  if (!open)
    return false;
  auto& state = State();
  if (state.host.open)
    return false;
  state.host.open = open;
  state.host.close = close;
  return true;
}

void DetachMessageDialogHost() {
  auto& state = State();
  state.host.open = nullptr;
  state.host.close = nullptr;
  CloseAllPending();
}

void CompleteMessageDialog(uint64_t request_id, MessageDialogResult result) {
  CompleteRequest(request_id, result);
}

}  // namespace wasi

class MessageDialog::Impl {
 public:
  MessageDialogState state_;
  std::string title;
  std::string message;
  uint64_t active_request_id = 0;

  ~Impl() {
    if (active_request_id != 0) {
      const uint64_t request_id = active_request_id;
      active_request_id = 0;
      state_.open = false;
      State().pending.erase(request_id);
      if (State().host.close)
        State().host.close(request_id);
    }
  }

  void RefreshExtended() {}

  bool StartOpen(std::function<void(bool)> callback) {
    auto& state = State();
    if (!state.host.open || state_.open ||
        (state_.primary.empty() && state_.secondary.empty() && state_.close.empty())) {
      if (callback)
        callback(false);
      return false;
    }

    const uint64_t request_id = ++state.next_request_id;
    state_.result = MessageDialogResult::None;
    state_.open = true;
    active_request_id = request_id;

    Impl* impl = this;
    auto completion = callback
                          ? std::make_shared<std::function<void(bool)>>(std::move(callback))
                          : nullptr;
    state.pending.emplace(request_id, [impl, completion](MessageDialogResult result) {
      impl->active_request_id = 0;
      impl->state_.open = false;
      impl->state_.result = result;
      if (completion && *completion) {
        auto cb = std::move(*completion);
        cb(true);
      }
    });

    const bool started = state.host.open(
        request_id, title.data(), title.size(), message.data(), message.size(),
        state_.primary.data(), state_.primary.size(), state_.secondary.data(),
        state_.secondary.size(), state_.close.data(), state_.close.size(),
        static_cast<int32_t>(state_.default_button));
    if (!started) {
      auto it = state.pending.find(request_id);
      if (it != state.pending.end()) {
        state.pending.erase(it);
        impl->active_request_id = 0;
        impl->state_.open = false;
        impl->state_.result = MessageDialogResult::None;
        if (completion && *completion) {
          auto cb = std::move(*completion);
          cb(false);
        }
      }
      return false;
    }
    return true;
  }
};

MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>()), modality_(DialogModality::None) {
  pimpl_->title = title;
  pimpl_->message = message;
}

MessageDialog::~MessageDialog() = default;

void MessageDialog::SetTitle(const std::string& title) {
  pimpl_->title = title;
}

std::string MessageDialog::GetTitle() const {
  return pimpl_->title;
}

void MessageDialog::SetMessage(const std::string& message) {
  pimpl_->message = message;
}

std::string MessageDialog::GetMessage() const {
  return pimpl_->message;
}

DialogModality MessageDialog::GetModality() const {
  return modality_;
}

void MessageDialog::SetModality(DialogModality modality) {
  modality_ = modality;
}

bool MessageDialog::Open() {
  return pimpl_->StartOpen({});
}

void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  pimpl_->StartOpen(std::move(callback));
}

bool MessageDialog::Close() {
  if (!pimpl_->state_.open || pimpl_->active_request_id == 0)
    return false;
  const uint64_t request_id = pimpl_->active_request_id;
  if (State().host.close)
    State().host.close(request_id);
  CompleteRequest(request_id, MessageDialogResult::Close);
  return true;
}

bool MessageDialog::IsExtendedSupported() {
  return State().host.open != nullptr;
}

#include "../message_dialog_extensions.inc"

}  // namespace nativeapi
