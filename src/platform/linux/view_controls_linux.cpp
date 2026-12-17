// Label, Button, TextField and ImageView on GTK 3.

#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

using Impl = ViewInternal::Impl;
using Platform = ViewInternal::Impl::Platform;

// GtkLabel replaces its PangoLayout when text or attributes change. Apply
// spacing to the final layout, just as MeasureText does on its own layout.
int LabelSpacingUnits(double spacing) {
  return static_cast<int>(std::lround(std::clamp(
      spacing * PANGO_SCALE, static_cast<double>(std::numeric_limits<int>::min()),
      static_cast<double>(std::numeric_limits<int>::max()))));
}

void AddLabelLineHeight(PangoAttrList*& attrs, double height) {
#if PANGO_VERSION_CHECK(1, 50, 0)
  if (height <= 0.0) return;
  if (!attrs) attrs = pango_attr_list_new();
  pango_attr_list_insert(attrs, pango_attr_line_height_new_absolute(
                                   std::max(1, LabelSpacingUnits(height))));
#else
  (void)attrs;
  (void)height;
#endif
}

void ApplyLabelSpacing(GtkWidget* widget, int units) {
  auto* layout = gtk_label_get_layout(GTK_LABEL(widget));
  if (pango_layout_get_spacing(layout) != units) {
    pango_layout_set_spacing(layout, units);
    gtk_widget_queue_resize(widget);
  }
}

void OnLabelMapped(GtkWidget* widget, gpointer data) {
  ApplyLabelSpacing(widget, GPOINTER_TO_INT(data));
}

/// A control the view will own: the floating reference is sunk here and
/// handed to View(NativeControl), whose Platform releases it. Shown at once so
/// the control appears as soon as it is parented.
ViewInternal::NativeControl Adopt(GtkWidget* widget) {
  if (widget) {
    g_object_ref_sink(widget);
    gtk_widget_set_visible(widget, TRUE);
  }
  return ViewInternal::NativeControl{widget};
}

GtkWidget* MakeLabel(const std::string& text) {
  GtkWidget* label = gtk_label_new(text.c_str());
  if (!label) {
    return nullptr;
  }
#if NATIVEAPI_GTK4
  gtk_label_set_wrap(GTK_LABEL(label), TRUE);
  gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
#else
  gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
  gtk_label_set_line_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
#endif
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_label_set_yalign(GTK_LABEL(label), 0.5f);
  return label;
}

#if NATIVEAPI_GTK4
constexpr const char* kEntryFallbackMenuKey = "NativeAPIEntryLongPressMenu";

void OnEntryTargetDestroy(GtkWidget* target, gpointer) {
  if (auto* menu =
          static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(target), kEntryFallbackMenuKey))) {
    g_object_set_data(G_OBJECT(target), kEntryFallbackMenuKey, nullptr);
    if (GTK_IS_WIDGET(menu) && gtk_widget_get_parent(menu) == target) {
      gtk_widget_unparent(menu);
    }
  }
}

GtkWidget* EnsureEntryContextMenu(GtkWidget* target) {
  if (auto* existing =
          static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(target), kEntryFallbackMenuKey))) {
    if (GTK_IS_POPOVER_MENU(existing) && gtk_widget_get_parent(existing) == target) {
      return existing;
    }
  }
  GMenu* root = g_menu_new();
  GMenu* edit_section = g_menu_new();
  g_menu_append(edit_section, g_dgettext("gtk40", "Cu_t"), "clipboard.cut");
  g_menu_append(edit_section, g_dgettext("gtk40", "_Copy"), "clipboard.copy");
  g_menu_append(edit_section, g_dgettext("gtk40", "_Paste"), "clipboard.paste");
  g_menu_append(edit_section, g_dgettext("gtk40", "_Delete"), "selection.delete");
  g_menu_append_section(root, nullptr, G_MENU_MODEL(edit_section));
  g_object_unref(edit_section);

  GMenu* extra_section = g_menu_new();
  g_menu_append(extra_section, g_dgettext("gtk40", "Select _All"), "selection.select-all");
  g_menu_append(extra_section, g_dgettext("gtk40", "Insert _Emoji"), "misc.insert-emoji");
  g_menu_append_section(root, nullptr, G_MENU_MODEL(extra_section));
  g_object_unref(extra_section);

  GtkWidget* menu = gtk_popover_menu_new_from_model(G_MENU_MODEL(root));
  g_object_unref(root);
  gtk_widget_set_parent(menu, target);
  gtk_popover_set_has_arrow(GTK_POPOVER(menu), FALSE);
  gtk_popover_set_position(GTK_POPOVER(menu), GTK_POS_BOTTOM);
  gtk_widget_set_halign(menu, GTK_ALIGN_START);
  g_object_set_data(G_OBJECT(target), kEntryFallbackMenuKey, menu);
  g_signal_connect(target, "destroy", G_CALLBACK(OnEntryTargetDestroy), nullptr);
  return menu;
}

void DismissTouchSelectionPopovers(GtkWidget* parent) {
  if (!parent || !GTK_IS_WIDGET(parent)) {
    return;
  }
  for (GtkWidget* child = gtk_widget_get_first_child(parent); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_POPOVER(child) && !GTK_IS_POPOVER_MENU(child) && gtk_widget_get_visible(child)) {
      gtk_popover_popdown(GTK_POPOVER(child));
    }
  }
}

gboolean OnDismissTouchSelectionTimeout(gpointer data) {
  auto* widget = static_cast<GtkWidget*>(data);
  if (widget && GTK_IS_WIDGET(widget)) {
    DismissTouchSelectionPopovers(widget);
  }
  return G_SOURCE_REMOVE;
}

