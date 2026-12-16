#pragma once

#include <string_view>

namespace lift {

// Reports equipment faults to the operator console and the factory host.
//
// Fault codes are SCREAMING_SNAKE_CASE and start with the subsystem name
// (for example LIFT_...). The message is shown to the operator.
//
// raise() may call back into the component that raised the fault, for example
// to read its current state for the alarm text. Never call raise() while
// holding a lock.
class FaultLog {
 public:
  virtual ~FaultLog() = default;
  virtual void raise(std::string_view code, std::string_view message) = 0;
};

}  // namespace lift
