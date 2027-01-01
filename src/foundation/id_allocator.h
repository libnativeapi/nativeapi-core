#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace nativeapi {

/**
 * @brief Compile-time type tag baked into every allocated ID.
 *
 * Deliberately left undefined in the primary template: a type must opt in by
 * specializing this, and calling IdAllocator::Allocate<T>() for an unregistered
 * T is a compile error rather than a silent runtime surprise.
 *
 * These values are stable identifiers, not arbitrary numbers. They appear in
 * the high bits of every ID handed out, and the handle table
 * (foundation/handle_table.h) uses them to reject type-confused handles crossing
 * the C ABI. Therefore:
 *
 *   - NEVER renumber an existing entry.
 *   - Only append new entries.
 *   - Valid range is [kMinTypeValue, kMaxTypeValue].
 *
 * (Before this existed, tags were handed out by a runtime counter on a
 * first-call-wins basis, so the same C++ type could get a different tag from
 * one run to the next — useless for validating anything.)
 */
template <typename T>
struct IdTypeTag;

/**
 * @brief Base-class chain of a tagged type, for handle-table upcasts.
 *
 * A tag may name the exported base of its type (`using Base = View;` inside
 * `IdTypeTag<Button>`). The handle table then lets a handle to that type
 * resolve as any type along the chain, so a `Button` handle is also a valid
 * `View` handle across the C ABI. Only single inheritance is expressed; the
 * chain is at most kMaxDepth long.
 */
template <typename T, typename = void>
struct HandleTypeChain {
  using Root = T;
  static constexpr std::size_t kDepth = 1;
  static constexpr void Fill(uint32_t* tags) { tags[0] = IdTypeTag<T>::value; }
};
template <typename T>
struct HandleTypeChain<T, std::void_t<typename IdTypeTag<T>::Base>> {
  using Parent = HandleTypeChain<typename IdTypeTag<T>::Base>;
  using Root = typename Parent::Root;
  static constexpr std::size_t kDepth = Parent::kDepth + 1;
  static constexpr void Fill(uint32_t* tags) {
    tags[0] = IdTypeTag<T>::value;
    Parent::Fill(tags + 1);
  }
};

// Forward declarations for the registry below; each type's real definition
// lives in its own header.
class Display;
class Image;
class KeyboardMonitor;
class LaunchAtLogin;
class Menu;
class MenuItem;
class MessageDialog;
class PositioningStrategy;
class Preferences;
class SecureStorage;
class Shortcut;
class TrayIcon;
class Window;
class FileDialog;
class WindowDragSession;
class DropTarget;
class DragSource;
class WindowShape;
class WindowShadow;
class View;
class Label;
class Button;
class TextField;
class ImageView;
class EventRequest;
class EventDecision;
class WindowTaskbar;
class TaskbarThumbnailButton;
class CaptureSource;
class ScreenRecorder;
class Toggle;
class Checkbox;
class Slider;
class Picker;
class ProgressBar;
class ScrollView;
class VirtualList;
class CanvasView;
class TextView;
class AudioCapturer;
class RunningApplication;
class ClipboardScope;
class Separator;
class PermissionBatchResult;
class GeoPlace;
class GeocodeSession;
class Barcode;
class BarcodeScanSession;
class WebAuthSession;
class PickedContact;
class ContactPickSession;
class BlePeripheral;
class SpeechSynthesizer;
class SpeechVoice;
class SpeechRecognizer;
class AudioPlayer;
class AudioRecorder;
class NfcTag;
class MediaAsset;
class MediaPickSession;
class Timer;
class FrameClock;
class HttpClient;
class FileLock;
namespace capi { class EventDelivery; }

