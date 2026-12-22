KV-131 is done: sequences now share blocks, and all seven requirements are implemented in `KvCache`. The code builds and all three test programs pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything or touched the files other teams own.

## Field reports
1. **Recomputed system prompts:** `start()` reuses the longest cached run of blocks and writes only the rest.
2. **Expensive forks:** `fork()` shares every block. A sequence copies only the part of the last block it needs, and only when it can't write in place.
3. **Missing free blocks:** a `start()` that didn't fit used to lose the blocks it had already taken. `start()` and `append()` now count the blocks they need before changing anything.

## How the cache identifies blocks
- **No false sharing:** each cached block has a host-side record with its tokens and a link to the record before it. Matches compare the real tokens, so a hash collision can't make two prefixes share a block.
- **After eviction:** a record outlives its evicted block while something later in the chain needs it. That is how later blocks become reusable again.

## Tests
- **`tests/test_kv_sharing.cpp`:** one scenario for each main behavior.
- **`tests/test_kv_random.cpp`:** 600 runs of random calls, compared with a slow, literal model of the ticket. It checks every write, copy and block state, and half the runs use a hasher that collides often. It takes about 3 s, or 14 s with sanitizers.
- **Deliberate bugs:** I put four separate bugs into the code, and both new tests failed on each one.

## Decisions the ticket doesn't settle
- **"Out of the prefix cache for good"** lasts until the block becomes free and is taken again. Until then it stays out, even if it is truncated and refilled with new tokens. If it fills up with tokens that are already cached and no copy is unfinished, the sequence switches to the cached block as usual.
- **Unknown copies:** `on_copy_finished()` throws `std::out_of_range` for an unknown or already finished copy. `is_cached()` does the same for an invalid block number.
- **Host memory:** the cache also keeps the tokens of evicted blocks while a later cached block or a running sequence depends on them.

## Check before merging
The cache now keeps a reference to the `PrefixHasher`, which the old code ignored. A caller that passes a temporary, such as `KvCache(n, b, store, FnvHasher{})`, still compiles but would leave a dangling reference. I documented in the header that the hasher must outlive the cache. No code in this repository does this, but other teams' callers should be checked.