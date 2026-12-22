KV-131 is implemented: sequences now share blocks, and all three field reports are addressed. The code builds, and both the existing test and the new ones pass, normally and with AddressSanitizer/UBSan.

**Changes**
- **Long system prompts:** full blocks now go into a prefix cache, and `start()` writes only the tokens after the cached run. Idle blocks are evicted longest-idle first.
- **Forking:** `fork()` now shares every block, with no writes or copies. A shared or cached partly filled block is copied only when something is appended to it.
- **Missing free blocks:** a failed `start()` dropped the sequence without returning the blocks it had taken. `start()` and `append()` now check that there are enough blocks before changing anything.
- **Interface:** I added `idle_blocks()` and `is_cached()`.
- **Tests and docs:** `tests/test_kv_sharing.cpp` covers each behavior, including hash collisions and random call sequences checked against simulated device contents. I also added a short section to the README.

No files owned by other teams were edited.

**Decisions the ticket doesn't settle**
1. **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`, which it used to ignore. I added a constructor overload so that passing a temporary `FnvHasher{}` stays safe. A temporary of any **other** hasher type would still compile but leave a dangling reference. If other teams have their own hashers, ask them to check that each one outlives the cache.
2. **Host memory:** to rule out collisions, the cache keeps a host copy of each cached block's tokens, at most `num_blocks × block_tokens` tokens in total.
3. **`is_cached()` with an invalid block ID:** it returns `false` rather than throwing.
4. **Sequence IDs:** a failed `start()` no longer uses one up.
5. **`fork()` return type:** it's still `std::optional<SeqId>` so callers don't change, though it now always has a value.
6. **Exceptions:** if `BlockStore`, the hasher or a memory allocation throws partway through a call, the cache may be left inconsistent. The all-or-nothing guarantee only covers running out of blocks.