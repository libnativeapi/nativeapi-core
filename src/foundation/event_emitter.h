#pragma once

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "dispatcher.h"
#include "event.h"

namespace nativeapi {
namespace detail { struct EventListenerDispatch; }


/**
 * Base class that provides event emission capabilities with type constraints.
 * Classes that inherit from EventEmitter must specify the base event type they work with,
 * and then only emit events of that type or its subclasses. This provides compile-time
 * type safety and makes the API more explicit about what events a class can produce.
 *
 * Template Parameters:
 *   BaseEventType - The base event type this emitter can handle. All emitted events
 *                   must be of this type or inherit from it.
 *
 * Threading and re-entrancy guarantees:
 *   - Listener callbacks are ALWAYS invoked without holding any internal lock.
 *     A callback may freely call AddListener(), RemoveListener(), or Emit() on the
 *     same emitter without deadlocking.
 *   - Emit() is synchronous: listeners run on the thread that called it. Platform
 *     code is expected to call it from the main thread.
 *   - EmitAsync() defers to the platform main/UI thread (see dispatcher.h). It is
 *     the right choice whenever the event originates on a background thread, or
 *     whenever the caller holds a lock it does not want user code running under.
 *   - Removing a listener from inside its own callback is safe. The listener object
 *     stays alive for the duration of the callback, and no further events are
 *     delivered to it once removed.
 *   - StartEventListening() / StopEventListening() are invoked without holding the
 *     listener lock, so platform implementations may call back into the emitter.
 *   - Listeners are invoked in registration order, regardless of event type.
 *
 * Dispatch semantics:
 *   An emitted event is delivered to every listener whose registered type is the
 *   event's dynamic type or one of its base types (up to BaseEventType). The
 *   resolution of "which listeners match this event type" is cached per dynamic
 *   event type, so steady-state dispatch is a single hash lookup rather than a
 *   scan over every registered listener.
 *
 * Example usage:
 *
 * // Define your event hierarchy
 * class MyEvent : public Event {
 * public:
 *   std::string data;
 *   MyEvent(std::string d) : data(std::move(d)) {}
 *   std::string GetTypeName() const override { return "MyEvent"; }
 * };
 *
 * class MySpecificEvent : public MyEvent {
 * public:
 *   int value;
 *   MySpecificEvent(std::string d, int v) : MyEvent(std::move(d)), value(v) {}
 *   std::string GetTypeName() const override { return "MySpecificEvent"; }
 * };
 *
 * // Create a class that only emits MyEvent and its subclasses
 * class MyClass : public EventEmitter<MyEvent> {
 * public:
 *   ~MyClass() override { ShutdownEmitter(); }  // see ShutdownEmitter() docs
 *
 *   void DoSomething() {
 *     // Emit a MyEvent - OK
 *     Emit<MyEvent>("some data");
 *
 *     // Emit a MySpecificEvent (subclass of MyEvent) - OK
 *     EmitAsync<MySpecificEvent>("data", 42);
 *
 *     // Emit<SomeOtherEvent>() - Compile error! Not a subclass of MyEvent
 *   }
 * };
 *
 * MyClass obj;
 * // Listen for base event type
 * obj.AddListener<MyEvent>([](const MyEvent& event) {
 *   std::cout << "MyEvent: " << event.data << std::endl;
 * });
 *
 * // Listen for specific event type
 * obj.AddListener<MySpecificEvent>([](const MySpecificEvent& event) {
 *   std::cout << "MySpecificEvent: " << event.data << ", " << event.value << std::endl;
 * });
 */
template <typename BaseEventType>
class EventEmitter {
  // Ensure BaseEventType is derived from Event
  static_assert(std::is_base_of<Event, BaseEventType>::value,
                "BaseEventType must be derived from Event");

 private:
  /**
   * Type-erased listener record.
   *
   * Entries are held by shared_ptr so that a dispatch snapshot keeps the record
   * alive even if the listener is removed concurrently (or by its own callback).
   * `removed` is the tombstone: once set, no further callbacks are delivered,
   * even from a snapshot that was taken before the removal.
   */
  struct ListenerEntry {
    ListenerEntry(std::type_index type, size_t identifier,
                  std::shared_ptr<std::atomic<bool>> active = nullptr)
        : event_type(type), id(identifier), removed(false), active_(std::move(active)) {}
    void MarkRemoved() {
      removed.store(true);
      if (active_) active_->store(false);
    }
    virtual ~ListenerEntry() = default;

    /** Whether this listener accepts an event with the given dynamic type. */
    virtual bool Matches(const BaseEventType& event) const = 0;

