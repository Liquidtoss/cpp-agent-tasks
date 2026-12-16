#include "lift/stacker.hpp"

namespace lift {

Stacker::Stacker(StackerId id, LiftArbiter& lift) : id_(id), lift_(lift) {}

void Stacker::transfer_tray(const std::function<void()>& move) {
  lift_.claim(id_);
  move();
  lift_.release(id_);
}

}  // namespace lift
