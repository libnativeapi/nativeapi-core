#include <iostream>
#include <memory>
#include <stdexcept>

#include "../src/application.h"
#include "../src/capi/view_c.h"
#include "../src/view.h"
#include "../src/view_impl.h"
#include "../src/window.h"

#if defined(__linux__) && !defined(__ANDROID__)
#include "gtk_test_compat.h"
#endif

namespace {

void Check(bool value, const char* message) {
  if (!value)
    throw std::runtime_error(message);
}

}  // namespace

int main(int argc, char** argv) {
  try {
    using namespace nativeapi;

#if defined(__linux__) && !defined(__ANDROID__)
    if (!GtkTestInit(&argc, &argv)) {
      return 77;
    }
#else
    (void)argc;
    (void)argv;
#endif
    Application::GetInstance();

    if (!View::IsSupported()) {
      return 77;
    }

    auto window = std::make_shared<Window>();
    window->SetContentSize({400, 300});
    auto root = window->GetContentView();
    Check(root != nullptr, "GetContentView returned null");
    Check(root->GetCursor() == ViewCursor::Inherit, "root default cursor should be Inherit");

    // Nested views: outer (ResizeHorizontal) -> inner (ResizeVertical) -> leaf (Inherit).
    auto outer = std::make_shared<View>();
    outer->SetFrame({0, 0, 400, 300});
    outer->SetCursor(ViewCursor::ResizeHorizontal);
    Check(outer->GetCursor() == ViewCursor::ResizeHorizontal, "outer cursor mismatch");

    auto inner = std::make_shared<View>();
    inner->SetFrame({40, 40, 200, 150});
    inner->SetCursor(ViewCursor::ResizeVertical);
    Check(inner->GetCursor() == ViewCursor::ResizeVertical, "inner cursor mismatch");

    auto leaf = std::make_shared<View>();
    leaf->SetFrame({10, 10, 80, 60});
    Check(leaf->GetCursor() == ViewCursor::Inherit, "leaf default cursor should be Inherit");

    outer->AddSubview(inner);
    inner->AddSubview(leaf);
    root->AddSubview(outer);

    // Effective cursor inheritance across nested regions.
    Check(ViewInternal::Of(*root).EffectiveCursor() == ViewCursor::Inherit,
          "root effective cursor should be Inherit");
    Check(ViewInternal::Of(*outer).EffectiveCursor() == ViewCursor::ResizeHorizontal,
          "outer effective cursor should be ResizeHorizontal");
    Check(ViewInternal::Of(*inner).EffectiveCursor() == ViewCursor::ResizeVertical,
          "inner effective cursor should be ResizeVertical");
    Check(ViewInternal::Of(*leaf).EffectiveCursor() == ViewCursor::ResizeVertical,
          "leaf should inherit inner's ResizeVertical cursor");

    // Restoring inner to Inherit falls back to outer's ResizeHorizontal.
    inner->SetCursor(ViewCursor::Inherit);
    Check(inner->GetCursor() == ViewCursor::Inherit, "inner cursor restore failed");
    Check(ViewInternal::Of(*inner).EffectiveCursor() == ViewCursor::ResizeHorizontal,
          "inner should inherit outer's ResizeHorizontal after restore");
    Check(ViewInternal::Of(*leaf).EffectiveCursor() == ViewCursor::ResizeHorizontal,
          "leaf should inherit outer's ResizeHorizontal after inner restore");

    // Explicit Default overrides ancestor's ResizeHorizontal.
    inner->SetCursor(ViewCursor::Default);
    Check(ViewInternal::Of(*inner).EffectiveCursor() == ViewCursor::Default,
          "Default cursor should override ancestor");

    // Exercise every cursor value.
    const ViewCursor all_cursors[] = {
        ViewCursor::Inherit,          ViewCursor::Default,    ViewCursor::Pointer,
        ViewCursor::Text,             ViewCursor::Crosshair,  ViewCursor::Grab,
        ViewCursor::Grabbing,         ViewCursor::ResizeHorizontal,
        ViewCursor::ResizeVertical,   ViewCursor::NotAllowed,
    };
    for (ViewCursor c : all_cursors) {
      inner->SetCursor(c);
      Check(inner->GetCursor() == c, "SetCursor/GetCursor round-trip failed");
    }

    // Exercise controls (Button, TextField, Label) and root view cursor tracking.
    auto button = std::make_shared<Button>("Resize");
    button->SetFrame({10, 220, 100, 32});
    button->SetCursor(ViewCursor::Pointer);
    Check(button->GetCursor() == ViewCursor::Pointer, "button cursor mismatch");
    root->AddSubview(button);
    button->SetCursor(ViewCursor::Inherit);
    Check(button->GetCursor() == ViewCursor::Inherit, "button cursor restore failed");

    auto field = std::make_shared<TextField>("Hello");
    field->SetFrame({120, 220, 140, 28});
    field->SetCursor(ViewCursor::Text);
    Check(field->GetCursor() == ViewCursor::Text, "field cursor mismatch");
    root->AddSubview(field);
    field->SetSecure(true);  // Triggers ReplaceView on macOS; cursor must survive.
    Check(field->GetCursor() == ViewCursor::Text, "field cursor lost after ReplaceView");

    // Lifecycle cleanup: hide, hit-test toggle, detach while configured, destroy, and close window.
    inner->SetCursor(ViewCursor::ResizeHorizontal);
    inner->SetVisible(false);
    inner->SetVisible(true);
    inner->SetHitTestVisible(false);
    inner->SetHitTestVisible(true);
    Check(outer->RemoveSubview(inner), "RemoveSubview(inner) failed");
    Check(ViewInternal::Of(*inner).EffectiveCursor() == ViewCursor::ResizeHorizontal,
          "detached inner keeps its own cursor value");
    inner.reset();

    // C ABI smoke test.
    native_view_t c_view = native_view_create();
    Check(c_view != 0, "native_view_create failed");
    Check(native_view_get_cursor(c_view) == NATIVE_VIEW_CURSOR_INHERIT,
          "C ABI default cursor mismatch");
    native_view_set_cursor(c_view, NATIVE_VIEW_CURSOR_RESIZE_HORIZONTAL);
    Check(native_view_get_cursor(c_view) == NATIVE_VIEW_CURSOR_RESIZE_HORIZONTAL,
          "C ABI ResizeHorizontal mismatch");
    native_view_set_cursor(c_view, NATIVE_VIEW_CURSOR_RESIZE_VERTICAL);
    Check(native_view_get_cursor(c_view) == NATIVE_VIEW_CURSOR_RESIZE_VERTICAL,
          "C ABI ResizeVertical mismatch");
    native_view_set_cursor(c_view, NATIVE_VIEW_CURSOR_INHERIT);
    Check(native_view_get_cursor(c_view) == NATIVE_VIEW_CURSOR_INHERIT,
          "C ABI restore to Inherit mismatch");
    native_view_free(c_view);

    window->Close();
    window.reset();

    std::cout << "PASS\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "FAIL: " << e.what() << "\n";
    return 1;
  }
}
