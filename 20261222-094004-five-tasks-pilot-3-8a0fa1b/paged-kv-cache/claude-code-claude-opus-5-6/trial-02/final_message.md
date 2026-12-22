KV-131 is done: sequences now share blocks through forks and a prefix cache, and all three field reports are fixed. The code builds without warnings, and all tests pass, also with the address and undefined-behavior sanitizers. I haven't committed anything.

## What changed
**`KvCache` (`kv_cache.hpp`, `kv_cache.cpp`)**
- **Long system prompts:** `start()` reuses the longest matching run of cached blocks. A match is confirmed by comparing the tokens, not just the hashes, so a hash collision can't mix up two prompts. A cached block also stays findable if an earlier block of its prefix is evicted and later recomputed.
- **Forking:** `fork()` only shares blocks. `append()` copies a partly filled last block when another sequence uses it, when it is in the prefix cache, or when an unfinished copy covers the position to be written.
- **Missing free blocks:** `start()` and `append()` count the blocks they need before changing anything, so a failed call leaves everything as it was.
- **New functions:** I added `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`.

**Tests (`tests/test_kv_sharing.cpp`, new)**
- There are targeted tests for the rules in the ticket, using a hasher that makes every lookup collide.
- Random calls are also checked against a separate simple model: contents, block states, eviction order, when calls succeed, and the write rules in `block_store.hpp`. The default is 100 random seeds; I also ran 2,000 more, 700 of them with the sanitizers too.

**`README.md`** has a short paragraph on sharing. I didn't touch any file owned by another team.

## Before you merge
- **Runtime:** it must now call `on_copy_finished()` for every copy. Without that, the blocks involved never become available again.
- **Hasher lifetime:** the constructor used to ignore the hasher, but the cache now keeps a reference to it. Code that passes a temporary still compiles but would break, so check the callers. The header now says this.

## Decisions the ticket doesn't settle
- `is_cached()` with an invalid block number, and `on_copy_finished()` with an unknown or already finished copy, throw `std::out_of_range`.
- `cached_tokens` counts only the blocks found at the start of the call. If a block is written and then swapped for an identical cached one, its tokens count as written.
- An idle block keeps its place in the eviction order while a copy is unfinished; the copy finishing doesn't reset how long it has been idle.
- A failed `start()` no longer uses up a sequence number.
- `fork()` still returns an `optional` for compatibility, but it is never empty.