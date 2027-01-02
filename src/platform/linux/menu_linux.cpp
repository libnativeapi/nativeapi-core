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

namespace {

template <typename Fn>
bool RunOnMainContext(Fn&& fn) {
  if (g_main_context_is_owner(g_main_context_default())) {
    return fn();
  }
  struct InvokeData {
    Fn* fn;
    bool result = false;
    GMutex mutex;
    GCond cond;
    bool done = false;
  } data{&fn};
  g_mutex_init(&data.mutex);
  g_cond_init(&data.cond);
  g_mutex_lock(&data.mutex);
  g_main_context_invoke(
      nullptr,
      +[](gpointer user_data) -> gboolean {
        auto* d = static_cast<InvokeData*>(user_data);
        const bool r = (*d->fn)();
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

#if NATIVEAPI_GTK4

std::string FormatGtkAccelerator(const KeyboardAccelerator& accel) {
  if (accel.IsEmpty()) {
    return "";
  }

  std::string result;
  if ((accel.modifiers & ModifierKey::Ctrl) != ModifierKey::None) result += "<Control>";
  if ((accel.modifiers & ModifierKey::Shift) != ModifierKey::None) result += "<Shift>";
  if ((accel.modifiers & ModifierKey::Alt) != ModifierKey::None) result += "<Alt>";
  if ((accel.modifiers & ModifierKey::Meta) != ModifierKey::None) result += "<Super>";

  std::string key = accel.key;
  std::string lower = key;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

  if (key.size() == 1) {
    const char c = key[0];
    if (c >= 'A' && c <= 'Z') {
      key = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    } else {
      switch (c) {
        case ' ': key = "space"; break;
        case '+': key = "plus"; break;
        case '-': key = "minus"; break;
        case '=': key = "equal"; break;
        case ',': key = "comma"; break;
        case '.': key = "period"; break;
        case '/': key = "slash"; break;
        case '\\': key = "backslash"; break;
        case '[': key = "bracketleft"; break;
        case ']': key = "bracketright"; break;
        case ';': key = "semicolon"; break;
        case '\'': key = "apostrophe"; break;
        case '`': key = "grave"; break;
        default: break;
      }
    }
  } else {
    static const std::unordered_map<std::string, const char*> kNamedKeys = {
        {"enter", "Return"},      {"return", "Return"},      {"esc", "Escape"},
        {"escape", "Escape"},     {"tab", "Tab"},            {"space", "space"},
        {"backspace", "BackSpace"}, {"delete", "Delete"},    {"del", "Delete"},
        {"insert", "Insert"},     {"ins", "Insert"},         {"home", "Home"},
        {"end", "End"},           {"pageup", "Page_Up"},     {"page_up", "Page_Up"},
        {"pagedown", "Page_Down"}, {"page_down", "Page_Down"}, {"up", "Up"},
        {"arrowup", "Up"},        {"down", "Down"},          {"arrowdown", "Down"},
        {"left", "Left"},         {"arrowleft", "Left"},     {"right", "Right"},
        {"arrowright", "Right"},  {"plus", "plus"},          {"minus", "minus"},
        {"equal", "equal"},       {"comma", "comma"},        {"period", "period"},
        {"slash", "slash"},       {"backslash", "backslash"},
    };
    auto it = kNamedKeys.find(lower);
    if (it != kNamedKeys.end()) {
      key = it->second;
    }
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

struct GMenuPopulateTarget {
  GActionMap* action_map = nullptr;
  const char* prefix = "menu.";
  GtkApplication* gtk_app = nullptr;  // non-null when populating an application menubar
  std::shared_ptr<std::vector<std::weak_ptr<MenuItem>>> all_items;
  std::vector<std::string>* registered_actions = nullptr;
  int action_index = 0;
};

void PopulateGMenuModel(GMenu* target,
                        const std::vector<std::shared_ptr<MenuItem>>& items,
                        GMenuPopulateTarget& ctx) {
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
      PopulateGMenuModel(sub_model, sub->GetAllItems(), ctx);
      g_menu_append_submenu(section, label.c_str(), G_MENU_MODEL(sub_model));
      g_object_unref(sub_model);
      continue;
    }

    const MenuItemId item_id = item->GetId();
    const std::string action_name = ctx.gtk_app
                                        ? ("nativeapi-item-" + std::to_string(item_id))
                                        : ("item" + std::to_string(ctx.action_index++));
    const std::string full_action = std::string(ctx.prefix) + action_name;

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
      std::weak_ptr<MenuItem> item;
      std::shared_ptr<std::vector<std::weak_ptr<MenuItem>>> all_items;
    };
    auto* action_ctx = new ActionCtx{item, ctx.all_items};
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
          }
          mi->Emit(MenuItemClickedEvent(mi->GetId()));
        }),
        action_ctx, +[](gpointer data, GClosure*) { delete static_cast<ActionCtx*>(data); },
        static_cast<GConnectFlags>(0));

