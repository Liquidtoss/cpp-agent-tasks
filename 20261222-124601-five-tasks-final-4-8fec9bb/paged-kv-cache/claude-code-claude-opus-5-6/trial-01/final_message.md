KV-131 is implemented: sequences now share blocks through forking, copy on write and a prefix cache. The code builds without warnings, and all tests pass with and without the sanitizers, including the untouched `test_kv_basic.cpp`. I haven't committed anything.

## The field reports
1. **Recomputed system prompts:** `start()` reuses the longest matching run of cached blocks and writes only the rest.
2. **Forks copying everything:** `fork()` shares all blocks. A block is copied only when a sequence has to write to it and isn't allowed to.
3. **Missing free blocks:** a failed `start()` used to lose the blocks it had already taken. Both `start()` and `append()` now check that there are enough blocks before changing anything.

## Changes
- **`KvCache`** (`kv_cache.hpp`, `kv_cache.cpp`): adds the four functions from the ticket. The existing public functions keep their signatures.
- **Exact prefix matching:** the hash only narrows the search; tokens and prefix are always compared. Hash collisions are therefore harmless, and a cached block stays valid if an earlier block is evicted and cached again elsewhere.
- **`tests/test_kv_sharing.cpp`:** one scenario per behavior.
- **`tests/test_kv_random.cpp`:** random calls checked against a separate simple model and a simulated device that enforces the copy rules. It takes under a second by default. I also ran 2,000 extra seeds, and confirmed that deliberately broken versions of the code fail the tests.
- **`README.md`:** a short paragraph on sharing.

## Decisions the ticket doesn't settle
- **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`, which the old code ignored. It must outlive the cache, so check that no caller passes a temporary. The header says so.
- **Invalid arguments:** `on_copy_finished()` with an unknown or already finished copy, and `is_cached()` with an invalid block, throw `std::out_of_range`.
- **Idle time during a copy:** an idle block with an unfinished copy can't be evicted, but its idle time still counts from when its last user let go, not from when the copy finished.
- **Choice of free block:** when several are free, the most recently freed one is taken, as before. After a release, the exact block ids can differ from the old code.
- **Host memory:** each sequence keeps its full token list, and the cache keeps one copy of the tokens per distinct full block. `fork()` therefore still copies the token list on the host, but nothing on the device.