#include "gtk_compat_linux.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "../../foundation/id_allocator.h"
#include "../../foundation/log.h"
#include "../../image.h"
#include "../../menu.h"
#include "../../menu_validation.h"
#include "../../window.h"

namespace nativeapi {

#if NATIVEAPI_GTK4

namespace {

std::string FormatGtkAccelerator(const KeyboardAccelerator& accel) {
  if (accel.IsEmpty()) {
    return "";
  }

  std::string result;
  if ((accel.modifiers & ModifierKey::Ctrl) != ModifierKey::None) {
    result += "<Control>";
  }
  if ((accel.modifiers & ModifierKey::Shift) != ModifierKey::None) {
    result += "<Shift>";
  }
  if ((accel.modifiers & ModifierKey::Alt) != ModifierKey::None) {
    result += "<Alt>";
  }
  if ((accel.modifiers & ModifierKey::Meta) != ModifierKey::None) {
    result += "<Super>";
  }

  std::string key = accel.key;
  std::string lower = key;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  if (key.size() == 1) {
    const char c = key[0];
    if (c >= 'A' && c <= 'Z') {
      key = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    } else if (c == ' ') {
      key = "space";
    } else if (c == '+') {
      key = "plus";
    } else if (c == '-') {
      key = "minus";
    } else if (c == '=') {
      key = "equal";
    } else if (c == ',') {
      key = "comma";
    } else if (c == '.') {
      key = "period";
    } else if (c == '/') {
      key = "slash";
    } else if (c == '\\') {
      key = "backslash";
    } else if (c == '[') {
      key = "bracketleft";
    } else if (c == ']') {
      key = "bracketright";
    } else if (c == ';') {
      key = "semicolon";
    } else if (c == '\'') {
      key = "apostrophe";
    } else if (c == '`') {
      key = "grave";
    }
  } else if (lower == "enter" || lower == "return") {
    key = "Return";
  } else if (lower == "esc" || lower == "escape") {
    key = "Escape";
  } else if (lower == "tab") {
    key = "Tab";
  } else if (lower == "space") {
    key = "space";
  } else if (lower == "backspace") {
    key = "BackSpace";
  } else if (lower == "delete" || lower == "del") {
    key = "Delete";
  } else if (lower == "insert" || lower == "ins") {
    key = "Insert";
  } else if (lower == "home") {
    key = "Home";
  } else if (lower == "end") {
    key = "End";
  } else if (lower == "pageup" || lower == "page_up") {
    key = "Page_Up";
  } else if (lower == "pagedown" || lower == "page_down") {
    key = "Page_Down";
  } else if (lower == "up" || lower == "arrowup") {
    key = "Up";
  } else if (lower == "down" || lower == "arrowdown") {
    key = "Down";
  } else if (lower == "left" || lower == "arrowleft") {
    key = "Left";
  } else if (lower == "right" || lower == "arrowright") {
    key = "Right";
  } else if (lower == "plus") {
    key = "plus";
  } else if (lower == "minus") {
    key = "minus";
  } else if (lower == "equal") {
    key = "equal";
  } else if (lower == "comma") {
    key = "comma";
  } else if (lower == "period") {
    key = "period";
  } else if (lower == "slash") {
    key = "slash";
  } else if (lower == "backslash") {
    key = "backslash";
  }

  result += key;

  guint keyval = 0;
  GdkModifierType mods = static_cast<GdkModifierType>(0);
  if (!gtk_accelerator_parse(result.c_str(), &keyval, &mods) || keyval == 0) {
    return "";
  }
  return result;
}

void ApplyAcceleratorToApp(GtkApplication* app,
                           const std::string& action_name,
                           const KeyboardAccelerator& accel) {
  if (!app || !GTK_IS_APPLICATION(app) || action_name.empty()) {
    return;
  }
  const std::string full_action = "app." + action_name;
  const std::string gtk_accel = FormatGtkAccelerator(accel);
  if (gtk_accel.empty()) {
    const char* empty[] = {nullptr};
    gtk_application_set_accels_for_action(app, full_action.c_str(), empty);
  } else {
    const char* accels[] = {gtk_accel.c_str(), nullptr};
    gtk_application_set_accels_for_action(app, full_action.c_str(), accels);
  }
}

struct BoundMenuItemAction {
  GtkApplication* app = nullptr;
  GSimpleAction* action = nullptr;
  std::string action_name;

  BoundMenuItemAction() = default;
  ~BoundMenuItemAction() { ClearWeakPointers(); }
  BoundMenuItemAction(const BoundMenuItemAction&) = delete;
  BoundMenuItemAction& operator=(const BoundMenuItemAction&) = delete;

  void ClearWeakPointers() {
    if (app) {
      g_object_remove_weak_pointer(G_OBJECT(app), reinterpret_cast<gpointer*>(&app));
      app = nullptr;
    }
    if (action) {
      g_object_remove_weak_pointer(G_OBJECT(action), reinterpret_cast<gpointer*>(&action));
      action = nullptr;
    }
  }

