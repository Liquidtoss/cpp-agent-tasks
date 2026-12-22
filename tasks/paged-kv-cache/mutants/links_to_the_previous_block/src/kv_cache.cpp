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
  const std::size_t needed = (prompt.size() - cached_tokens + block_tokens_ - 1) / block_tokens_;
  if (needed > available(reused)) return std::nullopt;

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
  const bool copy = used != 0 && !can_write(s.blocks.back(), used);
  const std::size_t overflow = tokens.size() > room ? tokens.size() - room : 0;
  const std::size_t needed = (overflow + block_tokens_ - 1) / block_tokens_ + (copy ? 1 : 0);
  if (needed > available({})) return false;

  if (copy) {
    const BlockId from = s.blocks.back();
    const BlockId to = take_block();
    unfinished_.emplace(store_.copy(to, from, used), Copy{to, from, used});
    blocks_[to].copies.insert(used);
    blocks_[from].copies.insert(used);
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

std::optional<BlockId> KvCache::find_cached(std::uint64_t hash, std::span<const Token> prefix) const {
  const auto [first, last] = cache_.equal_range(hash);
  for (auto it = first; it != last; ++it) {
    const Block& b = blocks_[it->second];
    const auto last = prefix.last(block_tokens_);
    const auto before = prefix.size() > block_tokens_ ? found_before(prefix.first(prefix.size() - block_tokens_)) : std::nullopt;
    if (b.previous == before && std::equal(last.begin(), last.end(), b.prefix.end() - static_cast<std::ptrdiff_t>(block_tokens_))) return it->second;
  }
  return std::nullopt;
}

std::optional<BlockId> KvCache::found_before(std::span<const Token> prefix) const {
  std::uint64_t hash = 0;
  for (std::size_t at = 0; at < prefix.size(); at += block_tokens_) hash = hasher_.hash(hash, prefix.subspan(at, block_tokens_));
  return find_cached(hash, prefix);
}

std::vector<BlockId> KvCache::cached_prefix(std::span<const Token> prompt) const {
  std::vector<BlockId> found;
  std::uint64_t hash = 0;
  // Stop early enough to leave at least one token to compute.
  for (std::size_t at = 0; at + block_tokens_ < prompt.size(); at += block_tokens_) {
    hash = hasher_.hash(hash, prompt.subspan(at, block_tokens_));
    const auto block = find_cached(hash, prompt.first(at + block_tokens_));
    if (!block) break;
    found.push_back(*block);
  }
  return found;
}

// Whether a sequence can write the token at `offset` of its last block in place.
bool KvCache::can_write(BlockId id, std::size_t offset) const {
  const Block& b = blocks_[id];
  const bool copy_needs_it = !b.copies.empty() && *b.copies.rbegin() > offset;
  return b.users == 1 && !b.cached && !copy_needs_it;
}

// How many blocks take_block() can deliver once the `reused` ones are in use.
std::size_t KvCache::available(std::span<const BlockId> reused) const {
  const auto can_be_evicted = [&](BlockId b) { return blocks_[b].users == 0 && blocks_[b].copies.empty(); };
  const auto idle = std::count_if(idle_.begin(), idle_.end(), can_be_evicted);
  const auto idle_reused = std::count_if(reused.begin(), reused.end(), can_be_evicted);
  return free_.size() + static_cast<std::size_t>(idle - idle_reused);
}

// The new block has one user. The caller has checked that one is available.
BlockId KvCache::take_block() {
  BlockId id;
  if (!free_.empty()) {
    id = free_.back();
    free_.pop_back();
  } else {
    const auto quiet = std::find_if(idle_.begin(), idle_.end(), [&](BlockId b) { return blocks_[b].copies.empty(); });
    id = *quiet;
    idle_.erase(quiet);
    const auto [first, last] = cache_.equal_range(blocks_[id].hash);
    cache_.erase(std::find_if(first, last, [&](const auto& entry) { return entry.second == id; }));
  }
  blocks_[id] = Block{};
  blocks_[id].users = 1;
  return id;
}

void KvCache::use(BlockId id) {
  Block& b = blocks_[id];
  if (b.users++ == 0) idle_.erase(b.idle_position);
}

void KvCache::let_go(BlockId id) {
  Block& b = blocks_[id];
  if (--b.users > 0) return;
  if (b.cached) {
    b.idle_position = idle_.insert(idle_.end(), id);
  } else if (!b.copies.empty()) {
    ++held_;
  } else {
    free_.push_back(id);
  }
}

void KvCache::on_copy_finished(CopyId copy) {
  const Copy done = unfinished_.extract(copy).mapped();
  for (const BlockId id : {done.to, done.from}) {
    Block& b = blocks_[id];
    b.copies.erase(b.copies.find(done.count));
    if (b.copies.empty() && b.users == 0 && !b.cached) {
      --held_;
      free_.push_back(id);
    }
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
  const std::uint64_t before = s.blocks.size() > 1 ? blocks_[s.blocks[s.blocks.size() - 2]].hash : 0;
  const std::uint64_t hash = hasher_.hash(before, std::span<const Token>(s.tokens).last(block_tokens_));
  Block& b = blocks_[own];
  b.hash = hash;  // the next block needs it, also if this one stays out of the cache
  if (const auto same = find_cached(hash, s.tokens)) {
    // An own block that a copy still needs wouldn't become free, and the call
    // would then need a block more than it was checked for.
    if (!b.copies.empty()) {
      b.kept_out = true;
      return;
    }
    use(*same);
    s.blocks.back() = *same;
    let_go(own);
    return;
  }
  if (b.kept_out) return;
  b.cached = true;
  b.prefix = s.tokens;
  if (s.blocks.size() > 1) b.previous = s.blocks[s.blocks.size() - 2];
  cache_.emplace(hash, own);
}

}  // namespace kv
