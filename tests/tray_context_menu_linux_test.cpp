// Run in a private X11/Wayland display; no synthetic input is sent.
#include "nativeapi.h"
#include "gtk_test_compat.h"
#if GTK_MAJOR_VERSION < 4
#include <gdk/gdkx.h>
#undef None
#endif
#include <cstdlib>
#include <chrono>
#include <string>
#include <thread>
#include <iostream>
#include <vector>
using namespace nativeapi;
static void Check(bool ok, const char* name) {
  std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
  if (!ok) std::exit(1);
}
struct DbusMenuNode {
  int id = 0;
  std::string label;
  bool is_separator = false;
  bool is_submenu = false;
  std::vector<DbusMenuNode> children;
};
static DbusMenuNode ParseLayoutNode(GVariant* node) {
  DbusMenuNode result;
  GVariant* props = nullptr;
  GVariant* children = nullptr;
  g_variant_get(node, "(i@a{sv}@av)", &result.id, &props, &children);
  const gchar* label = nullptr;
  if (g_variant_lookup(props, "label", "&s", &label) && label) result.label = label;
  const gchar* type = nullptr;
  if (g_variant_lookup(props, "type", "&s", &type) && type &&
      std::string(type) == "separator") {
    result.is_separator = true;
  }
  const gchar* display = nullptr;
  if (g_variant_lookup(props, "children-display", "&s", &display) && display &&
      std::string(display) == "submenu") {
    result.is_submenu = true;
  }
  GVariantIter iter;
  g_variant_iter_init(&iter, children);
  GVariant* child_var = nullptr;
  while (g_variant_iter_loop(&iter, "v", &child_var)) {
    result.children.push_back(ParseLayoutNode(child_var));
  }
  g_variant_unref(props);
  g_variant_unref(children);
  return result;
}
static void CollectIds(const DbusMenuNode& node, std::vector<int>& out) {
  if (node.id != 0) out.push_back(node.id);
  for (const auto& child : node.children) CollectIds(child, out);
}
static GVariant* MakeIntArray(const std::vector<int>& values) {
  GVariantBuilder builder;
  g_variant_builder_init(&builder, G_VARIANT_TYPE("ai"));
  for (int value : values) g_variant_builder_add(&builder, "i", value);
  return g_variant_builder_end(&builder);
}
static GVariant* MakeEmptyStringArray() {
  GVariantBuilder builder;
  g_variant_builder_init(&builder, G_VARIANT_TYPE("as"));
  return g_variant_builder_end(&builder);
}
static GVariant* Call(TrayIcon& tray, const char* path, const char* interface,
                      const char* method, GVariant* parameters) {
  auto* client = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  auto* connection = static_cast<GDBusConnection*>(tray.GetNativeObject());
  struct Result { bool done = false; GVariant* reply = nullptr; } result;
  g_dbus_connection_call(client, g_dbus_connection_get_unique_name(connection), path,
      interface, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NONE, 3000, nullptr,
      [](GObject* source, GAsyncResult* async, gpointer data) {
        auto* result = static_cast<Result*>(data);
        result->reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), async, nullptr);
        result->done = true;
      }, &result);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
  while (!result.done && std::chrono::steady_clock::now() < deadline) {
    g_main_context_iteration(nullptr, FALSE);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  Check(result.done && result.reply, "D-Bus call completed");
  g_object_unref(client);
  return result.reply;
}
static void CheckExport(TrayIcon& tray, ContextMenuTrigger trigger, bool exposed, bool item_is_menu) {
  tray.SetContextMenuTrigger(trigger);
  for (const char* name : {"Menu", "ItemIsMenu"}) {
    auto* reply = Call(tray, "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get",
                       g_variant_new("(ss)", "org.kde.StatusNotifierItem", name));
    GVariant* value = nullptr;
    g_variant_get(reply, "(v)", &value);
    Check(std::string(name) == "Menu"
              ? std::string(g_variant_get_string(value, nullptr)) ==
                    (exposed ? "/StatusNotifierItem/Menu" : "/NO_DBUSMENU")
              : bool(g_variant_get_boolean(value)) == item_is_menu,
          "trigger preserves host menu policy");
    g_variant_unref(value);
    g_variant_unref(reply);
  }
}
int main(int argc, char** argv) {
  if (!g_getenv("NATIVEAPI_TEST_PRIVATE_DISPLAY")) return 77;
  if (!GtkTestInit(&argc, &argv)) return 77;
  auto tray = std::make_unique<TrayIcon>();
  Check(!tray->OpenContextMenu(), "no menu returns false");
  auto menu = std::make_shared<Menu>();
  auto item = std::make_shared<MenuItem>("Item", MenuItemType::Normal);
  menu->AddItem(item);
#if GTK_MAJOR_VERSION < 4
  auto* widget = static_cast<GtkWidget*>(menu->GetNativeObject());
#endif
  int opened = 0, closed = 0, clicked = 0;
  menu->AddListener<MenuOpenedEvent>([&](const auto&) { ++opened; });
  menu->AddListener<MenuClosedEvent>([&](const auto&) { ++closed; });
  item->AddListener<MenuItemClickedEvent>([&](const auto&) { ++clicked; });
  tray->SetContextMenu(menu);
  CheckExport(*tray, ContextMenuTrigger::None, false, false);
  CheckExport(*tray, ContextMenuTrigger::DoubleClicked, false, false);
  CheckExport(*tray, ContextMenuTrigger::Clicked, true, true);
  CheckExport(*tray, ContextMenuTrigger::RightClicked, true, false);
  // Host-rendered menu events retain their existing delivery and close limitation.
  auto host_event = [&](const char* event) {
    g_variant_unref(Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu", "Event",
                        g_variant_new("(isvu)", 0, event, g_variant_new_int32(0), 0u)));
  };
  host_event("opened");
  Check(opened == 1 && !tray->CloseContextMenu(), "host menu reports open but cannot be dismissed via SNI");
  host_event("closed");
  Check(closed == 1 && tray->CloseContextMenu(), "host menu closed event retained");
  opened = closed = 0;

  // Regression: replacing, clearing, or mutating a menu must not leave stale
  // widget pointers in the dbusmenu item table.
  {
    tray->SetContextMenuTrigger(ContextMenuTrigger::Clicked);
    auto old_menu = std::make_shared<Menu>();
    auto old_first = std::make_shared<MenuItem>("Old First", MenuItemType::Normal);
    auto old_toggle = std::make_shared<MenuItem>("Old Toggle", MenuItemType::Checkbox);
    old_toggle->SetState(MenuItemState::Checked);
    auto old_sub_item = std::make_shared<MenuItem>("Old Submenu", MenuItemType::Submenu);
    auto old_sub = std::make_shared<Menu>();
    auto old_nested = std::make_shared<MenuItem>("Old Nested", MenuItemType::Normal);
    old_sub->AddItem(old_nested);
    old_sub_item->SetSubmenu(old_sub);
    int old_clicked = 0;
    old_first->AddListener<MenuItemClickedEvent>([&](const auto&) { ++old_clicked; });
    old_menu->AddItem(old_first);
    old_menu->AddItem(old_toggle);
    old_menu->AddSeparator();
    old_menu->AddItem(old_sub_item);
    tray->SetContextMenu(old_menu);

    auto get_layout = [&](int parent_id) {
      auto* reply = Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu", "GetLayout",
                         g_variant_new("(ii@as)", parent_id, -1, MakeEmptyStringArray()));
      guint32 rev = 0;
      GVariant* root_var = nullptr;
      g_variant_get(reply, "(u@(ia{sv}av))", &rev, &root_var);
      DbusMenuNode root = ParseLayoutNode(root_var);
      g_variant_unref(root_var);
      g_variant_unref(reply);
      return root;
    };

    const DbusMenuNode old_root = get_layout(0);
    Check(old_root.children.size() == 4, "dbusmenu GetLayout returns all old menu items");
    Check(old_root.children[0].label == "Old First" && old_root.children[2].is_separator &&
              old_root.children[3].is_submenu && old_root.children[3].children.size() == 1 &&
              old_root.children[3].children[0].label == "Old Nested",
          "dbusmenu GetLayout preserves labels, separators, and submenus");
    const int old_first_id = old_root.children[0].id;
    const int old_submenu_id = old_root.children[3].id;
    std::vector<int> old_ids;
    CollectIds(old_root, old_ids);
    Check(old_ids.size() == 5, "collected all old dbusmenu item ids");

    // Replace the menu and destroy all old Menu/MenuItem objects before any
    // subsequent GetLayout(0) call.
    auto next_menu = std::make_shared<Menu>();
    auto next_item = std::make_shared<MenuItem>("Next Item", MenuItemType::Normal);
    int next_clicked = 0;
    next_item->AddListener<MenuItemClickedEvent>([&](const auto&) { ++next_clicked; });
    next_menu->AddItem(next_item);
    tray->SetContextMenu(next_menu);
    old_nested.reset();
    old_sub.reset();
    old_sub_item.reset();
    old_toggle.reset();
    old_first.reset();
    old_menu.reset();

    // Querying stale ids via GetGroupProperties, GetProperty, GetLayout, and
    // Event must never dereference destroyed widgets and must report empty state.
    {
      auto* reply = Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu",
                         "GetGroupProperties",
                         g_variant_new("(@ai@as)", MakeIntArray(old_ids), MakeEmptyStringArray()));
      GVariantIter* entries = nullptr;
      g_variant_get(reply, "(a(ia{sv}))", &entries);
      gint entry_id = 0;
      GVariant* props = nullptr;
      bool all_empty = true;
      size_t count = 0;
      while (g_variant_iter_loop(entries, "(i@a{sv})", &entry_id, &props)) {
        ++count;
        if (g_variant_n_children(props) != 0) all_empty = false;
      }
      g_variant_iter_free(entries);
      g_variant_unref(reply);
      Check(count == old_ids.size() && all_empty,
            "stale GetGroupProperties returns empty properties after SetContextMenu");
    }
    {
      auto* reply = Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu", "GetProperty",
                         g_variant_new("(is)", old_first_id, "label"));
      GVariant* value = nullptr;
      g_variant_get(reply, "(v)", &value);
      Check(g_variant_is_of_type(value, G_VARIANT_TYPE_STRING) &&
                std::string(g_variant_get_string(value, nullptr)).empty(),
            "stale GetProperty returns empty value after SetContextMenu");
      g_variant_unref(value);
      g_variant_unref(reply);
    }
    {
      const DbusMenuNode stale_sub = get_layout(old_submenu_id);
      Check(stale_sub.label.empty() && stale_sub.children.empty(),
            "stale GetLayout(submenu_id) returns empty node after SetContextMenu");
    }
    {
      g_variant_unref(Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu", "Event",
                           g_variant_new("(isvu)", old_first_id, "clicked",
                                         g_variant_new_int32(0), 0u)));
      Check(old_clicked == 0, "stale Event click does not trigger destroyed item");
    }

    const DbusMenuNode next_root = get_layout(0);
    Check(next_root.children.size() == 1 && next_root.children[0].label == "Next Item",
          "GetLayout(0) returns replacement menu");
    const int next_item_id = next_root.children[0].id;
    Check(next_item_id != old_first_id, "replacement item gets a fresh dbusmenu id");
    g_variant_unref(Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu", "Event",
                         g_variant_new("(isvu)", next_item_id, "clicked",
                                       g_variant_new_int32(0), 0u)));
    Check(next_clicked == 1, "replacement item click activates normally");

    // In-place item removal must also clear stale entries before GetLayout(0).
    auto mut_menu = std::make_shared<Menu>();
    auto keep_item = std::make_shared<MenuItem>("Keep", MenuItemType::Normal);
    auto drop_item = std::make_shared<MenuItem>("Drop", MenuItemType::Normal);
    mut_menu->AddItem(keep_item);
    mut_menu->AddItem(drop_item);
    tray->SetContextMenu(mut_menu);
    const DbusMenuNode mut_root = get_layout(0);
    Check(mut_root.children.size() == 2, "mutated menu initial layout has two items");
    const int keep_id = mut_root.children[0].id;
    const int drop_id = mut_root.children[1].id;
    mut_menu->RemoveItem(drop_item);
    drop_item.reset();
    {
      auto* reply = Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu",
                         "GetGroupProperties",
                         g_variant_new("(@ai@as)", MakeIntArray({drop_id, keep_id}),
                                       MakeEmptyStringArray()));
      GVariantIter* entries = nullptr;
      g_variant_get(reply, "(a(ia{sv}))", &entries);
      gint entry_id = 0;
      GVariant* props = nullptr;
      bool drop_empty = false;
      bool keep_has_label = false;
      while (g_variant_iter_loop(entries, "(i@a{sv})", &entry_id, &props)) {
        if (entry_id == drop_id) drop_empty = g_variant_n_children(props) == 0;
        if (entry_id == keep_id) {
          const gchar* label = nullptr;
          keep_has_label =
              g_variant_lookup(props, "label", "&s", &label) && label &&
              std::string(label) == "Keep";
        }
      }
      g_variant_iter_free(entries);
      g_variant_unref(reply);
      Check(drop_empty && keep_has_label,
            "removed item returns empty properties while live sibling stays valid");
    }

    // Clearing the context menu must also invalidate cached items even across GetLayout(0).
    tray->SetContextMenu(nullptr);
    keep_item.reset();
    mut_menu.reset();
    const DbusMenuNode cleared_root = get_layout(0);
    Check(cleared_root.children.empty(), "GetLayout(0) returns empty tree when menu is null");
    {
      auto* reply = Call(*tray, "/StatusNotifierItem/Menu", "com.canonical.dbusmenu",
                         "GetGroupProperties",
                         g_variant_new("(@ai@as)", MakeIntArray({keep_id}),
                                       MakeEmptyStringArray()));
      GVariantIter* entries = nullptr;
      g_variant_get(reply, "(a(ia{sv}))", &entries);
      gint entry_id = 0;
      GVariant* props = nullptr;
      bool empty = false;
      while (g_variant_iter_loop(entries, "(i@a{sv})", &entry_id, &props)) {
        empty = g_variant_n_children(props) == 0;
      }
      g_variant_iter_free(entries);
      g_variant_unref(reply);
      Check(empty, "cleared menu reports empty properties for old ids");
    }

    // Restore original menu for subsequent popup tests.
    tray->SetContextMenu(menu);
  }

  tray->SetContextMenuTrigger(ContextMenuTrigger::None);