    /** Deliver the event. Only called when Matches() returned true. */
    virtual void Invoke(const BaseEventType& event) = 0;

    std::type_index event_type;
    size_t id;
    std::atomic<bool> removed;
    std::shared_ptr<std::atomic<bool>> active_;
  };

  using ListenerEntryPtr = std::shared_ptr<ListenerEntry>;
  using ListenerSnapshot = std::shared_ptr<const std::vector<ListenerEntryPtr>>;
  using DispatchCache = std::unordered_map<std::type_index, ListenerSnapshot>;

 public:
  // Initializer order follows member declaration order.
  EventEmitter()
      : listening_active_(false),
        dispatch_guard_(std::make_shared<DispatchGuard>()),
        next_listener_id_(1) {}

  /**
   * Destructor.
   *
   * Calls ShutdownEmitter(). Note that by the time a base-class destructor runs,
   * the derived object has already been destroyed — so derived classes that emit
   * events from other threads should call ShutdownEmitter() at the top of their
   * own destructor. See ShutdownEmitter().
   */
  virtual ~EventEmitter() { ShutdownEmitter(); }

  /**
   * Add a typed event listener for a specific event type.
   * The event type must be BaseEventType or a subclass of it.
   *
   * @param listener Pointer to the event listener (must remain valid until removed)
   * @return A unique listener ID that can be used to remove the listener
   */
  template <typename EventType>
  size_t AddListener(EventListener<EventType>* listener) {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");
    if (!listener) {
      return 0;
    }

    struct TypedListenerWrapper : public ListenerEntry {
      EventListener<EventType>* listener_;

      TypedListenerWrapper(EventListener<EventType>* listener, size_t id)
          : ListenerEntry(std::type_index(typeid(EventType)), id), listener_(listener) {}

      bool Matches(const BaseEventType& event) const override {
        return dynamic_cast<const EventType*>(&event) != nullptr;
      }

      void Invoke(const BaseEventType& event) override {
        // Safe: ResolveListenersLocked only caches entries where Matches(event) returned true
        // for this exact dynamic typeid(event).
        listener_->OnEvent(static_cast<const EventType&>(event));
      }
    };

    const size_t listener_id = next_listener_id_.fetch_add(1);
    return AddListenerEntry(std::make_shared<TypedListenerWrapper>(listener, listener_id));
  }

  /**
   * Add a callback function as a listener for a specific event type.
   * The event type must be BaseEventType or a subclass of it.
   *
   * @param callback Function to call when the event occurs
   * @return A unique listener ID that can be used to remove the listener
   */
  template <typename EventType>
  size_t AddListener(std::function<void(const EventType&)> callback) {
    return AddCallbackListener<EventType>(std::move(callback), nullptr);
  }

  /**
   * Remove a listener by its ID.
   *
   * Safe to call from inside a listener callback, including for the listener
   * currently being invoked.
   *
   * @param listener_id The ID returned by AddListener
   * @return true if the listener was found and removed, false otherwise
   */
  bool RemoveListener(size_t listener_id) {
    bool removed = false;
    bool became_empty = false;
    // Destroy removed listener and cached snapshots outside listeners_mutex_ so
    // a destructor that re-enters the emitter cannot self-deadlock.
    ListenerEntryPtr doomed_entry;
    DispatchCache doomed_cache;

    {
      std::lock_guard<std::mutex> lock(listeners_mutex_);

      auto it = std::find_if(
          listeners_.begin(), listeners_.end(),
          [listener_id](const ListenerEntryPtr& entry) { return entry->id == listener_id; });

      if (it != listeners_.end()) {
        // Tombstone first: a dispatch snapshot taken before this point must not
        // deliver any further events to this listener.
        (*it)->MarkRemoved();
        doomed_entry = std::move(*it);
        listeners_.erase(it);
        listener_count_.store(listeners_.size(), std::memory_order_relaxed);
        doomed_cache.swap(dispatch_cache_);
        removed = true;
        became_empty = listeners_.empty();
      }
    }

    doomed_cache.clear();
    doomed_entry.reset();

    if (became_empty) {
      SyncListeningState();
    }

    return removed;
  }

  /**
   * Remove all listeners for a specific event type.
   * The event type must be BaseEventType or a subclass of it.
   */
  template <typename EventType>
  void RemoveAllListeners() {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");
    RemoveAllListeners(std::type_index(typeid(EventType)));
  }

