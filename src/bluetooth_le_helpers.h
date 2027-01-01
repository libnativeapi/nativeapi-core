#pragma once

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>
#if !defined(__wasi__)
#include <condition_variable>
#include <thread>
#endif

#include "foundation/dispatcher.h"

namespace nativeapi::ble_detail {

constexpr const char* kBleBaseUuidSuffix = "-0000-1000-8000-00805f9b34fb";
constexpr const char* kBleCccdUuid = "00002902-0000-1000-8000-00805f9b34fb";
constexpr int kDefaultBleMtu = 23;
constexpr int kPreferredBleMtu = 517;
constexpr auto kDefaultGattOpTimeout = std::chrono::milliseconds(15000);

inline bool IsAsciiHex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

inline int HexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

inline std::string ToLowerAscii(std::string value) {
  for (char& c : value) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return value;
}

inline std::string TrimAscii(const std::string& input) {
  size_t begin = 0;
  while (begin < input.size() && std::isspace(static_cast<unsigned char>(input[begin]))) {
    ++begin;
  }
  size_t end = input.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1]))) {
    --end;
  }
  return input.substr(begin, end - begin);
}

/**
 * Normalizes a BLE UUID into canonical lowercase 128-bit RFC 4122 form:
 * `xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx`.
 *
 * Accepts:
 * - 16-bit short UUIDs: `"180D"`, `"0x180d"` -> `"0000180d-0000-1000-8000-00805f9b34fb"`
 * - 32-bit short UUIDs: `"0000180D"`, `"0x0000180d"` -> `"0000180d-0000-1000-8000-00805f9b34fb"`
 * - 128-bit UUIDs with dashes (optional `{...}` braces) or 32-char dashless hex
 *
 * Returns an empty string if the input is not a valid BLE UUID.
 */
inline std::string NormalizeBleUuid(const std::string& raw) {
  std::string s = TrimAscii(raw);
  if (s.size() >= 2 && s.front() == '{' && s.back() == '}') {
    s = s.substr(1, s.size() - 2);
  }
  if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    s = s.substr(2);
  }

  auto all_hex = [](const std::string& str) {
    for (char c : str) {
      if (!IsAsciiHex(c)) return false;
    }
    return true;
  };

  if (s.size() == 4 && all_hex(s)) {
    return "0000" + ToLowerAscii(s) + kBleBaseUuidSuffix;
  }
  if (s.size() == 8 && all_hex(s)) {
    return ToLowerAscii(s) + kBleBaseUuidSuffix;
  }
  if (s.size() == 32 && all_hex(s)) {
    std::string lower = ToLowerAscii(s);
    return lower.substr(0, 8) + "-" + lower.substr(8, 4) + "-" + lower.substr(12, 4) + "-" +
           lower.substr(16, 4) + "-" + lower.substr(20, 12);
  }
  if (s.size() == 36) {
    for (size_t i = 0; i < 36; ++i) {
      const bool expect_dash = (i == 8 || i == 13 || i == 18 || i == 23);
      if (expect_dash) {
        if (s[i] != '-') return {};
      } else {
        if (!IsAsciiHex(s[i])) return {};
      }
    }
    return ToLowerAscii(s);
  }
  return {};
}

inline bool IsValidBleUuid(const std::string& raw) {
  return !NormalizeBleUuid(raw).empty();
}

/**
 * Normalizes a list of BLE UUID strings, discarding invalid entries and
 * deduplicating while preserving first-seen order.
 */
inline std::vector<std::string> NormalizeBleUuidList(const std::vector<std::string>& raw_uuids) {
  std::vector<std::string> out;
  std::unordered_set<std::string> seen;
  out.reserve(raw_uuids.size());
  for (const auto& raw : raw_uuids) {
    std::string norm = NormalizeBleUuid(raw);
    if (!norm.empty() && seen.insert(norm).second) {
      out.push_back(std::move(norm));
    }
  }
  return out;
}

/**
 * Returns true if `filter_uuids` is empty OR if at least one UUID in
 * `advertised_uuids` matches an entry in `filter_uuids` (after normalization).
 */
