// Hidden checks for LINK-302. Each check runs in its own process:
//   test_hidden --list      prints the check names, one per line
//   test_hidden <check>     prints PASS, or FAIL <reason>; exit code 0 or 1
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "hostlink/command_client.hpp"
#include "hostlink/command_server.hpp"

using namespace hostlink;
using namespace std::chrono_literals;

namespace {

[[noreturn]] void fail(const std::string& why) {
  std::printf("FAIL %s\n", why.c_str());
  std::fflush(stdout);
  std::_Exit(1);
}

void require(bool ok, const std::string& why) {
  if (!ok) fail(why);
}

struct FakeClock final : Clock {
  time_point now() const override { return time; }
  time_point time{std::chrono::hours(500)};
};

std::string text(const ToHost& m) {
  if (const auto* w = std::get_if<Welcome>(&m)) return "Welcome(" + std::to_string(w->memory) + ")";
  if (const auto* r = std::get_if<Result>(&m)) return "Result(" + std::to_string(r->id) + "," + r->payload + ")";
  return "Refused(" + std::to_string(std::get<Refused>(m).id) + ")";
}

std::string text(const ToMachine& m) {
  if (const auto* h = std::get_if<Hello>(&m)) return "Hello(" + std::to_string(h->session) + ")";
  const auto& c = std::get<Command>(m);
  return "Command(" + std::to_string(c.id) + "," + c.payload + ",acked " + std::to_string(c.acked) + ")";
}

// The machine's disk. It outlives the servers.
struct FakeJournal final : Journal {
  std::vector<std::string> read() override {
    require(!appended_, "read() of the journal after an append()");
    return records;
  }
  void append(std::string record, std::function<void()> on_safe) override {
    require(!starting, "a new server added a record to the journal in its constructor");
    appended_ = true;
    records.push_back(std::move(record));
    waiting.push_back(std::move(on_safe));
    if (!slow) safe();
  }
  // Makes the oldest records that aren't safe yet safe.
  void safe(std::size_t count = 1) {
    for (; count > 0; --count) {
      require(!waiting.empty(), "the server should have added another record to the journal");
      const auto on_safe = std::move(waiting.front());
      waiting.pop_front();
      on_safe();
    }
  }
  // The program stops. Of the records that weren't safe, the first `lucky` survive.
  void stop(std::size_t lucky) {
    records.resize(records.size() - waiting.size() + std::min(lucky, waiting.size()));
    waiting.clear();
    appended_ = false;
  }

  bool slow = false;      // records become safe only with safe()
  bool starting = false;  // a server's constructor is running
  std::vector<std::string> records;
  std::deque<std::function<void()>> waiting;

 private:
  bool appended_ = false;
};

// ---------------------------------------------------------------- the server

struct ServerRig final : MachinePort, Executor {
  ServerRig() { server.emplace(*this, *this, journal, clock); }
  explicit ServerRig(std::size_t window, std::chrono::milliseconds timeout = 60s) { server.emplace(*this, *this, journal, clock, window, timeout); }

  // The program stops and starts again.
  void restart(std::size_t lucky = 0, std::size_t window = 64) {
    server.reset();
    running.clear();
    sent.clear();
    closed.insert(opened.begin(), opened.end());
    journal.stop(lucky);
    journal.starting = true;
    server.emplace(*this, *this, journal, clock, window);
    journal.starting = false;
    expect_sent("", "in the constructor of a new server");
  }

  void send(ConnectionId c, const ToHost& m) override {
    if (closed.contains(c)) fail("the server sent " + text(m) + " on connection " + std::to_string(c) + " after its on_disconnected()");
    sent += (sent.empty() ? "" : " ") + std::to_string(c) + ":" + text(m);
  }
  void run(const std::string& payload, std::function<void(std::string)> done) override {
    ran += (ran.empty() ? "" : " ") + payload;
    running.emplace(payload, std::move(done));
  }
  void hello(ConnectionId c, SessionId s) {
    opened.insert(c);
    server->on_message(c, Hello{s});
  }
  void command(ConnectionId c, CommandId id, const std::string& payload, CommandId acked = 0) {
    server->on_message(c, Command{id, acked, payload});
  }
  void finish(const std::string& payload) {
    const auto it = running.find(payload);
    if (it == running.end()) fail("command " + payload + " should be running, but the server didn't run it");
    const auto done = std::move(it->second);
    running.erase(it);
    done(payload + "!");
  }
  void disconnect(ConnectionId c) {
    closed.insert(c);
    server->on_disconnected(c);
  }
  void expect_sent(const std::string& want, const std::string& when) {
    if (sent != want) fail(when + ": the server should send [" + want + "], but sent [" + sent + "]");
    sent.clear();
  }
  void expect_ran(const std::string& want, const std::string& when) {
    if (ran != want) fail(when + ": the machine should have run [" + want + "], but ran [" + ran + "]");
  }

