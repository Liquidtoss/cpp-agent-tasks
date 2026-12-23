#include "bus/event_bus.hpp"

#include <algorithm>
#include <condition_variable>
#include <iterator>
#include <list>
#include <map>
#include <mutex>
#include <utility>

namespace bus {

namespace detail {

struct Entry {
  std::uint64_t id;
  int priority;
  EventBus::Handler handler;
  int running = 0;         // calls in progress on all threads
  bool live = true;        // false once unsubscribed
  bool destroyed = false;  // the handler is gone
  bool awaited = false;    // a reset() waits for `destroyed`, and will erase the entry
};

// A list, so entries keep their address and position while others come and go.
// An entry stays linked while it is running, so a publish can continue from it.
using Entries = std::list<Entry>;

struct BusState {
  std::mutex mutex;  // guards everything below; never held while user code runs
  std::condition_variable handler_destroyed;
  std::map<Topic, Entries> topics;
  std::uint64_t next_id = 1;
  std::size_t handlers = 0;  // not yet destroyed, subscribed or not
  bool closing = false;      // the bus is being destroyed: publishes call no more handlers
};

namespace {

using Lock = std::unique_lock<std::mutex>;

// The user code this thread is in the middle of, innermost first. The scopes
// live on the stack, so publish() doesn't allocate.
class UserCodeScope {
 public:
  enum class Kind { kCall, kDestruction };

  UserCodeScope(const BusState& state, Kind kind) : state_(&state), kind_(kind), outer_(innermost_) { innermost_ = this; }
  ~UserCodeScope() { innermost_ = outer_; }
  UserCodeScope(const UserCodeScope&) = delete;
  UserCodeScope& operator=(const UserCodeScope&) = delete;

  // How many handlers of this bus the calling thread is calling or destroying.
  static std::size_t count(const BusState& state, Kind kind) {
    std::size_t n = 0;
    for (const UserCodeScope* s = innermost_; s != nullptr; s = s->outer_) {
      if (s->state_ == &state && s->kind_ == kind) ++n;
    }
    return n;
  }