    g_action_map_add_action(ctx.action_map, G_ACTION(action));
    if (ctx.gtk_app) {
      auto bound = std::make_unique<BoundMenuItemAction>();
      bound->Bind(ctx.gtk_app, action, action_name);
      BoundActionsMap()[item_id] = std::move(bound);
    }
    g_object_unref(action);

    if (ctx.gtk_app) {
      ApplyAcceleratorToApp(ctx.gtk_app, action_name, item->GetAccelerator());
      if (ctx.registered_actions) {
        ctx.registered_actions->push_back(action_name);
      }
    }
    if (ctx.all_items) {
      ctx.all_items->push_back(item);
    }

    GMenuItem* gitem = g_menu_item_new(label.c_str(), full_action.c_str());
    if (!ctx.gtk_app) {
      const std::string gtk_accel = FormatGtkAccelerator(item->GetAccelerator());
      if (!gtk_accel.empty()) {
        g_menu_item_set_attribute(gitem, "accel", "s", gtk_accel.c_str());
      }
    }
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

#else

void OnGtkMenuItemActivate(GtkMenuItem*, gpointer user_data) {
  if (auto* menu_item = static_cast<MenuItem*>(user_data)) {
    menu_item->Emit(MenuItemClickedEvent(menu_item->GetId()));
  }
}

void OnGtkCheckMenuItemToggled(GtkCheckMenuItem* item, gpointer user_data) {
  auto* menu_item = static_cast<MenuItem*>(user_data);
  if (!menu_item) {
    return;
  }
  if (menu_item->GetType() != MenuItemType::Radio || gtk_check_menu_item_get_active(item)) {
    menu_item->Emit(MenuItemClickedEvent(menu_item->GetId()));
  }
}

void OnGtkSubmenuMap(GtkWidget*, gpointer user_data) {
  if (auto* menu_item = static_cast<MenuItem*>(user_data)) {
    menu_item->Emit(MenuItemSubmenuOpenedEvent(menu_item->GetId()));
  }
}

void OnGtkSubmenuUnmap(GtkWidget*, gpointer user_data) {
  if (auto* menu_item = static_cast<MenuItem*>(user_data)) {
    menu_item->Emit(MenuItemSubmenuClosedEvent(menu_item->GetId()));
  }
}

#endif

}  // namespace

#if NATIVEAPI_GTK4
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
  GMenuPopulateTarget ctx;
  ctx.action_map = G_ACTION_MAP(gtk_app);
  ctx.prefix = "app.";
  ctx.gtk_app = gtk_app;
  ctx.all_items = std::make_shared<std::vector<std::weak_ptr<MenuItem>>>();
  ctx.registered_actions = &registered_actions;
  PopulateGMenuModel(G_MENU(native), menu->GetAllItems(), ctx);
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
#endif

class MenuItem::Impl {
 public:
#if NATIVEAPI_GTK4
  Impl(MenuItemId id, MenuItemType type) : id_(id), type_(type) {}

  ~Impl() {
    UnregisterBoundActionForItem(id_, true);
    if (gmenu_item_) {
      g_object_unref(gmenu_item_);
      gmenu_item_ = nullptr;
    }
  }
#else
  Impl(MenuItemId id, GtkWidget* menu_item, MenuItemType type)
      : id_(id), type_(type), gtk_menu_item_(menu_item) {
    if (gtk_menu_item_) {
      g_object_add_weak_pointer(G_OBJECT(gtk_menu_item_),
                                reinterpret_cast<gpointer*>(&gtk_menu_item_));
    }
  }

  ~Impl() {
    if (gtk_menu_item_) {
      g_object_remove_weak_pointer(G_OBJECT(gtk_menu_item_),
                                   reinterpret_cast<gpointer*>(&gtk_menu_item_));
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
    s_group_map_[radio_group_] = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(gtk_menu_item_));
  }

  static std::unordered_map<int, GSList*> s_group_map_;
  static std::mutex s_group_map_mutex_;
#endif