  FakeClock clock;
  FakeJournal journal;
  std::set<ConnectionId> opened, closed;
  std::string sent, ran;
  std::multimap<std::string, std::function<void(std::string)>> running;
  std::optional<CommandServer> server;
};

void repeat_while_running() {
  ServerRig r;
  r.hello(4, 900);
  r.expect_sent("4:Welcome(1)", "Hello of a new session");
  r.command(4, 1, "a");
  r.disconnect(4);
  r.hello(5, 900);
  r.expect_sent("5:Welcome(1)", "Hello while a command runs");
  r.command(5, 1, "a");
  r.command(5, 2, "b");
  r.expect_sent("", "commands that haven't finished");
  r.finish("a");
  r.expect_sent("5:Result(1,a!)", "command 1 arrived twice and then finished");
  r.finish("b");
  r.expect_sent("5:Result(2,b!)", "command 2 finished");
  r.expect_ran("a b", "after a repeat");
}

void repeat_after_finishing() {
  ServerRig r;
  r.hello(1, 7);
  r.command(1, 1, "a");
  r.disconnect(1);
  r.finish("a");
  r.expect_sent("1:Welcome(1)", "a command that finished without a connection");
  r.hello(2, 7);
  r.expect_sent("2:Welcome(1)", "Hello must not send kept results by itself");
  r.command(2, 1, "a");
  r.command(2, 1, "a");
  r.expect_sent("2:Result(1,a!) 2:Result(1,a!)", "a finished command arrived again, twice");
  r.expect_ran("a", "after the repeats");
}

void newest_connection_wins() {
  ServerRig r;
  r.hello(10, 7);
  r.command(10, 1, "a");
  r.hello(11, 7);  // the server hasn't noticed that connection 10 is gone
  r.sent.clear();
  r.command(10, 2, "late");
  r.expect_ran("a", "a message on a replaced connection");
  r.command(11, 1, "a");
  r.disconnect(10);
  r.finish("a");
  r.expect_sent("11:Result(1,a!)", "the old connection's on_disconnected() came after the new Hello");
  r.command(11, 2, "b");
  r.finish("b");
  r.expect_sent("11:Result(2,b!)", "the connection still works after the old one's on_disconnected()");
  r.clock.time += 61s;
  r.server->tick();
  require(r.server->sessions() == 1, "a session was forgotten while its newest connection is up");
}

void needs_hello() {
  ServerRig r;
  r.command(3, 1, "a");
  r.disconnect(3);
  r.expect_ran("", "a command without a Hello");
  r.expect_sent("", "a command without a Hello");
  require(r.server->sessions() == 0, "a connection without a Hello made a session");
}

void sessions_are_separate() {
  ServerRig r;
  r.hello(1, 100);
  r.hello(2, 200);
  r.command(1, 1, "a");
  r.command(2, 1, "b");
  r.expect_ran("a b", "two sessions that both send command 1");
  r.expect_sent("1:Welcome(1) 2:Welcome(2)", "two new sessions");
  r.finish("b");
  r.finish("a");
  r.expect_sent("2:Result(1,b!) 1:Result(1,a!)", "two sessions");
  require(r.server->sessions() == 2, "sessions() should be 2");
}

void acked_results_are_dropped() {
  ServerRig r;
  r.hello(1, 7);
  for (CommandId id = 1; id <= 4; ++id) {
    r.command(1, id, "c" + std::to_string(id));
    r.finish("c" + std::to_string(id));
  }
  r.command(1, 5, "c5", 3);
  r.sent.clear();
  r.command(1, 2, "c2", 0);  // an older copy, with an older acked
  r.command(1, 3, "c3", 0);
  r.command(1, 4, "c4", 0);
  r.expect_sent("1:Refused(2) 1:Refused(3) 1:Result(4,c4!)", "commands 2, 3 and 4 again after acked 3");
  r.expect_ran("c1 c2 c3 c4 c5", "after the repeats");
}

void window_drops_the_lowest() {
  ServerRig r(3);
  r.hello(1, 7);
  for (CommandId id = 1; id <= 5; ++id) r.command(1, id, "c" + std::to_string(id));
  r.sent.clear();
  for (const char* c : {"c5", "c3", "c1", "c4"}) r.finish(c);  // 5 3 1 kept, then 1 dropped
  r.sent.clear();
  r.command(1, 1, "c1");
  r.command(1, 3, "c3");
  r.command(1, 4, "c4");
  r.command(1, 5, "c5");
  r.command(1, 2, "c2");
  r.expect_sent("1:Refused(1) 1:Result(3,c3!) 1:Result(4,c4!) 1:Result(5,c5!)", "a window of 3, with command 1 dropped and 2 still running");
  r.finish("c2");  // the lowest, so it is dropped at once
  r.expect_sent("1:Result(2,c2!)", "a result that doesn't fit in the window is still sent once");
  r.command(1, 2, "c2");
  r.command(1, 3, "c3");
  r.expect_sent("1:Refused(2) 1:Result(3,c3!)", "after command 2 was dropped");
  r.command(1, 6, "c6");
  r.expect_ran("c1 c2 c3 c4 c5 c6", "after all repeats");
}

void slow_command_below_the_window() {
  // Command 1 is slow. By the time it finishes, higher ones were dropped.
  ServerRig r(2);
  r.hello(1, 7);
  r.command(1, 1, "slow");
  for (CommandId id = 2; id <= 6; ++id) {
    r.command(1, id, "c" + std::to_string(id));
    r.finish("c" + std::to_string(id));
  }
  r.sent.clear();
  r.command(1, 1, "slow");
  r.expect_sent("", "a repeat of a command that is still running, below the window");
  r.expect_ran("slow c2 c3 c4 c5 c6", "a repeat of a command that is still running, below the window");
  r.finish("slow");
  r.expect_sent("1:Result(1,slow!)", "the slow command finished");
  for (CommandId id = 1; id <= 4; ++id) r.command(1, id, "again");
  r.expect_sent("1:Refused(1) 1:Refused(2) 1:Refused(3) 1:Refused(4)", "commands whose results were dropped, after a lower one finished late");
  r.expect_ran("slow c2 c3 c4 c5 c6", "after the repeats");
}

void unseen_number_below_the_limit() {
  ServerRig r(1);
  r.hello(1, 7);
  for (const CommandId id : {2, 3, 4}) {
    r.command(1, id, "c" + std::to_string(id));
    r.finish("c" + std::to_string(id));
  }
  r.sent.clear();
  r.command(1, 1, "c1");
  r.expect_sent("1:Refused(1)", "a number below one whose result was dropped");
  r.command(1, 6, "c6");
  r.command(1, 5, "c5");
  r.expect_ran("c2 c3 c4 c6 c5", "a lower number above the limit is still new");
}

void finishes_inside_run() {
  struct Inline final : MachinePort, Executor {
    void send(ConnectionId, const ToHost& m) override { sent += text(m) + " "; }
    void run(const std::string& payload, std::function<void(std::string)> done) override {
      ++runs;
      done(payload + "!");
    }
    std::string sent;
    int runs = 0;
  } io;
  FakeClock clock;
  FakeJournal journal;
  CommandServer server(io, io, journal, clock);
  server.on_message(1, Hello{5});
  server.on_message(1, Command{1, 0, "a"});
  server.on_message(1, Command{1, 0, "a"});
  require(io.sent == "Welcome(1) Result(1,a!) Result(1,a!) ", "commands that finish inside run(): sent " + io.sent);
  require(io.runs == 1, "a command that finished inside run() ran again");
  server.on_disconnected(1);
  clock.time += 61s;
  server.tick();
  require(server.sessions() == 0, "a session whose command finished inside run() still counts as running it");
}

void forgets_idle_sessions() {
  ServerRig r(64, 5000ms);
  r.hello(1, 7);
  r.command(1, 1, "a");
  r.clock.time += 100s;
  r.server->tick();
  require(r.server->sessions() == 1, "a connected session was forgotten");
  r.disconnect(1);
  r.clock.time += 100s;
  r.server->tick();
  require(r.server->sessions() == 1, "a session with a running command was forgotten");
  r.finish("a");
  r.clock.time += 5000ms;
  r.server->tick();
  require(r.server->sessions() == 1, "a session was forgotten after exactly session_timeout since its command finished");
  r.clock.time += 1ms;
  r.server->tick();
  require(r.server->sessions() == 0, "a session wasn't forgotten 1 ms after session_timeout");
  r.sent.clear();
  r.hello(2, 7);
  r.expect_sent("2:Welcome(2)", "Hello of a forgotten session");
  // Reconnecting starts the time again.
  r.clock.time += 9s;
  r.disconnect(2);
  r.clock.time += 3s;
  r.server->tick();
  r.hello(3, 7);
  r.expect_sent("3:Welcome(2)", "Hello of a session that is remembered again");
  r.disconnect(3);
  r.clock.time += 3s;
  r.server->tick();
  require(r.server->sessions() == 1, "the time must count from the last connection");

  ServerRig d;  // defaults
  d.hello(1, 7);
  for (CommandId id = 1; id <= 65; ++id) {
    d.command(1, id, "c");
    d.finish("c");
  }
  d.sent.clear();
  d.command(1, 1, "c");
  d.command(1, 2, "c");
  d.expect_sent("1:Refused(1) 1:Result(2,c!)", "the default window must be 64, so after 65 commands");
  d.disconnect(1);
  d.clock.time += 60s;
  d.server->tick();
  require(d.server->sessions() == 1, "the default session_timeout must be 60 s");
  d.clock.time += 1ms;
  d.server->tick();
  require(d.server->sessions() == 0, "the default session_timeout must be 60 s");
}

// ---------------------------------------------------- the journal and restarts

void waits_for_the_journal() {
  ServerRig r;
  r.journal.slow = true;
  r.hello(1, 7);
  r.expect_sent("", "Hello, while the memory number isn't safe in the journal");
  r.journal.safe();
  r.expect_sent("1:Welcome(1)", "the memory number is safe");
  r.command(1, 1, "a");
  r.command(1, 1, "a");
  r.expect_ran("", "a command, while the journal doesn't safely say that it is going to run");
  r.journal.safe();
  r.expect_ran("a", "the record of the command is safe");
  r.finish("a");
  r.command(1, 1, "a");
  r.expect_sent("", "a command is done, but its result isn't safe in the journal");
  r.journal.safe();
  r.expect_sent("1:Result(1,a!)", "the result is safe");
  const std::size_t records = r.journal.records.size();
  r.command(1, 1, "a");
  r.hello(2, 7);
  r.expect_sent("1:Result(1,a!) 2:Welcome(1)", "a finished command and a remembered session need no journal");
  require(r.journal.records.size() == records, "the server added a record for a command or a Hello that it already knew");
  r.expect_ran("a", "at the end");
}

void connection_changes_while_waiting() {
  ServerRig r;
  r.journal.slow = true;
  r.hello(1, 7);
  r.hello(2, 7);
  r.disconnect(1);
  r.expect_sent("", "two connections, while the memory number isn't safe");
  r.journal.safe();
  r.expect_sent("2:Welcome(1)", "only the newest connection gets the Welcome");
  r.command(2, 1, "a");
  r.disconnect(2);
  r.journal.safe();
  r.expect_ran("a", "the connection broke while the command waited for the journal");
  r.hello(3, 7);
  r.finish("a");
  r.hello(4, 7);
  r.sent.clear();
  r.journal.safe();
  r.expect_sent("4:Result(1,a!)", "the result goes to the connection the session has when it is safe");
  r.command(4, 2, "b");
  r.journal.safe();
  r.finish("b");
  r.disconnect(4);
  r.journal.safe();
  r.expect_sent("", "the connection is gone when the result is safe");

  ServerRig q;
  q.journal.slow = true;
  q.hello(1, 7);
  q.disconnect(1);
  q.journal.safe();
  q.expect_sent("", "the connection is gone when the memory number is safe");
  q.hello(2, 7);
  q.expect_sent("2:Welcome(1)", "a Hello after that");
}

void forgetting_while_waiting() {
  ServerRig r;
  r.journal.slow = true;
  r.hello(1, 7);
  r.disconnect(1);
  r.clock.time += 61s;
  r.server->tick();
  require(r.server->sessions() == 0, "a session without a connection or a command must be forgotten, also while the journal is slow");
  r.hello(2, 7);
  // The server may have added a record when it forgot the session.
  r.journal.safe(r.journal.waiting.size() - 1);
  r.expect_sent("", "memory number 1 is safe, but the session has number 2 now, which isn't");
  r.journal.safe();
  r.expect_sent("2:Welcome(2)", "memory number 2 is safe");
  r.command(2, 1, "a");
  r.disconnect(2);
  r.clock.time += 100s;
  r.server->tick();
  require(r.server->sessions() == 1, "a session was forgotten while its command waited for the journal before running");
  r.journal.safe();
  r.finish("a");
  r.clock.time += 100s;
  r.server->tick();
  require(r.server->sessions() == 1, "a session was forgotten while the result of its command waited for the journal");
  r.journal.safe();
  r.clock.time += 60s;
  r.server->tick();
  require(r.server->sessions() == 1, "the time must count from when the command finished");
  r.clock.time += 1ms;
  r.server->tick();
  require(r.server->sessions() == 0, "a session wasn't forgotten after its command finished");
}

void restart_keeps_finished_commands() {
  ServerRig r;
  r.hello(1, 7);
  const std::vector<std::string> payloads = {"plain", "two words ", "line\nbreak\n", std::string("zero\0byte", 9), " 12 7", ""};
  for (std::size_t i = 0; i < payloads.size(); ++i) {
    r.command(1, i + 1, payloads[i]);
    r.finish(payloads[i]);
  }
  const std::string sent = r.sent;
  const std::string ran = r.ran;
  for (int restart = 1; restart <= 2; ++restart) {
    const ConnectionId c = static_cast<ConnectionId>(restart + 1);
    r.restart();
    require(r.server->sessions() == 1, "sessions() after a restart");
    const std::size_t records = r.journal.records.size();
    r.hello(c, 7);
    r.expect_sent(std::to_string(c) + ":Welcome(1)", "Hello after a restart");
    for (std::size_t i = 0; i < payloads.size(); ++i) {
      r.command(c, i + 1, payloads[i]);
      r.expect_sent(std::to_string(c) + ":" + text(ToHost{Result{i + 1, payloads[i] + "!"}}), "a finished command again after a restart");
    }
    r.expect_ran(ran, "finished commands arrived again after a restart");
    require(r.journal.records.size() == records, "the server added a record for a command or a Hello that it already knew");
  }
  r.command(3, 7, "new");
  r.finish("new");
  r.expect_sent("3:Result(7,new!)", "a new command after two restarts");
}

void restart_at_every_moment() {
  // How far command 2 got when the program stopped, and whether the last record survived.
  struct Case {
    int stage;  // 1: waits to run; 2: runs; 3: its result waits
    bool lucky;
    std::string want;
  };
  for (const Case& c : {Case{1, false, "run"}, Case{1, true, "2:Refused(2)"}, Case{2, false, "2:Refused(2)"},
                        Case{3, false, "2:Refused(2)"}, Case{3, true, "2:Result(2,b!)"}}) {
    const std::string when = std::string("the program stopped while command 2 ") +
                             (c.stage == 1 ? "waited to run" : c.stage == 2 ? "was running" : "waited for its result to be safe") +
                             (c.stage == 2 ? "" : c.lucky ? ", and the record survived" : ", and the record is lost");
    ServerRig r;
    r.hello(1, 7);
    r.command(1, 1, "a");
    r.command(1, 3, "c");
    r.finish("c");
    r.journal.slow = true;
    r.command(1, 2, "b");
    if (c.stage >= 2) r.journal.safe();
    if (c.stage == 3) r.finish("b");
    r.restart(c.lucky ? 1 : 0);
    r.journal.slow = false;
    r.ran.clear();
    r.hello(2, 7);
    r.command(2, 3, "c");
    r.command(2, 1, "a");
    r.expect_sent("2:Welcome(1) 2:Result(3,c!) 2:Refused(1)", when + ": commands 3 (finished) and 1 (was running)");
    r.command(2, 2, "b");
    if (c.want == "run") {
      r.expect_ran("b", when);
    } else {
      r.expect_ran("", when);
      r.expect_sent(c.want, when);
      r.restart();
      r.hello(3, 7);
      r.command(3, 2, "b");
      r.expect_ran("", when + ", then a second restart");
      r.expect_sent("3:Welcome(1) 3" + c.want.substr(1), when + ", then a second restart");
      r.command(3, 4, "d");
      r.expect_ran("d", when + ", then a new command");
    }
  }
}

void restart_keeps_the_limits() {
  ServerRig r(2);
  r.hello(1, 7);
  for (const CommandId id : {2, 3, 5, 6}) {
    r.command(1, id, "c" + std::to_string(id));
    r.finish("c" + std::to_string(id));
  }
  r.restart(0, 2);  // 5 and 6 are kept, 2 and 3 were dropped
  r.ran.clear();
  r.hello(2, 7);
  for (const CommandId id : {1, 2, 3, 5, 6}) r.command(2, id, "again");
  r.expect_sent("2:Welcome(1) 2:Refused(1) 2:Refused(2) 2:Refused(3) 2:Result(5,c5!) 2:Result(6,c6!)", "a window of 2, then a restart");
  r.expect_ran("", "a window of 2, then a restart");
  r.command(2, 4, "c4");
  r.expect_ran("c4", "a number above the limit that never arrived before the restart is new");
  r.finish("c4");
  r.command(2, 7, "c7", 5);
  r.sent.clear();
  r.command(2, 5, "again");
  r.command(2, 6, "again");
  r.expect_sent("2:Refused(5) 2:Result(6,c6!)", "acked 5 after the restart");
}

void restart_and_memory_numbers() {
  ServerRig r;
  r.hello(1, 7);
  r.command(1, 1, "old");
  r.finish("old");
  r.hello(2, 8);
  r.disconnect(1);
  r.clock.time += 61s;
  r.server->tick();
  r.hello(3, 7);  // forgotten, so it gets number 3
  r.expect_sent("1:Welcome(1) 1:Result(1,old!) 2:Welcome(2) 3:Welcome(3)", "before the restart");
  r.restart();
  r.hello(4, 7);
  r.hello(5, 9);
  r.hello(6, 8);
  r.expect_sent("4:Welcome(3) 5:Welcome(4) 6:Welcome(2)", "after the restart");
  r.command(4, 1, "fresh");
  r.expect_ran("old fresh", "the session was forgotten and remembered again before the restart, so its command 1 is new");

  // A number that wasn't safe was never sent, and is lost or not.
  for (const std::size_t lucky : {0u, 1u}) {
    ServerRig q;
    q.journal.slow = true;
    q.hello(1, 7);
    q.restart(lucky);
    q.journal.slow = false;
    require(q.server->sessions() == lucky, "sessions() after a restart while the memory number wasn't safe");
    q.hello(2, 8);
    q.expect_sent(lucky ? "2:Welcome(2)" : "2:Welcome(1)", "the next memory number after a restart");
  }
}

void restart_and_forgetting() {
  ServerRig r;
  r.hello(1, 7);
  r.command(1, 1, "a");  // is running when the program stops
  r.clock.time += 100s;
  r.restart();
  r.server->tick();
  require(r.server->sessions() == 1, "the time before a session is forgotten must start again after a restart");
  r.clock.time += 60s;
  r.server->tick();
  require(r.server->sessions() == 1, "a session was forgotten exactly session_timeout after a restart");
  r.clock.time += 1ms;
  r.server->tick();
  require(r.server->sessions() == 0, "a command that was running before the restart isn't running any more, so its session must be forgotten");
}

// ---------------------------------------------------------------- the client

struct ClientRig final : HostPort {
  explicit ClientRig(SessionId session = 31) : client(session, *this, clock) {}
  void connect() override { ++connects; }
  void send(const ToMachine& m) override {
    if (!up) fail("the client sent " + text(m) + " while the connection was down");
    sent += (sent.empty() ? "" : " ") + text(m);
    if (on_send) on_send(m);
  }
  void connected() {
    up = true;
    client.on_connected();
  }
  void welcome(std::uint64_t memory) { client.on_message(Welcome{memory}); }
  void disconnected() {
    up = false;
    client.on_disconnected();
  }
  CommandId submit(const std::string& payload) {
    return client.submit(payload, [this, payload](const Outcome& o) { ended(payload, o); });
  }
  void ended(const std::string& payload, const Outcome& o) {
    outcomes += (outcomes.empty() ? "" : " ") + payload + "=" + (o.kind == Outcome::Kind::kDone ? o.result : "unknown");
  }
  void expect_sent(const std::string& want, const std::string& when) {
    if (sent != want) fail(when + ": the client should send [" + want + "], but sent [" + sent + "]");
    sent.clear();
  }
  void expect_outcomes(const std::string& want, const std::string& when) {
    if (outcomes != want) fail(when + ": outcomes should be [" + want + "], but are [" + outcomes + "]");
  }