  void Bind(GtkApplication* gtk_app, GSimpleAction* simple_action, std::string name) {
    ClearWeakPointers();
    app = gtk_app;
    action = simple_action;
    action_name = std::move(name);
    if (app) {
      g_object_add_weak_pointer(G_OBJECT(app), reinterpret_cast<gpointer*>(&app));
    }
    if (action) {
      g_object_add_weak_pointer(G_OBJECT(action), reinterpret_cast<gpointer*>(&action));
    }
  }
};

std::unordered_map<MenuItemId, std::unique_ptr<BoundMenuItemAction>>& BoundActionsMap() {
  static auto* map = new std::unordered_map<MenuItemId, std::unique_ptr<BoundMenuItemAction>>();
  return *map;
}

void UnregisterBoundActionForItem(MenuItemId id, bool remove_from_app) {
  auto& map = BoundActionsMap();
  auto it = map.find(id);
  if (it == map.end()) {
    return;
  }
  auto& bound = *it->second;
  if (remove_from_app && bound.app && GTK_IS_APPLICATION(bound.app) && !bound.action_name.empty()) {
    const std::string full_action = "app." + bound.action_name;
    const char* empty[] = {nullptr};
    gtk_application_set_accels_for_action(bound.app, full_action.c_str(), empty);
    g_action_map_remove_action(G_ACTION_MAP(bound.app), bound.action_name.c_str());
  }
  map.erase(it);
}

void PopulateAppGMenu(GMenu* target,
                      const std::vector<std::shared_ptr<MenuItem>>& items,
                      GtkApplication* gtk_app,
                      const std::shared_ptr<std::vector<std::weak_ptr<MenuItem>>>& all_items,
                      std::vector<std::string>& registered_actions) {
  g_menu_remove_all(target);
  GMenu* section = g_menu_new();
  auto flush_section = [&]() {
    if (g_menu_model_get_n_items(G_MENU_MODEL(section)) > 0) {
      g_menu_append_section(target, nullptr, G_MENU_MODEL(section));
      g_object_unref(section);
      section = g_menu_new();
    }
  };

  for (const auto& item : items) {
    if (!item) {
      continue;
    }
    if (item->GetType() == MenuItemType::Separator) {
      flush_section();
      continue;
    }
    const std::string label = item->GetLabel().value_or("");
    if (auto sub = item->GetSubmenu()) {
      GMenu* sub_model = g_menu_new();
      PopulateAppGMenu(sub_model, sub->GetAllItems(), gtk_app, all_items, registered_actions);
      g_menu_append_submenu(section, label.c_str(), G_MENU_MODEL(sub_model));
      g_object_unref(sub_model);
      continue;
    }

    const MenuItemId item_id = item->GetId();
    const std::string action_name = "nativeapi-item-" + std::to_string(item_id);
    const std::string full_action = "app." + action_name;

    GSimpleAction* action = nullptr;
    if (item->GetType() == MenuItemType::Checkbox || item->GetType() == MenuItemType::Radio) {
      const gboolean active = item->GetState() == MenuItemState::Checked ? TRUE : FALSE;
      action = g_simple_action_new_stateful(action_name.c_str(), nullptr,
                                            g_variant_new_boolean(active));
    } else {
      action = g_simple_action_new(action_name.c_str(), nullptr);
    }
    g_simple_action_set_enabled(action, item->IsEnabled() ? TRUE : FALSE);

    struct AppActionCtx {
      std::weak_ptr<MenuItem> item;
      std::shared_ptr<std::vector<std::weak_ptr<MenuItem>>> all_items;
    };
    auto* ctx = new AppActionCtx{item, all_items};
    g_signal_connect_data(
        action, "activate",
        G_CALLBACK(+[](GSimpleAction* act, GVariant*, gpointer data) {
          auto* c = static_cast<AppActionCtx*>(data);
          auto mi = c->item.lock();
          if (!mi) {
            return;
          }
          if (mi->GetType() == MenuItemType::Checkbox) {
            const bool now_checked = mi->GetState() != MenuItemState::Checked;
            mi->SetState(now_checked ? MenuItemState::Checked : MenuItemState::Unchecked);
            g_simple_action_set_state(act, g_variant_new_boolean(now_checked ? TRUE : FALSE));
            mi->Emit(MenuItemClickedEvent(mi->GetId()));
          } else if (mi->GetType() == MenuItemType::Radio) {
            const int group_id = mi->GetRadioGroup();
            if (group_id >= 0 && c->all_items) {
              for (const auto& sibling_weak : *c->all_items) {
                if (auto sibling = sibling_weak.lock()) {
                  if (sibling.get() != mi.get() && sibling->GetType() == MenuItemType::Radio &&
                      sibling->GetRadioGroup() == group_id) {
                    sibling->SetState(MenuItemState::Unchecked);
                  }
                }
              }
            }
            mi->SetState(MenuItemState::Checked);
            g_simple_action_set_state(act, g_variant_new_boolean(TRUE));
            mi->Emit(MenuItemClickedEvent(mi->GetId()));
          } else {
            mi->Emit(MenuItemClickedEvent(mi->GetId()));
          }
        }),
        ctx, +[](gpointer data, GClosure*) { delete static_cast<AppActionCtx*>(data); },
        static_cast<GConnectFlags>(0));

    g_action_map_add_action(G_ACTION_MAP(gtk_app), G_ACTION(action));
    auto bound = std::make_unique<BoundMenuItemAction>();
    bound->Bind(gtk_app, action, action_name);
    BoundActionsMap()[item_id] = std::move(bound);
    g_object_unref(action);

    ApplyAcceleratorToApp(gtk_app, action_name, item->GetAccelerator());
    registered_actions.push_back(action_name);
    all_items->push_back(item);

    GMenuItem* gitem = g_menu_item_new(label.c_str(), full_action.c_str());
    g_menu_append_item(section, gitem);
    g_object_unref(gitem);
  }

  if (g_menu_model_get_n_items(G_MENU_MODEL(section)) > 0) {
    if (g_menu_model_get_n_items(G_MENU_MODEL(target)) == 0) {
      GMenuModel* src = G_MENU_MODEL(section);
      const gint n = g_menu_model_get_n_items(src);
      for (gint i = 0; i < n; ++i) {
        GMenuItem* copy = g_menu_item_new_from_model(src, i);
        g_menu_append_item(target, copy);
        g_object_unref(copy);
      }
    } else {
      g_menu_append_section(target, nullptr, G_MENU_MODEL(section));
    }
  }
  g_object_unref(section);
}

}  // namespace

namespace linux_gtk {

bool BindMenuBarToApplication(GtkApplication* gtk_app,
                              const std::shared_ptr<Menu>& menu,
                              std::vector<std::string>& registered_actions) {
  if (!gtk_app || !GTK_IS_APPLICATION(gtk_app) || !menu) {
    return false;
  }
  void* native = menu->GetNativeObject();
  if (!native || !G_IS_MENU(native)) {
    return false;
  }
  GMenu* gmenu = G_MENU(native);
  auto all_items = std::make_shared<std::vector<std::weak_ptr<MenuItem>>>();
  PopulateAppGMenu(gmenu, menu->GetAllItems(), gtk_app, all_items, registered_actions);
  return true;
}

void UnbindMenuBarFromApplication(GtkApplication* gtk_app,
                                  std::vector<std::string>& registered_actions) {
  if (gtk_app && GTK_IS_APPLICATION(gtk_app)) {
    const char* empty[] = {nullptr};
    for (const auto& action_name : registered_actions) {
      const std::string full_action = "app." + action_name;
      gtk_application_set_accels_for_action(gtk_app, full_action.c_str(), empty);
      g_action_map_remove_action(G_ACTION_MAP(gtk_app), action_name.c_str());
    }
  }
  auto& map = BoundActionsMap();
  for (auto it = map.begin(); it != map.end();) {
    if (std::find(registered_actions.begin(), registered_actions.end(), it->second->action_name) !=
        registered_actions.end()) {
      it = map.erase(it);
    } else {
      ++it;
    }
  }
  registered_actions.clear();
}

}  // namespace linux_gtk

class MenuItem::Impl {
 public:
  Impl(MenuItemId id, MenuItemType type)
      : id_(id),
        type_(type),
        state_(MenuItemState::Unchecked),
        enabled_(true),
        radio_group_(-1),
        accelerator_("", ModifierKey::None) {}

  MenuItemId id_;
  std::optional<std::string> title_;
  std::shared_ptr<Image> image_;
  std::optional<std::string> tooltip_;
  MenuItemType type_;
  MenuItemState state_;
  bool enabled_;
  int radio_group_;
  KeyboardAccelerator accelerator_;
  std::shared_ptr<Menu> submenu_;
  GMenuItem* gmenu_item_ = nullptr;

  ~Impl() {
    UnregisterBoundActionForItem(id_, true);
    if (gmenu_item_) {
      g_object_unref(gmenu_item_);
      gmenu_item_ = nullptr;
    }
  }
};

MenuItem::MenuItem(const std::string& label, MenuItemType type) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, type));
  if (!label.empty()) {
    pimpl_->title_ = label;
  }
  if (type != MenuItemType::Separator) {
    pimpl_->gmenu_item_ = g_menu_item_new(label.c_str(), nullptr);
  }
}

MenuItem::MenuItem(void* menu_item) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, MenuItemType::Normal));
  if (menu_item && G_IS_MENU_ITEM(menu_item)) {
    pimpl_->gmenu_item_ = G_MENU_ITEM(g_object_ref(menu_item));
    const gchar* label = nullptr;
    if (g_menu_item_get_attribute(pimpl_->gmenu_item_, G_MENU_ATTRIBUTE_LABEL, "&s", &label) &&
        label && label[0] != '\0') {
      pimpl_->title_ = std::string(label);
    }
  }
}

MenuItem::~MenuItem() = default;

MenuItemId MenuItem::GetId() const { return pimpl_->id_; }
MenuItemType MenuItem::GetType() const { return pimpl_->type_; }

void MenuItem::SetLabel(const std::optional<std::string>& label) {
  pimpl_->title_ = label;
  if (pimpl_->gmenu_item_) {
    g_menu_item_set_label(pimpl_->gmenu_item_, label.has_value() ? label->c_str() : "");
  }
}

std::optional<std::string> MenuItem::GetLabel() const { return pimpl_->title_; }

void MenuItem::SetIcon(std::shared_ptr<Image> image) { pimpl_->image_ = std::move(image); }
std::shared_ptr<Image> MenuItem::GetIcon() const { return pimpl_->image_; }

void MenuItem::SetTooltip(const std::optional<std::string>& tooltip) { pimpl_->tooltip_ = tooltip; }
std::optional<std::string> MenuItem::GetTooltip() const { return pimpl_->tooltip_; }

void MenuItem::SetAccelerator(const std::optional<KeyboardAccelerator>& accelerator) {
  if (accelerator.has_value()) {
    pimpl_->accelerator_ = *accelerator;
  } else {
    pimpl_->accelerator_ = KeyboardAccelerator("", ModifierKey::None);
  }
  auto& map = BoundActionsMap();
  auto it = map.find(pimpl_->id_);
  if (it != map.end() && it->second->app) {
    ApplyAcceleratorToApp(it->second->app, it->second->action_name, pimpl_->accelerator_);
  }
}

KeyboardAccelerator MenuItem::GetAccelerator() const { return pimpl_->accelerator_; }

bool MenuItem::SetRole(MenuItemRole role) { return role == MenuItemRole::None; }
MenuItemRole MenuItem::GetRole() const { return MenuItemRole::None; }

