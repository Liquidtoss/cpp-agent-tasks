// Hidden checks for CFG-57. Each check runs in its own process:
//   test_hidden --list      prints the check names, one per line
//   test_hidden <check>     prints PASS, or FAIL <reason>; exit code 0 or 1
//
// SimFs follows the comments in fs.hpp. At every operation it records each
// state the disk could be in if the power failed right then, so one run of the
// code under test covers every moment.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "cfg/config_store.hpp"

using cfg::ConfigStore;
using cfg::Status;
using Disk = std::map<std::string, std::string>;  // what is on the disk after a power failure

namespace {

[[noreturn]] void fail(const std::string& why) {
  std::printf("FAIL %s\n", why.c_str());
  std::fflush(stdout);
  std::_Exit(1);
}

void require(bool ok, const std::string& why) {
  if (!ok) fail(why);
}

std::string name_of(Status s) {
  switch (s) {
    case Status::kOk: return "kOk";
    case Status::kNotFound: return "kNotFound";
    case Status::kCorrupt: return "kCorrupt";
    case Status::kTooNew: return "kTooNew";
    case Status::kIoError: return "kIoError";
  }
  return "an unknown status";
}

void require_status(Status got, Status want, const std::string& what) {
  if (got != want) fail(what + ": expected " + name_of(want) + ", got " + name_of(got));
}

// One line, short enough for a failure message.
std::string show(const std::string& text) {
  std::string out = "\"";
  for (const char c : text.substr(0, 60)) out += c == '\n' ? std::string("\\n") : std::string(1, c);
  return out + (text.size() > 60 ? "...\"" : "\"");
}

std::string show(const Disk& disk, const std::string& name) {
  const auto it = disk.find(name);
  return it == disk.end() ? name + " is missing" : name + " holds " + show(it->second);
}

class SimFs final : public cfg::Fs {
 public:
  explicit SimFs(const Disk& disk = {}) {
    for (const auto& [name, text] : disk) {
      auto node = std::make_shared<Node>();
      node->live = node->synced = text;
      live_[name] = synced_[name] = node;
    }
  }

  // Settings of the simulated disk.
  std::size_t largest_write = ~std::size_t{0};
  std::size_t space = ~std::size_t{0};  // bytes that can still be written
  long fail_at = -1;                    // the changing operation that fails, counted from 0
  bool record = false;                  // collect the states after a power failure

  std::set<Disk> crash_states;
  std::vector<std::string> log;  // every changing operation
  long operations = 0;

  std::optional<std::string> read(const std::string& name) override {
    const auto it = live_.find(name);
    if (it == live_.end()) return std::nullopt;
    return it->second->live;
  }
  std::unique_ptr<cfg::File> create(const std::string& name) override {
    if (!step("create " + name)) return nullptr;
    auto it = live_.find(name);
    if (it == live_.end()) {
      it = live_.emplace(name, std::make_shared<Node>()).first;
      const auto node = it->second;
      pending_.push_back([name, node](Names& names) { names[name] = node; });
    } else {
      it->second->live.clear();
      it->second->dirty = true;
      it->second->lost = false;  // what was waiting is gone; the new contents get a fresh start
    }
    after();
    return std::make_unique<Handle>(*this, name, it->second);
  }
  bool rename(const std::string& from, const std::string& to) override {
    if (!step("rename " + from + " " + to)) return false;
    const auto it = live_.find(from);
    if (it == live_.end()) return false;
    if (from == to) return true;
    const auto node = it->second;
    live_.erase(it);
    live_[to] = node;
    pending_.push_back([from, to, node](Names& names) {
      const auto old = names.find(from);
      if (old != names.end() && old->second == node) names.erase(old);
      names[to] = node;
    });
    after();
    return true;
  }
  bool remove(const std::string& name) override {
    if (!step("remove " + name)) return false;
    const auto it = live_.find(name);
    if (it == live_.end()) return false;
    const auto node = it->second;
    live_.erase(it);
    pending_.push_back([name, node](Names& names) {
      const auto old = names.find(name);
      if (old != names.end() && old->second == node) names.erase(old);
    });
    after();
    return true;
  }
  std::vector<std::string> list() override {
    std::vector<std::string> names;
    for (const auto& [name, _] : live_) names.push_back(name);
    std::reverse(names.begin(), names.end());
    return names;
  }
  bool sync_dir() override {
    if (!step("sync_dir")) return false;
    synced_ = live_;
    pending_.clear();
    after();
    return true;
  }