inline bool MatchesBleServiceFilter(const std::vector<std::string>& filter_uuids,
                                    const std::vector<std::string>& advertised_uuids) {
  if (filter_uuids.empty()) {
    return true;
  }
  std::unordered_set<std::string> wanted;
  for (const auto& f : filter_uuids) {
    std::string norm = NormalizeBleUuid(f);
    if (!norm.empty()) {
      wanted.insert(std::move(norm));
    }
  }
  if (wanted.empty()) {
    return false;
  }
  for (const auto& adv : advertised_uuids) {
    std::string norm = NormalizeBleUuid(adv);
    if (!norm.empty() && wanted.count(norm) > 0) {
      return true;
    }
  }
  return false;
}

inline std::string FormatWindowsGuidToBleUuid(uint32_t data1,
                                              uint16_t data2,
                                              uint16_t data3,
                                              const uint8_t data4[8]) {
  char buf[40];
  std::snprintf(buf, sizeof(buf),
                "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                data1, data2, data3,
                static_cast<unsigned>(data4[0]), static_cast<unsigned>(data4[1]),
                static_cast<unsigned>(data4[2]), static_cast<unsigned>(data4[3]),
                static_cast<unsigned>(data4[4]), static_cast<unsigned>(data4[5]),
                static_cast<unsigned>(data4[6]), static_cast<unsigned>(data4[7]));
  return std::string(buf);
}

inline bool ParseBleUuidToGuidParts(const std::string& raw,
                                    uint32_t& data1,
                                    uint16_t& data2,
                                    uint16_t& data3,
                                    uint8_t data4[8]) {
  std::string norm = NormalizeBleUuid(raw);
  if (norm.size() != 36) {
    return false;
  }
  auto parse_hex = [&](size_t offset, size_t count) -> uint32_t {
    uint32_t val = 0;
    for (size_t i = 0; i < count; ++i) {
      val = (val << 4) | static_cast<uint32_t>(HexValue(norm[offset + i]));
    }
    return val;
  };
  data1 = parse_hex(0, 8);
  data2 = static_cast<uint16_t>(parse_hex(9, 4));
  data3 = static_cast<uint16_t>(parse_hex(14, 4));
  data4[0] = static_cast<uint8_t>(parse_hex(19, 2));
  data4[1] = static_cast<uint8_t>(parse_hex(21, 2));
  for (size_t i = 0; i < 6; ++i) {
    data4[2 + i] = static_cast<uint8_t>(parse_hex(24 + i * 2, 2));
  }
  return true;
}

inline std::string FormatBluetoothAddress(uint64_t addr) {
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
                static_cast<unsigned>((addr >> 40) & 0xFFu),
                static_cast<unsigned>((addr >> 32) & 0xFFu),
                static_cast<unsigned>((addr >> 24) & 0xFFu),
                static_cast<unsigned>((addr >> 16) & 0xFFu),
                static_cast<unsigned>((addr >> 8) & 0xFFu),
                static_cast<unsigned>(addr & 0xFFu));
  return std::string(buf);
}

inline bool ParseBluetoothAddress(const std::string& text, uint64_t& out) {
  std::string hex;
  hex.reserve(12);
  for (char c : text) {
    if (c == ':' || c == '-' || std::isspace(static_cast<unsigned char>(c))) {
      continue;
    }
    if (!IsAsciiHex(c)) {
      return false;
    }
    hex.push_back(c);
  }
  if (hex.size() != 12) {
    return false;
  }
  uint64_t val = 0;
  for (char c : hex) {
    val = (val << 4) | static_cast<uint64_t>(HexValue(c));
  }
  out = val;
  return true;
}

// ---------------------------------------------------------------------------
// Standard RFC 4648 Base64 codec
// ---------------------------------------------------------------------------

