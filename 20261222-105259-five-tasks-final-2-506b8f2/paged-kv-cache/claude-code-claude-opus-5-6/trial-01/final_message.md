KV-131 is done: sequences now share blocks, and all seven requirements plus the four new `KvCache` functions are in. The code builds without warnings, and `test_kv_basic` and the new tests pass, also under AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

## Field reports
1. **System prompts recomputed:** `start()` now reuses the longest run of cached blocks and writes only the rest.
2. **Forks copying everything:** `fork()` shares all blocks. A copy happens only when a sequence has to write to a block it may not write to.
3. **Free blocks going missing:** the old code took blocks and then failed without giving them back. Now `start()` and `append()` check that there is enough room before changing anything.

## Changes
- **`kv_cache.hpp` and `kv_cache.cpp`:** a cached block is matched by comparing its actual tokens and everything before them, so a hash collision can't hand a sequence the wrong block. This still works when an earlier block has been evicted and a later one hasn't.
- **`README.md`:** a short paragraph on sharing and `on_copy_finished()`.
- **`tests/test_kv_sharing.cpp`:** one scenario per rule.
- **`tests/test_kv_random.cpp`:** random calls against a simulated device, checking contents, block counts, eviction order and exactly when a call may fail. By default it runs 200 seeds in about 3 seconds; I also ran seeds 1–3000. You can pass a first and last seed for longer runs.

I also broke the code on purpose in six ways, and the new tests caught each one.

## Decisions the ticket doesn't settle
- **Hasher lifetime:** the cache now keeps a reference to the `PrefixHasher`, which was previously ignored. It must outlive the cache, and the header says so. **Check callers in other teams:** any that pass a temporary hasher will still compile but break at runtime.
- **Runtime must report copies:** if `on_copy_finished()` isn't called, the blocks of those copies are never freed or evicted.
- **Unknown copies:** `on_copy_finished()` throws `std::invalid_argument` for a copy that isn't unfinished.
- **Invalid block numbers:** `is_cached()` throws `std::out_of_range`.
- **Idle time during a copy:** it counts from when the last sequence let go of the block, not from when the copy finished.
- **Filling a block during a copy:** if the cache has no identical block, the block enters the cache as usual. I read the exception in requirement 3 as applying only when an identical block exists.
- **Failed `start()`:** it no longer uses up a sequence number.