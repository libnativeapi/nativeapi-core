// Tests for ShortcutManager::IsValidAccelerator().
//
// This validator gates every Register() call, so anything it rejects is
// unreachable no matter what the platform backends support. It used to be
// narrower than the backends in ways that silently removed working keys:
// "Return", "Esc", "Control" and "Command" were all parsed by macOS, Windows
// and Linux but refused here, and no punctuation key could be expressed at all
// (so Cmd+Comma -- the standard Preferences shortcut -- was unrepresentable).
//
// The validator is pure, so these cases run identically on every platform.
// Whether a given accelerator can actually be grabbed is a platform and
// runtime question and is not asserted here.

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../src/shortcut_manager.h"

namespace {

using namespace nativeapi;

int g_failures = 0;

void Check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << std::endl;
    ++g_failures;
  } else {
    std::cout << "  ok: " << what << std::endl;
  }
}

void ExpectValid(const std::string& accelerator) {
  Check(ShortcutManager::GetInstance().IsValidAccelerator(accelerator),
        "accepts \"" + accelerator + "\"");
}

void ExpectInvalid(const std::string& accelerator) {
  Check(!ShortcutManager::GetInstance().IsValidAccelerator(accelerator),
        "rejects \"" + accelerator + "\"");
}

// ---------------------------------------------------------------------------
// Modifiers
// ---------------------------------------------------------------------------

void TestModifierSpellings() {
  // Every spelling the platform parsers accept must pass validation too.
  for (const char* mod : {"Ctrl", "Control", "Alt", "Option", "Opt", "Shift", "Cmd", "Command",
                          "Super", "Meta", "Win", "Windows", "CmdOrCtrl", "CommandOrControl"}) {
    ExpectValid(std::string(mod) + "+A");
  }

  ExpectValid("Ctrl+Shift+Alt+Cmd+A");  // stacked
  ExpectValid("ctrl+shift+a");          // case-insensitive
  ExpectValid("Command + Option + K");  // optional whitespace around '+'
  ExpectValid("CapsLock+Shift+A");      // macOS-only modifier
  ExpectValid("Fn+F1");                 // macOS-only modifier
  ExpectInvalid("Hyper+A");             // unknown modifier
  ExpectInvalid("Opt");                 // lone modifier without key
}

// ---------------------------------------------------------------------------
// Keys
// ---------------------------------------------------------------------------

void TestLettersDigitsAndFunctionKeys() {
  ExpectValid("Ctrl+A");
  ExpectValid("Ctrl+z");
  ExpectValid("Ctrl+0");
  ExpectValid("Ctrl+9");

  ExpectValid("Ctrl+F1");
  ExpectValid("Ctrl+F9");
  ExpectValid("Ctrl+F10");
  ExpectValid("Ctrl+F12");
  ExpectValid("Ctrl+F24");
  ExpectInvalid("Ctrl+F0");
  ExpectInvalid("Ctrl+F25");
}

void TestNamedKeys() {
  for (const char* key : {"Space", "Tab", "Enter", "Return", "Escape", "Esc", "Backspace",
                          "Delete", "ForwardDelete", "DeleteForward", "Insert", "Help", "Home",
                          "End", "PageUp", "PageDown", "Up", "Down", "Left", "Right", "UpArrow",
                          "DownArrow", "LeftArrow", "RightArrow"}) {
    ExpectValid(std::string("Ctrl+") + key);
  }
}

void TestPunctuationKeys() {
  // By name...
  for (const char* key : {"Plus", "Minus", "Equal", "Comma", "Period", "Slash", "Backslash",
                          "Semicolon", "Quote", "LeftBracket", "RightBracket", "Grave",
                          "Backquote"}) {
    ExpectValid(std::string("Ctrl+") + key);
  }

  // ...and by the literal character each name stands for.
  for (const char* key : {",", ".", "/", "\\", ";", "'", "[", "]", "`", "=", "-"}) {
    ExpectValid(std::string("Ctrl+") + key);
  }

  // The motivating case: Preferences on macOS.
  ExpectValid("Cmd+Comma");
  ExpectValid("Cmd+,");
}

void TestKeypadKeys() {
  for (const char* key : {"Num0", "Num5", "Num9", "NumDec", "NumAdd", "NumSub", "NumMult",
                          "NumDiv", "NumEnter", "Keypad0", "Keypad5", "Keypad9", "KeypadDecimal",
                          "KeypadPlus", "KeypadMinus", "KeypadMultiply", "KeypadDivide",
                          "KeypadEnter"}) {
    ExpectValid(std::string("Ctrl+") + key);
  }
  ExpectValid("Command+Option+Return");
  ExpectValid("CmdOrCtrl+Escape");
  ExpectValid("Opt+UpArrow");
  ExpectValid("Win+KeypadEnter");
}

// ---------------------------------------------------------------------------
// Malformed input
// ---------------------------------------------------------------------------

void TestMalformedAccelerators() {
  ExpectValid("Ctrl+Shift+NativeKey0");
  ExpectValid("Alt+NativeKey175");
  ExpectValid("Ctrl+NativeKey269025043");
  ExpectValid("NativeKey4294967295");
  ExpectInvalid("NativeKey4294967296");
  ExpectInvalid("NativeKey999999999999999999999999");
  ExpectInvalid("NativeKey-1");
  ExpectInvalid("NativeKey");
  ExpectInvalid("NativeKey1x");
  ExpectInvalid("");
  ExpectInvalid("Ctrl+");        // modifier with no key
  ExpectInvalid("Ctrl++");       // '+' is spelled "Plus"
  ExpectInvalid("Invalid");      // unknown key name
  ExpectInvalid("Ctrl+A+B");     // two keys
  ExpectInvalid("Ctrl Shift A");  // wrong separator
}

}  // namespace

int main() {
  std::cout << "shortcut_accelerator_test" << std::endl;

  TestModifierSpellings();
  TestLettersDigitsAndFunctionKeys();
  TestNamedKeys();
  TestPunctuationKeys();
  TestKeypadKeys();
  TestMalformedAccelerators();

  if (g_failures > 0) {
    std::cerr << g_failures << " check(s) failed" << std::endl;
    return EXIT_FAILURE;
  }
  std::cout << "all checks passed" << std::endl;
  return EXIT_SUCCESS;
}
