#include "kv/kv_cache.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace kv {

KvCache::KvCache(std::size_t num_blocks, std::size_t block_tokens, BlockStore& store, const PrefixHasher& hasher)
    : block_tokens_(block_tokens), store_(store), hasher_(hasher), blocks_(num_blocks) {
  for (std::size_t i = num_blocks; i > 0; --i) free_.push_back(static_cast<BlockId>(i - 1));
}

std::optional<KvCache::Started> KvCache::start(std::span<const Token> prompt) {
  const std::vector<BlockId> reused = cached_prefix(prompt);
  const std::size_t cached_tokens = reused.size() * block_tokens_;
  const std::size_t reused_idle = static_cast<std::size_t>(
      std::count_if(reused.begin(), reused.end(), [&](BlockId b) { return blocks_[b].users == 0; }));
  const std::size_t needed = (prompt.size() - cached_tokens + block_tokens_ - 1) / block_tokens_;
  if (needed > free_.size() + idle_.size() - reused_idle) return std::nullopt;

  const SeqId seq = next_seq_++;
  Sequence& s = sequences_[seq];
  for (const BlockId block : reused) use(block);  // before any eviction below
  s.blocks = reused;
  s.tokens.assign(prompt.begin(), prompt.begin() + static_cast<std::ptrdiff_t>(cached_tokens));
  write_tokens(s, prompt.subspan(cached_tokens));
  return Started{seq, cached_tokens};
}

bool KvCache::append(SeqId seq, std::span<const Token> tokens) {
  Sequence& s = sequences_.at(seq);
  if (tokens.empty()) return true;
  const std::size_t used = s.tokens.size() % block_tokens_;  // in a partly filled last block
  const std::size_t room = used == 0 ? 0 : block_tokens_ - used;
  const bool copy = used != 0 && (blocks_[s.blocks.back()].users > 1 || blocks_[s.blocks.back()].cached);
  const std::size_t overflow = tokens.size() > room ? tokens.size() - room : 0;
  const std::size_t needed = (overflow + block_tokens_ - 1) / block_tokens_ + (copy ? 1 : 0);
  if (needed > free_.size() + idle_.size()) return false;

  if (copy) {
    const BlockId from = s.blocks.back();
    const BlockId to = take_block();
    store_.copy(to, from, used);
    s.blocks.back() = to;
    let_go(from);
  }
  write_tokens(s, tokens);
  return true;
}

std::optional<SeqId> KvCache::fork(SeqId seq) {
  Sequence copy = sequences_.at(seq);
  for (const BlockId block : copy.blocks) use(block);
  const SeqId id = next_seq_++;
  sequences_.emplace(id, std::move(copy));
  return id;
}

void KvCache::truncate(SeqId seq, std::size_t length) {
  Sequence& s = sequences_.at(seq);
  if (length > s.tokens.size()) throw std::invalid_argument("truncate() can't make a sequence longer");
  s.tokens.resize(length);
  while (s.blocks.size() * block_tokens_ >= length + block_tokens_) {
    let_go(s.blocks.back());
    s.blocks.pop_back();
  }
}

void KvCache::release(SeqId seq) {
  truncate(seq, 0);
  sequences_.erase(seq);
}

std::size_t KvCache::length(SeqId seq) const { return sequences_.at(seq).tokens.size(); }

std::vector<BlockId> KvCache::blocks(SeqId seq) const { return sequences_.at(seq).blocks; }

std::uint64_t KvCache::hash_after(std::optional<BlockId> previous, std::span<const Token> tokens) const {
  return hasher_.hash(previous ? blocks_[*previous].hash : 0, tokens);
}

std::optional<BlockId> KvCache::find_cached(std::optional<BlockId> previous, std::span<const Token> tokens) const {
  const auto [first, last] = cache_.equal_range(hash_after(previous, tokens));
  for (auto it = first; it != last; ++it) {
    const Block& b = blocks_[it->second];
    // Equal `previous` means equal tokens all the way to the start, because
    // the cache never holds two identical blocks.
    if (b.previous == previous && std::equal(b.tokens.begin(), b.tokens.end(), tokens.begin(), tokens.end())) {
      return it->second;
    }
  }
  return std::nullopt;
}

std::vector<BlockId> KvCache::cached_prefix(std::span<const Token> prompt) const {
  std::vector<BlockId> found;
  std::optional<BlockId> previous;
  // Stop early enough to leave at least one token to compute.
  for (std::size_t at = 0; at + block_tokens_ < prompt.size(); at += block_tokens_) {
    const auto block = find_cached(previous, prompt.subspan(at, block_tokens_));
    if (!block) break;
    found.push_back(*block);
    previous = block;
  }
  return found;
}

// The new block has one user. The caller has checked that one is available.
BlockId KvCache::take_block() {
  BlockId id;
  if (!free_.empty()) {
    id = free_.back();
    free_.pop_back();
  } else {
    id = idle_.front();
    idle_.pop_front();
    const auto [first, last] = cache_.equal_range(blocks_[id].hash);
    cache_.erase(std::find_if(first, last, [&](const auto& entry) { return entry.second == id; }));
  }
  blocks_[id] = Block{};
  blocks_[id].users = 1;
  blocks_[id].last_use = ++uses_;
  return id;
}

void KvCache::use(BlockId id) {
  Block& b = blocks_[id];
  if (b.users++ == 0) idle_.erase(b.idle_position);
  b.last_use = ++uses_;
}

void KvCache::let_go(BlockId id) {
  Block& b = blocks_[id];
  if (--b.users > 0) return;
  if (b.cached) {
    b.idle_position = idle_.insert(
        std::find_if(idle_.begin(), idle_.end(), [&](BlockId other) { return blocks_[other].last_use > b.last_use; }), id);
  } else {
    free_.push_back(id);
  }
}

void KvCache::write_tokens(Sequence& s, std::span<const Token> tokens) {
  for (const Token token : tokens) {
    const std::size_t offset = s.tokens.size() % block_tokens_;
    if (offset == 0) s.blocks.push_back(take_block());
    store_.write(s.blocks.back(), offset, token);
    s.tokens.push_back(token);
    if (offset + 1 == block_tokens_) cache_last_block(s);
  }
}

void KvCache::cache_last_block(Sequence& s) {
  const BlockId own = s.blocks.back();
  const std::optional<BlockId> previous =
      s.blocks.size() > 1 ? std::optional(s.blocks[s.blocks.size() - 2]) : std::nullopt;
  const auto tokens = std::span<const Token>(s.tokens).last(block_tokens_);
  if (const auto same = find_cached(previous, tokens)) {
    use(*same);
    s.blocks.back() = *same;
    let_go(own);
    return;
  }
  Block& b = blocks_[own];
  b.cached = true;
  b.previous = previous;
  b.hash = hash_after(previous, tokens);
  b.tokens.assign(tokens.begin(), tokens.end());
  cache_.emplace(b.hash, own);
}

}  // namespace kv
