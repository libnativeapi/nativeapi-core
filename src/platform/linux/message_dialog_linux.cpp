#include "../message_dialog_state.h"
#include <algorithm>
#include <memory>
#include <vector>
#include "../../dialog.h"
#include "../../foundation/log.h"
#include "../../message_dialog.h"

#include "gtk_compat_linux.h"

namespace nativeapi {

namespace {

GtkWindow* ResolveParentWindow(const std::shared_ptr<Window>& parent, bool* valid) {
  *valid = true;
  if (!parent) {
    return nullptr;
  }
  GtkWidget* widget = static_cast<GtkWidget*>(parent->GetNativeObject());
  if (!widget || !GTK_IS_WINDOW(widget)) {
    *valid = false;
    return nullptr;
  }
  return GTK_WINDOW(widget);
}

}  // namespace

#if NATIVEAPI_GTK4
class MessageDialog::Impl {
 public:
  MessageDialogState state_;
  void RefreshExtended() {}

  Impl(const std::string& title, const std::string& message)
      : title_(title),
        message_(message),
        cancellable_(nullptr),
        modal_loop_(nullptr),
        alive_(std::make_shared<bool>(true)) {
    if (!gdk_display_get_default()) {
      linux_gtk::InitCheck();
    }
  }

  ~Impl() {
    *alive_ = false;
    Close();
  }

  void SetTitle(const std::string& title) { title_ = title; }
  std::string GetTitle() const { return title_; }
  void SetMessage(const std::string& message) { message_ = message; }
  std::string GetMessage() const { return message_; }

  bool Open(DialogModality modality) {
    if (state_.open) {
      return false;
    }
    if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
      NATIVEAPI_LOG_ERROR("MessageDialog", "Cannot open a GTK display");
      return false;
    }

    bool parent_valid = true;
    GtkWindow* parent = ResolveParentWindow(state_.parent, &parent_valid);
    if (!parent_valid) {
      return false;
    }

    const char* primary = !title_.empty() ? title_.c_str() : message_.c_str();
    GtkAlertDialog* dialog = gtk_alert_dialog_new("%s", primary);
    if (!dialog) {
      NATIVEAPI_LOG_ERROR("MessageDialog", "gtk_alert_dialog_new failed");
      return false;
    }
    if (!title_.empty() && !message_.empty()) {
      gtk_alert_dialog_set_detail(dialog, message_.c_str());
    }

    std::vector<const char*> buttons;
    button_results_.clear();
    int default_idx = -1;
    int cancel_idx = -1;
    auto add_button = [&](const std::string& label, MessageDialogResult res) {
      if (label.empty()) {
        return;
      }
      const int idx = static_cast<int>(button_results_.size());
      buttons.push_back(label.c_str());
      button_results_.push_back(res);
      if (res == state_.default_button) {
        default_idx = idx;
      }
      if (res == MessageDialogResult::Close) {
        cancel_idx = idx;
      }
    };
    add_button(state_.close, MessageDialogResult::Close);
    add_button(state_.secondary, MessageDialogResult::Secondary);
    add_button(state_.primary, MessageDialogResult::Primary);
    if (button_results_.empty()) {
      buttons.push_back("OK");
      button_results_.push_back(MessageDialogResult::Close);
      default_idx = 0;
      cancel_idx = 0;
    }
    buttons.push_back(nullptr);

    gtk_alert_dialog_set_buttons(dialog, buttons.data());
    gtk_alert_dialog_set_default_button(dialog, default_idx);
    gtk_alert_dialog_set_cancel_button(dialog, cancel_idx);

    const bool modal = modality != DialogModality::None;
    gtk_alert_dialog_set_modal(dialog, modal ? TRUE : FALSE);

    state_.result = MessageDialogResult::None;
    cancellable_ = g_cancellable_new();
    state_.open = true;

