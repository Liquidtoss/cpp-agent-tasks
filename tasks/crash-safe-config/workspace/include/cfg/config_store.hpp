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

// The machine's configuration, kept in the file `name`.
class ConfigStore {
 public:
  static constexpr int kVersion = 2;

  ConfigStore(Fs& fs, std::string name);

  // Loads the file. Migrates it first if it has an older version.
  Status open();

  // The value of a setting. Empty if it isn't set.
  std::optional<std::string> get(std::string_view key) const;

  // Changes a setting in memory, or adds it at the end.
  void set(std::string_view key, std::string_view value);

  // Writes the settings to the file.
  Status save();

 private:
  Fs& fs_;
  std::string name_;
  std::vector<std::string> lines_;  // without the newline; the version line is first
};

}  // namespace cfg
