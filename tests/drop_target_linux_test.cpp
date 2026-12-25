// Linux DropTarget registration, GTK 4 formats ownership, and teardown checks.
#include "gtk_test_compat.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <vector>

#include "nativeapi.h"

namespace {

int failures = 0;

void Check(bool ok, const char* label) {
  std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
  if (!ok) {
    ++failures;
  }
}

#if GTK_MAJOR_VERSION >= 4
std::vector<GtkDropTargetAsync*> ListDropControllers(GtkWidget* widget) {
  std::vector<GtkDropTargetAsync*> result;
  GListModel* controllers = gtk_widget_observe_controllers(widget);
  const guint count = g_list_model_get_n_items(controllers);
  for (guint i = 0; i < count; ++i) {
    GObject* obj = G_OBJECT(g_list_model_get_item(controllers, i));
    if (GTK_IS_DROP_TARGET_ASYNC(obj)) {
      result.push_back(GTK_DROP_TARGET_ASYNC(obj));
    }
    g_object_unref(obj);
  }
  g_object_unref(controllers);
  return result;
}
#endif

}  // namespace

int main() {
  if (!GtkTestInit()) {
    return 77;
  }

#if GTK_MAJOR_VERSION >= 4
  GtkWidget* widget = gtk_window_new();
#else
  GtkWidget* widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
#endif
  g_object_ref_sink(widget);
  gtk_widget_realize(widget);

  auto window = std::make_shared<nativeapi::Window>(widget);
  auto target = std::make_shared<nativeapi::DropTarget>(window);

#if GTK_MAJOR_VERSION >= 4
  const auto initial_controllers = ListDropControllers(widget);
#endif

  int exited_count = 0;
  auto listener = target->AddListener<nativeapi::DropTargetExitedEvent>(
      [&](const nativeapi::DropTargetExitedEvent&) { ++exited_count; });

  Check(target->IsActive(), "DropTarget activates when a listener is added");

#if GTK_MAJOR_VERSION >= 4
  // Locate the newly installed GtkDropTargetAsync controller and match its
  // formats. Previously, an extra gdk_content_formats_unref() after
  // gtk_drop_target_async_new() (transfer-ownership="full") caused a
  // use-after-free SIGSEGV inside gdk_content_formats_match().
  GtkDropTargetAsync* controller = nullptr;
  for (GtkDropTargetAsync* c : ListDropControllers(widget)) {
    if (std::find(initial_controllers.begin(), initial_controllers.end(), c) ==
        initial_controllers.end()) {
      controller = c;
      break;
    }
  }

  Check(controller != nullptr, "GTK 4 installs GtkDropTargetAsync controller");
  if (controller) {
    GdkContentFormats* formats = gtk_drop_target_async_get_formats(controller);
    Check(formats != nullptr, "GTK 4 controller retains live GdkContentFormats");
    if (formats) {
      Check(gdk_content_formats_contain_mime_type(formats, "text/uri-list") != FALSE,
            "GTK 4 formats include text/uri-list");
      Check(gdk_content_formats_contain_mime_type(formats, "text/plain") != FALSE,
            "GTK 4 formats include text/plain");

      GdkContentFormatsBuilder* offer_builder = gdk_content_formats_builder_new();
      gdk_content_formats_builder_add_mime_type(offer_builder, "text/uri-list");
      GdkContentFormats* offer = gdk_content_formats_builder_free_to_formats(offer_builder);
      Check(gdk_content_formats_match(formats, offer) != FALSE,
            "GTK 4 gdk_content_formats_match succeeds without use-after-free");
      gdk_content_formats_unref(offer);
    }
  }
#else
  GtkTargetList* targets = gtk_drag_dest_get_target_list(widget);
  Check(targets != nullptr, "GTK 3 registers drag destination targets");
  if (targets) {
    guint info = 0;
    Check(gtk_target_list_find(targets, gdk_atom_intern_static_string("text/uri-list"), &info) !=
              FALSE,
          "GTK 3 targets include text/uri-list");
    Check(gtk_target_list_find(targets, gdk_atom_intern_static_string("text/plain"), &info) !=
              FALSE,
          "GTK 3 targets include text/plain");
  }
  // A drag-leave while no drag is hovering inside the window must not emit a
  // spurious DropTargetExitedEvent.
  g_signal_emit_by_name(widget, "drag-leave", nullptr, 0u);
  GtkTestPump();
  Check(exited_count == 0, "GTK 3 ignores stray drag-leave when not hovering");
#endif

  target->RemoveListener(listener);
  Check(!target->IsActive(), "DropTarget deactivates when the last listener is removed");

#if GTK_MAJOR_VERSION >= 4
  const auto after_controllers = ListDropControllers(widget);
  const bool still_attached =
      controller != nullptr &&
      std::find(after_controllers.begin(), after_controllers.end(), controller) !=
          after_controllers.end();
  Check(!still_attached, "GTK 4 removes GtkDropTargetAsync on unregister");
#else
  Check(gtk_drag_dest_get_target_list(widget) == nullptr,
        "GTK 3 unsets drag destination on unregister");
#endif

  target.reset();
  window.reset();
  GtkTestDestroyWindow(widget);
  g_object_unref(widget);
  GtkTestPump();
  return failures == 0 ? 0 : 1;
}