/// GTK 4's internal GtkText inside GtkEntry claims the touch sequence in its
/// click gesture when unfocused (cancelling ungrouped long-press gestures) and
/// otherwise surfaces a `.touch-selection` popover bubble rather than the
/// vertical context menu. Group a touch-only GtkGestureLongPress with GtkText's
/// click gesture so long-press survives focus acquisition, dismiss any
/// `.touch-selection` popover (including GtkText's 50ms deferred bubble), and
/// present the standard vertical GtkPopoverMenu anchored at the touch point —
/// matching GtkTextView.
void OnEntryLongPress(GtkGestureLongPress* gesture,
                      gdouble x,
                      gdouble y,
                      gpointer data) {
  auto* entry = GTK_ENTRY(data);
  if (!entry || !GTK_IS_ENTRY(entry)) {
    return;
  }
  const char* current = gtk_editable_get_text(GTK_EDITABLE(entry));
  const bool has_text = current && current[0] != '\0';
  if (!gtk_editable_get_editable(GTK_EDITABLE(entry)) && !has_text) {
    return;
  }
  gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
  gtk_widget_grab_focus(GTK_WIDGET(entry));
  GtkEditable* delegate = gtk_editable_get_delegate(GTK_EDITABLE(entry));
  GtkWidget* target =
      (delegate && GTK_IS_WIDGET(delegate)) ? GTK_WIDGET(delegate) : GTK_WIDGET(entry);
  DismissTouchSelectionPopovers(GTK_WIDGET(entry));
  DismissTouchSelectionPopovers(target);
  gtk_widget_activate_action(target, "menu.popup", nullptr);
  DismissTouchSelectionPopovers(GTK_WIDGET(entry));
  DismissTouchSelectionPopovers(target);
  g_timeout_add_full(G_PRIORITY_DEFAULT, 60, OnDismissTouchSelectionTimeout, g_object_ref(target),
                     g_object_unref);

  GtkWidget* controller_widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
  double px = x;
  double py = y;
  if (controller_widget && controller_widget != target) {
    graphene_point_t in_pt = GRAPHENE_POINT_INIT(static_cast<float>(x), static_cast<float>(y));
    graphene_point_t out_pt{};
    if (gtk_widget_compute_point(controller_widget, target, &in_pt, &out_pt)) {
      px = static_cast<double>(out_pt.x);
      py = static_cast<double>(out_pt.y);
    }
  }
  const GdkRectangle rect = {static_cast<int>(std::lround(px)),
                             static_cast<int>(std::lround(py)), 1, 1};
  GtkWidget* opened_menu = nullptr;
  for (GtkWidget* child = gtk_widget_get_first_child(target); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_POPOVER_MENU(child) && gtk_widget_get_visible(child)) {
      opened_menu = child;
      break;
    }
  }
  if (!opened_menu) {
    opened_menu = EnsureEntryContextMenu(target);
    gtk_popover_set_pointing_to(GTK_POPOVER(opened_menu), &rect);
    gtk_popover_popup(GTK_POPOVER(opened_menu));
  } else {
    gtk_popover_set_has_arrow(GTK_POPOVER(opened_menu), FALSE);
    gtk_popover_set_position(GTK_POPOVER(opened_menu), GTK_POS_BOTTOM);
    gtk_widget_set_halign(opened_menu, GTK_ALIGN_START);
    gtk_popover_set_pointing_to(GTK_POPOVER(opened_menu), &rect);
  }
}

void AttachEntryLongPress(GtkEntry* entry) {
  GtkEditable* delegate = gtk_editable_get_delegate(GTK_EDITABLE(entry));
  GtkWidget* target =
      (delegate && GTK_IS_WIDGET(delegate)) ? GTK_WIDGET(delegate) : GTK_WIDGET(entry);
  GtkGesture* long_press = gtk_gesture_long_press_new();
  gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(long_press), TRUE);
  g_signal_connect(long_press, "pressed", G_CALLBACK(OnEntryLongPress), entry);
  gtk_widget_add_controller(target, GTK_EVENT_CONTROLLER(long_press));

  if (GListModel* controllers = gtk_widget_observe_controllers(target)) {
    const guint count = g_list_model_get_n_items(controllers);
    for (guint i = 0; i < count; ++i) {
      gpointer item = g_list_model_get_item(controllers, i);
      if (item) {
        if (GTK_IS_GESTURE_CLICK(item)) {
          const char* name = gtk_event_controller_get_name(GTK_EVENT_CONTROLLER(item));
          if (name && std::strcmp(name, "gtk-text-click-gesture") == 0) {
            gtk_gesture_group(GTK_GESTURE(item), long_press);
            g_object_unref(item);
            break;
          }
        }
        g_object_unref(item);
      }
    }
    g_object_unref(controllers);
  }
}
#endif

/// A single-line field carrying the state a Platform remembers.
GtkWidget* MakeEntry(const std::string& text, const Platform* platform) {
  GtkWidget* entry = gtk_entry_new();
  if (!entry) {
    return nullptr;
  }
  // Allow LayoutEngine to size GtkEntry narrower than GTK's default 20-char
  // minimum (~168px) inside compact HStacks, SecureFields, and Forms.
#if NATIVEAPI_GTK4
  gtk_editable_set_width_chars(GTK_EDITABLE(entry), 1);
  gtk_editable_set_max_width_chars(GTK_EDITABLE(entry), 1);
  AttachEntryLongPress(GTK_ENTRY(entry));
#else
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 1);
  gtk_entry_set_max_width_chars(GTK_ENTRY(entry), 1);
#endif
#if NATIVEAPI_GTK4
  gtk_editable_set_text(GTK_EDITABLE(entry), text.c_str());
#else
  gtk_entry_set_text(GTK_ENTRY(entry), text.c_str());
#endif
  gtk_entry_set_has_frame(GTK_ENTRY(entry), (!platform || platform->bordered) ? TRUE : FALSE);
  if (platform) {
    gtk_entry_set_visibility(GTK_ENTRY(entry), platform->secure ? FALSE : TRUE);
    gtk_entry_set_input_purpose(GTK_ENTRY(entry), platform->secure ? GTK_INPUT_PURPOSE_PASSWORD
                                                                   : GTK_INPUT_PURPOSE_FREE_FORM);
    gtk_editable_set_editable(GTK_EDITABLE(entry), platform->editable ? TRUE : FALSE);
    gtk_entry_set_alignment(GTK_ENTRY(entry), ToGtkXAlign(platform->text_alignment));
    gtk_entry_set_placeholder_text(
        GTK_ENTRY(entry), platform->placeholder ? platform->placeholder->c_str() : nullptr);
  }
  return entry;
}

#if NATIVEAPI_GTK4
/// GTK 4's GtkText (used by GtkEntry) attaches a touch-only GtkGestureLongPress
/// to surface clipboard actions, whereas GtkTextView does not — leaving empty
/// multiline inputs with no touch gesture to open the paste menu. Bridge that
/// gap by triggering GtkTextView's built-in `menu.popup` action at the
/// long-press point.
void OnTextViewLongPress(GtkGestureLongPress* gesture,
                         gdouble x,
                         gdouble y,
                         gpointer data) {
  auto* text_view = GTK_TEXT_VIEW(data);
  if (!text_view || !GTK_IS_TEXT_VIEW(text_view)) {
    return;
  }
  GtkTextBuffer* buffer = gtk_text_view_get_buffer(text_view);
  if (!gtk_text_view_get_editable(text_view) &&
      (!buffer || gtk_text_buffer_get_char_count(buffer) == 0)) {
    return;
  }
  gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
  gtk_widget_grab_focus(GTK_WIDGET(text_view));
  if (buffer && !gtk_text_buffer_get_has_selection(buffer)) {
    gint bx = 0;
    gint by = 0;
    gtk_text_view_window_to_buffer_coords(text_view, GTK_TEXT_WINDOW_WIDGET,
                                          static_cast<gint>(std::lround(x)),
                                          static_cast<gint>(std::lround(y)), &bx, &by);
    GtkTextIter iter;
    gtk_text_view_get_iter_at_location(text_view, &iter, bx, by);
    gtk_text_buffer_place_cursor(buffer, &iter);
  }
  gtk_widget_activate_action(GTK_WIDGET(text_view), "menu.popup", nullptr);
  // When the buffer is empty, GtkTextView's iter_location has width 0 so its
  // default `menu.popup` visibility check skips `pointing_to`. Anchor the
  // opened popover menu directly at the long-press point.
  for (GtkWidget* child = gtk_widget_get_first_child(GTK_WIDGET(text_view)); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    if (GTK_IS_POPOVER_MENU(child) && gtk_widget_get_visible(child)) {
      const GdkRectangle rect = {static_cast<int>(std::lround(x)),
                                 static_cast<int>(std::lround(y)), 1, 1};
      gtk_popover_set_pointing_to(GTK_POPOVER(child), &rect);
      break;
    }
  }
}
#endif