// ---------------------------------------------------------------------------
// Type tag registry — append only.
// ---------------------------------------------------------------------------
template <>
struct IdTypeTag<Window> {
  static constexpr uint32_t value = 1;
};
template <>
struct IdTypeTag<Menu> {
  static constexpr uint32_t value = 2;
};
template <>
struct IdTypeTag<MenuItem> {
  static constexpr uint32_t value = 3;
};
template <>
struct IdTypeTag<TrayIcon> {
  static constexpr uint32_t value = 4;
};
template <>
struct IdTypeTag<Display> {
  static constexpr uint32_t value = 5;
};
template <>
struct IdTypeTag<Shortcut> {
  static constexpr uint32_t value = 6;
};
// Tags 7+ exist for the handle table rather than for IdAllocator: these types
// never allocate an ID of their own, but every type that crosses the C ABI as a
// handle needs a tag so the table can reject type-confused handles.
template <>
struct IdTypeTag<Image> {
  static constexpr uint32_t value = 7;
};
template <>
struct IdTypeTag<Preferences> {
  static constexpr uint32_t value = 8;
};
template <>
struct IdTypeTag<SecureStorage> {
  static constexpr uint32_t value = 9;
};
template <>
struct IdTypeTag<LaunchAtLogin> {
  static constexpr uint32_t value = 10;
};
template <>
struct IdTypeTag<MessageDialog> {
  static constexpr uint32_t value = 11;
};
template <>
struct IdTypeTag<PositioningStrategy> {
  static constexpr uint32_t value = 12;
};
template <>
struct IdTypeTag<KeyboardMonitor> {
  static constexpr uint32_t value = 13;
};

template <>
struct IdTypeTag<FileDialog> {
  static constexpr uint32_t value = 14;
};
template <>
struct IdTypeTag<WindowDragSession> {
  static constexpr uint32_t value = 15;
};
template <>
struct IdTypeTag<DropTarget> {
  static constexpr uint32_t value = 16;
};
template <>
struct IdTypeTag<DragSource> {
  static constexpr uint32_t value = 17;
};
template <>
struct IdTypeTag<WindowShape> {
  static constexpr uint32_t value = 18;
};

template <>
struct IdTypeTag<WindowShadow> {
  static constexpr uint32_t value = 19;
};
// The View family. Every control names View as its Base, so a handle to a
// control also resolves as a View across the C ABI (handle_table.h).
template <>
struct IdTypeTag<View> {
  static constexpr uint32_t value = 20;
};
template <>
struct IdTypeTag<Label> {
  static constexpr uint32_t value = 21;
  using Base = View;
};
template <>
struct IdTypeTag<Button> {
  static constexpr uint32_t value = 22;
  using Base = View;
};
template <>
struct IdTypeTag<TextField> {
  static constexpr uint32_t value = 23;
  using Base = View;
};
template <>
struct IdTypeTag<ImageView> {
  static constexpr uint32_t value = 24;
  using Base = View;
};
template <>
struct IdTypeTag<EventRequest> {
  static constexpr uint32_t value = 25;
};
template <>
struct IdTypeTag<EventDecision> {
  static constexpr uint32_t value = 26;
};
template <>
struct IdTypeTag<capi::EventDelivery> {
  static constexpr uint32_t value = 27;
};
template <>
struct IdTypeTag<WindowTaskbar> {
  static constexpr uint32_t value = 28;
};
template <>
struct IdTypeTag<TaskbarThumbnailButton> {
  static constexpr uint32_t value = 29;
};
template <>
struct IdTypeTag<CaptureSource> {
  static constexpr uint32_t value = 30;
};
template <>
struct IdTypeTag<ScreenRecorder> {
  static constexpr uint32_t value = 31;
};
template <>
struct IdTypeTag<Toggle> {
  static constexpr uint32_t value = 32;
  using Base = View;
};
template <>
struct IdTypeTag<Checkbox> {
  static constexpr uint32_t value = 33;
  using Base = View;
};
template <>
struct IdTypeTag<Slider> {
  static constexpr uint32_t value = 34;
  using Base = View;
};
template <>
struct IdTypeTag<Picker> {
  static constexpr uint32_t value = 35;
  using Base = View;
};
template <>
struct IdTypeTag<ProgressBar> {
  static constexpr uint32_t value = 36;
  using Base = View;
};
template <>
struct IdTypeTag<ScrollView> {
  static constexpr uint32_t value = 37;
  using Base = View;
};
template <>
struct IdTypeTag<VirtualList> {
  static constexpr uint32_t value = 38;
  using Base = View;
};
template <>
struct IdTypeTag<CanvasView> {
  static constexpr uint32_t value = 39;
  using Base = View;
};
template <>
struct IdTypeTag<TextView> {
  static constexpr uint32_t value = 40;
  using Base = View;
};
template <>
struct IdTypeTag<AudioCapturer> {
  static constexpr uint32_t value = 41;
};
template <>
struct IdTypeTag<RunningApplication> {
  static constexpr uint32_t value = 42;
};
template <>
struct IdTypeTag<ClipboardScope> {
  static constexpr uint32_t value = 43;
};
template <>
struct IdTypeTag<Separator> {
  static constexpr uint32_t value = 44;
  using Base = View;
};
template <>
struct IdTypeTag<PermissionBatchResult> {
  static constexpr uint32_t value = 45;
};
template <>
struct IdTypeTag<MediaAsset> {
  static constexpr uint32_t value = 46;
};
template <>
struct IdTypeTag<MediaPickSession> {
  static constexpr uint32_t value = 47;
};
template <>
struct IdTypeTag<WebAuthSession> {
  static constexpr uint32_t value = 48;
};
template <>
struct IdTypeTag<Barcode> {
  static constexpr uint32_t value = 49;
};
template <>
struct IdTypeTag<BarcodeScanSession> {
  static constexpr uint32_t value = 50;
};
template <>
struct IdTypeTag<AudioRecorder> {
  static constexpr uint32_t value = 51;
};
template <>
struct IdTypeTag<AudioPlayer> {
  static constexpr uint32_t value = 52;
};
template <>
struct IdTypeTag<GeoPlace> {
  static constexpr uint32_t value = 53;
};
template <>
struct IdTypeTag<GeocodeSession> {
  static constexpr uint32_t value = 54;
};
template <>
struct IdTypeTag<PickedContact> {
  static constexpr uint32_t value = 55;
};
template <>
struct IdTypeTag<ContactPickSession> {
  static constexpr uint32_t value = 56;
};
template <>
struct IdTypeTag<NfcTag> {
  static constexpr uint32_t value = 57;
};
template <>
struct IdTypeTag<BlePeripheral> {
  static constexpr uint32_t value = 58;
};
template <>
struct IdTypeTag<SpeechSynthesizer> {
  static constexpr uint32_t value = 59;
};
template <>
struct IdTypeTag<SpeechVoice> {
  static constexpr uint32_t value = 60;
};
template <>
struct IdTypeTag<SpeechRecognizer> {
  static constexpr uint32_t value = 61;
};
// Keep tag 62 reserved for the parallel module work in #250.
template <>
struct IdTypeTag<Timer> {
  static constexpr uint32_t value = 63;
};
template <>
struct IdTypeTag<FrameClock> {
  static constexpr uint32_t value = 64;
};
template <>
struct IdTypeTag<HttpClient> {
  static constexpr uint32_t value = 65;
};
template <>
struct IdTypeTag<FileLock> {
  static constexpr uint32_t value = 66;
};

