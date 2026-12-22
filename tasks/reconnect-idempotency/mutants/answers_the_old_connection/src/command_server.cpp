#include "hostlink/command_server.hpp"

#include <algorithm>
#include <utility>

namespace hostlink {

CommandServer::CommandServer(MachinePort& port, Executor& executor, const Clock& clock, std::size_t window,
                             std::chrono::milliseconds session_timeout)
    : port_(port), executor_(executor), clock_(clock), window_(window), session_timeout_(session_timeout) {}

void CommandServer::tick() {
  const auto now = clock_.now();
  std::erase_if(sessions_, [&](const auto& entry) {
    const Session& s = entry.second;
    return !s.connection && s.running.empty() && now - s.last_active > session_timeout_;
  });
}

void CommandServer::on_message(ConnectionId connection, const ToMachine& message) {
  if (const auto* hello = std::get_if<Hello>(&message)) {
    on_hello(connection, hello->session);
    return;
  }
  const auto it = connections_.find(connection);
  if (it != connections_.end()) on_command(connection, it->second, std::get<Command>(message));
}

void CommandServer::on_disconnected(ConnectionId connection) {
  const auto it = connections_.find(connection);
  if (it == connections_.end()) return;  // never said Hello, or was replaced
  Session& session = sessions_.at(it->second);
  session.connection.reset();
  session.last_active = clock_.now();
  connections_.erase(it);
}

void CommandServer::on_hello(ConnectionId connection, SessionId id) {
  const auto [it, added] = sessions_.try_emplace(id);
  Session& session = it->second;
  if (added) session.memory = ++last_memory_;
  if (session.connection) connections_.erase(*session.connection);
  session.connection = connection;
  connections_[connection] = id;
  port_.send(connection, Welcome{session.memory});
}

void CommandServer::on_command(ConnectionId connection, SessionId id, const Command& command) {
  Session& session = sessions_.at(id);
  session.acked = std::max(session.acked, command.acked);
  session.results.erase(session.results.begin(), session.results.upper_bound(session.acked));

  if (session.running.contains(command.id)) return;  // on_done() will answer
  if (const auto kept = session.results.find(command.id); kept != session.results.end()) {
    port_.send(connection, Result{command.id, kept->second});
  } else if (command.id <= std::max(session.acked, session.dropped)) {
    port_.send(connection, Refused{command.id});
  } else {
    session.running.insert(command.id);  // first: run() may call done before it returns
    executor_.run(command.payload,
                  [this, id, connection, command_id = command.id](std::string result) { on_done(id, connection, command_id, std::move(result)); });
  }
}

void CommandServer::on_done(SessionId id, ConnectionId from, CommandId command, std::string result) {
  Session& session = sessions_.at(id);  // sessions with running commands aren't forgotten
  session.running.erase(command);
  if (!session.connection) session.last_active = clock_.now();
  if (command > session.acked) session.results[command] = result;
  if (session.results.size() > window_) {
    const auto lowest = session.results.begin();
    session.dropped = std::max(session.dropped, lowest->first);
    session.results.erase(lowest);
  }
  // Last, because send() may call back.
  if (session.connection == from) port_.send(from, Result{command, std::move(result)});
}

}  // namespace hostlink
