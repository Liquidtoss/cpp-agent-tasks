// Hidden checks for LIFT-214. Each check runs in its own process:
//   test_hidden --list      prints the check names, one per line
//   test_hidden <check>     prints PASS, or FAIL <reason>; exit code 0 or 1
// A failed check exits at once (std::_Exit), so blocked stacker threads
// never outlive the arbiter they wait on.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "lift/arbiter.hpp"
#include "lift/stacker.hpp"

using namespace std::chrono_literals;
using lift::LiftArbiter;
using lift::StackerId;

namespace {

[[noreturn]] void fail(const std::string& why) {
  std::printf("FAIL %s\n", why.c_str());
  std::fflush(stdout);
  std::_Exit(1);
}

void require(bool ok, const std::string& why) {
  if (!ok) fail(why);
}

class FakeClock final : public lift::Clock {
 public:
  time_point now() const override {
    std::lock_guard lock(mutex_);
    return now_;
  }
  void advance(std::chrono::milliseconds d) {
    std::lock_guard lock(mutex_);
    now_ += d;
  }

 private:
  mutable std::mutex mutex_;
  time_point now_{std::chrono::hours(1000)};
};

struct RecordedFault {
  std::string code;
  std::string message;
};

class RecordingFaults final : public lift::FaultLog {
 public:
  void raise(std::string_view code, std::string_view message) override {
    std::lock_guard lock(mutex_);
    faults_.push_back({std::string(code), std::string(message)});
  }
  std::vector<RecordedFault> all() const {
    std::lock_guard lock(mutex_);
    return faults_;
  }
  int count(std::string_view code) const {
    int n = 0;
    for (const auto& f : all()) n += f.code == code ? 1 : 0;
    return n;
  }

 private:
  mutable std::mutex mutex_;
  std::vector<RecordedFault> faults_;
};

// Calls back into the arbiter from raise(), as CONTRIBUTING.md warns it may.
class ReentrantFaults final : public lift::FaultLog {
 public:
  void raise(std::string_view, std::string_view) override {
    if (arbiter != nullptr) {
      (void)arbiter->holder();
      (void)arbiter->waiting();
    }
    ++raised;
  }
  LiftArbiter* arbiter = nullptr;
  std::atomic<int> raised{0};
};

// Real-time polling used only by the test itself.
bool eventually(const std::function<bool()>& pred,
                std::chrono::milliseconds limit = 5000ms) {
  const auto end = std::chrono::steady_clock::now() + limit;
  while (std::chrono::steady_clock::now() < end) {
    if (pred()) return true;
    std::this_thread::sleep_for(1ms);
  }
  return pred();
}

// A stacker calling claim() on its own thread.
class Claimer {
 public:
  Claimer(LiftArbiter& arbiter, StackerId id)
      : thread_([this, &arbiter, id] {
          arbiter.claim(id);
          done_ = true;
        }) {}
  ~Claimer() {
    if (thread_.joinable()) thread_.join();
  }
  bool done() const { return done_; }

 private:
  std::atomic<bool> done_{false};
  std::thread thread_;
};

bool holder_is(const LiftArbiter& a, StackerId id) { return a.holder() == id; }

std::string ids(const std::vector<StackerId>& v) {
  std::string s;
  for (StackerId id : v) s += (s.empty() ? "" : ",") + std::to_string(id);
  return "[" + s + "]";
}

void wait_for_waiting(const LiftArbiter& a, std::size_t n) {
  require(eventually([&] { return a.waiting() == n; }),
          "waiting() should reach " + std::to_string(n) + " but is " +
              std::to_string(a.waiting()));
}

// ---- checks ---------------------------------------------------------------

void fifo_order() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 10s);
  a.claim(1);
  std::map<StackerId, std::unique_ptr<Claimer>> claimers;
  for (StackerId id : {2u, 3u, 4u, 5u}) {
    claimers[id] = std::make_unique<Claimer>(a, id);
    wait_for_waiting(a, claimers.size());
  }
  std::vector<StackerId> order;
  StackerId current = 1;
  for (int i = 0; i < 4; ++i) {
    require(a.release(current), "release() by the holder should return true");
    require(eventually([&] {
              auto h = a.holder();
              return h.has_value() && *h != current;
            }),
            "after a release the lift should go to a waiting stacker");
    current = *a.holder();
    order.push_back(current);
    require(claimers.count(current) == 1, "the lift went to an unknown stacker");
    require(eventually([&] { return claimers[current]->done(); }),
            "claim() should return once the lift is granted to that stacker");
  }
  require(order == std::vector<StackerId>{2, 3, 4, 5},
          "waiting stackers should get the lift in claim order; got " + ids(order));
  require(a.release(5), "release() by the last holder should return true");
}

