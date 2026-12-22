#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

#include "bus/event.hpp"

namespace bus {

class EventBus;

// Keeps one handler subscribed. Destroying or resetting it unsubscribes the
// handler. Move-only.
class Subscription {
 public:
  Subscription() = default;
  ~Subscription() { reset(); }
  Subscription(Subscription&& other) noexcept;
  Subscription& operator=(Subscription&& other) noexcept;
  Subscription(const Subscription&) = delete;
  Subscription& operator=(const Subscription&) = delete;

  // Unsubscribes the handler. Does nothing if it isn't subscribed.
  void reset();

  // True while the handler is subscribed.
  bool active() const;

 private:
  friend class EventBus;
  Subscription(EventBus* bus, Topic topic, std::uint64_t id) : bus_(bus), topic_(topic), id_(id) {}

  EventBus* bus_ = nullptr;
  Topic topic_ = 0;
  std::uint64_t id_ = 0;
};

class EventBus {
 public:
  using Handler = std::function<void(const Event&)>;

  EventBus() = default;
  ~EventBus() = default;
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
  friend class Subscription;

  struct Entry {
    std::uint64_t id;
    int priority;
    Handler handler;
  };

  void unsubscribe(Topic topic, std::uint64_t id);

  std::map<Topic, std::vector<Entry>> topics_;
  std::uint64_t next_id_ = 1;
};

}  // namespace bus