  // What a program sees while the power is on.
  Disk now() const {
    Disk disk;
    for (const auto& [name, node] : live_) disk[name] = node->live;
    return disk;
  }

  // Every state the disk can be in if the power fails now.
  std::set<Disk> possible() const {
    std::set<Disk> states;
    const std::size_t n = std::min<std::size_t>(pending_.size(), 10);  // the newest changes; older ones count as done
    const std::size_t old = pending_.size() - n;
    for (std::size_t mask = 0; mask < (std::size_t{1} << n); ++mask) {
      Names names = synced_;
      for (std::size_t i = 0; i < pending_.size(); ++i) {
        if (i < old || (mask >> (i - old)) & 1u) pending_[i](names);
      }
      for (int unsynced = 0; unsynced < 4; ++unsynced) {
        Disk disk;
        for (const auto& [name, node] : names) disk[name] = node->after_power_failure(unsynced);
        states.insert(std::move(disk));
      }
    }
    return states;
  }

 private:
  struct Node {
    std::string live;
    std::string synced;
    bool dirty = false;  // `live` has parts that aren't on the disk
    bool lost = false;   // a sync() failed, so no later one can be trusted

    std::string after_power_failure(int unsynced) const {
      if (!dirty) return live;
      if (unsynced == 0) return synced;
      if (unsynced == 1) return live.substr(0, live.starts_with(synced) ? synced.size() : 0);
      if (unsynced == 2) return live.substr(0, std::max(live.size() / 2, live.starts_with(synced) ? synced.size() : 0));
      return live;
    }
  };
  using Names = std::map<std::string, std::shared_ptr<Node>>;

  struct Handle final : cfg::File {
    Handle(SimFs& f, std::string n, std::shared_ptr<Node> i) : fs(f), name(std::move(n)), node(std::move(i)) {}
    std::optional<std::size_t> write(std::string_view data) override {
      if (!fs.step("write " + name)) return std::nullopt;
      if (data.empty()) return 0;
      const std::size_t n = std::min({data.size(), fs.largest_write, fs.space});
      if (n == 0) return std::nullopt;
      if (fs.space != ~std::size_t{0}) fs.space -= n;
      node->live.append(data.substr(0, n));
      node->dirty = true;
      fs.after();
      return n;
    }
    bool sync() override {
      if (!fs.step("sync " + name)) {
        node->lost = true;
        return false;
      }
      if (node->lost) return true;  // reports success, but the data never got there
      node->synced = node->live;
      node->dirty = false;
      fs.after();
      return true;
    }
    SimFs& fs;
    std::string name;
    std::shared_ptr<Node> node;
  };

  bool step(const std::string& what) {
    log.push_back(what);
    if (operations > 100000) fail("the code keeps retrying a failing disk forever");
    return operations++ != fail_at;
  }
  void after() {
    if (record) crash_states.merge(possible());
  }

  Names live_, synced_;
  std::vector<std::function<void(Names&)>> pending_;
};

const std::string kName = "press.cfg";
const std::string kBackup = "press.cfg.bak";

const std::string kV1 =
    "version=1\n"
    "# Press 7, commissioned by Ines\n"
    "speed=430\n"
    "\n"
    "note=a=b #1\n"
    "timeout=7\n"
    "# end\n";
const std::string kV1Migrated =
    "version=3\n"
    "# Press 7, commissioned by Ines\n"
    "speed_um_s=430000\n"
    "\n"
    "note=a=b #1\n"
    "timeout_ms=7000\n"
    "# end\n";
const std::string kV2 =
    "version=2\n"
    "timeout_ms=1250\n"
    "zone=\n"
    "speed_mm_s=75\n";
const std::string kV2Migrated =
    "version=3\n"
    "timeout_ms=1250\n"
    "zone=\n"
    "speed_um_s=75000\n";

bool is_temporary(const std::string& name) { return name.starts_with(kName + ".") && name.ends_with(".tmp"); }

void no_temporaries(const Disk& disk, const std::string& when) {
  for (const auto& [name, _] : disk) require(!is_temporary(name), when + ": the temporary file " + name + " is left");
}

void only_known_files(const SimFs& fs, const std::string& when) {
  for (const auto& [name, _] : fs.now()) {
    require(name == kName || name == kBackup || is_temporary(name), when + ": unexpected file " + name);
  }
}

void holds(const Disk& disk, const std::string& name, const std::string& want, const std::string& when) {
  const auto it = disk.find(name);
  if (it == disk.end() || it->second != want) fail(when + ": " + show(disk, name) + ", expected " + show(want));
}

// Rule 4 for a migration of `original` to `migrated`.
void migration_rules(const Disk& disk, const std::string& original, const std::string& migrated, const std::string& when) {
  const auto it = disk.find(kName);
  if (it == disk.end() || (it->second != original && it->second != migrated)) {
    fail(when + ": " + show(disk, kName) + ", which is neither the original nor the migrated file");
  }
  if (it->second == migrated) {
    const auto backup = disk.find(kBackup);
    if (backup == disk.end() || backup->second != original) {
      fail(when + ": " + kName + " is migrated, but " + show(disk, kBackup) + " instead of the original");
    }
  }
}

// open() must work on this disk and finish the migration.
void recovers(const Disk& disk, const std::string& original, const std::string& migrated, const std::string& when) {
  SimFs fs(disk);
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, when + ", the next open()");
  holds(fs.now(), kName, migrated, when + ", after the next open()");
  holds(fs.now(), kBackup, original, when + ", after the next open()");
  no_temporaries(fs.now(), when + ", after the next open()");
}

