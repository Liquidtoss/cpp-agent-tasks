// Basic checks on a disk where nothing goes wrong. Run with ctest.
#include <cstdio>
#include <cstdlib>

#include "cfg/config_store.hpp"
#include "mem_fs.hpp"

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  using cfg::Status;
  MemFs fs;
  {
    cfg::ConfigStore store(fs, "machine.cfg");
    expect(store.open() == Status::kNotFound, "no file yet");
    fs.put("machine.cfg", "version=1\nspeed 5\n");
    expect(store.open() == Status::kCorrupt, "a line without = is corrupt");
    fs.put("machine.cfg", "version=99\n");
    expect(store.open() == Status::kTooNew, "version 99 is too new");
  }
  fs.put("machine.cfg", "version=1\n# line 4\nname=tray lift\nlimit.force=80\ntimeout=2\n");
  {
    cfg::ConfigStore store(fs, "machine.cfg");
    expect(store.open() == Status::kOk, "opens a version 1 file");
    expect(store.get("name") == "tray lift", "reads a setting");
    expect(store.get("timeout_ms") == "2000", "the timeout is in milliseconds after the migration");
    expect(!store.get("color").has_value(), "a setting that isn't there");
    expect(store.get("limit.force") == "80", "reads a limit");
    store.set("name", "lift A");
    store.set("limit.force", "75");
    store.set("color", "blue");
    expect(store.save() == Status::kOk, "saves");
  }
  cfg::ConfigStore again(fs, "machine.cfg");
  expect(again.open() == Status::kOk, "opens the saved file");
  expect(again.get("name") == "lift A" && again.get("color") == "blue" && again.get("limit.force") == "75", "the changes were saved");

  if (failures == 0) std::puts("all basic checks passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
