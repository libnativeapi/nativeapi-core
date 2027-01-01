#import <Cocoa/Cocoa.h>

#include <cstdio>

#include "../src/accessibility_manager.h"
#include "../src/capi/accessibility_manager_c.h"
#include "../src/capi/clipboard_c.h"
#include "../src/capi/drop_target_c.h"
#include "../src/clipboard.h"
#include "../src/clipboard_impl.h"
#include "../src/launch_at_login.h"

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
    // 1. Extension-only image path classifier.
    CHECK(clipboard_internal::IsImageFilePath("/tmp/photo.png"));
    CHECK(clipboard_internal::IsImageFilePath("/tmp/PHOTO.JPG"));
    CHECK(clipboard_internal::IsImageFilePath("/tmp/clip.WebP"));
    CHECK(clipboard_internal::IsImageFilePath("/tmp/frame.heic"));
    CHECK(clipboard_internal::IsImageFilePath("C:\\Users\\demo\\image.tiff"));
    CHECK(!clipboard_internal::IsImageFilePath("/tmp/notes.txt"));
    CHECK(!clipboard_internal::IsImageFilePath("/tmp/document.pdf"));
    CHECK(!clipboard_internal::IsImageFilePath("/tmp/no_extension"));
    CHECK(!clipboard_internal::IsImageFilePath("/tmp/.png"));
    CHECK(!clipboard_internal::IsImageFilePath("/tmp/dir.png/file.txt"));

    // 2. ClipboardScope::HasImageFile() without decoding image contents (works even for
    // non-existent paths, proving no pixel decoding or file I/O occurs).
    auto scope = ClipboardScope::CreateUnique();
    CHECK(scope != nullptr);
    CHECK(!scope->HasImageFile());
    CHECK(scope->WriteText("plain text"));
    CHECK(!scope->HasImageFile());
    CHECK(scope->WriteFilePaths({"/tmp/nativeapi-nonexistent-document.txt"}));
    CHECK(scope->HasFilePaths());
    CHECK(!scope->HasImageFile());
    CHECK(scope->WriteFilePaths(
        {"/tmp/nativeapi-nonexistent-document.txt", "/tmp/nativeapi-nonexistent-photo.PNG"}));
    CHECK(scope->HasFilePaths());
    CHECK(scope->HasImageFile());
    CHECK(scope->Clear());
    CHECK(!scope->HasImageFile());
    scope->Release();

    // 3. LaunchAtLogin(id, display_name) on macOS uses mainAppService fallback when no bundled
    // LoginItem helper exists.
    LaunchAtLogin launch("com.example.crossplatform.app", "Example App");
    CHECK(launch.GetId() == "com.example.crossplatform.app");
    CHECK(launch.GetDisplayName() == "Example App");
    (void)launch.IsEnabled();

    // 4. AccessibilityManager::OpenPermissionSettings and C ABI symbols link cleanly.
    auto open_settings_fn = &native_accessibility_manager_open_permission_settings;
    auto has_image_file_fn = &native_clipboard_has_image_file;
    auto release_temp_fn = &native_drop_target_release_temporary_files;
    CHECK(open_settings_fn != nullptr && has_image_file_fn != nullptr &&
          release_temp_fn != nullptr);

    return 0;
  }
}
