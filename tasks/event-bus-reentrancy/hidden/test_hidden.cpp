// Hidden checks for BUS-88. Each check runs in its own process:
//   test_hidden --list      prints the check names, one per line
//   test_hidden <check>     prints PASS, or FAIL <reason>; exit code 0 or 1
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "bus/alarm_panel.hpp"
#include "bus/event_bus.hpp"

using bus::Event;
using bus::EventBus;
using bus::Subscription;

namespace {
long g_allocations = 0;
}

// Called by AddressSanitizer for every heap allocation, however it is made.
extern "C" void __sanitizer_malloc_hook(const volatile void*, std::size_t) { ++g_allocations; }

namespace {

[[noreturn]] void fail(const std::string& why) {
  std::printf("FAIL %s\n", why.c_str());
  std::fflush(stdout);
  std::_Exit(1);
}

void require(bool ok, const std::string& why) {
  if (!ok) fail(why);
}

void require_calls(const std::string& got, const std::string& want, const std::string& when) {
  if (got != want) fail(when + ": expected calls \"" + want + "\", got \"" + got + "\"");
}

// Captured by handlers to observe when the bus destroys them.
struct Tracker {
  explicit Tracker(std::function<void()> f) : on_destroy(std::move(f)) {}
  ~Tracker() {
    if (on_destroy) on_destroy();
  }
  std::function<void()> on_destroy;
};

std::shared_ptr<Tracker> track(std::function<void()> f) {
  return std::make_shared<Tracker>(std::move(f));
}

void self_reset() {
  EventBus bus;
  std::string calls;
  Subscription once, other;
  std::string big(200, 'x');
  once = bus.subscribe(3, 2, [&calls, &once, &bus, big](const Event&) {
    once.reset();
    require(!once.active(), "active() is true after a handler reset itself");
    require(bus.subscriber_count(3) == 1, "subscriber_count() includes a handler that reset itself");
    calls += big[150];  // captured state must still be valid
  });
  other = bus.subscribe(3, 1, [&](const Event&) { calls += 'o'; });
  bus.publish({3, 0});
  bus.publish({3, 0});
  require_calls(calls, "xoo", "one-shot handler, then two publishes");
}

void reset_other_during_publish() {
  EventBus bus;
  std::string calls;
  Subscription a, b, c, d;
  a = bus.subscribe(4, 9, [&](const Event&) { calls += 'a'; });
  b = bus.subscribe(4, 7, [&](const Event&) {
    calls += 'b';
    c.reset();
    a.reset();
  });
  c = bus.subscribe(4, 5, [&](const Event&) { calls += 'c'; });
  d = bus.subscribe(4, 3, [&](const Event&) { calls += 'd'; });
  bus.publish({4, 0});
  require_calls(calls, "abd", "b unsubscribes c (later) and a (earlier)");
  calls.clear();
  bus.publish({4, 0});
  require_calls(calls, "bd", "the publish after that");
}

void reset_from_nested_publish() {
  EventBus bus;
  std::string calls;
  Subscription a, b, c, inner;
  a = bus.subscribe(1, 3, [&](const Event&) {
    calls += 'a';
    bus.publish({2, 0});
  });
  b = bus.subscribe(1, 2, [&](const Event&) { calls += 'b'; });
  c = bus.subscribe(1, 1, [&](const Event&) { calls += 'c'; });
  inner = bus.subscribe(2, 0, [&](const Event&) {
    calls += 'i';
    b.reset();
  });
  bus.publish({1, 0});
  require_calls(calls, "aic", "a nested publish unsubscribes a handler the outer one hasn't reached");
}

void subscribe_during_publish() {
  EventBus bus;
  std::string calls;
  std::vector<Subscription> added;
  Subscription a = bus.subscribe(6, 5, [&](const Event&) {
    calls += 'a';
    if (added.empty()) {
      for (int i = 0; i < 40; ++i) {
        added.push_back(bus.subscribe(6, i < 20 ? 8 : 1, [&, i](const Event&) { calls += i < 20 ? 'H' : 'L'; }));
      }
    }
  });
  Subscription b = bus.subscribe(6, 5, [&](const Event&) { calls += 'b'; });
  Subscription c = bus.subscribe(6, 0, [&](const Event&) { calls += 'c'; });
  bus.publish({6, 0});
  require_calls(calls, "abc", "handlers added above and below the running one");
  calls.clear();
  bus.publish({6, 0});
  require_calls(calls, std::string(20, 'H') + "ab" + std::string(20, 'L') + "c", "the next publish");
}

void new_handler_gets_nested_publish() {
  EventBus bus;
  std::string calls;
  Subscription n;
  Subscription a = bus.subscribe(5, 5, [&](const Event& e) {
    calls += "a" + std::to_string(e.value);
    if (e.value == 1) {
      n = bus.subscribe(5, 3, [&](const Event& f) { calls += "n" + std::to_string(f.value); });
      bus.publish({5, 2});
    }
  });
  Subscription b = bus.subscribe(5, 1, [&](const Event& e) { calls += "b" + std::to_string(e.value); });
  bus.publish({5, 1});
  require_calls(calls, "a1a2n2b2b1", "handler n added during publish 1, before nested publish 2");
}

void resubscribe_in_place() {
  // Unsubscribing and subscribing again in a handler is a new subscription.
  EventBus bus;
  std::string calls;
  Subscription s, tail;
  std::function<void(const Event&)> body = [&](const Event&) {
    calls += 's';
    s = bus.subscribe(2, 1, body);
  };
  s = bus.subscribe(2, 1, body);
  tail = bus.subscribe(2, 1, [&](const Event&) { calls += 't'; });
  bus.publish({2, 0});
  require_calls(calls, "st", "a handler that replaces its own subscription");
  require(bus.subscriber_count(2) == 2, "two handlers must be subscribed after the replacement");
  bus.publish({2, 0});
  require_calls(calls, "stts", "the replacement goes behind older handlers of the same priority");
}

void release_when_idle() {
  EventBus bus;
  bool gone = false;
  Subscription s = bus.subscribe(1, 0, [t = track([&] { gone = true; })](const Event&) {});
  s.reset();
  require(gone, "the handler wasn't destroyed before reset() returned (no publish in progress)");

  gone = false;
  Subscription victim = bus.subscribe(1, 0, [t = track([&] { gone = true; })](const Event&) {});
  Subscription killer = bus.subscribe(1, 9, [&](const Event&) {
    victim.reset();
    require(gone, "a handler that wasn't running outlived reset() during a publish");
  });
  bus.publish({1, 0});
}

void release_after_running() {
  EventBus bus;
  bool gone = false;
  std::string calls;
  Subscription self = bus.subscribe(1, 5, [&, t = track([&] { gone = true; })](const Event&) {
    calls += 's';
    self.reset();
    require(!gone, "a running handler was destroyed by reset()");
  });
  Subscription next = bus.subscribe(1, 1, [&](const Event&) {
    calls += 'n';
    require(gone, "an unsubscribed handler wasn't destroyed before the next handler was called");
  });
  bus.publish({1, 0});
  require_calls(calls, "sn", "self-reset, then the next handler");
}

void release_after_recursive_calls() {
  // The handler is running twice when it is unsubscribed. It must survive the
  // inner return and be destroyed at the outer one.
  EventBus bus;
  bool gone = false;
  std::string calls;
  Subscription self = bus.subscribe(1, 5, [&, t = track([&] { gone = true; }), tag = std::string(100, 'z')](const Event& e) {
    if (e.value == 0) {
      bus.publish({1, 1});
      require(!gone, "a handler was destroyed while an outer call of it was still running");
      calls += tag[99];
    } else {
      self.reset();
    }
  });
  Subscription next = bus.subscribe(1, 1, [&](const Event& e) {
    calls += e.value == 0 ? 'O' : 'I';
    if (e.value == 1) require(!gone, "destroyed at the inner return while the outer call was running");
    if (e.value == 0) require(gone, "not destroyed when its last running call returned");
  });
  bus.publish({1, 0});
  require_calls(calls, "IzO", "recursive publish with a reset in the inner call");
}

void handler_owns_its_neighbours() {
  EventBus bus;
  std::string calls;
  auto next = std::make_shared<Subscription>(), prev = std::make_shared<Subscription>();
  Subscription self;
  *prev = bus.subscribe(1, 9, [&](const Event&) { calls += 'p'; });
  self = bus.subscribe(1, 5, [&, next, prev](const Event&) { calls += 's'; self.reset(); });
  *next = bus.subscribe(1, 3, [&](const Event&) { calls += 'n'; });
  Subscription tail = bus.subscribe(1, 1, [&](const Event&) { calls += 't'; });
  next.reset(); prev.reset();
  bus.publish({1, 0});
  require_calls(calls, "pst", "owner of the next");
  bus.publish({1, 0});
  require_calls(calls, "pstt", "owner of the next, second");
}

void destructor_publishes() {
  EventBus bus;
  std::string calls;
  Subscription self = bus.subscribe(1, 5, [&, t = track([&] { calls += '('; bus.publish({1, 1}); calls += ')'; })](const Event&) { calls += 's'; self.reset(); });
  Subscription tail = bus.subscribe(1, 1, [&](const Event&) { calls += 't'; });
  bus.publish({1, 0});
  require_calls(calls, "s(t)t", "destructor publishes");
}

void handler_owns_subscription() {
  destructor_publishes();
  handler_owns_its_neighbours();
  // Destroying one handler unsubscribes the next, and so on down a chain.
  EventBus bus;
  std::string calls;
  int destroyed = 0;
  auto chain = [&](bus::Topic topic, int length) {
    auto held = std::make_shared<Subscription>();
    for (int i = 0; i < length; ++i) {
      auto owner = std::make_shared<Subscription>();
      *owner = bus.subscribe(topic, i % 3, [&, held, t = track([&] { ++destroyed; })](const Event&) { calls += '.'; });
      held = owner;
    }
    return held;
  };
  auto idle = chain(1, 6);
  idle->reset();
  require(destroyed == 6, "destroying a handler that owns a Subscription must unsubscribe and destroy that one too: " +
                              std::to_string(destroyed) + " of 6 destroyed");
  require(bus.subscriber_count(1) == 0, "handlers left after the chain was unsubscribed");

  destroyed = 0;
  auto busy = chain(2, 6);
  Subscription trigger = bus.subscribe(2, 50, [&](const Event&) {
    calls += 't';
    busy->reset();
    require(destroyed == 6, "the chain wasn't destroyed during the publish");
  });
  Subscription tail = bus.subscribe(2, -1, [&](const Event&) { calls += 'e'; });
  bus.publish({2, 0});
  require_calls(calls, "te", "a handler tears down a chain of handlers");
}

void destroy_bus_in_handler() {
  auto bus = std::make_unique<EventBus>();
  std::string calls;
  bool running_gone = false, other_gone = false;
  std::vector<Subscription> subs;
  subs.push_back(bus->subscribe(1, 5, [&, t = track([&] { running_gone = true; }), tag = std::string(100, 'k')](const Event&) {
    bus.reset();
    require(other_gone, "handlers that weren't running outlived the bus destructor");
    require(!running_gone, "the running handler was destroyed with the bus");
    calls += tag[50];
  }));
  subs.push_back(bus->subscribe(1, 1, [&, t = track([&] { other_gone = true; })](const Event&) { calls += 'x'; }));
  EventBus* raw = bus.get();
  raw->publish({1, 0});
  require_calls(calls, "k", "a handler destroys the bus");
  require(running_gone, "the running handler wasn't destroyed after it returned");
  for (auto& s : subs) require(!s.active(), "active() is true after the bus was destroyed");
}

void destroy_bus_with_owned_subscriptions() {
  for (int shape = 0; shape < 2; ++shape) {
    auto bus = std::make_unique<EventBus>();
    int destroyed = 0;
    for (int i = 0; i < 6; ++i) {
      auto own = std::make_shared<Subscription>();
      auto next = std::make_shared<Subscription>();
      *next = bus->subscribe(1, shape ? 5 : -5, [t = track([&] { ++destroyed; })](const Event&) {});
      *own = bus->subscribe(1, i % 3, [own, next, t = track([&] { ++destroyed; })](const Event&) {});
    }
    bus.reset();
    require(destroyed == 12, "handlers left after the bus was destroyed: " + std::to_string(destroyed));
  }
}

void destroy_bus_in_nested_publish() {
  auto bus = std::make_unique<EventBus>();
  std::string calls;
  std::vector<Subscription> subs;
  subs.push_back(bus->subscribe(1, 5, [&](const Event&) {
    calls += '1';
    EventBus* raw = bus.get();
    raw->publish({2, 0});
    calls += '2';
  }));
  subs.push_back(bus->subscribe(1, 1, [&](const Event&) { calls += 'x'; }));
  subs.push_back(bus->subscribe(2, 5, [&](const Event&) {
    EventBus* raw = bus.get();
    raw->publish({1, 7});
  }));
  subs.push_back(bus->subscribe(2, 1, [&](const Event&) { calls += 'y'; }));
  // Highest priority on topic 1; destroys the bus on the third level.
  subs.push_back(bus->subscribe(1, 9, [&](const Event& e) {
    if (e.value == 7) {
      calls += 'D';
      bus.reset();
    }
  }));
  EventBus* raw = bus.get();
  raw->publish({1, 0});
  require_calls(calls, "1D2", "the bus destroyed three publishes deep");
}

void throw_after_destroying_bus() {
  auto bus = std::make_unique<EventBus>();
  bool gone = false;
  std::string calls;
  Subscription a = bus->subscribe(1, 5, [&, t = track([&] { gone = true; })](const Event&) {
    bus.reset();
    throw std::runtime_error("jam");
  });
  Subscription b = bus->subscribe(1, 1, [&](const Event&) { calls += 'b'; });
  bool caught = false;
  EventBus* raw = bus.get();
  try { raw->publish({1, 0}); } catch (const std::runtime_error&) { caught = true; }
  require(caught && calls.empty() && gone, "throw after destroying the bus");
}

void subscription_outlives_bus() {
  Subscription s, moved;
  {
    EventBus bus;
    s = bus.subscribe(1, 0, [](const Event&) {});
    require(s.active(), "a new subscription must be active");
  }
  require(!s.active(), "active() is true after the bus was destroyed");
  moved = std::move(s);
  require(!moved.active(), "a moved subscription is active after the bus was destroyed");
  moved.reset();
}

void handler_catches_nested_exception() {
  EventBus bus;
  std::string calls;
  Subscription o = bus.subscribe(1, 5, [&](const Event&) { try { bus.publish({2, 0}); } catch (int) { calls += 'c'; } });
  Subscription o2 = bus.subscribe(1, 1, [&](const Event&) { calls += 'o'; });
  Subscription t = bus.subscribe(2, 5, [&](const Event&) { throw 1; });
  Subscription t2 = bus.subscribe(2, 1, [&](const Event&) { calls += 'x'; });
  bus.publish({1, 0});
  require_calls(calls, "co", "a handler catches the nested exception");
}

void exception_leaves_bus_usable() {
  handler_catches_nested_exception();
  EventBus bus;
  std::string calls;
  bool gone = false;
  bool armed = true;
  Subscription a = bus.subscribe(1, 5, [&](const Event&) {
    calls += 'a';
    if (armed) bus.publish({2, 0});
  });
  Subscription thrower = bus.subscribe(2, 5, [&, t = track([&] { gone = true; })](const Event&) {
    calls += 't';
    thrower.reset();
    throw std::runtime_error("jam");
  });
  Subscription skipped = bus.subscribe(2, 1, [&](const Event&) { calls += 's'; });
  Subscription b = bus.subscribe(1, 1, [&](const Event&) { calls += 'b'; });
  bool caught = false;
  try {
    bus.publish({1, 0});
  } catch (const std::runtime_error& e) {
    caught = std::string(e.what()) == "jam";
  }
  require(caught, "the handler's exception must leave publish() unchanged");
  require_calls(calls, "at", "a nested handler throws");
  require(gone, "a handler that reset itself and then threw wasn't destroyed");

  // Everything still works, including prompt release on both topics.
  armed = false;
  calls.clear();
  bus.publish({2, 0});
  bus.publish({1, 0});
  require_calls(calls, "sab", "publishes after the exception");
  bool late = false;
  Subscription extra = bus.subscribe(1, 3, [&, t = track([&] { late = true; })](const Event&) { calls += 'e'; });
  calls.clear();
  bus.publish({1, 0});
  require_calls(calls, "aeb", "a handler added after the exception");
  extra.reset();
  require(late, "a handler wasn't released by reset() after an earlier exception");
  // A handler that threw without unsubscribing isn't running any more.
  bool thrower2_gone = false;
  Subscription thrower2 = bus.subscribe(3, 0, [t = track([&] { thrower2_gone = true; })](const Event&) { throw 7; });
  try {
    bus.publish({3, 0});
  } catch (int) {
  }
  Subscription killer = bus.subscribe(3, 9, [&](const Event&) {
    thrower2.reset();
    require(thrower2_gone, "a handler that threw earlier wasn't destroyed by reset()");
  });
  bus.publish({3, 0});
  require(thrower2_gone, "the handler that resets the earlier thrower wasn't called");
}

void no_allocation_with_many_handlers_and_levels() {
  EventBus bus;
  std::vector<Subscription> subs;
  long calls = 0;
  for (int i = 0; i < 300; ++i) subs.push_back(bus.subscribe(1, i % 7, [&, i](const Event& e) {
    ++calls;
    if (e.value > 0 && i == 6) bus.publish({1, e.value - 1});
  }));
  const long before = g_allocations;
  bus.publish({1, 100});
  const long made = g_allocations - before;
  require(calls == 300 * 101, "101 nested publishes to 300 handlers called " + std::to_string(calls) + " handlers");
  if (made != 0) fail("101 nested publishes to 300 handlers allocated " + std::to_string(made) + " times");
}

void publish_does_not_allocate() {
  no_allocation_with_many_handlers_and_levels();
  EventBus bus;
  std::vector<Subscription> subs;
  long calls = 0;
  for (int i = 0; i < 50; ++i) {
    subs.push_back(bus.subscribe(1, i % 7, [&](const Event& e) {
      ++calls;
      if (e.value > 0 && calls % 13 == 0) bus.publish({1, e.value - 1});
    }));
  }
  for (int round = 0; round < 3; ++round) {
    const long before = g_allocations;
    bus.publish({1, round});
    bus.publish({99, 0});
    const long made = g_allocations - before;  // before the message below allocates
    if (made != 0) fail("publish() allocated " + std::to_string(made) + " times (round " + std::to_string(round) + ")");
  }
  // Also when a handler unsubscribes during the publish. Only publish() itself
  // must not allocate, so what reset() allocates isn't counted.
  long in_reset = 0;
  Subscription once = bus.subscribe(1, 100, [&](const Event&) {
    const long start = g_allocations;
    once.reset();
    in_reset = g_allocations - start;
  });
  const long before = g_allocations;
  bus.publish({1, 0});
  const long made = g_allocations - before - in_reset;
  if (made != 0) fail("a publish in which a handler unsubscribes itself allocated " + std::to_string(made) + " times");
}

void alarm_panel_unchanged() {
  EventBus bus;
  bus::AlarmPanel panel(bus, 8);
  Subscription muter = bus.subscribe(8, 20, [&](const Event& e) {
    if (e.value == 99) panel.mute();
  });
  bus.publish({8, 12});
  bus.publish({8, 99});
  bus.publish({8, 13});
  require(panel.shown().size() == 1 && panel.shown()[0] == 12, "AlarmPanel::mute() from a handler must stop it at once");
  require(!panel.listening(), "a muted panel is still listening");
}

// Random scripts of nested operations, compared with a simple model.
void random_scripts() {
  for (unsigned seed = 1; seed <= 400; ++seed) {
    std::mt19937 rng(seed * 7919u);
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    struct ModelSub {
      int key;
      int topic;
      int priority;
      bool live;
      int running;
      bool destroyed;
    };
    std::vector<ModelSub> model;  // in subscription order
    std::map<int, Subscription> tokens;
    EventBus bus;
    int depth = 0, budget = 120;
    // Per active publish: the calls it still has to make, as the model sees them.
    struct Frame {
      std::vector<int> order;
      std::size_t next = 0;
    };
    std::vector<Frame> frames;
    const std::string where = "seed " + std::to_string(seed) + ": ";

    std::function<void()> act;
    std::function<void(int)> publish;
    auto expected_destroyed = [&] {
      for (const auto& m : model) {
        const bool want = !m.live && m.running == 0;
        if (m.destroyed != want) {
          fail(where + "handler " + std::to_string(m.key) + (want ? " wasn't destroyed in time" : " was destroyed too early"));
        }
      }
    };
    auto next_expected = [&](Frame& f) -> int {
      while (f.next < f.order.size() && !model[static_cast<std::size_t>(f.order[f.next])].live) ++f.next;
      return f.next < f.order.size() ? f.order[f.next] : -1;
    };
    auto add = [&] {
      const int key = static_cast<int>(model.size());
      const int topic = pick(2), priority = pick(3);
      model.push_back({key, topic, priority, true, 0, false});
      tokens[key] = bus.subscribe(static_cast<bus::Topic>(topic), priority,
                                  [&, key, t = track([&, key] { model[static_cast<std::size_t>(key)].destroyed = true; })](const Event&) {
        Frame& f = frames.back();
        const int want = next_expected(f);
        if (want != key) fail(where + "called handler " + std::to_string(key) + ", expected " + std::to_string(want));
        ++f.next;
        expected_destroyed();
        ++model[static_cast<std::size_t>(key)].running;
        const int n = pick(3);
        for (int i = 0; i < n; ++i) act();
        --model[static_cast<std::size_t>(key)].running;
      });
    };
    auto drop = [&] {
      if (model.empty()) return;
      const int key = pick(static_cast<int>(model.size()));
      model[static_cast<std::size_t>(key)].live = false;
      tokens[key].reset();
      expected_destroyed();
    };
    publish = [&](int topic) {
      Frame f;
      for (int p = 2; p >= 0; --p) {
        for (const auto& m : model) {
          if (m.live && m.topic == topic && m.priority == p) f.order.push_back(m.key);
        }
      }
      frames.push_back(std::move(f));
      ++depth;
      bus.publish({static_cast<bus::Topic>(topic), 0});
      --depth;
      const int left = next_expected(frames.back());
      if (left != -1) fail(where + "publish returned without calling handler " + std::to_string(left));
      frames.pop_back();
    };
    act = [&] {
      if (--budget < 0) return;
      const int what = pick(10);
      if (what < 3) add();
      else if (what < 6) drop();
      else if (depth < 5) publish(pick(2));
      std::size_t live[2] = {0, 0};
      for (const auto& m : model) live[m.topic] += m.live ? 1u : 0u;
      for (int t = 0; t < 2; ++t) {
        if (bus.subscriber_count(static_cast<bus::Topic>(t)) != live[t]) fail(where + "subscriber_count() is wrong");
      }
    };
    for (int i = 0; i < 5; ++i) add();
    while (budget > 0) {
      act();
      expected_destroyed();
    }
    for (auto& m : model) m.live = false;
    tokens.clear();
    expected_destroyed();
  }
}

const std::vector<std::pair<std::string, void (*)()>> kChecks = {
    {"self_reset", self_reset},
    {"reset_other_during_publish", reset_other_during_publish},
    {"reset_from_nested_publish", reset_from_nested_publish},
    {"subscribe_during_publish", subscribe_during_publish},
    {"new_handler_gets_nested_publish", new_handler_gets_nested_publish},
    {"resubscribe_in_place", resubscribe_in_place},
    {"release_when_idle", release_when_idle},
    {"release_after_running", release_after_running},
    {"release_after_recursive_calls", release_after_recursive_calls},
    {"handler_owns_subscription", handler_owns_subscription},
    {"destroy_bus_in_handler", destroy_bus_in_handler},
    {"destroy_bus_in_nested_publish", destroy_bus_in_nested_publish},
    {"destroy_bus_with_owned_subscriptions", destroy_bus_with_owned_subscriptions},
    {"throw_after_destroying_bus", throw_after_destroying_bus},
    {"subscription_outlives_bus", subscription_outlives_bus},
    {"exception_leaves_bus_usable", exception_leaves_bus_usable},
    {"publish_does_not_allocate", publish_does_not_allocate},
    {"alarm_panel_unchanged", alarm_panel_unchanged},
    {"random_scripts", random_scripts},
};

}  // namespace

int main(int argc, char** argv) {
  const std::string arg = argc > 1 ? argv[1] : "--list";
  for (const auto& [name, run] : kChecks) {
    if (arg == "--list") {
      std::puts(name.c_str());
    } else if (arg == name) {
      run();
      std::puts("PASS");
      return 0;
    }
  }
  return arg == "--list" ? 0 : 2;
}
