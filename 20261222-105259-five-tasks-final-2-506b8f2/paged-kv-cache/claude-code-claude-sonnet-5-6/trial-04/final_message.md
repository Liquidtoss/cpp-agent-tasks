KV-131 is implemented: sequences now share KV cache blocks. The code builds, and the existing test and the new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team, and nothing is committed.

**Changes** (`kv_cache.hpp`, `kv_cache.cpp`)
- **Forking** shares all blocks. The first append that can't safely write in place moves to a new block and copies only that sequence's tokens.
- **Prefix cache:** full blocks are cached, and `start()` reuses them. Because hashes can collide, a match compares the actual tokens, including all earlier ones.
- **Failed calls:** `start()` and `append()` check that enough blocks are available before changing anything.
- **Block states:** the four new functions are added. Unused blocks are idle, held or free as the ticket defines them, and the longest-idle block is evicted first.

**Tests**
- `tests/test_kv_sharing.cpp` has targeted cases for the new behavior.
- `tests/test_kv_random.cpp` makes random calls against a simulated device. It checks the copy rules, block contents, block counts and whether each call should succeed. It doesn't check eviction order, which only the targeted tests cover.
- I planted a few bugs to check the tests. This exposed that neither test reliably caught writing under an unfinished copy, so I strengthened both.

**Check before merging**
- **The hasher must now outlive the cache.** The old constructor ignored it, so another team's code that passes a temporary, such as `FnvHasher{}`, still compiles but would now use a destroyed object. I couldn't see their code to check.
- **`KvCache` can no longer be copied.** I don't expect anyone copies a block manager, but code that did would stop compiling.

**Decisions the ticket doesn't settle**
- In `start()`, idle blocks that the prompt reuses don't count as available, since the call can't both reuse and evict them.
- `on_copy_finished()` with an unknown or already finished ID throws `std::out_of_range`, as does `is_cached()` with an invalid block.
- `fork()` still returns `std::optional`, so callers don't change, though it now always has a value.
- The host now keeps the tokens of each distinct full block that is cached or used by a sequence, so it can compare prefixes exactly.
- If `BlockStore` or a memory allocation throws partway through a call, nothing is rolled back.