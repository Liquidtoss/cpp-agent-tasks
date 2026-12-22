// Basic checks without any sharing. Run with ctest.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "kv/kv_cache.hpp"

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
  }
}

struct CountingStore : kv::BlockStore {
  void write(kv::BlockId, std::size_t, kv::Token) override { ++writes; }
  kv::CopyId copy(kv::BlockId, kv::BlockId, std::size_t) override { return ++copies; }
  int writes = 0;
  kv::CopyId copies = 0;
};

}  // namespace

int main() {
  CountingStore store;
  kv::FnvHasher hasher;
  kv::KvCache cache(4, 2, store, hasher);
  expect(cache.free_blocks() == 4, "all blocks start free");

  const auto a = cache.start(std::vector<kv::Token>{1, 2, 3});
  expect(a.has_value() && a->cached_tokens == 0, "the first prompt starts with nothing cached");
  expect(store.writes == 3, "three tokens written");
  expect(cache.length(a->seq) == 3 && cache.blocks(a->seq).size() == 2, "three tokens in two blocks");
  expect(cache.append(a->seq, std::vector<kv::Token>{4, 5}), "append two tokens");
  expect(cache.blocks(a->seq).size() == 3 && cache.free_blocks() == 1, "five tokens in three blocks");
  cache.truncate(a->seq, 4);
  expect(cache.length(a->seq) == 4 && cache.free_blocks() == 2, "truncate gives back the last block");

  const auto b = cache.start(std::vector<kv::Token>{9});
  expect(b.has_value() && cache.free_blocks() == 1, "a second sequence with its own block");
  cache.release(b->seq);
  expect(cache.free_blocks() == 2, "release gives the block back");

  if (failures == 0) std::puts("all basic checks passed");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
