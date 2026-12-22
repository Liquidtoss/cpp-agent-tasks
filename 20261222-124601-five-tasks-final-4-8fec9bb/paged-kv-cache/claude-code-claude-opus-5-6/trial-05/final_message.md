The cache now shares blocks between sequences as KV-131 asks. Both tests pass, in the normal build and in the ASan/UBSan build. I haven't committed anything.

## Changes
- **The three field reports:**
  - Shared prompts are now reused instead of recomputed.
  - `fork()` writes and copies nothing.
  - `start()` and `append()` check that there are enough blocks before changing anything, so a failed call no longer loses blocks.
- **Prefix matching (`src/kv_cache.cpp`, `include/kv/kv_cache.hpp`):** the hash only narrows the search. A match also compares the tokens and everything before them, so hash collisions can't mix up prompts. A cached block can still be found after the block before it was evicted and recomputed.
- **Unfinished copies:** each block remembers how many tokens its running copies cover. Appending after those tokens stays in place; appending inside them moves to a new block. Blocks with unfinished copies are never evicted or freed.
- **Tests (`tests/test_kv_sharing.cpp`):** there are specific cases plus randomized runs that check block contents, the copy rules, success or failure, and eviction order.
  - By default it runs 100 random seeds, about 1 s, or 5 s with sanitizers. I also ran 1000 seeds with sanitizers, and all passed.
  - I broke the code on purpose in six places. Five failed a check, and the sixth hung until its time limit.
- **`README.md`:** I added a short paragraph on sharing.

## Decisions the ticket doesn't settle
- **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`, which it used to ignore. Callers must keep the hasher alive as long as the cache, which the header now says. **Code that passes a temporary hasher still compiles but would break, so check the other teams' callers.**
- **Reused blocks in `start()`:** idle blocks that a prompt reuses don't count as available for its new blocks, because it can't evict what it is using.
- **Idle time:** it starts when the last sequence lets go of a block, even if a copy finishes later.
- **Invalid arguments:** `on_copy_finished()` throws `std::invalid_argument` for a copy that isn't running, and `is_cached()` returns false for a block number that doesn't exist.
- **`fork()` return type:** it is still an `optional` for compatibility, but is never empty now.

The runtime must now call `on_copy_finished()` for every copy. Otherwise those blocks stay held, or idle but not evictable.