#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <vector>
#include "../../foundation/dispatcher.h"
#include "../../foundation/log.h"
#include "../../message_dialog.h"
#include "../../window_manager.h"
#include "../message_dialog_state.h"
#include "ohos_arkui.h"
#include "ohos_napi.h"
#include "ohos_runtime.h"

namespace nativeapi {
namespace {
bool TextValid(const std::string& value) {
  return value.find('\0') == value.npos;
}
struct Waiter {
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false, success = false;
  void Finish(bool ok) {
    {
      std::lock_guard<std::mutex> lock(mutex);
      done = true;
      success = ok;
    }
    changed.notify_all();
  }
};
struct DialogModel;
// SDK callbacks receive an opaque integer token, never a dereferenceable C++
// pointer. Late callbacks after disposal cannot access a destroyed model.
std::map<uintptr_t, std::weak_ptr<DialogModel>> callbacks;
uintptr_t next_token = 0;
napi_env cleanup_environment = nullptr;
void CleanupDialogs(void*);
struct BlockedWindow {
  std::shared_ptr<Window> window;
  bool focusable, ignore_mouse;
  size_t leases = 1;
};
std::map<WindowId, BlockedWindow> blocked_windows;
struct DialogModel : std::enable_shared_from_this<DialogModel> {
  MessageDialogState state;
  std::string title, message;
  ArkUI_NativeDialogHandle controller = nullptr;
  std::vector<ArkUI_NodeHandle> nodes;
  ArkUI_NodeHandle root = nullptr, title_node = nullptr, body = nullptr, input = nullptr,
                   check_row = nullptr, checkbox = nullptr, check_label = nullptr,
                   progress = nullptr, loading = nullptr;
  std::shared_ptr<DialogModel> keep_alive;
  std::shared_ptr<Waiter> waiter;
  std::function<void(bool)> async_callback;
  std::shared_ptr<Window> parent;
  std::vector<WindowId> blocked;
  size_t parent_listener = 0, created_listener = 0;
  uintptr_t token = 0;
  bool closing = false, shutting_down = false, prompt_active = false;

