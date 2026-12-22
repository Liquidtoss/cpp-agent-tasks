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
    *line = "timeout_ms=" + std::to_string(*seconds * 1000);
  }
  lines[0] = "version=2";
  return true;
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
  lines_ = std::move(*lines);
  return *version == kVersion ? Status::kOk : save();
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

Status ConfigStore::save() {
  const auto file = fs_.create(name_);
  if (!file) return Status::kIoError;
  for (const std::string& line : lines_) file->write(line + "\n");
  return Status::kOk;
}

}  // namespace cfg
