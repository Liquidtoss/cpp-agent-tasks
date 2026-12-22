// Owned by the HMI team.
#pragma once

#include <cstdint>
#include <vector>

#include "bus/event_bus.hpp"

namespace bus {

// Shows alarms to the operator until they are acknowledged.
class AlarmPanel {
 public:
  static constexpr int kPriority = 10;

  AlarmPanel(EventBus& bus, Topic alarms);

  // Stops listening. Alarms already shown stay on the panel.
  void mute() { subscription_.reset(); }
  bool listening() const { return subscription_.active(); }
  const std::vector<std::int64_t>& shown() const { return shown_; }

 private:
  std::vector<std::int64_t> shown_;
  Subscription subscription_;
};

}  // namespace bus
