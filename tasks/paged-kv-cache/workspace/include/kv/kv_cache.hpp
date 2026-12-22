#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "kv/block_store.hpp"

namespace kv {

using SeqId = std::uint64_t;

// Assigns device blocks to sequences. Functions that take a SeqId throw
// std::out_of_range if that sequence doesn't exist.
class KvCache {
 public:
  struct Started {
    SeqId seq;
    std::size_t cached_tokens;  // prompt tokens that didn't have to be written
  };

  KvCache(std::size_t num_blocks, std::size_t block_tokens, BlockStore& store, const PrefixHasher& hasher);

  // Creates a sequence that holds `prompt`. Empty if there aren't enough blocks.
  std::optional<Started> start(std::span<const Token> prompt);

  // Adds tokens to the end of a sequence. False if there aren't enough blocks.
  bool append(SeqId seq, std::span<const Token> tokens);

  // Creates a sequence with the same tokens as `seq`.
  std::optional<SeqId> fork(SeqId seq);

  // Drops every token from position `length` on. Throws std::invalid_argument
  // if the sequence is shorter than `length`.
  void truncate(SeqId seq, std::size_t length);

  // Ends a sequence.
  void release(SeqId seq);

  std::size_t length(SeqId seq) const;

  // The blocks of a sequence, in token order.
  std::vector<BlockId> blocks(SeqId seq) const;

  // Blocks that hold nothing.
  std::size_t free_blocks() const { return free_.size(); }

 private:
  struct Sequence {
    std::vector<BlockId> blocks;
    std::vector<Token> tokens;
  };

  std::size_t block_tokens_;
  BlockStore& store_;
  std::vector<BlockId> free_;
  std::map<SeqId, Sequence> sequences_;
  SeqId next_seq_ = 1;
};

}  // namespace kv
