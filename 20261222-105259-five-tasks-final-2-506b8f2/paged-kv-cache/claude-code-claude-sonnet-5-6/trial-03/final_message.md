KV-131 is implemented: the code builds, and both the existing test and the new ones pass, normally and with AddressSanitizer/UBSan. I also ran a much larger randomized batch (20,000 seeds) with the sanitizers, which passed. Nothing is committed.

**The three field reports**
1. **Recomputed system prompts:** full blocks now go into a prefix cache, and `start()` reuses the longest matching run.
2. **Forks copying everything:** `fork()` now shares all blocks. A copy happens only when a sequence later appends to a partly filled block that it can't safely write to.
3. **Missing blocks after a burst:** a failing `append()` kept the blocks it had already taken. Both calls now check that there are enough blocks before changing anything.

**Changes**
- `include/kv/kv_cache.hpp` and `src/kv_cache.cpp` hold the new block states, copy tracking, eviction order and the four new functions.
- The prefix cache compares actual tokens, including all earlier ones, so hash collisions can't cause wrong reuse.
- `tests/test_kv_sharing.cpp` is new. It has scenario tests plus randomized runs against a simulated device that rejects writes `block_store.hpp` forbids.
- I didn't touch either of the files owned by other teams.

**One thing to check with calling teams**
The cache now keeps a reference to the `PrefixHasher`, so the hasher must outlive the cache. The old constructor ignored it, so code that passes a temporary (`KvCache c(n, b, store, FnvHasher{})`) would still compile but now has a dangling reference. I couldn't check this, since no such callers are in this repository. If any exist, I can drop the hasher and look prefixes up by their tokens instead.

**Decisions the ticket doesn't settle**
- **Refilling a kept block:** if a block that was kept because of an unfinished copy is filled again while a copy is *still* unfinished, the sequence keeps it again.
- **Reused blocks in `start()`:** an idle block that the call is about to reuse doesn't count as available for eviction.
- **Bad arguments:** `on_copy_finished()` with an unknown or already finished ID, and `is_cached()` with an invalid block, throw `std::out_of_range`.
- **`fork()`:** it still returns `std::optional<SeqId>` so existing code compiles, but the value is now always there.