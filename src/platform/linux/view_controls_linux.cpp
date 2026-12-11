// Label, Button, TextField and ImageView on GTK 3.

#include "../../view.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "view_internal_linux.h"

namespace nativeapi {

namespace {

using Impl = ViewInternal::Impl;
using Platform = ViewInternal::Impl::Platform;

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

}  // namespace

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const std::string& text) : View(Adopt(MakeLabel(text))) {}

void ApplyLabelPangoAttributes(Impl& impl) {
  GtkWidget* widget = impl.platform->widget;
  if (!widget || !GTK_IS_LABEL(widget)) {
    return;
  }
  auto& p = *impl.platform;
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
    gtk_label_set_text(GTK_LABEL(widget), combined.c_str());
    gtk_label_set_attributes(GTK_LABEL(widget), attrs);
    pango_attr_list_unref(attrs);
    return;
  }
  if (p.tracking != 0.0) {
    PangoAttrList* attrs = pango_attr_list_new();
    pango_attr_list_insert(
        attrs,
        pango_attr_letter_spacing_new(static_cast<int>(std::lround(p.tracking * PANGO_SCALE))));
    gtk_label_set_attributes(GTK_LABEL(widget), attrs);
    pango_attr_list_unref(attrs);
  } else {
    gtk_label_set_attributes(GTK_LABEL(widget), nullptr);
  }
}

void Label::SetText(const std::string& text) {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_LABEL(widget)) {
    return;
  }
  if (pimpl_->platform->text_runs.empty()) {
    const gchar* current = gtk_label_get_text(GTK_LABEL(widget));
    if (current && text == current) {
      return;
    }
  }
  pimpl_->platform->text_runs.clear();
  gtk_label_set_text(GTK_LABEL(widget), text.c_str());
  ApplyLabelPangoAttributes(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

std::string Label::GetText() const {
  GtkWidget* widget = pimpl_->platform->widget;
  if (!widget || !GTK_IS_LABEL(widget)) {
    return "";
  }
  const gchar* text = gtk_label_get_text(GTK_LABEL(widget));
  return text ? text : "";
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
  }
  pimpl_->InvalidateIntrinsicSize();
}

int Label::GetLineLimit() const {
  return pimpl_->platform->line_limit;
}

void Label::SetLineSpacing(double spacing) {
  if (!std::isfinite(spacing) || pimpl_->platform->line_spacing == spacing) {
    return;
  }
  pimpl_->platform->line_spacing = spacing;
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
  ApplyLabelPangoAttributes(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

double Label::GetTracking() const {
  return pimpl_->platform->tracking;
}

void Label::SetTextRuns(const std::vector<TextRun>& runs) {
  pimpl_->platform->text_runs = runs;
  if (runs.empty()) {
    GtkWidget* widget = pimpl_->platform->widget;
    if (widget && GTK_IS_LABEL(widget)) {
      gtk_label_set_text(GTK_LABEL(widget), "");
    }
  }
  ApplyLabelPangoAttributes(*pimpl_);
  pimpl_->InvalidateIntrinsicSize();
}

void Label::ClearTextRuns() {
  if (pimpl_->platform->text_runs.empty()) {
    return;
  }
  pimpl_->platform->text_runs.clear();
  ApplyLabelPangoAttributes(*pimpl_);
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
