#include "gtk_compat_linux.h"

#include <string>
#include <vector>

#include "../../drop_target_impl.h"
#include "../../foundation/log.h"

namespace nativeapi {
namespace {

GdkDragAction ToGdkAction(DragOperation operation) {
  switch (operation) {
    case DragOperation::Copy:
      return GDK_ACTION_COPY;
    case DragOperation::Move:
      return GDK_ACTION_MOVE;
    case DragOperation::Link:
      return GDK_ACTION_LINK;
    case DragOperation::None:
      break;
  }
  return static_cast<GdkDragAction>(0);
}

}  // namespace

#if NATIVEAPI_GTK4
struct DropTarget::Impl::Platform {
  explicit Platform(Impl* impl) : impl(impl) {}

  static unsigned SourceOperations(GdkDrop* drop) {
    const GdkDragAction actions = gdk_drop_get_actions(drop);
    unsigned result = 0;
    for (DragOperation operation :
         {DragOperation::Copy, DragOperation::Move, DragOperation::Link}) {
      if (actions & ToGdkAction(operation)) {
        result |= OperationBit(operation);
      }
    }
    return result;
  }

  static bool HasFiles(GdkDrop* drop) {
    GdkContentFormats* formats = gdk_drop_get_formats(drop);
    return formats && (gdk_content_formats_contain_gtype(formats, GDK_TYPE_FILE_LIST) ||
                       gdk_content_formats_contain_mime_type(formats, "text/uri-list"));
  }

  static bool HasText(GdkDrop* drop) {
    GdkContentFormats* formats = gdk_drop_get_formats(drop);
    return formats && (gdk_content_formats_contain_gtype(formats, G_TYPE_STRING) ||
                       gdk_content_formats_contain_mime_type(formats, "text/plain;charset=utf-8") ||
                       gdk_content_formats_contain_mime_type(formats, "text/plain"));
  }

  static GdkDragAction OnEnter(GtkDropTargetAsync*,
                               GdkDrop* drop,
                               double x,
                               double y,
                               gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    self->inside = true;
    const bool has_data = HasFiles(drop) || HasText(drop);
    const DragOperation operation =
        self->impl->Entered({x, y}, SourceOperations(drop), has_data);
    return ToGdkAction(operation);
  }

  static GdkDragAction OnMotion(GtkDropTargetAsync*,
                                GdkDrop* drop,
                                double x,
                                double y,
                                gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    const DragOperation operation = self->impl->Moved({x, y}, SourceOperations(drop));
    return ToGdkAction(operation);
  }

  static void OnLeave(GtkDropTargetAsync*, GdkDrop*, gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    if (self->inside) {
      self->inside = false;
      self->impl->Exited(self->impl->last_position);
    }
  }

  struct DropReadCtx {
    Platform* platform;
    Point position;
    DragOperation operation;
    GType gtype;
  };

  static void OnValueRead(GObject* source, GAsyncResult* res, gpointer user_data) {
    std::unique_ptr<DropReadCtx> ctx(static_cast<DropReadCtx*>(user_data));
    GdkDrop* drop = GDK_DROP(source);
    GError* err = nullptr;
    const GValue* value = gdk_drop_read_value_finish(drop, res, &err);
    std::vector<std::string> file_paths;
    std::string text;
    if (value) {
      if (ctx->gtype == GDK_TYPE_FILE_LIST && G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST)) {
        auto* list = static_cast<GdkFileList*>(g_value_get_boxed(value));
        if (list) {
          GSList* files = gdk_file_list_get_files(list);
          for (GSList* item = files; item; item = item->next) {
            if (auto* file = G_FILE(item->data)) {
              if (char* p = g_file_get_path(file)) {
                file_paths.emplace_back(p);
                g_free(p);
              }
            }
          }
          g_slist_free(files);
        }
      } else if (ctx->gtype == G_TYPE_STRING && G_VALUE_HOLDS_STRING(value)) {
        if (const char* s = g_value_get_string(value)) {
          text = s;
        }
      }
    }
    if (err) {
      NATIVEAPI_LOG_WARN("DropTarget", "gdk_drop_read_value_finish failed: " << err->message);
    }
    g_clear_error(&err);
    const bool ok = !file_paths.empty() || !text.empty();
    gdk_drop_finish(drop, ok ? ToGdkAction(ctx->operation) : static_cast<GdkDragAction>(0));
    if (ok) {
      ctx->platform->impl->Dropped(ctx->position, std::move(file_paths), std::move(text));
    } else {
      ctx->platform->impl->Exited(ctx->position);
    }
  }

