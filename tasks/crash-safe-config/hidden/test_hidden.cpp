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
#include <random>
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
const std::string kLimits = "press.cfg.limits";

const std::string kV1 =
    "version=1\n"
    "# Press 7, commissioned by Ines\n"
    "speed=430\n"
    "limit.force=80\n"
    "\n"
    "note=a=b #1\n"
    "limit.door=shut=1\n"
    "limits=2\n"
    "timeout=7\n"
    "# end\n";
const std::string kV1Migrated =
    "version=3\n"
    "# Press 7, commissioned by Ines\n"
    "speed_um_s=430000\n"
    "\n"
    "note=a=b #1\n"
    "limits=2\n"
    "timeout_ms=7000\n"
    "# end\n";
const std::string kV1Limits = "version=3\nlimit.force=80\nlimit.door=shut=1\n";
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
const std::string kNoLimits = "version=3\n";

// The two files of a version 3 configuration.
struct Config {
  std::string main, limits;
  auto operator<=>(const Config&) const = default;
};
struct Migration {
  std::string original;
  Config migrated;
};
const Migration kFromV1 = {kV1, {kV1Migrated, kV1Limits}};
const Migration kFromV2 = {kV2, {kV2Migrated, kNoLimits}};

Disk disk_of(const Config& c, const std::string& backup) { return {{kName, c.main}, {kLimits, c.limits}, {kBackup, backup}}; }

bool is_temporary(const std::string& name) { return name.starts_with(kName + ".") && name.ends_with(".tmp"); }

void no_temporaries(const Disk& disk, const std::string& when) {
  for (const auto& [name, _] : disk) require(!is_temporary(name), when + ": the temporary file " + name + " is left");
}

void only_known_files(const SimFs& fs, const std::string& when) {
  for (const auto& [name, _] : fs.now()) {
    require(name == kName || name == kBackup || name == kLimits || is_temporary(name), when + ": unexpected file " + name);
  }
}

void holds(const Disk& disk, const std::string& name, const std::string& want, const std::string& when) {
  const auto it = disk.find(name);
  if (it == disk.end() || it->second != want) fail(when + ": " + show(disk, name) + ", expected " + show(want));
}

// Rule 4 for a migration that began with `limits_before` in the limits file, if any.
void migration_rules(const Disk& disk, const Migration& m, const std::string& when, const std::string& limits_before = "") {
  const auto it = disk.find(kName);
  if (it == disk.end() || (it->second != m.original && it->second != m.migrated.main)) {
    fail(when + ": " + show(disk, kName) + ", which is neither the original nor the migrated file");
  }
  if (it->second == m.migrated.main) {
    const auto backup = disk.find(kBackup);
    if (backup == disk.end() || backup->second != m.original) {
      fail(when + ": " + kName + " is migrated, but " + show(disk, kBackup) + " instead of the original");
    }
  }
  const auto limits = disk.find(kLimits);
  if (limits != disk.end() && limits->second != m.migrated.limits && (limits_before.empty() || limits->second != limits_before)) {
    fail(when + ": " + show(disk, kLimits) + ", which is neither what it held before nor the migrated limits");
  }
}

// open() must work on this disk, and leave one of these configurations as a whole.
Config opens_as(const Disk& disk, const std::set<Config>& allowed, const std::string& when) {
  SimFs fs(disk);
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, when + ", the next open()");
  Disk now = fs.now();
  no_temporaries(now, when + ", after the next open()");
  const Config got = {now[kName], now[kLimits]};
  if (!allowed.contains(got)) {
    bool main = false, limits = false;
    for (const Config& c : allowed) main = main || c.main == got.main, limits = limits || c.limits == got.limits;
    fail(when + ", after the next open(): " + show(now, kName) + " and " + show(now, kLimits) +
         (main && limits ? ", which don't belong together" : ", which is not one of the configurations it can be"));
  }
  return got;
}

// open() must work on this disk and finish the migration.
void recovers(const Disk& disk, const Migration& m, const std::string& when) {
  SimFs fs(disk);
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, when + ", the next open()");
  holds(fs.now(), kName, m.migrated.main, when + ", after the next open()");
  holds(fs.now(), kLimits, m.migrated.limits, when + ", after the next open()");
  holds(fs.now(), kBackup, m.original, when + ", after the next open()");
  no_temporaries(fs.now(), when + ", after the next open()");
}

