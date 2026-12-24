#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "foundation/event.h"
#include "foundation/event_emitter.h"

namespace nativeapi {

class Image;

/** @brief Copyable clipboard content. Missing fields advertise no corresponding format. */
struct ClipboardData {
  /** UTF-8 plain text; nullopt differs from an empty string. */
  std::optional<std::string> text;
  /** UTF-8 HTML fragment; plain-text fallback must be supplied explicitly. */
  std::optional<std::string> html;
  /** UTF-8 Rich Text Format (RTF) payload; nullopt when absent. */
  std::optional<std::string> rtf;
  /** Raster image, or nullptr when absent. */
  std::shared_ptr<Image> image;
  /** Local absolute paths; an empty list advertises no files. */
  std::vector<std::string> file_paths;
};

/** @brief Base class for clipboard notifications. */
class ClipboardEvent : public Event {
 public:
  std::string GetTypeName() const override { return "ClipboardEvent"; }
};

/** @brief The clipboard may have changed; read it again to obtain current content. */
class ClipboardChangedEvent : public ClipboardEvent {
 public:
  std::string GetTypeName() const override { return "ClipboardChangedEvent"; }
};

/**
 * @brief Accesses the system copy/paste clipboard (not the X11 PRIMARY selection).
 *
 * Desktop calls and listener registration are UI-thread only; mobile backends marshal
 * calls to the host UI thread. Reads complete exactly
 * once, on a later UI-loop turn, and require a running host event loop. A callback's
 * first argument is false on access, conversion or concurrent-change failure; its
 * second argument is then default-initialized. Missing formats are successful reads.
 * Notifications may be coalesced and contain no clipboard content. Subscribing does
 * not emit an initial event. Writes replace every previous format and retain copies.
 * Native commit failures may leave the clipboard empty or partially updated.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - NSPasteboard; changeCount sampled every 100 ms
 * - Windows: ✅ Fully supported - Win32 clipboard and WM_CLIPBOARDUPDATE
 * - Linux: ⚠️ GTK 3 - Access follows compositor policy; persistence is best effort
 * - Android: ⚠️ NativeActivity host initialization required - C++/JNI ClipboardManager;
 *   focused metadata polling every 100 ms, including focus restoration; text/HTML writes
 *   need explicit text, clear requires Android 9+; image/file publication is unsupported
 * - iOS: ⚠️ Foreground only - UIPasteboard notifications and resume checks; reads
 *   follow system paste permission, file URLs remain subject to app sandbox access
 * - OpenHarmony: ⚠️ N-API UI host initialization required - Text/HTML, independent
 *   PixelMap images, readable local file/directory URIs and local change notifications;
 *   reads follow READ_PASTEBOARD permission policy. Foreign sandbox URIs that cannot
 *   resolve to an accessible local path are ignored. File conversion/validation
 *   completes before publication. Before initialization reads fail and writes return false.
 * - WASI: ⚠️ Browser host attachment required - Plain WASI reports IsSupported() == false.
 *   When a browser host with navigator.clipboard.writeText is attached via the opt-in
 *   WASI web adapter, IsSupported() returns true and WriteAsync()/WriteTextAsync() initiate
 *   the browser write synchronously within the user gesture and report authorization once
 *   asynchronously. Synchronous Write()/WriteText() remain false on WASI.
 *
 * @code
 * auto& clipboard = Clipboard::GetInstance();
 * ClipboardData data;
 * data.text = "Hello";
 * data.html = "<b>Hello</b>";
 * clipboard.Write(data);
 * clipboard.ReadText([](bool success, std::optional<std::string> text) {
 *   if (success && text) { }
 * });
 * @endcode
 */
class Clipboard : public EventEmitter<ClipboardEvent> {
 public:
  /** @brief Gets the process-wide clipboard service; callers do not own it. */
  static Clipboard& GetInstance();
  /** @brief Checks if the current session has a supported clipboard backend. */
  static bool IsSupported();
  /** @brief Checks if the current backend can report clipboard changes. */
  static bool IsChangeMonitoringSupported();

