#include "lift/arbiter.hpp"

namespace lift {

LiftArbiter::LiftArbiter(const Clock& clock, FaultLog& faults)
    : clock_(clock), faults_(faults) {}

void LiftArbiter::claim(StackerId id) {
  std::unique_lock lock(mutex_);
  ++waiting_;
  cv_.wait(lock, [&] { return !holder_.has_value(); });
  --waiting_;
  holder_ = id;
}

void LiftArbiter::release(StackerId id) {
  {
    std::lock_guard lock(mutex_);
    (void)id;  // TODO(LIFT-187): check that the caller holds the lift.
    holder_.reset();
  }
  cv_.notify_one();
}

std::optional<StackerId> LiftArbiter::holder() const {
  std::lock_guard lock(mutex_);
  return holder_;
}

std::size_t LiftArbiter::waiting() const {
  std::lock_guard lock(mutex_);
  return waiting_;
}

}  // namespace lift