inline std::string Base64Encode(const uint8_t* data, size_t len) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (!data || len == 0) {
    return {};
  }
  std::string out;
  out.reserve(((len + 2) / 3) * 4);
  size_t i = 0;
  while (i + 2 < len) {
    const uint32_t triple = (static_cast<uint32_t>(data[i]) << 16) |
                            (static_cast<uint32_t>(data[i + 1]) << 8) |
                            static_cast<uint32_t>(data[i + 2]);
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 6) & 0x3Fu]);
    out.push_back(kAlphabet[triple & 0x3Fu]);
    i += 3;
  }
  if (i < len) {
    const uint32_t b0 = data[i];
    const uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0u;
    const uint32_t triple = (b0 << 16) | (b1 << 8);
    out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
    out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
    out.push_back((i + 1 < len) ? kAlphabet[(triple >> 6) & 0x3Fu] : '=');
    out.push_back('=');
  }
  return out;
}

inline std::string Base64Encode(const std::vector<uint8_t>& bytes) {
  return Base64Encode(bytes.data(), bytes.size());
}

inline bool Base64Decode(const std::string& input, std::vector<uint8_t>& out) {
  out.clear();
  std::string cleaned;
  cleaned.reserve(input.size());
  for (char c : input) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      continue;
    }
    cleaned.push_back(c);
  }
  if (cleaned.empty()) {
    return true;
  }
  if (cleaned.size() % 4 != 0) {
    return false;
  }

  auto decode_char = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };

  out.reserve((cleaned.size() / 4) * 3);
  for (size_t i = 0; i < cleaned.size(); i += 4) {
    const char c0 = cleaned[i];
    const char c1 = cleaned[i + 1];
    const char c2 = cleaned[i + 2];
    const char c3 = cleaned[i + 3];

    const int v0 = decode_char(c0);
    const int v1 = decode_char(c1);
    if (v0 < 0 || v1 < 0) {
      out.clear();
      return false;
    }

    const bool is_last_quad = (i + 4 == cleaned.size());
    if (c2 == '=') {
      if (!is_last_quad || c3 != '=') {
        out.clear();
        return false;
      }
      if ((v1 & 0x0F) != 0) {
        // Non-canonical trailing bits are still rejected only if malformed padding,
        // accept valid RFC 4648 byte extraction.
      }
      out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
      break;
    }

    const int v2 = decode_char(c2);
    if (v2 < 0) {
      out.clear();
      return false;
    }

    if (c3 == '=') {
      if (!is_last_quad) {
        out.clear();
        return false;
      }
      out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
      out.push_back(static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2)));
      break;
    }

    const int v3 = decode_char(c3);
    if (v3 < 0) {
      out.clear();
      return false;
    }

    out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
    out.push_back(static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2)));
    out.push_back(static_cast<uint8_t>(((v2 & 0x03) << 6) | v3));
  }
  return true;
}

// ---------------------------------------------------------------------------
// Main-thread delivery & one-shot callback guard
// ---------------------------------------------------------------------------

inline void DeliverOnMainThread(std::function<void()> fn) {
  if (!fn) {
    return;
  }
  if (!RunOnMainThread(fn)) {
    fn();
  }
}

template <typename... Args>
class OnceCallback {
 public:
  explicit OnceCallback(std::function<void(Args...)> cb)
      : state_(std::make_shared<State>(std::move(cb))) {}

  template <typename... CallArgs>
  void InvokeOnMainThread(CallArgs&&... args) const {
    if (!state_ || state_->invoked.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (!cb) {
      return;
    }
    auto tuple = std::make_shared<std::tuple<std::decay_t<Args>...>>(
        std::forward<CallArgs>(args)...);
    DeliverOnMainThread([cb = std::move(cb), tuple = std::move(tuple)]() mutable {
      std::apply(cb, *tuple);
    });
  }

  template <typename... CallArgs>
  void InvokeInline(CallArgs&&... args) const {
    if (!state_ || state_->invoked.exchange(true, std::memory_order_acq_rel)) {
      return;
    }
    auto cb = std::move(state_->callback);
    if (cb) {
      cb(std::forward<CallArgs>(args)...);
    }
  }

  bool IsInvoked() const {
    return !state_ || state_->invoked.load(std::memory_order_acquire);
  }

 private:
  struct State {
    explicit State(std::function<void(Args...)> cb) : callback(std::move(cb)) {}
    std::atomic<bool> invoked{false};
    std::function<void(Args...)> callback;
  };
  std::shared_ptr<State> state_;
};

// ---------------------------------------------------------------------------
// Per-device FIFO GATT operation queue (mandatory for Android BluetoothGatt
// and reused across platforms for deterministic serialized GATT I/O)
// ---------------------------------------------------------------------------

class BleGattOperationQueue;

class BleGattTimeoutWatchdog {
 public:
  using Clock = std::chrono::steady_clock;

