#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "hostlink/messages.hpp"
#include "hostlink/ports.hpp"

namespace hostlink {

// The machine's side of the link: runs commands and sends back their results.
class CommandServer {
 public:
  // Keeps up to `window` results per session, and forgets a session
  // `session_timeout` after it was last connected or running a command. Goes on
  // where the last CommandServer with this journal stopped.
  CommandServer(MachinePort& port, Executor& executor, Journal& journal, const Clock& clock, std::size_t window = 64,
                std::chrono::milliseconds session_timeout = std::chrono::seconds(60));

  // Called often by the event loop. Forgets old sessions.
  void tick();

  // The number of remembered sessions.
  std::size_t sessions() const { return sessions_.size(); }

  // Called by the network.
  void on_message(ConnectionId connection, const ToMachine& message);
  void on_disconnected(ConnectionId connection);

 private:
  struct Session {
    std::uint64_t memory = 0;  // its memory number
    bool memory_safe = false;  // in the journal; no Welcome before that
    std::optional<ConnectionId> connection;
    // From when a command arrives until its result is safe in the journal.
    std::set<CommandId> running;
    // Commands that were running when the program stopped.
    std::set<CommandId> interrupted;
    std::map<CommandId, std::string> results;
    // Commands up to the higher of these are refused, unless they are running
    // or their result is kept.
    CommandId acked = 0;    // the highest `acked` received
    CommandId dropped = 0;  // the highest number whose result left the window
    Clock::time_point last_active{};  // when it last had a connection or a running command
  };

  void read_journal();
  void on_hello(ConnectionId connection, SessionId id);
  void on_command(ConnectionId connection, SessionId id, const Command& command);
  void on_finished(SessionId id, CommandId command, const std::string& result);
  void keep_result(Session& session, CommandId command, const std::string& result);

  MachinePort& port_;
  Executor& executor_;
  Journal& journal_;
  const Clock& clock_;
  std::size_t window_;
  std::chrono::milliseconds session_timeout_;
  std::uint64_t last_memory_ = 0;
  std::map<SessionId, Session> sessions_;
  std::map<ConnectionId, SessionId> connections_;  // only each session's newest connection
};

}  // namespace hostlink
