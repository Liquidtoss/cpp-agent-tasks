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

// ---------------------------------------------------------------- the server

struct ServerRig final : MachinePort, Executor {
  ServerRig() : server(*this, *this, clock) {}
  explicit ServerRig(std::size_t window, std::chrono::milliseconds timeout = 60s)
      : server(*this, *this, clock, window, timeout) {}

  void send(ConnectionId c, const ToHost& m) override {
    if (closed.contains(c)) fail("the server sent " + text(m) + " on connection " + std::to_string(c) + " after its on_disconnected()");
    sent += (sent.empty() ? "" : " ") + std::to_string(c) + ":" + text(m);
  }
  void run(const std::string& payload, std::function<void(std::string)> done) override {
    ran += (ran.empty() ? "" : " ") + payload;
    running.emplace(payload, std::move(done));
  }
  void hello(ConnectionId c, SessionId s) { server.on_message(c, Hello{s}); }
  void command(ConnectionId c, CommandId id, const std::string& payload, CommandId acked = 0) {
    server.on_message(c, Command{id, acked, payload});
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
    server.on_disconnected(c);
  }
  void expect_sent(const std::string& want, const std::string& when) {
    if (sent != want) fail(when + ": the server should send [" + want + "], but sent [" + sent + "]");
    sent.clear();
  }
  void expect_ran(const std::string& want, const std::string& when) {
    if (ran != want) fail(when + ": the machine should have run [" + want + "], but ran [" + ran + "]");
  }

  FakeClock clock;
  std::set<ConnectionId> closed;
  std::string sent, ran;
  std::multimap<std::string, std::function<void(std::string)>> running;
  CommandServer server;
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
  r.server.tick();
  require(r.server.sessions() == 1, "a session was forgotten while its newest connection is up");
}

void needs_hello() {
  ServerRig r;
  r.command(3, 1, "a");
  r.disconnect(3);
  r.expect_ran("", "a command without a Hello");
  r.expect_sent("", "a command without a Hello");
  require(r.server.sessions() == 0, "a connection without a Hello made a session");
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
  require(r.server.sessions() == 2, "sessions() should be 2");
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
  CommandServer server(io, io, clock);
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
  r.server.tick();
  require(r.server.sessions() == 1, "a connected session was forgotten");
  r.disconnect(1);
  r.clock.time += 100s;
  r.server.tick();
  require(r.server.sessions() == 1, "a session with a running command was forgotten");
  r.finish("a");
  r.clock.time += 5000ms;
  r.server.tick();
  require(r.server.sessions() == 1, "a session was forgotten after exactly session_timeout since its command finished");
  r.clock.time += 1ms;
  r.server.tick();
  require(r.server.sessions() == 0, "a session wasn't forgotten 1 ms after session_timeout");
  r.sent.clear();
  r.hello(2, 7);
  r.expect_sent("2:Welcome(2)", "Hello of a forgotten session");
  // Reconnecting starts the time again.
  r.clock.time += 9s;
  r.disconnect(2);
  r.clock.time += 3s;
  r.server.tick();
  r.hello(3, 7);
  r.expect_sent("3:Welcome(2)", "Hello of a session that is remembered again");
  r.disconnect(3);
  r.clock.time += 3s;
  r.server.tick();
  require(r.server.sessions() == 1, "the time must count from the last connection");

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
  d.server.tick();
  require(d.server.sessions() == 1, "the default session_timeout must be 60 s");
  d.clock.time += 1ms;
  d.server.tick();
  require(d.server.sessions() == 0, "the default session_timeout must be 60 s");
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
    CommandServer server(io, io, clock);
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
  RandomNetwork(unsigned seed, std::size_t window, std::chrono::milliseconds timeout, std::string w)
      : where(std::move(w)), rng_(seed), server(*this, *this, clock, window, timeout), client(55, *this, clock) {}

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
      } else {
        ++unknown;
      }
      if (submitted < 40 && pick(3) == 0) submit();
    });
  }

  void step(bool may_break) {
    clock.time += std::chrono::milliseconds(pick(60));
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
        server.tick();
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
        server.on_disconnected(gone);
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
    server.on_message(id, m);
  }

  std::mt19937 rng_;
  std::map<ConnectionId, Wire> wires_;
  std::vector<std::pair<std::string, std::function<void(std::string)>>> executing_;
  ConnectionId connections_ = 0, host_connection_ = 0, newest_hello_ = 0;
  CommandId last_id_ = 0, acked_ = 0;
  bool up_ = false, connecting_ = false;

 public:
  CommandServer server;
  CommandClient client;
};

void random_network(std::size_t window, std::chrono::milliseconds timeout, bool all_known, unsigned salt) {
  for (unsigned seed = 1; seed <= 600; ++seed) {
    RandomNetwork net(seed * 2654435761u + salt, window, timeout, "random network, seed " + std::to_string(seed) + ": ");
    net.submit();
    net.client.start();
    for (int i = 0; i < 1500; ++i) net.step(true);
    for (int i = 0; i < 60000 && (net.client.pending() > 0 || net.submitted < 40); ++i) net.step(false);
    require(net.client.pending() == 0 && net.ended.size() == static_cast<std::size_t>(net.submitted),
            net.where + std::to_string(net.client.pending()) + " commands never finished");
    if (all_known) require(net.unknown == 0, net.where + "a command ended as unknown although the server never forgot anything");
  }
}

void random_breaks() { random_network(64, 1h, true, 1); }
void random_breaks_with_forgetting() {
  random_network(2, 1h, false, 2);
  random_network(3, 150ms, false, 3);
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