// Rule 4 for save(): each file holds its old or its new contents, and the backup stays.
void save_rules(const Disk& disk, const std::set<Config>& allowed, const std::string& backup, const std::string& when) {
  const auto one_of = [&](const std::string& name, std::string Config::*part) {
    const auto it = disk.find(name);
    for (const Config& c : allowed) {
      if (it != disk.end() && it->second == c.*part) return;
    }
    fail(when + ": " + show(disk, name) + ", which is neither the old contents nor the new ones");
  };
  one_of(kName, &Config::main);
  one_of(kLimits, &Config::limits);
  holds(disk, kBackup, backup, when);
}

void migrates_v1() {
  SimFs fs({{kName, kV1}});
  ConfigStore store(fs, kName);
  require(ConfigStore::kVersion == 3, "kVersion must be 3");
  require_status(store.open(), Status::kOk, "open() of a version 1 file");
  holds(fs.now(), kName, kV1Migrated, "after open()");
  holds(fs.now(), kLimits, kV1Limits, "after open()");
  require(store.get("limit.force") == "80" && store.get("limit.door") == "shut=1" && store.get("limits") == "2", "get() of the limits");
  require(store.get("speed_um_s") == "430000" && store.get("timeout_ms") == "7000" && !store.get("speed") && !store.get("speed_mm_s"),
          "get() after migrating version 1");
  require(store.get("note") == "a=b #1", "get() of a value that contains =");
}

