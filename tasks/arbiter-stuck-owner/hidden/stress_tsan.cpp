// Concurrency stress test for LIFT-214, built with ThreadSanitizer.
// Prints PASS, or FAIL <reason>. A data race makes ThreadSanitizer exit with
// the code set in TSAN_OPTIONS.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>
#include <vector>

#include "lift/arbiter.hpp"

using namespace std::chrono_literals;

namespace {

class QuietFaults final : public lift::FaultLog {
 public:
  void raise(std::string_view, std::string_view) override { raised.fetch_add(1); }
  std::atomic<int> raised{0};
};

// Mutual exclusion and memory ordering: the plain `shared` counter is only
// touched while holding the lift, so the arbiter must order the accesses.
bool phase_exclusion() {
  lift::SteadyClock clock;
  QuietFaults faults;
  lift::LiftArbiter arbiter(clock, faults, 10s);
  constexpr int kStackers = 6, kCycles = 300;
  long shared = 0;
  std::atomic<int> inside{0};
  std::atomic<bool> bad{false}, stop{false};

  std::thread observer([&] {
    while (!stop) {
      (void)arbiter.holder();
      (void)arbiter.waiting();
      arbiter.poll();
    }
  });
  std::vector<std::thread> stackers;
  for (int s = 1; s <= kStackers; ++s) {
    stackers.emplace_back([&, s] {
      const auto id = static_cast<lift::StackerId>(s);
      for (int i = 0; i < kCycles; ++i) {
        arbiter.claim(id);
        if (inside.fetch_add(1) != 0) bad = true;
        ++shared;
        if (!arbiter.heartbeat(id)) bad = true;
        inside.fetch_sub(1);
        if (!arbiter.release(id)) bad = true;
      }
    });
  }
  for (auto& t : stackers) t.join();
  stop = true;
  observer.join();
  if (bad || shared != kStackers * kCycles) {
    std::puts("FAIL stackers overlapped on the lift or a holder's heartbeat/release failed");
    return false;
  }
  return true;
}

// Recovery under load: a stacker dies holding the lift; the rest must finish.
bool phase_recovery() {
  lift::SteadyClock clock;
  QuietFaults faults;
  lift::LiftArbiter arbiter(clock, faults, 20ms);
  arbiter.claim(99);  // never released
  std::atomic<bool> stop{false};
  std::thread poller([&] {
    while (!stop) {
      arbiter.poll();
      std::this_thread::sleep_for(1ms);
    }
  });
  std::vector<std::thread> stackers;
  for (int s = 1; s <= 3; ++s) {
    stackers.emplace_back([&, s] {
      const auto id = static_cast<lift::StackerId>(s);
      for (int i = 0; i < 50; ++i) {
        arbiter.claim(id);
        (void)arbiter.heartbeat(id);
        (void)arbiter.release(id);  // may be false if the lease ran out
      }
    });
  }
  for (auto& t : stackers) t.join();
  stop = true;
  poller.join();
  if (faults.raised.load() < 1) {
    std::puts("FAIL the dead stacker's lease never expired");
    return false;
  }
  return true;
}

}  // namespace

int main() {
  if (!phase_exclusion()) return 1;
  if (!phase_recovery()) return 1;
  std::puts("PASS");
  return 0;
}
