// Regression test for GTK 4 root content-view keyboard delivery:
// In GTK 4, key events propagate only from GtkWindow to gtk_window_get_focus().
// When a window has no focused child widget (e.g. a preview or utility window
// without text inputs), a GtkEventControllerKey attached to the unfocusable
// root GtkFixed never fires. Verify that the root content view attaches its
// capture-phase GtkEventControllerKey to the owning GtkWindow, delivers
// ViewKeyEvent when gtk_window_get_focus(window) == nullptr, respects event
// cancellation without breaking focused child TextField propagation, and
// detaches cleanly on listener removal and window teardown.

#include <gtk/gtk.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "../src/application.h"
#include "../src/foundation/dispatcher.h"
#include "../src/foundation/event_request.h"
#include "../src/view.h"
#include "../src/window.h"

using namespace nativeapi;

namespace {

void Require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

void PumpFor(int ms) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < deadline) {
    RunMainThreadLoopFor(10);
  }
}

std::vector<GtkEventController*> CaptureKeyControllersOn(GtkWidget* widget) {
  std::vector<GtkEventController*> out;
  if (!widget || !GTK_IS_WIDGET(widget))
    return out;
  GListModel* model = gtk_widget_observe_controllers(widget);
  if (!model)
    return out;
  const guint count = g_list_model_get_n_items(model);
  for (guint i = 0; i < count; ++i) {
    gpointer item = g_list_model_get_item(model, i);
    if (!item)
      continue;
    if (GTK_IS_EVENT_CONTROLLER_KEY(item) && gtk_event_controller_get_propagation_phase(
                                                 GTK_EVENT_CONTROLLER(item)) == GTK_PHASE_CAPTURE) {
      out.push_back(GTK_EVENT_CONTROLLER(item));
    }
    g_object_unref(item);
  }
  g_object_unref(model);
  return out;
}

GtkEventController* FindNewController(const std::vector<GtkEventController*>& before,
                                      const std::vector<GtkEventController*>& after) {
  for (GtkEventController* ctrl : after) {
    if (std::find(before.begin(), before.end(), ctrl) == before.end()) {
      return ctrl;
    }
  }
  return nullptr;
}

gboolean EmitKeyPressed(GtkEventController* controller, guint keyval, GdkModifierType state = {}) {
  gboolean handled = FALSE;
  g_signal_emit_by_name(controller, "key-pressed", keyval, guint{0}, state, &handled);
  return handled;
}

void EmitKeyReleased(GtkEventController* controller, guint keyval, GdkModifierType state = {}) {
  g_signal_emit_by_name(controller, "key-released", keyval, guint{0}, state);
}

}  // namespace

