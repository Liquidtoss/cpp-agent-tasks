#pragma once

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <set>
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

  // Blocks that hold nothing any more but that an unfinished copy still needs.
  std::size_t held_blocks() const { return held_; }

  // Called by the runtime when the device has finished a copy.
  void on_copy_finished(CopyId copy);

  // Whether the block is in the prefix cache, in use or idle.
  bool is_cached(BlockId block) const { return blocks_.at(block).cached; }

 private:
  struct Block {
    std::size_t users = 0;  // sequences that use it
    bool cached = false;
    bool kept_out = false;  // of the cache, until it is taken again
    // The hash up to the end of this block, set once it is full, and the tokens
    // up to there, set only while it is cached. This is no link to the block before
    // it, because that one can be evicted first, when a copy still needs this one.
    std::uint64_t hash = 0;
    std::vector<Token> prefix;
    std::optional<BlockId> previous;
    // For each unfinished copy from or to this block, how many tokens it copies.
    std::multiset<std::size_t> copies;
    std::list<BlockId>::iterator idle_position;  // valid only while idle
  };

  struct Sequence {
    std::vector<BlockId> blocks;
    std::vector<Token> tokens;
  };

  struct Copy {
    BlockId to;
    BlockId from;
    std::size_t count;
  };

  std::optional<BlockId> find_cached(std::uint64_t hash, std::span<const Token> prefix) const;
  std::optional<BlockId> found_before(std::span<const Token> prefix) const;
  std::vector<BlockId> cached_prefix(std::span<const Token> prompt) const;
  bool can_write(BlockId block, std::size_t offset) const;
  std::size_t available(std::span<const BlockId> reused) const;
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
  std::size_t held_ = 0;
  std::map<CopyId, Copy> unfinished_;
  std::unordered_multimap<std::uint64_t, BlockId> cache_;
  std::map<SeqId, Sequence> sequences_;
  SeqId next_seq_ = 1;
};

}  // namespace kv
