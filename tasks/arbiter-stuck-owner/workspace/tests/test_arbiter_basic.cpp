// Basic single-threaded checks. Run with ctest.
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>

#include "lift/arbiter.hpp"
#include "lift/stacker.hpp"

namespace {

struct NullFaults : lift::FaultLog {
  void raise(std::string_view, std::string_view) override {}
};

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  lift::SteadyClock clock;
  NullFaults faults;
  lift::LiftArbiter arbiter(clock, faults);

  expect(!arbiter.holder().has_value(), "lift starts free");
  arbiter.claim(1);
  expect(arbiter.holder() == 1u, "stacker 1 holds the lift after claim");
  arbiter.release(1);
  expect(!arbiter.holder().has_value(), "lift is free after release");

  lift::Stacker a(1, arbiter);
  lift::Stacker b(2, arbiter);
  int moves = 0;
  std::thread ta([&] { a.transfer_tray([&] { ++moves; }); });
  ta.join();
  b.transfer_tray([&] { ++moves; });
  expect(moves == 2, "both stackers moved a tray");
  expect(!arbiter.holder().has_value(), "lift is free after both transfers");

  if (failures == 0) std::puts("all basic checks passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