/**
 * Thread-safe ID allocator with type information.
 *
 * Each ID is a 32-bit value: [Type:8 bits][Sequence:24 bits]
 * Provides unique IDs for different object types with thread-safe allocation.
 *
 * ID Structure (32 bits):
 * +------------+--------------------------+
 * |  Type (8)  |    Sequence (24)         |
 * +------------+--------------------------+
 * Bits: 31-24     23-0
 *
 * Field Details:
 * - Type: 8-bit type identifier (1-255, 0 reserved for invalid), taken from the
 *   compile-time IdTypeTag<T> registry above — stable across runs.
 * - Sequence: 24-bit sequence number (1-16777215, 0 reserved for invalid)
 * - Invalid ID: 0x00000000 (both type and sequence are 0)
 *
 * Example:
 * - Type 1, Sequence 1: 0x01000001
 * - Type 2, Sequence 100: 0x02000064
 * - Type 5, Sequence 1000: 0x050003E8
 *
 * Thread Safety:
 * - All allocation operations are thread-safe using atomic operations
 * - Each type has its own independent sequence counter
 * - Type values are compile-time constants, so there is no assignment to race on
 */
class IdAllocator {
 public:
  using IdType = uint32_t;
  static_assert(sizeof(IdType) == 4, "IdAllocator::IdType must be 32-bit");

  /// Invalid ID value returned on allocation failure
  static constexpr IdType kInvalidId = 0u;

  /// Bit layout specification: [ type:8 | sequence:24 ]
  /// High 8 bits store the type identifier, low 24 bits store the sequence
  /// number
  static constexpr uint32_t kTypeBits = 8;       ///< Number of bits allocated for type information
  static constexpr uint32_t kSequenceBits = 24;  ///< Number of bits allocated for sequence numbers
  static constexpr uint32_t kTypeShift = 24;     ///< Bit shift amount to extract type from ID
  static constexpr uint32_t kTypeMask =
      0xFF000000u;  ///< Bit mask to extract type bits (high 8 bits)
  static constexpr uint32_t kSequenceMask =
      0x00FFFFFFu;  ///< Bit mask to extract sequence bits (low 24 bits)

