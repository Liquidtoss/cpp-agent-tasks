// Owned by the platform team.
#pragma once

#include <cstdint>

namespace bus {

using Topic = std::uint32_t;

struct Event {
  Topic topic = 0;
  std::int64_t value = 0;
};

}  // namespace bus
