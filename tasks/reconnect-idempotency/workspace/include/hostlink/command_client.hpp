#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>

#include "hostlink/messages.hpp"
#include "hostlink/ports.hpp"

namespace hostlink {

struct Outcome {
  enum class Kind {
    kDone,     // the command ran; `result` is what the machine returned
    kUnknown,  // the command may or may not have run
  };
  Kind kind = Kind::kDone;
  std::string result;
};

// The host's side of the link: sends commands and reports how they ended.
class CommandClient {
 public:
  using Callback = std::function<void(const Outcome&)>;

  CommandClient(SessionId session, HostPort& port, const Clock& clock);

  // Connects for the first time.
  void start();

  // Sends a command, now or as soon as possible. `callback` is called once, when
  // the command has finished. It may call submit().
  CommandId submit(std::string payload, Callback callback);

  // Called often by the event loop. Connects again after the connection broke.
  void tick();

  // The number of commands that haven't finished.
  std::size_t pending() const { return pending_.size(); }

  // Called by the network.
  void on_connected();
  void on_message(const ToHost& message);
  void on_disconnected();

 private:
  struct Pending {
    std::string payload;
    Callback callback;
  };

  SessionId session_;
  HostPort& port_;
  const Clock& clock_;
  std::map<CommandId, Pending> pending_;
  CommandId next_id_ = 1;
  bool connected_ = false;
  bool reconnect_ = false;
};

}  // namespace hostlink
