#include "gtk_compat_linux.h"
#include <cctype>
#include <thread>
#include "../../file_dialog_impl.h"
#include "../../foundation/log.h"
#include "../shared/file_io_common.h"

namespace nativeapi {
namespace {

// GTK globs are case-sensitive; ".txt" must still match "README.TXT".
std::string CaseInsensitiveGlob(const std::string& extension) {
  if (extension == "*") return "*";
  std::string glob = "*";
  for (unsigned char c : extension) {
    if (std::isalpha(c)) {
      glob += '[';
      glob += static_cast<char>(std::tolower(c));
      glob += static_cast<char>(std::toupper(c));
      glob += ']';
    } else {
      glob += static_cast<char>(c);
    }
  }
  return glob;
}

GtkWindow* ParentToplevel(const std::shared_ptr<Window>& parent) {
  auto* widget = parent ? static_cast<GtkWidget*>(parent->GetNativeObject()) : nullptr;
  if (!widget || !GTK_IS_WIDGET(widget)) return nullptr;
#if NATIVEAPI_GTK4
  GtkRoot* root = gtk_widget_get_root(widget);
  return root && GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : nullptr;
#else
  GtkWidget* toplevel = gtk_widget_get_toplevel(widget);
  return GTK_IS_WINDOW(toplevel) ? GTK_WINDOW(toplevel) : nullptr;
#endif
}

const char* DialogTitleForMode(FileDialogMode mode) {
  switch (mode) {
    case FileDialogMode::OpenFiles:
      return "Open Files";
    case FileDialogMode::SaveFile:
      return "Save File";
    case FileDialogMode::SelectFolder:
      return "Select Folder";
    case FileDialogMode::SelectFolders:
      return "Select Folders";
    case FileDialogMode::OpenFile:
    default:
      return "Open File";
  }
}

std::string ResolveSaveName(const std::string& suggested_name,
                            const std::vector<std::string>& extensions) {
  std::string name = suggested_name;
  // Mirror IFileDialog::SetDefaultExtension: a bare name gets the first type.
  if (!extensions.empty() && extensions.front() != "*" && name.find('.') == std::string::npos) {
    name = (name.empty() ? "Untitled" : name) + extensions.front();
  }
  return name;
}

GtkFileFilter* BuildFileFilter(const std::vector<std::string>& extensions) {
  GtkFileFilter* filter = gtk_file_filter_new();
  std::string label;
  for (const auto& ext : extensions) {
    gtk_file_filter_add_pattern(filter, CaseInsensitiveGlob(ext).c_str());
    label += (label.empty() ? "" : ", ") + (ext == "*" ? std::string("*") : "*" + ext);
  }
  gtk_file_filter_set_name(filter, label.c_str());
  return filter;
}

#if !NATIVEAPI_GTK4
struct Session {
  GMainLoop* loop = nullptr;
  gint response = GTK_RESPONSE_NONE;
  bool done = false;
};

void OnResponse(GtkNativeDialog*, gint response, gpointer data) {
  auto* session = static_cast<Session*>(data);
  session->response = response;
  session->done = true;
  g_main_loop_quit(session->loop);
}
#endif

}  // namespace

bool FileDialog::IsSupported() { return true; }
bool FileDialog::IsModeSupported(FileDialogMode mode) {
  return mode >= FileDialogMode::OpenFile && mode <= FileDialogMode::SelectFolders;
}
FileDialog::Impl::~Impl() {
  if (alive) {
    alive->store(false, std::memory_order_release);
  }
}
bool FileDialog::Impl::Close() { return open && cancel && cancel(); }

void FileDialog::Impl::OpenAsync(std::function<void(bool)> callback) {
  auto alive_token = alive;
  auto cb_shared = std::make_shared<std::function<void(bool)>>(std::move(callback));

  auto start_on_main = [this, alive_token, cb_shared]() {
    if (!alive_token->load(std::memory_order_acquire)) {
      if (*cb_shared) (*cb_shared)(false);
      return;
    }
    if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
      NATIVEAPI_LOG_ERROR("FileDialog", "Cannot open a GTK display");
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        error = "Cannot open a GTK display";
        result = FileDialogResult::Failed;
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    FileDialogMode local_mode;
    std::shared_ptr<Window> local_parent;
    std::vector<std::string> local_extensions;
    std::string local_suggested;
    std::string local_prompt;
    bool local_can_create = false;
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      local_mode = mode;
      local_parent = parent;
      local_extensions = extensions;
      local_suggested = suggested_name;
      local_prompt = prompt;
      local_can_create = can_create_directories;
    }

    GtkWindow* owner = ParentToplevel(local_parent);
    if (local_parent && !owner) {
      {
        std::lock_guard<std::mutex> lock(state_mutex);
        opening = false;
        open = false;
        error = "Invalid picker parent";
        result = FileDialogResult::Failed;
      }
      if (*cb_shared) (*cb_shared)(false);
      return;
    }

    const bool is_folder_mode =
        local_mode == FileDialogMode::SelectFolder || local_mode == FileDialogMode::SelectFolders;
    const char* title = DialogTitleForMode(local_mode);
    GMainContext* context = g_main_context_default();

#if NATIVEAPI_GTK4
    GtkFileDialog* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_modal(dialog, TRUE);
    gtk_file_dialog_set_title(dialog, title);
    if (!local_prompt.empty()) gtk_file_dialog_set_accept_label(dialog, local_prompt.c_str());

    if (local_mode == FileDialogMode::SaveFile) {
      const std::string name = ResolveSaveName(local_suggested, local_extensions);
      if (!name.empty()) gtk_file_dialog_set_initial_name(dialog, name.c_str());
    }

    if (!local_extensions.empty() && !is_folder_mode) {
      GtkFileFilter* filter = BuildFileFilter(local_extensions);
      GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
      g_list_store_append(filters, filter);
      gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
      gtk_file_dialog_set_default_filter(dialog, filter);
      g_object_unref(filters);
      g_object_unref(filter);
    }

    struct AsyncGtk4State {
      FileDialog::Impl* impl;
      std::shared_ptr<std::atomic<bool>> alive;
      std::shared_ptr<std::function<void(bool)>> cb;
      GCancellable* cancellable = nullptr;
      FileDialogMode mode = FileDialogMode::OpenFile;
      std::atomic<bool> done{false};
      ~AsyncGtk4State() {
        if (cancellable) g_object_unref(cancellable);
      }
    };
    auto state = std::make_shared<AsyncGtk4State>();
    state->impl = this;
    state->alive = alive_token;
    state->cb = cb_shared;
    state->cancellable = g_cancellable_new();
    state->mode = local_mode;

    {
      std::lock_guard<std::mutex> lock(state_mutex);
      open = true;
      cancel = [state, context]() -> bool {
        if (!g_main_context_is_owner(context) || state->done.load(std::memory_order_acquire))
          return false;
        g_cancellable_cancel(state->cancellable);
        return true;
      };
    }

    auto on_finish = +[](GObject* source, GAsyncResult* res, gpointer data) {
      std::unique_ptr<std::shared_ptr<AsyncGtk4State>> owned(
          static_cast<std::shared_ptr<AsyncGtk4State>*>(data));
      auto s = *owned;
      auto* dlg = GTK_FILE_DIALOG(source);
      GError* err = nullptr;
      std::vector<std::string> picked;
      std::string err_msg;
      const bool directory_only =
          s->mode == FileDialogMode::SelectFolder || s->mode == FileDialogMode::SelectFolders;
      auto append_file = [&](GFile* file) {
        if (!file) return;
        if (char* p = g_file_get_path(file)) {
          if (!directory_only || g_file_test(p, G_FILE_TEST_IS_DIR)) {
            picked.emplace_back(p);
          }
          g_free(p);
        }
        g_object_unref(file);
      };
      if (s->mode == FileDialogMode::OpenFiles || s->mode == FileDialogMode::SelectFolders) {
        GListModel* files = s->mode == FileDialogMode::SelectFolders
                                ? gtk_file_dialog_select_multiple_folders_finish(dlg, res, &err)
                                : gtk_file_dialog_open_multiple_finish(dlg, res, &err);
        if (files) {
          const guint n = g_list_model_get_n_items(files);
          for (guint i = 0; i < n; ++i) {
            append_file(G_FILE(g_list_model_get_item(files, i)));
          }
          g_object_unref(files);
        }
      } else {
        GFile* file = nullptr;
        if (s->mode == FileDialogMode::SaveFile) {
          file = gtk_file_dialog_save_finish(dlg, res, &err);
        } else if (s->mode == FileDialogMode::SelectFolder) {
          file = gtk_file_dialog_select_folder_finish(dlg, res, &err);
        } else {
          file = gtk_file_dialog_open_finish(dlg, res, &err);
        }
        append_file(file);
      }
      if (err && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) &&
          !g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        err_msg = err->message ? err->message : "GtkFileDialog failed";
      }
      g_clear_error(&err);
      g_object_unref(dlg);

      bool expected = false;
      if (!s->done.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
      }

      bool accepted = false;
      if (s->alive->load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(s->impl->state_mutex);
        s->impl->cancel = {};
        s->impl->open = false;
        s->impl->opening = false;
        if (!err_msg.empty()) {
          s->impl->paths.clear();
          s->impl->error = std::move(err_msg);
          s->impl->result = FileDialogResult::Failed;
        } else {
          s->impl->paths = std::move(picked);
          s->impl->error.clear();
          s->impl->result =
              s->impl->paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
          accepted = (s->impl->result == FileDialogResult::Accepted);
        }
      }
      if (*s->cb) (*s->cb)(accepted);
    };

