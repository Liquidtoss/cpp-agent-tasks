#include "cfg/config_store.hpp"

#include <algorithm>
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

template <class Lines>
auto find(Lines& lines, std::string_view key) -> decltype(lines.data()) {
  for (auto& line : lines) {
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

bool is_limit(std::string_view key) { return key.starts_with("limit."); }

// Moves the limits out of `lines`, into the lines of the limits file.
std::vector<std::string> take_limits(std::vector<std::string>& lines) {
  const auto rest = std::stable_partition(lines.begin(), lines.end(), [](const std::string& line) {
    return is_comment(line) || !is_limit(key_of(line));
  });
  std::vector<std::string> limits = {"version=3"};
  limits.insert(limits.end(), rest, lines.end());
  lines.erase(rest, lines.end());
  return limits;
}

std::string join(const std::vector<std::string>& lines) {
  std::string text;
  for (const std::string& line : lines) text += line + "\n";
  return text;
}

}  // namespace

ConfigStore::ConfigStore(Fs& fs, std::string name) : fs_(fs), name_(std::move(name)) {}

Status ConfigStore::open() {
  for (const std::string& file : fs_.list()) {
    if (file.starts_with(name_ + ".") && file.ends_with(".tmp") && !fs_.remove(file)) return Status::kIoError;
  }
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

  Lines limits;
  if (*version == kVersion) {
    const auto limits_text = fs_.read(limits_name());
    auto parsed = limits_text ? parse(*limits_text) : std::nullopt;
    if (!parsed || parse_number(value_of(parsed->front())) != kVersion) return Status::kCorrupt;
    limits = std::move(*parsed);
  } else {
    limits = take_limits(*lines);
  }

  for (const std::string& file : fs_.list()) {
    if (file.starts_with(name_ + ".") && file.ends_with(".tmp") && !fs_.remove(file)) return Status::kIoError;
  }
  if (*version < kVersion) {
    // The backup must be on the disk, under its name, before the journal is:
    // from then on, the original can be replaced.
    if (!write_new(backup_name(), *text) || !fs_.sync_dir()) return Status::kIoError;
    if (!replace_both(join(*lines), join(limits))) return Status::kIoError;
  }
  main_ = std::move(*lines);
  limits_ = std::move(limits);
  return Status::kOk;
}

std::optional<std::string> ConfigStore::get(std::string_view key) const {
  const std::string* line = find(is_limit(key) ? limits_ : main_, key);
  if (line == nullptr) return std::nullopt;
  return std::string(value_of(*line));
}

void ConfigStore::set(std::string_view key, std::string_view value) {
  std::string text = std::string(key) + "=" + std::string(value);
  Lines& lines = is_limit(key) ? limits_ : main_;
  if (std::string* line = find(lines, key)) {
    *line = std::move(text);
  } else {
    lines.push_back(std::move(text));
  }
}

Status ConfigStore::save() { return replace_both(join(main_), join(limits_)) ? Status::kOk : Status::kIoError; }

Status ConfigStore::rollback() {
  if (!fs_.read(backup_name())) return Status::kNotFound;
  // A journal left behind would undo the rollback at the next open(). Removing
  // it isn't enough, because the two files may not belong together yet.
  if (!finish_interrupted()) return Status::kIoError;
  // The original is back in one step. The limits go last: until then, the
  // version 3 file still needs them.
  const bool done = fs_.rename(backup_name(), name_) && fs_.sync_dir() &&
                    (!fs_.read(limits_name()) || fs_.remove(limits_name())) && fs_.sync_dir();
  return done ? Status::kOk : Status::kIoError;
}

// Gives a file new contents in one step. The caller syncs the directory.
bool ConfigStore::write_new(const std::string& name, const std::string& contents) {
  const std::string temporary = name + ".new.tmp";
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
  return fs_.rename(temporary, name);
}

// Replaces both files as one change. A journal with the new contents of both is
// written first. Once it is on the disk under its name, the change will happen:
// if this call doesn't finish it, finish_interrupted() does.
bool ConfigStore::replace_both(const std::string& main, const std::string& limits) {
  return write_new(journal_name(), std::to_string(main.size()) + "\n" + main + limits) && fs_.sync_dir() &&
         finish_interrupted();
}

// Does what the journal says, if there is one. The journal is always complete,
// because write_new() renames only complete files.
bool ConfigStore::finish_interrupted() {
  const auto journal = fs_.read(journal_name());
  if (!journal) return true;
  // A call that failed can have left the journal's name unsynced.
  if (!fs_.sync_dir()) return false;
  const std::size_t start = journal->find('\n') + 1;
  const std::size_t size = std::stoul(*journal);
  return write_new(limits_name(), journal->substr(start + size)) && write_new(name_, journal->substr(start, size)) &&
         fs_.sync_dir() &&  // both files must be in place before the journal goes
         fs_.remove(journal_name()) && fs_.sync_dir();
}

}  // namespace cfg