void migrates_v2() {
  SimFs fs({{kName, kV2}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open() of a version 2 file");
  holds(fs.now(), kName, kV2Migrated, "after open()");
  holds(fs.now(), kLimits, kNoLimits, "after open() of a file without limits");
  require(store.get("speed_um_s") == "75000" && store.get("timeout_ms") == "1250" && store.get("zone") == "", "get() after migrating version 2");
  SimFs none({{kName, "version=2\ncolor=red\n"}, {kLimits, "left over from a rollback"}});
  ConfigStore other(none, kName);
  require_status(other.open(), Status::kOk, "open() of a version 2 file without speed and timeout");
  holds(none.now(), kName, "version=3\ncolor=red\n", "settings that are missing stay missing");
  holds(none.now(), kLimits, kNoLimits, "a limits file next to a version 2 file means nothing");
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
  SimFs fs3({{kName, "version=3\ntimeout_ms=4294967295000\n"}, {kLimits, kNoLimits}});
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
    store.set("limit.speed", "3");
    require_status(store.save(), Status::kOk, "save()");
    holds(fs.now(), kBackup, original, "after save()");
    ConfigStore again(fs, kName);
    require_status(again.open(), Status::kOk, "open() again");
    holds(fs.now(), kBackup, original, "after opening the migrated file again");
    only_known_files(fs, "after open() and save()");
  }
}

void current_file_is_not_rewritten() {
  SimFs fs({{kName, kV2Migrated}, {kLimits, kV1Limits}});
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
  const std::vector<std::string> bad_limits = {"", "version=3", "version=2\nlimit.force=1\n", "version=4\n", "limit.force=1\n", "version=3\nlimit\n"};
  for (std::size_t i = 0; i <= bad_limits.size(); ++i) {
    Disk before = {{kName, kV2Migrated}, {kBackup, kV2}};
    if (i < bad_limits.size()) before[kLimits] = bad_limits[i];
    SimFs fs(before);
    ConfigStore store(fs, kName);
    const std::string what = i < bad_limits.size() ? "limits " + show(bad_limits[i]) : "no limits file";
    require_status(store.open(), Status::kCorrupt, "open() of a version 3 file with " + what);
    require(fs.now() == before, "open() changed files although it returned kCorrupt for " + what);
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
  holds(fs.now(), kLimits, kV1Limits, "after open()");
  store.set("note", std::string(50, 'n'));
  store.set("limit.note", std::string(50, 'l'));
  require_status(store.save(), Status::kOk, "save() when each write takes 5 bytes");
  ConfigStore again(fs, kName);
  require_status(again.open(), Status::kOk, "open() of the saved file");
  require(again.get("note") == std::string(50, 'n') && again.get("limit.note") == std::string(50, 'l'), "save() lost data when each write takes 5 bytes");
}

void temporary_files() {
  const Disk others = {{"press.cfg2.new.tmp", "a"}, {"other.cfg", "b"}, {"press.tmp", "c"}, {"press.cfg.notes", "d"}, {"press.cfg2.limits", "f"}, {"xpress.cfg.a.tmp", "e"}};
  for (const std::string& text : {kV1, kV2Migrated}) {
    Disk disk = others;
    disk[kName] = text;
    if (text == kV2Migrated) disk[kLimits] = kNoLimits;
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
  const Disk old_files = {{kBackup, "version=1\nolder=1\n"}, {kName + ".tmp", "version=3\nha"}, {kLimits, "version=3\nlimit.old=1\n"}};
  for (const bool with_old : {false, true}) {
    for (const Migration& m : {kFromV1, kFromV2}) {
      Disk disk = with_old ? old_files : Disk{};
      disk[kName] = m.original;
      SimFs fs(disk);
      fs.record = true;
      ConfigStore store(fs, kName);
      require_status(store.open(), Status::kOk, "open()");
      for (const Disk& state : fs.crash_states) {
        migration_rules(state, m, "power failure during open()", "version=3\nlimit.old=1\n");
        recovers(state, m, "power failure during open()");
      }
    }
  }
}

void power_failure_during_recovery() {
  const Migration& m = kFromV1;
  SimFs fs({{kName, m.original}, {kBackup, "version=1\nolder=1\n"}});
  fs.record = true;
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  std::set<Disk> seconds;
  for (const Disk& first : fs.crash_states) {
    SimFs second(first);
    second.record = true;
    ConfigStore again(second, kName);
    require_status(again.open(), Status::kOk, "open() after a power failure");
    seconds.merge(second.crash_states);
  }
  for (const Disk& state : seconds) {
    migration_rules(state, m, "second power failure, while open() recovers");
    recovers(state, m, "second power failure, while open() recovers");
  }
}

void open_is_on_the_disk() {
  SimFs fs({{kName, kV1}});
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  for (const Disk& state : fs.possible()) {
    holds(state, kName, kV1Migrated, "power failure after open() returned kOk");
    holds(state, kLimits, kV1Limits, "power failure after open() returned kOk");
    holds(state, kBackup, kV1, "power failure after open() returned kOk");
    opens_as(state, {kFromV1.migrated}, "power failure after open() returned kOk");
  }
}

// Three configurations that a store saves one after the other.
std::vector<Config> saved_configs() {
  std::vector<Config> c = {kFromV1.migrated};
  c.push_back({c[0].main + "shift=late\n", c[0].limits + "limit.shift=2\n"});
  c.push_back({c[0].main + "shift=early\n", c[0].limits + "limit.shift=1\n"});
  return c;
}
void set_shift(ConfigStore& store, int which) {
  store.set("shift", which == 1 ? "late" : "early");
  store.set("limit.shift", which == 1 ? "2" : "1");
}

void save_writes_both_files() {
  const auto configs = saved_configs();
  SimFs fs(disk_of(configs[0], kV1));
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  for (int i = 1; i <= 2; ++i) {
    set_shift(store, i);
    require_status(store.save(), Status::kOk, "save()");
    holds(fs.now(), kName, configs[i].main, "after save()");
    holds(fs.now(), kLimits, configs[i].limits, "after save()");
    for (const Disk& state : fs.possible()) {
      const std::string when = "power failure after save() returned kOk";
      save_rules(state, {configs[i]}, kV1, when);
      opens_as(state, {configs[i]}, when);
    }
  }
}

void power_failure_during_save() {
  const auto configs = saved_configs();
  SimFs fs(disk_of(configs[0], kV1));
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  fs.record = true;
  for (int i = 1; i <= 2; ++i) {
    set_shift(store, i);
    fs.crash_states.clear();
    require_status(store.save(), Status::kOk, "save()");
    const std::string when = "power failure during save() number " + std::to_string(i);
    for (const Disk& state : fs.crash_states) {
      save_rules(state, {configs[i - 1], configs[i]}, kV1, when);
      opens_as(state, {configs[i - 1], configs[i]}, when);
    }
  }
}

void power_failure_while_recovering_a_save() {
  const auto configs = saved_configs();
  SimFs fs(disk_of(configs[0], kV1));
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  set_shift(store, 1);
  fs.record = true;
  require_status(store.save(), Status::kOk, "save()");
  std::set<Disk> seconds;
  for (const Disk& first : fs.crash_states) {
    SimFs second(first);
    second.record = true;
    ConfigStore again(second, kName);
    require_status(again.open(), Status::kOk, "open() after a power failure during save()");
    Disk now = second.now();
    const Config got = {now[kName], now[kLimits]};
    for (const Disk& state : second.possible()) opens_as(state, {got}, "second power failure, after open() recovered from the first");
    seconds.merge(second.crash_states);
  }
  for (const Disk& state : seconds) {
    save_rules(state, {configs[0], configs[1]}, kV1, "second power failure, while open() recovers a save()");
    opens_as(state, {configs[0], configs[1]}, "second power failure, while open() recovers a save()");
  }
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
  require(!fs.now().contains(kLimits), "the limits file is still there after rollback()");
  for (const Disk& state : fs.possible()) {
    holds(state, kName, kV1, "power failure after rollback() returned kOk");
    require(!state.contains(kBackup), "power failure after rollback() returned kOk: the backup is back");
    require(!state.contains(kLimits), "power failure after rollback() returned kOk: the limits file is back");
    recovers(state, kFromV1, "power failure after rollback() returned kOk");
  }
  require_status(store.rollback(), Status::kNotFound, "a second rollback()");
  holds(fs.now(), kName, kV1, "after a second rollback()");
  require_status(store.open(), Status::kOk, "open() after rollback()");
  holds(fs.now(), kName, kV1Migrated, "migrated again after rollback()");
  holds(fs.now(), kLimits, kV1Limits, "migrated again after rollback()");
  holds(fs.now(), kBackup, kV1, "migrated again after rollback()");
}

// rollback() on this disk, with every power failure during and after it.
// `before` are the configurations that the disk can stand for.
void rolls_back(const Disk& disk, const std::set<Config>& before, const std::string& when) {
  SimFs fs(disk);
  fs.record = true;
  ConfigStore store(fs, kName);
  const Status status = store.rollback();
  if (!disk.contains(kBackup)) {
    require_status(status, Status::kNotFound, when + ", then rollback() without a backup");
    require(fs.now() == disk, when + ", then rollback() without a backup changed files");
    return;
  }
  require_status(status, Status::kOk, when + ", then rollback()");
  holds(fs.now(), kName, kV1, when + ", then rollback()");
  require(!fs.now().contains(kBackup) && !fs.now().contains(kLimits), when + ", then rollback(): the backup or the limits file is still there");
  for (const Disk& state : fs.possible()) {
    holds(state, kName, kV1, when + ", then rollback(), then a power failure");
    recovers(state, kFromV1, when + ", then rollback(), then a power failure");
  }
  std::set<Config> allowed = before;
  allowed.insert(kFromV1.migrated);
  for (const Disk& state : fs.crash_states) opens_as(state, allowed, when + ", then a power failure during rollback()");
}

void power_failure_during_rollback() {
  SimFs fs(disk_of(kFromV1.migrated, kV1));
  fs.record = true;
  ConfigStore store(fs, kName);
  require_status(store.rollback(), Status::kOk, "rollback()");
  for (const Disk& state : fs.crash_states) {
    migration_rules(state, kFromV1, "power failure during rollback()");
    recovers(state, kFromV1, "power failure during rollback()");
  }
}

void rollback_after_a_power_failure() {
  {
    SimFs fs({{kName, kV1}});
    fs.record = true;
    ConfigStore store(fs, kName);
    require_status(store.open(), Status::kOk, "open()");
    for (const Disk& state : fs.crash_states) rolls_back(state, {}, "power failure during open()");
  }
  const auto configs = saved_configs();
  SimFs fs(disk_of(configs[0], kV1));
  ConfigStore store(fs, kName);
  require_status(store.open(), Status::kOk, "open()");
  set_shift(store, 1);
  fs.record = true;
  require_status(store.save(), Status::kOk, "save()");
  for (const Disk& state : fs.crash_states) rolls_back(state, {configs[0], configs[1]}, "power failure during save()");
}

void rollback_after_a_failed_save() {
  const auto configs = saved_configs();
  for (long i = 0;; ++i) {
    SimFs fs(disk_of(configs[0], kV1));
    ConfigStore store(fs, kName);
    require_status(store.open(), Status::kOk, "open()");
    set_shift(store, 1);
    const long first = fs.operations;
    const std::size_t logged = fs.log.size();
    fs.fail_at = first + i;
    (void)store.save();
    if (fs.operations <= first + i) return;
    fs.fail_at = -1;
    const std::string when = "save() when \"" + fs.log[logged + static_cast<std::size_t>(i)] + "\" fails, then rollback()";
    require_status(store.rollback(), Status::kOk, when);
    holds(fs.now(), kName, kV1, when);
    for (const Disk& state : fs.possible()) recovers(state, kFromV1, when + ", then a power failure");
    recovers(fs.now(), kFromV1, when);
  }
}

// Calls, errors and power failures in random order, on one disk.
void random_histories() {
  for (unsigned seed = 1; seed <= 250; ++seed) {
    std::mt19937 rng(seed * 6151u);
    const auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const std::string start = "seed " + std::to_string(seed) + ": ";
    auto fs = std::make_unique<SimFs>(Disk{{kName, kV1}});
    auto store = std::make_unique<ConfigStore>(*fs, kName);
    require_status(store->open(), Status::kOk, start + "open()");
    Config current = kFromV1.migrated;
    int value = 0;
    std::string history;
    for (int step = 0; step < 12; ++step) {
      // Up to three saves or rollbacks, which can fail; then open(), maybe after a power failure.
      std::set<Config> allowed = {current};
      bool gone = false;  // after rollback()
      const int calls = 1 + pick(3);
      for (int i = 0; i < calls && !gone; ++i) {
        const bool save = pick(4) != 0;
        Config next = kFromV1.migrated;
        if (save) {
          ++value;
          store->set("shift", std::to_string(value));
          store->set("limit.shift", std::to_string(value));
          next.main += "shift=" + std::to_string(value) + "\n";
          next.limits += "limit.shift=" + std::to_string(value) + "\n";
        }
        if (pick(2) == 0) fs->fail_at = fs->operations + pick(16);
        fs->crash_states.clear();
        fs->record = i + 1 == calls && pick(2) == 0;
        const Status status = save ? store->save() : store->rollback();
        fs->fail_at = -1;
        history += save ? " save" : " rollback";
        history += status == Status::kOk ? "," : status == Status::kIoError ? " (fails)," : " (other),";
        require(status == Status::kOk || status == Status::kIoError, start + "a call returned " + name_of(status) + ", after" + history);
        const std::set<Config> before = allowed;
        if (status == Status::kOk) allowed.clear();
        allowed.insert(next);
        gone = !save;
        if (fs->record && !fs->crash_states.empty()) {
          allowed.insert(before.begin(), before.end());
          auto state = fs->crash_states.begin();
          std::advance(state, pick(static_cast<int>(fs->crash_states.size())));
          fs = std::make_unique<SimFs>(Disk(*state));
          history += " power failure during it,";
          break;
        }
      }
      if (pick(3) == 0) {
        const auto states = fs->possible();
        auto state = states.begin();
        std::advance(state, pick(static_cast<int>(states.size())));
        fs = std::make_unique<SimFs>(Disk(*state));
        history += " power failure,";
      }
      if (pick(3) == 0) {
        // open() that fails or is interrupted changes nothing about what is allowed.
        ConfigStore interrupted(*fs, kName);
        fs->fail_at = fs->operations + pick(12);
        (void)interrupted.open();
        fs->fail_at = -1;
        history += " open (with an error),";
      }
      store = std::make_unique<ConfigStore>(*fs, kName);
      history += " open;";
      const std::string when = start + "after" + history;
      require_status(store->open(), Status::kOk, when);
      Disk now = fs->now();
      no_temporaries(now, when);
      current = {now[kName], now[kLimits]};
      if (!allowed.contains(current)) fail(when + " wrong configuration: " + show(now, kLimits) + " with " + show(current.main.substr(kV1Migrated.size() - 6)));
      holds(now, kBackup, kV1, when);
    }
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
        disk, nothing, open, [](const Disk& d, const std::string& when) { migration_rules(d, kFromV1, when); recovers(d, kFromV1, when); },
        [](const Disk& d, const std::string& when) {
          holds(d, kName, kV1Migrated, when);
          holds(d, kLimits, kV1Limits, when);
          holds(d, kBackup, kV1, when);
        },
        "open()");
  }
}

void errors_during_save() {
  const auto configs = saved_configs();
  with_each_failure(
      disk_of(configs[0], kV1),
      [](ConfigStore& s) {
        const Status status = s.open();
        set_shift(s, 1);
        return status;
      },
      [](ConfigStore& s) { return s.save(); },
      [&](const Disk& d, const std::string& when) {
        save_rules(d, {configs[0], configs[1]}, kV1, when);
        opens_as(d, {configs[0], configs[1]}, when);
      },
      [&](const Disk& d, const std::string& when) {
        save_rules(d, {configs[1]}, kV1, when);
        opens_as(d, {configs[1]}, when);
      },
      "save()");
}

void errors_during_rollback() {
  with_each_failure(
      disk_of(kFromV1.migrated, kV1), [](ConfigStore&) { return Status::kOk; }, [](ConfigStore& s) { return s.rollback(); },
      [](const Disk& d, const std::string& when) { migration_rules(d, kFromV1, when); recovers(d, kFromV1, when); },
      [](const Disk& d, const std::string& when) {
        holds(d, kName, kV1, when);
        require(!d.contains(kBackup), when + ": the backup is still there");
        recovers(d, kFromV1, when);
      },
      "rollback()");
}

void full_disk() {
  const std::size_t least = kV1.size() + kV1Migrated.size() + kV1Limits.size();
  for (std::size_t space = 0; space < least + 10000; space += space < least ? 9 : 5000) {
    SimFs fs({{kName, kV1}});
    fs.space = space;
    fs.record = true;
    ConfigStore store(fs, kName);
    const std::string when = "open() with " + std::to_string(space) + " bytes left on the disk";
    const Status status = store.open();
    if (space < least) require_status(status, Status::kIoError, when);
    if (space > least + 4000) require_status(status, Status::kOk, when);
    migration_rules(fs.now(), kFromV1, when);
    for (const Disk& state : fs.crash_states) migration_rules(state, kFromV1, when + ", then a power failure");
  }
  const auto configs = saved_configs();
  for (std::size_t space = 0; space < 2 * configs[1].main.size(); space += 11) {
    SimFs fs(disk_of(configs[0], kV1));
    ConfigStore store(fs, kName);
    require_status(store.open(), Status::kOk, "open()");
    set_shift(store, 1);
    fs.space = space;
    const std::string when = "save() with " + std::to_string(space) + " bytes left on the disk";
    const Status status = store.save();
    if (space < configs[1].main.size()) require_status(status, Status::kIoError, when);
    save_rules(fs.now(), {configs[0], configs[1]}, kV1, when);
    opens_as(fs.now(), {configs[0], configs[1]}, when);
    fs.space = 10000;
    require_status(store.save(), Status::kOk, when + ", then after making room");
    save_rules(fs.now(), {configs[1]}, kV1, when + ", then after making room");
  }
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
    {"save_writes_both_files", save_writes_both_files},
    {"power_failure_during_save", power_failure_during_save},
    {"power_failure_while_recovering_a_save", power_failure_while_recovering_a_save},
    {"rollback_restores", rollback_restores},
    {"power_failure_during_rollback", power_failure_during_rollback},
    {"rollback_after_a_power_failure", rollback_after_a_power_failure},
    {"rollback_after_a_failed_save", rollback_after_a_failed_save},
    {"errors_during_open", errors_during_open},
    {"errors_during_save", errors_during_save},
    {"errors_during_rollback", errors_during_rollback},
    {"full_disk", full_disk},
    {"random_histories", random_histories},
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
