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

}  // namespace

int main() {
  @autoreleasepool {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];

    auto window = std::make_shared<nativeapi::Window>();
    NSWindow* ns_window = (__bridge NSWindow*)window->GetNativeObject();
    Check(ns_window != nil, "window should have a native NSWindow");

    // No active editor initially.
    Check(!window->IsTextComposing(), "window with no focused editor should not be composing");

    NSTextView* editor_a = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 200, 80)];
    NSTextView* editor_b = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 90, 200, 80)];
    [ns_window.contentView addSubview:editor_a];
    [ns_window.contentView addSubview:editor_b];

    // Focus editor A without marked text.
    Check([ns_window makeFirstResponder:editor_a], "editor A should become first responder");
    Check(!window->IsTextComposing(), "focused editor without marked text should not be composing");

    // Start IME composition (marked text) on editor A.
    [editor_a setMarkedText:@"nihao"
              selectedRange:NSMakeRange(5, 0)
           replacementRange:NSMakeRange(NSNotFound, 0)];
    Check(window->IsTextComposing(), "marked text in focused editor should report composing");

    // Commit candidate text (simulating Return confirming candidate).
    [editor_a insertText:@"你好" replacementRange:NSMakeRange(NSNotFound, 0)];
    Check(!window->IsTextComposing(), "committing marked text should clear composing state");

    // Start composition again, then cancel via unmarkText.
    [editor_a setMarkedText:@"kanji"
              selectedRange:NSMakeRange(5, 0)
           replacementRange:NSMakeRange(NSNotFound, 0)];
    Check(window->IsTextComposing(), "second marked text session should report composing");
    [editor_a unmarkText];
    Check(!window->IsTextComposing(), "cancelling composition should clear composing state");

    // Switching editors must not carry stale composing state.
    [editor_a setMarkedText:@"temp"
              selectedRange:NSMakeRange(4, 0)
           replacementRange:NSMakeRange(NSNotFound, 0)];
    Check(window->IsTextComposing(), "editor A should be composing before switching");
    Check([ns_window makeFirstResponder:editor_b], "editor B should become first responder");
    Check(!window->IsTextComposing(), "switching to non-composing editor should return false");

    // Clearing first responder reports false.
    Check([ns_window makeFirstResponder:nil], "clearing first responder should succeed");
    Check(!window->IsTextComposing(), "window with nil first responder should return false");

    // C ABI parity check.
    native_window_t handle = native_window_create();
    Check(handle != 0, "C ABI window creation should succeed");
    Check(!native_window_is_text_composing(handle), "C ABI should return false initially");
    native_window_free(handle);
    Check(!native_window_is_text_composing(0), "C ABI null handle should return false");
  }

  std::printf("PASS: window_text_composing_macos_test\n");
  return 0;
}