    auto* holder = new std::shared_ptr<AsyncGtk4State>(state);
    if (local_mode == FileDialogMode::OpenFiles) {
      gtk_file_dialog_open_multiple(dialog, owner, state->cancellable, on_finish, holder);
    } else if (local_mode == FileDialogMode::SaveFile) {
      gtk_file_dialog_save(dialog, owner, state->cancellable, on_finish, holder);
    } else if (local_mode == FileDialogMode::SelectFolder) {
      gtk_file_dialog_select_folder(dialog, owner, state->cancellable, on_finish, holder);
    } else if (local_mode == FileDialogMode::SelectFolders) {
      gtk_file_dialog_select_multiple_folders(dialog, owner, state->cancellable, on_finish, holder);
    } else {
      gtk_file_dialog_open(dialog, owner, state->cancellable, on_finish, holder);
    }
#else
    const bool is_multi_mode =
        local_mode == FileDialogMode::OpenFiles || local_mode == FileDialogMode::SelectFolders;
    GtkFileChooserAction action = GTK_FILE_CHOOSER_ACTION_OPEN;
    const char* accept = "_Open";
    if (local_mode == FileDialogMode::SaveFile) {
      action = GTK_FILE_CHOOSER_ACTION_SAVE;
      accept = "_Save";
    } else if (is_folder_mode) {
      action = GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER;
      accept = "_Select";
    }
    const char* accept_label = local_prompt.empty() ? accept : local_prompt.c_str();
    GtkFileChooserNative* dialog =
        gtk_file_chooser_native_new(title, owner, action, accept_label, "_Cancel");
    auto* chooser = GTK_FILE_CHOOSER(dialog);
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(dialog), TRUE);
    gtk_file_chooser_set_local_only(chooser, TRUE);
    gtk_file_chooser_set_select_multiple(chooser, is_multi_mode ? TRUE : FALSE);
    if (local_mode == FileDialogMode::SaveFile || is_folder_mode) {
      gtk_file_chooser_set_create_folders(chooser, local_can_create ? TRUE : FALSE);
    }
    if (local_mode == FileDialogMode::SaveFile) {
      gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
      const std::string name = ResolveSaveName(local_suggested, local_extensions);
      if (!name.empty()) gtk_file_chooser_set_current_name(chooser, name.c_str());
    }
    if (!local_extensions.empty() && !is_folder_mode) {
      gtk_file_chooser_add_filter(chooser, BuildFileFilter(local_extensions));
    }

    struct AsyncGtk3State {
      FileDialog::Impl* impl;
      std::shared_ptr<std::atomic<bool>> alive;
      std::shared_ptr<std::function<void(bool)>> cb;
      GtkFileChooserNative* dialog = nullptr;
      bool folder_only = false;
      gulong handler = 0;
      std::atomic<bool> done{false};
    };
    auto state = std::make_shared<AsyncGtk3State>();
    state->impl = this;
    state->alive = alive_token;
    state->cb = cb_shared;
    state->dialog = dialog;
    state->folder_only = is_folder_mode;

    auto* holder = new std::shared_ptr<AsyncGtk3State>(state);
    auto on_response = +[](GtkNativeDialog*, gint response, gpointer data) {
      std::unique_ptr<std::shared_ptr<AsyncGtk3State>> owned(
          static_cast<std::shared_ptr<AsyncGtk3State>*>(data));
      auto s = *owned;
      bool expected = false;
      if (!s->done.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
      }

      std::vector<std::string> picked;
      if (response == GTK_RESPONSE_ACCEPT) {
        GSList* files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(s->dialog));
        for (GSList* item = files; item; item = item->next) {
          char* p = static_cast<char*>(item->data);
          if (!s->folder_only || g_file_test(p, G_FILE_TEST_IS_DIR)) {
            picked.emplace_back(p);
          }
          g_free(p);
        }
        g_slist_free(files);
      }

      g_signal_handler_disconnect(s->dialog, s->handler);
      gtk_native_dialog_destroy(GTK_NATIVE_DIALOG(s->dialog));
      g_object_unref(s->dialog);

      bool accepted = false;
      if (s->alive->load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(s->impl->state_mutex);
        s->impl->cancel = {};
        s->impl->open = false;
        s->impl->opening = false;
        s->impl->paths = std::move(picked);
        s->impl->error.clear();
        s->impl->result =
            s->impl->paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
        accepted = (s->impl->result == FileDialogResult::Accepted);
      }
      if (*s->cb) (*s->cb)(accepted);
    };

    state->handler = g_signal_connect(dialog, "response", G_CALLBACK(on_response), holder);
    {
      std::lock_guard<std::mutex> lock(state_mutex);
      open = true;
      cancel = [state, context]() -> bool {
        if (!g_main_context_is_owner(context) || state->done.load(std::memory_order_acquire))
          return false;
        gtk_native_dialog_hide(GTK_NATIVE_DIALOG(state->dialog));
        g_signal_emit_by_name(state->dialog, "response", GTK_RESPONSE_CANCEL);
        return true;
      };
    }
    gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));
