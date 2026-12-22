// Owned by the protocol team.
#pragma once

#include <cstdint>
#include <string>
#include <variant>

namespace hostlink {

// Identifies a host. It stays the same when the host connects again.
using SessionId = std::uint64_t;

// Numbers a session's commands: 1, 2, 3 and so on. A command that is sent again
// keeps its number.
using CommandId = std::uint64_t;

// --- From the host to the machine ---

// The first message on every connection.
struct Hello {
  SessionId session = 0;
};

struct Command {
  CommandId id = 0;
  // The host has finished every command up to and including this number, and
  // will never send one of them again.
  CommandId acked = 0;
  std::string payload;
};

using ToMachine = std::variant<Hello, Command>;

// --- From the machine to the host ---

// The answer to Hello. The machine gives a session a new memory number each time
// it starts to remember it, and repeats that number for as long as it remembers
// the session. It never uses a number twice, not even after a restart. So the same number as before means
// that the machine still knows which of the session's commands it has run.
struct Welcome {
  std::uint64_t memory = 0;
};

// Command `id` has run.
struct Result {
  CommandId id = 0;
  std::string payload;
};

// The machine no longer knows whether command `id` has run, so it won't run it.
struct Refused {
  CommandId id = 0;
};

using ToHost = std::variant<Welcome, Result, Refused>;

}  // namespace hostlink
