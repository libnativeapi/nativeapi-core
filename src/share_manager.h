#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "foundation/geometry.h"

namespace nativeapi {

class Image;
class Window;

/**
 * @brief Outcome status reported when a system share sheet session settles.
 */
enum class ShareStatus {
  /** No final outcome yet (initial/default value). */
  None,
  /** User completed sharing with a target application or service. */
  Completed,
  /** User dismissed or canceled the share sheet without selecting a target. */
  Canceled,
  /** Sharing failed due to invalid/empty content, file access error, or an OS failure. */
  Failed,
  /** System share sheet is not supported on the current platform or host. */
  Unsupported
};

/**
 * @brief Payload to present in the operating system's native share sheet.
 *
 * At least one of @ref text, @ref url, @ref image, or @ref file_paths must be
 * non-empty; otherwise Share() and ShareAnchored() fail immediately without
 * presenting a share sheet.
 */
struct ShareContent {
  /** Optional UTF-8 plain text to share. */
  std::optional<std::string> text;
  /** Optional URL string to share (for example, "https://example.com"). */
  std::optional<std::string> url;
  /** Optional share sheet header title or email subject line. */
  std::optional<std::string> title;
  /** Optional in-memory image (encoded to a temporary PNG in the cache directory when required by the OS). */
  std::shared_ptr<Image> image;
  /** Local file paths or authorized platform file/content URIs to share. */
  std::vector<std::string> file_paths;
  /** Explicit MIME type override (e.g. "application/pdf"); empty auto-detects from content/extension. */
  std::string mime_type;
  /** Optional host window for popover/sheet parenting; nullptr uses the active key window. */
  std::shared_ptr<Window> parent_window;
};

/**
 * @brief Completion payload delivered by ShareManager::Share() and ShareManager::ShareAnchored().
 */
struct ShareResult {
  /** Final share outcome. */
  ShareStatus status = ShareStatus::None;
  /** Target package/activity or service identifier when reported by the OS, or empty string. */
  std::string chosen_target;
  /** Diagnostic error message when status is Failed or Unsupported, or empty string. */
  std::string error_message;
};

/**
 * @brief Presents the operating system's native share sheet for text, links, images, and files.
 *
 * ShareManager shields callers from platform-specific share sheet pitfalls, including
 * Android FileProvider URI authorization and cancel-detection fallback, iPad mandatory
 * popover anchoring, and macOS coordinate-space conversion.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSSharingServicePicker anchored to the parent/key window with
 *   top-left logical coordinates converted to AppKit view coordinates.
 * - Windows: ✅ Fully supported - WinRT IDataTransferManagerInterop (GetForWindow / ShowShareUIForWindow)
 *   populating DataPackage asynchronously without blocking the STA thread.
 * - Linux: ❌ Not applicable - IsSupported() returns false; calls deliver ShareStatus::Unsupported.
 * - Android: ✅ Fully supported - Intent.ACTION_SEND / ACTION_SEND_MULTIPLE + ClipData +
 *   FLAG_GRANT_READ_URI_PERMISSION with automatic FileProvider staging under
 *   `${applicationId}.nativeapi.fileprovider`, IntentSender target tracking, and Activity.onResume
 *   cancel fallback.
 * - iOS: ✅ Fully supported - UIActivityViewController presented from the top active view controller,
 *   with mandatory popoverPresentationController anchoring on iPad (centering automatically when
 *   called without an explicit anchor rect).
 * - OpenHarmony: ✅ Fully supported - @kit.ShareKit (@hms.collaboration.systemShare) SharedData and
 *   ShareController.show() with optional 2in1/MatePad anchor rect and dismiss settlement.
 * - WebAssembly: ❌ Not applicable - IsSupported() returns false; calls deliver ShareStatus::Unsupported.
 *
 * @code
 * ShareContent content;
 * content.text = "Check out libnativeapi!";
 * content.url = "https://github.com/libnativeapi/nativeapi";
 * content.title = "libnativeapi";
 * ShareManager::GetInstance().Share(content, [](const ShareResult& result) {
 *   if (result.status == ShareStatus::Completed) {
 *     // Shared successfully (result.chosen_target may identify the chosen app).
 *   }
 * });
 * @endcode
 */
class ShareManager {
 public:
  /**
   * @brief Gets the process-wide ShareManager singleton; callers do not own it.
   */
  static ShareManager& GetInstance();

  /**
   * @brief Checks whether the native system share sheet is supported on the current platform.
   *
   * @return true on macOS, Windows, Android, iOS, and OpenHarmony; false on Linux and WebAssembly.
   */
  static bool IsSupported();

  virtual ~ShareManager();
  ShareManager(const ShareManager&) = delete;
  ShareManager& operator=(const ShareManager&) = delete;
  ShareManager(ShareManager&&) = delete;
  ShareManager& operator=(ShareManager&&) = delete;

  /**
   * @brief Presents the system share sheet for @p content without an explicit anchor rectangle.
   *
   * On platforms that require a popover anchor (such as iPadOS and macOS), the share sheet
   * automatically centers on the resolved host window or root view without throwing.
   *
   * When @p content has no shareable payload (empty text, url, image, and file_paths), no system
   * UI is presented and @p callback is invoked on the main thread with ShareStatus::Failed and a
   * descriptive error_message.
   *
   * @param content The text, URL, image, and/or file paths to share.
   * @param callback Completion invoked once on the main thread when sharing settles, or empty to ignore.
   */
  void Share(const ShareContent& content,
             std::function<void(const ShareResult&)> callback);

  /**
   * @brief Presents the system share sheet anchored to @p anchor_rect in window logical coordinates.
   *
   * @param content The text, URL, image, and/or file paths to share.
   * @param anchor_rect Anchor rectangle in logical coordinates relative to the top-left corner of
   *                    the host window's content area (used by iPadOS, macOS, and OpenHarmony
   *                    2in1/MatePad; ignored on platforms whose share sheet is full-screen).
   * @param callback Completion invoked once on the main thread when sharing settles, or empty to ignore.
   */
  void ShareAnchored(const ShareContent& content,
                     Rectangle anchor_rect,
                     std::function<void(const ShareResult&)> callback);

 private:
  ShareManager();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