    if (!modal) {
      struct AsyncCtx {
        Impl* impl;
        std::shared_ptr<bool> alive;
      };
      auto* ctx = new AsyncCtx{this, alive_};
      gtk_alert_dialog_choose(
          dialog, parent, cancellable_,
          +[](GObject* source, GAsyncResult* res, gpointer data) {
            std::unique_ptr<AsyncCtx> ctx(static_cast<AsyncCtx*>(data));
            GError* err = nullptr;
            const int chosen =
                gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, &err);
            const bool has_err = (err != nullptr);
            g_clear_error(&err);
            if (!*ctx->alive) {
              return;
            }
            Impl* impl = ctx->impl;
            impl->state_.result = (!has_err && chosen >= 0 &&
                                   static_cast<size_t>(chosen) < impl->button_results_.size())
                                      ? impl->button_results_[static_cast<size_t>(chosen)]
                                      : MessageDialogResult::Close;
            impl->state_.open = false;
            if (impl->cancellable_) {
              g_object_unref(impl->cancellable_);
              impl->cancellable_ = nullptr;
            }
          },
          ctx);
      g_object_unref(dialog);
      return true;
    }

    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    modal_loop_ = loop;
    struct ModalState {
      Impl* impl;
      GMainLoop* loop;
      bool done = false;
    };
    ModalState modal_state{this, loop, false};

    gtk_alert_dialog_choose(
        dialog, parent, cancellable_,
        +[](GObject* source, GAsyncResult* res, gpointer data) {
          auto* s = static_cast<ModalState*>(data);
          GError* err = nullptr;
          const int chosen = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), res, &err);
          const bool has_err = (err != nullptr);
          g_clear_error(&err);
          s->impl->state_.result =
              (!has_err && chosen >= 0 &&
               static_cast<size_t>(chosen) < s->impl->button_results_.size())
                  ? s->impl->button_results_[static_cast<size_t>(chosen)]
                  : MessageDialogResult::Close;
          s->done = true;
          g_main_loop_quit(s->loop);
        },
        &modal_state);

    if (!modal_state.done) {
      g_main_loop_run(loop);
    }

    modal_loop_ = nullptr;
    state_.open = false;
    if (cancellable_) {
      g_object_unref(cancellable_);
      cancellable_ = nullptr;
    }
    g_main_loop_unref(loop);
    g_object_unref(dialog);
    return true;
  }

  bool Close() {
    if (!state_.open) {
      return false;
    }
    state_.open = false;
    if (cancellable_) {
      g_cancellable_cancel(cancellable_);
    }
    if (modal_loop_) {
      g_main_loop_quit(modal_loop_);
    }
    return true;
  }

 private:
  std::string title_;
  std::string message_;
  GCancellable* cancellable_;
  GMainLoop* modal_loop_;
  std::vector<MessageDialogResult> button_results_;
  std::shared_ptr<bool> alive_;
};
#else
// Private implementation class for MessageDialog (GTK 3)
class MessageDialog::Impl {
 public:
  MessageDialogState state_;

  Impl(const std::string& title, const std::string& message)
      : title_(title),
        message_(message),
        dialog_(nullptr),
        input_entry_(nullptr),
        checkbox_(nullptr),
        progress_bar_(nullptr) {
    // Ensure GTK is initialized
    if (!gdk_display_get_default()) {
      gtk_init_check(nullptr, nullptr);
    }
  }

  ~Impl() {
    if (dialog_) {
      gtk_widget_destroy(dialog_);
      dialog_ = nullptr;
    }
  }

  void SetTitle(const std::string& title) {
    title_ = title;
    if (dialog_ && GTK_IS_WINDOW(dialog_)) {
      gtk_window_set_title(GTK_WINDOW(dialog_), title_.c_str());
    }
  }

  std::string GetTitle() const { return title_; }

  void SetMessage(const std::string& message) {
    message_ = message;
    if (dialog_ && GTK_IS_MESSAGE_DIALOG(dialog_)) {
      gtk_message_dialog_set_markup(GTK_MESSAGE_DIALOG(dialog_), message_.c_str());
    }
  }

  std::string GetMessage() const { return message_; }

