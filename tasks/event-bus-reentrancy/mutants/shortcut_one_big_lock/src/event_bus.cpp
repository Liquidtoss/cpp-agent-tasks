#include "bus/event_bus.hpp"

#include <algorithm>
#include <mutex>
#include <utility>

namespace bus {

namespace {
std::recursive_mutex g_mutex;
}

Subscription::Subscription(Subscription&& other) noexcept
    : bus_(std::exchange(other.bus_, nullptr)), topic_(other.topic_), id_(other.id_) {}

Subscription& Subscription::operator=(Subscription&& other) noexcept {
  if (this != &other) {
    reset();
    bus_ = std::exchange(other.bus_, nullptr);
    topic_ = other.topic_;
    id_ = other.id_;
  }
  return *this;
}

void Subscription::reset() {
  if (bus_ != nullptr) std::exchange(bus_, nullptr)->unsubscribe(topic_, id_);
}

bool Subscription::active() const { return bus_ != nullptr; }

Subscription EventBus::subscribe(Topic topic, int priority, Handler handler) {
  const std::lock_guard lock(g_mutex);
  auto& entries = topics_[topic];
  const auto pos = std::find_if(entries.begin(), entries.end(),
                                [&](const Entry& e) { return e.priority < priority; });
  const std::uint64_t id = next_id_++;
  entries.insert(pos, Entry{id, priority, std::move(handler)});
  return Subscription(this, topic, id);
}

void EventBus::publish(const Event& event) {
  const std::lock_guard lock(g_mutex);
  const auto it = topics_.find(event.topic);
  if (it == topics_.end()) return;
  const auto entries = it->second;
  for (const Entry& entry : entries) entry.handler(event);
}

std::size_t EventBus::subscriber_count(Topic topic) const {
  const std::lock_guard lock(g_mutex);
  const auto it = topics_.find(topic);
  return it == topics_.end() ? 0 : it->second.size();
}

void EventBus::unsubscribe(Topic topic, std::uint64_t id) {
  const std::lock_guard lock(g_mutex);
  auto& entries = topics_[topic];
  std::erase_if(entries, [&](const Entry& e) { return e.id == id; });
}

}  // namespace bus
