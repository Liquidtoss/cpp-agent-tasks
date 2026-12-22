KV-131 is done: sequences now share blocks through forking and a prefix cache, and all seven required behaviors are in place. The code builds, and the existing and new tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

## Changes
**`KvCache`** (`include/kv/kv_cache.hpp`, `src/kv_cache.cpp`)
- **Block records:** each block now tracks how many sequences use it, its tokens, and its place in the prefix cache. Sequences keep only their block list and length, so a fork doesn't copy tokens on the host either.
- **Hash collisions:** a hash match only counts if the tokens and the preceding block also match. The preceding block can stand for the whole prefix because it is never evicted before the blocks that follow it.
- **All or nothing:** `start()` and `append()` check that enough blocks are available before changing anything. The missing free blocks in report 3 came from failed `start()` calls that never gave back the blocks they had taken.
- **New functions:** I added `idle_blocks()` and `is_cached()`; the rest of the public interface is unchanged.

**Tests and docs**
- **`tests/test_kv_sharing.cpp`:** this has a test for each area, plus random calls checked against the test's own record of what should happen. It also runs with a hasher that always collides.
- **Do the tests catch bugs?** I broke the code on purpose in six ways. Five made the test fail; the sixth, a wrong block count in `start()`, made it hang until it timed out.
- **`README.md`:** I added a short section on sharing.

I didn't edit any files owned by other teams, and nothing is committed.

## Decisions the ticket doesn't settle
- **Hasher lifetime:** the hasher passed to the constructor must now outlive the cache, because it was previously ignored. The header says so, but any caller that passes a temporary hasher will still compile and then break. **Check the other teams' calls before merging.**
- **`is_cached()` with an invalid block ID** throws `std::out_of_range`, like the functions that take a sequence ID.
- **Failed `start()` calls** no longer use up a sequence ID.
- **`fork()`** still returns an `optional` for compatibility, but it is never empty.
- **Free block choice:** when several blocks are free, the most recently freed one is used first, as before.
- **Exceptions from `BlockStore`:** if `write()` or `copy()` throws partway through a call, the call isn't rolled back. That was already the case.