#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "lift/clock.hpp"
#include "lift/fault_log.hpp"

namespace lift {

using StackerId = unsigned int;

// Arbitrates the single lift shared by the tray stackers.
//
// A stacker calls claim() before it moves a tray onto the lift and release()
// once the tray is off it again. Only one stacker may hold the lift at a time.
// Stackers get the lift in the order their claim() calls started. The holder
// keeps the lift by calling heartbeat() within each lease; poll(), called by
// the control loop, takes the lift from a holder whose lease has run out.
class LiftArbiter {
 public:
  LiftArbiter(const Clock& clock, FaultLog& faults,
              std::chrono::milliseconds lease = std::chrono::seconds(2));

  // Blocks until the lift is granted to `id`. Returns immediately if `id`
  // already holds the lift.
  void claim(StackerId id);

  // Restarts the lease. Returns false if `id` doesn't hold the lift.
  bool heartbeat(StackerId id);

  // Gives the lift back and grants it to the next waiting stacker. Returns
  // false, and changes nothing, if `id` doesn't hold the lift; raises
  // LIFT_STALE_RELEASE if `id` lost the lift through lease expiry.
  bool release(StackerId id);

  // Takes the lift from a holder whose lease has run out (LIFT_LEASE_EXPIRED)
  // and grants it to the next waiting stacker. Never blocks on the lift.
  void poll();

  // The stacker that holds the lift, if any.
  std::optional<StackerId> holder() const;

  // Number of stackers blocked in claim().
  std::size_t waiting() const;

 private:
  struct Waiter {
    std::uint64_t ticket;
    StackerId id;
    Clock::time_point requested;
  };
  struct Fault {
    std::string code;
    std::string message;
  };

  // Grants the lift to the first waiter, or frees it. Caller holds mutex_.
  void grant_next_locked();
  void raise_all(const std::vector<Fault>& faults);

  const Clock& clock_;
  FaultLog& faults_;
  const std::chrono::milliseconds lease_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::optional<StackerId> holder_;
  // Tickets are granted in claim order, so a waiter has been granted the lift
  // once last_granted_ reaches its ticket, even if the lift has moved on since.
  std::uint64_t last_granted_ = 0;
  std::uint64_t next_ticket_ = 1;
  Clock::time_point lease_start_{};
  std::deque<Waiter> queue_;
  std::set<StackerId> expired_;  // lost the lift to expiry, not re-claimed since
};

}  // namespace lift
