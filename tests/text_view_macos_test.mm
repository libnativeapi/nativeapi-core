#import <Cocoa/Cocoa.h>
#include "../src/application.h"
#include "../src/capi/view_c.h"
#include "../src/foundation/event_request.h"
#include "../src/view_impl.h"

using namespace nativeapi;
int main() {
  @autoreleasepool {
    Application::GetInstance();
    auto control = std::make_shared<TextView>("");
    control->SetFrame({0, 0, 180, 80});
    control->SetPlaceholder("Hint");
    control->SetAccessibilityIdentifier("editor");
    control->SetAccessibilityLabel("Editor");
    control->SetSubmitMode(TextViewSubmitMode::Return);
    NSScrollView* scroll = (__bridge NSScrollView*)control->GetNativeObject();
    NSTextView* view = (NSTextView*)scroll.documentView;
    if (![view.accessibilityIdentifier isEqual:@"editor"] ||
        ![view.accessibilityPlaceholderValue isEqual:@"Hint"] ||
        ![view.accessibilityLabel isEqual:@"Editor"])
      return 1;
    auto& state = *ViewInternal::Of(*control).editor;
    int submits = 0, pastes = 0;
    control->AddListener<TextViewSubmittedEvent>([&](const auto&) { ++submits; });
    control->AddListener<TextViewPasteRequestedEvent>([&](const auto& e) {
      ++pastes;
      e.GetRequest()->Cancel();
    });
    [view setMarkedText:@"に"
           selectedRange:NSMakeRange(1, 0)
        replacementRange:NSMakeRange(NSNotFound, 0)];
    if (!control->IsComposing() || state.Submit(false, false) || submits)
      return 2;
    [view unmarkText];
    if (control->IsComposing() || !state.Submit(false, false) || submits != 1)
      return 3;
    control->SetText("abc");
    [view paste:nil];
    if (pastes != 1 || control->GetText() != "abc")
      return 4;
    control->SetEditable(false);
    control->SelectAll();
    if (view.selectedRange.length != 3 || view.editable)
      return 5;
    auto handle = native_text_view_create("handle");
    if (!handle || !native_view_get_id(handle))
      return 6;
    native_text_view_free(handle);
  }
}