  /**
   * Remove all listeners for all event types.
   */
  void RemoveAllListeners() {
    bool had_listeners = false;
    std::vector<ListenerEntryPtr> doomed_entries;
    DispatchCache doomed_cache;

    {
      std::lock_guard<std::mutex> lock(listeners_mutex_);

      had_listeners = !listeners_.empty();
      for (const auto& entry : listeners_) {
        entry->MarkRemoved();
      }
      doomed_entries.swap(listeners_);
      listener_count_.store(0, std::memory_order_relaxed);
      doomed_cache.swap(dispatch_cache_);
    }

    doomed_cache.clear();
    doomed_entries.clear();

    if (had_listeners) {
      SyncListeningState();
    }
  }

  /**
   * Get the number of listeners registered for a specific event type.
   * The event type must be BaseEventType or a subclass of it.
   */
  template <typename EventType>
  size_t GetListenerCount() const {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");
    return GetListenerCount(std::type_index(typeid(EventType)));
  }

  /**
   * Get the total number of registered listeners.
   */
  size_t GetTotalListenerCount() const {
    std::lock_guard<std::mutex> lock(listeners_mutex_);
    return listeners_.size();
  }

  /**
   * Check if there are any listeners for a specific event type.
   */
  template <typename EventType>
  bool HasListeners() const {
    return GetListenerCount<EventType>() > 0;
  }

  /**
   * Lock-free check for whether any listener is currently registered.
   */
  bool HasAnyListeners() const {
    return listener_count_.load(std::memory_order_relaxed) > 0;
  }

  /**
   * Emit an event synchronously to all registered listeners.
   *
   * Remains public (see specs/event-system.md §2.1) because platform PIMPL
   * seams and C callback trampolines across core/src/platform/ and shared
   * helpers (drag_source.cpp, drop_target.cpp, menu_validation.h) invoke
   * Emit() through an owner pointer rather than a derived class method.
   *
   * Listener callbacks are invoked without holding any internal lock.
   *
   * @param event The event to emit
   */
  void Emit(const BaseEventType& event) {
    if (!HasAnyListeners()) {
      return;
    }

    ListenerSnapshot snapshot;

    {
      std::lock_guard<std::mutex> lock(listeners_mutex_);
      snapshot = ResolveListenersLocked(event);
    }

    if (!snapshot || snapshot->empty()) {
      return;
    }

    // Dispatch outside the lock so callbacks may re-enter the emitter.
    for (const auto& entry : *snapshot) {
      if (entry->removed.load()) {
        continue;  // Removed after the snapshot was taken (possibly by an earlier callback).
      }
      entry->Invoke(event);
    }
  }

 protected:
  /**
   * Called when the first listener is added.
   * Subclasses can override this to start platform-specific event monitoring.
   *
   * This is called WITHOUT holding any internal lock, so implementations may
   * safely call back into the emitter.
   */
  virtual void StartEventListening() {}

  /**
   * Called when the last listener is removed.
   * Subclasses can override this to stop platform-specific event monitoring.
   *
   * This is called WITHOUT holding any internal lock, so implementations may
   * safely call back into the emitter.
   */
  virtual void StopEventListening() {}

  /**
   * Guard a deferred producer continuation with this emitter's lifetime.
   * Derived destructors must call ShutdownEmitter() before destroying their
   * state. Capturing this in callback is safe only inside this guard.
   */
  template <typename... Args>
  std::function<void(Args...)> CreateGuardedCallback(std::function<void(Args...)> callback) const {
    auto guard = dispatch_guard_;
    return [guard, callback = std::move(callback)](Args... args) {
      std::lock_guard<std::recursive_mutex> lock(guard->mutex);
      if (guard->alive) callback(std::forward<Args>(args)...);
    };
  }

  /**
   * Detach from pending async dispatch and drop all listeners.
   *
   * Derived classes that emit events asynchronously should call this at the TOP
   * of their own destructor. By the time ~EventEmitter() runs, the derived
   * portion of the object is already destroyed, so a queued EmitAsync() landing
   * on the main thread would otherwise dispatch into a half-destroyed object.
   *
   * Blocks until any dispatch already inside the guard has finished, then marks
   * the emitter dead so later arrivals become no-ops.
   *
   * Idempotent — safe to call multiple times.
   */
  void ShutdownEmitter() {
    {
      std::lock_guard<std::recursive_mutex> lock(dispatch_guard_->mutex);
      dispatch_guard_->alive = false;
    }
    RemoveAllListeners();
  }

  /**
   * Emit an event synchronously using perfect forwarding.
   * This creates the event object and emits it immediately.
   * The event type must be BaseEventType or a subclass of it.
   */
  template <typename EventType, typename... Args>
  void Emit(Args&&... args) {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");

    EventType event(std::forward<Args>(args)...);
    Emit(event);
  }

