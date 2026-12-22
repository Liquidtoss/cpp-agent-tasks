#pragma once

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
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

  // Creates a sequence with the same tokens as `seq`, sharing its blocks.
  // Always succeeds.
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

  // Blocks that no sequence uses but that are still in the prefix cache.
  std::size_t idle_blocks() const { return idle_.size(); }

  // Whether the block is in the prefix cache, in use or idle.
  bool is_cached(BlockId block) const { return blocks_.at(block).cached; }

 private:
  struct Block {
    std::size_t users = 0;  // sequences that use it
    std::uint64_t last_use = 0;
    bool cached = false;
    // What the block holds. Set only while it is cached. `previous` is the
    // cached block before it. It can't be evicted first: every sequence that
    // uses a block uses the ones before it too, so they go idle later.
    std::optional<BlockId> previous;
    std::uint64_t hash = 0;
    std::vector<Token> tokens;
    std::list<BlockId>::iterator idle_position;  // valid only while idle
  };

  struct Sequence {
    std::vector<BlockId> blocks;
    std::vector<Token> tokens;
  };

  std::uint64_t hash_after(std::optional<BlockId> previous, std::span<const Token> tokens) const;
  std::optional<BlockId> find_cached(std::optional<BlockId> previous, std::span<const Token> tokens) const;
  std::vector<BlockId> cached_prefix(std::span<const Token> prompt) const;
  BlockId take_block();
  void use(BlockId block);
  void let_go(BlockId block);
  void write_tokens(Sequence& s, std::span<const Token> tokens);
  void cache_last_block(Sequence& s);

  std::size_t block_tokens_;
  BlockStore& store_;
  const PrefixHasher& hasher_;
  std::vector<Block> blocks_;
  std::vector<BlockId> free_;
  std::list<BlockId> idle_;  // the block that has been idle the longest is first
  std::unordered_multimap<std::uint64_t, BlockId> cache_;
  std::map<SeqId, Sequence> sequences_;
  SeqId next_seq_ = 1;
  std::uint64_t uses_ = 0;
};

}  // namespace kv