  void RefreshExtended() {
    if (!dialog_) {
      return;
    }
    if (input_entry_) {
      const char* current = gtk_entry_get_text(GTK_ENTRY(input_entry_));
      if (!current || state_.input != current) {
        gtk_entry_set_text(GTK_ENTRY(input_entry_), state_.input.c_str());
      }
      gtk_widget_set_visible(input_entry_, state_.input_enabled ? TRUE : FALSE);
    }
    if (checkbox_) {
      gtk_button_set_label(GTK_BUTTON(checkbox_), state_.checkbox.c_str());
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(checkbox_), state_.checked ? TRUE : FALSE);
      gtk_widget_set_visible(checkbox_, !state_.checkbox.empty() ? TRUE : FALSE);
    }
    if (progress_bar_) {
      ApplyProgress(progress_bar_, state_.progress);
    }
  }

  bool Open(DialogModality modality) {
    if (state_.open) {
      return false;
    }
    // Ensure GTK is initialized
    if (!gdk_display_get_default()) {
      if (!gtk_init_check(nullptr, nullptr)) {
        NATIVEAPI_LOG_ERROR("MessageDialog", "Cannot open a GTK display");
        return false;
      }
    }

    bool parent_valid = true;
    GtkWindow* parent = ResolveParentWindow(state_.parent, &parent_valid);
    if (!parent_valid) {
      return false;
    }

    if (dialog_ && GTK_IS_WIDGET(dialog_)) {
      gtk_widget_destroy(dialog_);
      dialog_ = nullptr;
    }

    GtkDialogFlags flags =
        (modality != DialogModality::None) ? GTK_DIALOG_MODAL : GTK_DIALOG_DESTROY_WITH_PARENT;
    dialog_ = gtk_message_dialog_new(
        parent, flags, GTK_MESSAGE_INFO, GTK_BUTTONS_NONE, "%s", message_.c_str());
    if (!dialog_) {
      NATIVEAPI_LOG_ERROR("MessageDialog", "gtk_message_dialog_new failed");
      return false;
    }

    gtk_window_set_title(GTK_WINDOW(dialog_), title_.c_str());

    // Add configured buttons (close, secondary, primary -> primary on the right).
    bool added_any = false;
    gint default_response = GTK_RESPONSE_NONE;
    auto add_button = [&](const std::string& label, gint response_id, MessageDialogResult res) {
      if (label.empty()) {
        return;
      }
      gtk_dialog_add_button(GTK_DIALOG(dialog_), label.c_str(), response_id);
      added_any = true;
      if (res == state_.default_button) {
        default_response = response_id;
      }
    };
    add_button(state_.close, kResponseClose, MessageDialogResult::Close);
    add_button(state_.secondary, kResponseSecondary, MessageDialogResult::Secondary);
    add_button(state_.primary, kResponsePrimary, MessageDialogResult::Primary);
    if (!added_any) {
      gtk_dialog_add_button(GTK_DIALOG(dialog_), "OK", kResponseClose);
      default_response = kResponseClose;
    }
    if (default_response != GTK_RESPONSE_NONE) {
      gtk_dialog_set_default_response(GTK_DIALOG(dialog_), default_response);
    }

    // Add optional extended controls to the message area.
    input_entry_ = nullptr;
    checkbox_ = nullptr;
    progress_bar_ = nullptr;
    GtkWidget* area = gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(dialog_));
    if (area) {
      if (state_.input_enabled) {
        input_entry_ = gtk_entry_new();
        gtk_entry_set_text(GTK_ENTRY(input_entry_), state_.input.c_str());
        gtk_entry_set_activates_default(GTK_ENTRY(input_entry_), TRUE);
        g_signal_connect(input_entry_, "changed", G_CALLBACK(OnInputChanged), this);
        gtk_box_pack_start(GTK_BOX(area), input_entry_, FALSE, FALSE, 4);
        gtk_widget_show(input_entry_);
      }
      if (!state_.checkbox.empty()) {
        checkbox_ = gtk_check_button_new_with_label(state_.checkbox.c_str());
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(checkbox_), state_.checked ? TRUE : FALSE);
        g_signal_connect(checkbox_, "toggled", G_CALLBACK(OnCheckboxToggled), this);
        gtk_box_pack_start(GTK_BOX(area), checkbox_, FALSE, FALSE, 4);
        gtk_widget_show(checkbox_);
      }
      if (state_.progress != -2) {
        progress_bar_ = gtk_progress_bar_new();
        ApplyProgress(progress_bar_, state_.progress);
        gtk_box_pack_start(GTK_BOX(area), progress_bar_, FALSE, FALSE, 4);
        gtk_widget_show(progress_bar_);
      }
    }

    state_.result = MessageDialogResult::None;
    g_signal_connect(dialog_, "response", G_CALLBACK(OnResponse), this);
    g_signal_connect(dialog_, "destroy", G_CALLBACK(OnDestroy), this);

    switch (modality) {
      case DialogModality::None:
        gtk_window_set_modal(GTK_WINDOW(dialog_), FALSE);
        state_.open = true;
        gtk_widget_show(dialog_);
        break;

      case DialogModality::Application:
      case DialogModality::Window:
        gtk_window_set_modal(GTK_WINDOW(dialog_), TRUE);
        state_.open = true;
        {
          const gint response_id = gtk_dialog_run(GTK_DIALOG(dialog_));
          if (state_.result == MessageDialogResult::None) {
            state_.result = MapResponse(response_id);
          }
        }
        if (dialog_ && GTK_IS_WIDGET(dialog_)) {
          gtk_widget_destroy(dialog_);
          dialog_ = nullptr;
        }
        state_.open = false;
        break;
    }

    return true;
  }

  bool Close() {
    if (!dialog_ || !state_.open) {
      return false;
    }

    gtk_dialog_response(GTK_DIALOG(dialog_), GTK_RESPONSE_CLOSE);

    if (dialog_ && GTK_IS_WIDGET(dialog_)) {
      gtk_widget_destroy(dialog_);
      dialog_ = nullptr;
    }

    state_.open = false;
    return true;
  }

 private:
  static constexpr gint kResponsePrimary = 1;
  static constexpr gint kResponseSecondary = 2;
  static constexpr gint kResponseClose = 3;

  static MessageDialogResult MapResponse(gint response_id) {
    switch (response_id) {
      case kResponsePrimary:
        return MessageDialogResult::Primary;
      case kResponseSecondary:
        return MessageDialogResult::Secondary;
      default:
        return MessageDialogResult::Close;
    }
  }

  static void ApplyProgress(GtkWidget* bar, double value) {
    if (value == -2) {
      gtk_widget_hide(bar);
      return;
    }
    gtk_widget_show(bar);
    if (value == -1) {
      gtk_progress_bar_pulse(GTK_PROGRESS_BAR(bar));
    } else {
      gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(bar), std::clamp(value, 0.0, 1.0));
    }
  }

  static void OnInputChanged(GtkEditable* editable, gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    const char* text = gtk_entry_get_text(GTK_ENTRY(editable));
    impl->state_.input = text ? text : "";
  }

  static void OnCheckboxToggled(GtkToggleButton* button, gpointer user_data) {
    auto* impl = static_cast<Impl*>(user_data);
    impl->state_.checked = gtk_toggle_button_get_active(button) != FALSE;
  }

  static void OnResponse(GtkDialog* dialog, gint response_id, gpointer user_data) {
    Impl* impl = static_cast<Impl*>(user_data);
    impl->state_.result = MapResponse(response_id);
    impl->state_.open = false;

    if (!gtk_window_get_modal(GTK_WINDOW(dialog))) {
      gtk_widget_destroy(GTK_WIDGET(dialog));
      impl->dialog_ = nullptr;
    }
  }

  static void OnDestroy(GtkWidget* widget, gpointer user_data) {
    Impl* impl = static_cast<Impl*>(user_data);
    if (impl->dialog_ == widget) {
      impl->dialog_ = nullptr;
      impl->input_entry_ = nullptr;
      impl->checkbox_ = nullptr;
      impl->progress_bar_ = nullptr;
      impl->state_.open = false;
    }
  }

  std::string title_;
  std::string message_;
  GtkWidget* dialog_;
  GtkWidget* input_entry_;
  GtkWidget* checkbox_;
  GtkWidget* progress_bar_;
};
#endif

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

bool MessageDialog::Close() {
  return pimpl_->Close();
}

bool MessageDialog::IsExtendedSupported() { return true; }
#include "../message_dialog_extensions.inc"

}  // namespace nativeapi