void MenuItem::SetEnabled(bool enabled) {
  pimpl_->enabled_ = enabled;
  auto& map = BoundActionsMap();
  auto it = map.find(pimpl_->id_);
  if (it != map.end() && it->second->action) {
    g_simple_action_set_enabled(it->second->action, enabled ? TRUE : FALSE);
  }
}
bool MenuItem::IsEnabled() const { return pimpl_->enabled_; }

void MenuItem::SetState(MenuItemState state) {
  pimpl_->state_ = state;
  if (pimpl_->type_ == MenuItemType::Checkbox || pimpl_->type_ == MenuItemType::Radio) {
    auto& map = BoundActionsMap();
    auto it = map.find(pimpl_->id_);
    if (it != map.end() && it->second->action) {
      g_simple_action_set_state(
          it->second->action,
          g_variant_new_boolean(state == MenuItemState::Checked ? TRUE : FALSE));
    }
  }
}
MenuItemState MenuItem::GetState() const { return pimpl_->state_; }

void MenuItem::SetRadioGroup(int group_id) { pimpl_->radio_group_ = group_id; }
int MenuItem::GetRadioGroup() const { return pimpl_->radio_group_; }

void MenuItem::SetSubmenu(std::shared_ptr<Menu> submenu) { pimpl_->submenu_ = std::move(submenu); }
std::shared_ptr<Menu> MenuItem::GetSubmenu() const { return pimpl_->submenu_; }

void* MenuItem::GetNativeObjectInternal() const { return pimpl_->gmenu_item_; }

class Menu::Impl {
 public:
  explicit Impl(MenuId id, GMenu* gmenu)
      : id_(id), gmenu_(gmenu ? G_MENU(g_object_ref(gmenu)) : g_menu_new()) {}

  ~Impl() {
    if (pending_close_idle_id_ != 0) {
      g_source_remove(pending_close_idle_id_);
      pending_close_idle_id_ = 0;
    }
    DetachPopover();
    if (gmenu_) {
      g_object_unref(gmenu_);
      gmenu_ = nullptr;
    }
  }

  void DetachPopover() {
    if (popover_) {
      if (map_handler_id_) {
        g_signal_handler_disconnect(popover_, map_handler_id_);
        map_handler_id_ = 0;
      }
      if (closed_handler_id_) {
        g_signal_handler_disconnect(popover_, closed_handler_id_);
        closed_handler_id_ = 0;
      }
      gtk_widget_unparent(popover_);
      popover_ = nullptr;
    }
    if (action_group_) {
      g_object_unref(action_group_);
      action_group_ = nullptr;
    }
    action_items_.clear();
  }

  void PopulateGMenu(GMenu* target,
                     const std::vector<std::shared_ptr<MenuItem>>& items,
                     GSimpleActionGroup* group,
                     int& action_index) {
    g_menu_remove_all(target);
    GMenu* section = g_menu_new();
    auto flush_section = [&]() {
      if (g_menu_model_get_n_items(G_MENU_MODEL(section)) > 0) {
        g_menu_append_section(target, nullptr, G_MENU_MODEL(section));
        g_object_unref(section);
        section = g_menu_new();
      }
    };

    for (const auto& item : items) {
      if (!item) {
        continue;
      }
      if (item->GetType() == MenuItemType::Separator) {
        flush_section();
        continue;
      }
      const std::string label = item->GetLabel().value_or("");
      if (auto sub = item->GetSubmenu()) {
        GMenu* sub_model = g_menu_new();
        PopulateGMenu(sub_model, sub->GetAllItems(), group, action_index);
        g_menu_append_submenu(section, label.c_str(), G_MENU_MODEL(sub_model));
        g_object_unref(sub_model);
        continue;
      }
      const std::string action_name = "item" + std::to_string(action_index++);
      const std::string full_action = "menu." + action_name;

      GSimpleAction* action = nullptr;
      if (item->GetType() == MenuItemType::Checkbox || item->GetType() == MenuItemType::Radio) {
        const gboolean active = item->GetState() == MenuItemState::Checked ? TRUE : FALSE;
        action = g_simple_action_new_stateful(action_name.c_str(), nullptr,
                                              g_variant_new_boolean(active));
      } else {
        action = g_simple_action_new(action_name.c_str(), nullptr);
      }
      g_simple_action_set_enabled(action, item->IsEnabled() ? TRUE : FALSE);

      struct ActionCtx {
        Menu::Impl* menu_impl;
        std::weak_ptr<MenuItem> item;
      };
      auto* ctx = new ActionCtx{this, item};
      g_signal_connect_data(
          action, "activate",
          G_CALLBACK(+[](GSimpleAction* act, GVariant*, gpointer data) {
            auto* c = static_cast<ActionCtx*>(data);
            auto mi = c->item.lock();
            if (!mi) {
              return;
            }
            if (mi->GetType() == MenuItemType::Checkbox) {
              const bool now_checked = mi->GetState() != MenuItemState::Checked;
              mi->SetState(now_checked ? MenuItemState::Checked : MenuItemState::Unchecked);
              g_simple_action_set_state(act, g_variant_new_boolean(now_checked ? TRUE : FALSE));
              mi->Emit(MenuItemClickedEvent(mi->GetId()));
            } else if (mi->GetType() == MenuItemType::Radio) {
              const int group_id = mi->GetRadioGroup();
              if (group_id >= 0) {
                for (const auto& sibling_weak : c->menu_impl->action_items_) {
                  if (auto sibling = sibling_weak.lock()) {
                    if (sibling.get() != mi.get() && sibling->GetType() == MenuItemType::Radio &&
                        sibling->GetRadioGroup() == group_id) {
                      sibling->SetState(MenuItemState::Unchecked);
                    }
                  }
                }
              }
              mi->SetState(MenuItemState::Checked);
              g_simple_action_set_state(act, g_variant_new_boolean(TRUE));
              mi->Emit(MenuItemClickedEvent(mi->GetId()));
            } else {
              mi->Emit(MenuItemClickedEvent(mi->GetId()));
            }
          }),
          ctx, +[](gpointer data, GClosure*) { delete static_cast<ActionCtx*>(data); },
          static_cast<GConnectFlags>(0));

      g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(action));
      g_object_unref(action);
      action_items_.push_back(item);

      GMenuItem* gitem = g_menu_item_new(label.c_str(), full_action.c_str());
      const std::string gtk_accel = FormatGtkAccelerator(item->GetAccelerator());
      if (!gtk_accel.empty()) {
        g_menu_item_set_attribute(gitem, "accel", "s", gtk_accel.c_str());
      }
      g_menu_append_item(section, gitem);
      g_object_unref(gitem);
    }

    if (g_menu_model_get_n_items(G_MENU_MODEL(section)) > 0) {
      if (g_menu_model_get_n_items(G_MENU_MODEL(target)) == 0) {
        // Avoid an unnecessary section wrapper when there are no separators.
        GMenuModel* src = G_MENU_MODEL(section);
        const gint n = g_menu_model_get_n_items(src);
        for (gint i = 0; i < n; ++i) {
          GMenuItem* copy = g_menu_item_new_from_model(src, i);
          g_menu_append_item(target, copy);
          g_object_unref(copy);
        }
      } else {
        g_menu_append_section(target, nullptr, G_MENU_MODEL(section));
      }
    }
    g_object_unref(section);
  }

  static void OnMap(GtkWidget*, gpointer user_data) {
    auto* menu_obj = static_cast<Menu*>(user_data);
    if (menu_obj) {
      detail::ValidateMenuItems(*menu_obj);
      menu_obj->Emit(MenuOpenedEvent(menu_obj->GetId()));
    }
  }

  static void OnClosed(GtkPopover*, gpointer user_data) {
    auto* menu_obj = static_cast<Menu*>(user_data);
    if (!menu_obj || menu_obj->pimpl_->pending_close_idle_id_ != 0) {
      return;
    }
    menu_obj->pimpl_->pending_close_idle_id_ = g_idle_add_full(
        G_PRIORITY_HIGH,
        [](gpointer data) -> gboolean {
          Menu* self = static_cast<Menu*>(data);
          self->pimpl_->pending_close_idle_id_ = 0;
          self->Emit(MenuClosedEvent(self->GetId()));
          return G_SOURCE_REMOVE;
        },
        menu_obj, nullptr);
  }

  MenuId id_;
  GMenu* gmenu_ = nullptr;
  GtkWidget* popover_ = nullptr;
  GSimpleActionGroup* action_group_ = nullptr;
  std::vector<std::shared_ptr<MenuItem>> items_;
  std::vector<std::weak_ptr<MenuItem>> action_items_;
  gulong map_handler_id_ = 0;
  gulong closed_handler_id_ = 0;
  guint pending_close_idle_id_ = 0;
};