int main() {
  if (!gtk_init_check()) {
    std::cout << "SKIP GTK display unavailable\n";
    return 77;
  }

  Application::GetInstance();

  // 1. Unfocused root window (gtk_window_get_focus == nullptr):
  //    Root View attaches its capture-phase GtkEventControllerKey to GtkWindow,
  //    delivers Escape ViewKeyEvent, and detaches cleanly on RemoveListener.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("GTK4 root key unfocused test");
    window->SetBounds(Rectangle{80, 80, 360, 240});
    auto root = window->GetContentView();
    Require(root != nullptr, "create GTK4 root view");

    GtkWidget* gtk_win = static_cast<GtkWidget*>(window->GetNativeObject());
    GtkWidget* root_widget = static_cast<GtkWidget*>(root->GetNativeObject());
    Require(gtk_win != nullptr && GTK_IS_WINDOW(gtk_win), "window native object is GtkWindow");
    Require(root_widget != nullptr && GTK_IS_WIDGET(root_widget),
            "root native object is GtkWidget");

    window->Show();
    PumpFor(150);

    Require(gtk_window_get_focus(GTK_WINDOW(gtk_win)) == nullptr,
            "window without focusable controls has null GTK focus widget");

    const auto win_before = CaptureKeyControllersOn(gtk_win);
    const auto fixed_before = CaptureKeyControllersOn(root_widget);

    int esc_down = 0;
    int esc_up = 0;
    auto lid = root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      if (ev.GetKeyCode() == GDK_KEY_Escape) {
        if (ev.IsKeyDown()) {
          ++esc_down;
          if (ev.GetRequest() && ev.GetRequest()->IsCancelable()) {
            ev.GetRequest()->Cancel();
          }
        } else {
          ++esc_up;
        }
      }
    });

    const auto win_after = CaptureKeyControllersOn(gtk_win);
    const auto fixed_after = CaptureKeyControllersOn(root_widget);
    Require(win_after.size() == win_before.size() + 1,
            "root View attaches capture-phase GtkEventControllerKey to toplevel GtkWindow");
    Require(fixed_after.size() == fixed_before.size(),
            "root View does not attach key controller to unfocusable GtkFixed child");

    GtkEventController* root_key_ctrl = FindNewController(win_before, win_after);
    Require(root_key_ctrl != nullptr, "locate newly attached window key controller");

    const gboolean handled = EmitKeyPressed(root_key_ctrl, GDK_KEY_Escape);
    EmitKeyReleased(root_key_ctrl, GDK_KEY_Escape);
    Require(handled == TRUE, "cancelled Escape ViewKeyEvent returns TRUE from key-pressed");
    Require(esc_down == 1 && esc_up == 1,
            "unfocused root View receives Escape key-down and key-up via GtkWindow controller");

    root->RemoveListener(lid);
    const auto win_detached = CaptureKeyControllersOn(gtk_win);
    Require(win_detached.size() == win_before.size(),
            "removing root listener detaches GtkEventControllerKey from GtkWindow");

    window->Close();
    PumpFor(80);
  }

  // 2. Focused child TextField:
  //    Non-root child attaches its key controller to its own widget (not GtkWindow),
  //    non-cancelled root key-pressed returns FALSE so GTK continues propagation to
  //    the focused TextField, and cancelled key-pressed returns TRUE.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("GTK4 root key focused child test");
    window->SetBounds(Rectangle{100, 100, 420, 240});
    auto root = window->GetContentView();
    Require(root != nullptr, "create root view for child test");

    auto field = std::make_shared<TextField>();
    field->SetFrame(Rectangle{20, 20, 320, 36});
    root->AddSubview(field);

    GtkWidget* gtk_win = static_cast<GtkWidget*>(window->GetNativeObject());
    GtkWidget* field_widget = static_cast<GtkWidget*>(field->GetNativeObject());
    Require(field_widget != nullptr && GTK_IS_WIDGET(field_widget), "field widget valid");

    window->Show();
    field->Focus();
    PumpFor(150);

    const auto win_before = CaptureKeyControllersOn(gtk_win);
    int root_a = 0;
    int root_b = 0;
    auto root_lid = root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      if (!ev.IsKeyDown())
        return;
      if (ev.GetKeyCode() == GDK_KEY_a) {
        ++root_a;
      } else if (ev.GetKeyCode() == GDK_KEY_b) {
        ++root_b;
        if (ev.GetRequest() && ev.GetRequest()->IsCancelable()) {
          ev.GetRequest()->Cancel();
        }
      }
    });

    const auto win_after_root = CaptureKeyControllersOn(gtk_win);
    GtkEventController* root_key_ctrl = FindNewController(win_before, win_after_root);
    Require(root_key_ctrl != nullptr, "root controller attached to GtkWindow");

    const auto field_before = CaptureKeyControllersOn(field_widget);
    auto field_lid = field->AddListener<ViewKeyEvent>([](const ViewKeyEvent&) {});
    const auto win_after_field = CaptureKeyControllersOn(gtk_win);
    const auto field_after = CaptureKeyControllersOn(field_widget);
    Require(win_after_field.size() == win_after_root.size(),
            "child view does not attach its key controller to toplevel GtkWindow");
    Require(field_after.size() == field_before.size() + 1,
            "child view keeps its key controller on its own widget");

    Require(EmitKeyPressed(root_key_ctrl, GDK_KEY_a) == FALSE,
            "uncancelled key-pressed returns FALSE so focused TextField still receives input");
    Require(root_a == 1, "uncancelled key fires root listener exactly once");

    Require(EmitKeyPressed(root_key_ctrl, GDK_KEY_b) == TRUE,
            "cancelled key-pressed returns TRUE to stop propagation to focused TextField");
    Require(root_b == 1, "cancelled key fires root listener exactly once");

    field->RemoveListener(field_lid);
    root->RemoveListener(root_lid);
    window->Close();
    PumpFor(80);
  }

  // 3. Window teardown while root listener is active (and self-close inside callback)
  //    stays safe without use-after-free on weak-pointed GtkWindow / GtkEventController.
  {
    auto window = std::make_shared<Window>();
    window->SetTitle("GTK4 root key teardown test");
    window->SetBounds(Rectangle{120, 120, 320, 200});
    auto root = window->GetContentView();
    Require(root != nullptr, "create root view for teardown test");

    GtkWidget* gtk_win = static_cast<GtkWidget*>(window->GetNativeObject());
    window->Show();
    PumpFor(120);

    const auto win_before = CaptureKeyControllersOn(gtk_win);
    bool saw_escape = false;
    auto lid = root->AddListener<ViewKeyEvent>([&](const ViewKeyEvent& ev) {
      if (ev.IsKeyDown() && ev.GetKeyCode() == GDK_KEY_Escape) {
        saw_escape = true;
        if (ev.GetRequest() && ev.GetRequest()->IsCancelable()) {
          ev.GetRequest()->Cancel();
        }
        window->Close();
      }
    });
    const auto win_after = CaptureKeyControllersOn(gtk_win);
    GtkEventController* root_key_ctrl = FindNewController(win_before, win_after);
    Require(root_key_ctrl != nullptr, "locate controller for self-close test");

    EmitKeyPressed(root_key_ctrl, GDK_KEY_Escape);
    PumpFor(100);
    Require(saw_escape, "closing window inside root ViewKeyEvent callback succeeds");

    // Destroy Window before dropping root View so weak pointers are exercised.
    window.reset();
    PumpFor(80);
    root->RemoveListener(lid);
    root.reset();
    PumpFor(50);
  }

  std::cout << "PASS view_root_key_gtk4_linux_test\n";
  return 0;
}