  static BleGattTimeoutWatchdog& Instance() {
    static BleGattTimeoutWatchdog watchdog;
    return watchdog;
  }

  void Schedule(Clock::time_point deadline,
                std::weak_ptr<BleGattOperationQueue> queue,
                uint64_t op_id);

  ~BleGattTimeoutWatchdog() {
#if !defined(__wasi__)
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopped_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
      worker_.join();
    }
#endif
  }

 private:
#if !defined(__wasi__)
  struct Entry {
    Clock::time_point deadline;
    std::weak_ptr<BleGattOperationQueue> queue;
    uint64_t op_id = 0;

    bool operator>(const Entry& other) const { return deadline > other.deadline; }
  };

  void EnsureStartedLocked() {
    if (!started_ && !stopped_) {
      started_ = true;
      worker_ = std::thread([this]() { Run(); });
    }
  }

  void Run();

  std::mutex mutex_;
  std::condition_variable cv_;
  std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> heap_;
  std::thread worker_;
  bool started_ = false;
  bool stopped_ = false;
#endif
  BleGattTimeoutWatchdog() = default;
};

/**
 * Strictly serialized per-device FIFO queue for asynchronous GATT operations.
 *
 * Guarantees:
 * 1. At most one operation is in-flight at any moment.
 * 2. Operations execute in strict FIFO enqueue order.
 * 3. Neither `start`, `fail`, nor completion callbacks are ever invoked while
 *    holding the internal mutex, making re-entrant Enqueue / Complete /
 *    FailAllAndReset safe from deadlocks.
 * 4. Every operation is completed at most once (by matching op ID, by tag,
 *    by timeout expiration, or by disconnect/shutdown flush).
 */
class BleGattOperationQueue : public std::enable_shared_from_this<BleGattOperationQueue> {
 public:
  using Clock = std::chrono::steady_clock;

  struct Operation {
    std::string tag;
    std::string match_key;
    std::function<bool(uint64_t op_id)> start;
    std::function<void()> fail;
    std::chrono::milliseconds timeout = kDefaultGattOpTimeout;
  };

  static std::shared_ptr<BleGattOperationQueue> Create(bool enable_watchdog = true) {
    return std::shared_ptr<BleGattOperationQueue>(new BleGattOperationQueue(enable_watchdog));
  }

  ~BleGattOperationQueue() = default;

  BleGattOperationQueue(const BleGattOperationQueue&) = delete;
  BleGattOperationQueue& operator=(const BleGattOperationQueue&) = delete;