Menu::Menu() {
  MenuId id = IdAllocator::Allocate<Menu>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, nullptr));
}

Menu::Menu(void* menu) {
  MenuId id = IdAllocator::Allocate<Menu>();
  GMenu* gmenu = (menu && G_IS_MENU(menu)) ? G_MENU(menu) : nullptr;
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, gmenu));
}

Menu::~Menu() = default;

MenuId Menu::GetId() const { return pimpl_->id_; }

void Menu::AddItem(std::shared_ptr<MenuItem> item) {
  if (item) {
    pimpl_->items_.push_back(std::move(item));
  }
}

void Menu::InsertItem(size_t index, std::shared_ptr<MenuItem> item) {
  if (!item) return;
  if (index >= pimpl_->items_.size()) {
    AddItem(std::move(item));
    return;
  }
  pimpl_->items_.insert(pimpl_->items_.begin() + index, std::move(item));
}

bool Menu::RemoveItem(std::shared_ptr<MenuItem> item) {
  if (!item) return false;
  auto it = std::find(pimpl_->items_.begin(), pimpl_->items_.end(), item);
  if (it != pimpl_->items_.end()) {
    pimpl_->items_.erase(it);
    return true;
  }
  return false;
}

bool Menu::RemoveItemById(MenuItemId item_id) {
  for (auto& item : pimpl_->items_) {
    if (item->GetId() == item_id) {
      return RemoveItem(item);
    }
  }
  return false;
}

bool Menu::RemoveItemAt(size_t index) {
  if (index < pimpl_->items_.size()) {
    return RemoveItem(pimpl_->items_[index]);
  }
  return false;
}

void Menu::Clear() { pimpl_->items_.clear(); }

void Menu::AddSeparator() { AddItem(std::make_shared<MenuItem>("", MenuItemType::Separator)); }
void Menu::InsertSeparator(size_t index) {
  InsertItem(index, std::make_shared<MenuItem>("", MenuItemType::Separator));
}

size_t Menu::GetItemCount() const { return pimpl_->items_.size(); }

std::shared_ptr<MenuItem> Menu::GetItemAt(size_t index) const {
  return index < pimpl_->items_.size() ? pimpl_->items_[index] : nullptr;
}

std::shared_ptr<MenuItem> Menu::GetItemById(MenuItemId item_id) const {
  for (const auto& item : pimpl_->items_) {
    if (item->GetId() == item_id) {
      return item;
    }
  }
  return nullptr;
}

std::vector<std::shared_ptr<MenuItem>> Menu::GetAllItems() const { return pimpl_->items_; }

bool Menu::Open(const PositioningStrategy& strategy, Placement placement) {
  if (!g_main_context_is_owner(g_main_context_default())) {
    struct OpenInvokeData {
      Menu* self;
      PositioningStrategy strategy;
      Placement placement;
      bool result;
      GMutex mutex;
      GCond cond;
      bool done;
    } data{this, strategy, placement, false};

    g_mutex_init(&data.mutex);
    g_cond_init(&data.cond);
    data.done = false;
    g_mutex_lock(&data.mutex);
    g_main_context_invoke(
        nullptr,
        [](gpointer user_data) -> gboolean {
          auto* d = static_cast<OpenInvokeData*>(user_data);
          bool r = d->self->Open(d->strategy, d->placement);
          g_mutex_lock(&d->mutex);
          d->result = r;
          d->done = true;
          g_cond_signal(&d->cond);
          g_mutex_unlock(&d->mutex);
          return G_SOURCE_REMOVE;
        },
        &data);
    while (!data.done) {
      g_cond_wait(&data.cond, &data.mutex);
    }
    g_mutex_unlock(&data.mutex);
    g_cond_clear(&data.cond);
    g_mutex_clear(&data.mutex);
    return data.result;
  }

  if (strategy.GetType() == PositioningStrategy::Type::Absolute) {
    NATIVEAPI_LOG_DEBUG("Menu", "Absolute positioning strategy is not supported on Linux");
    return false;
  }

  GtkWidget* parent_widget = nullptr;
  if (auto relative_window = strategy.GetRelativeWindow()) {
    GtkWidget* w = static_cast<GtkWidget*>(relative_window->GetNativeObject());
    if (w && GTK_IS_WIDGET(w)) {
      parent_widget = w;
    }
  }
  if (!parent_widget) {
    GListModel* toplevels = gtk_window_get_toplevels();
    if (toplevels && g_list_model_get_n_items(toplevels) > 0) {
      GtkWidget* fallback = nullptr;
      const guint n = g_list_model_get_n_items(toplevels);
      for (guint i = 0; i < n; ++i) {
        GtkWindow* win = GTK_WINDOW(g_list_model_get_item(toplevels, i));
        if (!win) continue;
        if (!fallback && gtk_widget_get_visible(GTK_WIDGET(win))) {
          fallback = GTK_WIDGET(win);
        }
        if (gtk_window_is_active(win)) {
          parent_widget = GTK_WIDGET(win);
          g_object_unref(win);
          break;
        }
        g_object_unref(win);
      }
      if (!parent_widget) {
        parent_widget = fallback;
      }
    }
  }
  if (!parent_widget) {
    NATIVEAPI_LOG_WARN("Menu", "No parent window available to show popover menu");
    return false;
  }

  GtkWidget* anchor_widget = parent_widget;
  if (GTK_IS_WINDOW(parent_widget)) {
    if (GtkWidget* child = gtk_window_get_child(GTK_WINDOW(parent_widget))) {
      anchor_widget = child;
    }
  }

  pimpl_->DetachPopover();
  pimpl_->action_group_ = g_simple_action_group_new();
  int action_index = 0;
  pimpl_->PopulateGMenu(pimpl_->gmenu_, pimpl_->items_, pimpl_->action_group_, action_index);

  pimpl_->popover_ = gtk_popover_menu_new_from_model(G_MENU_MODEL(pimpl_->gmenu_));
  gtk_popover_set_has_arrow(GTK_POPOVER(pimpl_->popover_), FALSE);
  gtk_widget_insert_action_group(pimpl_->popover_, "menu", G_ACTION_GROUP(pimpl_->action_group_));
  gtk_widget_set_parent(pimpl_->popover_, anchor_widget);

  GdkRectangle rect{0, 0, 1, 1};
  if (strategy.GetType() == PositioningStrategy::Type::Relative) {
    Point off = strategy.GetRelativeOffset();
    if (strategy.GetRelativeWindow()) {
      // Relative(window, offset) specifies content-local coordinates; using the
      // window's child as the popover parent avoids CSD shadow offsets and
      // prevents double-adding X11 screen origin from GetRelativeRectangle().
      rect.x = static_cast<int>(std::lround(off.x));
      rect.y = static_cast<int>(std::lround(off.y));
    } else {
      Rectangle r = strategy.GetRelativeRectangle();
      rect.x = static_cast<int>(std::lround(r.x + off.x));
      rect.y = static_cast<int>(std::lround(r.y + off.y));
    }
  }
  gtk_popover_set_pointing_to(GTK_POPOVER(pimpl_->popover_), &rect);

  GtkPositionType pos = GTK_POS_BOTTOM;
  switch (placement) {
    case Placement::TopStart:
    case Placement::Top:
    case Placement::TopEnd:
      pos = GTK_POS_TOP;
      break;
    case Placement::LeftStart:
    case Placement::Left:
    case Placement::LeftEnd:
      pos = GTK_POS_LEFT;
      break;
    case Placement::RightStart:
    case Placement::Right:
    case Placement::RightEnd:
      pos = GTK_POS_RIGHT;
      break;
    default:
      pos = GTK_POS_BOTTOM;
      break;
  }
  gtk_popover_set_position(GTK_POPOVER(pimpl_->popover_), pos);

  pimpl_->map_handler_id_ =
      g_signal_connect(pimpl_->popover_, "map", G_CALLBACK(Impl::OnMap), this);
  pimpl_->closed_handler_id_ =
      g_signal_connect(pimpl_->popover_, "closed", G_CALLBACK(Impl::OnClosed), this);

  gtk_popover_popup(GTK_POPOVER(pimpl_->popover_));
  return true;
}

