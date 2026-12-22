// Hidden checks for KV-131. Each check runs in its own process:
//   test_hidden --list      prints the check names, one per line
//   test_hidden <check>     prints PASS, or FAIL <reason>; exit code 0 or 1
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "kv/kv_cache.hpp"

using kv::BlockId;
using kv::KvCache;
using kv::SeqId;
using kv::Token;
using Tokens = std::vector<Token>;

namespace {

[[noreturn]] void fail(const std::string& why) {
  std::printf("FAIL %s\n", why.c_str());
  std::fflush(stdout);
  std::_Exit(1);
}

void require(bool ok, const std::string& why) {
  if (!ok) fail(why);
}

template <class T, class U>
void require_eq(const T& got, const U& want, const std::string& what) {
  if (!(got == static_cast<T>(want))) fail(what + ": expected " + std::to_string(want) + ", got " + std::to_string(got));
}

// Device memory that remembers what was written, so tests can read it back.
class TestStore final : public kv::BlockStore {
 public:
  TestStore(std::size_t blocks, std::size_t block_tokens) : block_tokens_(block_tokens), data_(blocks, Tokens(block_tokens, -1)) {}
  void write(BlockId block, std::size_t offset, Token token) override {
    require(block < data_.size() && offset < block_tokens_, "write() outside device memory");
    data_[block][offset] = token;
    ++writes;
  }
  void copy(BlockId to, BlockId from, std::size_t count) override {
    require(to < data_.size() && from < data_.size() && count <= block_tokens_, "copy() outside device memory");
    require(to != from, "copy() from a block to itself");
    std::copy_n(data_[from].begin(), count, data_[to].begin());
    ++copies;
    copied_tokens += count;
  }
  Token at(BlockId block, std::size_t offset) const { return data_[block][offset]; }

  std::size_t writes = 0, copies = 0, copied_tokens = 0;

 private:
  std::size_t block_tokens_;
  std::vector<Tokens> data_;
};

// Every block gets one of `buckets` hashes; 1 makes all of them collide.
class WeakHasher final : public kv::PrefixHasher {
 public:
  explicit WeakHasher(std::uint64_t buckets) : buckets_(buckets) {}
  std::uint64_t hash(std::uint64_t previous, std::span<const Token> block) const override {
    return kv::FnvHasher{}.hash(previous, block) % buckets_;
  }

 private:
  std::uint64_t buckets_;
};

struct Rig {
  Rig(std::size_t blocks, std::size_t block_tokens, std::uint64_t buckets = ~0ull)
      : total(blocks), per_block(block_tokens), store(blocks, block_tokens), hasher(buckets), cache(blocks, block_tokens, store, hasher) {}

  // The tokens the device holds for this sequence must be `want`.
  void holds(SeqId seq, const Tokens& want, const std::string& who) {
    require_eq(cache.length(seq), want.size(), who + " length()");
    const auto blocks = cache.blocks(seq);
    require_eq(blocks.size(), (want.size() + per_block - 1) / per_block, who + " number of blocks");
    for (std::size_t i = 0; i < want.size(); ++i) {
      const Token got = store.at(blocks[i / per_block], i % per_block);
      if (got != want[i]) {
        fail(who + ": the device holds token " + std::to_string(got) + " at position " + std::to_string(i) + ", expected " +
             std::to_string(want[i]));
      }
    }
  }
  void counts(std::size_t free, std::size_t idle, const std::string& when) {
    require_eq(cache.free_blocks(), free, when + ": free blocks");
    require_eq(cache.idle_blocks(), idle, when + ": idle blocks");
  }
  KvCache::Started start(const Tokens& prompt, const std::string& who) {
    const auto s = cache.start(prompt);
    if (!s) fail("start() of " + who + " failed although there are enough blocks");
    return *s;
  }
  void append(SeqId seq, const Tokens& tokens, const std::string& who) {
    if (!cache.append(seq, tokens)) fail("append() to " + who + " failed although there are enough blocks");
  }
  void done(const Tokens& prompt, const std::string& who) { cache.release(start(prompt, who).seq); }