  MenuItemId id_;
  std::optional<std::string> title_;
  std::shared_ptr<Image> image_;
  std::optional<std::string> tooltip_;
  MenuItemType type_;
  MenuItemState state_ = MenuItemState::Unchecked;
  int radio_group_ = -1;
  KeyboardAccelerator accelerator_{"", ModifierKey::None};
  std::shared_ptr<Menu> submenu_;

#if NATIVEAPI_GTK4
  bool enabled_ = true;
  GMenuItem* gmenu_item_ = nullptr;
#else
  GtkWidget* gtk_menu_item_ = nullptr;
  gulong activate_handler_id_ = 0;
  gulong toggled_handler_id_ = 0;
#endif
};

#if !NATIVEAPI_GTK4
std::unordered_map<int, GSList*> MenuItem::Impl::s_group_map_;
std::mutex MenuItem::Impl::s_group_map_mutex_;
#endif

MenuItem::MenuItem(const std::string& label, MenuItemType type) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
#if NATIVEAPI_GTK4
  pimpl_ = std::make_unique<Impl>(id, type);
  if (!label.empty()) {
    pimpl_->title_ = label;
  }
  if (type != MenuItemType::Separator) {
    pimpl_->gmenu_item_ = g_menu_item_new(label.c_str(), nullptr);
  }
#else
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
  pimpl_ = std::make_unique<Impl>(id, gtk_item, type);
  if (!label.empty()) {
    pimpl_->title_ = label;
  }
  if (gtk_item && type != MenuItemType::Separator) {
    if (type == MenuItemType::Checkbox || type == MenuItemType::Radio) {
      pimpl_->toggled_handler_id_ = g_signal_connect(G_OBJECT(gtk_item), "toggled",
                                                     G_CALLBACK(OnGtkCheckMenuItemToggled), this);
    } else {
      pimpl_->activate_handler_id_ =
          g_signal_connect(G_OBJECT(gtk_item), "activate", G_CALLBACK(OnGtkMenuItemActivate), this);
    }
  }
#endif
}

MenuItem::MenuItem(void* menu_item) {
  MenuItemId id = IdAllocator::Allocate<MenuItem>();
#if NATIVEAPI_GTK4
  pimpl_ = std::make_unique<Impl>(id, MenuItemType::Normal);
  if (menu_item && G_IS_MENU_ITEM(menu_item)) {
    pimpl_->gmenu_item_ = G_MENU_ITEM(g_object_ref(menu_item));
    const gchar* label = nullptr;
    if (g_menu_item_get_attribute(pimpl_->gmenu_item_, G_MENU_ATTRIBUTE_LABEL, "&s", &label) &&
        label && label[0] != '\0') {
      pimpl_->title_ = std::string(label);
    }
  }
#else
  pimpl_ = std::make_unique<Impl>(id, static_cast<GtkWidget*>(menu_item), MenuItemType::Normal);
  if (pimpl_->gtk_menu_item_) {
    const char* label = gtk_menu_item_get_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_));
    if (label && label[0] != '\0') {
      pimpl_->title_ = std::string(label);
    }
    if (GTK_IS_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_)) {
      pimpl_->toggled_handler_id_ = g_signal_connect(G_OBJECT(pimpl_->gtk_menu_item_), "toggled",
                                                     G_CALLBACK(OnGtkCheckMenuItemToggled), this);
    } else {
      pimpl_->activate_handler_id_ = g_signal_connect(G_OBJECT(pimpl_->gtk_menu_item_), "activate",
                                                      G_CALLBACK(OnGtkMenuItemActivate), this);
    }
  }
#endif
}

MenuItem::~MenuItem() {
#if !NATIVEAPI_GTK4
  if (pimpl_->gtk_menu_item_) {
    if (pimpl_->submenu_ && pimpl_->submenu_->GetNativeObject()) {
      auto* submenu_widget = static_cast<GtkWidget*>(pimpl_->submenu_->GetNativeObject());
      if (submenu_widget && GTK_IS_WIDGET(submenu_widget)) {
        g_signal_handlers_disconnect_by_func(G_OBJECT(submenu_widget),
                                             reinterpret_cast<gpointer>(OnGtkSubmenuMap), this);
        g_signal_handlers_disconnect_by_func(G_OBJECT(submenu_widget),
                                             reinterpret_cast<gpointer>(OnGtkSubmenuUnmap), this);
      }
    }
    if (pimpl_->activate_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_item_), pimpl_->activate_handler_id_);
      pimpl_->activate_handler_id_ = 0;
    }
    if (pimpl_->toggled_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_item_), pimpl_->toggled_handler_id_);
      pimpl_->toggled_handler_id_ = 0;
    }
  }