bool Menu::Close() {
  if (!g_main_context_is_owner(g_main_context_default())) {
    struct CloseInvokeData {
      Menu* self;
      bool result;
      GMutex mutex;
      GCond cond;
      bool done;
    } data{this, false};
    g_mutex_init(&data.mutex);
    g_cond_init(&data.cond);
    data.done = false;
    g_mutex_lock(&data.mutex);
    g_main_context_invoke(
        nullptr,
        [](gpointer user_data) -> gboolean {
          auto* d = static_cast<CloseInvokeData*>(user_data);
          bool r = d->self->Close();
          g_mutex_lock(&d->mutex);
          d->result = r;
          d->done = true;
          g_cond_signal(&d->cond);
          g_mutex_unlock(&d->mutex);
          return G_SOURCE_REMOVE;
        },
        &data);
    while (!data.done) {
      g_cond_wait(&data.cond, &data.mutex);
    }
    g_mutex_unlock(&data.mutex);
    g_cond_clear(&data.cond);
    g_mutex_clear(&data.mutex);
    return data.result;
  }

  if (pimpl_->popover_) {
    gtk_popover_popdown(GTK_POPOVER(pimpl_->popover_));
    return true;
  }
  return false;
}

void* Menu::GetNativeObjectInternal() const { return pimpl_->gmenu_; }

#else

// GTK signal handlers → Event emission
static void OnGtkMenuItemActivate(GtkMenuItem* /*item*/, gpointer user_data) {
  MenuItem* menu_item = static_cast<MenuItem*>(user_data);
  if (!menu_item) {
    return;
  }
  menu_item->Emit(MenuItemClickedEvent(menu_item->GetId()));
}

// For checkbox and radio items we listen to "toggled" to avoid recursive
// activate emissions when GTK internally updates group state. For radio items,
// we only emit when the item becomes active.
static void OnGtkCheckMenuItemToggled(GtkCheckMenuItem* item, gpointer user_data) {
  MenuItem* menu_item = static_cast<MenuItem*>(user_data);
  if (!menu_item) {
    return;
  }
  gboolean active = gtk_check_menu_item_get_active(item);
  if (menu_item->GetType() == MenuItemType::Radio) {
    if (active) {
      menu_item->Emit(MenuItemClickedEvent(menu_item->GetId()));
    }
  } else {
    // Checkbox: emit on any toggle
    menu_item->Emit(MenuItemClickedEvent(menu_item->GetId()));
  }
}

static void OnGtkSubmenuMap(GtkWidget* /*submenu*/, gpointer user_data) {
  MenuItem* menu_item = static_cast<MenuItem*>(user_data);
  if (!menu_item) {
    return;
  }
  // Emit submenu opened on the item
  menu_item->Emit(MenuItemSubmenuOpenedEvent(menu_item->GetId()));
}

static void OnGtkSubmenuUnmap(GtkWidget* /*submenu*/, gpointer user_data) {
  MenuItem* menu_item = static_cast<MenuItem*>(user_data);
  if (!menu_item) {
    return;
  }
  // Emit submenu closed on the item
  menu_item->Emit(MenuItemSubmenuClosedEvent(menu_item->GetId()));
}

// Private implementation class for MenuItem
class MenuItem::Impl {
 public:
  Impl(MenuItemId id, GtkWidget* menu_item, MenuItemType type)
      : id_(id),
        gtk_menu_item_(menu_item),
        title_(""),
        tooltip_(""),
        type_(type),
        state_(MenuItemState::Unchecked),
        radio_group_(-1),
        accelerator_("", ModifierKey::None),
        activate_handler_id_(0),
        toggled_handler_id_(0) {
    // The parent GtkMenu owns the item and may destroy it before this object is
    // destroyed; let GTK clear the pointer instead of leaving it dangling.
    if (gtk_menu_item_) {
      g_object_add_weak_pointer(G_OBJECT(gtk_menu_item_), (gpointer*)&gtk_menu_item_);
    }
  }

  ~Impl() {
    if (gtk_menu_item_) {
      g_object_remove_weak_pointer(G_OBJECT(gtk_menu_item_), (gpointer*)&gtk_menu_item_);
    }
  }

  void ApplyRadioGroup() {
    if (!gtk_menu_item_ || type_ != MenuItemType::Radio || radio_group_ < 0) {
      return;
    }

    std::lock_guard<std::mutex> lock(s_group_map_mutex_);

    GSList* target_group = nullptr;
    auto it = s_group_map_.find(radio_group_);
    if (it != s_group_map_.end()) {
      target_group = it->second;
    } else {
      target_group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(gtk_menu_item_));
      s_group_map_[radio_group_] = target_group;
    }

    gtk_radio_menu_item_set_group(GTK_RADIO_MENU_ITEM(gtk_menu_item_), target_group);

    // Update stored head pointer after potential re-linking
    s_group_map_[radio_group_] = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(gtk_menu_item_));
  }

  MenuItemId id_;
  GtkWidget* gtk_menu_item_;
  std::optional<std::string> title_;
  std::shared_ptr<Image> image_;
  std::optional<std::string> tooltip_;
  MenuItemType type_;
  MenuItemState state_;
  int radio_group_;
  KeyboardAccelerator accelerator_;
  std::shared_ptr<Menu> submenu_;

  // Signal handler IDs for cleanup
  gulong activate_handler_id_;
  gulong toggled_handler_id_;

  // Shared map from logical group id to GTK group list
  static std::unordered_map<int, GSList*> s_group_map_;
  static std::mutex s_group_map_mutex_;
};

// Static member definitions
std::unordered_map<int, GSList*> MenuItem::Impl::s_group_map_;
std::mutex MenuItem::Impl::s_group_map_mutex_;

MenuItem::MenuItem(const std::string& label, MenuItemType type) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
  GtkWidget* gtk_item = nullptr;

  switch (type) {
    case MenuItemType::Separator:
      gtk_item = gtk_separator_menu_item_new();
      break;
    case MenuItemType::Checkbox:
      gtk_item = gtk_check_menu_item_new_with_label(label.c_str());
      break;
    case MenuItemType::Radio:
      gtk_item = gtk_radio_menu_item_new_with_label(nullptr, label.c_str());
      break;
    case MenuItemType::Normal:
    case MenuItemType::Submenu:
    default:
      gtk_item = gtk_menu_item_new_with_label(label.c_str());
      break;
  }

  pimpl_ = std::unique_ptr<Impl>(new Impl(id, gtk_item, type));

  if (!label.empty()) {
    pimpl_->title_ = label;
  } else {
    pimpl_->title_.reset();
  }

  // Connect signals for click/toggle events (except separators)
  if (gtk_item && type != MenuItemType::Separator) {
    if (type == MenuItemType::Checkbox || type == MenuItemType::Radio) {
      pimpl_->toggled_handler_id_ = g_signal_connect(G_OBJECT(gtk_item), "toggled",
                                                     G_CALLBACK(OnGtkCheckMenuItemToggled), this);
    } else {
      pimpl_->activate_handler_id_ =
          g_signal_connect(G_OBJECT(gtk_item), "activate", G_CALLBACK(OnGtkMenuItemActivate), this);
    }
  }
}

MenuItem::MenuItem(void* menu_item) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, (GtkWidget*)menu_item, MenuItemType::Normal));
  if (pimpl_->gtk_menu_item_ && pimpl_->type_ != MenuItemType::Separator) {
    const char* label = gtk_menu_item_get_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_));
    if (label && label[0] != '\0') {
      pimpl_->title_ = std::string(label);
    } else {
      pimpl_->title_.reset();
    }
  }

  if (pimpl_->gtk_menu_item_) {
    if (GTK_IS_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_)) {
      pimpl_->toggled_handler_id_ = g_signal_connect(G_OBJECT(pimpl_->gtk_menu_item_), "toggled",
                                                     G_CALLBACK(OnGtkCheckMenuItemToggled), this);
    } else {
      pimpl_->activate_handler_id_ = g_signal_connect(G_OBJECT(pimpl_->gtk_menu_item_), "activate",
                                                      G_CALLBACK(OnGtkMenuItemActivate), this);
    }
  }
}

