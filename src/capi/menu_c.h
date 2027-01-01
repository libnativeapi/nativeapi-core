// AUTO-GENERATED. DO NOT EDIT.
// Any manual changes WILL BE LOST when this file is regenerated.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "common_c.h"
typedef uint64_t native_image_t;
typedef uint64_t native_positioning_strategy_t;

#include "image_c.h"
#include "keyboard_c.h"
#include "placement_c.h"
#include "positioning_strategy_c.h"

#if _WIN32
#define FFI_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define FFI_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define FFI_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int native_menu_id_t;

typedef unsigned int native_menu_item_id_t;

typedef enum {
  NATIVE_MENU_ITEM_ROLE_NONE = 0,
  NATIVE_MENU_ITEM_ROLE_ABOUT = 1,
  NATIVE_MENU_ITEM_ROLE_SERVICES = 2,
  NATIVE_MENU_ITEM_ROLE_HIDE = 3,
  NATIVE_MENU_ITEM_ROLE_HIDE_OTHERS = 4,
  NATIVE_MENU_ITEM_ROLE_SHOW_ALL = 5,
  NATIVE_MENU_ITEM_ROLE_QUIT = 6,
  NATIVE_MENU_ITEM_ROLE_UNDO = 7,
  NATIVE_MENU_ITEM_ROLE_REDO = 8,
  NATIVE_MENU_ITEM_ROLE_CUT = 9,
  NATIVE_MENU_ITEM_ROLE_COPY = 10,
  NATIVE_MENU_ITEM_ROLE_PASTE = 11,
  NATIVE_MENU_ITEM_ROLE_PASTE_AND_MATCH_STYLE = 12,
  NATIVE_MENU_ITEM_ROLE_DELETE = 13,
  NATIVE_MENU_ITEM_ROLE_SELECT_ALL = 14,
  NATIVE_MENU_ITEM_ROLE_FIND = 15,
  NATIVE_MENU_ITEM_ROLE_FIND_NEXT = 16,
  NATIVE_MENU_ITEM_ROLE_FIND_PREVIOUS = 17,
  NATIVE_MENU_ITEM_ROLE_USE_SELECTION_FOR_FIND = 18,
  NATIVE_MENU_ITEM_ROLE_SPELLING = 19,
  NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING = 20,
  NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING_WHILE_TYPING = 21,
  NATIVE_MENU_ITEM_ROLE_CLOSE_WINDOW = 22,
  NATIVE_MENU_ITEM_ROLE_MINIMIZE = 23,
  NATIVE_MENU_ITEM_ROLE_ZOOM = 24,
  NATIVE_MENU_ITEM_ROLE_TOGGLE_FULL_SCREEN = 25,
  NATIVE_MENU_ITEM_ROLE_BRING_ALL_TO_FRONT = 26,
  NATIVE_MENU_ITEM_ROLE_WINDOWS = 27,
  NATIVE_MENU_ITEM_ROLE_HELP = 28,
  NATIVE_MENU_ITEM_ROLE_FIND_AND_REPLACE = 29,
  NATIVE_MENU_ITEM_ROLE_JUMP_TO_SELECTION = 30,
  NATIVE_MENU_ITEM_ROLE_CHECK_GRAMMAR_WITH_SPELLING = 31,
  NATIVE_MENU_ITEM_ROLE_CORRECT_SPELLING_AUTOMATICALLY = 32,
  NATIVE_MENU_ITEM_ROLE_SHOW_SUBSTITUTIONS = 33,
  NATIVE_MENU_ITEM_ROLE_SMART_COPY_PASTE = 34,
  NATIVE_MENU_ITEM_ROLE_SMART_QUOTES = 35,
  NATIVE_MENU_ITEM_ROLE_SMART_DASHES = 36,
  NATIVE_MENU_ITEM_ROLE_SMART_LINKS = 37,
  NATIVE_MENU_ITEM_ROLE_DATA_DETECTORS = 38,
  NATIVE_MENU_ITEM_ROLE_TEXT_REPLACEMENT = 39,
  NATIVE_MENU_ITEM_ROLE_UPPERCASE = 40,
  NATIVE_MENU_ITEM_ROLE_LOWERCASE = 41,
  NATIVE_MENU_ITEM_ROLE_CAPITALIZE = 42,
  NATIVE_MENU_ITEM_ROLE_START_SPEAKING = 43,
  NATIVE_MENU_ITEM_ROLE_STOP_SPEAKING = 44,
} native_menu_item_role_t;