  virtual ~Clipboard();
  Clipboard(const Clipboard&) = delete;
  Clipboard& operator=(const Clipboard&) = delete;
  Clipboard(Clipboard&&) = delete;
  Clipboard& operator=(Clipboard&&) = delete;

  /** @brief Reads every supported format. @param callback Completion, or empty to do nothing. */
  void Read(std::function<void(bool, ClipboardData)> callback);
  /** @brief Reads plain text; successful absence is nullopt. @param callback Completion. */
  void ReadText(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an HTML fragment; successful absence is nullopt. @param callback Completion. */
  void ReadHtml(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an RTF payload; successful absence is nullopt. @param callback Completion. */
  void ReadRtf(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an independent image; successful absence is nullptr. @param callback Completion.
   */
  void ReadImage(std::function<void(bool, std::shared_ptr<Image>)> callback);
  /** @brief Reads local paths, ignoring remote URIs. @param callback Completion. */
  void ReadFilePaths(std::function<void(bool, std::vector<std::string>)> callback);
  /**
   * @brief Reads a custom/registered clipboard format encoded as Base64.
   * @param format Platform format identifier (e.g. UTI on macOS, registered format name on
   *        Windows, MIME target on Linux).
   * @param callback Completion; successful absence is nullopt.
   */
  void ReadFormatBase64(const std::string& format,
                        std::function<void(bool, std::optional<std::string>)> callback);

  /**
   * @brief Replaces the clipboard with copies of the supplied formats.
   * @param data Content; an entirely absent data package clears the clipboard.
   * @return false for unsupported sessions, invalid UTF-8/NUL, non-absolute paths,
   * invalid images, or native publication failure. No rollback is promised.
   * @see Clipboard for platform availability.
   */
  bool Write(const ClipboardData& data);
  /** @brief Writes only plain text. @param text UTF-8 text. @return false on failure. */
  bool WriteText(const std::string& text);
  /**
   * @brief Asynchronously replaces the clipboard and reports completion once.
   *
   * Initiates the platform write synchronously so browser hosts preserve transient user
   * activation from a click or key gesture, then invokes @p callback exactly once with
   * true on authorization/success or false on unsupported host, invalid data, permission
   * denial, or interruption. On desktop and mobile platforms this delegates to Write().
   *
   * @param data Content to publish.
   * @param callback Completion receiving true only when the write succeeded, or empty to ignore.
   * @see Clipboard for platform availability.
   */
  void WriteAsync(const ClipboardData& data, std::function<void(bool)> callback);
  /**
   * @brief Asynchronously writes only plain UTF-8 text and reports completion once.
   * @param text UTF-8 text.
   * @param callback Completion receiving true only when the write succeeded.
   * @see WriteAsync() for user-activation and failure semantics.
   */
  void WriteTextAsync(const std::string& text, std::function<void(bool)> callback);
  /** @brief Writes only HTML. Android requires Write with an explicit plain-text fallback.
   * @param html UTF-8 fragment. @return false on failure or unsupported HTML-only writes. */
  bool WriteHtml(const std::string& html);
  /** @brief Writes only RTF. @param rtf UTF-8 RTF payload. @return false on failure. */
  bool WriteRtf(const std::string& rtf);
  /** @brief Writes only an image. @param image Image, or nullptr to clear. @return false on
   * failure. */
  bool WriteImage(std::shared_ptr<Image> image);
  /** @brief Writes only paths. @param file_paths Absolute paths; empty clears. @return false on
   * failure. */
  bool WriteFilePaths(const std::vector<std::string>& file_paths);
  /**
   * @brief Replaces the clipboard with raw bytes for a custom format (Base64-encoded).
   * @param format Platform format identifier.
   * @param base64_data Base64-encoded payload.
   * @return false on failure or unsupported platform.
   */
  bool WriteFormatBase64(const std::string& format, const std::string& base64_data);
  /** @brief Clears all formats, including content owned by other apps. @return false on failure. */
  bool Clear();
  /**
   * @brief Gets the platform clipboard change sequence number.
   * @return Monotonic change count on macOS, Windows, iOS and monitored Linux sessions; 0 elsewhere.
   */
  int64_t GetChangeCount() const;
  /**
   * @brief Checks whether the current clipboard content is marked concealed or sensitive.
   *
   * Detects password-manager concealment markers (macOS org.nspasteboard.ConcealedType /
   * AutoGeneratedType, Windows ExcludeClipboardContentFromMonitorProcessing /
   * CanIncludeInClipboardHistory = 0, Linux x-kde-passwordManagerHint).
   */
  bool IsConcealed() const;
  /** @brief Checks if plain text is currently available without decoding it. */
  bool HasText() const;
  /** @brief Checks if HTML is currently available without decoding it. */
  bool HasHtml() const;
  /** @brief Checks if RTF is currently available without decoding it. */
  bool HasRtf() const;
  /** @brief Checks if an image is currently available without decoding it. */
  bool HasImage() const;
  /** @brief Checks if local file paths are currently available without decoding them. */
  bool HasFilePaths() const;
  /** @brief Checks if a custom/registered format is currently available. */
  bool HasFormat(const std::string& format) const;
  /** @brief Checks if native change monitoring is currently active. */
  bool IsMonitoring() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  Clipboard();
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

/**
 * @brief An isolated or named clipboard scope independent of the system clipboard.
 *
 * ClipboardScope provides a separate clipboard namespace for testing copy/paste
 * workflows or holding temporary in-app clipboard content without overwriting
 * the user's system clipboard or changing its change count.
 *
 * Two creation modes are supported:
 * - CreateUnique(): creates a fresh, private clipboard scope. Calling Release()
 *   or destroying the scope releases its backing store.
 * - FromName(name): creates or opens a named clipboard scope. Instances opened
 *   with the same name share content and change counts until cleared or until
 *   all holders release the scope (on macOS, the named NSPasteboard persists in
 *   the pasteboard server until cleared or released; on Windows and Linux, the
 *   process-local store lives while at least one handle remains active).
 *
 * When isolated clipboards are not supported on the current platform,
 * IsSupported() returns false and CreateUnique() / FromName() return nullptr
 * rather than falling back to the system clipboard.
 *
 * @note Platform availability:
 * - macOS: ✅ Fully supported - Independent NSPasteboard via pasteboardWithUniqueName / pasteboardWithName:
 * - Windows: ⚠️ In-process isolated store - Process-local named/unique clipboard independent of the Win32 system clipboard
 * - Linux: ⚠️ In-process isolated store - Process-local named/unique clipboard independent of the GTK/Wayland system clipboard
 * - Android: ❌ Not applicable - IsSupported() returns false; factory methods return nullptr
 * - iOS: ❌ Not applicable - IsSupported() returns false; factory methods return nullptr
 * - OpenHarmony: ❌ Not applicable - IsSupported() returns false; factory methods return nullptr
 *
 * @code
 * if (ClipboardScope::IsSupported()) {
 *   auto scope = ClipboardScope::CreateUnique();
 *   if (scope) {
 *     scope->WriteText("Isolated text");
 *     scope->ReadText([](bool ok, std::optional<std::string> text) {
 *       if (ok && text) { }
 *     });
 *     scope->Release();
 *   }
 * }
 * @endcode
 */
class ClipboardScope : public EventEmitter<ClipboardEvent> {
 public:
  /** @brief Checks if isolated/named clipboard scopes are supported on this platform. */
  static bool IsSupported();
  /**
   * @brief Creates a new unique isolated clipboard scope.
   * @return A new scope, or nullptr if unsupported or creation failed.
   *         Never falls back to the system clipboard.
   */
  static std::shared_ptr<ClipboardScope> CreateUnique();
  /**
   * @brief Creates or opens a named isolated clipboard scope.
   * @param name Non-empty valid UTF-8 scope name (must not name the system general clipboard).
   * @return A scope handle sharing content with other handles of the same name, or nullptr
   *         if unsupported, invalid, or creation failed. Never falls back to the system clipboard.
   */
  static std::shared_ptr<ClipboardScope> FromName(const std::string& name);

  virtual ~ClipboardScope();
  ClipboardScope(const ClipboardScope&) = delete;
  ClipboardScope& operator=(const ClipboardScope&) = delete;
  ClipboardScope(ClipboardScope&&) = delete;
  ClipboardScope& operator=(ClipboardScope&&) = delete;

  /** @brief Gets the scope's name, or an empty string after Release(). */
  std::string GetName() const;
  /** @brief Checks if this scope was created via CreateUnique(). */
  bool IsUnique() const;
  /** @brief Checks if Release() has been called on this scope. */
  bool IsReleased() const;
  /**
   * @brief Explicitly releases this clipboard scope handle.
   *
   * For unique scopes, destroys the underlying backing clipboard immediately.
   * For named scopes, detaches this handle without erasing content still held
   * by other handles. Subsequent read/write operations fail cleanly.
   */
  void Release();

  /** @brief Reads every supported format from this scope. @param callback Completion. */
  void Read(std::function<void(bool, ClipboardData)> callback);
  /** @brief Reads plain text from this scope; successful absence is nullopt. @param callback Completion. */
  void ReadText(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an HTML fragment from this scope; successful absence is nullopt. @param callback Completion. */
  void ReadHtml(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an RTF payload from this scope; successful absence is nullopt. @param callback Completion. */
  void ReadRtf(std::function<void(bool, std::optional<std::string>)> callback);
  /** @brief Reads an independent image from this scope; successful absence is nullptr. @param callback Completion. */
  void ReadImage(std::function<void(bool, std::shared_ptr<Image>)> callback);
  /** @brief Reads local file paths from this scope. @param callback Completion. */
  void ReadFilePaths(std::function<void(bool, std::vector<std::string>)> callback);
  /**
   * @brief Reads a custom/registered format from this scope encoded as Base64.
   * @param format Platform format identifier.
   * @param callback Completion; successful absence is nullopt.
   */
  void ReadFormatBase64(const std::string& format,
                        std::function<void(bool, std::optional<std::string>)> callback);

  /**
   * @brief Replaces this scope's content with copies of the supplied formats.
   * @param data Content; an entirely absent data package clears this scope.
   * @return false if released, unsupported, invalid, or publication fails.
   */
  bool Write(const ClipboardData& data);
  /** @brief Writes only plain text to this scope. @param text UTF-8 text. @return false on failure. */
  bool WriteText(const std::string& text);
  /** @brief Writes only HTML to this scope. @param html UTF-8 fragment. @return false on failure. */
  bool WriteHtml(const std::string& html);
  /** @brief Writes only RTF to this scope. @param rtf UTF-8 RTF payload. @return false on failure. */
  bool WriteRtf(const std::string& rtf);
  /** @brief Writes only an image to this scope. @param image Image, or nullptr to clear. @return false on failure. */
  bool WriteImage(std::shared_ptr<Image> image);
  /** @brief Writes only file paths to this scope. @param file_paths Absolute paths; empty clears. @return false on failure. */
  bool WriteFilePaths(const std::vector<std::string>& file_paths);
  /**
   * @brief Replaces this scope's content with raw bytes for a custom format (Base64-encoded).
   * @param format Platform format identifier.
   * @param base64_data Base64-encoded payload.
   * @return false on failure.
   */
  bool WriteFormatBase64(const std::string& format, const std::string& base64_data);
  /** @brief Clears all formats in this scope. @return false if released or on failure. */
  bool Clear();
  /** @brief Gets this scope's monotonic change sequence number, or 0 if released. */
  int64_t GetChangeCount() const;
  /** @brief Checks whether this scope's current content is marked concealed or sensitive. */
  bool IsConcealed() const;
  /** @brief Checks if plain text is currently available in this scope. */
  bool HasText() const;
  /** @brief Checks if HTML is currently available in this scope. */
  bool HasHtml() const;
  /** @brief Checks if RTF is currently available in this scope. */
  bool HasRtf() const;
  /** @brief Checks if an image is currently available in this scope. */
  bool HasImage() const;
  /** @brief Checks if local file paths are currently available in this scope. */
  bool HasFilePaths() const;
  /** @brief Checks if a custom/registered format is currently available in this scope. */
  bool HasFormat(const std::string& format) const;
  /** @brief Checks if change monitoring is currently active on this scope. */
  bool IsMonitoring() const;

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  class Impl;
  explicit ClipboardScope(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