MenuItem::~MenuItem() {
  // Disconnect signal handlers before destruction to prevent accessing freed memory
  if (pimpl_->gtk_menu_item_) {
    // Disconnect submenu map/unmap handlers first if they exist
    if (pimpl_->submenu_ && pimpl_->submenu_->GetNativeObject()) {
      GtkWidget* submenu_widget = (GtkWidget*)pimpl_->submenu_->GetNativeObject();
      if (submenu_widget && GTK_IS_WIDGET(submenu_widget)) {
        g_signal_handlers_disconnect_by_func(G_OBJECT(submenu_widget), (gpointer)OnGtkSubmenuMap,
                                             this);
        g_signal_handlers_disconnect_by_func(G_OBJECT(submenu_widget), (gpointer)OnGtkSubmenuUnmap,
                                             this);
      }
    }

    // Disconnect item-specific signal handlers
    if (pimpl_->activate_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_item_), pimpl_->activate_handler_id_);
      pimpl_->activate_handler_id_ = 0;
    }
    if (pimpl_->toggled_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_item_), pimpl_->toggled_handler_id_);
      pimpl_->toggled_handler_id_ = 0;
    }

    // Note: We don't destroy the gtk_menu_item_ here because it's owned by the parent Menu
    // and will be destroyed when the Menu container is destroyed. When that already
    // happened, the weak pointer left gtk_menu_item_ null and this block is skipped.
  }
}

MenuItemId MenuItem::GetId() const {
  return pimpl_->id_;
}

MenuItemType MenuItem::GetType() const {
  return pimpl_->type_;
}

void MenuItem::SetLabel(const std::optional<std::string>& label) {
  pimpl_->title_ = label;
  if (pimpl_->gtk_menu_item_ && pimpl_->type_ != MenuItemType::Separator) {
    const char* labelStr = label.has_value() ? label->c_str() : "";

    // Check if we have a custom box layout (with icon)
    GtkWidget* child = gtk_bin_get_child(GTK_BIN(pimpl_->gtk_menu_item_));
    if (child && GTK_IS_BOX(child)) {
      // Custom layout with icon - find the label widget and update it
      GList* children = gtk_container_get_children(GTK_CONTAINER(child));
      for (GList* iter = children; iter != nullptr; iter = iter->next) {
        GtkWidget* widget = GTK_WIDGET(iter->data);
        if (GTK_IS_LABEL(widget)) {
          gtk_label_set_text(GTK_LABEL(widget), labelStr);
          break;
        }
      }
      g_list_free(children);
    } else {
      // Simple label-only layout
      gtk_menu_item_set_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_), labelStr);
    }
  }
}

std::optional<std::string> MenuItem::GetLabel() const {
  return pimpl_->title_;
}

void MenuItem::SetIcon(std::shared_ptr<Image> image) {
  pimpl_->image_ = image;

  if (!pimpl_->gtk_menu_item_ || pimpl_->type_ == MenuItemType::Separator) {
    return;
  }

  // Get current label text to preserve it - prefer stored title over GTK widget
  std::string current_label;
  if (pimpl_->title_.has_value()) {
    current_label = pimpl_->title_.value();
  } else {
    // Fallback to GTK widget if title not set
    const char* label_text = gtk_menu_item_get_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_));
    current_label = label_text ? label_text : "";
  }

  // Remove existing child widget
  GtkWidget* existing_child = gtk_bin_get_child(GTK_BIN(pimpl_->gtk_menu_item_));
  if (existing_child) {
    gtk_container_remove(GTK_CONTAINER(pimpl_->gtk_menu_item_), existing_child);
  }

  if (image && image->GetNativeObject()) {
    // Create a horizontal box to hold icon and label
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);  // 6px spacing

    // Get the GdkPixbuf from the image
    GdkPixbuf* pixbuf = static_cast<GdkPixbuf*>(image->GetNativeObject());

    // Scale the icon to a reasonable menu size (16x16 is standard for menu items)
    const int icon_size = 16;
    GdkPixbuf* scaled_pixbuf = nullptr;

    int original_width = gdk_pixbuf_get_width(pixbuf);
    int original_height = gdk_pixbuf_get_height(pixbuf);

    if (original_width != icon_size || original_height != icon_size) {
      scaled_pixbuf = gdk_pixbuf_scale_simple(pixbuf, icon_size, icon_size, GDK_INTERP_BILINEAR);
    } else {
      scaled_pixbuf = gdk_pixbuf_copy(pixbuf);
    }

    // Create GtkImage from the pixbuf
    GtkWidget* gtk_image = gtk_image_new_from_pixbuf(scaled_pixbuf);
    g_object_unref(scaled_pixbuf);  // GtkImage takes its own reference

    // Create label widget
    GtkWidget* label = gtk_label_new(current_label.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);  // Left-align the label

    // Pack icon and label into box
    gtk_box_pack_start(GTK_BOX(box), gtk_image, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);

    // Add box to menu item
    gtk_container_add(GTK_CONTAINER(pimpl_->gtk_menu_item_), box);
    gtk_widget_show_all(box);
  } else {
    // No icon - restore simple label display
    GtkWidget* label = gtk_label_new(current_label.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_container_add(GTK_CONTAINER(pimpl_->gtk_menu_item_), label);
    gtk_widget_show(label);
  }
}

std::shared_ptr<Image> MenuItem::GetIcon() const {
  return pimpl_->image_;
}

void MenuItem::SetTooltip(const std::optional<std::string>& tooltip) {
  pimpl_->tooltip_ = tooltip;
  if (pimpl_->gtk_menu_item_) {
    if (tooltip.has_value()) {
      gtk_widget_set_tooltip_text(pimpl_->gtk_menu_item_, tooltip->c_str());
    } else {
      gtk_widget_set_tooltip_text(pimpl_->gtk_menu_item_, nullptr);
    }
  }
}

std::optional<std::string> MenuItem::GetTooltip() const {
  return pimpl_->tooltip_;
}

void MenuItem::SetAccelerator(const std::optional<KeyboardAccelerator>& accelerator) {
  if (accelerator.has_value()) {
    pimpl_->accelerator_ = *accelerator;
  } else {
    pimpl_->accelerator_ = KeyboardAccelerator("", ModifierKey::None);
  }
  // TODO: Implement GTK accelerator setting
}

KeyboardAccelerator MenuItem::GetAccelerator() const {
  return pimpl_->accelerator_;
}

void MenuItem::SetEnabled(bool enabled) {
  if (pimpl_->gtk_menu_item_) {
    gtk_widget_set_sensitive(pimpl_->gtk_menu_item_, enabled ? TRUE : FALSE);
  }
}

bool MenuItem::IsEnabled() const {
  if (pimpl_->gtk_menu_item_) {
    return gtk_widget_get_sensitive(pimpl_->gtk_menu_item_) == TRUE;
  }
  return true;
}

void MenuItem::SetState(MenuItemState state) {
  pimpl_->state_ = state;
  if (pimpl_->gtk_menu_item_) {
    if (pimpl_->type_ == MenuItemType::Checkbox) {
      // Update checked state
      gboolean active = (state == MenuItemState::Checked) ? TRUE : FALSE;
      // Block the "toggled" signal to prevent recursive triggering when setting active
      g_signal_handlers_block_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                      (gpointer)OnGtkCheckMenuItemToggled, this);
      gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_), active);
      g_signal_handlers_unblock_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                        (gpointer)OnGtkCheckMenuItemToggled, this);

      // Reflect tri-state (Mixed) visually using GTK's inconsistent state
      gtk_check_menu_item_set_inconsistent(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_),
                                           (state == MenuItemState::Mixed) ? TRUE : FALSE);
    } else if (pimpl_->type_ == MenuItemType::Radio) {
      gboolean active = (state == MenuItemState::Checked) ? TRUE : FALSE;
      // Block the "toggled" signal to prevent recursive triggering
      g_signal_handlers_block_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                      (gpointer)OnGtkCheckMenuItemToggled, this);
      gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_), active);
      g_signal_handlers_unblock_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                        (gpointer)OnGtkCheckMenuItemToggled, this);
    }
  }
}

MenuItemState MenuItem::GetState() const {
  // For checkbox and radio items, get the actual state from GTK widget
  if (pimpl_->gtk_menu_item_ &&
      (pimpl_->type_ == MenuItemType::Checkbox || pimpl_->type_ == MenuItemType::Radio)) {
    if (pimpl_->type_ == MenuItemType::Checkbox) {
      // If inconsistent is set, treat as Mixed regardless of active
      gboolean inconsistent =
          gtk_check_menu_item_get_inconsistent(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_));
      if (inconsistent) {
        return MenuItemState::Mixed;
      }
    }

    gboolean active = gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_));
    return active ? MenuItemState::Checked : MenuItemState::Unchecked;
  }
  return pimpl_->state_;
}

