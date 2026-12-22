// Basic checks on a connection that never breaks. Run with ctest.
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "hostlink/command_client.hpp"
#include "hostlink/command_server.hpp"

using namespace hostlink;

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

struct FakeClock final : Clock {
  time_point now() const override { return time; }
  time_point time{std::chrono::hours(1)};
};

// Runs every command at once.
struct UpperCase final : Executor {
  void run(const std::string& payload, std::function<void(std::string)> done) override {
    std::string result = payload;
    for (char& c : result) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    ++runs;
    done(result);
  }
  int runs = 0;
};

// Every record is safe at once.
struct MemoryJournal final : Journal {
  std::vector<std::string> read() override { return records; }
  void append(std::string record, std::function<void()> on_safe) override {
    records.push_back(std::move(record));
    on_safe();
  }
  std::vector<std::string> records;
};

// Connects both sides through two queues.
struct Network final : HostPort, MachinePort {
  void connect() override { up = true; }
  void send(const ToMachine& m) override { to_machine.push_back(m); }
  void send(ConnectionId, const ToHost& m) override { to_host.push_back(m); }
  void run(CommandClient& client, CommandServer& server) {
    if (up) client.on_connected();
    up = false;
    while (!to_machine.empty() || !to_host.empty()) {
      if (!to_machine.empty()) {
        const ToMachine m = to_machine.front();
        to_machine.pop_front();
        server.on_message(1, m);
      } else {
        const ToHost m = to_host.front();
        to_host.pop_front();
        client.on_message(m);
      }
    }
  }
  bool up = false;
  std::deque<ToMachine> to_machine;
  std::deque<ToHost> to_host;
};

}  // namespace

int main() {
  FakeClock clock;
  UpperCase executor;
  Network network;
  MemoryJournal journal;
  CommandServer server(network, executor, journal, clock);
  CommandClient client(77, network, clock);
  std::vector<std::string> results;
  const auto collect = [&](const Outcome& o) { results.push_back(o.result); };

  expect(client.submit("early", collect) == 1, "command numbers start at 1");
  client.start();
  network.run(client, server);
  expect(client.submit("move", collect) == 2, "command numbers go up by 1");
  network.run(client, server);
  expect(results == std::vector<std::string>{"EARLY", "MOVE"}, "both commands ran");
  expect(executor.runs == 2, "each command ran once");
  expect(client.pending() == 0, "nothing is pending");

  if (failures == 0) std::puts("all basic checks passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