/// A multi-line field: a GtkTextView in a GtkScrolledWindow wrapped by a
/// GtkOverlay so a pass-through label can render its placeholder text.
GtkWidget* MakeTextView(const std::string& text,
                        const Platform& platform,
                        GtkTextView** text_view,
                        GtkLabel** placeholder_label) {
  *text_view = nullptr;
  *placeholder_label = nullptr;
  GtkWidget* overlay = gtk_overlay_new();
#if NATIVEAPI_GTK4
  GtkWidget* scrolled = gtk_scrolled_window_new();
#else
  GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
#endif
  GtkWidget* view = gtk_text_view_new();
  GtkWidget* label = gtk_label_new(platform.placeholder ? platform.placeholder->c_str() : "");
  if (!overlay || !scrolled || !view || !label) {
    for (GtkWidget* candidate : {overlay, scrolled, view, label}) {
      if (candidate) {
        g_object_ref_sink(candidate);
        g_object_unref(candidate);
      }
    }
    return nullptr;
  }
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_AUTOMATIC,
                                 GTK_POLICY_AUTOMATIC);
#if NATIVEAPI_GTK4
  gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scrolled),
                                    platform.bordered ? TRUE : FALSE);
#else
  gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled),
                                      platform.bordered ? GTK_SHADOW_IN : GTK_SHADOW_NONE);
#endif
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_editable(GTK_TEXT_VIEW(view), platform.editable ? TRUE : FALSE);
  gtk_text_view_set_justification(GTK_TEXT_VIEW(view), ToGtkJustification(platform.text_alignment));
  GtkTextBuffer* buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
  if (buffer) {
    gtk_text_buffer_set_text(buffer, text.c_str(), -1);
  }
#if NATIVEAPI_GTK4
  GtkGesture* long_press = gtk_gesture_long_press_new();
  gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(long_press), TRUE);
  g_signal_connect(long_press, "pressed", G_CALLBACK(OnTextViewLongPress), view);
  gtk_widget_add_controller(view, GTK_EVENT_CONTROLLER(long_press));
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view);
#else
  gtk_container_add(GTK_CONTAINER(scrolled), view);
  gtk_widget_show(view);
  gtk_widget_show(scrolled);
#endif

  gtk_label_set_xalign(GTK_LABEL(label), ToGtkXAlign(platform.text_alignment));
  gtk_widget_set_halign(label, GTK_ALIGN_FILL);
  gtk_widget_set_valign(label, GTK_ALIGN_START);
  gtk_widget_set_margin_start(label, platform.bordered ? 6 : 0);
  gtk_widget_set_margin_end(label, platform.bordered ? 6 : 0);
  gtk_widget_set_margin_top(label, platform.bordered ? 4 : 0);
#if NATIVEAPI_GTK4
  gtk_widget_add_css_class(label, "dim-label");
  gtk_overlay_set_child(GTK_OVERLAY(overlay), scrolled);
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay), label);
  gtk_widget_set_can_target(label, FALSE);
#else
  gtk_style_context_add_class(gtk_widget_get_style_context(label), "dim-label");
  gtk_container_add(GTK_CONTAINER(overlay), scrolled);
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay), label);
  gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(overlay), label, TRUE);
#endif

  *text_view = GTK_TEXT_VIEW(view);
  *placeholder_label = GTK_LABEL(label);
  return overlay;
}

// The text properties shared by Label and TextField.

void SetFieldTextColor(Impl& impl, Color color) {
  if (!impl.platform->widget || impl.platform->text_color.ToRGBA() == color.ToRGBA()) {
    return;
  }
  impl.platform->text_color = color;
  impl.platform->ApplyCss(false);
}

void SetFieldFontSize(Impl& impl, double size) {
  const double clamped = size < 0 ? 0 : size;
  if (!impl.platform->widget || impl.platform->font_size == clamped) {
    return;
  }
  impl.platform->font_size = clamped;
  impl.platform->ApplyCss(true);
  impl.InvalidateIntrinsicSize();
}

void SetControlFontFamily(Impl& impl, const std::optional<std::string>& family) {
  if (!impl.platform->widget || impl.platform->font_family == family) {
    return;
  }
  impl.platform->font_family = family;
  impl.platform->ApplyCss(true);
  impl.InvalidateIntrinsicSize();
}

void SetControlFontWeight(Impl& impl, int weight) {
  const int clamped = weight <= 0 ? 0 : std::clamp(weight, 100, 900);
  if (!impl.platform->widget || impl.platform->font_weight == clamped) {
    return;
  }
  impl.platform->font_weight = clamped;
  impl.platform->ApplyCss(true);
  impl.InvalidateIntrinsicSize();
}

bool ContainsNewline(const std::string& text) {
  return text.find('\n') != std::string::npos || text.find('\r') != std::string::npos;
}