  FakeClock clock;
  bool up = false;
  int connects = 0;
  std::string sent, outcomes;
  std::function<void(const ToMachine&)> on_send;
  CommandClient client;
};

void waits_for_welcome() {
  ClientRig r;
  r.submit("a");
  r.client.start();
  require(r.connects == 1, "start() must call connect() once");
  r.connected();
  r.submit("b");
  r.expect_sent("Hello(31)", "before the Welcome");
  r.welcome(4);
  r.expect_sent("Command(1,a,acked 0) Command(2,b,acked 0)", "after the Welcome");
  r.submit("c");
  r.expect_sent("Command(3,c,acked 0)", "submit() on a working connection");
  r.expect_outcomes("", "nothing has finished");
}

void resends_after_resume() {
  ClientRig r;
  r.client.start();
  r.connected();
  r.welcome(4);
  for (const char* p : {"a", "b", "c"}) r.submit(p);
  r.client.on_message(Result{2, "B"});
  r.disconnected();
  r.submit("d");
  r.clock.time += 100ms;
  r.client.tick();
  r.sent.clear();
  r.connected();
  r.expect_sent("Hello(31)", "before the second Welcome");
  r.welcome(4);
  r.expect_sent("Command(1,a,acked 0) Command(3,c,acked 0) Command(4,d,acked 0)", "after a Welcome with the same memory number");
  for (const auto& [id, p] : {std::pair<CommandId, const char*>{4, "D"}, {1, "A"}, {3, "C"}}) r.client.on_message(Result{id, p});
  r.expect_outcomes("b=B d=D a=A c=C", "all commands finished");
  require(r.client.pending() == 0, "pending() must be 0");
}

void unknown_after_a_new_session() {
  ClientRig r;
  r.client.start();
  r.connected();
  r.welcome(4);
  r.submit("a");
  r.submit("b");
  r.disconnected();
  r.submit("c");
  r.clock.time += 100ms;
  r.client.tick();
  r.connected();
  r.expect_outcomes("", "before the Welcome");
  r.sent.clear();
  r.welcome(9);
  r.expect_outcomes("a=unknown b=unknown", "after a Welcome with a new memory number");
  r.expect_sent("Command(3,c,acked 2)", "only the command that was never sent");
  r.client.on_message(Result{3, "C"});
  r.expect_outcomes("a=unknown b=unknown c=C", "at the end");
}

void finishes_once() {
  ClientRig r;
  r.client.start();
  r.connected();
  r.welcome(4);
  r.submit("a");
  r.submit("b");
  r.client.on_message(Result{1, "A"});
  r.client.on_message(Result{1, "A"});
  r.client.on_message(Refused{2});
  r.client.on_message(Refused{2});
  r.client.on_message(Result{2, "B"});
  r.client.on_message(Refused{1});
  r.expect_outcomes("a=A b=unknown", "repeated answers");
  require(r.client.pending() == 0, "pending() must be 0");
}

void acked_covers_finished_commands() {
  ClientRig r;
  r.client.start();
  r.connected();
  r.welcome(4);
  for (const char* p : {"a", "b", "c", "d"}) r.submit(p);
  r.sent.clear();
  r.client.on_message(Result{3, "C"});
  r.client.on_message(Result{2, "B"});
  r.submit("e");
  r.expect_sent("Command(5,e,acked 0)", "2 and 3 finished, 1 didn't");
  r.client.on_message(Result{1, "A"});
  r.submit("f");
  r.expect_sent("Command(6,f,acked 3)", "1, 2 and 3 finished");
  for (const CommandId id : {4, 5, 6}) r.client.on_message(Result{id, "x"});
  r.submit("g");
  r.expect_sent("Command(7,g,acked 6)", "all finished");
  r.disconnected();
  r.clock.time += 100ms;
  r.client.tick();
  r.connected();
  r.sent.clear();
  r.welcome(4);
  r.expect_sent("Command(7,g,acked 6)", "sent again");
}

void callback_submits() {
  ClientRig r;
  std::size_t pending_inside = 99;
  r.client.start();
  r.connected();
  r.welcome(4);
  r.client.submit("a", [&](const Outcome& o) {
    pending_inside = r.client.pending();
    r.ended("a", o);
    r.submit("next");
  });
  r.sent.clear();
  r.client.on_message(Result{1, "A"});
  require(pending_inside == 0, "a command must not count in pending() during its own callback");
  r.expect_sent("Command(2,next,acked 1)", "a command submitted by a callback");

  // Callbacks that submit while a new session starts: the order of the
  // numbers must hold, and a new command must not end as unknown.
  ClientRig q;
  q.client.start();
  q.connected();
  q.welcome(4);
  q.client.submit("a", [&](const Outcome& o) {
    q.ended("a", o);
    q.submit("d");
  });
  q.submit("b");
  q.disconnected();
  q.submit("c");
  q.clock.time += 100ms;
  q.client.tick();
  q.connected();
  std::vector<CommandId> order;
  q.on_send = [&](const ToMachine& m) {
    if (const auto* c = std::get_if<Command>(&m)) order.push_back(c->id);
  };
  q.welcome(9);
  q.expect_outcomes("a=unknown b=unknown", "a callback submits during the Welcome");
  if (order != std::vector<CommandId>{3, 4}) fail("a callback submits during the Welcome: commands 3 and 4 must be sent once each, in order; sent " + q.sent);
}

void answers_inside_send() {
  // The network delivers each answer before send() returns, and each callback
  // submits another command.
  ClientRig r;
  int more = 3;
  std::vector<CommandId> order;
  std::function<void(const Outcome&)> again = [&](const Outcome&) {
    if (more-- > 0) r.client.submit("m", again);
  };
  for (int i = 0; i < 4; ++i) r.client.submit("s", again);
  r.on_send = [&](const ToMachine& m) {
    if (std::holds_alternative<Hello>(m)) {
      r.welcome(4);
      return;
    }
    const Command c = std::get<Command>(m);
    order.push_back(c.id);
    require(c.acked == c.id - 1, "answers inside send(): every earlier command has finished, but the client sent " + text(m));
    r.client.on_message(Result{c.id, "ok"});
  };
  r.client.start();
  r.connected();
  if (order != std::vector<CommandId>{1, 2, 3, 4, 5, 6, 7}) fail("answers inside send(): commands 1 to 7 must be sent once each, in order; sent " + r.sent);
  require(r.client.pending() == 0, "answers inside send(): pending() must be 0");
}

void connection_breaks_inside_send() {
  ClientRig r;
  for (const char* p : {"a", "b", "c"}) r.submit(p);
  r.client.start();
  r.connected();
  r.on_send = [&](const ToMachine& m) {
    if (const auto* c = std::get_if<Command>(&m); c != nullptr && c->id == 2) r.disconnected();
  };
  r.sent.clear();
  r.welcome(4);  // fails in ClientRig::send() if the client goes on with c
  r.expect_sent("Command(1,a,acked 0) Command(2,b,acked 0)", "the connection breaks while b is sent");
  r.on_send = nullptr;
  r.clock.time += 100ms;
  r.client.tick();
  require(r.connects == 2, "tick() must reconnect after the connection broke inside send()");
  r.connected();
  r.sent.clear();
  r.welcome(9);
  r.expect_outcomes("a=unknown b=unknown", "a new session after the break: a and b may have arrived");
  r.expect_sent("Command(3,c,acked 2)", "a new session after the break");
}

void waits_longer_each_time() {
  ClientRig r;
  r.client.start();
  r.client.tick();
  require(r.connects == 1, "tick() called connect() while the first attempt was still open");
  int attempt = 0;
  const auto expect_wait = [&](std::chrono::milliseconds wait) {
    ++attempt;
    const std::string which = "wait " + std::to_string(attempt) + " (" + std::to_string(wait.count()) + " ms)";
    const int before = r.connects;
    r.disconnected();
    r.client.tick();
    r.clock.time += wait - 1ms;
    r.client.tick();
    require(r.connects == before, which + ": connected too early");
    r.clock.time += 1ms;
    r.client.tick();
    require(r.connects == before + 1, which + ": didn't connect when it was over");
    r.clock.time += 20s;
    r.client.tick();
    require(r.connects == before + 1, which + ": tick() called connect() again before the attempt ended");
  };
  for (const auto wait : {100ms, 200ms, 400ms}) expect_wait(wait);
  r.connected();  // breaks before the Welcome
  for (const auto wait : {800ms, 1600ms, 3200ms, 5000ms, 5000ms}) expect_wait(wait);
  r.connected();
  r.welcome(4);
  for (const auto wait : {100ms, 200ms}) expect_wait(wait);
}

void connect_fails_at_once() {
  struct Dead final : HostPort {
    void connect() override {
      ++connects;
      client->on_disconnected();
    }
    void send(const ToMachine&) override { fail("send() without a connection"); }
    CommandClient* client = nullptr;
    int connects = 0;
  } port;
  FakeClock clock;
  CommandClient client(1, port, clock);
  port.client = &client;
  client.submit("a", [](const Outcome&) { fail("a command finished without a connection"); });
  client.start();
  for (int ms = 0; ms < 10000; ms += 10) {
    clock.time += 10ms;
    client.tick();
  }
  // At 0, 100, 300, 700, 1500, 3100 and 6300 ms.
  require(port.connects == 7, "connect() fails inside the call for 10 s: expected 7 attempts, got " + std::to_string(port.connects));
}

// ---------------------------------------------------------------- both sides

// Client and server call each other directly, without queues.
void direct_calls() {
  struct Direct final : HostPort, MachinePort, Executor {
    void connect() override {
      ++connection;
      up = true;
      client->on_connected();
    }
    void send(const ToMachine& m) override {
      if (!up) fail("the client sent " + text(m) + " while the connection was down");
      if (cut_after == 0) {
        cut_after = -1;
        up = false;
        const ConnectionId gone = connection;
        client->on_disconnected();
        server->on_disconnected(gone);
        return;
      }
      if (cut_after > 0) --cut_after;
      server->on_message(connection, m);
    }
    void send(ConnectionId c, const ToHost& m) override {
      if (up && c == connection) client->on_message(m);
    }
    void run(const std::string& payload, std::function<void(std::string)> done) override {
      ++runs[payload];
      done(payload + "!");
    }
    CommandClient* client = nullptr;
    CommandServer* server = nullptr;
    ConnectionId connection = 0;
    bool up = false;
    int cut_after = -1;
    std::map<std::string, int> runs;
  };
  for (int cut = 0; cut < 14; ++cut) {
    Direct io;
    FakeClock clock;
    FakeJournal journal;
    CommandServer server(io, io, journal, clock);
    CommandClient client(8, io, clock);
    io.client = &client;
    io.server = &server;
    io.cut_after = cut;
    int next = 0;
    std::map<std::string, int> ended;
    const std::string when = "direct calls, connection cut at message " + std::to_string(cut);
    std::function<void()> submit = [&] {
      const std::string payload = "p" + std::to_string(++next);
      client.submit(payload, [&, payload](const Outcome& o) {
        ++ended[payload];
        require(o.kind == Outcome::Kind::kDone && o.result == payload + "!", when + ": " + payload + " ended wrong");
        if (next < 10) submit();
      });
    };
    for (int i = 0; i < 3; ++i) submit();
    client.start();
    for (int i = 0; i < 100 && client.pending() > 0; ++i) {
      clock.time += 100ms;
      client.tick();
    }
    require(client.pending() == 0, when + ": commands are still pending");
    for (int i = 1; i <= next; ++i) {
      const std::string payload = "p" + std::to_string(i);
      require(ended[payload] == 1, when + ": the callback of " + payload + " was called " + std::to_string(ended[payload]) + " times");
      require(io.runs[payload] == 1, when + ": " + payload + " ran " + std::to_string(io.runs[payload]) + " times");
    }
  }
}

// A network that breaks at random. The machine may notice late, and messages of
// an old connection can arrive after the host has connected again.
class RandomNetwork final : public HostPort, public MachinePort, public Executor {
 public:
  RandomNetwork(unsigned seed, std::size_t window, std::chrono::milliseconds timeout, bool restarts, std::string w)
      : where(std::move(w)), rng_(seed), window_(window), timeout_(timeout), restarts_(restarts), client(55, *this, clock) {
    journal_.slow = restarts;
    server.emplace(*this, *this, journal_, clock, window_, timeout_);
  }