  static std::shared_ptr<DialogModel> Find(void* data) {
    const auto found = callbacks.find(reinterpret_cast<uintptr_t>(data));
    return found == callbacks.end() ? nullptr : found->second.lock();
  }
  void* Token() const { return reinterpret_cast<void*>(token); }
  ArkUI_NodeHandle Node(ArkUI_NodeType type, ArkUI_NodeHandle owner = nullptr) {
    auto node = ohos::NodeApi()->createNode(type);
    if (!node)
      return nullptr;
    nodes.push_back(node);
    if (owner && ohos::NodeApi()->addChild(owner, node) != 0)
      return nullptr;
    return node;
  }
  static void Event(ArkUI_NodeEvent* event) {
    auto self = Find(OH_ArkUI_NodeEvent_GetUserData(event));
    if (!self || !self->state.open || self->closing)
      return;
    const auto target = OH_ArkUI_NodeEvent_GetTargetId(event);
    if (target >= 1 && target <= 3) {
      self->Close(static_cast<MessageDialogResult>(target));
    } else if (target == 4) {
      self->state.input = ohos::NodeTextValue(self->input, NODE_TEXT_INPUT_TEXT);
    } else if (target == 5) {
      auto* value = ohos::NodeApi()->getAttribute(self->checkbox, NODE_CHECKBOX_SELECT);
      if (value && value->value && value->size)
        self->state.checked = value->value[0].i32 != 0;
    }
  }
  bool Listen(ArkUI_NodeHandle node, ArkUI_NodeEventType type, int target) {
    return node && ohos::NodeApi()->addNodeEventReceiver(node, Event) == 0 &&
           ohos::NodeApi()->registerNodeEvent(node, type, target, Token()) == 0;
  }
  bool Block(const std::shared_ptr<Window>& window) {
    if (!window || !window->GetNativeObject() || window->GetId() == parent->GetId())
      return true;
    const auto id = window->GetId();
    if (std::find(blocked.begin(), blocked.end(), id) != blocked.end())
      return true;
    auto found = blocked_windows.find(id);
    if (found != blocked_windows.end()) {
      ++found->second.leases;
      blocked.push_back(id);
      return true;
    }
    BlockedWindow saved{window, window->IsFocusable(), window->IsIgnoreMouseEvents()};
    window->SetFocusable(false);
    if (window->IsFocusable() || !window->SetIgnoreMouseEvents(true, false)) {
      window->SetFocusable(saved.focusable);
      return false;
    }
    blocked_windows.emplace(id, std::move(saved));
    blocked.push_back(id);
    return true;
  }
  void Unblock() {
    if (created_listener)
      WindowManager::GetInstance().RemoveListener(created_listener);
    created_listener = 0;
    for (auto id : blocked) {
      auto found = blocked_windows.find(id);
      if (found == blocked_windows.end() || --found->second.leases)
        continue;
      auto saved = std::move(found->second);
      blocked_windows.erase(found);
      if (saved.window->GetNativeObject()) {
        saved.window->SetFocusable(saved.focusable);
        saved.window->SetIgnoreMouseEvents(saved.ignore_mouse, false);
      }
    }
    blocked.clear();
  }
  void Release() {
    callbacks.erase(token);
    token = 0;
    shutting_down = true;
    if (parent && parent_listener)
      parent->RemoveListener(parent_listener);
    parent_listener = 0;
    Unblock();
    if (controller) {
      auto* api = ohos::DialogApi();
      if (state.open)
        api->nativeDialogAPI1.close(controller);
      api->nativeDialogAPI1.removeContent(controller);
      api->nativeDialogAPI1.dispose(controller);
      controller = nullptr;
    }
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
      ohos::NodeApi()->removeNodeEventReceiver(*it, Event);
      ohos::NodeApi()->disposeNode(*it);
    }
    nodes.clear();
    root = title_node = body = input = check_row = checkbox = check_label = progress = loading =
        nullptr;
    prompt_active = false;
    state.open = false;
    parent.reset();
    keep_alive.reset();
  }
  void Abort() {
    auto held = shared_from_this();
    auto cb = std::move(async_callback);
    async_callback = {};
    if (waiter)
      waiter->Finish(false);
    if (state.open)
      state.result = MessageDialogResult::Close;
    Release();
    if (cb)
      cb(false);
  }
  bool RefreshInput() {
    return !input || (ohos::NodeText(input, NODE_TEXT_INPUT_TEXT, state.input) &&
                      ohos::NodeInt(input, NODE_VISIBILITY, state.input_enabled ? 0 : 2));
  }
  bool RefreshCheckbox() {
    return !check_row ||
           (ohos::NodeText(check_label, NODE_TEXT_CONTENT, state.checkbox) &&
            ohos::NodeInt(checkbox, NODE_CHECKBOX_SELECT, state.checked) &&
            ohos::NodeInt(check_row, NODE_VISIBILITY, state.checkbox.empty() ? 2 : 0));
  }
  bool RefreshProgress() {
    if (!progress)
      return true;
    bool ok = ohos::NodeInt(progress, NODE_VISIBILITY, state.progress >= 0 ? 0 : 2);
    ok &= ohos::NodeInt(loading, NODE_VISIBILITY, state.progress == -1 ? 0 : 2);
    if (state.progress >= 0)
      ok &= ohos::NodeFloat(progress, NODE_PROGRESS_VALUE, state.progress * 100);
    return ok;
  }
  bool Refresh() {
    return !root || (ohos::NodeText(title_node, NODE_TEXT_CONTENT, title) &&
                     ohos::NodeText(body, NODE_TEXT_CONTENT, message) && RefreshInput() &&
                     RefreshCheckbox() && RefreshProgress());
  }
  bool Close(MessageDialogResult result) {
    if (!state.open || closing || !controller)
      return false;
    state.result = result;
    closing = true;
    const int32_t status = ohos::DialogApi()->nativeDialogAPI1.close(controller);
    if (status == 0)
      return true;
    NATIVEAPI_LOG_WARN("MessageDialog", "ArkUI native dialog close failed, status=" << status);
    closing = false;
    state.result = MessageDialogResult::None;
    return false;
  }
  bool OpenPromptAction(DialogModality mode, const std::shared_ptr<Waiter>& completion) {
    if (state.open || controller || prompt_active)
      return false;
    bool opened = false;
    ohos::WithEnvironment([&](napi_env env) {
      napi_value module = nullptr, options = nullptr, buttons = nullptr, promise = nullptr;
      if (!ohos::js::Module(env, "@ohos.promptAction", module) ||
          napi_create_object(env, &options) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }

      const std::pair<MessageDialogResult, std::string> labels[] = {
          {MessageDialogResult::Primary, state.primary},
          {MessageDialogResult::Secondary, state.secondary},
          {MessageDialogResult::Close, state.close}};
      std::vector<std::pair<MessageDialogResult, std::string>> active_buttons;
      for (const auto& entry : labels) {
        if (!entry.second.empty())
          active_buttons.push_back(entry);
      }
      if (active_buttons.empty())
        return;

      if (napi_create_array_with_length(env, active_buttons.size(), &buttons) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }
      std::vector<MessageDialogResult> button_results;
      button_results.reserve(active_buttons.size());
      for (size_t i = 0; i < active_buttons.size(); ++i) {
        napi_value item = nullptr;
        const char* color =
            (active_buttons[i].first == state.default_button) ? "#0A59F7" : "#182431";
        napi_value text_val = ohos::js::CreateString(env, active_buttons[i].second);
        napi_value color_val = ohos::js::CreateString(env, color);
        if (napi_create_object(env, &item) != napi_ok || !text_val || !color_val ||
            napi_set_named_property(env, item, "text", text_val) != napi_ok ||
            napi_set_named_property(env, item, "color", color_val) != napi_ok ||
            napi_set_element(env, buttons, static_cast<uint32_t>(i), item) != napi_ok) {
          ohos::js::ClearException(env);
          return;
        }
        button_results.push_back(active_buttons[i].first);
      }

      napi_value title_val = ohos::js::CreateString(env, title);
      napi_value message_val = ohos::js::CreateString(env, message);
      napi_value is_modal_val = nullptr;
      if (!title_val || !message_val ||
          napi_get_boolean(env, mode != DialogModality::None, &is_modal_val) != napi_ok ||
          napi_set_named_property(env, options, "title", title_val) != napi_ok ||
          napi_set_named_property(env, options, "message", message_val) != napi_ok ||
          napi_set_named_property(env, options, "buttons", buttons) != napi_ok ||
          napi_set_named_property(env, options, "isModal", is_modal_val) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }

      if (!ohos::js::Call(env, module, "showDialog", {options}, promise) ||
          !ohos::js::IsPromise(env, promise)) {
        ohos::js::ClearException(env);
        return;
      }

      waiter = completion;
      keep_alive = shared_from_this();
      closing = shutting_down = false;
      state.result = MessageDialogResult::None;
      state.open = true;
      prompt_active = true;

      auto self = shared_from_this();
      const bool attached = ohos::AttachPromiseCallbacks(
          env, promise,
          [self, button_results](napi_env callback_env, napi_value value) {
            int32_t index = -1;
            MessageDialogResult mapped = MessageDialogResult::Close;
            if (ohos::js::Int32Property(callback_env, value, "index", index) && index >= 0 &&
                static_cast<size_t>(index) < button_results.size()) {
              mapped = button_results[static_cast<size_t>(index)];
            }
            self->prompt_active = false;
            self->state.open = false;
            self->state.result = mapped;
            auto done_waiter = std::move(self->waiter);
            self->keep_alive.reset();
            if (done_waiter)
              done_waiter->Finish(true);
          },
          [self](napi_env, napi_value) {
            self->prompt_active = false;
            self->state.open = false;
            self->state.result = MessageDialogResult::Close;
            auto done_waiter = std::move(self->waiter);
            self->keep_alive.reset();
            if (done_waiter)
              done_waiter->Finish(true);
          },
          [self]() {
            self->prompt_active = false;
            self->state.open = false;
            self->state.result = MessageDialogResult::Close;
            auto done_waiter = std::move(self->waiter);
            self->keep_alive.reset();
            if (done_waiter)
              done_waiter->Finish(false);
          });
      if (!attached) {
        prompt_active = false;
        state.open = false;
        waiter.reset();
        keep_alive.reset();
        return;
      }
      opened = true;
    });
    return opened;
  }
  bool Open(DialogModality mode,
            const std::shared_ptr<Waiter>& completion,
            std::function<void(bool)> on_async_complete = {}) {
    if (state.open || controller || !ohos::NodeApi() || !ohos::DialogApi())
      return false;
    parent = state.parent ? state.parent : WindowManager::GetInstance().GetCurrent();
    if (!parent || !parent->GetNativeObject() || !parent->IsVisible() ||
        blocked_windows.count(parent->GetId())) {
      if (!state.parent && !parent) {
        if (on_async_complete)
          return OpenPromptActionFallback(std::move(on_async_complete));
        return OpenPromptAction(mode, completion);
      }
      return false;
    }
    if (!ohos::NodeApi() || !ohos::DialogApi()) {
      if (on_async_complete)
        return OpenPromptActionFallback(std::move(on_async_complete));
      return OpenPromptAction(mode, completion);
    }
    bool cleanup_ready = false;
    ohos::WithEnvironment([&](napi_env env) {
      if (!cleanup_environment &&
          napi_add_env_cleanup_hook(env, CleanupDialogs, nullptr) == napi_ok)
        cleanup_environment = env;
      cleanup_ready = cleanup_environment == env;
    });
    if (!cleanup_ready)
      return false;
    waiter = completion;
    async_callback = std::move(on_async_complete);
    token = ++next_token;
    callbacks.emplace(token, weak_from_this());
    keep_alive = shared_from_this();
    closing = shutting_down = false;
    state.result = MessageDialogResult::None;
    auto* api = ohos::DialogApi();
    controller = api->nativeDialogAPI1.create();
    root = Node(ARKUI_NODE_COLUMN);
    title_node = Node(ARKUI_NODE_TEXT, root);
    body = Node(ARKUI_NODE_TEXT, root);
    input = Node(ARKUI_NODE_TEXT_INPUT, root);
    check_row = Node(ARKUI_NODE_ROW, root);
    checkbox = Node(ARKUI_NODE_CHECKBOX, check_row);
    check_label = Node(ARKUI_NODE_TEXT, check_row);
    progress = Node(ARKUI_NODE_PROGRESS, root);
    loading = Node(ARKUI_NODE_LOADING_PROGRESS, root);
    auto buttons = Node(ARKUI_NODE_COLUMN, root);
    bool ok = controller && root && title_node && body && input && check_row && checkbox &&
              check_label && progress && loading && buttons;
    if (ok) {
      ok &= ohos::NodeFloat(root, NODE_WIDTH, 320);
      ok &= ohos::NodeFloat(root, NODE_PADDING, 20);
      ohos::NodeFloat(title_node, NODE_FONT_SIZE, 22);
      ohos::NodeFloat(body, NODE_FONT_SIZE, 16);
      ohos::NodeFloat(input, NODE_WIDTH, 280);
      ohos::NodeFloat(input, NODE_HEIGHT, 44);
      ohos::NodeFloat(progress, NODE_WIDTH, 280);
      ohos::NodeFloat(loading, NODE_WIDTH, 32);
      ohos::NodeFloat(loading, NODE_HEIGHT, 32);
      ohos::NodeFloat(progress, NODE_PROGRESS_TOTAL, 100);
      ohos::NodeFloat(buttons, NODE_WIDTH, 280);
      ok &= Listen(input, NODE_TEXT_INPUT_ON_CHANGE, 4);
      ok &= Listen(checkbox, NODE_CHECKBOX_EVENT_ON_CHANGE, 5);
      const std::pair<MessageDialogResult, std::string> labels[] = {
          {MessageDialogResult::Primary, state.primary},
          {MessageDialogResult::Secondary, state.secondary},
          {MessageDialogResult::Close, state.close}};
      for (const auto& entry : labels) {
        if (entry.second.empty())
          continue;
        auto button = Node(ARKUI_NODE_BUTTON, buttons);
        ok &= ohos::NodeText(button, NODE_BUTTON_LABEL, entry.second);
        ohos::NodeFloat(button, NODE_MARGIN, 4);
        ohos::NodeFloat(button, NODE_WIDTH, 272);
        ohos::NodeInt(button, NODE_DEFAULT_FOCUS, state.default_button == entry.first);
        ok &= Listen(button, NODE_ON_CLICK, static_cast<int>(entry.first));
      }
      ok &= Refresh();
      ok &= api->nativeDialogAPI1.setContent(controller, root) == 0;
      ok &= api->nativeDialogAPI1.setModalMode(controller, mode != DialogModality::None) == 0;
      ok &= api->nativeDialogAPI1.setAutoCancel(controller, false) == 0;
      api->nativeDialogAPI1.setBackgroundColor(controller, 0xfff6f6f6);
      ok &= api->nativeDialogAPI1.registerOnWillDismissWithUserData(
                controller, Token(), [](ArkUI_DialogDismissEvent* event) {
                  if (auto self = Find(OH_ArkUI_DialogDismissEvent_GetUserData(event))) {
                    self->state.result = MessageDialogResult::Close;
                    self->closing = true;
                  }
                  OH_ArkUI_DialogDismissEvent_SetShouldBlockDismiss(event, false);
                }) == 0;

      ok &= api->registerOnDidDisappear(controller, Token(), [](void* token) {
        auto self = Find(token);
        if (!self || self->shutting_down)
          return;
        self->state.open = false;
        if (self->state.result == MessageDialogResult::None)
          self->state.result = MessageDialogResult::Close;
        self->Unblock();
        auto cb = std::move(self->async_callback);
        self->async_callback = {};
        if (self->waiter)
          self->waiter->Finish(true);
        if (cb)
          cb(true);
        if (!ohos::Post([self] { self->Release(); }))
          self->Release();
      }) == 0;
    }
    if (!ok) {
      NATIVEAPI_LOG_ERROR("MessageDialog", "Failed to build or configure ArkUI native dialog");
      async_callback = {};
      Release();
      return false;
    }
    state.open = true;
    const int32_t show_status = api->nativeDialogAPI1.show(controller, false);
    if (show_status != 0) {
      NATIVEAPI_LOG_ERROR("MessageDialog",
                          "ArkUI native dialog show failed, status=" << show_status);
      async_callback = {};
      Release();
      return false;
    }
    parent_listener =
        parent->AddListener<WindowClosedEvent>([weak = weak_from_this()](const auto&) {
          if (auto self = weak.lock())
            self->Abort();
        });
    if (mode == DialogModality::Application) {
      for (auto& window : WindowManager::GetInstance().GetAll()) {
        if (!Block(window)) {
          Abort();
          return false;
        }
      }
      created_listener = WindowManager::GetInstance().AddListener<WindowCreatedEvent>(
          [weak = weak_from_this()](const auto& event) {
            if (auto self = weak.lock()) {
              if (!self->Block(WindowManager::GetInstance().Get(event.GetWindowId())))
                self->Abort();
            }
          });
    }
    return true;
  }
  bool OpenPromptActionFallback(std::function<void(bool)> on_async_complete) {
    if (state.open)
      return false;
    bool started = false;
    auto self = shared_from_this();
    auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(on_async_complete));

