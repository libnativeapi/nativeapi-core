#import <Cocoa/Cocoa.h>
#include "../src/application.h"
#include "../src/menu.h"

using namespace nativeapi;

#define CHECK(test)                                            \
  do {                                                         \
    if (!(test)) {                                             \
      fprintf(stderr, "Failure at %d: %s\n", __LINE__, #test); \
      return 1;                                                \
    }                                                          \
  } while (0)

int main() {
  @autoreleasepool {
    auto& app = Application::GetInstance();
    auto root = std::make_shared<Menu>();
    auto appMenu = std::make_shared<Menu>();
    auto appItem = std::make_shared<MenuItem>("App", MenuItemType::Submenu);
    appItem->SetSubmenu(appMenu);
    root->AddItem(appItem);
    auto edit = std::make_shared<Menu>();
    auto title = std::make_shared<MenuItem>("Edit", MenuItemType::Submenu);
    title->SetSubmenu(edit);
    root->AddItem(title);
    auto item = std::make_shared<MenuItem>("Copy", MenuItemType::Normal);
    edit->AddItem(item);
    CHECK(app.SetMenuBar(root));
    NSMenuItem* action = (__bridge NSMenuItem*)item->GetNativeObject();
    CHECK(item->SetRole(MenuItemRole::Copy));
    CHECK(!action.target && action.action == @selector(copy:) &&
          [action.keyEquivalent isEqual:@"c"]);
    CHECK(item->SetRole(MenuItemRole::Find));
    CHECK(action.action == @selector(performTextFinderAction:) &&
          action.tag == NSTextFinderActionShowFindInterface);
    CHECK(item->SetRole(MenuItemRole::FindAndReplace));
    CHECK(action.action == @selector(performTextFinderAction:) &&
          action.tag == NSTextFinderActionShowReplaceInterface &&
          [action.keyEquivalent isEqual:@"f"] &&
          action.keyEquivalentModifierMask ==
              (NSEventModifierFlagCommand | NSEventModifierFlagOption));
    CHECK(item->SetRole(MenuItemRole::JumpToSelection));
    CHECK(action.action == @selector(centerSelectionInVisibleArea:) &&
          [action.keyEquivalent isEqual:@"j"] &&
          action.keyEquivalentModifierMask == NSEventModifierFlagCommand);
    struct ExpectedRole {
      MenuItemRole role;
      SEL selector;
    };
    const ExpectedRole text_roles[] = {
        {MenuItemRole::CheckGrammarWithSpelling, @selector(toggleGrammarChecking:)},
        {MenuItemRole::CorrectSpellingAutomatically, @selector(toggleAutomaticSpellingCorrection:)},
        {MenuItemRole::ShowSubstitutions, @selector(orderFrontSubstitutionsPanel:)},
        {MenuItemRole::SmartCopyPaste, @selector(toggleSmartInsertDelete:)},
        {MenuItemRole::SmartQuotes, @selector(toggleAutomaticQuoteSubstitution:)},
        {MenuItemRole::SmartDashes, @selector(toggleAutomaticDashSubstitution:)},
        {MenuItemRole::SmartLinks, @selector(toggleAutomaticLinkDetection:)},
        {MenuItemRole::DataDetectors, @selector(toggleAutomaticDataDetection:)},
        {MenuItemRole::TextReplacement, @selector(toggleAutomaticTextReplacement:)},
        {MenuItemRole::Uppercase, @selector(uppercaseWord:)},
        {MenuItemRole::Lowercase, @selector(lowercaseWord:)},
        {MenuItemRole::Capitalize, @selector(capitalizeWord:)},
        {MenuItemRole::StartSpeaking, @selector(startSpeaking:)},
        {MenuItemRole::StopSpeaking, @selector(stopSpeaking:)},
    };
    for (const auto& entry : text_roles) {
      CHECK(item->SetRole(entry.role));
      CHECK(item->GetRole() == entry.role && !action.target && action.action == entry.selector &&
            action.tag == 0);
    }
    CHECK(item->SetRole(MenuItemRole::SelectAll));
    // Route the menu action to an actual text responder without keyboard input.
    NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 240, 120)
                                                   styleMask:NSWindowStyleMaskTitled
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.releasedWhenClosed = NO;
    NSTextView* editor = [[NSTextView alloc] initWithFrame:window.contentView.bounds];
    editor.string = @"test";
    window.contentView = editor;
    CHECK([window makeFirstResponder:editor]);
    CHECK([NSApp sendAction:action.action to:window.firstResponder from:action]);
    CHECK(editor.selectedRange.length == editor.string.length);
    [window close];

    CHECK(item->SetRole(MenuItemRole::None) && action.target);
    bool allow = false;
    MenuItemState desired_state = MenuItemState::Unchecked;
    int clicks = 0;
    int menu_validations = 0;
    edit->AddListener<MenuItemValidatingEvent>([&](const auto& e) {
      if (e.GetItemId() == item->GetId()) {
        ++menu_validations;
      }
    });
    item->AddListener<MenuItemValidatingEvent>([&](const auto& e) {
      if (item->GetId() == e.GetItemId()) {
        item->SetEnabled(allow);
        item->SetState(desired_state);
      }
    });
    item->AddListener<MenuItemClickedEvent>([&](const auto&) { ++clicks; });
    [action.menu update];
    CHECK(!action.enabled && action.state == NSControlStateValueOff && menu_validations >= 1);
    allow = true;
    desired_state = MenuItemState::Checked;
    [action.menu update];
    CHECK(action.enabled && action.state == NSControlStateValueOn &&
          item->GetState() == MenuItemState::Checked);
    desired_state = MenuItemState::Mixed;
    [action.menu update];
    CHECK(action.state == NSControlStateValueMixed && item->GetState() == MenuItemState::Mixed);
    allow = false;
    [NSApp sendAction:action.action to:action.target from:action];
    CHECK(clicks == 0);
    allow = true;
    desired_state = MenuItemState::Unchecked;
    [action.menu update];
    CHECK(action.state == NSControlStateValueOff);
    [NSApp sendAction:action.action to:action.target from:action];
    CHECK(clicks == 1);

    auto special = std::make_shared<MenuItem>("Services", MenuItemType::Submenu);
    auto sub = std::make_shared<Menu>();
    appMenu->AddItem(special);
    CHECK(special->SetRole(MenuItemRole::Services));
    special->SetSubmenu(sub);
    NSMenu* native = (__bridge NSMenu*)sub->GetNativeObject();
    CHECK(NSApp.servicesMenu == native);
    special->SetSubmenu(nullptr);
    CHECK(!special->GetSubmenu());
    auto windows = std::make_shared<MenuItem>("Window", MenuItemType::Submenu);
    auto list = std::make_shared<Menu>();
    windows->SetSubmenu(list);
    root->AddItem(windows);
    CHECK(windows->SetRole(MenuItemRole::Windows));
    NSMenu* windowMenu = (__bridge NSMenu*)list->GetNativeObject();
    CHECK(NSApp.windowsMenu == windowMenu);
    bool changed = windows->SetRole(MenuItemRole::Help);
    CHECK(changed ? NSApp.windowsMenu != windowMenu : windows->GetRole() == MenuItemRole::Windows);
    auto help = std::make_shared<MenuItem>("Help", MenuItemType::Submenu);
    root->AddItem(help);
    CHECK(help->SetRole(MenuItemRole::Help));
    auto helpMenu = std::make_shared<Menu>();
    help->SetSubmenu(helpMenu);
    native = (__bridge NSMenu*)helpMenu->GetNativeObject();
    CHECK(NSApp.helpMenu == native);
    help->SetSubmenu(nullptr);
    CHECK(NSApp.helpMenu != native);
  }
}
