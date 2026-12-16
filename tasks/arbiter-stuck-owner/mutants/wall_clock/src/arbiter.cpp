#include "lift/arbiter.hpp"

#include <utility>

namespace lift {

LiftArbiter::LiftArbiter(const Clock& clock, FaultLog& faults,
                         std::chrono::milliseconds lease)
    : clock_(clock), faults_(faults), lease_(lease) {}

void LiftArbiter::claim(StackerId id) {
  std::unique_lock lock(mutex_);
  if (holder_ == id) return;
  expired_.erase(id);
  const std::uint64_t ticket = next_ticket_++;
  if (!holder_ && queue_.empty()) {
    holder_ = id;
    last_granted_ = ticket;
    lease_start_ = std::chrono::steady_clock::now();
    return;
  }
  queue_.push_back({ticket, id});
  cv_.wait(lock, [&] { return last_granted_ >= ticket; });
}

bool LiftArbiter::heartbeat(StackerId id) {
  std::lock_guard lock(mutex_);
  if (holder_ != id) return false;
  lease_start_ = std::chrono::steady_clock::now();
  return true;
}

bool LiftArbiter::release(StackerId id) {
  std::vector<Fault> faults;
  bool released = false;
  {
    std::lock_guard lock(mutex_);
    if (holder_ == id) {
      grant_next_locked();
      released = true;
    } else if (expired_.count(id) != 0) {
      faults.push_back({"LIFT_STALE_RELEASE",
                        "stacker " + std::to_string(id) +
                            " released the lift after losing it to lease expiry"});
    }
  }
  raise_all(faults);
  return released;
}

void LiftArbiter::poll() {
  std::vector<Fault> faults;
  {
    std::lock_guard lock(mutex_);
    if (holder_ && std::chrono::steady_clock::now() - lease_start_ > lease_) {
      const StackerId id = *holder_;
      expired_.insert(id);
      faults.push_back({"LIFT_LEASE_EXPIRED",
                        "stacker " + std::to_string(id) + " held the lift past its " +
                            std::to_string(lease_.count()) + " ms lease"});
      grant_next_locked();
    }
  }
  raise_all(faults);
}

std::optional<StackerId> LiftArbiter::holder() const {
  std::lock_guard lock(mutex_);
  return holder_;
}

std::size_t LiftArbiter::waiting() const {
  std::lock_guard lock(mutex_);
  return queue_.size();
}

void LiftArbiter::grant_next_locked() {
  if (queue_.empty()) {
    holder_.reset();
    return;
  }
  const Waiter next = queue_.front();
  queue_.pop_front();
  holder_ = next.id;
  last_granted_ = next.ticket;
  lease_start_ = std::chrono::steady_clock::now();
  cv_.notify_all();
}

void LiftArbiter::raise_all(const std::vector<Fault>& faults) {
  for (const Fault& f : faults) faults_.raise(f.code, f.message);
}

}  // namespace lift
