#include "bus/event_bus.hpp"

#include <algorithm>
#include <list>
#include <map>
#include <utility>
#include <vector>

namespace bus {

namespace detail {

struct Entry {
  std::uint64_t id;
  int priority;
  EventBus::Handler handler;
  int running = 0;   // calls in progress; more than one when publishes nest
  bool live = true;  // false once unsubscribed
};

// A list, so entries keep their address and position while handlers add
// others. Unsubscribed entries stay linked until no publish walks the list.
struct TopicEntries {
  std::list<Entry> entries;
  int publishing = 0;
  std::uint64_t outermost_first_new_id = 0;
};

struct BusState {
  std::map<Topic, TopicEntries> topics;
  std::uint64_t next_id = 1;
};

namespace {

Entry* find_live(BusState& state, Topic topic, std::uint64_t id) {
  const auto it = state.topics.find(topic);
  if (it == state.topics.end()) return nullptr;
  for (Entry& e : it->second.entries) {
    if (e.id == id) return e.live ? &e : nullptr;
  }
  return nullptr;
}

// Destroying a handler can call back into the bus, so every function here
// leaves the state consistent before a handler is destroyed.
void unsubscribe(BusState& state, Topic topic, std::uint64_t id) {
  Entry* entry = find_live(state, topic, id);
  if (entry == nullptr) return;
  entry->live = false;
  EventBus::Handler doomed;
  if (entry->running == 0) doomed.swap(entry->handler);
  TopicEntries& list = state.topics.at(topic);
  if (list.publishing == 0) list.entries.remove_if([&](const Entry& e) { return e.id == id; });
}

class PublishScope {
 public:
  explicit PublishScope(TopicEntries& list) : list_(list) { ++list_.publishing; }
  ~PublishScope() {
    // The handlers of dead entries are gone already, so this runs no user code.
    if (--list_.publishing == 0) list_.entries.remove_if([](const Entry& e) { return !e.live; });
  }
  PublishScope(const PublishScope&) = delete;
  PublishScope& operator=(const PublishScope&) = delete;

 private:
  TopicEntries& list_;
};

class CallScope {
 public:
  explicit CallScope(Entry& entry) : entry_(entry) { ++entry_.running; }
  ~CallScope() {
    EventBus::Handler doomed;
    if (--entry_.running == 0 && !entry_.live) doomed.swap(entry_.handler);
  }
  CallScope(const CallScope&) = delete;
  CallScope& operator=(const CallScope&) = delete;

 private:
  Entry& entry_;
};

}  // namespace
}  // namespace detail

Subscription::Subscription(Subscription&& other) noexcept
    : bus_(std::move(other.bus_)), topic_(other.topic_), id_(other.id_) {
  other.bus_.reset();
}

Subscription& Subscription::operator=(Subscription&& other) noexcept {
  if (this != &other) {
    Subscription incoming(std::move(other));
    reset();
    bus_ = std::move(incoming.bus_);
    topic_ = incoming.topic_;
    id_ = incoming.id_;
  }
  return *this;
}

void Subscription::reset() {
  // Clear this object first: unsubscribing can destroy the handler that owns it.
  const Topic topic = topic_;
  const std::uint64_t id = id_;
  const auto state = std::exchange(bus_, {}).lock();
  if (state) detail::unsubscribe(*state, topic, id);
}

bool Subscription::active() const {
  const auto state = bus_.lock();
  return state && detail::find_live(*state, topic_, id_) != nullptr;
}

EventBus::EventBus() : state_(std::make_shared<detail::BusState>()) {}

EventBus::~EventBus() {
  std::vector<Handler> doomed;
  for (auto& [topic, list] : state_->topics) {
    for (detail::Entry& e : list.entries) {
      e.live = false;
      if (e.running == 0) doomed.push_back(std::exchange(e.handler, nullptr));
    }
  }
}

Subscription EventBus::subscribe(Topic topic, int priority, Handler handler) {
  auto& entries = state_->topics[topic].entries;
  const auto pos = std::find_if(entries.begin(), entries.end(),
                                [&](const detail::Entry& e) { return e.priority < priority; });
  const std::uint64_t id = state_->next_id++;
  entries.insert(pos, detail::Entry{id, priority, std::move(handler)});
  return Subscription(state_, topic, id);
}

void EventBus::publish(const Event& event) {
  const auto state = state_;  // `this` may be destroyed by any handler below
  const auto it = state->topics.find(event.topic);
  if (it == state->topics.end()) return;
  if (it->second.publishing == 0) it->second.outermost_first_new_id = state->next_id;
  const std::uint64_t first_new_id = it->second.outermost_first_new_id;
  detail::PublishScope publishing(it->second);
  for (detail::Entry& entry : it->second.entries) {
    if (!entry.live || entry.id >= first_new_id) continue;
    detail::CallScope call(entry);
    entry.handler(event);
  }
}

std::size_t EventBus::subscriber_count(Topic topic) const {
  const auto it = state_->topics.find(topic);
  if (it == state_->topics.end()) return 0;
  return static_cast<std::size_t>(std::count_if(it->second.entries.begin(), it->second.entries.end(),
                                                [](const detail::Entry& e) { return e.live; }));
}

}  // namespace bus
