#pragma once

#include <chrono>

namespace lift {

// All time in lift code comes from an injected Clock, so tests can control it.
class Clock {
 public:
  using time_point = std::chrono::steady_clock::time_point;

  virtual ~Clock() = default;
  virtual time_point now() const = 0;
};

// The clock used on the machine.
class SteadyClock final : public Clock {
 public:
  time_point now() const override { return std::chrono::steady_clock::now(); }
};

}  // namespace lift
