#include "hostlink/command_client.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace hostlink {

namespace {
constexpr std::chrono::milliseconds kFirstWait{100};
constexpr std::chrono::milliseconds kLongestWait{5000};
}  // namespace

CommandClient::CommandClient(SessionId session, HostPort& port, const Clock& clock)
    : session_(session), port_(port), clock_(clock), wait_(kFirstWait) {}

void CommandClient::start() { port_.connect(); }

CommandId CommandClient::submit(std::string payload, Callback callback) {
  const CommandId id = next_id_++;
  pending_.emplace(id, Pending{std::move(payload), std::move(callback)});
  send_waiting();
  return id;
}

void CommandClient::tick() {
  if (!reconnect_at_ || clock_.now() < *reconnect_at_) return;
  reconnect_at_.reset();
  port_.connect();
}

void CommandClient::on_connected() {
  port_.send(Hello{session_});
  if (memory_ != 0 || last_memory_ == 0) return;
  last_sent_ = 0;
  memory_ = last_memory_;
  send_waiting();
}

void CommandClient::on_message(const ToHost& message) {
  if (const auto* welcome = std::get_if<Welcome>(&message)) {
    on_welcome(*welcome);
  } else if (const auto* result = std::get_if<Result>(&message)) {
    finish(result->id, Outcome{Outcome::Kind::kDone, result->payload});
  } else if (const auto* refused = std::get_if<Refused>(&message)) {
    finish(refused->id, Outcome{Outcome::Kind::kUnknown, {}});
  }
}

void CommandClient::on_disconnected() {
  memory_ = 0;
  reconnect_at_ = clock_.now() + wait_;
  wait_ = std::min(wait_ * 2, kLongestWait);
}

void CommandClient::on_welcome(const Welcome& welcome) {
  wait_ = kFirstWait;
  std::vector<CommandId> unknown;
  for (const auto& [id, command] : pending_) {
    if (command.sent_to != 0 && command.sent_to != welcome.memory) unknown.push_back(id);
  }
  // Commands that these callbacks submit wait for memory_ below.
  for (const CommandId id : unknown) finish(id, Outcome{Outcome::Kind::kUnknown, {}});
  last_sent_ = 0;
  memory_ = last_memory_ = welcome.memory;
  send_waiting();
}

CommandId CommandClient::acked() const { return pending_.empty() ? next_id_ - 1 : pending_.begin()->first - 1; }

void CommandClient::finish(CommandId id, const Outcome& outcome) {
  auto command = pending_.extract(id);
  if (!command.empty()) command.mapped().callback(outcome);
}

// Every step starts from the current state, because send() can finish commands,
// submit new ones through a callback, or lose the connection.
void CommandClient::send_waiting() {
  while (memory_ != 0) {
    const auto next = pending_.upper_bound(last_sent_);
    if (next == pending_.end()) return;
    last_sent_ = next->first;
    next->second.sent_to = memory_;
    port_.send(Command{next->first, acked(), next->second.payload});
  }
}

}  // namespace hostlink
