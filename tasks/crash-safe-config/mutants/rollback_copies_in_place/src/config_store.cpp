#include "cfg/config_store.hpp"

#include <charconv>
#include <cstdint>
#include <utility>

namespace cfg {

namespace {

bool is_comment(std::string_view line) { return line.empty() || line.front() == '#'; }

std::string_view key_of(std::string_view line) { return line.substr(0, line.find('=')); }

std::string_view value_of(std::string_view line) { return line.substr(line.find('=') + 1); }

std::optional<std::uint32_t> parse_number(std::string_view text) {
  std::uint32_t number = 0;
  const char* const end = text.data() + text.size();
  const auto [stop, error] = std::from_chars(text.data(), end, number);
  if (error != std::errc{} || stop != end) return std::nullopt;
  return number;
}

// Splits a file into lines. Empty if it isn't in the format of docs/format.md.
std::optional<std::vector<std::string>> parse(std::string_view text) {
  if (text.empty() || text.back() != '\n') return std::nullopt;
  std::vector<std::string> lines;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    const std::string_view line = text.substr(0, end);
    if (!is_comment(line) && (line.front() == '=' || line.find('=') == std::string_view::npos)) return std::nullopt;
    lines.emplace_back(line);
    text.remove_prefix(end + 1);
  }
  if (is_comment(lines[0]) || key_of(lines[0]) != "version") return std::nullopt;
  return lines;
}

std::string* find(std::vector<std::string>& lines, std::string_view key) {
  for (std::string& line : lines) {
    if (!is_comment(line) && key_of(line) == key) return &line;
  }
  return nullptr;
}

// Version 1 to 2. False if a value isn't a number.
bool migrate_to_v2(std::vector<std::string>& lines) {
  if (std::string* line = find(lines, "speed")) {
    const auto speed = parse_number(value_of(*line));
    if (!speed) return false;
    *line = "speed_mm_s=" + std::to_string(*speed);
  }
  if (std::string* line = find(lines, "timeout")) {
    const auto seconds = parse_number(value_of(*line));
    if (!seconds) return false;
    *line = "timeout_ms=" + std::to_string(*seconds * std::uint64_t{1000});
  }
  lines[0] = "version=2";
  return true;
}

// Whether the version 2 settings that version 3 keeps as they are have valid values.
bool valid_v2(std::vector<std::string>& lines) {
  const std::string* line = find(lines, "timeout_ms");
  return line == nullptr || parse_number(value_of(*line)).has_value();
}

// Version 2 to 3. False if a value isn't a number.
bool migrate_to_v3(std::vector<std::string>& lines) {
  if (std::string* line = find(lines, "speed_mm_s")) {
    const auto speed = parse_number(value_of(*line));
    if (!speed) return false;
    *line = "speed_um_s=" + std::to_string(*speed * std::uint64_t{1000});
  }
  lines[0] = "version=3";
  return true;
}

std::string join(const std::vector<std::string>& lines) {
  std::string text;
  for (const std::string& line : lines) text += line + "\n";
  return text;
}

}  // namespace

ConfigStore::ConfigStore(Fs& fs, std::string name) : fs_(fs), name_(std::move(name)) {}

Status ConfigStore::open() {
  const auto text = fs_.read(name_);
  if (!text) return Status::kNotFound;
  auto lines = parse(*text);
  if (!lines) return Status::kCorrupt;
  const auto version = parse_number(value_of(lines->front()));
  if (!version || *version < 1) return Status::kCorrupt;
  if (*version > kVersion) return Status::kTooNew;
  if (*version == 1 && !migrate_to_v2(*lines)) return Status::kCorrupt;
  if (*version == 2 && !valid_v2(*lines)) return Status::kCorrupt;
  if (*version <= 2 && !migrate_to_v3(*lines)) return Status::kCorrupt;

  for (const std::string& file : fs_.list()) {
    if (file.starts_with(name_ + ".") && file.ends_with(".tmp") && !fs_.remove(file)) return Status::kIoError;
  }
  if (*version < kVersion) {
    // The backup must be on the disk, under its name, before the rename that
    // replaces the original. replace() ends with a sync of the directory.
    if (!replace(backup_name(), *text)) return Status::kIoError;
    if (!replace(name_, join(*lines))) return Status::kIoError;
  } else if (!fs_.sync_dir()) {
    // An earlier call can have replaced the file and then failed to sync.
    return Status::kIoError;
  }
  lines_ = std::move(*lines);
  return Status::kOk;
}

std::optional<std::string> ConfigStore::get(std::string_view key) const {
  for (const std::string& line : lines_) {
    if (!is_comment(line) && key_of(line) == key) return std::string(value_of(line));
  }
  return std::nullopt;
}

void ConfigStore::set(std::string_view key, std::string_view value) {
  std::string text = std::string(key) + "=" + std::string(value);
  if (std::string* line = find(lines_, key)) {
    *line = std::move(text);
  } else {
    lines_.push_back(std::move(text));
  }
}

Status ConfigStore::save() { return replace(name_, join(lines_)) ? Status::kOk : Status::kIoError; }

Status ConfigStore::rollback() {
  if (!fs_.read(backup_name())) return Status::kNotFound;
  const auto file = fs_.create(name_);
  if (!file) return Status::kIoError;
  const std::string original = *fs_.read(backup_name());
  for (std::string_view rest = original; !rest.empty();) {
    const auto taken = file->write(rest);
    if (!taken) return Status::kIoError;
    rest.remove_prefix(*taken);
  }
  return file->sync() && fs_.remove(backup_name()) && fs_.sync_dir() ? Status::kOk : Status::kIoError;
}

// Gives a file new contents in one step, and waits until they are on the disk.
bool ConfigStore::replace(const std::string& name, const std::string& contents) {
  const std::string temporary = name + ".tmp";
  {
    const auto file = fs_.create(temporary);
    if (!file) return false;
    for (std::string_view rest = contents; !rest.empty();) {
      const auto taken = file->write(rest);
      if (!taken) return false;
      rest.remove_prefix(*taken);
    }
    if (!file->sync()) return false;
  }
  return fs_.rename(temporary, name) && fs_.sync_dir();
}

}  // namespace cfg
