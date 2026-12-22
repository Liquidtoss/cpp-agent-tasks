KV-131 is implemented: sequences now share blocks through forks and a prefix cache, and requests that don't fit no longer leak blocks. The code builds, and all tests pass, both normally and under AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything, and the files owned by other teams are unchanged.

## What changed
**`KvCache` (`include/kv/kv_cache.hpp`, `src/kv_cache.cpp`)**
- **Long prompts:** `start()` reuses the longest matching run of cached blocks and writes only the rest.
- **Forks:** `fork()` shares every block, including a partly filled last one. `append()` copies that block first only when it may not write in place.
- **Missing blocks:** `start()` and `append()` work out how many blocks they need before touching anything, so a failed call changes nothing.
- **Hash collisions:** a hash match is never trusted on its own; the tokens are compared too. A cached block can still be found after an earlier block of its prefix was evicted and recomputed.
- **Unfinished copies:** the cache tracks each copy and how many tokens it covers. This decides which blocks are held, which can't be evicted, and where writing in place is allowed.
- **New functions:** `idle_blocks()`, `held_blocks()`, `on_copy_finished()` and `is_cached()`.

**Tests (`tests/test_kv_sharing.cpp`)**
- There is a scenario test for each area.
- 600 random runs also check success, writes, copies, block states and eviction order against a separate version of the ticket's rules. Half of them use a hasher that always collides.
- This file takes about 4 seconds, or 21 with sanitizers.

## Decisions the ticket doesn't settle
- **Bad arguments:** `on_copy_finished()` with an unknown or already finished copy, and `is_cached()` with a block that doesn't exist, both throw `std::out_of_range`.
- **Failed `start()`:** it doesn't use up a sequence number.
- **Idle order:** a block's idle time starts when its last sequence lets go, not when a pending copy finishes.
- **Partial overlap with a copy:** `append()` still writes in place if the unfinished copies cover only tokens before the write position, as `block_store.hpp` allows.
- **Host memory:** the cache keeps the tokens of cached prefixes on the host, including earlier parts whose blocks were evicted, for as long as a later block or a sequence still needs them.

## Check with calling teams
- The `PrefixHasher` passed to the constructor was previously ignored, but is now used. It must outlive the cache, so any caller passing a temporary has to change; the header now says so.
- The runtime must call `on_copy_finished()` for every copy, otherwise the blocks involved can never be freed or evicted.