void MenuItem::SetRadioGroup(int group_id) {
  pimpl_->radio_group_ = group_id;
  pimpl_->ApplyRadioGroup();
}

int MenuItem::GetRadioGroup() const {
  return pimpl_->radio_group_;
}

void MenuItem::SetSubmenu(std::shared_ptr<Menu> submenu) {
  pimpl_->submenu_ = submenu;
  if (pimpl_->gtk_menu_item_ && submenu) {
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(pimpl_->gtk_menu_item_),
                              (GtkWidget*)submenu->GetNativeObject());

    // Emit submenu open/close events on the parent item when submenu
    // maps/unmaps (actual visibility on screen)
    GtkWidget* submenu_widget = (GtkWidget*)submenu->GetNativeObject();
    if (submenu_widget) {
      g_signal_connect(G_OBJECT(submenu_widget), "map", G_CALLBACK(OnGtkSubmenuMap), this);
      g_signal_connect(G_OBJECT(submenu_widget), "unmap", G_CALLBACK(OnGtkSubmenuUnmap), this);
    }
  }
}

std::shared_ptr<Menu> MenuItem::GetSubmenu() const {
  return pimpl_->submenu_;
}

void* MenuItem::GetNativeObjectInternal() const {
  return (void*)pimpl_->gtk_menu_item_;
}

// Private implementation class for Menu
class Menu::Impl {
 public:
  Impl(MenuId id, GtkWidget* menu)
      : id_(id), gtk_menu_(menu), map_handler_id_(0), unmap_handler_id_(0) {
    // A submenu is owned by the item it hangs off, so it too can be destroyed
    // from underneath this object.
    if (gtk_menu_) {
      g_object_add_weak_pointer(G_OBJECT(gtk_menu_), (gpointer*)&gtk_menu_);
    }
  }

  ~Impl() {
    if (pending_close_idle_id_ != 0) {
      g_source_remove(pending_close_idle_id_);
      pending_close_idle_id_ = 0;
    }
    if (gtk_menu_) {
      g_object_remove_weak_pointer(G_OBJECT(gtk_menu_), (gpointer*)&gtk_menu_);
    }
  }

  MenuId id_;
  GtkWidget* gtk_menu_;
  std::vector<std::shared_ptr<MenuItem>> items_;

  // Signal handler IDs for cleanup
  gulong map_handler_id_;
  gulong unmap_handler_id_;
  guint pending_close_idle_id_ = 0;

  // GTK unmaps a popup menu inside gtk_menu_shell_deactivate() immediately before
  // emitting the chosen GtkMenuItem's "activate" signal. Deferring MenuClosedEvent
  // to a high-priority idle callback lets MenuItemClickedEvent fire first.
  static void OnUnmap(GtkWidget* /*menu*/, gpointer user_data) {
    Menu* menu_obj = static_cast<Menu*>(user_data);
    if (!menu_obj || menu_obj->pimpl_->pending_close_idle_id_ != 0) {
      return;
    }
    menu_obj->pimpl_->pending_close_idle_id_ = g_idle_add_full(
        G_PRIORITY_HIGH,
        [](gpointer data) -> gboolean {
          Menu* self = static_cast<Menu*>(data);
          self->pimpl_->pending_close_idle_id_ = 0;
          self->Emit(MenuClosedEvent(self->GetId()));
          return G_SOURCE_REMOVE;
        },
        menu_obj, nullptr);
  }
};

static void OnGtkMenuMap(GtkWidget* /*menu*/, gpointer user_data) {
  Menu* menu_obj = static_cast<Menu*>(user_data);
  if (!menu_obj) {
    return;
  }
  detail::ValidateMenuItems(*menu_obj);
  menu_obj->Emit(MenuOpenedEvent(menu_obj->GetId()));
}

Menu::Menu() {
  MenuId id = IdAllocator::Allocate<Menu>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, gtk_menu_new()));
  // Connect menu map/unmap to emit open/close events when actually visible
  if (pimpl_->gtk_menu_) {
    pimpl_->map_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "map", G_CALLBACK(OnGtkMenuMap), this);
    pimpl_->unmap_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "unmap", G_CALLBACK(Impl::OnUnmap), this);
  }
}

Menu::Menu(void* menu) {
  MenuId id = IdAllocator::Allocate<Menu>();
  pimpl_ = std::unique_ptr<Impl>(new Impl(id, (GtkWidget*)menu));
  if (pimpl_->gtk_menu_) {
    pimpl_->map_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "map", G_CALLBACK(OnGtkMenuMap), this);
    pimpl_->unmap_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "unmap", G_CALLBACK(Impl::OnUnmap), this);
  }
}

Menu::~Menu() {
  // Disconnect signal handlers and properly clean up GTK widget
  if (pimpl_->gtk_menu_) {
    // Ensure menu is closed before destroying to prevent processing events on freed widget
    if (gtk_widget_get_visible(pimpl_->gtk_menu_)) {
      gtk_menu_popdown(GTK_MENU(pimpl_->gtk_menu_));
    }

    // Disconnect signal handlers before destroying to prevent accessing freed memory
    if (pimpl_->map_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_), pimpl_->map_handler_id_);
      pimpl_->map_handler_id_ = 0;
    }
    if (pimpl_->unmap_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_), pimpl_->unmap_handler_id_);
      pimpl_->unmap_handler_id_ = 0;
    }

    // Use gtk_widget_destroy() instead of g_object_unref() to properly clean up
    // the widget hierarchy and ensure all pending events are handled before destruction
    gtk_widget_destroy(pimpl_->gtk_menu_);
    pimpl_->gtk_menu_ = nullptr;
  }
}

MenuId Menu::GetId() const {
  return pimpl_->id_;
}

void Menu::AddItem(std::shared_ptr<MenuItem> item) {
  if (pimpl_->gtk_menu_ && item && item->GetNativeObject()) {
    pimpl_->items_.push_back(item);
    gtk_menu_shell_append(GTK_MENU_SHELL(pimpl_->gtk_menu_), (GtkWidget*)item->GetNativeObject());
  }
}

void Menu::InsertItem(size_t index, std::shared_ptr<MenuItem> item) {
  if (!item)
    return;

  if (index >= pimpl_->items_.size()) {
    AddItem(item);
    return;
  }

  pimpl_->items_.insert(pimpl_->items_.begin() + index, item);
  if (pimpl_->gtk_menu_ && item->GetNativeObject()) {
    gtk_menu_shell_insert(GTK_MENU_SHELL(pimpl_->gtk_menu_), (GtkWidget*)item->GetNativeObject(),
                          index);
  }
}

bool Menu::RemoveItem(std::shared_ptr<MenuItem> item) {
  if (pimpl_->gtk_menu_ && item && item->GetNativeObject()) {
    auto it = std::find(pimpl_->items_.begin(), pimpl_->items_.end(), item);
    if (it != pimpl_->items_.end()) {
      pimpl_->items_.erase(it);
      gtk_container_remove(GTK_CONTAINER(pimpl_->gtk_menu_), (GtkWidget*)item->GetNativeObject());
      return true;
    }
  }
  return false;
}

bool Menu::RemoveItemById(MenuItemId item_id) {
  for (auto& item : pimpl_->items_) {
    if (item->GetId() == item_id) {
      return RemoveItem(item);
    }
  }
  return false;
}

bool Menu::RemoveItemAt(size_t index) {
  if (index < pimpl_->items_.size()) {
    auto item = pimpl_->items_[index];
    return RemoveItem(item);
  }
  return false;
}

void Menu::Clear() {
  while (!pimpl_->items_.empty()) {
    RemoveItem(pimpl_->items_.back());
  }
}

void Menu::AddSeparator() {
  auto separator = std::make_shared<MenuItem>("", MenuItemType::Separator);
  AddItem(separator);
}

void Menu::InsertSeparator(size_t index) {
  auto separator = std::make_shared<MenuItem>("", MenuItemType::Separator);
  InsertItem(index, separator);
}

size_t Menu::GetItemCount() const {
  return pimpl_->items_.size();
}

std::shared_ptr<MenuItem> Menu::GetItemAt(size_t index) const {
  if (index < pimpl_->items_.size()) {
    return pimpl_->items_[index];
  }
  return nullptr;
}