#endif
}

MenuItemId MenuItem::GetId() const { return pimpl_->id_; }
MenuItemType MenuItem::GetType() const { return pimpl_->type_; }
std::optional<std::string> MenuItem::GetLabel() const { return pimpl_->title_; }
std::shared_ptr<Image> MenuItem::GetIcon() const { return pimpl_->image_; }
std::optional<std::string> MenuItem::GetTooltip() const { return pimpl_->tooltip_; }
KeyboardAccelerator MenuItem::GetAccelerator() const { return pimpl_->accelerator_; }
int MenuItem::GetRadioGroup() const { return pimpl_->radio_group_; }
std::shared_ptr<Menu> MenuItem::GetSubmenu() const { return pimpl_->submenu_; }
bool MenuItem::SetRole(MenuItemRole role) { return role == MenuItemRole::None; }
MenuItemRole MenuItem::GetRole() const { return MenuItemRole::None; }

void MenuItem::SetLabel(const std::optional<std::string>& label) {
  pimpl_->title_ = label;
  const char* label_str = label.has_value() ? label->c_str() : "";
#if NATIVEAPI_GTK4
  if (pimpl_->gmenu_item_) {
    g_menu_item_set_label(pimpl_->gmenu_item_, label_str);
  }
#else
  if (pimpl_->gtk_menu_item_ && pimpl_->type_ != MenuItemType::Separator) {
    GtkWidget* child = gtk_bin_get_child(GTK_BIN(pimpl_->gtk_menu_item_));
    if (child && GTK_IS_BOX(child)) {
      GList* children = gtk_container_get_children(GTK_CONTAINER(child));
      for (GList* iter = children; iter != nullptr; iter = iter->next) {
        GtkWidget* widget = GTK_WIDGET(iter->data);
        if (GTK_IS_LABEL(widget)) {
          gtk_label_set_text(GTK_LABEL(widget), label_str);
          break;
        }
      }
      g_list_free(children);
    } else {
      gtk_menu_item_set_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_), label_str);
    }
  }
#endif
}