  static gboolean OnDrop(GtkDropTargetAsync*,
                         GdkDrop* drop,
                         double x,
                         double y,
                         gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    self->inside = false;
    const Point pos{x, y};
    const bool has_files = HasFiles(drop);
    const bool has_text = HasText(drop);
    if (!self->impl->accepted || (!has_files && !has_text)) {
      self->impl->Exited(pos);
      gdk_drop_finish(drop, static_cast<GdkDragAction>(0));
      return FALSE;
    }
    const GType type = has_files ? GDK_TYPE_FILE_LIST : G_TYPE_STRING;
    auto* ctx = new DropReadCtx{self, pos, self->impl->operation, type};
    gdk_drop_read_value_async(drop, type, G_PRIORITY_DEFAULT, nullptr, &Platform::OnValueRead, ctx);
    return TRUE;
  }

  Impl* impl;
  GtkWidget* widget = nullptr;
  GtkDropTargetAsync* controller = nullptr;
  bool inside = false;
};

bool DropTarget::IsSupported() { return true; }

DropTarget::Impl::Impl(DropTarget* owner, std::shared_ptr<Window> window)
    : owner(owner),
      window(std::move(window)),
      window_id(this->window ? this->window->GetId() : 0),
      platform(std::make_unique<Platform>(this)) {}

DropTarget::Impl::~Impl() = default;

bool DropTarget::Impl::Register() {
  GtkWidget* widget = static_cast<GtkWidget*>(window->GetNativeObject());
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return false;
  }

  GdkContentFormatsBuilder* builder = gdk_content_formats_builder_new();
  gdk_content_formats_builder_add_gtype(builder, GDK_TYPE_FILE_LIST);
  gdk_content_formats_builder_add_gtype(builder, G_TYPE_STRING);
  gdk_content_formats_builder_add_mime_type(builder, "text/uri-list");
  gdk_content_formats_builder_add_mime_type(builder, "text/plain;charset=utf-8");
  gdk_content_formats_builder_add_mime_type(builder, "text/plain");
  GdkContentFormats* formats = gdk_content_formats_builder_free_to_formats(builder);

  GtkDropTargetAsync* target = gtk_drop_target_async_new(
      formats,
      static_cast<GdkDragAction>(GDK_ACTION_COPY | GDK_ACTION_MOVE | GDK_ACTION_LINK));
  gdk_content_formats_unref(formats);

  auto* p = platform.get();
  g_signal_connect(target, "drag-enter", G_CALLBACK(&Platform::OnEnter), p);
  g_signal_connect(target, "drag-motion", G_CALLBACK(&Platform::OnMotion), p);
  g_signal_connect(target, "drag-leave", G_CALLBACK(&Platform::OnLeave), p);
  g_signal_connect(target, "drop", G_CALLBACK(&Platform::OnDrop), p);

  g_object_ref(widget);
  p->widget = widget;
  p->controller = target;
  gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(target));
  return true;
}

void DropTarget::Impl::Unregister() {
  platform->inside = false;
  GtkWidget* widget = platform->widget;
  GtkDropTargetAsync* controller = platform->controller;
  platform->widget = nullptr;
  platform->controller = nullptr;
  if (!widget) {
    return;
  }
  if (controller) {
    gtk_widget_remove_controller(widget, GTK_EVENT_CONTROLLER(controller));
  }
  g_object_unref(widget);
}
#else
namespace {
enum TargetInfo : guint { kUriList = 0, kText = 1 };
}  // namespace

struct DropTarget::Impl::Platform {
  explicit Platform(Impl* impl) : impl(impl) {}

  static unsigned SourceOperations(GdkDragContext* context) {
    const GdkDragAction actions = gdk_drag_context_get_actions(context);
    unsigned result = 0;
    for (DragOperation operation :
         {DragOperation::Copy, DragOperation::Move, DragOperation::Link}) {
      if (actions & ToGdkAction(operation)) {
        result |= OperationBit(operation);
      }
    }
    return result;
  }

  static GdkAtom FindTarget(GtkWidget* widget, GdkDragContext* context) {
    // Prefer files over text when the source offers both.
    GtkTargetList* files = gtk_target_list_new(nullptr, 0);
    gtk_target_list_add_uri_targets(files, kUriList);
    GdkAtom target = gtk_drag_dest_find_target(widget, context, files);
    gtk_target_list_unref(files);
    if (target == GDK_NONE) {
      target = gtk_drag_dest_find_target(widget, context, nullptr);
    }
    return target;
  }

  void CancelPendingLeave() {
    if (leave_source_id != 0) {
      g_source_remove(leave_source_id);
      leave_source_id = 0;
    }
  }

  static gboolean OnMotion(GtkWidget* widget,
                           GdkDragContext* context,
                           gint x,
                           gint y,
                           guint time,
                           gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    // A leave followed by a motion is a drag moving between child widgets.
    self->CancelPendingLeave();
    const Point position{static_cast<double>(x), static_cast<double>(y)};
    DragOperation operation;
    if (!self->inside) {
      self->inside = true;
      const bool has_data = FindTarget(widget, context) != GDK_NONE;
      operation = self->impl->Entered(position, SourceOperations(context), has_data);
    } else {
      operation = self->impl->Moved(position, SourceOperations(context));
    }
    gdk_drag_status(context, ToGdkAction(operation), time);
    return TRUE;
  }

