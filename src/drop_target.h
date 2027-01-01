#pragma once

#include <memory>
#include <string>
#include <vector>

#include "drag_source.h"
#include "foundation/event.h"
#include "foundation/event_emitter.h"
#include "foundation/geometry.h"
#include "window.h"

namespace nativeapi {

/**
 * @brief Base class for events emitted by a DropTarget.
 *
 * Every event carries the cursor position relative to the top-left corner of
 * the window's content area, in logical pixels — the coordinate space of the
 * window's own content (a Flutter view, a web view), not the screen.
 */
class DropTargetEvent : public Event {
 public:
  DropTargetEvent(WindowId window_id, Point position)
      : window_id_(window_id), position_(position) {}
  virtual ~DropTargetEvent() = default;

  /**
   * @brief The window the target is attached to.
   */
  WindowId GetWindowId() const { return window_id_; }

  /**
   * @brief The cursor position relative to the window's content area.
   */
  Point GetPosition() const { return position_; }

  std::string GetTypeName() const override { return "DropTargetEvent"; }

 private:
  WindowId window_id_;
  Point position_;
};

/**
 * @brief A drag carrying files or text entered the window, and the target
 * accepted it.
 *
 * Drags the target does not support (no usable data, or an operation the
 * source does not offer) produce no events at all.
 */
class DropTargetEnteredEvent : public DropTargetEvent {
 public:
  using DropTargetEvent::DropTargetEvent;
  std::string GetTypeName() const override { return "DropTargetEnteredEvent"; }
};

/**
 * @brief The cursor moved while an accepted drag is over the window.
 */
class DropTargetMovedEvent : public DropTargetEvent {
 public:
  using DropTargetEvent::DropTargetEvent;
  std::string GetTypeName() const override { return "DropTargetMovedEvent"; }
};

/**
 * @brief The drag left the window, or was cancelled, without dropping.
 */
class DropTargetExitedEvent : public DropTargetEvent {
 public:
  using DropTargetEvent::DropTargetEvent;
  std::string GetTypeName() const override { return "DropTargetExitedEvent"; }
};

/**
 * @brief The data was dropped on the window.
 *
 * Ends the drag: no DropTargetExitedEvent follows.
 */
class DropTargetDroppedEvent : public DropTargetEvent {
 public:
  DropTargetDroppedEvent(WindowId window_id,
                         Point position,
                         std::vector<std::string> file_paths,
                         std::string text)
      : DropTargetEvent(window_id, position),
        file_paths_(std::move(file_paths)),
        text_(std::move(text)) {}

  /**
   * @brief Absolute paths of the dropped files and directories; empty when the
   * drag carried none.
   */
  std::vector<std::string> GetFilePaths() const { return file_paths_; }

  /**
   * @brief The dropped plain text (UTF-8); empty when the drag carried none.
   */
  std::string GetText() const { return text_; }

  std::string GetTypeName() const override { return "DropTargetDroppedEvent"; }

 private:
  std::vector<std::string> file_paths_;
  std::string text_;
};

/**
 * @brief A supported drag is being evaluated, before highlighting the target.
 * Synchronous listeners may call SetEnabled(false) to refuse it. Asynchronous
 * listeners should update the enabled state when the page changes instead.
 */
class DropTargetValidatingEvent : public DropTargetEvent {
 public:
  using DropTargetEvent::DropTargetEvent;
  std::string GetTypeName() const override { return "DropTargetValidatingEvent"; }
};

/** @brief A macOS file promise was accepted. Wait for Dropped or Failed. */
class DropTargetReceivingEvent : public DropTargetEvent {
 public:
  using DropTargetEvent::DropTargetEvent;
  std::string GetTypeName() const override { return "DropTargetReceivingEvent"; }
};

/** @brief A macOS image or promised file could not be materialized. */
class DropTargetFailedEvent : public DropTargetEvent {
 public:
  DropTargetFailedEvent(WindowId window_id, Point position, std::string message)
      : DropTargetEvent(window_id, position), message_(std::move(message)) {}
  /** @brief Returns the failure description, including timeouts. */
  std::string GetMessage() const { return message_; }
  std::string GetTypeName() const override { return "DropTargetFailedEvent"; }