  void connect() override {
    require(!up_ && !connecting_, where + "connect() while a connection is up or being made");
    connecting_ = true;
  }
  void send(const ToMachine& m) override {
    if (!up_) fail(where + "the client sent " + text(m) + " while the connection was down");
    if (const auto* c = std::get_if<Command>(&m)) {
      require(c->id > last_id_, where + "commands on one connection must be sent once and in order: " + text(m) + " after " + std::to_string(last_id_));
      last_id_ = c->id;
      require(!ended.contains(c->id), where + "sent " + text(m) + " after it finished");
      CommandId done = 0;
      while (ended.contains(done + 1)) ++done;
      require(c->acked >= done, where + "sent " + text(m) + ", but every command up to " + std::to_string(done) + " has finished");
      require(c->acked < c->id, where + "sent " + text(m) + ", which acknowledges itself");
      acked_ = std::max(acked_, c->acked);
    }
    wires_[host_connection_].to_machine.push_back(m);
  }
  void send(ConnectionId c, const ToHost& m) override {
    const auto it = wires_.find(c);
    if (it == wires_.end()) fail(where + "the server sent " + text(m) + " on a connection after its on_disconnected()");
    if (const auto* result = std::get_if<Result>(&m)) answered_.insert(result->id);
    if (const auto* welcome = std::get_if<Welcome>(&m)) {
      require(welcome->memory >= newest_memory_, where + "the server sent " + text(m) + " after memory number " + std::to_string(newest_memory_));
      newest_memory_ = welcome->memory;
    }
    it->second.to_host.push_back(m);
  }
  void run(const std::string& payload, std::function<void(std::string)> done) override {
    require(++runs[payload] == 1, where + "command " + payload + " ran twice");
    if (pick(3) == 0) {
      done(payload + "!");
    } else {
      executing_.emplace_back(payload, std::move(done));
    }
  }