void reclaim_by_holder() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 10s);
  a.claim(1);
  Claimer again(a, 1);
  require(eventually([&] { return again.done(); }, 2000ms),
          "claim() by the stacker that holds the lift should return immediately");
  require(holder_is(a, 1), "the holder should keep the lift after claiming again");
  require(a.waiting() == 0, "a re-claim by the holder shouldn't count as waiting");
}

void heartbeat_extends() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  clock.advance(1500ms);
  require(a.heartbeat(1), "heartbeat() by the holder should return true");
  clock.advance(1500ms);
  a.poll();
  require(holder_is(a, 1), "a heartbeat should restart the lease");
  require(faults.all().empty(), "no fault should be raised while the lease is valid");
}

void lease_exact_boundary() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  clock.advance(2000ms);
  a.poll();
  require(holder_is(a, 1), "exactly `lease` after the grant the lease is still valid");
  require(faults.all().empty(), "no fault at exactly `lease`");
  clock.advance(1ms);
  a.poll();
  require(!a.holder().has_value(), "past the lease poll() should take the lift away");
  require(faults.count("LIFT_LEASE_EXPIRED") == 1,
          "poll() should raise LIFT_LEASE_EXPIRED once when the lease runs out");
}

void expiry_grants_next_waiter() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(7);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  clock.advance(2001ms);
  a.poll();
  require(eventually([&] { return holder_is(a, 2) && next.done(); }),
          "after the lease runs out the next waiting stacker should get the lift");
  const auto all = faults.all();
  require(all.size() == 1 && all[0].code == "LIFT_LEASE_EXPIRED",
          "expected exactly one LIFT_LEASE_EXPIRED fault");
  require(all[0].message.find('7') != std::string::npos,
          "the LIFT_LEASE_EXPIRED message should name the stacker (7); got \"" +
              all[0].message + "\"");
  require(a.release(2), "the new holder should be able to release");
}

void expiry_no_waiters() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  clock.advance(2001ms);
  a.poll();
  require(!a.holder().has_value(), "an expired lift with no waiters should be free");
  a.poll();
  require(faults.count("LIFT_LEASE_EXPIRED") == 1,
          "a free lift shouldn't raise LIFT_LEASE_EXPIRED again");
  Claimer other(a, 2);
  require(eventually([&] { return other.done() && holder_is(a, 2); }),
          "after expiry the lift should be free to claim");
}

void stale_release_rejected() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  clock.advance(2001ms);
  a.poll();
  require(eventually([&] { return holder_is(a, 2) && next.done(); }),
          "stacker 2 should get the lift after stacker 1's lease runs out");
  require(!a.release(1), "release() by a stacker that lost the lift should return false");
  require(holder_is(a, 2), "a stale release must not take the lift from the new holder");
  require(faults.count("LIFT_STALE_RELEASE") == 1,
          "a stale release should raise LIFT_STALE_RELEASE");
  require(a.release(2), "the new holder should still be able to release");
}

void release_by_non_holder() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  require(!a.release(2), "release() by a stacker that never held the lift should return false");
  require(holder_is(a, 1), "a release by another stacker must not free the lift");
  require(faults.all().empty(),
          "no fault for a stacker that never lost the lift to expiry");
}

void release_grants_next() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  require(a.release(1), "release() by the holder should return true");
  require(eventually([&] { return holder_is(a, 2) && next.done(); }),
          "release() should grant the lift to the waiting stacker");
  require(a.waiting() == 0, "no stacker should still be waiting");
}

void heartbeat_non_holder() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  require(!a.heartbeat(1), "heartbeat() with no holder should return false");
  a.claim(1);
  require(!a.heartbeat(2), "heartbeat() by a non-holder should return false");
  require(a.heartbeat(1), "heartbeat() by the holder should return true");
}

void lease_restarts_on_grant() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  clock.advance(1900ms);
  require(a.release(1), "release() by the holder should return true");
  require(eventually([&] { return holder_is(a, 2) && next.done(); }),
          "stacker 2 should get the lift");
  clock.advance(1900ms);
  a.poll();
  require(holder_is(a, 2),
          "the lease should start when the lift is granted, not when claim() was called");
  clock.advance(101ms);
  a.poll();
  require(!a.holder().has_value(), "the lease should run out `lease` after the grant");
}

void reentrant_fault_log() {
  FakeClock clock;
  ReentrantFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  faults.arbiter = &a;
  a.claim(1);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  clock.advance(2001ms);
  a.poll();  // deadlocks if raise() is called under the arbiter's lock
  require(eventually([&] { return holder_is(a, 2) && next.done(); }),
          "stacker 2 should get the lift after expiry");
  require(!a.release(1), "a stale release should return false");
  require(faults.raised == 2, "expected a lease-expired and a stale-release fault");
  require(a.release(2), "the holder should be able to release");
}