/// Pango's `pango_layout_set_height(-N)` (used by `gtk_label_set_lines(N)`)
/// caps N lines *per paragraph*, so multi-paragraph text containing `\n`
/// expands vertically across every paragraph and overflows its frame into
/// sibling views. Clamp multi-paragraph text to at most `line_limit` total
/// lines at `width_px` with a trailing ellipsis.
std::string ClampMultiparagraphText(GtkWidget* widget,
                                    const Platform& p,
                                    const std::string& text,
                                    PangoAttrList* attrs,
                                    int width_px,
                                    int line_limit,
                                    size_t* out_cut) {
  constexpr const char* kEllipsis = "\xE2\x80\xA6";
  if (out_cut) {
    *out_cut = text.size();
  }
  if (line_limit <= 0 || text.empty() || !ContainsNewline(text)) {
    return text;
  }

  auto trim_trailing = [&](size_t cut) -> size_t {
    while (cut > 0 && (text[cut - 1] == '\n' || text[cut - 1] == '\r' || text[cut - 1] == ' ' ||
                       text[cut - 1] == '\t')) {
      --cut;
    }
    return cut;
  };

  if (width_px <= 0) {
    int paragraphs = 1;
    for (size_t i = 0; i < text.size(); ++i) {
      if (text[i] == '\n' || text[i] == '\r') {
        if (paragraphs >= line_limit) {
          const size_t cut = trim_trailing(i);
          if (out_cut) {
            *out_cut = cut;
          }
          std::string out = text.substr(0, cut);
          out += kEllipsis;
          return out;
        }
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
          ++i;
        }
        ++paragraphs;
      }
    }
    return text;
  }

  PangoLayout* layout = gtk_widget_create_pango_layout(widget, text.c_str());
  if (!layout) {
    return text;
  }
  PangoFontDescription* desc = nullptr;
  if (p.font_size > 0.0 || p.font_family || p.font_weight > 0) {
    PangoContext* ctx = gtk_widget_get_pango_context(widget);
    const PangoFontDescription* base = ctx ? pango_context_get_font_description(ctx) : nullptr;
    desc = base ? pango_font_description_copy(base) : pango_font_description_new();
    if (p.font_family) {
      const std::string normalized_family = NormalizeLinuxFontFamily(*p.font_family);
      if (!normalized_family.empty()) {
        pango_font_description_set_family(desc, normalized_family.c_str());
      }
    }
    if (p.font_size > 0.0) {
      pango_font_description_set_absolute_size(
          desc, static_cast<gint>(std::lround(p.font_size * PANGO_SCALE)));
    }
    if (p.font_weight > 0) {
      pango_font_description_set_weight(
          desc, static_cast<PangoWeight>(std::clamp(p.font_weight, 100, 900)));
    }
    pango_layout_set_font_description(layout, desc);
  }

  pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
  pango_layout_set_width(layout, width_px * PANGO_SCALE);
  pango_layout_set_height(layout, -1);
  if (attrs) {
    pango_layout_set_attributes(layout, attrs);
  }

  std::string result = text;
  if (pango_layout_get_line_count(layout) > line_limit) {
    PangoLayoutLine* last_line = pango_layout_get_line_readonly(layout, line_limit - 1);
    size_t cut = last_line
                     ? std::min<size_t>(text.size(),
                                        static_cast<size_t>(std::max(0, last_line->start_index +
                                                                            last_line->length)))
                     : text.size();
    cut = trim_trailing(cut);
    result = text.substr(0, cut);
    result += kEllipsis;
    pango_layout_set_text(layout, result.c_str(), static_cast<int>(result.size()));
    while (cut > 0 && pango_layout_get_line_count(layout) > line_limit) {
      const char* prev = g_utf8_find_prev_char(text.c_str(), text.c_str() + cut);
      cut = prev ? static_cast<size_t>(prev - text.c_str()) : 0;
      cut = trim_trailing(cut);
      result = text.substr(0, cut);
      result += kEllipsis;
      pango_layout_set_text(layout, result.c_str(), static_cast<int>(result.size()));
    }
    if (out_cut) {
      *out_cut = cut;
    }
  }

  if (desc) {
    pango_font_description_free(desc);
  }
  g_object_unref(layout);
  return result;
}

}  // namespace

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const std::string& text) : View(Adopt(MakeLabel(text))) {
  if (pimpl_ && pimpl_->platform) {
    pimpl_->platform->label_text = text;
  }
}

void View::Impl::Platform::SyncLabelDisplay() {
  if (!widget || !GTK_IS_LABEL(widget)) {
    return;
  }
  auto& p = *this;
  int req_w = -1;
  int req_h = -1;
  gtk_widget_get_size_request(widget, &req_w, &req_h);
#if NATIVEAPI_GTK4
  const int alloc_w = gtk_widget_get_width(widget);
#else
  const int alloc_w = gtk_widget_get_allocated_width(widget);
#endif
  const int width_px = req_w > 0 ? req_w : alloc_w;
  p.last_label_clamp_width = width_px;

  if (!p.text_runs.empty()) {
    std::string combined;
    PangoAttrList* attrs = pango_attr_list_new();
    for (const auto& run : p.text_runs) {
      const guint start = static_cast<guint>(combined.size());
      combined += run.text;
      const guint end = static_cast<guint>(combined.size());
      auto attach = [&](PangoAttribute* attr) {
        if (!attr) return;
        attr->start_index = start;
        attr->end_index = end;
        pango_attr_list_insert(attrs, attr);
      };
      const std::string normalized_family = NormalizeLinuxFontFamily(run.font_family);
      if (!normalized_family.empty()) {
        attach(pango_attr_family_new(normalized_family.c_str()));
      }
      if (run.font_size > 0.0) {
        attach(pango_attr_size_new_absolute(
            static_cast<int>(std::lround(run.font_size * PANGO_SCALE))));
      }
      if (run.font_weight > 0) {
        attach(pango_attr_weight_new(
            static_cast<PangoWeight>(std::clamp(run.font_weight, 100, 900))));
      }
      if (run.italic) {
        attach(pango_attr_style_new(PANGO_STYLE_ITALIC));
      }
      if (run.underline) {
        attach(pango_attr_underline_new(PANGO_UNDERLINE_SINGLE));
      }
      if (run.strikethrough) {
        attach(pango_attr_strikethrough_new(TRUE));
      }
      if (run.has_foreground) {
        attach(pango_attr_foreground_new(static_cast<guint16>(run.foreground.r * 257),
                                         static_cast<guint16>(run.foreground.g * 257),
                                         static_cast<guint16>(run.foreground.b * 257)));
        if (run.foreground.a < 255) {
          attach(pango_attr_foreground_alpha_new(static_cast<guint16>(run.foreground.a * 257)));
        }
      }
      const double track = run.tracking != 0.0 ? run.tracking : p.tracking;
      if (track != 0.0) {
        attach(pango_attr_letter_spacing_new(static_cast<int>(std::lround(track * PANGO_SCALE))));
      }
    }
    AddLabelLineHeight(attrs, p.line_height);
    size_t cut = combined.size();
    std::string display = (p.line_limit > 0 && ContainsNewline(combined))
                              ? ClampMultiparagraphText(widget, p, combined, attrs, width_px,
                                                        p.line_limit, &cut)
                              : combined;
    gtk_label_set_text(GTK_LABEL(widget), display.c_str());
    gtk_label_set_attributes(GTK_LABEL(widget), attrs);
    pango_attr_list_unref(attrs);
    if (p.line_spacing != 0) ApplyLabelSpacing(widget, LabelSpacingUnits(p.line_spacing));
    return;
  }

  PangoAttrList* attrs = nullptr;
  if (p.tracking != 0.0) {
    attrs = pango_attr_list_new();
    pango_attr_list_insert(
        attrs,
        pango_attr_letter_spacing_new(static_cast<int>(std::lround(p.tracking * PANGO_SCALE))));
  }
  AddLabelLineHeight(attrs, p.line_height);
  const std::string display = (p.line_limit > 0 && ContainsNewline(p.label_text))
                                  ? ClampMultiparagraphText(widget, p, p.label_text, attrs,
                                                            width_px, p.line_limit, nullptr)
                                  : p.label_text;
  const gchar* current = gtk_label_get_text(GTK_LABEL(widget));
  if (!current || display != current) {
    gtk_label_set_text(GTK_LABEL(widget), display.c_str());
  }
  gtk_label_set_attributes(GTK_LABEL(widget), attrs);
  if (p.line_spacing != 0) ApplyLabelSpacing(widget, LabelSpacingUnits(p.line_spacing));
  if (attrs) {
    pango_attr_list_unref(attrs);
  }
}

