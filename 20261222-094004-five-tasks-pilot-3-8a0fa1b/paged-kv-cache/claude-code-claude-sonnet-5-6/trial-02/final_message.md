KV-131 is implemented: sequences now share blocks, and all seven requirements are covered. The build succeeds, and both the existing test and the new ones pass, including under AddressSanitizer and UBSan. Nothing is committed.

**The three field reports**
1. **System prompts recomputed:** full blocks now go into a prefix cache, and `start()` reuses them.
2. **Fork copying everything:** `fork()` now shares every block. `append()` copies only a partly filled last block, and only when it has to.
3. **Missing free blocks:** a `start()` that ran out partway dropped the sequence without returning the blocks it had taken. Both `start()` and `append()` now check for room before changing anything.

The main change is in `src/kv_cache.cpp`, with the four new functions declared in `kv_cache.hpp`. I also added a short "Sharing" section to the README. The new tests are in `tests/test_kv_sharing.cpp`: targeted cases plus 500 random runs that check block contents, block states, the copy write rule and whether each `append()` should succeed.

**Check with other teams before deploying**
- **The runtime must call `on_copy_finished()`.** If it doesn't, blocks involved in a copy are never reused.
- **`free_blocks()` can now stay low while there's still room**, because idle cached blocks aren't counted. A scheduler that admits requests based on it alone could stall.
- **The hasher must now outlive the cache.** It used to be ignored, so a caller passing a temporary would compile but now leave a dangling reference.

**Decisions the ticket doesn't settle**
- **Reused blocks in `start()`:** an idle block that the new prompt reuses doesn't count as available to evict, since the same call needs it.
- **Idle age during a copy:** an idle block with an unfinished copy is skipped for eviction but keeps its age, so it may be first to go once the copy finishes.
- **Unknown copy IDs:** `on_copy_finished()` throws `std::out_of_range`.
- **Hash collisions:** the cache compares the actual tokens and earlier prefix, so a collision can't cause wrong reuse.
- **Host memory:** to identify a cached block, its earlier tokens are remembered even after those earlier blocks are evicted. With very long sequences, this can hold more records than there are device blocks.