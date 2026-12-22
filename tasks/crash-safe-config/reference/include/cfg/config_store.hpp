#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cfg/fs.hpp"

namespace cfg {

enum class Status {
  kOk,
  kNotFound,  // the file doesn't exist
  kCorrupt,   // the file doesn't follow docs/format.md
  kTooNew,    // the file has a version this code doesn't know
  kIoError,   // a file couldn't be written
};

// The machine's configuration, kept in the files `name` and `name`.limits.
class ConfigStore {
 public:
  static constexpr int kVersion = 3;

  ConfigStore(Fs& fs, std::string name);

  // Loads the file. Migrates it first if it has an older version, and keeps the
  // original in `<name>.bak`. Safe against a power failure at any moment.
  Status open();

  // The value of a setting. Empty if it isn't set.
  std::optional<std::string> get(std::string_view key) const;

  // Changes a setting in memory, or adds it at the end.
  void set(std::string_view key, std::string_view value);

  // Writes the settings to both files. After a power failure or an error, the
  // next open() finds either all the old settings or all the new ones.
  Status save();

  // Puts the file from before the last migration back, and removes the backup
  // and the limits file.
  // kNotFound if there is no backup.
  Status rollback();

 private:
  using Lines = std::vector<std::string>;  // without the newline; the version line is first

  bool write_new(const std::string& name, const std::string& contents);
  bool replace_both(const std::string& main, const std::string& limits);
  bool finish_interrupted();

  std::string limits_name() const { return name_ + ".limits"; }
  std::string backup_name() const { return name_ + ".bak"; }
  std::string journal_name() const { return name_ + ".journal.tmp"; }

  Fs& fs_;
  std::string name_;
  Lines main_;    // the file `name_`
  Lines limits_;  // the file limits_name()
};

}  // namespace cfg
