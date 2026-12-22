// A simple in-memory Fs for tests. Every call succeeds, and nothing is ever lost.
#pragma once

#include <map>
#include <memory>
#include <string>

#include "cfg/fs.hpp"

class MemFs final : public cfg::Fs {
 public:
  std::optional<std::string> read(const std::string& name) override {
    const auto it = files.find(name);
    if (it == files.end()) return std::nullopt;
    return *it->second;
  }
  std::unique_ptr<cfg::File> create(const std::string& name) override {
    auto& contents = files[name];
    if (!contents) contents = std::make_shared<std::string>();
    contents->clear();
    return std::make_unique<Handle>(contents);
  }
  bool rename(const std::string& from, const std::string& to) override {
    const auto it = files.find(from);
    if (it == files.end()) return false;
    const auto contents = it->second;
    files.erase(it);
    files[to] = contents;
    return true;
  }
  bool remove(const std::string& name) override { return files.erase(name) > 0; }
  std::vector<std::string> list() override {
    std::vector<std::string> names;
    for (const auto& [name, _] : files) names.push_back(name);
    return names;
  }
  bool sync_dir() override { return true; }

  void put(const std::string& name, const std::string& text) { files[name] = std::make_shared<std::string>(text); }

  std::map<std::string, std::shared_ptr<std::string>> files;

 private:
  struct Handle final : cfg::File {
    explicit Handle(std::shared_ptr<std::string> c) : contents(std::move(c)) {}
    std::optional<std::size_t> write(std::string_view data) override {
      contents->append(data);
      return data.size();
    }
    bool sync() override { return true; }
    std::shared_ptr<std::string> contents;
  };
};