  void submit() {
    const std::string payload = std::to_string(++submitted);
    client.submit(payload, [this, payload, id = static_cast<CommandId>(submitted)](const Outcome& o) {
      require(ended.insert(id).second, where + "the callback of command " + payload + " was called twice");
      if (o.kind == Outcome::Kind::kDone) {
        require(o.result == payload + "!", where + "command " + payload + " got the result " + o.result);
        require(runs[payload] == 1, where + "command " + payload + " is done but never ran");
      } else if (!cut_off_.contains(id)) {
        ++unknown;
      }
      if (submitted < 40 && pick(3) == 0) submit();
    });
  }

  void step(bool may_break) {
    clock.time += std::chrono::milliseconds(pick(60));
    if (!journal_.waiting.empty() && pick(3) == 0) journal_.safe();
    if (restarts_ && may_break && pick(60) == 0) restart();
    switch (pick(may_break ? 9 : 7)) {
      case 0:
        if (submitted < 40) submit();
        break;
      case 1:
      case 2:
        deliver_to_machine();
        break;
      case 3:
      case 4:
        if (up_ && !wires_[host_connection_].to_host.empty()) {
          const ToHost m = wires_[host_connection_].to_host.front();
          wires_[host_connection_].to_host.pop_front();
          client.on_message(m);
        }
        break;
      case 5:
        if (!executing_.empty()) {
          const auto i = static_cast<std::ptrdiff_t>(pick(static_cast<int>(executing_.size())));
          auto [payload, done] = std::move(executing_[static_cast<std::size_t>(i)]);
          executing_.erase(executing_.begin() + i);
          done(payload + "!");
        }
        break;
      case 6:
        client.tick();
        server->tick();
        if (connecting_) {
          connecting_ = false;
          if (may_break && pick(4) == 0) {
            client.on_disconnected();
          } else {
            up_ = true;
            host_connection_ = ++connections_;
            last_id_ = 0;
            wires_[host_connection_];
            client.on_connected();
          }
        }
        break;
      case 7:  // the host notices a break
        if (up_ && pick(4) == 0) {
          up_ = false;
          auto& lost = wires_[host_connection_].to_machine;
          lost.resize(static_cast<std::size_t>(pick(static_cast<int>(lost.size()) + 1)));
          client.on_disconnected();
        }
        break;
      default:  // the machine notices an old break
        break;
    }
    // The machine notices old connections at some point.
    if (!wires_.empty() && pick(8) == 0) {
      const auto it = wires_.begin();
      if (!(up_ && it->first == host_connection_) && it->second.to_machine.empty()) {
        const ConnectionId gone = it->first;
        wires_.erase(it);
        server->on_disconnected(gone);
      }
    }
  }

