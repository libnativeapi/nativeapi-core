#include <string.h>
#include "nativeapi.h"

static void read_text_callback(bool success,
                               const char* text,
                               native_event_delivery_t delivery,
                               void* user_data) {
  int* called = user_data;
  *called = !success && text == NULL && native_event_delivery_complete(delivery, false);
}

static void file_dialog_callback(bool accepted, void* user_data) {
  int* called = user_data;
  *called = !accepted;
}

static void write_text_callback(bool success, void* user_data) {
  int* called = user_data;
  *called = !success;
}

int wasi_c_smoke_test(void) {
  char* os_name = native_device_info_get_os_name();
  int ok = os_name && strcmp(os_name, "WASI") == 0;
  free_c_str(os_name);

  char* architecture = native_device_info_get_architecture();
  ok = ok && architecture && strcmp(architecture, sizeof(void*) == 8 ? "wasm64" : "wasm32") == 0;
  free_c_str(architecture);

  native_preferences_t preferences = native_preferences_create_with_scope("wasi-test");
  ok = ok && preferences != 0 && !native_preferences_set(preferences, "key", "value");
  char* value = native_preferences_get(preferences, "key", "fallback");
  ok = ok && value && strcmp(value, "fallback") == 0;
  free_c_str(value);
  native_preferences_free(preferences);
  int called = 0;
  native_clipboard_read_text(read_text_callback, &called, NULL);
  int dialog_called = 0;
  native_file_dialog_t dialog = native_file_dialog_create(NATIVE_FILE_DIALOG_MODE_OPEN_FILE);
  if (dialog) {
    native_file_dialog_open_async(dialog, file_dialog_callback, &dialog_called, NULL);
    ok = ok && dialog_called &&
         native_file_dialog_get_result(dialog) == NATIVE_FILE_DIALOG_RESULT_UNSUPPORTED &&
         native_file_dialog_get_selected_file_count(dialog) == 0;
    native_file_dialog_free(dialog);
  } else {
    ok = 0;
  }
  int write_called = 0;
  native_clipboard_write_text_async("hello", write_text_callback, &write_called, NULL);
  return ok && called && write_called && !native_clipboard_is_supported() &&
         !native_media_session_is_supported() &&
         !native_media_session_set_active(true) &&
         !native_media_session_is_active() &&
         native_media_session_get_playback_state() == NATIVE_MEDIA_PLAYBACK_STATE_NONE &&
         !native_audio_session_is_supported() &&
         !native_audio_session_set_active(true) &&
         native_audio_session_get_current_route() == NATIVE_AUDIO_ROUTE_UNKNOWN &&
         !native_audio_player_is_supported() &&
!native_audio_recorder_is_supported() &&
         !native_audio_recorder_is_format_supported(NATIVE_AUDIO_RECORD_FORMAT_AAC_M4A) &&
         !native_audio_recorder_is_format_supported(NATIVE_AUDIO_RECORD_FORMAT_WAV_PCM16) &&
         !native_tray_manager_is_supported() &&
         !native_menu_is_backend_supported(NATIVE_MENU_BACKEND_NATIVE) &&
         !native_menu_is_backend_supported(NATIVE_MENU_BACKEND_WIN_UI3);
}
