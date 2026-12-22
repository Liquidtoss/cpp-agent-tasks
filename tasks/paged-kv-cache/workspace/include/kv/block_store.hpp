// Owned by the runtime team.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace kv {

using Token = std::int32_t;
using BlockId = std::uint32_t;  // 0 up to num_blocks - 1
using CopyId = std::uint64_t;

// Device memory, seen as num_blocks blocks of block_tokens tokens.
class BlockStore {
 public:
  virtual ~BlockStore() = default;
  // Computes and stores the vectors of one token.
  virtual void write(BlockId block, std::size_t offset, Token token) = 0;
  // Starts to copy the first `count` tokens of `from` to the same places in `to`,
  // and returns a number for this copy that is never used again. The device
  // copies in the background, and the copies finish in any order. The runtime
  // reports each one to KvCache::on_copy_finished(), some time after copy()
  // returned, on the scheduler thread.
  //
  // Until a copy has finished, nothing may be written to the first `count`
  // tokens of either block, by write() or by another copy. Everything else is
  // safe: a copy first waits for unfinished copies into its source, and the
  // model waits for unfinished copies into the blocks it reads.
  virtual CopyId copy(BlockId to, BlockId from, std::size_t count) = 0;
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
