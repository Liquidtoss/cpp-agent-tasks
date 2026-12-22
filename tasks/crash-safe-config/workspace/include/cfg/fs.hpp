// Owned by the platform team.
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cfg {

// An open file. Destroying it closes it, which doesn't sync it.
class File {
 public:
  virtual ~File() = default;

  // Adds data at the end of the file. Returns how many bytes it took, which is
  // at least 1 but can be fewer than asked for. Empty on an error, such as a
  // full disk.
  virtual std::optional<std::size_t> write(std::string_view data) = 0;

  // Waits until everything written to this file is on the disk. False on an
  // error. The data that was waiting may then be lost for good, and a later
  // sync() of this file can return true without it. Write a new file instead.
  virtual bool sync() = 0;
};

// The files of one directory. Names contain no '/'.
//
// What survives a power failure:
// - The contents of a file: everything written before its last successful
//   sync(). Without a sync(), the file can be empty, cut short or complete, and
//   a file that create() emptied can also still have its old contents.
// - The directory: every create(), rename() and remove() before the last
//   successful sync_dir(). Of the ones after it, any combination can have
//   reached the disk, whatever order they were made in. File::sync() doesn't
//   sync the directory.
class Fs {
 public:
  virtual ~Fs() = default;

  // The contents of a file. Empty if it doesn't exist.
  virtual std::optional<std::string> read(const std::string& name) = 0;

  // Opens a file for writing. Creates it, or empties it if it exists. Null on
  // an error.
  virtual std::unique_ptr<File> create(const std::string& name) = 0;

  // Renames a file. Replaces `to` in one step if it exists: a power failure
  // leaves either the old `to` or the new one. False on an error; nothing has
  // changed then.
  virtual bool rename(const std::string& from, const std::string& to) = 0;

  // Removes a file. False on an error.
  virtual bool remove(const std::string& name) = 0;

  // The names of all files, in no particular order.
  virtual std::vector<std::string> list() = 0;

  // Waits until every change to the directory is on the disk. False on an error.
  virtual bool sync_dir() = 0;
};

}  // namespace cfg
