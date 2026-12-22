KV-131 is implemented: sequences now share cache blocks. The code builds, and the existing test and the new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

**Field reports**
- **Long prompts recomputed:** `start()` now reuses the longest matching run of cached blocks.
- **Forks copying everything:** `fork()` now shares all blocks and writes nothing. Only a partly filled last block is copied, and only when it's appended to.
- **Missing free blocks:** the old `append()` could run out partway and keep the blocks it had taken. It now checks there are enough before changing anything.

**What changed**
- `src/kv_cache.cpp` and `kv_cache.hpp` add reference-counted blocks, copy-on-write, the prefix cache, eviction of the longest-idle block, held blocks, and the four new functions. I didn't touch the files owned by other teams.
- Cache hits are confirmed against the actual tokens, so hash collisions can't return the wrong block.
- `tests/test_kv_sharing.cpp` has targeted tests plus random call sequences on a simulated device with background copies. It takes about 13 s, or 51 s with sanitizers.
- The random part runs 300 seeds. A 3000-seed run of an almost identical version of the test also passed without sanitizers, but took 2 minutes.
- I broke seven rules in the code on purpose, one at a time, and the tests failed or hung every time.

**Check this with the other teams**
- **Hasher lifetime:** the constructor used to ignore the `PrefixHasher`, and now keeps a reference to it. A caller passing a temporary, such as `FnvHasher{}`, would still compile but then have a dangling reference. The hasher must live as long as the cache, like the `BlockStore`.

**Decisions the ticket doesn't settle**
- **Invalid arguments:** `on_copy_finished()` with an unknown or already finished copy, and `is_cached()` with a nonexistent block, throw `std::out_of_range`.
- **Idle age:** it counts from when the block became idle. A copy finishing later doesn't reset it.
- **Reuse during `start()`:** an idle block being reused doesn't also count as available to evict. This is how I read requirement 7.
- **Host memory:** the cache keeps the tokens of each full block to compare prefixes. It can keep them after a block is evicted, if later blocks in that prefix still need them.
- **Copying or moving `KvCache`:** both still compile, as before. I tested moving only.