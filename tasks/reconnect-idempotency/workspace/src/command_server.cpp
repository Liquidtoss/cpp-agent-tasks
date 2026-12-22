#include "hostlink/command_server.hpp"

#include <utility>

namespace hostlink {

CommandServer::CommandServer(MachinePort& port, Executor& executor, Journal& journal, const Clock& clock)
    : port_(port), executor_(executor), journal_(journal), clock_(clock) {}

void CommandServer::tick() {}

void CommandServer::on_message(ConnectionId connection, const ToMachine& message) {
  if (std::holds_alternative<Hello>(message)) {
    port_.send(connection, Welcome{1});
    return;
  }
  const Command& command = std::get<Command>(message);
  executor_.run(command.payload, [this, connection, id = command.id](std::string result) {
    port_.send(connection, Result{id, std::move(result)});
  });
}

void CommandServer::on_disconnected(ConnectionId) {}

}  // namespace hostlink