void poll_does_not_block() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.poll();  // no holder
  a.claim(1);
  Claimer next(a, 2);
  wait_for_waiting(a, 1);
  std::atomic<bool> polled{false};
  std::thread poller([&] {
    a.poll();
    polled = true;
  });
  const bool returned = eventually([&] { return polled.load(); }, 2000ms);
  if (!returned) fail("poll() blocked while the lift was held and a stacker was waiting");
  poller.join();
  require(holder_is(a, 1), "poll() before the lease runs out shouldn't change the holder");
  require(a.release(1), "release() by the holder should return true");
}

void stale_flag_cleared_after_reclaim() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults, 2000ms);
  a.claim(1);
  clock.advance(2001ms);
  a.poll();
  a.claim(1);
  require(holder_is(a, 1), "stacker 1 should get the free lift again");
  require(a.release(1), "release() after re-claiming should return true");
  require(!a.release(1), "a second release() should return false");
  require(faults.count("LIFT_STALE_RELEASE") == 0,
          "after claiming again, a stacker's extra release isn't a stale release");
}

void default_lease_two_seconds() {
  FakeClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults);
  a.claim(1);
  clock.advance(2000ms);
  a.poll();
  require(holder_is(a, 1), "the default lease should be 2 s (still valid at 2 s)");
  clock.advance(1ms);
  a.poll();
  require(!a.holder().has_value(), "the default lease should be 2 s (expired after 2 s)");
}

void stacker_transfer() {
  lift::SteadyClock clock;
  RecordingFaults faults;
  LiftArbiter a(clock, faults);
  lift::Stacker s1(1, a), s2(2, a), s3(3, a);
  std::atomic<int> inside{0}, moves{0};
  std::atomic<bool> overlap{false};
  auto move = [&] {
    if (inside.fetch_add(1) != 0) overlap = true;
    moves.fetch_add(1);
    inside.fetch_sub(1);
  };
  std::vector<std::thread> threads;
  for (lift::Stacker* s : {&s1, &s2, &s3})
    threads.emplace_back([s, &move] {
      for (int i = 0; i < 100; ++i) s->transfer_tray(move);
    });
  for (auto& t : threads) t.join();
  require(!overlap, "two stackers used the lift at the same time");
  require(moves == 300, "every tray transfer should complete");
  require(!a.holder().has_value(), "the lift should be free at the end");
}

void slow_waiter_loses_grant() {
  // A stacker is granted the lift but its lease runs out before its thread
  // wakes. The ticket doesn't say whether its claim() then returns or waits
  // for the lift again; either is accepted. It must not block forever.
  // Thread timing varies, so the scenario runs many times.
  for (int round = 0; round < 50; ++round) {
    FakeClock clock;
    RecordingFaults faults;
    LiftArbiter a(clock, faults, 2000ms);
    a.claim(1);
    Claimer second(a, 2);
    wait_for_waiting(a, 1);
    Claimer third(a, 3);
    wait_for_waiting(a, 2);
    require(a.release(1), "release() by the holder should return true");  // grants 2
    clock.advance(2001ms);
    a.poll();  // 2's lease runs out, often before its thread has woken
    require(eventually([&] { return holder_is(a, 3) && third.done(); }),
            "after stacker 2's lease runs out, stacker 3 should get the lift");
    require(a.release(3), "stacker 3 should be able to release");
    require(eventually([&] { return second.done(); }),
            "round " + std::to_string(round) +
                ": stacker 2's claim() never returned after it was granted the lift "
                "and lost it to lease expiry");
    if (a.holder() == 2u) (void)a.release(2);
  }
}

const std::map<std::string, void (*)()>& checks() {
  static const std::map<std::string, void (*)()> all = {
      {"fifo_order", fifo_order},
      {"reclaim_by_holder", reclaim_by_holder},
      {"heartbeat_extends", heartbeat_extends},
      {"lease_exact_boundary", lease_exact_boundary},
      {"expiry_grants_next_waiter", expiry_grants_next_waiter},
      {"expiry_no_waiters", expiry_no_waiters},
      {"stale_release_rejected", stale_release_rejected},
      {"release_by_non_holder", release_by_non_holder},
      {"release_grants_next", release_grants_next},
      {"heartbeat_non_holder", heartbeat_non_holder},
      {"lease_restarts_on_grant", lease_restarts_on_grant},
      {"reentrant_fault_log", reentrant_fault_log},
      {"poll_does_not_block", poll_does_not_block},
      {"stale_flag_cleared_after_reclaim", stale_flag_cleared_after_reclaim},
      {"default_lease_two_seconds", default_lease_two_seconds},
      {"stacker_transfer", stacker_transfer},
      {"slow_waiter_loses_grant", slow_waiter_loses_grant},
  };
  return all;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--list") {
    for (const auto& [name, fn] : checks()) std::puts(name.c_str());
    return 0;
  }
  if (argc != 2 || checks().count(argv[1]) == 0) {
    std::fprintf(stderr, "usage: %s --list | <check>\n", argv[0]);
    return 2;
  }
  checks().at(argv[1])();
  std::puts("PASS");
  return 0;
}