typedef enum {
  NATIVE_MENU_BACKEND_NATIVE = 0,
  NATIVE_MENU_BACKEND_WIN_UI3 = 1,
} native_menu_backend_t;

typedef enum {
  NATIVE_MENU_ITEM_TYPE_NORMAL = 0,
  NATIVE_MENU_ITEM_TYPE_CHECKBOX = 1,
  NATIVE_MENU_ITEM_TYPE_RADIO = 2,
  NATIVE_MENU_ITEM_TYPE_SEPARATOR = 3,
  NATIVE_MENU_ITEM_TYPE_SUBMENU = 4,
} native_menu_item_type_t;

typedef enum {
  NATIVE_MENU_ITEM_STATE_UNCHECKED = 0,
  NATIVE_MENU_ITEM_STATE_CHECKED = 1,
  NATIVE_MENU_ITEM_STATE_MIXED = 2,
} native_menu_item_state_t;

/// Opaque MenuItem handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_MENU_ITEM rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_menu_item_t;

/// Never refers to a live MenuItem.
#define NATIVE_INVALID_MENU_ITEM ((native_menu_item_t)0)

/// Owning list of MenuItem handles.
typedef struct {
  native_menu_item_t* menu_items;
  long count;
} native_menu_item_list_t;

/// Opaque Menu handle.
///
/// A generational index into the library's handle table, NOT a pointer:
/// never dereference it, and compare it against NATIVE_INVALID_MENU rather than NULL.
/// Releasing a handle invalidates it; later calls fail safely instead of
/// touching freed memory.
typedef uint64_t native_menu_t;

/// Never refers to a live Menu.
#define NATIVE_INVALID_MENU ((native_menu_t)0)

/// Which concrete MenuEvent arrived.
typedef enum {
  NATIVE_MENU_EVENT_TYPE_OPENED = 0,
  NATIVE_MENU_EVENT_TYPE_CLOSED = 1,
  NATIVE_MENU_EVENT_TYPE_ITEM_CLICKED = 2,
  NATIVE_MENU_EVENT_TYPE_ITEM_SUBMENU_OPENED = 3,
  NATIVE_MENU_EVENT_TYPE_ITEM_SUBMENU_CLOSED = 4,
  NATIVE_MENU_EVENT_TYPE_ITEM_VALIDATING = 5,
} native_menu_event_type_t;

/// One MenuEvent, tagged by its concrete type.
///
/// Synchronous callbacks borrow this payload until they return. Async callbacks
/// borrow it until event_delivery_complete. Copy anything needed after that.
typedef struct {
  native_menu_event_type_t type;
  union {
    struct {
      native_menu_id_t menu_id;
    } opened;
    struct {
      native_menu_id_t menu_id;
    } closed;
    struct {
      native_menu_item_id_t item_id;
    } item_clicked;
    struct {
      native_menu_item_id_t item_id;
    } item_submenu_opened;
    struct {
      native_menu_item_id_t item_id;
    } item_submenu_closed;
    struct {
      native_menu_item_id_t item_id;
    } item_validating;
  } data;
} native_menu_event_t;

typedef void (*native_menu_event_callback_t)(const native_menu_event_t* event, void* user_data);
typedef void (*native_menu_event_callback_t_async)(const native_menu_event_t* event, native_event_delivery_t delivery, void* user_data);

/// Creates a MenuItem instance; release it with native_menu_item_free().
FFI_PLUGIN_EXPORT
native_menu_item_t native_menu_item_create_with_label_and_type(const char* label, native_menu_item_type_t type);

/// Creates a MenuItem instance; release it with native_menu_item_free().
FFI_PLUGIN_EXPORT
native_menu_item_t native_menu_item_create_with_native_item(void* native_item);