#endif
  };

  if (IsMainThread()) {
    start_on_main();
  } else {
    file_io::DeliverOnMainOrInline(std::move(start_on_main));
  }
}

int64_t FileDialog::Impl::GetSelectedFileSize(size_t index) const {
  std::string path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening) return -1;
    if (index < selected_files.size() && selected_files[index].byte_size >= 0) {
      return selected_files[index].byte_size;
    }
    if (index >= paths.size()) return -1;
    path = paths[index];
  }
  return file_io::GetPosixFileSize(path);
}

void FileDialog::Impl::CopySelectedFileToPathAsync(size_t index,
                                                   const std::string& destination_path,
                                                   std::function<void(bool)> callback) const {
  std::string src_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || index >= paths.size()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    src_path = paths[index];
  }

  std::thread([src_path, dst = destination_path, cb = std::move(callback)]() mutable {
    const bool ok = (file_io::StreamCopyPosixFile(src_path, dst) == FileReadTextStatus::Ok);
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

void FileDialog::Impl::WriteSavedFileFromPathAsync(const std::string& source_path,
                                                   std::function<void(bool)> callback) const {
  std::string dst_path;
  {
    std::lock_guard<std::mutex> lock(state_mutex);
    if (opening || paths.empty()) {
      file_io::DeliverOnMainOrInline([cb = std::move(callback)]() {
        if (cb) cb(false);
      });
      return;
    }
    dst_path = paths.front();
  }

  std::thread([src = source_path, dst_path, cb = std::move(callback)]() mutable {
    const bool ok = (file_io::StreamCopyPosixFile(src, dst_path) == FileReadTextStatus::Ok);
    file_io::DeliverOnMainOrInline([cb = std::move(cb), ok]() {
      if (cb) cb(ok);
    });
  }).detach();
}

bool FileDialog::Impl::Open() {
  if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
    NATIVEAPI_LOG_ERROR("FileDialog", "Cannot open a GTK display");
    error = "Cannot open a GTK display";
    result = FileDialogResult::Failed;
    return false;
  }
  GtkWindow* owner = ParentToplevel(parent);
  if (parent && !owner) {
    error = "Invalid picker parent";
    result = FileDialogResult::Failed;
    return false;
  }

  const bool is_folder_mode =
      mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
  const char* title = DialogTitleForMode(mode);
  GMainContext* context = g_main_context_default();

#if NATIVEAPI_GTK4
  GtkFileDialog* dialog = gtk_file_dialog_new();
  gtk_file_dialog_set_modal(dialog, TRUE);
  gtk_file_dialog_set_title(dialog, title);
  if (!prompt.empty()) gtk_file_dialog_set_accept_label(dialog, prompt.c_str());

  if (mode == FileDialogMode::SaveFile) {
    const std::string name = ResolveSaveName(suggested_name, extensions);
    if (!name.empty()) gtk_file_dialog_set_initial_name(dialog, name.c_str());
  }

  if (!extensions.empty() && !is_folder_mode) {
    GtkFileFilter* filter = BuildFileFilter(extensions);
    GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_list_store_append(filters, filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    gtk_file_dialog_set_default_filter(dialog, filter);
    g_object_unref(filters);
    g_object_unref(filter);
  }

  struct Gtk4Session {
    GMainLoop* loop = nullptr;
    GCancellable* cancellable = nullptr;
    FileDialogMode mode = FileDialogMode::OpenFile;
    std::vector<std::string> paths;
    std::string error;
    bool done = false;
  };
  Gtk4Session session;
  session.loop = g_main_loop_new(nullptr, FALSE);
  session.cancellable = g_cancellable_new();
  session.mode = mode;

  auto on_finish = +[](GObject* source, GAsyncResult* res, gpointer data) {
    auto* s = static_cast<Gtk4Session*>(data);
    auto* dlg = GTK_FILE_DIALOG(source);
    GError* err = nullptr;
    const bool directory_only =
        s->mode == FileDialogMode::SelectFolder || s->mode == FileDialogMode::SelectFolders;
    auto append_file = [&](GFile* file) {
      if (!file) return;
      if (char* p = g_file_get_path(file)) {
        if (!directory_only || g_file_test(p, G_FILE_TEST_IS_DIR)) {
          s->paths.emplace_back(p);
        }
        g_free(p);
      }
      g_object_unref(file);
    };
    if (s->mode == FileDialogMode::OpenFiles || s->mode == FileDialogMode::SelectFolders) {
      GListModel* files = s->mode == FileDialogMode::SelectFolders
                              ? gtk_file_dialog_select_multiple_folders_finish(dlg, res, &err)
                              : gtk_file_dialog_open_multiple_finish(dlg, res, &err);
      if (files) {
        const guint n = g_list_model_get_n_items(files);
        for (guint i = 0; i < n; ++i) {
          append_file(G_FILE(g_list_model_get_item(files, i)));
        }
        g_object_unref(files);
      }
    } else {
      GFile* file = nullptr;
      if (s->mode == FileDialogMode::SaveFile) {
        file = gtk_file_dialog_save_finish(dlg, res, &err);
      } else if (s->mode == FileDialogMode::SelectFolder) {
        file = gtk_file_dialog_select_folder_finish(dlg, res, &err);
      } else {
        file = gtk_file_dialog_open_finish(dlg, res, &err);
      }
      append_file(file);
    }
    if (err && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) &&
        !g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
      s->error = err->message ? err->message : "GtkFileDialog failed";
      NATIVEAPI_LOG_WARN("FileDialog", "GtkFileDialog failed: " << s->error);
    }
    g_clear_error(&err);
    s->done = true;
    g_main_loop_quit(s->loop);
  };

  open = true;
  cancel = [&session, context] {
    if (!g_main_context_is_owner(context) || session.done) return false;
    g_cancellable_cancel(session.cancellable);
    session.done = true;
    g_main_loop_quit(session.loop);
    return true;
  };

  if (mode == FileDialogMode::OpenFiles) {
    gtk_file_dialog_open_multiple(dialog, owner, session.cancellable, on_finish, &session);
  } else if (mode == FileDialogMode::SaveFile) {
    gtk_file_dialog_save(dialog, owner, session.cancellable, on_finish, &session);
  } else if (mode == FileDialogMode::SelectFolder) {
    gtk_file_dialog_select_folder(dialog, owner, session.cancellable, on_finish, &session);
  } else if (mode == FileDialogMode::SelectFolders) {
    gtk_file_dialog_select_multiple_folders(dialog, owner, session.cancellable, on_finish,
                                            &session);
  } else {
    gtk_file_dialog_open(dialog, owner, session.cancellable, on_finish, &session);
  }

  if (!session.done) g_main_loop_run(session.loop);
  cancel = {};
  open = false;

  g_object_unref(session.cancellable);
  g_object_unref(dialog);
  g_main_loop_unref(session.loop);
  if (!session.error.empty()) {
    error = std::move(session.error);
    result = FileDialogResult::Failed;
    return false;
  }
  paths = std::move(session.paths);
#else
  const bool is_multi_mode =
      mode == FileDialogMode::OpenFiles || mode == FileDialogMode::SelectFolders;
  GtkFileChooserAction action = GTK_FILE_CHOOSER_ACTION_OPEN;
  const char* accept = "_Open";
  if (mode == FileDialogMode::SaveFile) {
    action = GTK_FILE_CHOOSER_ACTION_SAVE;
    accept = "_Save";
  } else if (is_folder_mode) {
    action = GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER;
    accept = "_Select";
  }
  const char* accept_label = prompt.empty() ? accept : prompt.c_str();
  GtkFileChooserNative* dialog =
      gtk_file_chooser_native_new(title, owner, action, accept_label, "_Cancel");
  auto* chooser = GTK_FILE_CHOOSER(dialog);
  gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(dialog), TRUE);
  gtk_file_chooser_set_local_only(chooser, TRUE);
  gtk_file_chooser_set_select_multiple(chooser, is_multi_mode ? TRUE : FALSE);
  if (mode == FileDialogMode::SaveFile || is_folder_mode) {
    gtk_file_chooser_set_create_folders(chooser, can_create_directories ? TRUE : FALSE);
  }
  if (mode == FileDialogMode::SaveFile) {
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
    const std::string name = ResolveSaveName(suggested_name, extensions);
    if (!name.empty()) gtk_file_chooser_set_current_name(chooser, name.c_str());
  }
  if (!extensions.empty() && !is_folder_mode) {
    gtk_file_chooser_add_filter(chooser, BuildFileFilter(extensions));
  }

  Session session;
  session.loop = g_main_loop_new(nullptr, FALSE);
  const gulong handler = g_signal_connect(dialog, "response", G_CALLBACK(OnResponse), &session);
  open = true;
  cancel = [dialog, &session, context] {
    if (!g_main_context_is_owner(context) || session.done) return false;
    gtk_native_dialog_hide(GTK_NATIVE_DIALOG(dialog));
    session.response = GTK_RESPONSE_CANCEL;
    session.done = true;
    g_main_loop_quit(session.loop);
    return true;
  };
  gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));
  if (!session.done) g_main_loop_run(session.loop);
  cancel = {};
  open = false;

  if (session.response == GTK_RESPONSE_ACCEPT) {
    GSList* files = gtk_file_chooser_get_filenames(chooser);
    for (GSList* item = files; item; item = item->next) {
      char* path = static_cast<char*>(item->data);
      if (!is_folder_mode || g_file_test(path, G_FILE_TEST_IS_DIR)) {
        paths.emplace_back(path);
      }
      g_free(path);
    }
    g_slist_free(files);
  }
  g_signal_handler_disconnect(dialog, handler);
  gtk_native_dialog_destroy(GTK_NATIVE_DIALOG(dialog));
  g_object_unref(dialog);
  g_main_loop_unref(session.loop);
#endif

  result = paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
  return true;
}

}  // namespace nativeapi
