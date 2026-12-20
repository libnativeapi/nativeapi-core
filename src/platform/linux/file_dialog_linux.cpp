#include "gtk_compat_linux.h"
#include <cctype>
#include "../../file_dialog_impl.h"
#include "../../foundation/log.h"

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
FileDialog::Impl::~Impl() = default;

bool FileDialog::Impl::Close() { return open && cancel && cancel(); }

#if NATIVEAPI_GTK4
bool FileDialog::Impl::Open() {
  if (!gdk_display_get_default() && !linux_gtk::InitCheck()) {
    NATIVEAPI_LOG_ERROR("FileDialog", "Cannot open a GTK display");
    error = "Cannot open a GTK display";
    result = FileDialogResult::Failed;
    return false;
  }
  if (parent && !ParentToplevel(parent)) {
    error = "Invalid picker parent";
    result = FileDialogResult::Failed;
    return false;
  }

  GtkWindow* owner = ParentToplevel(parent);
  GtkFileDialog* dialog = gtk_file_dialog_new();
  gtk_file_dialog_set_modal(dialog, TRUE);

  const bool is_folder_mode =
      mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
  const char* title = mode == FileDialogMode::OpenFiles ? "Open Files" : "Open File";
  if (mode == FileDialogMode::SaveFile) {
    title = "Save File";
  } else if (mode == FileDialogMode::SelectFolder) {
    title = "Select Folder";
  } else if (mode == FileDialogMode::SelectFolders) {
    title = "Select Folders";
  }
  gtk_file_dialog_set_title(dialog, title);
  if (!prompt.empty()) gtk_file_dialog_set_accept_label(dialog, prompt.c_str());

  if (mode == FileDialogMode::SaveFile) {
    std::string name = suggested_name;
    // Mirror IFileDialog::SetDefaultExtension: a bare name gets the first type.
    if (!extensions.empty() && extensions.front() != "*" && name.find('.') == std::string::npos)
      name = (name.empty() ? "Untitled" : name) + extensions.front();
    if (!name.empty()) gtk_file_dialog_set_initial_name(dialog, name.c_str());
  }

  if (!extensions.empty() && !is_folder_mode) {
    GtkFileFilter* filter = gtk_file_filter_new();
    std::string label;
    for (const auto& ext : extensions) {
      gtk_file_filter_add_pattern(filter, CaseInsensitiveGlob(ext).c_str());
      label += (label.empty() ? "" : ", ") + (ext == "*" ? std::string("*") : "*" + ext);
    }
    gtk_file_filter_set_name(filter, label.c_str());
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

  GMainContext* context = g_main_context_default();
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
  result = paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
  return true;
}
#else
// GtkFileChooserNative goes through xdg-desktop-portal when GTK picks it
// (Flatpak, GTK_USE_PORTAL=1) and exports the parent's Wayland/X11 handle for
// it; otherwise it shows an in-process GtkFileChooserDialog transient for the
// parent toplevel.
bool FileDialog::Impl::Open() {
  if (!gdk_display_get_default() && !gtk_init_check(nullptr, nullptr)) {
    NATIVEAPI_LOG_ERROR("FileDialog", "Cannot open a GTK display");
    error = "Cannot open a GTK display";
    result = FileDialogResult::Failed;
    return false;
  }
  if (parent && !ParentToplevel(parent)) {
    error = "Invalid picker parent";
    result = FileDialogResult::Failed;
    return false;
  }
  const bool is_folder_mode =
      mode == FileDialogMode::SelectFolder || mode == FileDialogMode::SelectFolders;
  const bool is_multi_mode =
      mode == FileDialogMode::OpenFiles || mode == FileDialogMode::SelectFolders;
  GtkFileChooserAction action = GTK_FILE_CHOOSER_ACTION_OPEN;
  const char* accept = "_Open";
  const char* title = mode == FileDialogMode::OpenFiles ? "Open Files" : "Open File";
  if (mode == FileDialogMode::SaveFile) {
    action = GTK_FILE_CHOOSER_ACTION_SAVE;
    accept = "_Save";
    title = "Save File";
  } else if (is_folder_mode) {
    action = GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER;
    accept = "_Select";
    title = mode == FileDialogMode::SelectFolders ? "Select Folders" : "Select Folder";
  }
  GtkWindow* owner = ParentToplevel(parent);
  const char* accept_label = prompt.empty() ? accept : prompt.c_str();
  GtkFileChooserNative* dialog = gtk_file_chooser_native_new(title, owner, action, accept_label, "_Cancel");
  auto* chooser = GTK_FILE_CHOOSER(dialog);
  gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(dialog), TRUE);
  gtk_file_chooser_set_local_only(chooser, TRUE);
  gtk_file_chooser_set_select_multiple(chooser, is_multi_mode ? TRUE : FALSE);
  if (mode == FileDialogMode::SaveFile || is_folder_mode) {
    gtk_file_chooser_set_create_folders(chooser, can_create_directories ? TRUE : FALSE);
  }
  if (mode == FileDialogMode::SaveFile) {
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
    std::string name = suggested_name;
    // Mirror IFileDialog::SetDefaultExtension: a bare name gets the first type.
    if (!extensions.empty() && extensions.front() != "*" && name.find('.') == std::string::npos)
      name = (name.empty() ? "Untitled" : name) + extensions.front();
    if (!name.empty()) gtk_file_chooser_set_current_name(chooser, name.c_str());
  }
  if (!extensions.empty() && !is_folder_mode) {
    GtkFileFilter* filter = gtk_file_filter_new();
    std::string label;
    for (const auto& ext : extensions) {
      gtk_file_filter_add_pattern(filter, CaseInsensitiveGlob(ext).c_str());
      label += (label.empty() ? "" : ", ") + (ext == "*" ? std::string("*") : "*" + ext);
    }
    gtk_file_filter_set_name(filter, label.c_str());
    gtk_file_chooser_add_filter(chooser, filter);  // takes the floating ref
  }

  Session session;
  session.loop = g_main_loop_new(nullptr, FALSE);
  const gulong handler = g_signal_connect(dialog, "response", G_CALLBACK(OnResponse), &session);
  GMainContext* context = g_main_context_default();
  open = true;
  cancel = [dialog, &session, context] {
    if (!g_main_context_is_owner(context) || session.done) return false;
    // hide aborts the interaction without emitting "response".
    gtk_native_dialog_hide(GTK_NATIVE_DIALOG(dialog));
    session.response = GTK_RESPONSE_CANCEL;
    session.done = true;
    g_main_loop_quit(session.loop);
    return true;
  };
  gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));
  // Nested loop like gtk_native_dialog_run, but Close() can end it without a
  // response (run would keep waiting for one).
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
  result = paths.empty() ? FileDialogResult::Cancelled : FileDialogResult::Accepted;
  return true;
}
#endif
}  // namespace nativeapi
