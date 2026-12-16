#pragma once

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>

#include "lift/clock.hpp"
#include "lift/fault_log.hpp"

namespace lift {

using StackerId = unsigned int;

// Arbitrates the single lift shared by the tray stackers.
//
// A stacker calls claim() before it moves a tray onto the lift and release()
// once the tray is off it again. Only one stacker may hold the lift at a time.
class LiftArbiter {
 public:
  LiftArbiter(const Clock& clock, FaultLog& faults);

  // Blocks until the lift is granted to `id`.
  void claim(StackerId id);

  // Gives the lift back. Must be called by the stacker that holds it.
  void release(StackerId id);

  // The stacker that holds the lift, if any.
  std::optional<StackerId> holder() const;

  // Number of stackers blocked in claim().
  std::size_t waiting() const;

 private:
  const Clock& clock_;
  FaultLog& faults_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::optional<StackerId> holder_;
  std::size_t waiting_ = 0;
};

}  // namespace lift
