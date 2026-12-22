// Owned by the platform team.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "hostlink/messages.hpp"

namespace hostlink {

class Clock {
 public:
  using time_point = std::chrono::steady_clock::time_point;
  virtual ~Clock() = default;
  virtual time_point now() const = 0;
};

// The host's end of the network. It reports to CommandClient:
// - on_connected() when a connection is up;
// - on_message() for each message, only while the connection is up;
// - on_disconnected() when the connection breaks, or when connect() fails.
// connect() and send() may make any of these calls before they return. send() is
// only allowed while the connection is up, and may find out that it isn't:
// then it calls on_disconnected(), and the message may or may not have arrived.
class HostPort {
 public:
  virtual ~HostPort() = default;
  virtual void connect() = 0;
  virtual void send(const ToMachine& message) = 0;
};

// Every connection the machine accepts gets a new number.
using ConnectionId = std::uint64_t;

// The machine's end of the network. It reports to CommandServer with
// on_message() and on_disconnected(). send() may make these calls before it
// returns. After on_disconnected(), send() isn't allowed for that connection.
class MachinePort {
 public:
  virtual ~MachinePort() = default;
  virtual void send(ConnectionId connection, const ToHost& message) = 0;
};

// Runs commands on the machine.
class Executor {
 public:
  virtual ~Executor() = default;
  // Starts a command. Calls `done` once with the result, either before run()
  // returns or at any time later. Commands can finish in any order.
  virtual void run(const std::string& payload, std::function<void(std::string result)> done) = 0;
};

// The machine's journal: a list of records on its disk. It survives when the
// machine's program stops, which can happen at any moment without a warning. The
// program then starts again with a new CommandServer, and no call that the old
// one was waiting for comes any more.
class Journal {
 public:
  virtual ~Journal() = default;

  // Every record, oldest first.
  virtual std::vector<std::string> read() = 0;

  // Adds a record at the end. A record can hold any bytes. Calls `on_safe` once,
  // when the record will survive for certain: either before append() returns or
  // at any time later, in the order of the records. If the program stops before
  // that, the record may be there after the restart or not. If it isn't, the
  // ones after it aren't either.
  virtual void append(std::string record, std::function<void()> on_safe) = 0;
};

}  // namespace hostlink