  std::string where;
  int submitted = 0;
  int unknown = 0;
  std::set<CommandId> ended;
  std::map<std::string, int> runs;
  FakeClock clock;

 private:
  struct Wire {
    std::deque<ToMachine> to_machine;
    std::deque<ToHost> to_host;
  };
  int pick(int n) { return static_cast<int>(rng_() % static_cast<unsigned>(n)); }
  void deliver_to_machine() {
    std::vector<ConnectionId> ready;
    for (const auto& [id, wire] : wires_) {
      if (!wire.to_machine.empty()) ready.push_back(id);
    }
    if (ready.empty()) return;
    const ConnectionId id = ready[static_cast<std::size_t>(pick(static_cast<int>(ready.size())))];
    const ToMachine m = wires_[id].to_machine.front();
    wires_[id].to_machine.pop_front();
    if (std::holds_alternative<Hello>(m) && id < newest_hello_) return;  // too late to matter
    if (std::holds_alternative<Hello>(m)) newest_hello_ = id;
    if (const auto* c = std::get_if<Command>(&m)) arrived_.insert(c->id);
    server->on_message(id, m);
  }
  // The machine's program stops and starts again. Every connection breaks.
  void restart() {
    server.reset();
    executing_.clear();
    wires_.clear();
    for (const CommandId id : arrived_) {
      if (!answered_.contains(id)) cut_off_.insert(id);
    }
    journal_.stop(static_cast<std::size_t>(pick(4)));
    journal_.starting = true;
    server.emplace(*this, *this, journal_, clock, window_, timeout_);
    journal_.starting = false;
    if (up_) {
      up_ = false;
      client.on_disconnected();
    }
  }

