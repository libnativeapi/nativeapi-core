// Single-threaded WASI backend: plain WASI reports unsupported; browser reactors
// can attach a message-dialog host supporting HTML <dialog> or confirm/alert.
#include "message_dialog_wasi.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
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
  auto pending = std::move(State().pending);
  State().pending.clear();
  for (auto& entry : pending) {
    if (entry.second)
      entry.second(MessageDialogResult::Close);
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
  auto& state = State();
  if (!state.host.open || pimpl_->state_.open)
    return false;
  if (pimpl_->state_.primary.empty() && pimpl_->state_.secondary.empty() &&
      pimpl_->state_.close.empty())
    return false;

  const uint64_t request_id = ++state.next_request_id;
  pimpl_->state_.result = MessageDialogResult::None;
  pimpl_->state_.open = true;
  pimpl_->active_request_id = request_id;

  Impl* impl = pimpl_.get();
  state.pending.emplace(request_id, [impl](MessageDialogResult result) {
    impl->active_request_id = 0;
    impl->state_.open = false;
    impl->state_.result = result;
  });

  const bool started = state.host.open(
      request_id, pimpl_->title.data(), pimpl_->title.size(), pimpl_->message.data(),
      pimpl_->message.size(), pimpl_->state_.primary.data(), pimpl_->state_.primary.size(),
      pimpl_->state_.secondary.data(), pimpl_->state_.secondary.size(),
      pimpl_->state_.close.data(), pimpl_->state_.close.size(),
      static_cast<int32_t>(pimpl_->state_.default_button));
  if (!started) {
    state.pending.erase(request_id);
    pimpl_->active_request_id = 0;
    pimpl_->state_.open = false;
    pimpl_->state_.result = MessageDialogResult::None;
    return false;
  }
  return true;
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
