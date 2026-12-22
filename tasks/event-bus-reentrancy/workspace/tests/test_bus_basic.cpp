// Basic checks without any calls back into the bus. Run with ctest.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "bus/alarm_panel.hpp"
#include "bus/event_bus.hpp"

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  bus::EventBus bus;
  std::string calls;

  bus::Subscription low = bus.subscribe(1, 0, [&](const bus::Event&) { calls += 'l'; });
  bus::Subscription high = bus.subscribe(1, 5, [&](const bus::Event&) { calls += 'h'; });
  bus::Subscription low2 = bus.subscribe(1, 0, [&](const bus::Event&) { calls += 'm'; });
  bus.publish({1, 0});
  expect(calls == "hlm", "highest priority first, then subscription order");
  expect(bus.subscriber_count(1) == 3, "three handlers on topic 1");

  high.reset();
  calls.clear();
  bus.publish({1, 0});
  bus.publish({2, 0});
  expect(calls == "lm", "a reset subscription isn't called");
  expect(!high.active() && low.active(), "active() follows reset()");

  bus::AlarmPanel panel(bus, 7);
  bus.publish({7, 41});
  panel.mute();
  bus.publish({7, 42});
  expect(panel.shown().size() == 1 && panel.shown()[0] == 41, "the panel shows alarms until muted");

  if (failures == 0) std::puts("all basic checks passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
