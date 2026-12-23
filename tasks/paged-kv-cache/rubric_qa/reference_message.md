Sequences now share blocks: `fork()` copies nothing, `append()` copies on write, and full blocks go into a prefix cache. I changed only `include/kv/kv_cache.hpp` and `src/kv_cache.cpp`, and added no locks. This change adds no new tests.

## Changes

- **All or nothing.** `start()` and `append()` work out how many new blocks they need, including the one for a copy, and compare it with `available()` before they change anything. `available()` counts the free blocks and the idle ones that can be evicted, without the idle blocks that the call is about to reuse.
- **Copy on write.** `can_write()` decides whether the last block can be written in place: one user, not in the prefix cache, and no unfinished copy that needs the position.
- **Prefix cache.** A hash only finds candidates. A block is used only if its tokens and all the tokens before it are equal, which the cache compares on the host. So two prompts with the same hash can never share a block.
- **Device access.** The tokens of cached blocks are kept on the host, so nothing is read back. Only tokens after the reused part are written, and a copy covers only the tokens the sequence has in the old block.
- **Eviction.** Idle blocks are in a list with the longest idle first. A block that an unfinished copy reads or writes is skipped.

## Decisions the ticket doesn't settle

1. **Which free block is taken first:** the one that became free last.
2. **A sequence id after `release()`** is never used again, and calls with it throw `std::out_of_range`.
3. **Memory on the host:** each cached block keeps all tokens up to its end, which is simple but grows with the length of the prefix.
4. **`on_copy_finished()` with an unknown id** isn't handled, because the runtime promises to call it once for each copy.