std::shared_ptr<MenuItem> Menu::GetItemById(MenuItemId item_id) const {
  for (const auto& item : pimpl_->items_) {
    if (item->GetId() == item_id) {
      return item;
    }
  }
  return nullptr;
}

std::vector<std::shared_ptr<MenuItem>> Menu::GetAllItems() const {
  return pimpl_->items_;
}

bool Menu::Open(const PositioningStrategy& strategy, Placement placement) {
  // Ensure GTK operations run on the main thread (owner of default GMainContext)
  if (!g_main_context_is_owner(g_main_context_default())) {
    struct OpenInvokeData {
      Menu* self;
      PositioningStrategy strategy;
      Placement placement;
      bool result;
      GMutex mutex;
      GCond cond;
      bool done;
    } data{this, strategy, placement, false};

    g_mutex_init(&data.mutex);
    g_cond_init(&data.cond);
    data.done = false;

    g_mutex_lock(&data.mutex);
    g_main_context_invoke(
        nullptr,
        [](gpointer user_data) -> gboolean {
          OpenInvokeData* d = static_cast<OpenInvokeData*>(user_data);
          bool r = d->self->Open(d->strategy, d->placement);
          g_mutex_lock(&d->mutex);
          d->result = r;
          d->done = true;
          g_cond_signal(&d->cond);
          g_mutex_unlock(&d->mutex);
          return G_SOURCE_REMOVE;
        },
        &data);

    while (!data.done) {
      g_cond_wait(&data.cond, &data.mutex);
    }
    g_mutex_unlock(&data.mutex);
    g_cond_clear(&data.cond);
    g_mutex_clear(&data.mutex);
    return data.result;
  }

  if (!pimpl_->gtk_menu_) {
    return false;
  }

  gtk_widget_show_all(pimpl_->gtk_menu_);

  // Get GdkWindow from relative window if available, otherwise use root window
  GdkWindow* gdk_window = nullptr;
  GtkWindow* relative_gtk_window = nullptr;
  auto relative_window = strategy.GetRelativeWindow();
  if (relative_window) {
    // Window::GetNativeObject() hands out the toplevel GtkWidget*, not its GdkWindow:
    // passing it straight to a gdk_window_* call crashes.
    GtkWidget* widget = static_cast<GtkWidget*>(relative_window->GetNativeObject());
    if (widget && GTK_IS_WINDOW(widget)) {
      relative_gtk_window = GTK_WINDOW(widget);
      gdk_window = gtk_widget_get_window(widget);  // null until the window is realized
    }
  }
  if (!gdk_window) {
    gdk_window = gdk_get_default_root_window();
  }
  if (!gdk_window) {
    // No window available (e.g., Wayland without root window) → cannot show
    NATIVEAPI_LOG_WARN("Menu", "No GdkWindow available to show menu");
    return false;
  }

  GdkRectangle rectangle;

  switch (strategy.GetType()) {
    case PositioningStrategy::Type::Absolute:
      // Linux does not support Absolute positioning strategy
      NATIVEAPI_LOG_DEBUG("Menu", "Absolute positioning strategy is not supported on Linux");
      return false;

    case PositioningStrategy::Type::CursorPosition: {
      // Position relative to the window under the pointer to avoid coord space mismatches
      int x = 0, y = 0;
      GdkWindow* pointer_window = nullptr;
#if GTK_CHECK_VERSION(3, 20, 0)
      GdkDisplay* display = gdk_display_get_default();
      GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
      GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr;
      if (pointer) {
        pointer_window = gdk_device_get_window_at_position(pointer, &x, &y);
      }
#else
      GdkDeviceManager* devman = gdk_display_get_device_manager(gdk_display_get_default());
      GdkDevice* pointer = gdk_device_manager_get_client_pointer(devman);
      if (pointer) {
        GdkScreen* screen = nullptr;
        gdk_device_get_position(pointer, &screen, &x, &y);  // screen coords
        pointer_window = gdk_get_default_root_window();
      }
#endif
      if (pointer_window) {
        gdk_window = pointer_window;  // ensure rect coords match this window
      } else if (!gdk_window) {
        gdk_window = gdk_get_default_root_window();
      }

      rectangle.x = x;
      rectangle.y = y;
      rectangle.width = 1;
      rectangle.height = 1;
      break;
    }

    case PositioningStrategy::Type::Relative: {
      // Relative positioning
      Rectangle rect = strategy.GetRelativeRectangle();
      Point offset = strategy.GetRelativeOffset();
      Point position = Point{rect.x + offset.x, rect.y + offset.y};

      // If we have a relative window, adjust for frame extents and title bar
      if (relative_gtk_window && gdk_window) {
        // Content bounds and the offset are screen logical coordinates.
        // popup_at_rect expects GdkWindow-local logical coordinates: subtract
        // its origin once, without multiplying by the monitor scale again.
        gint origin_x = 0, origin_y = 0;
        gdk_window_get_origin(gdk_window, &origin_x, &origin_y);
        rectangle.x = static_cast<int>(position.x - origin_x);
        rectangle.y = static_cast<int>(position.y - origin_y);
      } else {
        // Relative to rectangle (no window) - use root window coordinates
        rectangle.x = static_cast<int>(position.x);
        rectangle.y = static_cast<int>(position.y);
      }

      // Set rectangle dimensions
      rectangle.width = 1;
      rectangle.height = 1;
      break;
    }

    default:
      return false;
  }

  // Map placement to GDK gravity (menu anchor)
  GdkGravity menu_anchor = GDK_GRAVITY_NORTH_WEST;

  switch (placement) {
    case Placement::TopStart:
    case Placement::Top:
      menu_anchor = GDK_GRAVITY_SOUTH_WEST;
      break;
    case Placement::TopEnd:
      menu_anchor = GDK_GRAVITY_SOUTH_EAST;
      break;
    case Placement::BottomStart:
    case Placement::Bottom:
      menu_anchor = GDK_GRAVITY_NORTH_WEST;
      break;
    case Placement::BottomEnd:
      menu_anchor = GDK_GRAVITY_NORTH_EAST;
      break;
    case Placement::LeftStart:
    case Placement::Left:
      menu_anchor = GDK_GRAVITY_NORTH_EAST;
      break;
    case Placement::LeftEnd:
      menu_anchor = GDK_GRAVITY_SOUTH_EAST;
      break;
    case Placement::RightStart:
    case Placement::Right:
      menu_anchor = GDK_GRAVITY_NORTH_WEST;
      break;
    case Placement::RightEnd:
      menu_anchor = GDK_GRAVITY_SOUTH_WEST;
      break;
  }

  // Position menu using gtk_menu_popup_at_rect
  gtk_menu_popup_at_rect(GTK_MENU(pimpl_->gtk_menu_), gdk_window, &rectangle,
                         GDK_GRAVITY_NORTH_WEST, menu_anchor, nullptr);

  return true;
}

bool Menu::Close() {
  // Ensure GTK operations run on the main thread
  if (!g_main_context_is_owner(g_main_context_default())) {
    struct CloseInvokeData {
      Menu* self;
      bool result;
      GMutex mutex;
      GCond cond;
      bool done;
    } data{this, false};

    g_mutex_init(&data.mutex);
    g_cond_init(&data.cond);
    data.done = false;

    g_mutex_lock(&data.mutex);
    g_main_context_invoke(
        nullptr,
        [](gpointer user_data) -> gboolean {
          CloseInvokeData* d = static_cast<CloseInvokeData*>(user_data);
          bool r = d->self->Close();
          g_mutex_lock(&d->mutex);
          d->result = r;
          d->done = true;
          g_cond_signal(&d->cond);
          g_mutex_unlock(&d->mutex);
          return G_SOURCE_REMOVE;
        },
        &data);

    while (!data.done) {
      g_cond_wait(&data.cond, &data.mutex);
    }
    g_mutex_unlock(&data.mutex);
    g_cond_clear(&data.cond);
    g_mutex_clear(&data.mutex);
    return data.result;
  }

  if (pimpl_->gtk_menu_) {
    gtk_menu_popdown(GTK_MENU(pimpl_->gtk_menu_));
    return true;
  }
  return false;
}

void* Menu::GetNativeObjectInternal() const {
  return (void*)pimpl_->gtk_menu_;
}

#endif

}  // namespace nativeapi