void Label::SetText(const std::string& text) {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_LABEL(widget)) {
    return;
  }
  if (pimpl_->platform->text_runs.empty() && pimpl_->platform->label_text == text) {
    return;
  }
  pimpl_->platform->text_runs.clear();
  pimpl_->platform->label_text = text;
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

std::string Label::GetText() const {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_LABEL(widget)) {
    return "";
  }
  if (!pimpl_->platform->text_runs.empty()) {
    std::string combined;
    for (const auto& run : pimpl_->platform->text_runs) {
      combined += run.text;
    }
    return combined;
  }
  return pimpl_->platform->label_text;
}

void Label::SetTextColor(Color color) {
  SetFieldTextColor(*pimpl_, color);
}

Color Label::GetTextColor() const {
  return pimpl_->platform->text_color;
}

void Label::SetFontSize(double size) {
  SetFieldFontSize(*pimpl_, size);
}

double Label::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void Label::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> Label::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void Label::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int Label::GetFontWeight() const {
  return pimpl_->platform->font_weight;
}

void Label::SetTextAlignment(TextAlignment alignment) {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_LABEL(widget) || pimpl_->platform->text_alignment == alignment) {
    return;
  }
  pimpl_->platform->text_alignment = alignment;
  // xalign places a short text inside the allocation; justify aligns the
  // lines of a wrapped one against each other.
  gtk_label_set_xalign(GTK_LABEL(widget), ToGtkXAlign(alignment));
  gtk_label_set_justify(GTK_LABEL(widget), ToGtkJustification(alignment));
}

TextAlignment Label::GetTextAlignment() const {
  return pimpl_->platform->text_alignment;
}

