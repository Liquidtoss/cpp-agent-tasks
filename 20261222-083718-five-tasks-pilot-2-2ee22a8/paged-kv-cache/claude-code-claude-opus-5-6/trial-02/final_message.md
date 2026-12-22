KV-131 is done: sequences now share blocks, and all three field reports are fixed. The build has no warnings, and all three tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any files owned by other teams, and nothing is committed.

## Changes
- **Long system prompts:** `start()` reuses the longest matching run of cached blocks and writes only the rest.
- **Forking:** `fork()` shares every block, and copies happen only on a later `append()` that needs one.
- **Missing free blocks:** `start()` and `append()` check that there are enough blocks before changing anything, so a call that doesn't fit no longer loses any.
- **Hash collisions:** a hash match is always confirmed by comparing the tokens and everything before them, so two different prefixes can't share a block.
- **Later blocks after an eviction:** they stay cached and can be reused once the tokens before them are cached again.
- **Interface:** I added the four functions from the ticket to `KvCache`, updated the header comments and added a short README section.

## Tests
- **`tests/test_kv_sharing.cpp`** covers specific scenarios for each rule.
- **`tests/test_kv_random.cpp`** runs random calls against a simple model of the ticket. It compares every write, copy, eviction and block state.
- **Longer runs:** ctest uses 300 random seeds. I also ran 4,000 more, and 1,200 with sanitizers, without a failure.
- **Do the tests catch bugs?** I broke the code in eight ways. The random test caught seven, and I added a scenario that catches the eighth.

## Decisions the ticket doesn't settle
- **"Out of the prefix cache for good":** this lasts until the block becomes free. If the sequence truncates and refills such a block, even with different tokens, it still stays out. If an identical block is cached at that point, the sequence can still switch to it.
- **Unknown copy ids:** `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy. `is_cached()` does the same for an invalid block id.
- **Failed `start()`:** it no longer uses up a `SeqId`.

## Check before merging
- **Hasher lifetime:** the constructor used to ignore `hasher`, but the cache now keeps a reference to it. Any caller that passes a temporary must keep it alive as long as the cache; I noted this in the header.
- **Runtime calls:** the runtime must now call `on_copy_finished()` for every copy. Without that, the blocks involved never become free or evictable.