  /**
   * Emit an event asynchronously, on the platform's main/UI thread.
   *
   * Delivery is always deferred, even when called from the main thread. That
   * matters for the library's own callers: ShortcutManager emits while holding
   * its internal mutex, and deferring is what keeps user callbacks from running
   * underneath a lock they know nothing about.
   *
   * The event must be of BaseEventType or a subclass.
   *
   * @param event The event to emit (will be moved)
   */
  void EmitAsync(std::unique_ptr<BaseEventType> event) {
    if (!event) {
      return;
    }
    EmitAsyncShared(std::shared_ptr<BaseEventType>(std::move(event)));
  }

  /**
   * Emit an event asynchronously using perfect forwarding.
   * The event type must be BaseEventType or a subclass of it.
   */
  template <typename EventType, typename... Args>
  void EmitAsync(Args&&... args) {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");

    EmitAsyncShared(std::make_shared<EventType>(std::forward<Args>(args)...));
  }

 private:
  friend struct detail::EventListenerDispatch;

  // Private bridge entry point: attach the registration tombstone before the
  // listener can emit or be removed, without exposing binding helpers publicly.
  template <typename EventType>
  size_t AddCallbackListener(std::function<void(const EventType&)> callback,
                             std::shared_ptr<std::atomic<bool>> active) {
    static_assert(std::is_base_of<BaseEventType, EventType>::value,
                  "EventType must be derived from the EventEmitter's BaseEventType");

    struct CallbackListenerWrapper : public ListenerEntry {
      std::function<void(const EventType&)> callback_;

      CallbackListenerWrapper(std::function<void(const EventType&)> callback, size_t id,
                              std::shared_ptr<std::atomic<bool>> active)
          : ListenerEntry(std::type_index(typeid(EventType)), id, std::move(active)),
            callback_(std::move(callback)) {}

      bool Matches(const BaseEventType& event) const override {
        return dynamic_cast<const EventType*>(&event) != nullptr;
      }

      void Invoke(const BaseEventType& event) override {
        if (callback_) {
          // Safe: ResolveListenersLocked only caches entries where Matches(event) returned true
          // for this exact dynamic typeid(event).
          callback_(static_cast<const EventType&>(event));
        }
      }
    };

    const size_t listener_id = next_listener_id_.fetch_add(1);
    return AddListenerEntry(
        std::make_shared<CallbackListenerWrapper>(std::move(callback), listener_id, std::move(active)));
  }

  void EmitAsyncShared(std::shared_ptr<BaseEventType> shared_event) {
    if (!shared_event) {
      return;
    }

    auto guard = dispatch_guard_;
    EventEmitter* self = this;

    const bool queued = RunOnMainThread([guard, self, shared_event]() {
      std::lock_guard<std::recursive_mutex> lock(guard->mutex);
      if (!guard->alive) {
        return;  // Emitter was destroyed after this work was queued.
      }
      self->Emit(*shared_event);
    });

    if (!queued) {
      // No main-thread dispatch on this platform (currently Android/OpenHarmony).
      //
      // Deliver inline rather than dropping the event: losing notifications
      // silently is a worse failure than delivering them on the calling thread,
      // and the calling thread is what these platforms did before anyway.
      //
      // Caveat: this reintroduces "callback runs under the emitter's caller's
      // lock" on those platforms. IsMainThreadDispatchSupported() reports the
      // situation; wiring the remaining loopers is tracked as TODO in the
      // respective dispatcher_*.cpp.
      Emit(*shared_event);
    }
  }

  size_t AddListenerEntry(ListenerEntryPtr entry) {
    const size_t listener_id = entry->id;
    bool was_empty = false;
    DispatchCache doomed_cache;

    {
      std::lock_guard<std::mutex> lock(listeners_mutex_);
      was_empty = listeners_.empty();
      listeners_.push_back(std::move(entry));
      listener_count_.store(listeners_.size(), std::memory_order_relaxed);
      doomed_cache.swap(dispatch_cache_);
    }

    doomed_cache.clear();

    if (was_empty) {
      SyncListeningState();
    }

    return listener_id;
  }

