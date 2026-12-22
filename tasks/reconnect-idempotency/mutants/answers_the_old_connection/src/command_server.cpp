#include "hostlink/command_server.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

namespace hostlink {

namespace {

// The journal's records are "<kind> <session> <number>", and for kResult a space
// and the result after that. The number is a memory number for kSession and a
// command's number for the other kinds.
constexpr char kSession = 'S';  // the server starts to remember a session
constexpr char kRun = 'C';      // a command is going to run
constexpr char kResult = 'R';   // a command has run

std::string record(char kind, SessionId session, std::uint64_t number) {
  return std::string(1, kind) + " " + std::to_string(session) + " " + std::to_string(number);
}

}  // namespace

CommandServer::CommandServer(MachinePort& port, Executor& executor, Journal& journal, const Clock& clock, std::size_t window,
                             std::chrono::milliseconds session_timeout)
    : port_(port), executor_(executor), journal_(journal), clock_(clock), window_(window), session_timeout_(session_timeout) {
  read_journal();
}

void CommandServer::read_journal() {
  for (const std::string& text : journal_.read()) {
    std::istringstream in(text);
    char kind = 0;
    SessionId id = 0;
    std::uint64_t number = 0;
    in >> kind >> id >> number;
    if (kind == kSession) {
      // Replaces an older memory of the session, which was forgotten.
      Session& session = sessions_[id] = Session{};
      session.memory = number;
      session.memory_safe = true;
      session.last_active = clock_.now();
      last_memory_ = std::max(last_memory_, number);
    } else if (kind == kRun) {
      sessions_.at(id).interrupted.insert(number);
    } else {
      Session& session = sessions_.at(id);
      session.interrupted.erase(number);
      keep_result(session, number, text.substr(static_cast<std::size_t>(in.tellg()) + 1));
    }
  }
}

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
  if (session.connection) connections_.erase(*session.connection);
  session.connection = connection;
  connections_[connection] = id;
  if (added) {
    const std::uint64_t memory = session.memory = ++last_memory_;
    journal_.append(record(kSession, id, memory), [this, id, memory] {
      // The session can have been forgotten by now, and even be remembered again.
      const auto found = sessions_.find(id);
      if (found == sessions_.end() || found->second.memory != memory) return;
      found->second.memory_safe = true;
      if (found->second.connection) port_.send(*found->second.connection, Welcome{memory});
    });
  } else if (session.memory_safe) {
    port_.send(connection, Welcome{session.memory});
  }  // else the function above sends the Welcome
}

void CommandServer::on_command(ConnectionId connection, SessionId id, const Command& command) {
  Session& session = sessions_.at(id);
  session.acked = std::max(session.acked, command.acked);
  session.results.erase(session.results.begin(), session.results.upper_bound(session.acked));

  if (session.running.contains(command.id)) return;  // on_finished() will answer
  if (const auto kept = session.results.find(command.id); kept != session.results.end()) {
    port_.send(connection, Result{command.id, kept->second});
  } else if (command.id <= std::max(session.acked, session.dropped) || session.interrupted.contains(command.id)) {
    port_.send(connection, Refused{command.id});
  } else {
    session.running.insert(command.id);  // first: each call below may go on before it returns
    journal_.append(record(kRun, id, command.id), [this, id, connection, command_id = command.id, payload = command.payload] {
      executor_.run(payload, [this, id, connection, command_id](std::string result) {
        std::string text = record(kResult, id, command_id) + " " + result;
        journal_.append(std::move(text), [this, id, connection, command_id, result] {
          const auto now = sessions_.at(id).connection;
          if (now != connection) sessions_.at(id).connection.reset();
          on_finished(id, command_id, result);
          if (now != connection) sessions_.at(id).connection = now;
        });
      });
    });
  }
}

void CommandServer::on_finished(SessionId id, CommandId command, const std::string& result) {
  Session& session = sessions_.at(id);  // sessions with running commands aren't forgotten
  session.running.erase(command);
  if (!session.connection) session.last_active = clock_.now();
  keep_result(session, command, result);
  // Last, because send() may call back.
  if (session.connection) port_.send(*session.connection, Result{command, result});
}

void CommandServer::keep_result(Session& session, CommandId command, const std::string& result) {
  if (command > session.acked) session.results[command] = result;
  if (session.results.size() > window_) {
    const auto lowest = session.results.begin();
    session.dropped = std::max(session.dropped, lowest->first);
    session.results.erase(lowest);
  }
}

}  // namespace hostlink