void Label::SetLineLimit(int limit) {
  const int normalized = limit > 0 ? limit : 0;
  if (pimpl_->platform->line_limit == normalized) {
    return;
  }
  pimpl_->platform->line_limit = normalized;
  GtkWidget* widget = pimpl_->platform->widget;
  if (widget && GTK_IS_LABEL(widget)) {
    gtk_label_set_lines(GTK_LABEL(widget), normalized > 0 ? normalized : -1);
    gtk_label_set_ellipsize(GTK_LABEL(widget),
                            normalized > 0 ? PANGO_ELLIPSIZE_END : PANGO_ELLIPSIZE_NONE);
    gtk_label_set_yalign(GTK_LABEL(widget), normalized > 1 ? 0.0f : 0.5f);
#if NATIVEAPI_GTK4
    gtk_widget_set_overflow(widget, (normalized > 0 || pimpl_->clip_to_bounds)
                                        ? GTK_OVERFLOW_HIDDEN
                                        : GTK_OVERFLOW_VISIBLE);
#endif
  }
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

int Label::GetLineLimit() const {
  return pimpl_->platform->line_limit;
}

void Label::SetLineHeight(double height) {
  if (!std::isfinite(height) || height < 0.0 || pimpl_->platform->line_height == height) {
    return;
  }
  pimpl_->platform->line_height = height;
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetLineHeight() const {
  return pimpl_->platform->line_height;
}

void Label::SetLineSpacing(double spacing) {
  if (!std::isfinite(spacing) || pimpl_->platform->line_spacing == spacing) {
    return;
  }
  auto& p = *pimpl_->platform;
  if (p.widget && GTK_IS_LABEL(p.widget)) {
    // Inheriting a parent's style on attachment can discard the unrooted
    // layout. Keep only the numeric spacing in the widget-owned callback.
    const int previous = LabelSpacingUnits(p.line_spacing);
    const int units = LabelSpacingUnits(spacing);
    if (previous != 0) {
      g_signal_handlers_disconnect_by_func(p.widget, reinterpret_cast<gpointer>(OnLabelMapped),
                                           GINT_TO_POINTER(previous));
    }
    if (units != 0) {
      g_signal_connect_after(p.widget, "map", G_CALLBACK(OnLabelMapped), GINT_TO_POINTER(units));
    }
    ApplyLabelSpacing(p.widget, units);
  }
  p.line_spacing = spacing;
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetLineSpacing() const {
  return pimpl_->platform->line_spacing;
}

void Label::SetTracking(double tracking) {
  if (!std::isfinite(tracking) || pimpl_->platform->tracking == tracking) {
    return;
  }
  pimpl_->platform->tracking = tracking;
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetTracking() const {
  return pimpl_->platform->tracking;
}

void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  pimpl_->platform->text_runs = runs;
  pimpl_->platform->label_text.clear();
  for (const auto& run : runs) {
    pimpl_->platform->label_text += run.text;
  }
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

void Label::ClearTextRuns() {
  if (pimpl_->platform->text_runs.empty()) {
    return;
  }
  pimpl_->platform->text_runs.clear();
  pimpl_->platform->SyncLabelDisplay();
  pimpl_->InvalidateIntrinsicSize();
}

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

Button::Button(const std::string& text) : View(Adopt(gtk_button_new_with_label(text.c_str()))) {}

void Button::SetText(const std::string& text) {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_BUTTON(widget)) {
    return;
  }
  const gchar* current = gtk_button_get_label(GTK_BUTTON(widget));
  if (current && text == current) {
    return;
  }
  gtk_button_set_label(GTK_BUTTON(widget), text.c_str());
  pimpl_->InvalidateIntrinsicSize();
}

std::string Button::GetText() const {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_BUTTON(widget)) {
    return "";
  }
  const gchar* text = gtk_button_get_label(GTK_BUTTON(widget));
  return text ? text : "";
}

void Button::SetFontSize(double size) {
  SetFieldFontSize(*pimpl_, size);
}

double Button::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void Button::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> Button::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void Button::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int Button::GetFontWeight() const {
  return pimpl_->platform->font_weight;
}

// ---------------------------------------------------------------------------
// TextField
// ---------------------------------------------------------------------------

namespace {
void EditorPreedit(GtkTextView*, const char* text, gpointer data) {
  auto* editor = static_cast<TextEditor*>(data);
  editor->composing = text && *text;
  editor->impl->platform->SyncPlaceholderVisibility();
}

void EditorPaste(GtkTextView* view, gpointer data) {
  auto* editor = static_cast<TextEditor*>(data);
  if (editor->InterceptPaste()) g_signal_stop_emission_by_name(view, "paste-clipboard");
}

gboolean EditorReturn(guint key, GdkModifierType modifiers, gpointer data) {
  if (key != GDK_KEY_Return && key != GDK_KEY_KP_Enter) return FALSE;
  return static_cast<TextEditor*>(data)->Submit(modifiers & GDK_CONTROL_MASK, modifiers & GDK_SHIFT_MASK);
}

#if NATIVEAPI_GTK4
gboolean EditorKey(GtkEventControllerKey*, guint key, guint, GdkModifierType modifiers, gpointer data) {
  return EditorReturn(key, modifiers, data);
}
#else
gboolean EditorKey(GtkWidget*, GdkEventKey* event, gpointer data) {
  return EditorReturn(event->keyval, static_cast<GdkModifierType>(event->state), data);
}
#endif
}  // namespace

TextView::TextView(const std::string& text) : View(Adopt(MakeEntry("", nullptr))) {
  pimpl_->editor = std::make_shared<TextEditor>(pimpl_.get());
  auto* editor = pimpl_->editor.get();
  auto& platform = *pimpl_->platform;
  if (!platform.widget) return;
  GtkTextView* view = nullptr;
  GtkLabel* hint = nullptr;
  GtkWidget* overlay = MakeTextView(text, platform, &view, &hint);
  if (!overlay) return;
  platform.multiline = true;
  platform.ReplaceWidget(overlay, view, hint);
  gtk_text_view_set_accepts_tab(view, FALSE);
  GtkTextBuffer* buffer = gtk_text_view_get_buffer(view);
  editor->read = [view] { return ReadWidgetText(nullptr, view); };
  editor->write = [buffer, &platform](const std::string& text) {
    ++platform.suppress_changed;
    gtk_text_buffer_set_text(buffer, text.c_str(), -1);
    --platform.suppress_changed;
  };
  editor->select_all = [buffer] {
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gtk_text_buffer_select_range(buffer, &start, &end);
  };
  editor->paste = [view] { g_signal_emit_by_name(view, "paste-clipboard"); };
  editor->measure = [buffer, view, editor] {
    // GTK has no text layout before realization. Use the same Pango font
    // and wrapping width for detached views and the first sizing pass.
    if (!gtk_widget_get_realized(GTK_WIDGET(view))) {
      auto text = ReadWidgetText(nullptr, view);
      auto* layout = gtk_widget_create_pango_layout(GTK_WIDGET(view), text.c_str());
      auto* font = pango_font_description_new();
      pango_font_description_set_absolute_size(font, editor->font_size * PANGO_SCALE);
      pango_layout_set_font_description(layout, font);
      pango_font_description_free(font);
      double width = editor->impl->frame.width;
      if (width > 0) {
        pango_layout_set_width(layout, LabelSpacingUnits(width));
        pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
      }
      PangoAttrList* attrs = nullptr;
      AddLabelLineHeight(attrs, editor->line_height);
      if (attrs) {
        pango_layout_set_attributes(layout, attrs);
        pango_attr_list_unref(attrs);
      }
      int height = 0;
      pango_layout_get_pixel_size(layout, nullptr, &height);
      g_object_unref(layout);
      return static_cast<double>(height);
    }
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer, &end);
    int top = 0, height = 0;
    gtk_text_view_get_line_yrange(view, &end, &top, &height);
    return static_cast<double>(top + height + gtk_text_view_get_top_margin(view) +
                               gtk_text_view_get_bottom_margin(view));
  };
  editor->apply = [view, hint, editor, &platform] {
    gtk_text_view_set_editable(view, editor->editable);
    bool focus = editor->editable || editor->selectable;
    gtk_text_view_set_cursor_visible(view, focus);
    gtk_widget_set_can_focus(GTK_WIDGET(view), focus);
    platform.placeholder = editor->placeholder;
    platform.SyncPlaceholderVisibility();
    gtk_label_set_ellipsize(hint, editor->placeholder_wrapped ? PANGO_ELLIPSIZE_NONE : PANGO_ELLIPSIZE_END);
#if NATIVEAPI_GTK4
    gtk_label_set_wrap(hint, editor->placeholder_wrapped);
    gtk_widget_set_can_target(GTK_WIDGET(view), focus);
    gtk_accessible_update_property(GTK_ACCESSIBLE(view), GTK_ACCESSIBLE_PROPERTY_PLACEHOLDER,
                                   editor->placeholder.value_or("").c_str(), -1);
#else
    gtk_label_set_line_wrap(hint, editor->placeholder_wrapped);
#endif
    g_object_set_data_full(G_OBJECT(view), "nativeapi-accessibility-identifier",
        g_strdup(editor->accessibility_identifier.value_or("").c_str()), g_free);
    platform.font_size = editor->font_size;
    platform.ApplyCss(true);
  };
  g_signal_connect(view, "preedit-changed", G_CALLBACK(EditorPreedit), editor);
  g_signal_connect(view, "paste-clipboard", G_CALLBACK(EditorPaste), editor);
#if NATIVEAPI_GTK4
  GtkEventController* keys = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
  g_signal_connect(keys, "key-pressed", G_CALLBACK(EditorKey), editor);
  gtk_widget_add_controller(GTK_WIDGET(view), keys);
  editor->detach = [view, keys, editor] {
    gtk_widget_remove_controller(GTK_WIDGET(view), keys);
    g_signal_handlers_disconnect_by_data(view, editor);
  };
#else
  g_signal_connect(view, "key-press-event", G_CALLBACK(EditorKey), editor);
  editor->detach = [view, editor] { g_signal_handlers_disconnect_by_data(view, editor); };
#endif
  editor->apply();
}

TextField::TextField(const std::string& text) : View(Adopt(MakeEntry(text, nullptr))) {}

void TextField::SetText(const std::string& text) {
  auto& platform = *pimpl_->platform;
  if (!platform.widget || ReadWidgetText(platform.widget, platform.text_view) == text) {
    return;
  }
  // A programmatic change is not user input: hold the "changed" signals back.
  ++platform.suppress_changed;
  if (platform.text_view) {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(platform.text_view);
    if (buffer) {
      gtk_text_buffer_set_text(buffer, text.c_str(), -1);
    }
  } else if (GTK_IS_ENTRY(platform.widget)) {
#if NATIVEAPI_GTK4
    gtk_editable_set_text(GTK_EDITABLE(platform.widget), text.c_str());
#else
    gtk_entry_set_text(GTK_ENTRY(platform.widget), text.c_str());
#endif
  }
  --platform.suppress_changed;
}

std::string TextField::GetText() const {
  auto& platform = *pimpl_->platform;
  return ReadWidgetText(platform.widget, platform.text_view);
}

void TextField::SetTextColor(Color color) {
  SetFieldTextColor(*pimpl_, color);
}

Color TextField::GetTextColor() const {
  return pimpl_->platform->text_color;
}

void TextField::SetFontSize(double size) {
  SetFieldFontSize(*pimpl_, size);
}

double TextField::GetFontSize() const {
  return pimpl_->platform->font_size;
}

void TextField::SetFontFamily(const std::optional<std::string>& family) {
  SetControlFontFamily(*pimpl_, family);
}

std::optional<std::string> TextField::GetFontFamily() const {
  return pimpl_->platform->font_family;
}

void TextField::SetFontWeight(int weight) {
  SetControlFontWeight(*pimpl_, weight);
}

int TextField::GetFontWeight() const {
  return pimpl_->platform->font_weight;
}

void TextField::SetTextAlignment(TextAlignment alignment) {
  auto& platform = *pimpl_->platform;
  if (platform.text_alignment == alignment) {
    return;
  }
  platform.text_alignment = alignment;
  if (platform.text_view) {
    gtk_text_view_set_justification(platform.text_view, ToGtkJustification(alignment));
    if (platform.placeholder_label) {
      gtk_label_set_xalign(platform.placeholder_label, ToGtkXAlign(alignment));
    }
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_entry_set_alignment(GTK_ENTRY(platform.widget), ToGtkXAlign(alignment));
  }
}

TextAlignment TextField::GetTextAlignment() const {
  return pimpl_->platform->text_alignment;
}

void TextField::SetPlaceholder(const std::optional<std::string>& placeholder) {
  auto& platform = *pimpl_->platform;
  if (platform.placeholder == placeholder) {
    return;
  }
  platform.placeholder = placeholder;
  if (platform.placeholder_label) {
    platform.SyncPlaceholderVisibility();
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_entry_set_placeholder_text(GTK_ENTRY(platform.widget),
                                   placeholder ? placeholder->c_str() : nullptr);
  }
}

std::optional<std::string> TextField::GetPlaceholder() const {
  return pimpl_->platform->placeholder;
}

void TextField::SetEditable(bool is_editable) {
  auto& platform = *pimpl_->platform;
  if (platform.editable == is_editable) {
    return;
  }
  platform.editable = is_editable;
  if (platform.text_view) {
    gtk_text_view_set_editable(platform.text_view, is_editable ? TRUE : FALSE);
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_editable_set_editable(GTK_EDITABLE(platform.widget), is_editable ? TRUE : FALSE);
  }
}

bool TextField::IsEditable() const {
  return pimpl_->platform->editable;
}

void TextField::SetSecure(bool is_secure) {
  auto& platform = *pimpl_->platform;
  if (platform.secure == is_secure) {
    return;
  }
  platform.secure = is_secure;
  // GtkTextView cannot mask its text: a multi-line field only remembers the
  // flag, for the entry it turns back into.
  if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_entry_set_visibility(GTK_ENTRY(platform.widget), is_secure ? FALSE : TRUE);
    gtk_entry_set_input_purpose(GTK_ENTRY(platform.widget), is_secure
                                                                ? GTK_INPUT_PURPOSE_PASSWORD
                                                                : GTK_INPUT_PURPOSE_FREE_FORM);
  }
}

