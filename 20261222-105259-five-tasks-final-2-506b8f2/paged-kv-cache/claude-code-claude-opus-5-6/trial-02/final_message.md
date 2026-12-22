KV-131 is done: sequences now share KV cache blocks, and all nine requirements and four new functions are in. Both test programs pass, in the normal build and with the address and undefined-behaviour sanitizers.

## What changed
- **Long system prompts:** `start()` reuses the longest run of cached blocks and writes only the rest. Blocks are looked up with `PrefixHasher`, but the actual tokens and everything before them are then compared, so a hash collision can't mix up prompts.
- **Forking:** `fork()` only shares blocks. `append()` copies a partly filled last block only when it isn't allowed to write in place.
- **Missing free blocks:** `start()` and `append()` now check that there are enough blocks before changing anything. The leak came from failed `start()` calls that never gave back the blocks they had taken.
- **Eviction and copies:** an idle block with an unfinished copy can't be evicted, but it keeps its place in the queue. Uncached blocks with an unfinished copy are held until it finishes.

The code is in `include/kv/kv_cache.hpp` and `src/kv_cache.cpp`; I didn't touch the files owned by other teams.

## Tests
The new `tests/test_kv_sharing.cpp` has a scenario for each main rule. It also makes random calls and checks the ticket's rules after each one, including with a hasher that always collides. The normal run uses 200 random seeds. I also ran 2,200 seeds in the normal build and 800 with sanitizers, without failures. Deliberately breaking the library in eight ways made the tests fail or hang each time.

## Before you merge
- **The runtime must call `on_copy_finished()`** for every copy. Otherwise blocks stay held, or idle but impossible to evict.
- **The hasher must now outlive the cache.** The old constructor ignored it, so a caller passing a temporary would still compile but now break. I noted this in the header; please check existing callers.

## Decisions the ticket doesn't settle
- `on_copy_finished()` throws `std::out_of_range` for an unknown copy.
- `is_cached()` returns false for a block number that doesn't exist.
- `append()` with no tokens still throws if the sequence doesn't exist.
- The most recently freed block is taken first.
- The cache keeps the tokens of cached and in-use full blocks in host memory. It keeps those of an evicted block while a later block or a sequence still depends on them.