  /**
   * Enqueues an operation at the back of the FIFO queue.
   * Starts immediately if idle; otherwise waits until preceding operations settle.
   * If the queue is already shut down, invokes `op.fail()` immediately outside locks
   * and returns 0.
   */
  uint64_t Enqueue(Operation op, Clock::time_point now = Clock::now()) {
    uint64_t assigned_id = 0;
    std::function<void()> immediate_fail;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (shutdown_) {
        immediate_fail = std::move(op.fail);
      } else {
        assigned_id = next_id_++;
        InternalOp internal;
        internal.id = assigned_id;
        internal.tag = std::move(op.tag);
        internal.match_key = std::move(op.match_key);
        internal.start = std::move(op.start);
        internal.fail = std::move(op.fail);
        internal.timeout = op.timeout;
        pending_.push_back(std::move(internal));
      }
    }
    if (immediate_fail) {
      immediate_fail();
      return 0;
    }
    Pump(now);
    return assigned_id;
  }

  /**
   * Completes the in-flight operation if its ID equals `op_id`.
   * Runs `on_complete` (if provided) outside the lock, then pumps the next operation.
   * Returns true if `op_id` matched the active in-flight operation.
   */
  bool Complete(uint64_t op_id,
                std::function<void()> on_complete = nullptr,
                Clock::time_point now = Clock::now()) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!in_flight_.has_value() || in_flight_->id != op_id || in_flight_->completing) {
        return false;
      }
      in_flight_->completing = true;
    }
    if (on_complete) {
      on_complete();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (in_flight_.has_value() && in_flight_->id == op_id) {
        in_flight_.reset();
      }
    }
    Pump(now);
    return true;
  }

  /**
   * Completes the currently in-flight operation if its `tag` (and optional non-empty
   * `match_key`) match. Returns true if matched and completed.
   */
  bool CompleteCurrentMatching(const std::string& expected_tag,
                               const std::string& expected_key = {},
                               std::function<void()> on_complete = nullptr,
                               Clock::time_point now = Clock::now()) {
    uint64_t matched_id = 0;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!in_flight_.has_value() || in_flight_->completing ||
          in_flight_->tag != expected_tag) {
        return false;
      }
      if (!expected_key.empty() && !in_flight_->match_key.empty() &&
          in_flight_->match_key != expected_key) {
        return false;
      }
      in_flight_->completing = true;
      matched_id = in_flight_->id;
    }
    if (on_complete) {
      on_complete();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (in_flight_.has_value() && in_flight_->id == matched_id) {
        in_flight_.reset();
      }
    }
    Pump(now);
    return true;
  }

  /**
   * Fails the in-flight operation if its ID equals `op_id` (e.g. on timeout)
   * and advances to the next queued operation.
   */
  bool FailById(uint64_t op_id, Clock::time_point now = Clock::now()) {
    std::function<void()> fail_fn;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!in_flight_.has_value() || in_flight_->id != op_id || in_flight_->completing) {
        return false;
      }
      in_flight_->completing = true;
      fail_fn = std::move(in_flight_->fail);
    }
    if (fail_fn) {
      fail_fn();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (in_flight_.has_value() && in_flight_->id == op_id) {
        in_flight_.reset();
      }
    }
    Pump(now);
    return true;
  }

  /**
   * Checks whether the current in-flight operation has expired at `now`.
   * If expired, invokes its `fail()` callback outside the lock and advances the queue.
   * Returns true if an operation timed out.
   */
  bool FailExpired(Clock::time_point now = Clock::now()) {
    uint64_t expired_id = 0;
    std::function<void()> fail_fn;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!in_flight_.has_value() || in_flight_->completing || !in_flight_->has_deadline ||
          now < in_flight_->deadline) {
        return false;
      }
      in_flight_->completing = true;
      expired_id = in_flight_->id;
      fail_fn = std::move(in_flight_->fail);
    }
    if (fail_fn) {
      fail_fn();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (in_flight_.has_value() && in_flight_->id == expired_id) {
        in_flight_.reset();
      }
    }
    Pump(now);
    return true;
  }

  /**
   * Fails and clears the currently in-flight operation and every queued operation
   * in strict FIFO order (e.g. when a peripheral disconnects). The queue remains
   * usable for future connections.
   */
  void FailAllAndReset() {
    std::vector<std::function<void()>> failures;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (in_flight_.has_value()) {
        if (!in_flight_->completing && in_flight_->fail) {
          failures.push_back(std::move(in_flight_->fail));
        }
        in_flight_.reset();
      }
      while (!pending_.empty()) {
        if (pending_.front().fail) {
          failures.push_back(std::move(pending_.front().fail));
        }
        pending_.pop_front();
      }
    }
    for (auto& fn : failures) {
      fn();
    }
  }

  /**
   * Permanently shuts down the queue (used during peripheral destruction).
   * Flushes all in-flight and pending operations with failure and rejects any
   * subsequent Enqueue() calls.
   */
  void Shutdown() {
    std::vector<std::function<void()>> failures;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      shutdown_ = true;
      if (in_flight_.has_value()) {
        if (!in_flight_->completing && in_flight_->fail) {
          failures.push_back(std::move(in_flight_->fail));
        }
        in_flight_.reset();
      }
      while (!pending_.empty()) {
        if (pending_.front().fail) {
          failures.push_back(std::move(pending_.front().fail));
        }
        pending_.pop_front();
      }
    }
    for (auto& fn : failures) {
      fn();
    }
  }

  bool HasInFlight() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return in_flight_.has_value();
  }

  size_t PendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.size();
  }

  std::string CurrentTag() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return in_flight_.has_value() ? in_flight_->tag : std::string();
  }

  uint64_t CurrentId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return in_flight_.has_value() ? in_flight_->id : 0u;
  }

 private:
  struct InternalOp {
    uint64_t id = 0;
    std::string tag;
    std::string match_key;
    std::function<bool(uint64_t)> start;
    std::function<void()> fail;
    std::chrono::milliseconds timeout = kDefaultGattOpTimeout;
    bool has_deadline = false;
    Clock::time_point deadline{};
    bool completing = false;
  };

  explicit BleGattOperationQueue(bool enable_watchdog) : enable_watchdog_(enable_watchdog) {}

  void Pump(Clock::time_point now) {
    // Iterative pump prevents recursion depth issues if multiple ops fail synchronously.
    for (;;) {
      uint64_t op_id = 0;
      std::function<bool(uint64_t)> start_fn;
      bool schedule_watchdog = false;
      Clock::time_point deadline{};

      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (pumping_ || shutdown_ || in_flight_.has_value() || pending_.empty()) {
          return;
        }
        pumping_ = true;
        InternalOp next = std::move(pending_.front());
        pending_.pop_front();
        op_id = next.id;
        start_fn = std::move(next.start);
        if (next.timeout.count() > 0) {
          next.has_deadline = true;
          next.deadline = now + next.timeout;
          deadline = next.deadline;
          schedule_watchdog = enable_watchdog_;
        }
        in_flight_ = std::move(next);
      }

      if (schedule_watchdog) {
        BleGattTimeoutWatchdog::Instance().Schedule(deadline, weak_from_this(), op_id);
      }

      bool started = false;
      if (start_fn) {
        started = start_fn(op_id);
      }

      std::function<void()> fail_fn;
      bool should_continue = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        pumping_ = false;
        if (!started && in_flight_.has_value() && in_flight_->id == op_id) {
          fail_fn = std::move(in_flight_->fail);
          in_flight_.reset();
        }
        should_continue = !shutdown_ && !in_flight_.has_value() && !pending_.empty();
      }

      if (fail_fn) {
        fail_fn();
        // Re-check in case fail_fn enqueued or flushed items.
        std::lock_guard<std::mutex> lock(mutex_);
        should_continue = !shutdown_ && !in_flight_.has_value() && !pending_.empty();
      }

      if (!should_continue) {
        return;
      }
      now = Clock::now();
    }
  }

  mutable std::mutex mutex_;
  bool enable_watchdog_ = true;
  bool shutdown_ = false;
  bool pumping_ = false;
  uint64_t next_id_ = 1;
  std::optional<InternalOp> in_flight_;
  std::deque<InternalOp> pending_;
};

inline void BleGattTimeoutWatchdog::Schedule(Clock::time_point deadline,
                                             std::weak_ptr<BleGattOperationQueue> queue,
                                             uint64_t op_id) {
#if !defined(__wasi__)
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) {
      return;
    }
    EnsureStartedLocked();
    heap_.push(Entry{deadline, std::move(queue), op_id});
  }
  cv_.notify_one();
#else
  (void)deadline;
  (void)queue;
  (void)op_id;
#endif
}

#if !defined(__wasi__)
inline void BleGattTimeoutWatchdog::Run() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (!stopped_) {
    if (heap_.empty()) {
      cv_.wait(lock, [this]() { return stopped_ || !heap_.empty(); });
      continue;
    }
    const auto now = Clock::now();
    if (heap_.top().deadline > now) {
      const auto next_deadline = heap_.top().deadline;
      cv_.wait_until(lock, next_deadline);
      continue;
    }
    Entry expired = heap_.top();
    heap_.pop();
    lock.unlock();
    if (auto queue = expired.queue.lock()) {
      queue->FailById(expired.op_id);
    }
    lock.lock();
  }
}
#endif

}  // namespace nativeapi::ble_detail