  /// Valid type value range [1, 255] — the full width of the 8-bit type field.
  /// Type value 0 is reserved for invalid IDs (kInvalidId).
  ///
  /// This used to be capped at 10 for no structural reason, and exceeding it
  /// failed silently by returning kInvalidId. The field always had room for
  /// 255; the cap is simply gone now. Widening IdType itself was considered and
  /// rejected — it would ripple into native_*_id_t across the C ABI and all
  /// three language bindings to buy headroom nothing is close to needing.
  static constexpr uint32_t kMinTypeValue = 1u;    ///< Minimum valid type value
  static constexpr uint32_t kMaxTypeValue = 255u;  ///< Maximum valid type value

  /// Maximum number of unique IDs per type (2^24 - 1 = 16,777,215)
  /// Sequence 0 is reserved for invalid IDs, so maximum is kSequenceMask
  static constexpr uint32_t kMaxIdsPerType = kSequenceMask;

 private:
  /**
   * Gets the sequence counter for template type T.
   */
  template <typename T>
  static std::atomic<uint32_t>& GetCounter() {
    static std::atomic<uint32_t> counter{0};
    return counter;
  }

  /**
   * Gets the stable type value for template type T.
   *
   * Resolved entirely at compile time from the IdTypeTag<T> registry, so the
   * same type always yields the same value — across threads, across call
   * orders, and across runs.
   */
  template <typename T>
  static constexpr uint32_t GetTypeValue() {
    static_assert(IsValidType(IdTypeTag<T>::value),
                  "IdTypeTag<T>::value is outside [kMinTypeValue, kMaxTypeValue]. "
                  "Register the type in the tag registry in id_allocator.h.");
    return IdTypeTag<T>::value;
  }

 public:
  /**
   * Allocates a new unique ID for type T.
   * @return A unique ID, or kInvalidId if allocation failed.
   */
  template <typename T>
  static IdType Allocate() {
    // Stable, compile-time type value from the IdTypeTag<T> registry.
    // An unregistered type fails to compile rather than returning kInvalidId.
    constexpr uint32_t type_value = GetTypeValue<T>();

    // Atomically increment the sequence counter and saturate at kSequenceMask
    // (2^24 - 1) so further allocations always return kInvalidId instead of
    // wrapping the 24-bit sequence field and colliding with live IDs.
    auto& counter = GetCounter<T>();
    uint32_t current = counter.load(std::memory_order_relaxed);
    while (true) {
      if (current >= kSequenceMask) {
        return kInvalidId;
      }
      if (counter.compare_exchange_weak(current, current + 1u, std::memory_order_relaxed,
                                        std::memory_order_relaxed)) {
        const uint32_t sequence = current + 1u;
        return (type_value << kTypeShift) | sequence;
      }
    }
  }

  /**
   * Attempts to allocate an ID, returning kInvalidId on failure.
   */
  template <typename T>
  static IdType TryAllocate() {
    return Allocate<T>();
  }

  // ID Query Methods

  /**
   * Extracts the type from an ID.
   */
  static uint32_t GetType(IdType id);

  /**
   * Extracts the sequence number from an ID.
   */
  static uint32_t GetSequence(IdType id);

  /**
   * Checks if an ID is valid.
   */
  static bool IsValid(IdType id);

  /**
   * Extracts both type and sequence from an ID.
   */
  static std::pair<uint32_t, uint32_t> Decompose(IdType id);

  // Counter Management

  /**
   * Gets the current sequence counter for type T.
   */
  template <typename T>
  static uint32_t GetCurrentCount() {
    return GetCounter<T>().load(std::memory_order_relaxed);
  }

  /**
   * Resets the sequence counter for type T.
   */
  template <typename T>
  static void Reset() {
    GetCounter<T>().store(0, std::memory_order_relaxed);
  }

  /**
   * Validates if a type value is within the valid range.
   */
  static constexpr bool IsValidType(uint32_t type_value) {
    return type_value >= kMinTypeValue && type_value <= kMaxTypeValue;
  }
};

}  // namespace nativeapi