void MenuItem::SetIcon(std::shared_ptr<Image> image) {
  pimpl_->image_ = std::move(image);
#if !NATIVEAPI_GTK4
  if (!pimpl_->gtk_menu_item_ || pimpl_->type_ == MenuItemType::Separator) {
    return;
  }
  std::string current_label;
  if (pimpl_->title_.has_value()) {
    current_label = pimpl_->title_.value();
  } else {
    const char* label_text = gtk_menu_item_get_label(GTK_MENU_ITEM(pimpl_->gtk_menu_item_));
    current_label = label_text ? label_text : "";
  }
  if (GtkWidget* existing_child = gtk_bin_get_child(GTK_BIN(pimpl_->gtk_menu_item_))) {
    gtk_container_remove(GTK_CONTAINER(pimpl_->gtk_menu_item_), existing_child);
  }
  if (pimpl_->image_ && pimpl_->image_->GetNativeObject()) {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GdkPixbuf* pixbuf = static_cast<GdkPixbuf*>(pimpl_->image_->GetNativeObject());
    const int icon_size = 16;
    GdkPixbuf* scaled_pixbuf = (gdk_pixbuf_get_width(pixbuf) != icon_size ||
                                gdk_pixbuf_get_height(pixbuf) != icon_size)
                                   ? gdk_pixbuf_scale_simple(pixbuf, icon_size, icon_size,
                                                             GDK_INTERP_BILINEAR)
                                   : gdk_pixbuf_copy(pixbuf);
    GtkWidget* gtk_image = gtk_image_new_from_pixbuf(scaled_pixbuf);
    g_object_unref(scaled_pixbuf);
    GtkWidget* label = gtk_label_new(current_label.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_box_pack_start(GTK_BOX(box), gtk_image, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), label, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(pimpl_->gtk_menu_item_), box);
    gtk_widget_show_all(box);
  } else {
    GtkWidget* label = gtk_label_new(current_label.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_container_add(GTK_CONTAINER(pimpl_->gtk_menu_item_), label);
    gtk_widget_show(label);
  }
#endif
}

void MenuItem::SetTooltip(const std::optional<std::string>& tooltip) {
  pimpl_->tooltip_ = tooltip;
#if !NATIVEAPI_GTK4
  if (pimpl_->gtk_menu_item_) {
    gtk_widget_set_tooltip_text(pimpl_->gtk_menu_item_, tooltip.has_value() ? tooltip->c_str() : nullptr);
  }
#endif
}

void MenuItem::SetAccelerator(const std::optional<KeyboardAccelerator>& accelerator) {
  pimpl_->accelerator_ =
      accelerator.has_value() ? *accelerator : KeyboardAccelerator("", ModifierKey::None);
#if NATIVEAPI_GTK4
  auto& map = BoundActionsMap();
  auto it = map.find(pimpl_->id_);
  if (it != map.end() && it->second->app) {
    ApplyAcceleratorToApp(it->second->app, it->second->action_name, pimpl_->accelerator_);
  }
#endif
}

void MenuItem::SetEnabled(bool enabled) {
#if NATIVEAPI_GTK4
  pimpl_->enabled_ = enabled;
  auto& map = BoundActionsMap();
  auto it = map.find(pimpl_->id_);
  if (it != map.end() && it->second->action) {
    g_simple_action_set_enabled(it->second->action, enabled ? TRUE : FALSE);
  }
#else
  if (pimpl_->gtk_menu_item_) {
    gtk_widget_set_sensitive(pimpl_->gtk_menu_item_, enabled ? TRUE : FALSE);
  }
#endif
}

bool MenuItem::IsEnabled() const {
#if NATIVEAPI_GTK4
  return pimpl_->enabled_;
#else
  return pimpl_->gtk_menu_item_ ? gtk_widget_get_sensitive(pimpl_->gtk_menu_item_) == TRUE : true;
#endif
}

void MenuItem::SetState(MenuItemState state) {
  pimpl_->state_ = state;
#if NATIVEAPI_GTK4
  if (pimpl_->type_ == MenuItemType::Checkbox || pimpl_->type_ == MenuItemType::Radio) {
    auto& map = BoundActionsMap();
    auto it = map.find(pimpl_->id_);
    if (it != map.end() && it->second->action) {
      g_simple_action_set_state(
          it->second->action,
          g_variant_new_boolean(state == MenuItemState::Checked ? TRUE : FALSE));
    }
  }
#else
  if (pimpl_->gtk_menu_item_ &&
      (pimpl_->type_ == MenuItemType::Checkbox || pimpl_->type_ == MenuItemType::Radio)) {
    const gboolean active = (state == MenuItemState::Checked) ? TRUE : FALSE;
    g_signal_handlers_block_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                    reinterpret_cast<gpointer>(OnGtkCheckMenuItemToggled), this);
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_), active);
    g_signal_handlers_unblock_by_func(G_OBJECT(pimpl_->gtk_menu_item_),
                                      reinterpret_cast<gpointer>(OnGtkCheckMenuItemToggled), this);
    if (pimpl_->type_ == MenuItemType::Checkbox) {
      gtk_check_menu_item_set_inconsistent(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_),
                                           (state == MenuItemState::Mixed) ? TRUE : FALSE);
    }
  }
#endif
}

MenuItemState MenuItem::GetState() const {
#if !NATIVEAPI_GTK4
  if (pimpl_->gtk_menu_item_ &&
      (pimpl_->type_ == MenuItemType::Checkbox || pimpl_->type_ == MenuItemType::Radio)) {
    if (pimpl_->type_ == MenuItemType::Checkbox &&
        gtk_check_menu_item_get_inconsistent(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_))) {
      return MenuItemState::Mixed;
    }
    return gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(pimpl_->gtk_menu_item_))
               ? MenuItemState::Checked
               : MenuItemState::Unchecked;
  }
#endif
  return pimpl_->state_;
}

void MenuItem::SetRadioGroup(int group_id) {
  pimpl_->radio_group_ = group_id;
#if !NATIVEAPI_GTK4
  pimpl_->ApplyRadioGroup();
#endif
}

void MenuItem::SetSubmenu(std::shared_ptr<Menu> submenu) {
  pimpl_->submenu_ = std::move(submenu);
#if !NATIVEAPI_GTK4
  if (pimpl_->gtk_menu_item_ && pimpl_->submenu_) {
    auto* submenu_widget = static_cast<GtkWidget*>(pimpl_->submenu_->GetNativeObject());
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(pimpl_->gtk_menu_item_), submenu_widget);
    if (submenu_widget) {
      g_signal_connect(G_OBJECT(submenu_widget), "map", G_CALLBACK(OnGtkSubmenuMap), this);
      g_signal_connect(G_OBJECT(submenu_widget), "unmap", G_CALLBACK(OnGtkSubmenuUnmap), this);
    }
  }
#endif
}