  static gboolean OnLeaveIdle(gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    self->leave_source_id = 0;
    self->inside = false;
    self->impl->Exited(self->impl->last_position);
    return G_SOURCE_REMOVE;
  }

  static void OnLeave(GtkWidget*, GdkDragContext*, guint, gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    // GTK also emits drag-leave right before drag-drop; only a leave that is
    // not followed by a drop in the same turn is an exit.
    if (self->leave_source_id == 0) {
      self->leave_source_id = g_idle_add(&OnLeaveIdle, self);
    }
  }

  static gboolean OnDrop(GtkWidget* widget,
                         GdkDragContext* context,
                         gint x,
                         gint y,
                         guint time,
                         gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    self->CancelPendingLeave();
    self->inside = false;
    const GdkAtom target = FindTarget(widget, context);
    if (!self->impl->accepted || target == GDK_NONE) {
      self->impl->Exited({static_cast<double>(x), static_cast<double>(y)});
      gtk_drag_finish(context, FALSE, FALSE, time);
      return TRUE;
    }
    self->drop_position = {static_cast<double>(x), static_cast<double>(y)};
    gtk_drag_get_data(widget, context, target, time);
    return TRUE;
  }

  static void OnDataReceived(GtkWidget*,
                             GdkDragContext* context,
                             gint,
                             gint,
                             GtkSelectionData* selection,
                             guint,
                             guint time,
                             gpointer user_data) {
    auto* self = static_cast<Platform*>(user_data);
    std::vector<std::string> file_paths;
    std::string text;
    if (gchar** uris = gtk_selection_data_get_uris(selection)) {
      for (gchar** uri = uris; *uri; ++uri) {
        if (gchar* path = g_filename_from_uri(*uri, nullptr, nullptr)) {
          file_paths.emplace_back(path);
          g_free(path);
        }
      }
      g_strfreev(uris);
    } else if (guchar* chars = gtk_selection_data_get_text(selection)) {
      text = reinterpret_cast<const char*>(chars);
      g_free(chars);
    }
    const bool ok = !file_paths.empty() || !text.empty();
    const bool move = self->impl->operation == DragOperation::Move;
    gtk_drag_finish(context, ok, ok && move, time);
    if (ok) {
      self->impl->Dropped(self->drop_position, std::move(file_paths), std::move(text));
    } else {
      self->impl->Exited(self->drop_position);
    }
  }

  Impl* impl;
  GtkWidget* widget = nullptr;
  std::vector<gulong> handler_ids;
  guint leave_source_id = 0;
  bool inside = false;
  Point drop_position{0, 0};
};

bool DropTarget::IsSupported() {
  return true;
}

DropTarget::Impl::Impl(DropTarget* owner, std::shared_ptr<Window> window)
    : owner(owner),
      window(std::move(window)),
      window_id(this->window ? this->window->GetId() : 0),
      platform(std::make_unique<Platform>(this)) {}

DropTarget::Impl::~Impl() = default;

bool DropTarget::Impl::Register() {
  GtkWidget* widget = static_cast<GtkWidget*>(window->GetNativeObject());
  if (!widget || !GTK_IS_WIDGET(widget)) {
    return false;
  }
  // No GTK_DEST_DEFAULT_* flags: acceptance depends on the offered operation,
  // which the handlers decide.
  gtk_drag_dest_set(widget, static_cast<GtkDestDefaults>(0), nullptr, 0,
                    static_cast<GdkDragAction>(GDK_ACTION_COPY | GDK_ACTION_MOVE |
                                               GDK_ACTION_LINK));
  gtk_drag_dest_add_uri_targets(widget);
  GtkTargetList* targets = gtk_drag_dest_get_target_list(widget);
  gtk_target_list_add_text_targets(targets, kText);

  g_object_ref(widget);
  platform->widget = widget;
  auto* p = platform.get();
  p->handler_ids = {
      g_signal_connect(widget, "drag-motion", G_CALLBACK(&Platform::OnMotion), p),
      g_signal_connect(widget, "drag-leave", G_CALLBACK(&Platform::OnLeave), p),
      g_signal_connect(widget, "drag-drop", G_CALLBACK(&Platform::OnDrop), p),
      g_signal_connect(widget, "drag-data-received", G_CALLBACK(&Platform::OnDataReceived), p),
  };
  return true;
}

void DropTarget::Impl::Unregister() {
  platform->CancelPendingLeave();
  platform->inside = false;
  GtkWidget* widget = platform->widget;
  platform->widget = nullptr;
  if (!widget) {
    return;
  }
  for (gulong id : platform->handler_ids) {
    g_signal_handler_disconnect(widget, id);
  }
  platform->handler_ids.clear();
  gtk_drag_dest_unset(widget);
  g_object_unref(widget);
}
#endif

}  // namespace nativeapi