#if GTK_MAJOR_VERSION >= 4
  return 0;
#else
  if (!GDK_IS_X11_DISPLAY(gdk_display_get_default())) {
    Check(!tray->OpenContextMenu(), "Wayland reports unsupported");
    Check(!gtk_widget_get_mapped(widget) && opened == 0, "Wayland has no phantom popup/event");
    Check(tray->CloseContextMenu(), "nothing to close");
    return 0;
  }
  // Deliberately before gtk_main: a D-Bus invocation has no current GdkEvent.
  Check(tray->OpenContextMenu(), "manual None popup before main loop");
  Check(gtk_widget_get_mapped(widget) && opened == 1, "actual map emits opened once");
  Check(tray->OpenContextMenu() && opened == 1, "repeated open is idempotent");
  gtk_menu_item_activate(GTK_MENU_ITEM(item->GetNativeObject()));
  Check(clicked == 1, "local item activation reaches API event");
  Check(tray->CloseContextMenu(), "close succeeds");
  Check(!gtk_widget_get_mapped(widget) && closed == 1, "actual unmap emits closed once");
  Check(tray->CloseContextMenu() && closed == 1, "repeated close is idempotent");
  tray->SetContextMenuTrigger(ContextMenuTrigger::DoubleClicked);
  int doubles = 0;
  tray->AddListener<TrayIconDoubleClickedEvent>([&](const auto&) { ++doubles; });
  for (int i = 0; i < 2; ++i) {
    g_variant_unref(Call(*tray, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate",
                        g_variant_new("(ii)", 0, 0)));
  }
  Check(doubles == 1 && gtk_widget_get_mapped(widget), "double activation automatically opens menu");
  auto replacement = std::make_shared<Menu>();
  replacement->AddItem(std::make_shared<MenuItem>("Replacement", MenuItemType::Normal));
  tray->SetContextMenu(replacement);
  Check(!gtk_widget_get_mapped(widget) && closed == 2, "replacing menu closes old popup");
  Check(tray->OpenContextMenu(), "replacement opens");
  auto* replacement_widget = static_cast<GtkWidget*>(replacement->GetNativeObject());
  tray.reset();
  Check(!gtk_widget_get_mapped(replacement_widget), "tray destruction closes retained menu");
  tray = std::make_unique<TrayIcon>();
  tray->SetContextMenu(menu);
  auto listener = menu->AddListener<MenuOpenedEvent>([&](const auto&) { tray->SetContextMenu(nullptr); });
  Check(!tray->OpenContextMenu(), "opened listener may remove menu synchronously");
  Check(!gtk_widget_get_mapped(widget), "removed menu stays closed");
  menu->RemoveListener(listener);
  tray->SetContextMenu(menu);
  tray->SetContextMenuTrigger(ContextMenuTrigger::DoubleClicked);
  tray->AddListener<TrayIconDoubleClickedEvent>([&](const auto&) { tray.reset(); });
  for (int i = 0; i < 2; ++i) {
    g_variant_unref(Call(*tray, "/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate",
                        g_variant_new("(ii)", 0, 0)));
  }
  Check(!tray && !gtk_widget_get_mapped(widget), "double-click listener can destroy tray safely");
  return 0;
#endif
}
