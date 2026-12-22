// Owned by the HMI team.
#include "bus/alarm_panel.hpp"

namespace bus {

AlarmPanel::AlarmPanel(EventBus& bus, Topic alarms)
    : subscription_(bus.subscribe(alarms, kPriority, [this](const Event& event) {
        shown_.push_back(event.value);
      })) {}

}  // namespace bus
