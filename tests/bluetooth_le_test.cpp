#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../src/bluetooth_le.h"
#include "../src/bluetooth_le_helpers.h"
#include "../src/capi/bluetooth_le_c.h"
#include "../src/foundation/id_allocator.h"

#undef assert
#define assert(expr)                                                               \
  do {                                                                             \
    if (!(expr)) {                                                                 \
      std::cerr << "FAIL (" << __FILE__ << ":" << __LINE__ << "): " #expr << "\n"; \
      std::abort();                                                                \
    }                                                                              \
  } while (0)

namespace {

using namespace nativeapi;
using namespace nativeapi::ble_detail;

void TestIdTypeTag() {
  static_assert(IdTypeTag<BlePeripheral>::value == 58, "BlePeripheral IdTypeTag must be 58");
  const auto id = IdAllocator::Allocate<BlePeripheral>();
  assert(IdAllocator::IsValid(id));
  assert(IdAllocator::GetType(id) == 58u);
}

void TestUuidNormalization() {
  // 16-bit short forms
  assert(NormalizeBleUuid("180D") == "0000180d-0000-1000-8000-00805f9b34fb");
  assert(NormalizeBleUuid("0x180d") == "0000180d-0000-1000-8000-00805f9b34fb");
  assert(NormalizeBleUuid("  0X2902  ") == kBleCccdUuid);

  // 32-bit short forms
  assert(NormalizeBleUuid("0000180D") == "0000180d-0000-1000-8000-00805f9b34fb");
  assert(NormalizeBleUuid("0x00002A37") == "00002a37-0000-1000-8000-00805f9b34fb");

  // 128-bit forms (uppercase, braces, dashless)
  assert(NormalizeBleUuid("6E400001-B5A3-F393-E0A9-E50E24DCCA9E") ==
         "6e400001-b5a3-f393-e0a9-e50e24dcca9e");
  assert(NormalizeBleUuid("{6E400001-B5A3-F393-E0A9-E50E24DCCA9E}") ==
         "6e400001-b5a3-f393-e0a9-e50e24dcca9e");
  assert(NormalizeBleUuid("6E400001B5A3F393E0A9E50E24DCCA9E") ==
         "6e400001-b5a3-f393-e0a9-e50e24dcca9e");

  // Invalid inputs
  assert(NormalizeBleUuid("").empty());
  assert(NormalizeBleUuid("123").empty());
  assert(NormalizeBleUuid("ZZZZ").empty());
  assert(NormalizeBleUuid("6e400001_b5a3_f393_e0a9_e50e24dcca9e").empty());
  assert(!IsValidBleUuid("not-a-uuid"));
  assert(IsValidBleUuid("180f"));

  // List normalization & deduplication
  const auto list = NormalizeBleUuidList({"180D", "0000180d-0000-1000-8000-00805f9b34fb", "bad", "180F"});
  assert(list.size() == 2);
  assert(list[0] == "0000180d-0000-1000-8000-00805f9b34fb");
  assert(list[1] == "0000180f-0000-1000-8000-00805f9b34fb");

  // Filter matching
  assert(MatchesBleServiceFilter({}, {}));
  assert(MatchesBleServiceFilter({"180D"}, {"0000180d-0000-1000-8000-00805f9b34fb"}));
  assert(!MatchesBleServiceFilter({"180D"}, {"180F"}));
  assert(!MatchesBleServiceFilter({"invalid"}, {"180D"}));

  // GUID round-trip
  uint32_t d1 = 0;
  uint16_t d2 = 0;
  uint16_t d3 = 0;
  uint8_t d4[8] = {};
  assert(ParseBleUuidToGuidParts("6E400001-B5A3-F393-E0A9-E50E24DCCA9E", d1, d2, d3, d4));
  assert(d1 == 0x6E400001u);
  assert(d2 == 0xB5A3u);
  assert(d3 == 0xF393u);
  assert(FormatWindowsGuidToBleUuid(d1, d2, d3, d4) == "6e400001-b5a3-f393-e0a9-e50e24dcca9e");

  // Bluetooth address round-trip
  uint64_t addr = 0;
  assert(ParseBluetoothAddress("aa:bb:cc:dd:ee:ff", addr));
  assert(FormatBluetoothAddress(addr) == "AA:BB:CC:DD:EE:FF");
  assert(ParseBluetoothAddress("11-22-33-44-55-66", addr));
  assert(FormatBluetoothAddress(addr) == "11:22:33:44:55:66");
  assert(!ParseBluetoothAddress("AA:BB:CC", addr));
  assert(!ParseBluetoothAddress("GG:BB:CC:DD:EE:FF", addr));
}

void TestBase64Codec() {
  // Empty
  assert(Base64Encode(nullptr, 0).empty());
  std::vector<uint8_t> decoded;
  assert(Base64Decode("", decoded) && decoded.empty());

  // RFC 4648 test vectors
  auto enc_str = [](const std::string& s) {
    return Base64Encode(reinterpret_cast<const uint8_t*>(s.data()), s.size());
  };
  assert(enc_str("f") == "Zg==");
  assert(enc_str("fo") == "Zm8=");
  assert(enc_str("foo") == "Zm9v");
  assert(enc_str("foob") == "Zm9vYg==");
  assert(enc_str("fooba") == "Zm9vYmE=");
  assert(enc_str("foobar") == "Zm9vYmFy");

  // Full 256-byte binary round-trip
  std::vector<uint8_t> all_bytes(256);
  for (size_t i = 0; i < 256; ++i) {
    all_bytes[i] = static_cast<uint8_t>(i);
  }
  const std::string b64 = Base64Encode(all_bytes);
  assert(!b64.empty());
  assert(Base64Decode(b64, decoded));
  assert(decoded == all_bytes);

  // Whitespace tolerance
  assert(Base64Decode(" Zm9v \r\n YmFy ", decoded));
  assert(std::string(decoded.begin(), decoded.end()) == "foobar");

  // Invalid inputs rejected
  assert(!Base64Decode("abc", decoded));
  assert(!Base64Decode("Zm9!", decoded));
  assert(!Base64Decode("=AAA", decoded));
  assert(!Base64Decode("AA=A", decoded));
  assert(!Base64Decode("Zg==Zg==", decoded));
}

void TestGattQueueFifoSerialization() {
  // Mirrors issue #176 DoD: 1 notify + 10 writes + 1 read queued concurrently.
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  std::vector<std::string> started_order;
  std::vector<std::string> completed_order;
  std::vector<uint64_t> started_ids;
  int active_count = 0;
  int max_active = 0;

  auto enqueue_named = [&](const std::string& tag, const std::string& key,
                           const std::string& label) {
    BleGattOperationQueue::Operation op;
    op.tag = tag;
    op.match_key = key;
    op.start = [&, label](uint64_t op_id) -> bool {
      ++active_count;
      if (active_count > max_active) max_active = active_count;
      started_order.push_back(label);
      started_ids.push_back(op_id);
      return true;
    };
    op.fail = [&]() { assert(false && "Unexpected failure in FIFO test"); };
    queue->Enqueue(std::move(op));
  };

  enqueue_named("notify", "svc|ch", "notify");
  for (int i = 0; i < 10; ++i) {
    enqueue_named("write", "svc|ch", "write_" + std::to_string(i));
  }
  enqueue_named("read", "svc|ch", "read");

  // Only the very first op must have started so far; 11 remain queued.
  assert(started_order.size() == 1);
  assert(started_order[0] == "notify");
  assert(queue->HasInFlight());
  assert(queue->PendingCount() == 11);
  assert(max_active == 1);

  // Stray callback for wrong tag/key must NOT complete the in-flight notify op.
  assert(!queue->CompleteCurrentMatching("mtu"));
  assert(!queue->CompleteCurrentMatching("notify", "other|ch"));
  assert(queue->CurrentTag() == "notify");

  // Complete notify -> write_0 starts immediately.
  assert(queue->CompleteCurrentMatching("notify", "svc|ch", [&]() {
    --active_count;
    completed_order.push_back("notify");
  }));
  assert(started_order.size() == 2 && started_order[1] == "write_0");

  // Complete all 10 writes in order.
  for (int i = 0; i < 10; ++i) {
    const std::string label = "write_" + std::to_string(i);
    assert(queue->CompleteCurrentMatching("write", "svc|ch", [&]() {
      --active_count;
      completed_order.push_back(label);
    }));
  }
  assert(started_order.size() == 12 && started_order.back() == "read");

  // Complete final read.
  assert(queue->CompleteCurrentMatching("read", "svc|ch", [&]() {
    --active_count;
    completed_order.push_back("read");
  }));

  assert(!queue->HasInFlight());
  assert(queue->PendingCount() == 0);
  assert(max_active == 1);
  assert(completed_order == started_order);
  assert(completed_order.size() == 12);
}

void TestGattQueueSyncFailAndSyncComplete() {
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  std::vector<std::string> log;

  // Op 1 fails synchronously in start() -> fail() runs and Op 2 starts immediately.
  queue->Enqueue({"op1", "", [&](uint64_t) {
                    log.push_back("start1");
                    return false;
                  },
                  [&]() { log.push_back("fail1"); }});

  // Op 2 completes synchronously inside start() -> Op 3 starts immediately.
  queue->Enqueue({"op2", "", [&](uint64_t id) {
                    log.push_back("start2");
                    queue->Complete(id, [&]() { log.push_back("done2"); });
                    return true;
                  },
                  [&]() { log.push_back("fail2"); }});

  // Op 3 stays in-flight until completed externally.
  uint64_t op3_id = 0;
  queue->Enqueue({"op3", "", [&](uint64_t id) {
                    op3_id = id;
                    log.push_back("start3");
                    return true;
                  },
                  [&]() { log.push_back("fail3"); }});

  assert(op3_id != 0);
  assert(queue->HasInFlight());
  assert(queue->Complete(op3_id, [&]() { log.push_back("done3"); }));
  assert(!queue->HasInFlight());

  const std::vector<std::string> expected = {"start1", "fail1", "start2", "done2", "start3", "done3"};
  assert(log == expected);
}

void TestGattQueueDisconnectFlushAndReuse() {
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  std::vector<int> failed_order;

  for (int i = 0; i < 6; ++i) {
    queue->Enqueue({"write", "", [](uint64_t) { return true; },
                    [&, i]() { failed_order.push_back(i); }});
  }
  assert(queue->HasInFlight());
  assert(queue->PendingCount() == 5);

  // Disconnect flushes in-flight (0) + queued (1..5) in FIFO order.
  queue->FailAllAndReset();
  assert(!queue->HasInFlight());
  assert(queue->PendingCount() == 0);
  assert(failed_order == (std::vector<int>{0, 1, 2, 3, 4, 5}));

  // Queue remains usable after reconnect.
  bool ran_after_reconnect = false;
  const uint64_t id = queue->Enqueue({"read", "", [&](uint64_t) {
                                        ran_after_reconnect = true;
                                        return true;
                                      },
                                      []() { assert(false); }});
  assert(ran_after_reconnect);
  assert(queue->Complete(id));
  assert(!queue->HasInFlight());
}

void TestGattQueueDeterministicTimeoutAndWatchdog() {
  // 1. Deterministic clock-driven timeout.
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  const auto t0 = BleGattOperationQueue::Clock::now();
  bool first_failed = false;
  bool second_started = false;
  uint64_t second_id = 0;

  queue->Enqueue({"op1", "", [](uint64_t) { return true; },
                  [&]() { first_failed = true; }, std::chrono::milliseconds(100)},
                 t0);
  queue->Enqueue({"op2", "", [&](uint64_t id) {
                    second_started = true;
                    second_id = id;
                    return true;
                  },
                  []() { assert(false); }, std::chrono::milliseconds(100)},
                 t0);

  assert(!queue->FailExpired(t0 + std::chrono::milliseconds(50)));
  assert(!first_failed && !second_started);

  assert(queue->FailExpired(t0 + std::chrono::milliseconds(100)));
  assert(first_failed && second_started);
  assert(queue->Complete(second_id));

  // 2. Real-time watchdog timeout.
  auto live_queue = BleGattOperationQueue::Create(/*enable_watchdog=*/true);
  std::mutex m;
  std::condition_variable cv;
  bool timed_out = false;
  bool next_ran = false;

  live_queue->Enqueue({"hung", "", [](uint64_t) { return true; },
                       [&]() {
                         std::lock_guard<std::mutex> lock(m);
                         timed_out = true;
                         cv.notify_all();
                       },
                       std::chrono::milliseconds(50)});
  live_queue->Enqueue({"after_timeout", "", [&](uint64_t id) {
                         live_queue->Complete(id, [&]() {
                           std::lock_guard<std::mutex> lock(m);
                           next_ran = true;
                           cv.notify_all();
                         });
                         return true;
                       },
                       []() {}, std::chrono::milliseconds(5000)});

  {
    std::unique_lock<std::mutex> lock(m);
    const bool ok =
        cv.wait_for(lock, std::chrono::seconds(5), [&]() { return timed_out && next_ran; });
    assert(ok);
  }
}

void TestGattQueueReentrancyAndShutdown() {
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  bool reentrant_done = false;

  uint64_t op1 = queue->Enqueue({"op1", "", [](uint64_t) { return true; }, []() {}});
  assert(queue->Complete(op1, [&]() {
    // Re-enter Enqueue() from inside completion callback.
    uint64_t op2 = queue->Enqueue({"op2", "", [&](uint64_t id) {
                                     queue->Complete(id, [&]() { reentrant_done = true; });
                                     return true;
                                   },
                                   []() {}});
    assert(op2 != 0);
  }));
  assert(reentrant_done);

  // Shutdown rejects future enqueues immediately.
  bool flushed = false;
  queue->Enqueue({"pending", "", [](uint64_t) { return true; }, [&]() { flushed = true; }});
  queue->Shutdown();
  assert(flushed);

  bool rejected = false;
  const uint64_t zero =
      queue->Enqueue({"after_shutdown", "", [](uint64_t) { return true; },
                      [&]() { rejected = true; }});
  assert(zero == 0);
  assert(rejected);
}

void TestGattQueueMultithreadedStress() {
  auto queue = BleGattOperationQueue::Create(/*enable_watchdog=*/false);
  std::atomic<int> in_flight{0};
  std::atomic<int> max_in_flight{0};
  std::atomic<int> completed{0};
  std::mutex pending_m;
  std::vector<uint64_t> to_complete;

  constexpr int kThreads = 4;
  constexpr int kOpsPerThread = 25;
  std::vector<std::thread> producers;
  for (int t = 0; t < kThreads; ++t) {
    producers.emplace_back([&]() {
      for (int i = 0; i < kOpsPerThread; ++i) {
        queue->Enqueue({"stress", "",
                        [&](uint64_t id) {
                          const int cur = in_flight.fetch_add(1) + 1;
                          int prev = max_in_flight.load();
                          while (cur > prev && !max_in_flight.compare_exchange_weak(prev, cur)) {
                          }
                          std::lock_guard<std::mutex> lock(pending_m);
                          to_complete.push_back(id);
                          return true;
                        },
                        []() { assert(false); }});
      }
    });
  }

  // Worker completes each started op asynchronously until all 100 finish.
  while (completed.load() < kThreads * kOpsPerThread) {
    uint64_t next_id = 0;
    {
      std::lock_guard<std::mutex> lock(pending_m);
      if (!to_complete.empty()) {
        next_id = to_complete.back();
        to_complete.pop_back();
      }
    }
    if (next_id != 0) {
      assert(queue->Complete(next_id, [&]() {
        in_flight.fetch_sub(1);
        completed.fetch_add(1);
      }));
    } else {
      std::this_thread::yield();
    }
  }

  for (auto& th : producers) {
    th.join();
  }
  assert(max_in_flight.load() == 1);
  assert(completed.load() == kThreads * kOpsPerThread);
  assert(!queue->HasInFlight());
}

void TestOnceCallback() {
  int count = 0;
  OnceCallback<bool, int> once([&](bool ok, int val) {
    assert(ok && val == 42);
    ++count;
  });
  once.InvokeInline(true, 42);
  once.InvokeInline(false, 99);
  assert(count == 1);
  assert(once.IsInvoked());
}

void TestCApiSurfaceAndEvents() {
  assert(native_ble_central_manager_is_supported() == BleCentralManager::IsSupported());
  assert(!native_ble_central_manager_is_scanning());
  assert(native_ble_central_manager_get_peripheral("not-a-valid-ble-id") ==
         NATIVE_INVALID_BLE_PERIPHERAL);

  native_ble_peripheral_list_t connected = native_ble_central_manager_get_connected_peripherals();
  assert(connected.count == 0);
  native_ble_peripheral_list_free(&connected);

  // Invalid peripheral handle calls return safe defaults without crashing.
  assert(native_ble_peripheral_get_identifier(NATIVE_INVALID_BLE_PERIPHERAL) == nullptr);
  assert(native_ble_peripheral_get_name(NATIVE_INVALID_BLE_PERIPHERAL) == nullptr);
  assert(native_ble_peripheral_get_rssi(NATIVE_INVALID_BLE_PERIPHERAL) == 0);
  assert(native_ble_peripheral_get_connection_state(NATIVE_INVALID_BLE_PERIPHERAL) ==
         NATIVE_BLE_CONNECTION_STATE_DISCONNECTED);
  assert(native_ble_peripheral_get_mtu(NATIVE_INVALID_BLE_PERIPHERAL) == 0);
  native_ble_peripheral_disconnect(NATIVE_INVALID_BLE_PERIPHERAL);
  native_ble_peripheral_free(NATIVE_INVALID_BLE_PERIPHERAL);

  // Event C struct conversion & cleanup round-trip.
  BleStateChangedEvent state_evt(BleAdapterState::PoweredOn);
  native_ble_event_t c_ble_evt{};
  assert(to_c_ble_event(state_evt, &c_ble_evt));
  assert(c_ble_evt.type == NATIVE_BLE_EVENT_TYPE_STATE_CHANGED);
  assert(c_ble_evt.data.state_changed.state == NATIVE_BLE_ADAPTER_STATE_POWERED_ON);
  free_c_ble_event(&c_ble_evt);

  BlePeripheralDiscoveredEvent disc_evt(
      nullptr, -62, {"0000180d-0000-1000-8000-00805f9b34fb"});
  native_ble_event_t c_disc_evt{};
  assert(to_c_ble_event(disc_evt, &c_disc_evt));
  assert(c_disc_evt.type == NATIVE_BLE_EVENT_TYPE_PERIPHERAL_DISCOVERED);
  assert(c_disc_evt.data.peripheral_discovered.peripheral == NATIVE_INVALID_BLE_PERIPHERAL);
  assert(c_disc_evt.data.peripheral_discovered.rssi == -62);
  assert(c_disc_evt.data.peripheral_discovered.service_uuids.count == 1);
  assert(std::string(c_disc_evt.data.peripheral_discovered.service_uuids.items[0]) ==
         "0000180d-0000-1000-8000-00805f9b34fb");
  free_c_ble_event(&c_disc_evt);

  BleConnectionStateChangedEvent conn_evt(BleConnectionState::Connected);
  native_ble_peripheral_event_t c_conn_evt{};
  assert(to_c_ble_peripheral_event(conn_evt, &c_conn_evt));
  assert(c_conn_evt.type == NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CONNECTION_STATE_CHANGED);
  assert(c_conn_evt.data.ble_connection_state_changed.state ==
         NATIVE_BLE_CONNECTION_STATE_CONNECTED);
  free_c_ble_peripheral_event(&c_conn_evt);

  BleCharacteristicChangedEvent char_evt("0000180d-0000-1000-8000-00805f9b34fb",
                                         "00002a37-0000-1000-8000-00805f9b34fb", "AQID");
  native_ble_peripheral_event_t c_char_evt{};
  assert(to_c_ble_peripheral_event(char_evt, &c_char_evt));
  assert(c_char_evt.type == NATIVE_BLE_PERIPHERAL_EVENT_TYPE_BLE_CHARACTERISTIC_CHANGED);
  assert(std::string(c_char_evt.data.ble_characteristic_changed.service_uuid) ==
         "0000180d-0000-1000-8000-00805f9b34fb");
  assert(std::string(c_char_evt.data.ble_characteristic_changed.characteristic_uuid) ==
         "00002a37-0000-1000-8000-00805f9b34fb");
  assert(std::string(c_char_evt.data.ble_characteristic_changed.value_base64) == "AQID");
  free_c_ble_peripheral_event(&c_char_evt);
}

}  // namespace

int main() {
  TestIdTypeTag();
  TestUuidNormalization();
  TestBase64Codec();
  TestGattQueueFifoSerialization();
  TestGattQueueSyncFailAndSyncComplete();
  TestGattQueueDisconnectFlushAndReuse();
  TestGattQueueDeterministicTimeoutAndWatchdog();
  TestGattQueueReentrancyAndShutdown();
  TestGattQueueMultithreadedStress();
  TestOnceCallback();
  TestCApiSurfaceAndEvents();
  std::cout << "bluetooth_le_test passed!" << std::endl;
  return 0;
}