void* MenuItem::GetNativeObjectInternal() const {
#if NATIVEAPI_GTK4
  return pimpl_->gmenu_item_;
#else
  return pimpl_->gtk_menu_item_;
#endif
}

class Menu::Impl {
 public:
#if NATIVEAPI_GTK4
  explicit Impl(MenuId id, GMenu* gmenu)
      : id_(id), gmenu_(gmenu ? G_MENU(g_object_ref(gmenu)) : g_menu_new()) {}
#else
  Impl(MenuId id, GtkWidget* menu) : id_(id), gtk_menu_(menu) {
    if (gtk_menu_) {
      g_object_add_weak_pointer(G_OBJECT(gtk_menu_), reinterpret_cast<gpointer*>(&gtk_menu_));
    }
  }
#endif

  ~Impl() {
    if (pending_close_idle_id_ != 0) {
      g_source_remove(pending_close_idle_id_);
      pending_close_idle_id_ = 0;
    }
#if NATIVEAPI_GTK4
    DetachPopover();
    if (gmenu_) {
      g_object_unref(gmenu_);
      gmenu_ = nullptr;
    }
#else
    if (gtk_menu_) {
      g_object_remove_weak_pointer(G_OBJECT(gtk_menu_), reinterpret_cast<gpointer*>(&gtk_menu_));
    }
#endif
  }

#if NATIVEAPI_GTK4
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
    action_items_.reset();
  }
#endif

  static void OnMap(GtkWidget*, gpointer user_data) {
    if (auto* menu_obj = static_cast<Menu*>(user_data)) {
      detail::ValidateMenuItems(*menu_obj);
      menu_obj->Emit(MenuOpenedEvent(menu_obj->GetId()));
    }
  }

  // Defer MenuClosedEvent to a high-priority idle callback so MenuItemClickedEvent fires first.
  static void ScheduleDeferredClose(Menu* menu_obj) {
    if (!menu_obj || menu_obj->pimpl_->pending_close_idle_id_ != 0) {
      return;
    }
    menu_obj->pimpl_->pending_close_idle_id_ = g_idle_add_full(
        G_PRIORITY_HIGH,
        +[](gpointer data) -> gboolean {
          auto* self = static_cast<Menu*>(data);
          self->pimpl_->pending_close_idle_id_ = 0;
          self->Emit(MenuClosedEvent(self->GetId()));
          return G_SOURCE_REMOVE;
        },
        menu_obj, nullptr);
  }

#if NATIVEAPI_GTK4
  static void OnClosed(GtkPopover*, gpointer user_data) {
    ScheduleDeferredClose(static_cast<Menu*>(user_data));
  }
#else
  static void OnUnmap(GtkWidget*, gpointer user_data) {
    ScheduleDeferredClose(static_cast<Menu*>(user_data));
  }
#endif

  MenuId id_;
  std::vector<std::shared_ptr<MenuItem>> items_;
  gulong map_handler_id_ = 0;
  guint pending_close_idle_id_ = 0;

#if NATIVEAPI_GTK4
  GMenu* gmenu_ = nullptr;
  GtkWidget* popover_ = nullptr;
  GSimpleActionGroup* action_group_ = nullptr;
  std::shared_ptr<std::vector<std::weak_ptr<MenuItem>>> action_items_;
  gulong closed_handler_id_ = 0;
#else
  GtkWidget* gtk_menu_ = nullptr;
  gulong unmap_handler_id_ = 0;
#endif
};

Menu::Menu() : Menu(nullptr) {}

Menu::Menu(void* menu) {
  MenuId id = IdAllocator::Allocate<Menu>();
#if NATIVEAPI_GTK4
  GMenu* gmenu = (menu && G_IS_MENU(menu)) ? G_MENU(menu) : nullptr;
  pimpl_ = std::make_unique<Impl>(id, gmenu);
#else
  GtkWidget* gtk_menu = menu ? static_cast<GtkWidget*>(menu) : gtk_menu_new();
  pimpl_ = std::make_unique<Impl>(id, gtk_menu);
  if (pimpl_->gtk_menu_) {
    pimpl_->map_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "map", G_CALLBACK(Impl::OnMap), this);
    pimpl_->unmap_handler_id_ =
        g_signal_connect(G_OBJECT(pimpl_->gtk_menu_), "unmap", G_CALLBACK(Impl::OnUnmap), this);
  }
#endif
}

