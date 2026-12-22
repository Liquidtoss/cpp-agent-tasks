#include "kv/kv_cache.hpp"

#include <stdexcept>
#include <utility>

namespace kv {

KvCache::KvCache(std::size_t num_blocks, std::size_t block_tokens, BlockStore& store, const PrefixHasher&)
    : block_tokens_(block_tokens), store_(store) {
  for (std::size_t i = num_blocks; i > 0; --i) free_.push_back(static_cast<BlockId>(i - 1));
}

std::optional<KvCache::Started> KvCache::start(std::span<const Token> prompt) {
  const SeqId seq = next_seq_++;
  sequences_[seq];
  if (!append(seq, prompt)) {
    sequences_.erase(seq);
    return std::nullopt;
  }
  return Started{seq, 0};
}

bool KvCache::append(SeqId seq, std::span<const Token> tokens) {
  Sequence& s = sequences_.at(seq);
  for (const Token token : tokens) {
    const std::size_t offset = s.tokens.size() % block_tokens_;
    if (offset == 0) {
      if (free_.empty()) return false;
      s.blocks.push_back(free_.back());
      free_.pop_back();
    }
    store_.write(s.blocks.back(), offset, token);
    s.tokens.push_back(token);
  }
  return true;
}

std::optional<SeqId> KvCache::fork(SeqId seq) {
  const std::vector<Token> tokens = sequences_.at(seq).tokens;
  const auto started = start(tokens);
  if (!started) return std::nullopt;
  return started->seq;
}

void KvCache::truncate(SeqId seq, std::size_t length) {
  Sequence& s = sequences_.at(seq);
  if (length > s.tokens.size()) throw std::invalid_argument("truncate() can't make a sequence longer");
  s.tokens.resize(length);
  while (s.blocks.size() * block_tokens_ >= length + block_tokens_) {
    free_.push_back(s.blocks.back());
    s.blocks.pop_back();
  }
}

void KvCache::release(SeqId seq) {
  for (const BlockId block : sequences_.at(seq).blocks) free_.push_back(block);
  sequences_.erase(seq);
}

std::size_t KvCache::length(SeqId seq) const { return sequences_.at(seq).tokens.size(); }

std::vector<BlockId> KvCache::blocks(SeqId seq) const { return sequences_.at(seq).blocks; }

}  // namespace kv
