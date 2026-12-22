#include "hostlink/command_client.hpp"

#include <utility>

namespace hostlink {

CommandClient::CommandClient(SessionId session, HostPort& port, const Clock& clock)
    : session_(session), port_(port), clock_(clock) {}

void CommandClient::start() { port_.connect(); }

CommandId CommandClient::submit(std::string payload, Callback callback) {
  const CommandId id = next_id_++;
  pending_[id] = Pending{payload, std::move(callback)};
  if (connected_) port_.send(Command{id, 0, payload});
  return id;
}

void CommandClient::tick() {
  if (reconnect_) {
    reconnect_ = false;
    port_.connect();
  }
}

void CommandClient::on_connected() {
  connected_ = true;
  port_.send(Hello{session_});
  for (const auto& [id, command] : pending_) port_.send(Command{id, 0, command.payload});
}

void CommandClient::on_message(const ToHost& message) {
  if (const auto* result = std::get_if<Result>(&message)) {
    pending_[result->id].callback(Outcome{Outcome::Kind::kDone, result->payload});
    pending_.erase(result->id);
  }
}

void CommandClient::on_disconnected() {
  connected_ = false;
  reconnect_ = true;
}

}  // namespace hostlink