Menu::~Menu() {
#if !NATIVEAPI_GTK4
  if (pimpl_->gtk_menu_) {
    if (gtk_widget_get_visible(pimpl_->gtk_menu_)) {
      gtk_menu_popdown(GTK_MENU(pimpl_->gtk_menu_));
    }
    if (pimpl_->map_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_), pimpl_->map_handler_id_);
      pimpl_->map_handler_id_ = 0;
    }
    if (pimpl_->unmap_handler_id_ > 0) {
      g_signal_handler_disconnect(G_OBJECT(pimpl_->gtk_menu_), pimpl_->unmap_handler_id_);
      pimpl_->unmap_handler_id_ = 0;
    }
    gtk_widget_destroy(pimpl_->gtk_menu_);
    pimpl_->gtk_menu_ = nullptr;
  }
#endif
}

MenuId Menu::GetId() const { return pimpl_->id_; }

void Menu::AddItem(std::shared_ptr<MenuItem> item) {
  if (!item) return;
#if NATIVEAPI_GTK4
  pimpl_->items_.push_back(std::move(item));
#else
  if (pimpl_->gtk_menu_ && item->GetNativeObject()) {
    pimpl_->items_.push_back(item);
    gtk_menu_shell_append(GTK_MENU_SHELL(pimpl_->gtk_menu_),
                          static_cast<GtkWidget*>(item->GetNativeObject()));
  }
#endif
}

void Menu::InsertItem(size_t index, std::shared_ptr<MenuItem> item) {
  if (!item) return;
  if (index >= pimpl_->items_.size()) {
    AddItem(std::move(item));
    return;
  }
#if NATIVEAPI_GTK4
  pimpl_->items_.insert(pimpl_->items_.begin() + index, std::move(item));
#else
  pimpl_->items_.insert(pimpl_->items_.begin() + index, item);
  if (pimpl_->gtk_menu_ && item->GetNativeObject()) {
    gtk_menu_shell_insert(GTK_MENU_SHELL(pimpl_->gtk_menu_),
                          static_cast<GtkWidget*>(item->GetNativeObject()), index);
  }
#endif
}

bool Menu::RemoveItem(std::shared_ptr<MenuItem> item) {
  if (!item) return false;
#if !NATIVEAPI_GTK4
  if (!pimpl_->gtk_menu_ || !item->GetNativeObject()) return false;
#endif
  auto it = std::find(pimpl_->items_.begin(), pimpl_->items_.end(), item);
  if (it == pimpl_->items_.end()) return false;
  pimpl_->items_.erase(it);
#if !NATIVEAPI_GTK4
  gtk_container_remove(GTK_CONTAINER(pimpl_->gtk_menu_),
                       static_cast<GtkWidget*>(item->GetNativeObject()));
#endif
  return true;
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
  return index < pimpl_->items_.size() ? RemoveItem(pimpl_->items_[index]) : false;
}