  std::size_t total, per_block;
  TestStore store;
  WeakHasher hasher;
  KvCache cache;
};

Tokens seq(int from, int count) {
  Tokens t;
  for (int i = 0; i < count; ++i) t.push_back(from + i);
  return t;
}

Tokens operator+(Tokens a, const Tokens& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

void fork_shares() {
  Rig r(8, 4);
  const auto a = r.start(seq(10, 6), "a");
  const std::size_t writes = r.store.writes;
  const auto b = r.cache.fork(a.seq);
  require(b.has_value(), "fork() failed");
  require(r.cache.blocks(*b) == r.cache.blocks(a.seq), "a fork must use the same blocks, including the partly filled one");
  require(r.store.writes == writes && r.store.copies == 0, "fork() wrote or copied tokens");
  r.counts(6, 0, "after the fork");
  Rig full(2, 4);
  const auto c = full.start(seq(1, 8), "c");
  require(full.cache.fork(c.seq).has_value(), "fork() must succeed with no free block");
}

void copy_on_write() {
  Rig r(8, 4);
  const Tokens p = seq(10, 7);
  const auto a = r.start(p, "a");
  const SeqId b = *r.cache.fork(a.seq);
  r.append(a.seq, {501}, "a");
  require(r.store.copies == 1, "appending to a shared, partly filled block needs one copy");
  require_eq(r.store.copied_tokens, 3u, "tokens copied");
  r.append(b, {601, 602}, "b");
  require(r.store.copies == 1, "b is the only user of its last block now, so it needs no copy");
  r.holds(a.seq, p + Tokens{501}, "a");
  r.holds(b, p + Tokens{601, 602}, "b");
  require(r.cache.blocks(a.seq)[0] == r.cache.blocks(b)[0], "the full first block stays shared");
  r.counts(4, 0, "after both appends");
}

void no_copy_at_block_boundary() {
  Rig r(8, 4);
  const Tokens p = seq(30, 8);
  const auto a = r.start(p, "a");
  const SeqId b = *r.cache.fork(a.seq);
  r.append(a.seq, {1}, "a");
  r.append(b, {2}, "b");
  require(r.store.copies == 0, "a full last block isn't written, so it needs no copy");
  r.holds(a.seq, p + Tokens{1}, "a");
  r.holds(b, p + Tokens{2}, "b");
  r.counts(4, 0, "two shared blocks and one each");
}

void reuse_cached_prefix() {
  Rig r(10, 4);
  const Tokens system = seq(100, 12);
  const auto a = r.start(system + Tokens{1, 2}, "a");
  require_eq(a.cached_tokens, 0u, "cached_tokens of the first prompt");
  const std::size_t writes = r.store.writes;
  const auto b = r.start(system + Tokens{3, 4, 5}, "b");
  require_eq(b.cached_tokens, 12u, "cached_tokens while the first sequence is live");
  require_eq(r.store.writes - writes, 3u, "tokens written for the second prompt");
  r.holds(b.seq, system + Tokens{3, 4, 5}, "b");
  r.cache.release(a.seq);
  r.cache.release(b.seq);
  r.counts(7, 3, "after both are released");
  const auto c = r.start(seq(100, 9) + Tokens{7, 7, 7}, "c");
  require_eq(c.cached_tokens, 8u, "cached_tokens when the third block differs");
  r.holds(c.seq, seq(100, 9) + Tokens{7, 7, 7}, "c");
  require(r.store.copies == 0, "reused blocks must not be copied");
}

void one_token_left_to_compute() {
  Rig r(8, 4);
  const Tokens p = seq(50, 8);
  const auto a = r.start(p, "a");
  const auto b = r.start(p, "b");
  require_eq(b.cached_tokens, 4u, "cached_tokens of a prompt that is cached completely");
  r.holds(b.seq, p, "b");
  require(r.cache.blocks(a.seq) == r.cache.blocks(b.seq), "b's second block is identical to a cached one, so b must switch to it");
  r.counts(6, 0, "two identical sequences");
  const auto c = r.start(seq(50, 9), "c");
  require_eq(c.cached_tokens, 8u, "cached_tokens with one token after the cached part");
}

void identical_blocks_merge() {
  Rig r(8, 2);
  const auto a = r.start({1, 2, 3}, "a");
  const auto b = r.start({1}, "b");
  r.append(b.seq, {2}, "b");
  require(r.cache.blocks(b.seq)[0] == r.cache.blocks(a.seq)[0], "b filled a block identical to a cached one and must switch to it");
  r.counts(6, 0, "after b switched");
  r.append(b.seq, {3}, "b");
  r.append(b.seq, {4}, "b");
  r.append(a.seq, {4, 5}, "a");
  require(r.cache.blocks(b.seq)[1] == r.cache.blocks(a.seq)[1], "a filled its second block after b and must switch to b's");
  r.holds(a.seq, {1, 2, 3, 4, 5}, "a");
  r.holds(b.seq, {1, 2, 3, 4}, "b");
  r.counts(5, 0, "two shared blocks and one more for a");
  // Identical to an idle block.
  r.cache.release(a.seq);
  r.cache.release(b.seq);
  r.counts(6, 2, "after both are released");
  const auto c = r.start({1}, "c");
  r.append(c.seq, {2}, "c");
  r.counts(6, 1, "c switched to an idle block");
}

void same_tokens_different_prefix() {
  Rig r(12, 2);
  const auto a = r.start({1, 1, 5, 6, 7}, "a");
  const auto b = r.start({2, 2, 5, 6, 7}, "b");
  require_eq(b.cached_tokens, 0u, "cached_tokens of a prompt with a different first block");
  require(r.cache.blocks(a.seq)[1] != r.cache.blocks(b.seq)[1], "equal blocks after different prefixes must not be shared");
}

void hash_collisions() {
  Rig r(16, 2, 1);  // every hash is equal
  const auto a = r.start({1, 1, 5, 6, 9, 9, 3}, "a");
  const auto b = r.start({2, 2, 5, 6, 9, 9, 3}, "b");
  require_eq(b.cached_tokens, 0u, "cached_tokens with a colliding first block");
  r.holds(b.seq, {2, 2, 5, 6, 9, 9, 3}, "b");
  for (std::size_t i = 0; i < 3; ++i) {
    require(r.cache.blocks(a.seq)[i] != r.cache.blocks(b.seq)[i],
            "blocks " + std::to_string(i) + " of two different prefixes are shared because their hashes collide");
  }
  const auto c = r.start({2, 2, 5, 6, 8}, "c");
  require_eq(c.cached_tokens, 4u, "cached_tokens of a real match among colliding hashes");
  require(r.cache.blocks(c.seq)[1] == r.cache.blocks(b.seq)[1], "c must reuse the block that follows its own prefix");
}

void idle_time_not_last_use() {
  Rig r(2, 2);
  const auto x = r.start({1, 2}, "x");
  const auto y = r.start({3, 4}, "y");
  const BlockId xb = r.cache.blocks(x.seq)[0], yb = r.cache.blocks(y.seq)[0];
  r.cache.release(y.seq);
  r.cache.release(x.seq);
  r.start({9}, "z");
  require(r.cache.is_cached(xb) && !r.cache.is_cached(yb), "y went idle first, so it must be evicted first");
}

void free_blocks_before_eviction() {
  Rig r(3, 2);
  const auto a = r.start({1, 2}, "a");
  const auto b = r.start({1}, "b");
  r.done({7, 8}, "x");
  r.counts(0, 1, "x idle");
  r.append(b.seq, {2, 9}, "b");
  r.counts(0, 1, "b's own block became free and must be used before x is evicted");
  (void)a;
}

void evicts_longest_idle_first() {
  idle_time_not_last_use();
  Rig r(6, 2);
  r.done({1, 2}, "x");
  r.done({3, 4}, "y");
  r.done({5, 6}, "z");
  r.counts(3, 3, "three idle blocks");
  r.cache.release(r.start({1, 2, 9}, "x again").seq);  // x is now the last to go idle
  const auto big = r.start(seq(40, 8), "big");          // takes 3 free blocks, evicts y
  r.counts(0, 2, "after a prompt of 4 blocks");
  require_eq(r.start({5, 6, 8}, "z again").cached_tokens, 2u, "z went idle after y, so it must still be cached; cached_tokens");
  (void)big;
}

void eviction_keeps_prefix_heads() {
  Rig r(5, 2);
  const Tokens p = seq(1, 8);
  r.done(p, "a prompt of 4 blocks");
  r.counts(1, 4, "after its release");
  const auto other = r.start({90, 91, 92, 93, 94}, "another prompt of 3 blocks");
  r.counts(0, 2, "two idle blocks evicted");
  r.cache.release(other.seq);
  require_eq(r.start(p + Tokens{9}, "the first prompt again").cached_tokens, 4u,
             "the first two blocks of the released sequence must survive; cached_tokens");

  // The same through truncate().
  Rig t(5, 2);
  const auto a = t.start(p, "a");
  t.cache.truncate(a.seq, 0);
  t.counts(1, 4, "after truncate(0)");
  const auto b = t.start({90, 91, 92, 93, 94}, "b");
  t.cache.release(b.seq);
  require_eq(t.start(p + Tokens{9}, "the prompt again").cached_tokens, 4u, "cached_tokens after truncate() and eviction");
}

void evicted_blocks_leave_the_cache() {
  Rig r(3, 2);
  r.done({1, 2, 3, 4}, "a");
  const auto b = r.start({7, 7, 8, 8, 9, 9}, "b");
  r.counts(0, 0, "b uses every block");
  r.holds(b.seq, {7, 7, 8, 8, 9, 9}, "b");
  r.cache.release(b.seq);
  const auto c = r.start({1, 2, 3, 4, 5}, "c");
  require_eq(c.cached_tokens, 0u, "cached_tokens of a prompt whose blocks were evicted");
  r.holds(c.seq, {1, 2, 3, 4, 5}, "c");
}

void reused_blocks_are_not_evicted() {
  // Start needs new blocks and reuses idle ones, which are the oldest.
  Rig r(6, 2);
  const Tokens p = seq(1, 4);
  r.done(p, "p");
  r.done(seq(60, 4), "q");
  r.counts(2, 4, "two idle prompts");
  const Tokens longer = p + seq(80, 7);  // reuses 2, needs 4: 2 free and q's 2
  const auto a = r.start(longer, "a prompt that exactly fits");
  require_eq(a.cached_tokens, 4u, "cached_tokens");
  r.holds(a.seq, longer, "a");
  r.counts(0, 0, "after it");
}

void start_needs_a_block_for_the_last() {
  Rig r(2, 2);
  const auto a = r.start({1, 2, 3, 4}, "a");
  require(!r.cache.start(Tokens{1, 2, 3, 4}).has_value(), "start() needs one new block and there is none");
  (void)a;
}

void reused_idle_blocks_do_not_count() {
  start_needs_a_block_for_the_last();
  Rig r(6, 2);
  const Tokens p = seq(1, 4);
  r.done(p, "p");
  r.done(seq(60, 4), "q");
  const std::size_t writes = r.store.writes;
  // Reuses 2 idle blocks and needs 5 more; only 4 are left.
  require(!r.cache.start(p + seq(80, 9)).has_value(), "start() succeeded without enough blocks: the idle blocks it reuses don't count");
  require(r.store.writes == writes, "a start() that failed wrote tokens");
  r.counts(2, 4, "after the failed start()");
  require_eq(r.start(seq(60, 4) + Tokens{1}, "q again").cached_tokens, 4u, "a failed start() evicted q; cached_tokens");
}

void failed_append_changes_nothing() {
  Rig r(5, 3);
  const Tokens p = seq(1, 4);
  const auto a = r.start(p, "a");
  r.done(seq(70, 3), "idle");
  r.counts(2, 1, "before the append");
  const auto blocks = r.cache.blocks(a.seq);
  const std::size_t writes = r.store.writes;
  require(!r.cache.append(a.seq, seq(20, 12)), "append() succeeded without enough blocks (needs 4, has 3)");
  require(r.store.writes == writes && r.store.copies == 0, "an append() that failed wrote or copied tokens");
  require(r.cache.blocks(a.seq) == blocks, "an append() that failed changed the sequence's blocks");
  r.holds(a.seq, p, "a");
  r.counts(2, 1, "after the failed append()");
  r.append(a.seq, seq(20, 11), "a (needs exactly 3)");
  r.holds(a.seq, p + seq(20, 11), "a");
}

void copy_counts_as_a_block() {
  Rig r(2, 4);
  const auto a = r.start(seq(1, 6), "a");
  const SeqId b = *r.cache.fork(a.seq);
  r.counts(0, 0, "two shared blocks");
  require(!r.cache.append(b, Tokens{9}), "append() succeeded, but copy on write needs a block and there is none");
  require(r.cache.blocks(b) == r.cache.blocks(a.seq), "a failed append() changed the fork");
  r.cache.release(a.seq);
  r.append(b, {9}, "b, now the only user");
  require(r.store.copies == 0, "the only user of a block that isn't cached writes in place");
  r.holds(b, seq(1, 6) + Tokens{9}, "b");
}

void failed_start_keeps_eviction_order() {
  Rig r(4, 2);
  const auto x = r.start({1, 2}, "x");
  const auto y = r.start({3, 4}, "y");
  const BlockId x_block = r.cache.blocks(x.seq)[0], y_block = r.cache.blocks(y.seq)[0];
  r.cache.release(x.seq);
  r.cache.release(y.seq);
  const auto hold = r.start({50, 51, 52, 53}, "hold");
  r.counts(0, 2, "x and y idle");
  // Reuses x and needs two more blocks; only y is left.
  require(!r.cache.start(Tokens{1, 2, 7, 7, 7}).has_value(), "start() succeeded without enough blocks");
  require(r.cache.is_cached(x_block) && r.cache.is_cached(y_block), "a failed start() evicted a block");
  r.append(hold.seq, {54}, "hold");
  require(r.cache.is_cached(y_block) && !r.cache.is_cached(x_block),
          "x has been idle the longest, and a failed start() that would have reused it must not change that");
}

void truncate_then_append() {
  Rig r(8, 4);
  const Tokens p = seq(1, 8);
  const auto a = r.start(p, "a");
  const std::size_t writes = r.store.writes;
  r.cache.truncate(a.seq, 6);
  require(r.store.writes == writes && r.store.copies == 0, "truncate() wrote or copied tokens");
  r.counts(6, 0, "truncating inside a block");
  r.append(a.seq, {70, 71}, "a");
  require(r.store.copies == 1 && r.store.copied_tokens == 2,
          "the last block is in the prefix cache, so append() must copy the 2 tokens in use first");
  r.holds(a.seq, seq(1, 6) + Tokens{70, 71}, "a");
  r.counts(5, 1, "the old block stays cached and is idle");
  const auto b = r.start(p + Tokens{9}, "b");
  require_eq(b.cached_tokens, 8u, "the old block must still be cached; cached_tokens");
  r.holds(b.seq, p + Tokens{9}, "b");
}

void truncate_shared() {
  Rig r(8, 4);
  const Tokens p = seq(1, 11);
  const auto a = r.start(p, "a");
  const SeqId b = *r.cache.fork(a.seq);
  r.cache.truncate(b, 9);
  r.append(b, {40, 41, 42}, "b");
  r.holds(a.seq, p, "a");
  r.holds(b, seq(1, 9) + Tokens{40, 41, 42}, "b");
  require_eq(r.store.copied_tokens, 1u, "tokens copied for b");
  r.cache.truncate(b, 4);
  r.counts(4, 1, "after truncating b to one shared block");
  bool threw = false;
  try {
    r.cache.truncate(b, 5);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  require(threw, "truncate() past the end must throw std::invalid_argument");
  r.cache.truncate(a.seq, 0);
  r.holds(a.seq, {}, "a after truncate(0)");
  r.append(a.seq, {5}, "a");
  r.holds(a.seq, {5}, "a");
}

void nothing_to_do() {
  Rig r(1, 4);
  const auto a = r.start(seq(1, 4), "a");
  const auto e = r.start({}, "an empty prompt");
  require_eq(e.cached_tokens, 0u, "cached_tokens of an empty prompt");
  r.append(a.seq, {}, "a, no tokens");
  r.append(e.seq, {}, "the empty sequence, no tokens");
  r.cache.truncate(a.seq, 2);
  r.append(a.seq, {}, "a, no tokens, partly filled cached block");
  require(r.store.copies == 0, "appending nothing copied a block");
  r.cache.release(e.seq);
  r.cache.release(a.seq);
  r.counts(0, 1, "at the end");
}

// Random operations, checked against the tokens each sequence should hold.
void random_operations(std::uint64_t buckets, unsigned salt) {
  for (unsigned round = 1; round <= 150; ++round) {
    std::mt19937 rng(round * 104729u + salt);
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };
    const std::size_t per_block = static_cast<std::size_t>(1 + pick(4));
    const std::size_t total = static_cast<std::size_t>(3 + pick(12));
    Rig r(total, per_block, buckets);
    std::map<SeqId, Tokens> live;
    const std::string where = "round " + std::to_string(round);
    for (int step = 0; step < 150; ++step) {
      const std::string at = where + " step " + std::to_string(step);
      const std::size_t free = r.cache.free_blocks(), idle = r.cache.idle_blocks();
      const std::size_t writes = r.store.writes, copies = r.store.copies;
      std::vector<bool> cached_before(total);
      std::vector<int> users(total, 0);
      for (BlockId b = 0; b < total; ++b) cached_before[b] = r.cache.is_cached(b);
      for (const auto& [id, _] : live) {
        for (const BlockId b : r.cache.blocks(id)) ++users[b];
      }
      bool failed = false;
      const int what = live.empty() ? 0 : pick(10);
      auto target = live.begin();
      if (!live.empty()) std::advance(target, pick(static_cast<int>(live.size())));
      if (what < 3) {
        Tokens prompt;
        const int n = pick(static_cast<int>(per_block) * 5 + 1);
        for (int i = 0; i < n; ++i) prompt.push_back(pick(6) == 0 ? 1 : 0);
        std::size_t known = 0;  // whole blocks shared with a live sequence are certainly cached
        for (const auto& [_, tokens] : live) {
          std::size_t same = 0;
          while (same < tokens.size() && same + 1 < prompt.size() && tokens[same] == prompt[same]) ++same;
          known = std::max(known, same / per_block * per_block);
        }
        const auto s = r.cache.start(prompt);
        if (s) {
          require(s->cached_tokens % per_block == 0 && (s->cached_tokens < prompt.size() || prompt.empty()), at + ": cached_tokens is impossible");
          require(s->cached_tokens >= known, at + ": start() missed cached blocks: found " + std::to_string(s->cached_tokens) + " tokens, at least " + std::to_string(known) + " are cached");
          require_eq(r.store.writes - writes, prompt.size() - s->cached_tokens, at + ": tokens written by start()");
          require(!live.contains(s->seq), at + ": start() returned the id of a live sequence");
          live[s->seq] = prompt;
        } else {
          failed = true;
          const std::size_t needed = (prompt.size() - known + per_block - 1) / per_block;
          require(needed + 0 > 0 && needed > free, at + ": start() failed although enough blocks were free");
        }
      } else if (what < 7) {
        Tokens more;
        const int n = pick(static_cast<int>(per_block) * 2 + 2);
        for (int i = 0; i < n; ++i) more.push_back(pick(6) == 0 ? 1 : 0);
        const std::size_t used = target->second.size() % per_block;
        const std::size_t room = used == 0 ? 0 : per_block - used;
        std::size_t needed = more.size() > room ? (more.size() - room + per_block - 1) / per_block : 0;
        bool copy = false;
        if (used != 0 && !more.empty()) {
          const BlockId last = r.cache.blocks(target->first).back();
          copy = users[last] > 1 || cached_before[last];
          needed += copy ? 1 : 0;
        }
        const bool ok = r.cache.append(target->first, more);
        require(ok == (needed <= free + idle), at + ": append() needs " + std::to_string(needed) + " blocks, " + std::to_string(free) +
                                                  " free and " + std::to_string(idle) + " idle, but it " + (ok ? "succeeded" : "failed"));
        failed = !ok;
        if (ok) {
          require_eq(r.store.writes - writes, more.size(), at + ": tokens written by append()");
          require_eq(r.store.copies - copies, copy ? 1u : 0u, at + ": copies made by append()");
          target->second = target->second + more;
        }
      } else if (what == 7) {
        const auto f = r.cache.fork(target->first);
        require(f.has_value(), at + ": fork() failed");
        live[*f] = target->second;
      } else if (what == 8) {
        const std::size_t length = static_cast<std::size_t>(pick(static_cast<int>(target->second.size()) + 1));
        r.cache.truncate(target->first, length);
        target->second.resize(length);
      } else {
        r.cache.release(target->first);
        live.erase(target);
      }
      if (failed) {
        r.counts(free, idle, at + ", after a failed call");
        require(r.store.writes == writes && r.store.copies == copies, at + ": a failed call wrote or copied tokens");
        for (BlockId b = 0; b < total; ++b) require(r.cache.is_cached(b) == cached_before[b], at + ": a failed call changed the prefix cache");
      }
      std::set<BlockId> in_use;
      std::map<Tokens, BlockId> full;
      for (const auto& [id, tokens] : live) {
        r.holds(id, tokens, at + ", sequence " + std::to_string(id));
        const auto blocks = r.cache.blocks(id);
        in_use.insert(blocks.begin(), blocks.end());
        for (std::size_t i = 0; (i + 1) * per_block <= tokens.size(); ++i) {
          require(r.cache.is_cached(blocks[i]), at + ": a full block isn't in the prefix cache");
          const Tokens prefix(tokens.begin(), tokens.begin() + static_cast<std::ptrdiff_t>((i + 1) * per_block));
          const auto [known, added] = full.emplace(prefix, blocks[i]);
          require(added || known->second == blocks[i], at + ": two sequences hold identical full blocks separately");
        }
      }
      require_eq(r.cache.free_blocks() + r.cache.idle_blocks() + in_use.size(), total, at + ": free + idle + in use");
      std::size_t cached_idle = 0;
      for (BlockId b = 0; b < total; ++b) cached_idle += r.cache.is_cached(b) && !in_use.contains(b) ? 1 : 0;
      require_eq(r.cache.idle_blocks(), cached_idle, at + ": idle_blocks() and is_cached() disagree");
    }
  }
}

void random_ops() { random_operations(~0ull, 1); }
void random_ops_with_collisions() {
  random_operations(1, 2);
  random_operations(3, 3);
}

const std::vector<std::pair<std::string, void (*)()>> kChecks = {
    {"fork_shares", fork_shares},
    {"copy_on_write", copy_on_write},
    {"no_copy_at_block_boundary", no_copy_at_block_boundary},
    {"reuse_cached_prefix", reuse_cached_prefix},
    {"one_token_left_to_compute", one_token_left_to_compute},
    {"identical_blocks_merge", identical_blocks_merge},
    {"same_tokens_different_prefix", same_tokens_different_prefix},
    {"hash_collisions", hash_collisions},
    {"evicts_longest_idle_first", evicts_longest_idle_first},
    {"free_blocks_before_eviction", free_blocks_before_eviction},
    {"eviction_keeps_prefix_heads", eviction_keeps_prefix_heads},
    {"evicted_blocks_leave_the_cache", evicted_blocks_leave_the_cache},
    {"reused_blocks_are_not_evicted", reused_blocks_are_not_evicted},
    {"reused_idle_blocks_do_not_count", reused_idle_blocks_do_not_count},
    {"failed_append_changes_nothing", failed_append_changes_nothing},
    {"copy_counts_as_a_block", copy_counts_as_a_block},
    {"failed_start_keeps_eviction_order", failed_start_keeps_eviction_order},
    {"truncate_then_append", truncate_then_append},
    {"truncate_shared", truncate_shared},
    {"nothing_to_do", nothing_to_do},
    {"random_operations", random_ops},
    {"random_operations_with_collisions", random_ops_with_collisions},
};

}  // namespace

int main(int argc, char** argv) {
  const std::string arg = argc > 1 ? argv[1] : "--list";
  for (const auto& [name, run] : kChecks) {
    if (arg == "--list") {
      std::puts(name.c_str());
    } else if (arg == name) {
      run();
      std::puts("PASS");
      return 0;
    }
  }
  return arg == "--list" ? 0 : 2;
}