  void RemoveAllListeners(std::type_index event_type) {
    bool became_empty = false;
    std::vector<ListenerEntryPtr> doomed_entries;
    DispatchCache doomed_cache;

    {
      std::lock_guard<std::mutex> lock(listeners_mutex_);

      size_t write_idx = 0;
      for (size_t read_idx = 0; read_idx < listeners_.size(); ++read_idx) {
        if (listeners_[read_idx]->event_type == event_type) {
          listeners_[read_idx]->MarkRemoved();
          doomed_entries.push_back(std::move(listeners_[read_idx]));
        } else {
          if (write_idx != read_idx) {
            listeners_[write_idx] = std::move(listeners_[read_idx]);
          }
          ++write_idx;
        }
      }

      if (!doomed_entries.empty()) {
        listeners_.resize(write_idx);
        listener_count_.store(listeners_.size(), std::memory_order_relaxed);
        doomed_cache.swap(dispatch_cache_);
        became_empty = listeners_.empty();
      }
    }

    doomed_cache.clear();
    doomed_entries.clear();

    if (became_empty) {
      SyncListeningState();
    }
  }

  size_t GetListenerCount(std::type_index event_type) const {
    std::lock_guard<std::mutex> lock(listeners_mutex_);
    return static_cast<size_t>(
        std::count_if(listeners_.begin(), listeners_.end(),
                      [event_type](const ListenerEntryPtr& entry) {
                        return entry->event_type == event_type;
                      }));
  }

  /**
   * Converges listening_active_ to match !listeners_.empty(), invoking
   * StartEventListening() / StopEventListening() outside listeners_mutex_.
   *
   * Must be called WITHOUT holding listeners_mutex_. Lock order is strictly
   * listening_mutex_ -> listeners_mutex_ so concurrent add/remove transitions
   * cannot suffer a TOCTOU lost-update race. Re-checking in a loop also handles
   * listeners added/removed while a platform hook is executing.
   *
   * The mutex is recursive on purpose: a platform hook is allowed to add or
   * remove listeners from inside StartEventListening()/StopEventListening(),
   * which re-enters this function on the same thread.
   */
  void SyncListeningState() {
    std::lock_guard<std::recursive_mutex> lock(listening_mutex_);

    for (;;) {
      bool should_listen = false;
      {
        std::lock_guard<std::mutex> listeners_lock(listeners_mutex_);
        should_listen = !listeners_.empty();
      }

      if (should_listen == listening_active_) {
        return;
      }
      listening_active_ = should_listen;

      if (should_listen) {
        StartEventListening();
      } else {
        StopEventListening();
      }
    }
  }

  /**
   * Resolve the listeners that should receive this event.
   *
   * Caller must hold listeners_mutex_. The per-dynamic-type resolution is cached
   * as an immutable shared_ptr snapshot, so steady-state Emit() copies only one
   * shared_ptr instead of duplicating the listener vector on every event.
   */
  ListenerSnapshot ResolveListenersLocked(const BaseEventType& event) {
    const std::type_index dynamic_type(typeid(event));

    auto cached = dispatch_cache_.find(dynamic_type);
    if (cached != dispatch_cache_.end()) {
      return cached->second;
    }

    auto matched = std::make_shared<std::vector<ListenerEntryPtr>>();
    for (const auto& entry : listeners_) {
      if (entry->Matches(event)) {
        matched->push_back(entry);
      }
    }

    ListenerSnapshot snapshot = std::move(matched);
    dispatch_cache_.emplace(dynamic_type, snapshot);
    return snapshot;
  }

  /**
   * Keeps queued async dispatch from touching a destroyed emitter.
   *
   * Held by shared_ptr so a posted lambda can outlive the emitter and still have
   * something valid to inspect. Recursive because a listener callback is allowed
   * to destroy the emitter, which re-enters this mutex on the same thread.
   */
  struct DispatchGuard {
    std::recursive_mutex mutex;
    bool alive = true;
  };

  // Listener registry. Insertion-ordered so dispatch order is deterministic.
  mutable std::mutex listeners_mutex_;
  std::vector<ListenerEntryPtr> listeners_;

  // Cache: dynamic event type -> immutable snapshot of matching listeners.
  // Invalidated wholesale whenever the listener set changes.
  DispatchCache dispatch_cache_;

  // Serializes StartEventListening()/StopEventListening() transitions.
  // Recursive: platform hooks may add/remove listeners re-entrantly.
  std::recursive_mutex listening_mutex_;
  bool listening_active_;

  // Shared with in-flight async dispatch; see DispatchGuard.
  std::shared_ptr<DispatchGuard> dispatch_guard_;

  // Listener ID generation
  std::atomic<size_t> next_listener_id_;

  // Lock-free mirror of listeners_.size() for zero-listener fast paths.
  std::atomic<size_t> listener_count_{0};
};

}  // namespace nativeapi