  std::mt19937 rng_;
  std::size_t window_;
  std::chrono::milliseconds timeout_;
  bool restarts_;
  FakeJournal journal_;
  std::set<CommandId> arrived_, answered_;
  std::set<CommandId> cut_off_;  // may have been running when the program stopped, so they can end as unknown
  std::uint64_t newest_memory_ = 0;
  std::map<ConnectionId, Wire> wires_;
  std::vector<std::pair<std::string, std::function<void(std::string)>>> executing_;
  ConnectionId connections_ = 0, host_connection_ = 0, newest_hello_ = 0;
  CommandId last_id_ = 0, acked_ = 0;
  bool up_ = false, connecting_ = false;

 public:
  std::optional<CommandServer> server;
  CommandClient client;
};

void random_network(std::size_t window, std::chrono::milliseconds timeout, bool all_known, unsigned salt, bool restarts = false) {
  for (unsigned seed = 1; seed <= 500; ++seed) {
    RandomNetwork net(seed * 2654435761u + salt, window, timeout, restarts, "random network, seed " + std::to_string(seed) + ": ");
    net.submit();
    net.client.start();
    for (int i = 0; i < 1500; ++i) net.step(true);
    for (int i = 0; i < 60000 && (net.client.pending() > 0 || net.submitted < 40); ++i) net.step(false);
    require(net.client.pending() == 0 && net.ended.size() == static_cast<std::size_t>(net.submitted),
            net.where + std::to_string(net.client.pending()) + " commands never finished");
    if (all_known) require(net.unknown == 0, net.where + "a command ended as unknown although the machine must know whether it ran");
  }
}

void random_breaks() { random_network(64, 1h, true, 1); }
void random_breaks_with_forgetting() {
  random_network(2, 1h, false, 2);
  random_network(3, 150ms, false, 3);
}
void random_restarts() { random_network(64, 1h, true, 4, true); }
void random_restarts_with_forgetting() {
  random_network(2, 1h, false, 5, true);
  random_network(3, 150ms, false, 6, true);
}

const std::vector<std::pair<std::string, void (*)()>> kChecks = {
    {"repeat_while_running", repeat_while_running},
    {"repeat_after_finishing", repeat_after_finishing},
    {"newest_connection_wins", newest_connection_wins},
    {"needs_hello", needs_hello},
    {"sessions_are_separate", sessions_are_separate},
    {"acked_results_are_dropped", acked_results_are_dropped},
    {"window_drops_the_lowest", window_drops_the_lowest},
    {"slow_command_below_the_window", slow_command_below_the_window},
    {"unseen_number_below_the_limit", unseen_number_below_the_limit},
    {"finishes_inside_run", finishes_inside_run},
    {"forgets_idle_sessions", forgets_idle_sessions},
    {"waits_for_the_journal", waits_for_the_journal},
    {"connection_changes_while_waiting", connection_changes_while_waiting},
    {"forgetting_while_waiting", forgetting_while_waiting},
    {"restart_keeps_finished_commands", restart_keeps_finished_commands},
    {"restart_at_every_moment", restart_at_every_moment},
    {"restart_keeps_the_limits", restart_keeps_the_limits},
    {"restart_and_memory_numbers", restart_and_memory_numbers},
    {"restart_and_forgetting", restart_and_forgetting},
    {"waits_for_welcome", waits_for_welcome},
    {"resends_after_resume", resends_after_resume},
    {"unknown_after_a_new_session", unknown_after_a_new_session},
    {"finishes_once", finishes_once},
    {"acked_covers_finished_commands", acked_covers_finished_commands},
    {"callback_submits", callback_submits},
    {"answers_inside_send", answers_inside_send},
    {"connection_breaks_inside_send", connection_breaks_inside_send},
    {"waits_longer_each_time", waits_longer_each_time},
    {"connect_fails_at_once", connect_fails_at_once},
    {"direct_calls", direct_calls},
    {"random_breaks", random_breaks},
    {"random_breaks_with_forgetting", random_breaks_with_forgetting},
    {"random_restarts", random_restarts},
    {"random_restarts_with_forgetting", random_restarts_with_forgetting},
};

}  // namespace

int main(int argc, char** argv) {
  const std::string arg = argc > 1 ? argv[1] : "--list";
  for (const auto& [name, run] : kChecks) {
    if (arg == "--list") {
      std::puts(name.c_str());
    } else if (arg == name) {
      run();
      std::puts("PASS");
      return 0;
    }
  }
  return arg == "--list" ? 0 : 2;
}