    ohos::WithEnvironment([&](napi_env env) {
      napi_value prompt_mod = nullptr;
      if (!ohos::js::Module(env, "@ohos.promptAction", prompt_mod))
        return;

      napi_value options = nullptr;
      if (napi_create_object(env, &options) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }
      if (!title.empty()) {
        napi_set_named_property(env, options, "title", ohos::js::CreateString(env, title));
      }
      if (!message.empty()) {
        napi_set_named_property(env, options, "message", ohos::js::CreateString(env, message));
      }

      std::vector<std::pair<std::string, MessageDialogResult>> btn_entries;
      if (!state.primary.empty())
        btn_entries.emplace_back(state.primary, MessageDialogResult::Primary);
      if (!state.secondary.empty())
        btn_entries.emplace_back(state.secondary, MessageDialogResult::Secondary);
      if (!state.close.empty())
        btn_entries.emplace_back(state.close, MessageDialogResult::Close);
      if (btn_entries.empty())
        btn_entries.emplace_back("OK", MessageDialogResult::Close);

      napi_value btn_array = nullptr;
      if (napi_create_array_with_length(env, btn_entries.size(), &btn_array) != napi_ok) {
        ohos::js::ClearException(env);
        return;
      }
      for (size_t i = 0; i < btn_entries.size(); ++i) {
        napi_value btn_obj = nullptr;
        if (napi_create_object(env, &btn_obj) != napi_ok) {
          ohos::js::ClearException(env);
          return;
        }
        napi_set_named_property(env, btn_obj, "text",
                                ohos::js::CreateString(env, btn_entries[i].first));
        napi_set_named_property(env, btn_obj, "color",
                                ohos::js::CreateString(env, "#007DFF"));
        napi_set_element(env, btn_array, static_cast<uint32_t>(i), btn_obj);
      }
      napi_set_named_property(env, options, "buttons", btn_array);

      napi_value promise = nullptr;
      if (!ohos::js::Call(env, prompt_mod, "showDialog", {options}, promise) ||
          !ohos::js::IsPromise(env, promise)) {
        return;
      }

      state.result = MessageDialogResult::None;
      state.open = true;
      auto mapped = std::make_shared<std::vector<MessageDialogResult>>();
      for (const auto& entry : btn_entries)
        mapped->push_back(entry.second);

      started = ohos::AttachPromiseCallbacks(
          env, promise,
          [self, mapped, cb_shared](napi_env cb_env, napi_value res) {
            int32_t idx = -1;
            if (ohos::js::Int32Property(cb_env, res, "index", idx) && idx >= 0 &&
                static_cast<size_t>(idx) < mapped->size()) {
              self->state.result = (*mapped)[static_cast<size_t>(idx)];
            } else {
              self->state.result = MessageDialogResult::Close;
            }
            self->state.open = false;
            if (*cb_shared)
              (*cb_shared)(true);
          },
          [self, cb_shared](napi_env, napi_value) {
            self->state.result = MessageDialogResult::Close;
            self->state.open = false;
            if (*cb_shared)
              (*cb_shared)(true);
          },
          [self, cb_shared]() {
            self->state.result = MessageDialogResult::Close;
            self->state.open = false;
            if (*cb_shared)
              (*cb_shared)(false);
          });
      if (!started) {
        state.open = false;
      }
    });
    return started;
  }
};
void CleanupDialogs(void*) {
  std::vector<std::shared_ptr<DialogModel>> models;
  for (const auto& item : callbacks)
    if (auto model = item.second.lock())
      models.push_back(model);
  for (auto& model : models)
    model->Abort();
  callbacks.clear();
  cleanup_environment = nullptr;
}
}  // namespace

