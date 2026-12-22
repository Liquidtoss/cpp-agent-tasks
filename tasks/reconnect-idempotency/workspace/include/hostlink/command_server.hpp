#pragma once

#include "hostlink/messages.hpp"
#include "hostlink/ports.hpp"

namespace hostlink {

// The machine's side of the link: runs commands and sends back their results.
class CommandServer {
 public:
  CommandServer(MachinePort& port, Executor& executor, Journal& journal, const Clock& clock);

  // Called often by the event loop.
  void tick();

  // Called by the network.
  void on_message(ConnectionId connection, const ToMachine& message);
  void on_disconnected(ConnectionId connection);

 private:
  MachinePort& port_;
  Executor& executor_;
  Journal& journal_;
  const Clock& clock_;
};

}  // namespace hostlink
