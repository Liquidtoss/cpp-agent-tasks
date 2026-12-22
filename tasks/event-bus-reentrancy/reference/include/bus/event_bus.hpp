#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

#include "bus/event.hpp"

namespace bus {

class EventBus;

namespace detail {
struct BusState;
}

// Keeps one handler subscribed. Destroying or resetting it unsubscribes the
// handler. Move-only. Not for use by two threads at once.
class Subscription {
 public:
  Subscription() = default;
  ~Subscription() { reset(); }
  Subscription(Subscription&& other) noexcept;
  Subscription& operator=(Subscription&& other) noexcept;
  Subscription(const Subscription&) = delete;
  Subscription& operator=(const Subscription&) = delete;

  // Unsubscribes the handler. Does nothing if it isn't subscribed. Waits until
  // no other thread runs the handler and it is destroyed, except on a thread
  // that is running a handler of the same bus.
  void reset();

  // True while the handler is subscribed. False once the bus is gone.
  bool active() const;

 private:
  friend class EventBus;
  Subscription(std::weak_ptr<detail::BusState> bus, Topic topic, std::uint64_t id)
      : bus_(std::move(bus)), topic_(topic), id_(id) {}

  std::weak_ptr<detail::BusState> bus_;  // empty when this holds no subscription
  Topic topic_ = 0;
  std::uint64_t id_ = 0;
};

// Any thread may call it. No lock is held while a handler runs or is destroyed.
class EventBus {
 public:
  using Handler = std::function<void(const Event&)>;

  EventBus();
  // May run inside a handler. Publishes in progress stop after the handler they
  // are running. Waits for other threads like Subscription::reset().
  ~EventBus();
  EventBus(const EventBus&) = delete;
  EventBus& operator=(const EventBus&) = delete;

  // Calls `handler` for every event published on `topic` until the returned
  // Subscription is reset or destroyed.
  [[nodiscard]] Subscription subscribe(Topic topic, int priority, Handler handler);

  // Calls the topic's handlers, highest priority first. Handlers with the same
  // priority run in the order they subscribed.
  void publish(const Event& event);

  // The number of handlers subscribed to `topic`.
  std::size_t subscriber_count(Topic topic) const;

 private:
  // Shared with every publish in progress, so it outlives the bus when a
  // handler destroys the bus.
  std::shared_ptr<detail::BusState> state_;
};

}  // namespace bus
