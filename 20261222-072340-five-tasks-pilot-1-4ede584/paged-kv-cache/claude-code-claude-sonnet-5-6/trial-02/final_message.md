KV-131 is implemented: sequences now share blocks. The code builds, and both the existing test and the new ones pass, including under AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

**Changes** (`kv_cache.hpp`, `kv_cache.cpp`)
- **Sharing:** `fork()` shares every block without writing or copying, and `append()` copies a partly filled block only when it is shared or cached.
- **Prefix cache:** full blocks are cached, duplicates are merged, and `start()` reuses the longest matching run. Idle blocks are evicted longest-idle first.
- **All or nothing:** `start()` and `append()` check that there are enough blocks before changing anything. This fixes field report 3, where a failed `append()` kept the blocks it had already taken.
- **Interface:** added `idle_blocks()` and `is_cached()`.
- **Tests and docs:** `tests/test_kv_sharing.cpp` covers targeted cases and 500 random call sequences. I also added a short "Sharing" section to the README. I didn't edit the other teams' files.

**Decisions the ticket doesn't settle**
- **The `PrefixHasher` is still unused.** The cache is indexed by the previous block and the exact tokens, so collisions can't happen. Using the hasher would mean keeping a reference to it, and a caller that passes a temporary, which works today, would then be left with a dangling one. The cost is a tree lookup that compares tokens, where a hash table would be faster on average. If you want hashed lookup, we'd need to require that the hasher outlives the cache.
- **Bad block IDs:** `is_cached()` throws `std::out_of_range` for a block that doesn't exist.
- **Failed `start()`:** it doesn't use up a sequence ID.
- **`fork()` return type:** it stays `std::optional<SeqId>` so callers don't break, though it now always has a value for an existing sequence.
- **Exceptions:** "all or nothing" covers running out of blocks only. If `BlockStore` throws, or host memory runs out partway through a call, the cache can be left inconsistent. If the device can fail that way, that should be a separate ticket.