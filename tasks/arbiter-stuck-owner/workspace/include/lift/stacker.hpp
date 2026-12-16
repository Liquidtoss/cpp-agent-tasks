#pragma once

#include <functional>

#include "lift/arbiter.hpp"

namespace lift {

// One tray stacker. Owned by the motion team.
class Stacker {
 public:
  Stacker(StackerId id, LiftArbiter& lift);

  // Moves one tray between this stacker and the lift. `move` runs the motion
  // while the lift is held.
  void transfer_tray(const std::function<void()>& move);

  StackerId id() const { return id_; }

 private:
  StackerId id_;
  LiftArbiter& lift_;
};

}  // namespace lift
