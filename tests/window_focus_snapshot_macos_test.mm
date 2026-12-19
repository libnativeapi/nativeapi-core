#import <Cocoa/Cocoa.h>

#include <cstdio>
#include <cstdlib>
#include <memory>

#include "../src/capi/window_c.h"
#include "../src/window.h"

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
  }
}

bool IsFieldFocused(NSWindow* window, NSTextField* field) {
  NSResponder* first = [window firstResponder];
  if (first == field) {
    return true;
  }
  if ([first isKindOfClass:[NSTextView class]] && [(NSTextView*)first isFieldEditor]) {
    return static_cast<id>([(NSTextView*)first delegate]) == static_cast<id>(field);
  }
  return false;
}

}  // namespace

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto window1 = std::make_shared<nativeapi::Window>();
    NSWindow* ns_win1 = (__bridge NSWindow*)window1->GetNativeObject();
    Check(ns_win1 != nil, "window1 should have NSWindow");

    auto window2 = std::make_shared<nativeapi::Window>();
    NSWindow* ns_win2 = (__bridge NSWindow*)window2->GetNativeObject();
    Check(ns_win2 != nil, "window2 should have NSWindow");

    // No focused control initially.
    Check(window1->SaveFocus() == 0, "SaveFocus without focused control should return 0");

    NSTextField* field_a = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 180, 24)];
    NSTextView* editor_b = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 30, 180, 60)];
    NSTextField* field_other = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 180, 24)];
    [ns_win1.contentView addSubview:field_a];
    [ns_win1.contentView addSubview:editor_b];
    [ns_win2.contentView addSubview:field_other];

    // Focus field in window2 to verify window1 operations do not disturb window2.
    Check([ns_win2 makeFirstResponder:field_other], "window2 field should become first responder");
    Check(IsFieldFocused(ns_win2, field_other), "window2 field should be focused");

    // 1. Save, clear, and restore NSTextField (unwrapping shared field editor).
    Check([ns_win1 makeFirstResponder:field_a], "field_a should become first responder");
    Check(IsFieldFocused(ns_win1, field_a), "field_a should be focused before save");
    nativeapi::WindowFocusId tok_a = window1->SaveFocus();
    Check(tok_a != 0, "SaveFocus on field_a should return non-zero token");

    window1->ClearFocus();
    Check(!IsFieldFocused(ns_win1, field_a), "ClearFocus should remove focus from field_a");
    Check(IsFieldFocused(ns_win2, field_other), "window2 focus should remain unaffected");

    Check(window1->RestoreFocus(tok_a), "RestoreFocus should restore field_a");
    Check(IsFieldFocused(ns_win1, field_a), "field_a should be focused after restore");
    Check(!window1->RestoreFocus(tok_a), "reusing consumed token should return false");

    // 2. Nested dialog LIFO restoration: field_a -> editor_b -> clear -> restore B -> restore A.
    nativeapi::WindowFocusId outer = window1->SaveFocus();
    Check(outer != 0, "outer SaveFocus should succeed");
    window1->ClearFocus();

    Check([ns_win1 makeFirstResponder:editor_b], "editor_b should become first responder");
    nativeapi::WindowFocusId inner = window1->SaveFocus();
    Check(inner != 0 && inner != outer, "inner SaveFocus should return distinct token");
    window1->ClearFocus();
    Check([ns_win1 firstResponder] != editor_b, "editor_b should not be focused after ClearFocus");

    Check(window1->RestoreFocus(inner), "inner RestoreFocus should restore editor_b");
    Check([ns_win1 firstResponder] == editor_b, "editor_b should be first responder");

    Check(window1->RestoreFocus(outer), "outer RestoreFocus should restore field_a");
    Check(IsFieldFocused(ns_win1, field_a), "field_a should be focused after outer restore");

    // 3. Removed control safely fails restoration.
    NSTextField* field_c = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 100, 180, 24)];
    [ns_win1.contentView addSubview:field_c];
    Check([ns_win1 makeFirstResponder:field_c], "field_c should become first responder");
    nativeapi::WindowFocusId tok_c = window1->SaveFocus();
    Check(tok_c != 0, "SaveFocus on field_c should succeed");
    window1->ClearFocus();
    [field_c removeFromSuperview];
    Check(!window1->RestoreFocus(tok_c), "RestoreFocus on removed control should return false");

    // 4. Disabled control safely fails restoration.
    NSTextField* field_d = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 130, 180, 24)];
    [ns_win1.contentView addSubview:field_d];
    Check([ns_win1 makeFirstResponder:field_d], "field_d should become first responder");
    nativeapi::WindowFocusId tok_d = window1->SaveFocus();
    Check(tok_d != 0, "SaveFocus on field_d should succeed");
    window1->ClearFocus();
    field_d.enabled = NO;
    Check(!window1->RestoreFocus(tok_d), "RestoreFocus on disabled control should return false");

    // 5. DiscardSavedFocus removes snapshot without restoring.
    Check([ns_win1 makeFirstResponder:editor_b], "editor_b should become first responder");
    nativeapi::WindowFocusId tok_discard = window1->SaveFocus();
    Check(tok_discard != 0, "SaveFocus before discard should succeed");
    window1->ClearFocus();
    Check(window1->DiscardSavedFocus(tok_discard), "DiscardSavedFocus should return true");
    Check(!window1->DiscardSavedFocus(tok_discard), "second DiscardSavedFocus should return false");
    Check(!window1->RestoreFocus(tok_discard), "RestoreFocus after discard should return false");

    // 6. Closed window safely abandons restoration and refuses new saves.
    auto temp_win = std::make_shared<nativeapi::Window>();
    NSWindow* temp_ns = (__bridge NSWindow*)temp_win->GetNativeObject();
    NSTextField* temp_field = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 180, 24)];
    [temp_ns.contentView addSubview:temp_field];
    Check([temp_ns makeFirstResponder:temp_field], "temp_field should become first responder");
    nativeapi::WindowFocusId tok_closed = temp_win->SaveFocus();
    Check(tok_closed != 0, "SaveFocus before close should succeed");
    [temp_ns close];
    Check(!temp_win->RestoreFocus(tok_closed), "RestoreFocus on closed window should return false");
    Check(temp_win->SaveFocus() == 0, "SaveFocus on closed window should return 0");

    // 7. C ABI parity check.
    native_window_t c_win = native_window_create();
    Check(c_win != 0, "C ABI window creation should succeed");
    Check(native_window_save_focus(c_win) == 0, "C ABI SaveFocus with no focus should return 0");
    native_window_clear_focus(c_win);
    Check(!native_window_restore_focus(c_win, 0), "C ABI RestoreFocus(0) should return false");
    Check(!native_window_discard_saved_focus(c_win, 0),
          "C ABI DiscardSavedFocus(0) should return false");
    native_window_free(c_win);
  }

  std::printf("PASS: window_focus_snapshot_macos_test\n");
  return 0;
}
