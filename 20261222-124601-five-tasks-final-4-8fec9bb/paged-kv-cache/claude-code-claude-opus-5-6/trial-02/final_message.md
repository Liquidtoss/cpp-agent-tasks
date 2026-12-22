KV-131 is implemented: sequences now share blocks, and all three field reports are fixed. The code builds without warnings, and the existing and new tests pass, also with AddressSanitizer and UndefinedBehaviorSanitizer. Nothing is committed.

## The field reports
1. **Long system prompts:** `start()` reuses the longest cached run of blocks and writes only the tokens after it.
2. **Forking:** `fork()` shares every block, including a partly filled last one, and writes and copies nothing. `append()` does copy on write when it may not write in place.
3. **Missing free blocks:** `start()` and `append()` check that enough blocks are available before changing anything, so a failed call no longer leaks blocks.

## Changes
- **`KvCache`** (`include/kv/kv_cache.hpp`, `src/kv_cache.cpp`): this has the new behavior and the four functions you asked for. The existing public interface is unchanged.
- **Hash collisions:** cached blocks are matched by their actual tokens and all tokens before them, so equal hashes can't mix up prompts. This still works after an earlier block of the prefix was evicted.
- **Tests** (`tests/test_kv_sharing.cpp`): there are targeted scenarios, plus random calls checked against a simulated device where all hashes collide. 5,000 extra random runs passed. I also put ten deliberate bugs into the code, and the tests caught each one.
- **`README.md`**: I added a short paragraph on sharing.

I didn't touch the files owned by other teams.

## Decisions the ticket doesn't settle
- **Unknown ids:** `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy, and `is_cached()` does the same for a block that doesn't exist.
- **Idle time during a copy:** it counts from when the last sequence let go of the block, not from when the copy finished.
- **Choice of free block:** the most recently freed block is taken first, as before.
- **Failed `start()`:** it no longer uses up a sequence number.
- **Memory on the host:** the cache keeps the tokens of cached blocks. It also keeps those of evicted earlier blocks while a later block of the same prefix is cached or in use.

**Check with callers:** the cache now uses the `PrefixHasher` passed to the constructor, which it ignored before. The hasher must therefore outlive the cache, so any code that passes a temporary one needs fixing. I noted this in the header.