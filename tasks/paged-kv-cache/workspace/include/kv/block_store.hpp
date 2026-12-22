// Owned by the runtime team.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace kv {

using Token = std::int32_t;
using BlockId = std::uint32_t;  // 0 up to num_blocks - 1

// Device memory, seen as num_blocks blocks of block_tokens tokens.
class BlockStore {
 public:
  virtual ~BlockStore() = default;
  // Computes and stores the vectors of one token.
  virtual void write(BlockId block, std::size_t offset, Token token) = 0;
  // Copies the first `count` tokens of `from` to the same places in `to`.
  virtual void copy(BlockId to, BlockId from, std::size_t count) = 0;
};

// Hashes one full block, given the hash of the block before it (0 for the
// first block). It is fast, not perfect: different blocks can get equal hashes.
class PrefixHasher {
 public:
  virtual ~PrefixHasher() = default;
  virtual std::uint64_t hash(std::uint64_t previous, std::span<const Token> block) const = 0;
};

class FnvHasher final : public PrefixHasher {
 public:
  std::uint64_t hash(std::uint64_t previous, std::span<const Token> block) const override {
    std::uint64_t h = 1469598103934665603ull ^ previous;
    for (const Token t : block) {
      h ^= static_cast<std::uint32_t>(t);
      h *= 1099511628211ull;
    }
    return h;
  }
};

}  // namespace kv