 private:
  std::string message_;
};

/**
 * @brief Makes a window accept files and text dragged onto it — from a file
 * manager, another application, or another window of this one.
 *
 * The target is live while it has listeners: adding the first listener
 * registers the window as a drop destination, removing the last one (or
 * destroying the target) unregisters it. A window without a live target
 * refuses drops.
 *
 * A supported drag first produces DropTargetValidatingEvent. An accepted drag
 * produces DropTargetEnteredEvent, any number of DropTargetMovedEvent,
 * and then either DropTargetExitedEvent or DropTargetDroppedEvent. The dropped
 * data is only delivered with DropTargetDroppedEvent; platforms do not reliably
 * expose it earlier.
 *
 * @code
 * auto target = std::make_shared<DropTarget>(window);
 * target->AddListener<DropTargetDroppedEvent>([](const DropTargetDroppedEvent& event) {
 *   for (const auto& path : event.GetFilePaths()) {
 *     std::cout << "Dropped " << path << std::endl;
 *   }
 * });
 * @endcode
 *
 * Events are emitted on the main thread.
 *
 * Platform notes:
 * - macOS: a mouse-transparent overlay also accepts raw images and file
 *   promises. Images and fulfilled files arrive as temporary file paths valid
 *   until target destruction. Copy files before then for continued use.
 *   Receiving replaces the synchronous drop for promises. It ends in Dropped
 *   or Failed (including a 60-second timeout). Removing the last listener
 *   abandons pending deliveries and removes their partial files.
 * - Windows: the top-level window is registered with OLE (RegisterDragDrop),
 *   which also covers child windows such as a Flutter view. Registration fails
 *   if another component already registered the same window.
 * - Linux: the GTK window is made a drag destination; child widgets that are
 *   drag destinations themselves take precedence.
 * - OpenHarmony: public native ArkUI events accept Copy drops on a mounted
 *   NativeAPI content root (ContentSlot); children with their own destination
 *   handlers take precedence. Create the listener after mounting the root.
 *   Arbitrary ArkTS-only/Flutter content is not automatically wrapped. Move and
 *   Link are refused. Files require a locally readable SDK-granted URI.
 * - Android and iOS: IsSupported() returns false and no events are emitted.
 */
class DropTarget : public EventEmitter<DropTargetEvent> {
 public:
  /**
   * @brief Checks if windows can accept drops on this platform.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - AppKit content-view drop destination
   * - Windows: ✅ Fully supported - OLE window drop destination
   * - Linux: ✅ Fully supported - GTK window drop destination
   * - Android: ❌ Not applicable - Returns false
   * - iOS: ❌ Not applicable - Returns false
   * - OpenHarmony: ⚠️ Partial support - Initialized ArkUI host; registration
   *   additionally requires a mounted NativeAPI content root; Copy only
   */
  static bool IsSupported();

  /**
   * @brief Creates a drop target for a window.
   *
   * @param window The window to accept drops on. The target keeps a reference
   *        to it.
   */
  explicit DropTarget(std::shared_ptr<Window> window);
  virtual ~DropTarget();

  DropTarget(const DropTarget&) = delete;
  DropTarget& operator=(const DropTarget&) = delete;
  DropTarget(DropTarget&&) = delete;
  DropTarget& operator=(DropTarget&&) = delete;

  /**
   * @brief The window the target is attached to, or 0 if it was created
   * without one.
   */
  WindowId GetWindowId() const;

  /**
   * @brief Sets the operation the target performs on a drop.
   *
   * @param operation The operation to accept; defaults to DragOperation::Copy.
   *        A drag is only accepted when its source offers this operation.
   *        DragOperation::None refuses every drag.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Copy, Move and Link
   * - Windows: ✅ Fully supported - Copy, Move and Link
   * - Linux: ✅ Fully supported - Copy, Move and Link
   * - Android: ❌ Not applicable - Destination never activates
   * - iOS: ❌ Not applicable - Destination never activates
   * - OpenHarmony: ⚠️ Partial support - Only Copy accepts drops; None, Move and
   *   Link retain their requested value but refuse all incoming drags
   */
  void SetDropOperation(DragOperation operation);

  /**
   * @brief The operation the target performs on a drop.
   */
  DragOperation GetDropOperation() const;

  /**
   * @brief Sets whether new drags may enter (enabled by default).
   * @param is_enabled Set false to refuse entry without showing a drop cursor.
   */
  void SetEnabled(bool is_enabled);
  /**
   * @brief Checks if new drags are enabled.
   * @return false when disabled, independent of listener registration.
   */
  bool IsEnabled() const;

  /**
   * @brief Checks if the window is currently registered as a drop destination.
   *
   * @return false while the target has no listeners, when the platform does not
   *         support drops, or when registration failed.
   */
  bool IsActive() const;

  /**
   * @brief Releases temporary directories created for completed image or file-promise drops.
   *
   * Call this after copying or consuming delivered temporary files instead of waiting for
   * DropTarget destruction. Pending in-flight file-promise deliveries are unaffected.
   *
   * @note Platform availability:
   * - macOS: ✅ Fully supported - Removes completed temporary drop/file-promise directories created by this target
   * - Windows: ⚠️ No-op - Temporary drop directories are not created
   * - Linux: ⚠️ No-op - Temporary drop directories are not created
   * - Android: ❌ Not applicable - No-op
   * - iOS: ❌ Not applicable - No-op
   * - OpenHarmony: ⚠️ No-op - Temporary drop directories are not created
   */
  void ReleaseTemporaryFiles();

 protected:
  void StartEventListening() override;
  void StopEventListening() override;

 private:
  class Impl;
  std::unique_ptr<Impl> pimpl_;
};

}  // namespace nativeapi