class MessageDialog::Impl {
 public:
  std::shared_ptr<DialogModel> model = std::make_shared<DialogModel>();
  Impl(const std::string& title, const std::string& message) {
    model->title = title;
    model->message = message;
  }
  ~Impl() {
    auto held = model;
    ohos::RunSync([held] {
      if (held->controller)
        held->Abort();
    });
  }
};
MessageDialog::MessageDialog(const std::string& title, const std::string& message)
    : pimpl_(std::make_unique<Impl>(title, message)) {
  modality_ = DialogModality::None;
}
MessageDialog::~MessageDialog() = default;
bool MessageDialog::IsExtendedSupported() {
  bool supported = false;
  ohos::WithEnvironment([&](napi_env) { supported = ohos::NodeApi() && ohos::DialogApi(); });
  return supported;
}
void MessageDialog::SetTitle(const std::string& text) {
  if (TextValid(text))
    ohos::RunSync([&] {
      auto& model = *pimpl_->model;
      model.title = text;
      if (model.title_node)
        ohos::NodeText(model.title_node, NODE_TEXT_CONTENT, text);
    });
}
std::string MessageDialog::GetTitle() const {
  std::string text;
  ohos::RunSync([&] { text = pimpl_->model->title; });
  return text;
}
void MessageDialog::SetMessage(const std::string& text) {
  if (TextValid(text))
    ohos::RunSync([&] {
      auto& model = *pimpl_->model;
      model.message = text;
      if (model.body)
        ohos::NodeText(model.body, NODE_TEXT_CONTENT, text);
    });
}
std::string MessageDialog::GetMessage() const {
  std::string text;
  ohos::RunSync([&] { text = pimpl_->model->message; });
  return text;
}
void MessageDialog::SetModality(DialogModality mode) {
  modality_ = mode;
}
DialogModality MessageDialog::GetModality() const {
  return modality_;
}
bool MessageDialog::Open() {
  const auto mode = modality_;
  if (mode < DialogModality::None || mode > DialogModality::Window ||
      (mode != DialogModality::None && IsMainThread()))
    return false;
  const auto model = pimpl_->model;
  const auto waiter = std::make_shared<Waiter>();
  bool opened = false;
  ohos::RunSync([&] {
    if (!TextValid(model->title) || !TextValid(model->message))
      return;
    if (!ohos::WithUiContext(model->state.parent, [&] { opened = model->Open(mode, waiter); })) {
      if (!model->state.parent && !WindowManager::GetInstance().GetCurrent())
        opened = model->OpenPromptAction(mode, waiter);
    }
  });
  if (!opened || mode == DialogModality::None)
    return opened;
  std::unique_lock<std::mutex> lock(waiter->mutex);
  waiter->changed.wait(lock, [&] { return waiter->done; });
  return waiter->success;
}
void MessageDialog::OpenAsync(std::function<void(bool)> callback) {
  const auto mode = modality_;
  if (mode < DialogModality::None || mode > DialogModality::Window) {
    if (callback)
      callback(false);
    return;
  }
  const auto model = pimpl_->model;
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

  auto launch = [model, mode, cb_shared]() {
    if (!TextValid(model->title) || !TextValid(model->message)) {
      if (*cb_shared)
        (*cb_shared)(false);
      return;
    }
    bool opened = false;
    ohos::WithUiContext(model->state.parent, [&] {
      opened = model->Open(mode, nullptr, [cb_shared](bool ok) {
        if (*cb_shared)
          (*cb_shared)(ok);
      });
    });
    if (!opened) {
      opened = model->OpenPromptActionFallback([cb_shared](bool ok) {
        if (*cb_shared)
          (*cb_shared)(ok);
      });
    }
    if (!opened && *cb_shared) {
      (*cb_shared)(false);
    }
  };

  if (IsMainThread()) {
    launch();
  } else if (!ohos::Post(std::move(launch))) {
    if (*cb_shared)
      (*cb_shared)(false);
  }
}
bool MessageDialog::Close() {
  bool ok = false;
  ohos::RunSync([&] { ok = pimpl_->model->Close(MessageDialogResult::Close); });
  return ok;
}
bool MessageDialog::SetButtons(const std::string& a, const std::string& b, const std::string& c) {
  if (!TextValid(a) || !TextValid(b) || !TextValid(c) || (a.empty() && b.empty() && c.empty()))
    return false;
  bool ok = false;
  ohos::RunSync([&] {
    auto& s = pimpl_->model->state;
    if (!s.open) {
      s.primary = a;
      s.secondary = b;
      s.close = c;
      ok = true;
    }
  });
  return ok;
}
bool MessageDialog::SetDefaultButton(MessageDialogResult button) {
  if (button < MessageDialogResult::None || button > MessageDialogResult::Close)
    return false;
  bool ok = false;
  ohos::RunSync([&] {
    if (!pimpl_->model->state.open) {
      pimpl_->model->state.default_button = button;
      ok = true;
    }
  });
  return ok;
}
bool MessageDialog::SetParentWindow(std::shared_ptr<Window> parent) {
  bool ok = false;
  ohos::RunSync([&] {
    if (!pimpl_->model->state.open && (!parent || parent->GetNativeObject())) {
      pimpl_->model->state.parent = parent;
      ok = true;
    }
  });
  return ok;
}
MessageDialogResult MessageDialog::GetResult() const {
  MessageDialogResult value = MessageDialogResult::None;
  ohos::RunSync([&] { value = pimpl_->model->state.result; });
  return value;
}
bool MessageDialog::IsOpen() const {
  bool value = false;
  ohos::RunSync([&] { value = pimpl_->model->state.open; });
  return value;
}
bool MessageDialog::SetInputEnabled(bool enabled) {
  bool ok = false;
  ohos::RunSync([&] {
    auto& model = *pimpl_->model;
    model.state.input_enabled = enabled;
    ok = !model.input || ohos::NodeInt(model.input, NODE_VISIBILITY, enabled ? 0 : 2);
  });
  return ok;
}
bool MessageDialog::SetInputText(const std::string& text) {
  if (!TextValid(text))
    return false;
  bool ok = false;
  ohos::RunSync([&] {
    auto& model = *pimpl_->model;
    model.state.input = text;
    ok = !model.input || ohos::NodeText(model.input, NODE_TEXT_INPUT_TEXT, text);
  });
  return ok;
}
std::string MessageDialog::GetInputText() const {
  std::string value;
  ohos::RunSync([&] {
    auto& m = *pimpl_->model;
    if (m.input)
      m.state.input = ohos::NodeTextValue(m.input, NODE_TEXT_INPUT_TEXT);
    value = m.state.input;
  });
  return value;
}
bool MessageDialog::SetCheckbox(const std::string& label, bool checked) {
  if (!TextValid(label))
    return false;
  bool ok = false;
  ohos::RunSync([&] {
    auto& m = *pimpl_->model;
    m.state.checkbox = label;
    m.state.checked = checked;
    ok = m.RefreshCheckbox();
  });
  return ok;
}
bool MessageDialog::IsCheckboxChecked() const {
  bool value = false;
  ohos::RunSync([&] {
    auto& m = *pimpl_->model;
    if (m.checkbox) {
      auto* a = ohos::NodeApi()->getAttribute(m.checkbox, NODE_CHECKBOX_SELECT);
      if (a && a->value && a->size)
        m.state.checked = a->value[0].i32 != 0;
    }
    value = m.state.checked;
  });
  return value;
}
bool MessageDialog::SetProgress(double progress) {
  if (!(progress == -2 || progress == -1 || (progress >= 0 && progress <= 1)))
    return false;
  bool ok = false;
  ohos::RunSync([&] {
    pimpl_->model->state.progress = progress;
    ok = pimpl_->model->RefreshProgress();
  });
  return ok;
}
}  // namespace nativeapi