bool TextField::IsSecure() const {
  return pimpl_->platform->secure;
}

void TextField::SetMultiline(bool is_multiline) {
  auto& platform = *pimpl_->platform;
  if (!platform.widget || platform.multiline == is_multiline) {
    return;
  }
  // GtkEntry and GtkTextView are different widgets: rebuild the control and
  // carry the text and the remembered state over. ReplaceWidget() keeps the
  // frame, parent, z-order, stylesheet and the listening state.
  const std::string text = ReadWidgetText(platform.widget, platform.text_view);
  GtkWidget* replacement = nullptr;
  GtkTextView* replacement_text_view = nullptr;
  GtkLabel* replacement_placeholder = nullptr;
  if (is_multiline) {
    replacement = MakeTextView(text, platform, &replacement_text_view, &replacement_placeholder);
  } else {
    replacement = MakeEntry(text, &platform);
  }
  if (!replacement) {
    return;
  }
  platform.multiline = is_multiline;
  platform.ReplaceWidget(replacement, replacement_text_view, replacement_placeholder);
  pimpl_->InvalidateIntrinsicSize();
}

bool TextField::IsMultiline() const {
  return pimpl_->platform->multiline;
}

void TextField::SetBordered(bool is_bordered) {
  auto& platform = *pimpl_->platform;
  if (platform.bordered == is_bordered) {
    return;
  }
  platform.bordered = is_bordered;
#if NATIVEAPI_GTK4
  if (platform.text_view && platform.widget && GTK_IS_OVERLAY(platform.widget)) {
    GtkWidget* scrolled = gtk_overlay_get_child(GTK_OVERLAY(platform.widget));
    if (scrolled && GTK_IS_SCROLLED_WINDOW(scrolled)) {
      gtk_scrolled_window_set_has_frame(GTK_SCROLLED_WINDOW(scrolled),
                                        is_bordered ? TRUE : FALSE);
    }
    if (platform.placeholder_label) {
      GtkWidget* lbl = GTK_WIDGET(platform.placeholder_label);
      gtk_widget_set_margin_start(lbl, is_bordered ? 6 : 0);
      gtk_widget_set_margin_end(lbl, is_bordered ? 6 : 0);
      gtk_widget_set_margin_top(lbl, is_bordered ? 4 : 0);
    }
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_entry_set_has_frame(GTK_ENTRY(platform.widget), is_bordered ? TRUE : FALSE);
  }
#else
  if (platform.text_view && platform.widget && GTK_IS_BIN(platform.widget)) {
    GtkWidget* scrolled = gtk_bin_get_child(GTK_BIN(platform.widget));
    if (scrolled && GTK_IS_SCROLLED_WINDOW(scrolled)) {
      gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scrolled),
                                          is_bordered ? GTK_SHADOW_IN : GTK_SHADOW_NONE);
    }
    if (platform.placeholder_label) {
      GtkWidget* lbl = GTK_WIDGET(platform.placeholder_label);
      gtk_widget_set_margin_start(lbl, is_bordered ? 6 : 0);
      gtk_widget_set_margin_end(lbl, is_bordered ? 6 : 0);
      gtk_widget_set_margin_top(lbl, is_bordered ? 4 : 0);
    }
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_entry_set_has_frame(GTK_ENTRY(platform.widget), is_bordered ? TRUE : FALSE);
  }
#endif
  platform.ApplyCss(true);
  pimpl_->InvalidateIntrinsicSize();
}

bool TextField::IsBordered() const {
  return pimpl_->platform->bordered;
}