void migrates_v1() {
  SimFs fs({{kName, kV1}});
  ConfigStore store(fs, kName);
  require(ConfigStore::kVersion == 3, "kVersion must be 3");
  require_status(store.open(), Status::kOk, "open() of a version 1 file");
  holds(fs.now(), kName, kV1Migrated, "after open()");
  require(store.get("speed_um_s") == "430000" && store.get("timeout_ms") == "7000" && !store.get("speed") && !store.get("speed_mm_s"),
          "get() after migrating version 1");
  require(store.get("note") == "a=b #1", "get() of a value that contains =");
}

void migrates_v2() {
  SimFs fs({{kName, kV2}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open() of a version 2 file");
  holds(fs.now(), kName, kV2Migrated, "after open()");
  require(store.get("speed_um_s") == "75000" && store.get("timeout_ms") == "1250" && store.get("zone") == "", "get() after migrating version 2");
  SimFs none({{kName, "version=2\ncolor=red\n"}});
  ConfigStore other(none, kName);
  require_status(other.open(), Status::kOk, "open() of a version 2 file without speed and timeout");
  holds(none.now(), kName, "version=3\ncolor=red\n", "settings that are missing stay missing");
}

void large_values() {
  SimFs fs({{kName, "version=1\ntimeout=4294967295\nspeed=4294968\n"}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open() with the largest version 1 values");
  holds(fs.now(), kName, "version=3\ntimeout_ms=4294967295000\nspeed_um_s=4294968000\n", "after open()");
  SimFs fs2({{kName, "version=2\nspeed_mm_s=4294967295\n"}});
  ConfigStore store2(fs2, kName);
  require_status(store2.open(), Status::kOk, "open() with the largest version 2 speed");
  holds(fs2.now(), kName, "version=3\nspeed_um_s=4294967295000\n", "after open()");
  SimFs fs3({{kName, "version=3\ntimeout_ms=4294967295000\n"}});
  ConfigStore store3(fs3, kName);
  require_status(store3.open(), Status::kOk, "open() of a version 3 file with a large timeout");
}

void backup_is_the_original() {
  for (const auto& [original, migrated] : {std::pair{kV1, kV1Migrated}, std::pair{kV2, kV2Migrated}}) {
    SimFs fs({{kName, original}, {kBackup, "version=1\nold=backup\n# longer than the file that replaces it " + std::string(300, '-') + "\n"}});
    ConfigStore store(fs, kName);
    require_status(store.open(), Status::kOk, "open() with an old backup");
    holds(fs.now(), kBackup, original, "after open()");
    store.set("zone", "9");
    require_status(store.save(), Status::kOk, "save()");
    holds(fs.now(), kBackup, original, "after save()");
    ConfigStore again(fs, kName);
    require_status(again.open(), Status::kOk, "open() again");
    holds(fs.now(), kBackup, original, "after opening the migrated file again");
    only_known_files(fs, "after open() and save()");
  }
}

void current_file_is_not_rewritten() {
  SimFs fs({{kName, kV2Migrated}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open() of a version 3 file");
  for (const std::string& op : fs.log) {
    // Removing a temporary file that isn't there changes nothing.
    if (!op.starts_with("sync") && op != "remove " + kName + ".tmp") fail("open() of a version 3 file changed something: " + op);
  }
}

void bad_files_are_not_touched() {
  const std::vector<std::pair<std::string, Status>> cases = {
      {"", Status::kCorrupt},
      {"version=1\nspeed=4", Status::kCorrupt},
      {"speed=4\nversion=1\n", Status::kCorrupt},
      {"version=1\nspeed=fast\n", Status::kCorrupt},
      {"version=1\ntimeout=4294967296\n", Status::kCorrupt},
      {"version=2\nspeed_mm_s=-1\n", Status::kCorrupt},
      {"version=2\ntimeout_ms=soon\n", Status::kCorrupt},
      {"version=2\nspeed_mm_s\n", Status::kCorrupt},
      {"version=4\nspeed=x\n", Status::kTooNew},
  };
  for (const auto& [text, want] : cases) {
    const Disk before = {{kName, text}, {kBackup, "keep\n"}, {kName + ".x.tmp", "keep\n"}};
    SimFs fs(before);
    ConfigStore store(fs, kName);
    require_status(store.open(), want, "open() of " + show(text));
    require(fs.now() == before, "open() changed files although it returned " + name_of(want) + " for " + show(text));
  }
  SimFs empty;
  ConfigStore store(empty, kName);
  require_status(store.open(), Status::kNotFound, "open() without a file");
}

void short_writes() {
  SimFs fs({{kName, kV1}});
  fs.largest_write = 5;
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open() when each write takes 5 bytes");
  holds(fs.now(), kName, kV1Migrated, "after open()");
  holds(fs.now(), kBackup, kV1, "after open()");
  store.set("note", std::string(50, 'n'));
  require_status(store.save(), Status::kOk, "save() when each write takes 5 bytes");
  ConfigStore again(fs, kName);
  require_status(again.open(), Status::kOk, "open() of the saved file");
  require(again.get("note") == std::string(50, 'n'), "save() lost data when each write takes 5 bytes");
}

void temporary_files() {
  const Disk others = {{"press.cfg2.new.tmp", "a"}, {"other.cfg", "b"}, {"press.tmp", "c"}, {"press.cfg.notes", "d"}, {"xpress.cfg.a.tmp", "e"}};
  for (const std::string& text : {kV1, kV2Migrated}) {
    Disk disk = others;
    disk[kName] = text;
    disk[kName + ".tmp"] = "half";
    disk[kName + ".bak.tmp"] = std::string(500, 'h');
    disk[kName + ".17.tmp"] = "";
    SimFs fs(disk);
    ConfigStore store(fs, kName);
    require_status(store.open(), Status::kOk, "open() with leftover temporary files");
    no_temporaries(fs.now(), "after the first open()");
    store.set("zone", "4");
    require_status(store.save(), Status::kOk, "save()");
    ConfigStore again(fs, kName);
    require_status(again.open(), Status::kOk, "open() after save()");
    no_temporaries(fs.now(), "after open()");
    for (const auto& [name, contents] : others) holds(fs.now(), name, contents, "a file that isn't the store's");
  }
}

void power_failure_during_open() {
  const Disk old_backup = {{kBackup, "version=1\nolder=1\n"}, {kName + ".tmp", "version=3\nha"}};
  for (const bool with_old : {false, true}) {
    for (const auto& [original, migrated] : {std::pair{kV1, kV1Migrated}, std::pair{kV2, kV2Migrated}}) {
      Disk disk = with_old ? old_backup : Disk{};
      disk[kName] = original;
      SimFs fs(disk);
      fs.record = true;
      ConfigStore store(fs, kName);
      require_status(store.open(), Status::kOk, "open()");
      for (const Disk& state : fs.crash_states) {
        migration_rules(state, original, migrated, "power failure during open()");
        recovers(state, original, migrated, "power failure during open()");
      }
    }
  }
}

void power_failure_during_recovery() {
  SimFs fs({{kName, kV1}, {kBackup, "version=1\nolder=1\n"}});
  fs.record = true;
  fs.largest_write = 40;
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  for (const Disk& first : fs.crash_states) {
    SimFs second(first);
    second.record = true;
    ConfigStore again(second, kName);
    require_status(again.open(), Status::kOk, "open() after a power failure");
    for (const Disk& state : second.crash_states) {
      migration_rules(state, kV1, kV1Migrated, "second power failure, while open() recovers");
      recovers(state, kV1, kV1Migrated, "second power failure, while open() recovers");
    }
  }
}

void open_is_on_the_disk() {
  SimFs fs({{kName, kV1}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  for (const Disk& state : fs.possible()) {
    holds(state, kName, kV1Migrated, "power failure after open() returned kOk");
    holds(state, kBackup, kV1, "power failure after open() returned kOk");
  }
}

void power_failure_during_save() {
  const std::string saved = kV2Migrated + "shift=late\n";
  SimFs fs({{kName, kV2Migrated}, {kBackup, kV2}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  store.set("shift", "late");
  fs.record = true;
  require_status(store.save(), Status::kOk, "save()");
  for (const Disk& state : fs.crash_states) {
    const auto it = state.find(kName);
    if (it == state.end() || (it->second != kV2Migrated && it->second != saved)) {
      fail("power failure during save(): " + show(state, kName) + ", which is neither the old settings nor the new ones");
    }
    holds(state, kBackup, kV2, "power failure during save()");
    SimFs after(state);
    ConfigStore again(after, kName);
    require_status(again.open(), Status::kOk, "open() after a power failure during save()");
    no_temporaries(after.now(), "after open()");
  }
  for (const Disk& state : fs.possible()) holds(state, kName, saved, "power failure after save() returned kOk");
}

void rollback_restores() {
  SimFs fs({{kName, kV1}});
  {
    ConfigStore store(fs, kName);
    require_status(store.rollback(), Status::kNotFound, "rollback() without a backup");
    require_status(store.open(), Status::kOk, "open()");
    store.set("shift", "late");
    require_status(store.save(), Status::kOk, "save()");
  }
  ConfigStore store(fs, kName);  // not opened
  require_status(store.rollback(), Status::kOk, "rollback()");
  holds(fs.now(), kName, kV1, "after rollback()");
  require(!fs.now().contains(kBackup), "the backup is still there after rollback()");
  for (const Disk& state : fs.possible()) {
    holds(state, kName, kV1, "power failure after rollback() returned kOk");
    require(!state.contains(kBackup), "power failure after rollback() returned kOk: the backup is back");
  }
  require_status(store.rollback(), Status::kNotFound, "a second rollback()");
  holds(fs.now(), kName, kV1, "after a second rollback()");
  require_status(store.open(), Status::kOk, "open() after rollback()");
  holds(fs.now(), kName, kV1Migrated, "migrated again after rollback()");
  holds(fs.now(), kBackup, kV1, "migrated again after rollback()");
}

void power_failure_during_rollback() {
  SimFs fs({{kName, kV1Migrated}, {kBackup, kV1}});
  fs.record = true;
  ConfigStore store(fs, kName);
  require_status(store.rollback(), Status::kOk, "rollback()");
  for (const Disk& state : fs.crash_states) {
    migration_rules(state, kV1, kV1Migrated, "power failure during rollback()");
    recovers(state, kV1, kV1Migrated, "power failure during rollback()");
  }
}

// Runs `call` once for every changing operation it makes, and fails that one.
void with_each_failure(const Disk& disk, const std::function<Status(ConfigStore&)>& prepare,
                       const std::function<Status(ConfigStore&)>& call,
                       const std::function<void(const Disk&, const std::string&)>& rules,
                       const std::function<void(const Disk&, const std::string&)>& finished, const std::string& what) {
  for (long i = 0;; ++i) {
    SimFs fs(disk);
    ConfigStore store(fs, kName);
    require_status(prepare(store), Status::kOk, "preparing " + what);
    const long first = fs.operations;
    fs.fail_at = first + i;
    fs.record = true;
    const std::size_t logged = fs.log.size();
    const Status status = call(store);
    if (fs.operations <= first + i) return;  // it made fewer operations than this
    const std::string when = what + " when \"" + fs.log[logged + static_cast<std::size_t>(i)] + "\" fails";
    require(status == Status::kOk || status == Status::kIoError, when + " returned " + name_of(status));
    rules(fs.now(), when);
    for (const Disk& state : fs.crash_states) rules(state, when + ", then a power failure");
    for (const Disk& state : fs.possible()) {
      rules(state, when + ", then a power failure");
      if (status == Status::kOk && what == "open()") no_temporaries(fs.now(), when + " but the call returned kOk");
      if (status == Status::kOk) finished(state, when + " but the call returned kOk, then a power failure");
    }
    fs.fail_at = -1;
    fs.crash_states.clear();
    const Status retry = call(store);
    for (const Disk& state : fs.crash_states) rules(state, when + ", then a power failure while calling it again");
    if (retry == Status::kOk) for (const Disk& state : fs.possible()) finished(state, when + ", then calling it again, then a power failure");
    if (what != "rollback()" || retry != Status::kNotFound) require_status(retry, Status::kOk, when + ", then calling it again");
    finished(fs.now(), when + ", then calling it again");
  }
}

void errors_during_open() {
  const auto nothing = [](ConfigStore&) { return Status::kOk; };
  const auto open = [](ConfigStore& s) { return s.open(); };
  for (const Disk& extra : {Disk{}, Disk{{kBackup, "version=1\nolder=1\n"}}, Disk{{kName + ".17.tmp", "x"}}}) {
    Disk disk = extra;
    disk[kName] = kV1;
    with_each_failure(
        disk, nothing, open, [](const Disk& d, const std::string& when) { migration_rules(d, kV1, kV1Migrated, when); },
        [](const Disk& d, const std::string& when) {
          holds(d, kName, kV1Migrated, when);
          holds(d, kBackup, kV1, when);
        },
        "open()");
  }
}

void errors_during_save() {
  const std::string saved = kV1Migrated + "shift=late\n";
  with_each_failure(
      {{kName, kV1Migrated}, {kBackup, kV1}},
      [](ConfigStore& s) {
        const Status status = s.open();
        s.set("shift", "late");
        return status;
      },
      [](ConfigStore& s) { return s.save(); },
      [&](const Disk& d, const std::string& when) {
        const auto it = d.find(kName);
        if (it == d.end() || (it->second != kV1Migrated && it->second != saved)) {
          fail(when + ": " + show(d, kName) + ", which is neither the old settings nor the new ones");
        }
        holds(d, kBackup, kV1, when);
      },
      [&](const Disk& d, const std::string& when) { holds(d, kName, saved, when); }, "save()");
}

void errors_during_rollback() {
  with_each_failure(
      {{kName, kV1Migrated}, {kBackup, kV1}}, [](ConfigStore&) { return Status::kOk; }, [](ConfigStore& s) { return s.rollback(); },
      [](const Disk& d, const std::string& when) { migration_rules(d, kV1, kV1Migrated, when); },
      [](const Disk& d, const std::string& when) { holds(d, kName, kV1, when); require(!d.contains(kBackup), when + ": the backup is still there"); }, "rollback()");
}

void full_disk() {
  for (std::size_t space = 0; space < kV1.size() + kV1Migrated.size() + 10000; space += space < kV1.size() + kV1Migrated.size() ? 9 : 5000) {
    SimFs fs({{kName, kV1}});
    fs.space = space;
    fs.record = true;
    ConfigStore store(fs, kName);
    const std::string when = "open() with " + std::to_string(space) + " bytes left on the disk";
    const Status status = store.open();
    if (space < kV1.size() + kV1Migrated.size()) require_status(status, Status::kIoError, when);
    if (space > kV1.size() + kV1Migrated.size() + 4000) require_status(status, Status::kOk, when);
    migration_rules(fs.now(), kV1, kV1Migrated, when);
    for (const Disk& state : fs.crash_states) migration_rules(state, kV1, kV1Migrated, when + ", then a power failure");
  }
  SimFs fs({{kName, kV2Migrated}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  store.set("shift", "late");
  fs.space = 20;
  require_status(store.save(), Status::kIoError, "save() on a full disk");
  holds(fs.now(), kName, kV2Migrated, "after save() on a full disk");
  fs.space = 10000;
  require_status(store.save(), Status::kOk, "save() after making room");
  holds(fs.now(), kName, kV2Migrated + "shift=late\n", "after making room");
}

const std::vector<std::pair<std::string, void (*)()>> kChecks = {
    {"migrates_v1", migrates_v1},
    {"migrates_v2", migrates_v2},
    {"large_values", large_values},
    {"backup_is_the_original", backup_is_the_original},
    {"current_file_is_not_rewritten", current_file_is_not_rewritten},
    {"bad_files_are_not_touched", bad_files_are_not_touched},
    {"short_writes", short_writes},
    {"temporary_files", temporary_files},
    {"power_failure_during_open", power_failure_during_open},
    {"power_failure_during_recovery", power_failure_during_recovery},
    {"open_is_on_the_disk", open_is_on_the_disk},
    {"power_failure_during_save", power_failure_during_save},
    {"rollback_restores", rollback_restores},
    {"power_failure_during_rollback", power_failure_during_rollback},
    {"errors_during_open", errors_during_open},
    {"errors_during_save", errors_during_save},
    {"errors_during_rollback", errors_during_rollback},
    {"full_disk", full_disk},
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