FFI_PLUGIN_EXPORT
native_menu_item_id_t native_menu_item_get_id(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
native_menu_item_type_t native_menu_item_get_type(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_label(native_menu_item_t menu_item, const char* label);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_menu_item_get_label(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_icon(native_menu_item_t menu_item, native_image_t image);

/// Caller owns the returned handle; release it with native_image_free().
FFI_PLUGIN_EXPORT
native_image_t native_menu_item_get_icon(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_tooltip(native_menu_item_t menu_item, const char* tooltip);

/// Caller owns the returned string; free it with free_c_str().
FFI_PLUGIN_EXPORT
char* native_menu_item_get_tooltip(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_accelerator(native_menu_item_t menu_item, const native_keyboard_accelerator_t* accelerator);

FFI_PLUGIN_EXPORT
native_keyboard_accelerator_t native_menu_item_get_accelerator(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_enabled(native_menu_item_t menu_item, bool enabled);

FFI_PLUGIN_EXPORT
bool native_menu_item_is_enabled(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
bool native_menu_item_set_role(native_menu_item_t menu_item, native_menu_item_role_t role);

FFI_PLUGIN_EXPORT
native_menu_item_role_t native_menu_item_get_role(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_state(native_menu_item_t menu_item, native_menu_item_state_t state);

FFI_PLUGIN_EXPORT
native_menu_item_state_t native_menu_item_get_state(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_radio_group(native_menu_item_t menu_item, int group_id);

FFI_PLUGIN_EXPORT
int native_menu_item_get_radio_group(native_menu_item_t menu_item);

FFI_PLUGIN_EXPORT
void native_menu_item_set_submenu(native_menu_item_t menu_item, native_menu_t submenu);

/// Caller owns the returned handle; release it with native_menu_free().
FFI_PLUGIN_EXPORT
native_menu_t native_menu_item_get_submenu(native_menu_item_t menu_item);

/// Platform-specific native object (NSScreen*, HMONITOR, ...).
FFI_PLUGIN_EXPORT
void* native_menu_item_get_native_object(native_menu_item_t menu_item);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_menu_item_free(native_menu_item_t menu_item);

/// Frees the array and releases every handle it contains.
FFI_PLUGIN_EXPORT
void native_menu_item_list_free(native_menu_item_list_t* list);

/// Frees only the array; the caller takes over the handles.
FFI_PLUGIN_EXPORT
void native_menu_item_list_release(native_menu_item_list_t* list);

/// Registers @p callback for every MenuEvent this MenuItem emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_menu_item_add_listener(native_menu_item_t menu_item, native_menu_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_menu_item_add_listener_async(native_menu_item_t menu_item, native_menu_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_menu_item_remove_listener(native_menu_item_t menu_item, native_listener_id_t listener_id);

/// Creates a Menu instance; release it with native_menu_free().
FFI_PLUGIN_EXPORT
native_menu_t native_menu_create(void);

/// Creates a Menu instance; release it with native_menu_free().
FFI_PLUGIN_EXPORT
native_menu_t native_menu_create_with_native_menu(void* native_menu);

FFI_PLUGIN_EXPORT
native_menu_id_t native_menu_get_id(native_menu_t menu);

FFI_PLUGIN_EXPORT
bool native_menu_set_backend(native_menu_t menu, native_menu_backend_t backend);

FFI_PLUGIN_EXPORT
native_menu_backend_t native_menu_get_backend(native_menu_t menu);

FFI_PLUGIN_EXPORT
bool native_menu_is_backend_supported(native_menu_backend_t backend);

FFI_PLUGIN_EXPORT
void native_menu_add_item(native_menu_t menu, native_menu_item_t item);

FFI_PLUGIN_EXPORT
void native_menu_insert_item(native_menu_t menu, unsigned long index, native_menu_item_t item);

FFI_PLUGIN_EXPORT
bool native_menu_remove_item(native_menu_t menu, native_menu_item_t item);

FFI_PLUGIN_EXPORT
bool native_menu_remove_item_by_id(native_menu_t menu, native_menu_item_id_t item_id);

FFI_PLUGIN_EXPORT
bool native_menu_remove_item_at(native_menu_t menu, unsigned long index);

FFI_PLUGIN_EXPORT
void native_menu_clear(native_menu_t menu);

FFI_PLUGIN_EXPORT
void native_menu_add_separator(native_menu_t menu);

FFI_PLUGIN_EXPORT
void native_menu_insert_separator(native_menu_t menu, unsigned long index);

FFI_PLUGIN_EXPORT
unsigned long native_menu_get_item_count(native_menu_t menu);

/// Caller owns the returned handle; release it with native_menu_item_free().
FFI_PLUGIN_EXPORT
native_menu_item_t native_menu_get_item_at(native_menu_t menu, unsigned long index);

/// Caller owns the returned handle; release it with native_menu_item_free().
FFI_PLUGIN_EXPORT
native_menu_item_t native_menu_get_item_by_id(native_menu_t menu, native_menu_item_id_t item_id);

FFI_PLUGIN_EXPORT
native_menu_item_list_t native_menu_get_all_items(native_menu_t menu);

FFI_PLUGIN_EXPORT
bool native_menu_open(native_menu_t menu, native_positioning_strategy_t strategy, native_placement_t placement);

FFI_PLUGIN_EXPORT
bool native_menu_close(native_menu_t menu);

/// Platform-specific native object (NSScreen*, HMONITOR, ...).
FFI_PLUGIN_EXPORT
void* native_menu_get_native_object(native_menu_t menu);

/// Releases the caller's reference. Safe to call with an invalid or
/// already-released handle.
FFI_PLUGIN_EXPORT
void native_menu_free(native_menu_t menu);

/// Registers @p callback for every MenuEvent this Menu emits.
/// @return the listener id, or NATIVE_INVALID_LISTENER_ID on failure.
FFI_PLUGIN_EXPORT
native_listener_id_t native_menu_add_listener(native_menu_t menu, native_menu_event_callback_t callback, void* user_data, native_release_user_data_t release_user_data);

/// Registers an asynchronous callback. Its event, borrowed handles and user_data
/// remain valid until event_delivery_complete is called, including after removal.
/// Every delivered payload must be acknowledged. Check is_active before invoking a queued callback.
FFI_PLUGIN_EXPORT
native_listener_id_t native_menu_add_listener_async(native_menu_t menu, native_menu_event_callback_t_async callback, void* user_data, native_release_user_data_t release_user_data);

/// Unregisters a listener. Returns false if unknown.
FFI_PLUGIN_EXPORT
bool native_menu_remove_listener(native_menu_t menu, native_listener_id_t listener_id);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
namespace nativeapi {
class MenuEvent;
}  // namespace nativeapi

/// Fills @p out from @p event. Returns false when the event is not one
/// of the concrete types the C ABI knows about.
bool to_c_menu_event(const nativeapi::MenuEvent& event, native_menu_event_t* out);
/// Releases everything to_c_menu_event() allocated.
void free_c_menu_event(native_menu_event_t* value);

#endif

#ifdef __cplusplus
#include "../menu.h"
#include "string_utils_c.h"
#include "user_data.h"

// Conversion helpers between these C types and their C++ originals.

inline native_menu_item_role_t to_c_menu_item_role(nativeapi::MenuItemRole value);
inline nativeapi::MenuItemRole to_cpp_menu_item_role(native_menu_item_role_t value);
inline native_menu_backend_t to_c_menu_backend(nativeapi::MenuBackend value);
inline nativeapi::MenuBackend to_cpp_menu_backend(native_menu_backend_t value);
inline native_menu_item_type_t to_c_menu_item_type(nativeapi::MenuItemType value);
inline nativeapi::MenuItemType to_cpp_menu_item_type(native_menu_item_type_t value);
inline native_menu_item_state_t to_c_menu_item_state(nativeapi::MenuItemState value);
inline nativeapi::MenuItemState to_cpp_menu_item_state(native_menu_item_state_t value);

inline native_menu_item_role_t to_c_menu_item_role(nativeapi::MenuItemRole value) {
  switch (value) {
    case nativeapi::MenuItemRole::None:
      return NATIVE_MENU_ITEM_ROLE_NONE;
    case nativeapi::MenuItemRole::About:
      return NATIVE_MENU_ITEM_ROLE_ABOUT;
    case nativeapi::MenuItemRole::Services:
      return NATIVE_MENU_ITEM_ROLE_SERVICES;
    case nativeapi::MenuItemRole::Hide:
      return NATIVE_MENU_ITEM_ROLE_HIDE;
    case nativeapi::MenuItemRole::HideOthers:
      return NATIVE_MENU_ITEM_ROLE_HIDE_OTHERS;
    case nativeapi::MenuItemRole::ShowAll:
      return NATIVE_MENU_ITEM_ROLE_SHOW_ALL;
    case nativeapi::MenuItemRole::Quit:
      return NATIVE_MENU_ITEM_ROLE_QUIT;
    case nativeapi::MenuItemRole::Undo:
      return NATIVE_MENU_ITEM_ROLE_UNDO;
    case nativeapi::MenuItemRole::Redo:
      return NATIVE_MENU_ITEM_ROLE_REDO;
    case nativeapi::MenuItemRole::Cut:
      return NATIVE_MENU_ITEM_ROLE_CUT;
    case nativeapi::MenuItemRole::Copy:
      return NATIVE_MENU_ITEM_ROLE_COPY;
    case nativeapi::MenuItemRole::Paste:
      return NATIVE_MENU_ITEM_ROLE_PASTE;
    case nativeapi::MenuItemRole::PasteAndMatchStyle:
      return NATIVE_MENU_ITEM_ROLE_PASTE_AND_MATCH_STYLE;
    case nativeapi::MenuItemRole::Delete:
      return NATIVE_MENU_ITEM_ROLE_DELETE;
    case nativeapi::MenuItemRole::SelectAll:
      return NATIVE_MENU_ITEM_ROLE_SELECT_ALL;
    case nativeapi::MenuItemRole::Find:
      return NATIVE_MENU_ITEM_ROLE_FIND;
    case nativeapi::MenuItemRole::FindNext:
      return NATIVE_MENU_ITEM_ROLE_FIND_NEXT;
    case nativeapi::MenuItemRole::FindPrevious:
      return NATIVE_MENU_ITEM_ROLE_FIND_PREVIOUS;
    case nativeapi::MenuItemRole::UseSelectionForFind:
      return NATIVE_MENU_ITEM_ROLE_USE_SELECTION_FOR_FIND;
    case nativeapi::MenuItemRole::Spelling:
      return NATIVE_MENU_ITEM_ROLE_SPELLING;
    case nativeapi::MenuItemRole::CheckSpelling:
      return NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING;
    case nativeapi::MenuItemRole::CheckSpellingWhileTyping:
      return NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING_WHILE_TYPING;
    case nativeapi::MenuItemRole::CloseWindow:
      return NATIVE_MENU_ITEM_ROLE_CLOSE_WINDOW;
    case nativeapi::MenuItemRole::Minimize:
      return NATIVE_MENU_ITEM_ROLE_MINIMIZE;
    case nativeapi::MenuItemRole::Zoom:
      return NATIVE_MENU_ITEM_ROLE_ZOOM;
    case nativeapi::MenuItemRole::ToggleFullScreen:
      return NATIVE_MENU_ITEM_ROLE_TOGGLE_FULL_SCREEN;
    case nativeapi::MenuItemRole::BringAllToFront:
      return NATIVE_MENU_ITEM_ROLE_BRING_ALL_TO_FRONT;
    case nativeapi::MenuItemRole::Windows:
      return NATIVE_MENU_ITEM_ROLE_WINDOWS;
    case nativeapi::MenuItemRole::Help:
      return NATIVE_MENU_ITEM_ROLE_HELP;
    case nativeapi::MenuItemRole::FindAndReplace:
      return NATIVE_MENU_ITEM_ROLE_FIND_AND_REPLACE;
    case nativeapi::MenuItemRole::JumpToSelection:
      return NATIVE_MENU_ITEM_ROLE_JUMP_TO_SELECTION;
    case nativeapi::MenuItemRole::CheckGrammarWithSpelling:
      return NATIVE_MENU_ITEM_ROLE_CHECK_GRAMMAR_WITH_SPELLING;
    case nativeapi::MenuItemRole::CorrectSpellingAutomatically:
      return NATIVE_MENU_ITEM_ROLE_CORRECT_SPELLING_AUTOMATICALLY;
    case nativeapi::MenuItemRole::ShowSubstitutions:
      return NATIVE_MENU_ITEM_ROLE_SHOW_SUBSTITUTIONS;
    case nativeapi::MenuItemRole::SmartCopyPaste:
      return NATIVE_MENU_ITEM_ROLE_SMART_COPY_PASTE;
    case nativeapi::MenuItemRole::SmartQuotes:
      return NATIVE_MENU_ITEM_ROLE_SMART_QUOTES;
    case nativeapi::MenuItemRole::SmartDashes:
      return NATIVE_MENU_ITEM_ROLE_SMART_DASHES;
    case nativeapi::MenuItemRole::SmartLinks:
      return NATIVE_MENU_ITEM_ROLE_SMART_LINKS;
    case nativeapi::MenuItemRole::DataDetectors:
      return NATIVE_MENU_ITEM_ROLE_DATA_DETECTORS;
    case nativeapi::MenuItemRole::TextReplacement:
      return NATIVE_MENU_ITEM_ROLE_TEXT_REPLACEMENT;
    case nativeapi::MenuItemRole::Uppercase:
      return NATIVE_MENU_ITEM_ROLE_UPPERCASE;
    case nativeapi::MenuItemRole::Lowercase:
      return NATIVE_MENU_ITEM_ROLE_LOWERCASE;
    case nativeapi::MenuItemRole::Capitalize:
      return NATIVE_MENU_ITEM_ROLE_CAPITALIZE;
    case nativeapi::MenuItemRole::StartSpeaking:
      return NATIVE_MENU_ITEM_ROLE_START_SPEAKING;
    case nativeapi::MenuItemRole::StopSpeaking:
      return NATIVE_MENU_ITEM_ROLE_STOP_SPEAKING;
    default:
      return NATIVE_MENU_ITEM_ROLE_NONE;
  }
}

inline nativeapi::MenuItemRole to_cpp_menu_item_role(native_menu_item_role_t value) {
  switch (value) {
    case NATIVE_MENU_ITEM_ROLE_NONE:
      return nativeapi::MenuItemRole::None;
    case NATIVE_MENU_ITEM_ROLE_ABOUT:
      return nativeapi::MenuItemRole::About;
    case NATIVE_MENU_ITEM_ROLE_SERVICES:
      return nativeapi::MenuItemRole::Services;
    case NATIVE_MENU_ITEM_ROLE_HIDE:
      return nativeapi::MenuItemRole::Hide;
    case NATIVE_MENU_ITEM_ROLE_HIDE_OTHERS:
      return nativeapi::MenuItemRole::HideOthers;
    case NATIVE_MENU_ITEM_ROLE_SHOW_ALL:
      return nativeapi::MenuItemRole::ShowAll;
    case NATIVE_MENU_ITEM_ROLE_QUIT:
      return nativeapi::MenuItemRole::Quit;
    case NATIVE_MENU_ITEM_ROLE_UNDO:
      return nativeapi::MenuItemRole::Undo;
    case NATIVE_MENU_ITEM_ROLE_REDO:
      return nativeapi::MenuItemRole::Redo;
    case NATIVE_MENU_ITEM_ROLE_CUT:
      return nativeapi::MenuItemRole::Cut;
    case NATIVE_MENU_ITEM_ROLE_COPY:
      return nativeapi::MenuItemRole::Copy;
    case NATIVE_MENU_ITEM_ROLE_PASTE:
      return nativeapi::MenuItemRole::Paste;
    case NATIVE_MENU_ITEM_ROLE_PASTE_AND_MATCH_STYLE:
      return nativeapi::MenuItemRole::PasteAndMatchStyle;
    case NATIVE_MENU_ITEM_ROLE_DELETE:
      return nativeapi::MenuItemRole::Delete;
    case NATIVE_MENU_ITEM_ROLE_SELECT_ALL:
      return nativeapi::MenuItemRole::SelectAll;
    case NATIVE_MENU_ITEM_ROLE_FIND:
      return nativeapi::MenuItemRole::Find;
    case NATIVE_MENU_ITEM_ROLE_FIND_NEXT:
      return nativeapi::MenuItemRole::FindNext;
    case NATIVE_MENU_ITEM_ROLE_FIND_PREVIOUS:
      return nativeapi::MenuItemRole::FindPrevious;
    case NATIVE_MENU_ITEM_ROLE_USE_SELECTION_FOR_FIND:
      return nativeapi::MenuItemRole::UseSelectionForFind;
    case NATIVE_MENU_ITEM_ROLE_SPELLING:
      return nativeapi::MenuItemRole::Spelling;
    case NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING:
      return nativeapi::MenuItemRole::CheckSpelling;
    case NATIVE_MENU_ITEM_ROLE_CHECK_SPELLING_WHILE_TYPING:
      return nativeapi::MenuItemRole::CheckSpellingWhileTyping;
    case NATIVE_MENU_ITEM_ROLE_CLOSE_WINDOW:
      return nativeapi::MenuItemRole::CloseWindow;
    case NATIVE_MENU_ITEM_ROLE_MINIMIZE:
      return nativeapi::MenuItemRole::Minimize;
    case NATIVE_MENU_ITEM_ROLE_ZOOM:
      return nativeapi::MenuItemRole::Zoom;
    case NATIVE_MENU_ITEM_ROLE_TOGGLE_FULL_SCREEN:
      return nativeapi::MenuItemRole::ToggleFullScreen;
    case NATIVE_MENU_ITEM_ROLE_BRING_ALL_TO_FRONT:
      return nativeapi::MenuItemRole::BringAllToFront;
    case NATIVE_MENU_ITEM_ROLE_WINDOWS:
      return nativeapi::MenuItemRole::Windows;
    case NATIVE_MENU_ITEM_ROLE_HELP:
      return nativeapi::MenuItemRole::Help;
    case NATIVE_MENU_ITEM_ROLE_FIND_AND_REPLACE:
      return nativeapi::MenuItemRole::FindAndReplace;
    case NATIVE_MENU_ITEM_ROLE_JUMP_TO_SELECTION:
      return nativeapi::MenuItemRole::JumpToSelection;
    case NATIVE_MENU_ITEM_ROLE_CHECK_GRAMMAR_WITH_SPELLING:
      return nativeapi::MenuItemRole::CheckGrammarWithSpelling;
    case NATIVE_MENU_ITEM_ROLE_CORRECT_SPELLING_AUTOMATICALLY:
      return nativeapi::MenuItemRole::CorrectSpellingAutomatically;
    case NATIVE_MENU_ITEM_ROLE_SHOW_SUBSTITUTIONS:
      return nativeapi::MenuItemRole::ShowSubstitutions;
    case NATIVE_MENU_ITEM_ROLE_SMART_COPY_PASTE:
      return nativeapi::MenuItemRole::SmartCopyPaste;
    case NATIVE_MENU_ITEM_ROLE_SMART_QUOTES:
      return nativeapi::MenuItemRole::SmartQuotes;
    case NATIVE_MENU_ITEM_ROLE_SMART_DASHES:
      return nativeapi::MenuItemRole::SmartDashes;
    case NATIVE_MENU_ITEM_ROLE_SMART_LINKS:
      return nativeapi::MenuItemRole::SmartLinks;
    case NATIVE_MENU_ITEM_ROLE_DATA_DETECTORS:
      return nativeapi::MenuItemRole::DataDetectors;
    case NATIVE_MENU_ITEM_ROLE_TEXT_REPLACEMENT:
      return nativeapi::MenuItemRole::TextReplacement;
    case NATIVE_MENU_ITEM_ROLE_UPPERCASE:
      return nativeapi::MenuItemRole::Uppercase;
    case NATIVE_MENU_ITEM_ROLE_LOWERCASE:
      return nativeapi::MenuItemRole::Lowercase;
    case NATIVE_MENU_ITEM_ROLE_CAPITALIZE:
      return nativeapi::MenuItemRole::Capitalize;
    case NATIVE_MENU_ITEM_ROLE_START_SPEAKING:
      return nativeapi::MenuItemRole::StartSpeaking;
    case NATIVE_MENU_ITEM_ROLE_STOP_SPEAKING:
      return nativeapi::MenuItemRole::StopSpeaking;
    default:
      return static_cast<nativeapi::MenuItemRole>(value);
  }
}

inline native_menu_backend_t to_c_menu_backend(nativeapi::MenuBackend value) {
  switch (value) {
    case nativeapi::MenuBackend::Native:
      return NATIVE_MENU_BACKEND_NATIVE;
    case nativeapi::MenuBackend::WinUI3:
      return NATIVE_MENU_BACKEND_WIN_UI3;
    default:
      return NATIVE_MENU_BACKEND_NATIVE;
  }
}

inline nativeapi::MenuBackend to_cpp_menu_backend(native_menu_backend_t value) {
  switch (value) {
    case NATIVE_MENU_BACKEND_NATIVE:
      return nativeapi::MenuBackend::Native;
    case NATIVE_MENU_BACKEND_WIN_UI3:
      return nativeapi::MenuBackend::WinUI3;
    default:
      return static_cast<nativeapi::MenuBackend>(value);
  }
}

inline native_menu_item_type_t to_c_menu_item_type(nativeapi::MenuItemType value) {
  switch (value) {
    case nativeapi::MenuItemType::Normal:
      return NATIVE_MENU_ITEM_TYPE_NORMAL;
    case nativeapi::MenuItemType::Checkbox:
      return NATIVE_MENU_ITEM_TYPE_CHECKBOX;
    case nativeapi::MenuItemType::Radio:
      return NATIVE_MENU_ITEM_TYPE_RADIO;
    case nativeapi::MenuItemType::Separator:
      return NATIVE_MENU_ITEM_TYPE_SEPARATOR;
    case nativeapi::MenuItemType::Submenu:
      return NATIVE_MENU_ITEM_TYPE_SUBMENU;
    default:
      return NATIVE_MENU_ITEM_TYPE_NORMAL;
  }
}

inline nativeapi::MenuItemType to_cpp_menu_item_type(native_menu_item_type_t value) {
  switch (value) {
    case NATIVE_MENU_ITEM_TYPE_NORMAL:
      return nativeapi::MenuItemType::Normal;
    case NATIVE_MENU_ITEM_TYPE_CHECKBOX:
      return nativeapi::MenuItemType::Checkbox;
    case NATIVE_MENU_ITEM_TYPE_RADIO:
      return nativeapi::MenuItemType::Radio;
    case NATIVE_MENU_ITEM_TYPE_SEPARATOR:
      return nativeapi::MenuItemType::Separator;
    case NATIVE_MENU_ITEM_TYPE_SUBMENU:
      return nativeapi::MenuItemType::Submenu;
    default:
      return static_cast<nativeapi::MenuItemType>(value);
  }
}

inline native_menu_item_state_t to_c_menu_item_state(nativeapi::MenuItemState value) {
  switch (value) {
    case nativeapi::MenuItemState::Unchecked:
      return NATIVE_MENU_ITEM_STATE_UNCHECKED;
    case nativeapi::MenuItemState::Checked:
      return NATIVE_MENU_ITEM_STATE_CHECKED;
    case nativeapi::MenuItemState::Mixed:
      return NATIVE_MENU_ITEM_STATE_MIXED;
    default:
      return NATIVE_MENU_ITEM_STATE_UNCHECKED;
  }
}

inline nativeapi::MenuItemState to_cpp_menu_item_state(native_menu_item_state_t value) {
  switch (value) {
    case NATIVE_MENU_ITEM_STATE_UNCHECKED:
      return nativeapi::MenuItemState::Unchecked;
    case NATIVE_MENU_ITEM_STATE_CHECKED:
      return nativeapi::MenuItemState::Checked;
    case NATIVE_MENU_ITEM_STATE_MIXED:
      return nativeapi::MenuItemState::Mixed;
    default:
      return static_cast<nativeapi::MenuItemState>(value);
  }
}

#endif  // __cplusplus