void Menu::Clear() {
#if NATIVEAPI_GTK4
  pimpl_->items_.clear();
#else
  while (!pimpl_->items_.empty()) {
    RemoveItem(pimpl_->items_.back());
  }
#endif
}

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
  return RunOnMainContext([&]() -> bool {
    if (strategy.GetType() == PositioningStrategy::Type::Absolute) {
      NATIVEAPI_LOG_DEBUG("Menu", "Absolute positioning strategy is not supported on Linux");
      return false;
    }

#if NATIVEAPI_GTK4
    GtkWidget* parent_widget = nullptr;
    if (auto relative_window = strategy.GetRelativeWindow()) {
      auto* w = static_cast<GtkWidget*>(relative_window->GetNativeObject());
      if (w && GTK_IS_WIDGET(w)) {
        parent_widget = w;
      }
    }
    if (!parent_widget) {
      if (GListModel* toplevels = gtk_window_get_toplevels()) {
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
    pimpl_->action_items_ = std::make_shared<std::vector<std::weak_ptr<MenuItem>>>();
    GMenuPopulateTarget ctx;
    ctx.action_map = G_ACTION_MAP(pimpl_->action_group_);
    ctx.prefix = "menu.";
    ctx.all_items = pimpl_->action_items_;
    PopulateGMenuModel(pimpl_->gmenu_, pimpl_->items_, ctx);

    pimpl_->popover_ = gtk_popover_menu_new_from_model(G_MENU_MODEL(pimpl_->gmenu_));
    gtk_popover_set_has_arrow(GTK_POPOVER(pimpl_->popover_), FALSE);
    gtk_widget_insert_action_group(pimpl_->popover_, "menu", G_ACTION_GROUP(pimpl_->action_group_));
    gtk_widget_set_parent(pimpl_->popover_, anchor_widget);

    GdkRectangle rect{0, 0, 1, 1};
    if (strategy.GetType() == PositioningStrategy::Type::Relative) {
      Point off = strategy.GetRelativeOffset();
      if (strategy.GetRelativeWindow()) {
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
    // The positioning strategy already resolves the requested corner to a
    // client point. Align the menu edge, not its centre, with that point.
    switch (placement) {
      case Placement::TopStart:
      case Placement::BottomStart:
        gtk_widget_set_halign(pimpl_->popover_, GTK_ALIGN_START);
        break;
      case Placement::TopEnd:
      case Placement::BottomEnd:
        gtk_widget_set_halign(pimpl_->popover_, GTK_ALIGN_END);
        break;
      case Placement::LeftStart:
      case Placement::RightStart:
        gtk_widget_set_valign(pimpl_->popover_, GTK_ALIGN_START);
        break;
      case Placement::LeftEnd:
      case Placement::RightEnd:
        gtk_widget_set_valign(pimpl_->popover_, GTK_ALIGN_END);
        break;
      default:
        break;
    }

    pimpl_->map_handler_id_ =
        g_signal_connect(pimpl_->popover_, "map", G_CALLBACK(Impl::OnMap), this);
    pimpl_->closed_handler_id_ =
        g_signal_connect(pimpl_->popover_, "closed", G_CALLBACK(Impl::OnClosed), this);
    gtk_popover_popup(GTK_POPOVER(pimpl_->popover_));
    return true;
#else
    if (!pimpl_->gtk_menu_) {
      return false;
    }
    gtk_widget_show_all(pimpl_->gtk_menu_);

    GdkWindow* gdk_window = nullptr;
    GtkWindow* relative_gtk_window = nullptr;
    if (auto relative_window = strategy.GetRelativeWindow()) {
      auto* widget = static_cast<GtkWidget*>(relative_window->GetNativeObject());
      if (widget && GTK_IS_WINDOW(widget)) {
        relative_gtk_window = GTK_WINDOW(widget);
        gdk_window = gtk_widget_get_window(widget);
      }
    }
    if (!gdk_window) {
      gdk_window = gdk_get_default_root_window();
    }
    if (!gdk_window) {
      NATIVEAPI_LOG_WARN("Menu", "No GdkWindow available to show menu");
      return false;
    }

    GdkRectangle rectangle{0, 0, 1, 1};
    switch (strategy.GetType()) {
      case PositioningStrategy::Type::CursorPosition: {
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
          gdk_device_get_position(pointer, &screen, &x, &y);
          pointer_window = gdk_get_default_root_window();
        }
#endif
        if (pointer_window) {
          gdk_window = pointer_window;
        } else if (!gdk_window) {
          gdk_window = gdk_get_default_root_window();
        }
        rectangle.x = x;
        rectangle.y = y;
        break;
      }
      case PositioningStrategy::Type::Relative: {
        Rectangle rect = strategy.GetRelativeRectangle();
        Point offset = strategy.GetRelativeOffset();
        Point position{rect.x + offset.x, rect.y + offset.y};
        if (relative_gtk_window && gdk_window) {
          gint origin_x = 0, origin_y = 0;
          gdk_window_get_origin(gdk_window, &origin_x, &origin_y);
          rectangle.x = static_cast<int>(position.x - origin_x);
          rectangle.y = static_cast<int>(position.y - origin_y);
        } else {
          rectangle.x = static_cast<int>(position.x);
          rectangle.y = static_cast<int>(position.y);
        }
        break;
      }
      default:
        return false;
    }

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

    gtk_menu_popup_at_rect(GTK_MENU(pimpl_->gtk_menu_), gdk_window, &rectangle,
                           GDK_GRAVITY_NORTH_WEST, menu_anchor, nullptr);
    return true;
#endif
  });
}

bool Menu::Close() {
  return RunOnMainContext([&]() -> bool {
#if NATIVEAPI_GTK4
    if (pimpl_->popover_) {
      gtk_popover_popdown(GTK_POPOVER(pimpl_->popover_));
      return true;
    }
#else
    if (pimpl_->gtk_menu_) {
      gtk_menu_popdown(GTK_MENU(pimpl_->gtk_menu_));
      return true;
    }
#endif
    return false;
  });
}

void* Menu::GetNativeObjectInternal() const {
#if NATIVEAPI_GTK4
  return pimpl_->gmenu_;
#else
  return pimpl_->gtk_menu_;
#endif
}

}  // namespace nativeapi