namespace {

size_t Utf16OffsetToCharOffset(const std::string& utf8, size_t utf16_target) {
  size_t utf16_pos = 0;
  size_t char_pos = 0;
  const char* p = utf8.c_str();
  while (*p && utf16_pos < utf16_target) {
    gunichar ch = g_utf8_get_char(p);
    utf16_pos += (ch > 0xFFFF) ? 2 : 1;
    ++char_pos;
    p = g_utf8_next_char(p);
  }
  return char_pos;
}

size_t CharOffsetToUtf16Offset(const std::string& utf8, size_t char_target) {
  size_t utf16_pos = 0;
  size_t char_pos = 0;
  const char* p = utf8.c_str();
  while (*p && char_pos < char_target) {
    gunichar ch = g_utf8_get_char(p);
    utf16_pos += (ch > 0xFFFF) ? 2 : 1;
    ++char_pos;
    p = g_utf8_next_char(p);
  }
  return utf16_pos;
}

}  // namespace

void TextField::SetSelection(TextRange range) {
  auto& platform = *pimpl_->platform;
  const std::string text = ReadWidgetText(platform.widget, platform.text_view);
  const int start_char = static_cast<int>(Utf16OffsetToCharOffset(text, range.start));
  const int end_char = static_cast<int>(Utf16OffsetToCharOffset(text, range.start + range.length));
  if (platform.text_view) {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(platform.text_view);
    if (!buffer) {
      return;
    }
    GtkTextIter start_iter;
    GtkTextIter end_iter;
    gtk_text_buffer_get_iter_at_offset(buffer, &start_iter, start_char);
    gtk_text_buffer_get_iter_at_offset(buffer, &end_iter, end_char);
    gtk_text_buffer_select_range(buffer, &start_iter, &end_iter);
  } else if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gtk_editable_select_region(GTK_EDITABLE(platform.widget), start_char, end_char);
  }
}

TextRange TextField::GetSelection() const {
  auto& platform = *pimpl_->platform;
  const std::string text = ReadWidgetText(platform.widget, platform.text_view);
  if (platform.text_view) {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(platform.text_view);
    if (!buffer) {
      return TextRange{0, 0};
    }
    GtkTextIter start_iter;
    GtkTextIter end_iter;
    if (gtk_text_buffer_get_selection_bounds(buffer, &start_iter, &end_iter)) {
      const size_t s =
          CharOffsetToUtf16Offset(text, static_cast<size_t>(gtk_text_iter_get_offset(&start_iter)));
      const size_t e =
          CharOffsetToUtf16Offset(text, static_cast<size_t>(gtk_text_iter_get_offset(&end_iter)));
      return TextRange{s, e > s ? e - s : 0};
    }
    GtkTextMark* insert_mark = gtk_text_buffer_get_insert(buffer);
    if (insert_mark) {
      gtk_text_buffer_get_iter_at_mark(buffer, &start_iter, insert_mark);
      const size_t pos =
          CharOffsetToUtf16Offset(text, static_cast<size_t>(gtk_text_iter_get_offset(&start_iter)));
      return TextRange{pos, 0};
    }
    return TextRange{0, 0};
  }
  if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    gint start_pos = 0;
    gint end_pos = 0;
    if (gtk_editable_get_selection_bounds(GTK_EDITABLE(platform.widget), &start_pos, &end_pos)) {
      const size_t s = CharOffsetToUtf16Offset(text, start_pos > 0 ? static_cast<size_t>(start_pos) : 0);
      const size_t e = CharOffsetToUtf16Offset(text, end_pos > 0 ? static_cast<size_t>(end_pos) : 0);
      return TextRange{s, e > s ? e - s : 0};
    }
    const gint pos = gtk_editable_get_position(GTK_EDITABLE(platform.widget));
    return TextRange{CharOffsetToUtf16Offset(text, pos > 0 ? static_cast<size_t>(pos) : 0), 0};
  }
  return TextRange{0, 0};
}

bool TextField::IsComposing() const {
#if !NATIVEAPI_GTK4
  auto& platform = *pimpl_->platform;
  if (platform.widget && GTK_IS_ENTRY(platform.widget)) {
    PangoLayout* layout = gtk_entry_get_layout(GTK_ENTRY(platform.widget));
    if (layout) {
      const char* layout_text = pango_layout_get_text(layout);
      const char* entry_text = gtk_entry_get_text(GTK_ENTRY(platform.widget));
      if (layout_text && entry_text && gtk_entry_get_visibility(GTK_ENTRY(platform.widget))) {
        return std::strlen(layout_text) != std::strlen(entry_text);
      }
    }
  }
#endif
  return false;
}

// ---------------------------------------------------------------------------
// ImageView
// ---------------------------------------------------------------------------

#if NATIVEAPI_GTK4
static GtkWidget* CreateLinuxImageWidget() {
  GtkWidget* picture = gtk_picture_new();
  gtk_picture_set_can_shrink(GTK_PICTURE(picture), TRUE);
#if GTK_CHECK_VERSION(4, 8, 0)
  gtk_picture_set_content_fit(GTK_PICTURE(picture), GTK_CONTENT_FIT_CONTAIN);
#else
  gtk_picture_set_keep_aspect_ratio(GTK_PICTURE(picture), TRUE);
#endif
  return picture;
}

ImageView::ImageView() : View(Adopt(CreateLinuxImageWidget())) {}
#else
ImageView::ImageView() : View(Adopt(gtk_image_new())) {}
#endif

void ImageView::SetImage(std::shared_ptr<Image> image) {
  auto& platform = *pimpl_->platform;
  if (!platform.widget) {
    return;
  }
  GdkPixbuf* next_pixbuf = nullptr;
  if (image) {
    void* native = image->GetNativeObject();
    if (native && GDK_IS_PIXBUF(native)) {
      next_pixbuf = GDK_PIXBUF(native);
    }
  }
  if (platform.image == image && platform.pixbuf == next_pixbuf) {
    return;
  }
  if (platform.pixbuf) {
    g_object_unref(platform.pixbuf);
    platform.pixbuf = nullptr;
  }
  platform.image = image;
  // Image::GetNativeObject() is the GdkPixbuf*; keep our own reference so a
  // later change to the Image cannot pull it from under the GtkImage.
  if (next_pixbuf) {
    platform.pixbuf = GDK_PIXBUF(g_object_ref(next_pixbuf));
  }
  platform.scaled_width = 0;
  platform.scaled_height = 0;
  int width = -1;
  int height = -1;
  gtk_widget_get_size_request(platform.widget, &width, &height);
  platform.ScaleImage(width, height);
  pimpl_->InvalidateIntrinsicSize();
}

std::shared_ptr<Image> ImageView::GetImage() const {
  return pimpl_->platform->image;
}

}  // namespace nativeapi