 private:
  static thread_local const UserCodeScope* innermost_;
  const BusState* state_;
  Kind kind_;
  const UserCodeScope* outer_;
};
thread_local const UserCodeScope* UserCodeScope::innermost_ = nullptr;

bool inside_handler_of(const BusState& state) { return UserCodeScope::count(state, UserCodeScope::Kind::kCall) > 0; }

// Null if the handler isn't subscribed.
Entries* find_live(BusState& state, Topic topic, std::uint64_t id, Entries::iterator& found) {
  const auto it = state.topics.find(topic);
  if (it == state.topics.end()) return nullptr;
  found = std::find_if(it->second.begin(), it->second.end(), [&](const Entry& e) { return e.id == id; });
  return found != it->second.end() && found->live ? &it->second : nullptr;
}

// Destroys the handler of an entry that is unsubscribed and not running. The
// handler's destructor can call back into the bus or take long, so it runs
// unlocked. `destroyed` stays false until it has finished.
void destroy_handler(BusState& state, Lock& lock, Entry& entry) {
  EventBus::Handler doomed;
  doomed.swap(entry.handler);
  lock.unlock();
  {
    const UserCodeScope scope(state, UserCodeScope::Kind::kDestruction);
    doomed = nullptr;
  }
  lock.lock();
  entry.destroyed = true;
  --state.handlers;
  state.handler_destroyed.notify_all();
}

void unsubscribe(BusState& state, Topic topic, std::uint64_t id) {
  Lock lock(state.mutex);
  Entries::iterator entry;
  Entries* const entries = find_live(state, topic, id, entry);
  if (entries == nullptr) return;
  entry->live = false;
  if (entry->running == 0) {
    destroy_handler(state, lock, *entry);
  } else if (!inside_handler_of(state)) {
    entry->awaited = true;
    state.handler_destroyed.wait(lock, [&] { return entry->destroyed; });
  } else {
    return;  // the last running call destroys the handler and erases the entry
  }
  entries->erase(entry);
}

// Ends one call of an entry's handler, and returns the entry after it.
Entries::iterator finish_call(BusState& state, Lock& lock, Entries& entries, Entries::iterator entry) {
  if (--entry->running == 0 && !entry->live) {
    destroy_handler(state, lock, *entry);
    if (!entry->awaited) return entries.erase(entry);
  }
  return std::next(entry);
}

// Unsubscribes all handlers, and destroys those that aren't running. One at a
// time, and from the start each time: a destructor can subscribe, and reset()
// any other handler, which is still subscribed then.
void unsubscribe_all(BusState& state, Lock& lock) {
  for (auto topic = state.topics.begin(); topic != state.topics.end();) {
    Entries& entries = topic->second;
    const auto entry = std::find_if(entries.begin(), entries.end(), [](const Entry& e) { return e.live; });
    if (entry == entries.end()) {
      ++topic;
      continue;
    }
    entry->live = false;
    if (entry->running > 0) continue;  // the last running call destroys the handler
    destroy_handler(state, lock, *entry);
    entries.erase(entry);
    topic = state.topics.begin();
  }
}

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
  if (!state) return false;
  const detail::Lock lock(state->mutex);
  detail::Entries::iterator entry;
  return detail::find_live(*state, topic_, id_, entry) != nullptr;
}

EventBus::EventBus() : state_(std::make_shared<detail::BusState>()) {}

EventBus::~EventBus() {
  detail::BusState& state = *state_;
  detail::Lock lock(state.mutex);
  if (detail::inside_handler_of(state)) return;  // the publish in progress still needs its handlers
  state.closing = true;
  detail::unsubscribe_all(state, lock);
  if (!detail::inside_handler_of(state)) {
    // The bus can be destroyed by the destructor of a handler. That handler is
    // gone only after this returns, so don't wait for it.
    const std::size_t own = detail::UserCodeScope::count(state, detail::UserCodeScope::Kind::kDestruction);
    while (state.handlers != own) {
      state.handler_destroyed.wait(lock);
      detail::unsubscribe_all(state, lock);  // a handler that was still running can have subscribed
    }
  }
}

Subscription EventBus::subscribe(Topic topic, int priority, Handler handler) {
  const detail::Lock lock(state_->mutex);
  auto& entries = state_->topics[topic];
  const auto pos = std::find_if(entries.begin(), entries.end(),
                                [&](const detail::Entry& e) { return e.priority < priority; });
  const std::uint64_t id = state_->next_id++;
  entries.insert(pos, detail::Entry{id, priority, std::move(handler)});
  ++state_->handlers;
  return Subscription(state_, topic, id);
}

void EventBus::publish(const Event& event) {
  const auto state = state_;  // `this` may be destroyed while any handler runs
  detail::Lock lock(state->mutex);
  const auto found = state->topics.find(event.topic);
  if (found == state->topics.end()) return;
  detail::Entries& entries = found->second;
  const std::uint64_t first_new_id = state->next_id;
  for (auto entry = entries.begin(); entry != entries.end();) {
    if (state->closing) return;
    if (!entry->live || entry->id >= first_new_id) {
      ++entry;
      continue;
    }
    ++entry->running;
    lock.unlock();
    try {
      const detail::UserCodeScope scope(*state, detail::UserCodeScope::Kind::kCall);
      entry->handler(event);
    } catch (...) {
      lock.lock();
      detail::finish_call(*state, lock, entries, entry);
      throw;
    }
    lock.lock();
    entry = detail::finish_call(*state, lock, entries, entry);
  }
}

std::size_t EventBus::subscriber_count(Topic topic) const {
  const detail::Lock lock(state_->mutex);
  const auto it = state_->topics.find(topic);
  if (it == state_->topics.end()) return 0;
  return static_cast<std::size_t>(
      std::count_if(it->second.begin(), it->second.end(), [](const detail::Entry& e) { return e.live; }));
}

}  // namespace bus
